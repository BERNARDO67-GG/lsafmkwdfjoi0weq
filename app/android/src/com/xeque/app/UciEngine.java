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

    /**
     * Ponder: começa a pensar no tempo do adversário, assumindo que ele jogará
     * o último lance da posição já enviada. Não bloqueia.
     */
    public synchronized void startPonder(long wtime, long btime, long winc, long binc) {
        send("go ponder wtime " + wtime + " btime " + btime + " winc " + winc + " binc " + binc);
    }

    /** O adversário jogou o lance previsto: a busca do ponder vira a busca de verdade. */
    public void ponderHit() {
        send("ponderhit");
    }

    /** Espera o bestmove de uma busca já iniciada (depois do ponderhit). */
    public String awaitBestmove(long timeoutMs) throws IOException {
        return bestmove(waitFor("bestmove", timeoutMs));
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
