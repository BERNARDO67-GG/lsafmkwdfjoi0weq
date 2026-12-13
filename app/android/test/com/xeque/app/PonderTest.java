package com.xeque.app;

import java.io.BufferedReader;
import java.io.BufferedWriter;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;

/**
 * Testa o ponder sem Bluetooth: o nosso lado usa o Xeque de juiz e o Stockfish
 * de cérebro (com ponder ligado) e joga uma partida inteira, por um socket local,
 * contra um "outro app" que escolhe lances com o Xeque. No fim confere que a
 * partida terminou sem erro e que o ponder entrou em ação (acertos e/ou erros).
 *
 * Uso: java -cp <classes> com.xeque.app.PonderTest <xeque> <stockfish>
 */
public final class PonderTest {
    public static void main(String[] args) throws Exception {
        String xeque = args[0], stockfish = args[1];
        ServerSocket ss = new ServerSocket(0);
        Socket a = new Socket("127.0.0.1", ss.getLocalPort());
        Socket b = ss.accept();
        ss.close();

        // Nosso lado: Xeque juiz + Stockfish cérebro, ponder ligado, relógio curto.
        UciEngine referee = new UciEngine(xeque, 16, 1);
        UciEngine brain = new UciEngine(stockfish, 64, 2);
        brain.send("setoption name Ponder value true");
        final BlockingQueue<String> events = new LinkedBlockingQueue<>();
        final MatchSession[] holder = new MatchSession[1];
        LineLink link = new LineLink(a.getInputStream(), a.getOutputStream(), a, new LineLink.Callback() {
            public void onLine(String line) { holder[0].onLine(line); }
            public void onClosed(String reason) { holder[0].connectionLost(reason); }
        });
        MatchSession us = new MatchSession(true, referee, link::send, new MatchSession.Listener() {
            public void onLog(boolean outgoing, String line) {
                System.out.println("   nós " + (outgoing ? "→ " : "← ") + line);
            }
            public void onStart(boolean w, int tc, boolean le, String opp, boolean oe) {
                events.add("start");
            }
            public void onMove(String uci, boolean byLocal, long w, long bl, boolean wtm) {
                events.add("move " + uci + " " + byLocal);
            }
            public void onEnd(String result, String reason) {
                System.out.println("   [fim: " + result + " — " + reason + "]");
                events.add("end " + result + " " + reason);
            }
            public void onIgnored(String line, String why) { }
        }, true, "Xeque+SF", 150);
        us.setBrain(brain);
        us.setTestClock(3000, 200);  // 3 s + 0,2 s, para a partida ser rápida no teste
        holder[0] = us;

        // O outro app: escolhe lances legais com o Xeque e responde pelo protocolo.
        final UciEngine peerBrain = new UciEngine(xeque, 16, 1);
        final List<String> peerMoves = new ArrayList<>();
        final BufferedWriter peerOut = new BufferedWriter(new OutputStreamWriter(b.getOutputStream(), StandardCharsets.UTF_8));
        final BufferedReader peerIn = new BufferedReader(new InputStreamReader(b.getInputStream(), StandardCharsets.UTF_8));
        final boolean[] done = {false};
        Thread peer = new Thread(() -> {
            try {
                String line;
                while (!done[0] && (line = peerIn.readLine()) != null) {
                    Protocol.Message m = Protocol.parse(line);
                    if (m == null) continue;
                    if (m.type.equals("START")) {
                        peerOut.write("READY 1 Stock Heitor\n"); peerOut.flush();
                    } else if (m.type.equals("MOVE")) {
                        peerMoves.add(m.fields[0]);
                        peerBrain.setPosition(peerMoves);
                        if (!peerBrain.status().equals("playing")) continue;  // nós já detectamos o fim
                        String reply = peerBrain.goMovetime(100);
                        peerMoves.add(reply);
                        peerOut.write("MOVE " + reply + " 2500\n"); peerOut.flush();
                    } else if (m.type.equals("RESIGN") || m.type.equals("FLAG")) {
                        break;
                    }
                }
            } catch (IOException ignored) {
            }
        }, "peer");
        peer.setDaemon(true);
        peer.start();

        us.hostStart(true, 0);  // nós de brancas, começamos
        String end = null;
        long deadline = System.currentTimeMillis() + 180000;
        while (System.currentTimeMillis() < deadline) {
            String e = events.poll(deadline - System.currentTimeMillis(), TimeUnit.MILLISECONDS);
            if (e != null && e.startsWith("end")) { end = e; break; }
        }
        done[0] = true;

        int moves = 0;
        for (String e : events) if (e.startsWith("move")) moves++;
        System.out.println("\n--- resultado ---");
        System.out.println("lances na partida (nossos eventos): " + moves);
        System.out.println("ponder: " + us.ponderHits + " acertos, " + us.ponderMisses + " erros");
        System.out.println("fim: " + end);

        boolean ok = end != null && !end.startsWith("end aborted") && (us.ponderHits + us.ponderMisses) > 0;
        us.shutdown();
        referee.close();
        brain.close();
        peerBrain.close();
        try { a.close(); b.close(); } catch (IOException ignored) {}
        System.out.println(ok ? "\nPONDER OK" : "\nPONDER FALHOU");
        System.exit(ok ? 0 : 1);
    }
}
