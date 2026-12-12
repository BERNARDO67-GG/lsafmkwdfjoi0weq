package com.xeque.app;

import java.io.BufferedReader;
import java.io.BufferedWriter;
import java.io.Closeable;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.io.OutputStreamWriter;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Troca de linhas de texto UTF-8 sobre um par de streams (o socket RFCOMM no
 * celular, ou um socket TCP local no teste). Cada linha termina em \n e é
 * enviada com flush. Leitura e escrita rodam fora da thread principal.
 */
public final class LineLink implements Closeable {
    public interface Callback {
        void onLine(String line);
        void onClosed(String reason);
    }

    public static final int MAX_LINE = 1000;
    private final BufferedWriter out;
    private final Closeable resource;
    private final ExecutorService writer = Executors.newSingleThreadExecutor();
    private volatile boolean closed;

    public LineLink(InputStream inStream, OutputStream outStream, Closeable resource, Callback cb) {
        this.resource = resource;
        out = new BufferedWriter(new OutputStreamWriter(outStream, StandardCharsets.UTF_8));
        Thread reader = new Thread(() -> {
            String reason = "conexão encerrada";
            try (BufferedReader r = new BufferedReader(new InputStreamReader(inStream, StandardCharsets.UTF_8))) {
                // Lê linha a linha, mas descarta linhas gigantes (proteção contra estouro de memória)
                StringBuilder sb = new StringBuilder();
                boolean tooLong = false;
                int ch;
                while ((ch = r.read()) != -1) {
                    if (ch == '\n') {
                        if (!tooLong) cb.onLine(sb.toString());
                        sb.setLength(0);
                        tooLong = false;
                    } else if (ch != '\r' && !tooLong) {
                        if (sb.length() >= MAX_LINE) {
                            tooLong = true;
                            sb.setLength(0);
                        } else {
                            sb.append((char) ch);
                        }
                    }
                }
            } catch (IOException e) {
                reason = "conexão perdida";
            }
            if (!closed) {
                closed = true;
                cb.onClosed(reason);
            }
        }, "xeque-leitura");
        reader.setDaemon(true);
        reader.start();
    }

    public void send(String line) {
        if (closed) return;
        writer.execute(() -> {
            try {
                out.write(line);
                out.write('\n');
                out.flush();
            } catch (IOException ignored) {
                // a leitura percebe a queda e avisa
            }
        });
    }

    @Override
    public void close() {
        closed = true;
        writer.shutdown();
        try {
            writer.awaitTermination(500, java.util.concurrent.TimeUnit.MILLISECONDS);  // deixa sair o que já foi enviado
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        try {
            resource.close();
        } catch (IOException ignored) {
        }
    }
}
