package com.xeque.app;

import java.io.BufferedReader;
import java.io.BufferedWriter;
import java.io.Closeable;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;

/**
 * Conversa com o motor Xeque (processo nativo) pelo protocolo UCI.
 * Além do UCI padrão, usa duas extensões do Xeque: "legal" (lances legais)
 * e "status" (fim de partida), para validar os lances do adversário.
 */
public final class UciEngine implements Closeable {
    private final Process process;
    private final BufferedWriter in;
    private final BlockingQueue<String> lines = new LinkedBlockingQueue<>();
    private final Object writeLock = new Object();

    public UciEngine(String path, int hashMb, int threads) throws IOException {
        process = new ProcessBuilder(path).redirectErrorStream(true).start();
        in = new BufferedWriter(new OutputStreamWriter(process.getOutputStream(), StandardCharsets.UTF_8));
        Thread reader = new Thread(() -> {
            try (BufferedReader r = new BufferedReader(new InputStreamReader(process.getInputStream(), StandardCharsets.UTF_8))) {
                String l;
                while ((l = r.readLine()) != null) lines.add(l);
            } catch (IOException ignored) {
            }
            lines.add("\u0000fim");
        }, "xeque-motor");
        reader.setDaemon(true);
        reader.start();

        send("uci");
        waitFor("uciok", 10000);
        send("setoption name Hash value " + hashMb);
        send("setoption name Threads value " + threads);
        sync();
    }

    void send(String cmd) {
        synchronized (writeLock) {
            try {
                in.write(cmd);
                in.write('\n');
                in.flush();
            } catch (IOException ignored) {
            }
        }
    }

    private String waitFor(String prefix, long timeoutMs) throws IOException {
        long deadline = System.currentTimeMillis() + timeoutMs;
        while (true) {
            long left = deadline - System.currentTimeMillis();
            String l;
            try {
                l = left > 0 ? lines.poll(left, TimeUnit.MILLISECONDS) : null;
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new IOException("interrompido");
            }
            if (l == null) throw new IOException("o motor não respondeu (" + prefix + ")");
            if (l.equals("\u0000fim")) throw new IOException("o motor fechou");
            if (l.equals(prefix) || l.startsWith(prefix + " ")) return l;
        }
    }

    private void sync() throws IOException {
        send("isready");
        waitFor("readyok", 10000);
    }

    public synchronized void newGame() throws IOException {
        send("ucinewgame");
        sync();
    }

    public synchronized void setPosition(List<String> moves) throws IOException {
        send(moves.isEmpty() ? "position startpos" : "position startpos moves " + String.join(" ", moves));
        sync();
    }

    public synchronized List<String> legalMoves() throws IOException {
        send("legal");
        String l = waitFor("legal", 10000);
        List<String> out = new ArrayList<>(Arrays.asList(l.split(" ")));
        out.remove(0);
        return out;
    }

    /** "playing", "checkmate", "stalemate", "fifty", "repetition" ou "material". */
    public synchronized String status() throws IOException {
        send("status");
        return waitFor("status", 10000).split(" ")[1];
    }

    private volatile String ponder;  // o lance de ponder do último "bestmove", ou null

    /** Lê "bestmove X [ponder Y]", guarda Y e devolve X. */
    private String bestmove(String line) {
        String[] p = line.split(" ");
        ponder = null;
        for (int i = 2; i + 1 < p.length; i++)
            if (p[i].equals("ponder")) { ponder = p[i + 1]; break; }
        return p.length > 1 ? p[1] : "0000";
    }

    /** O lance que o motor prevê para o adversário (do último bestmove), ou null. */
    public String ponderMove() {
        return ponder;
    }

    /** Busca com relógio; devolve o lance em UCI. */
    public synchronized String go(long wtime, long btime, long winc, long binc) throws IOException {
        send("go wtime " + wtime + " btime " + btime + " winc " + winc + " binc " + binc);
        return bestmove(waitFor("bestmove", 30L * 60 * 1000));
    }

    /** Busca com tempo fixo por lance (usado nos testes). */
    public synchronized String goMovetime(long ms) throws IOException {
        send("go movetime " + ms);
        return bestmove(waitFor("bestmove", 60000));
    }

    /** Resultado de uma análise: melhor lance e avaliação do lado que joga. */
    public static final class Analysis {
        public final String best;   // melhor lance em UCI
        public final int cp;        // avaliação em centésimos de peão (+ = quem joga melhor)
        public final boolean mate;  // true se for mate forçado
        public final int mateIn;    // lances até o mate (> 0 a favor, < 0 contra), se mate

        Analysis(String best, int cp, boolean mate, int mateIn) {
            this.best = best; this.cp = cp; this.mate = mate; this.mateIn = mateIn;
        }
    }

    /**
     * Analisa a posição atual por um tempo fixo e devolve o melhor lance e a
     * avaliação (do ponto de vista de quem está para jogar). Usado na revisão.
     */
    public synchronized Analysis analyzeMovetime(long ms) throws IOException {
        send("go movetime " + ms);
        int cp = 0, mateIn = 0;
        boolean mate = false;
        long deadline = System.currentTimeMillis() + ms + 60000;
        while (true) {
            long left = deadline - System.currentTimeMillis();
            String l;
            try {
                l = left > 0 ? lines.poll(left, TimeUnit.MILLISECONDS) : null;
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new IOException("interrompido");
            }
            if (l == null) throw new IOException("o motor não respondeu (analyze)");
            if (l.equals("\u0000fim")) throw new IOException("o motor fechou");
            if (l.startsWith("bestmove")) return new Analysis(bestmove(l), cp, mate, mateIn);
            if (l.startsWith("info ") && l.contains(" score ")) {
                String[] t = l.split(" ");
                for (int i = 0; i + 2 < t.length; i++) {
                    if (t[i].equals("score")) {
                        if (t[i + 1].equals("mate")) {
                            mate = true; mateIn = intOr(t[i + 2], 0);
                            cp = mateIn >= 0 ? 100000 - mateIn : -100000 - mateIn;
                        } else if (t[i + 1].equals("cp")) {
                            mate = false; cp = intOr(t[i + 2], cp);
                        }
                        break;
                    }
                }
            }
        }
    }

    /**
     * Ponder: começa a pensar no tempo do adversário, assumindo que ele jogará
     * o último lance da posição já enviada. Não bloqueia.
     */
    public synchronized void startPonder(long wtime, long btime, long winc, long binc) {
        send("go ponder wtime " + wtime + " btime " + btime + " winc " + winc + " binc " + binc);
    }

    /** Busca com relógio (força total do gerenciador de tempo do motor). Não bloqueia. */
    public synchronized void startClockSearch(long wtime, long btime, long winc, long binc) {
        send("go wtime " + wtime + " btime " + btime + " winc " + winc + " binc " + binc);
    }

    /** O adversário jogou o lance previsto: a busca do ponder vira a busca de verdade. */
    public void ponderHit() {
        send("ponderhit");
    }

    /** Espera o bestmove de uma busca já iniciada (depois do ponderhit). */
    public String awaitBestmove(long timeoutMs) throws IOException {
        return bestmove(waitFor("bestmove", timeoutMs));
    }

    private static long ms() {
        return System.nanoTime() / 1_000_000;
    }

    private static int intOr(String s, int def) {
        try {
            return Integer.parseInt(s);
        } catch (NumberFormatException e) {
            return def;
        }
    }

    /**
     * Espera o bestmove de uma busca em andamento, com teto adaptativo: para no
     * teto macio, a não ser que a posição esteja crítica (o melhor lance ainda
     * muda, a avaliação está equilibrada ou a profundidade ainda é baixa), e aí
     * segue até o teto duro. Deixa os lances parelhos e bons de acompanhar, mas
     * pensa fundo quando importa.
     */
    public String awaitAdaptive(long softMs, long hardMs) throws IOException {
        final long start = ms();
        String pv0 = null;
        long lastChange = start;
        int depth = 0, absScore = 0;
        boolean mate = false, stopped = false;
        while (true) {
            long leftHard = hardMs - (ms() - start);
            String l;
            try {
                l = leftHard > 0 ? lines.poll(leftHard, TimeUnit.MILLISECONDS) : null;
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new IOException("interrompido");
            }
            if (l == null) {                       // teto duro: para e pega o bestmove
                if (!stopped) send("stop");
                return bestmove(waitFor("bestmove", 10000));
            }
            if (l.equals("\u0000fim")) throw new IOException("o motor fechou");
            if (l.startsWith("bestmove")) return bestmove(l);
            if (l.startsWith("info ") && l.contains(" pv ")) {
                String[] t = l.split(" ");
                for (int i = 0; i + 1 < t.length; i++) {
                    if (t[i].equals("depth")) depth = intOr(t[i + 1], depth);
                    else if (t[i].equals("score") && i + 2 < t.length) {
                        mate = t[i + 1].equals("mate");
                        absScore = Math.abs(intOr(t[i + 2], 0)) * (mate ? 1000 : 1);
                    } else if (t[i].equals("pv")) {
                        if (!t[i + 1].equals(pv0)) { pv0 = t[i + 1]; lastChange = ms(); }
                        break;
                    }
                }
                if (!stopped && ms() - start >= softMs) {
                    boolean unstable = ms() - lastChange < 1200;   // o melhor lance ainda muda
                    boolean close = !mate && absScore < 150;       // equilíbrio (< 1,5 peão)
                    boolean shallow = depth < 14;                  // análise ainda rasa
                    if (!(unstable || close || shallow)) {
                        send("stop");
                        stopped = true;
                    }
                }
            }
        }
    }

    /** O ponder errou: para a busca e descarta o bestmove que vem em seguida. */
    public synchronized void stopPonder() {
        send("stop");
        try {
            waitFor("bestmove", 10000);
        } catch (IOException ignored) {
        }
    }

    /** Interrompe a busca em andamento (go devolve logo em seguida). */
    public void stop() {
        send("stop");
    }

    @Override
    public void close() {
        send("quit");
        process.destroy();
    }
}
