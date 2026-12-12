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

    /** Busca com relógio; devolve o lance em UCI. */
    public synchronized String go(long wtime, long btime, long winc, long binc) throws IOException {
        send("go wtime " + wtime + " btime " + btime + " winc " + winc + " binc " + binc);
        String l = waitFor("bestmove", 30L * 60 * 1000);
        return l.split(" ")[1];
    }

    /** Busca com tempo fixo por lance (usado nos testes). */
    public synchronized String goMovetime(long ms) throws IOException {
        send("go movetime " + ms);
        return waitFor("bestmove", 60000).split(" ")[1];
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
