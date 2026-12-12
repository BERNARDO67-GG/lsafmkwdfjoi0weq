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
 * Teste automático do protocolo, sem Bluetooth: o Xeque conversa por um socket TCP
 * local com um "outro app" simulado, que segue o protocolo do Stock Heitor (e às
 * vezes tenta trapacear). Mostra todas as mensagens enviadas e recebidas.
 *
 * Uso: java -cp <classes> com.xeque.app.ProtocolTest <caminho do motor xeque>
 */
public final class ProtocolTest {
    static String enginePath;
    static int passed, failed;

    static void check(boolean ok, String what) {
        if (ok) passed++;
        else failed++;
        System.out.println((ok ? "  ✔ " : "  ✘ FALHOU: ") + what);
    }

    static void title(String t) {
        System.out.println("\n=== " + t + " ===");
    }

    /** O "outro app": lê e escreve linhas no socket, e usa um motor para escolher lances legais. */
    static final class Peer implements AutoCloseable {
        final Socket socket;
        final BufferedWriter out;
        final BlockingQueue<String> in = new LinkedBlockingQueue<>();
        final UciEngine brain;
        final List<String> moves = new ArrayList<>();

        Peer(Socket s) throws IOException {
            socket = s;
            out = new BufferedWriter(new OutputStreamWriter(s.getOutputStream(), StandardCharsets.UTF_8));
            brain = new UciEngine(enginePath, 16, 1);
            Thread t = new Thread(() -> {
                try (BufferedReader r = new BufferedReader(new InputStreamReader(s.getInputStream(), StandardCharsets.UTF_8))) {
                    String l;
                    while ((l = r.readLine()) != null) in.add(l);
                } catch (IOException ignored) {
                }
            });
            t.setDaemon(true);
            t.start();
        }

        void send(String line) throws IOException {
            out.write(line);
            out.write('\n');
            out.flush();
        }

        /** Espera uma linha do Xeque que case com a expressão regular. */
        String expect(String regex) throws InterruptedException {
            String l = in.poll(20, TimeUnit.SECONDS);
            boolean ok = l != null && l.matches(regex);
            check(ok, "o Xeque enviou uma linha no formato " + regex + (ok ? "" : " (veio: " + l + ")"));
            return l;
        }

        /** Escolhe um lance legal para o outro app (o motor dele pensa 30 ms). */
        String pick() throws IOException {
            brain.setPosition(moves);
            return brain.goMovetime(30);
        }

        void newGame() {
            moves.clear();
        }

        @Override
        public void close() throws IOException {
            brain.close();
            socket.close();
        }
    }

    /** Lado Xeque: sessão + transporte por socket, registrando os eventos. */
    static final class XequeSide implements MatchSession.Listener {
        final MatchSession session;
        final LineLink link;
        final BlockingQueue<String> events = new LinkedBlockingQueue<>();
        final UciEngine engine;
        String label = "Xeque";

        XequeSide(Socket s, boolean host, boolean localEngine) throws IOException {
            engine = new UciEngine(enginePath, 16, 1);
            final MatchSession[] holder = new MatchSession[1];
            link = new LineLink(s.getInputStream(), s.getOutputStream(), s, new LineLink.Callback() {
                @Override public void onLine(String line) { holder[0].onLine(line); }
                @Override public void onClosed(String reason) { holder[0].connectionLost(reason); }
            });
            session = new MatchSession(host, engine, link::send, this, localEngine, "Xeque", 150);
            session.setFixedMoveTime(150);
            holder[0] = session;
        }

        @Override public void onLog(boolean outgoing, String line) {
            String shown = line.length() > 70 ? line.substring(0, 70) + "… (" + line.length() + " caracteres)" : line;
            System.out.println("    " + label + (outgoing ? " → " : " ← ") + shown);
        }
        @Override public void onStart(boolean localWhite, int tc, boolean localEngine, String opp, boolean oppEngine) {
            events.add("start " + (localWhite ? "w" : "b") + " " + tc + " " + opp + " " + oppEngine);
        }
        @Override public void onMove(String uci, boolean byLocal, long w, long b, boolean whiteToMove) {
            events.add("move " + uci + " " + byLocal + " " + w + " " + b);
        }
        @Override public void onEnd(String result, String reason) {
            System.out.println("    [fim de partida para o " + label + ": " + result + " — " + reason + "]");
            events.add("end " + result + " " + reason);
        }
        @Override public void onIgnored(String line, String why) {
            System.out.println("    [Xeque ignorou/ajustou: " + why + "]");
            events.add("ignored " + why);
        }

        /** Espera um evento que comece com o prefixo (descarta os outros). */
        String waitEvent(String prefix) throws InterruptedException {
            long deadline = System.currentTimeMillis() + 20000;
            while (System.currentTimeMillis() < deadline) {
                String e = events.poll(deadline - System.currentTimeMillis(), TimeUnit.MILLISECONDS);
                if (e != null && e.startsWith(prefix)) return e;
            }
            return null;
        }

        /** Igual a waitEvent, com prazo de 10 minutos (partida inteira). */
        String waitEventLong(String prefix) throws InterruptedException {
            long deadline = System.currentTimeMillis() + 600000;
            while (System.currentTimeMillis() < deadline) {
                String e = events.poll(deadline - System.currentTimeMillis(), TimeUnit.MILLISECONDS);
                if (e != null && e.startsWith(prefix)) return e;
            }
            return null;
        }

        void close() {
            session.shutdown();
            link.close();
            engine.close();
        }
    }

    static Socket[] pair() throws IOException {
        try (ServerSocket ss = new ServerSocket(0)) {
            Socket a = new Socket("127.0.0.1", ss.getLocalPort());
            Socket b = ss.accept();
            return new Socket[] {a, b};
        }
    }

    static final String MOVE_RE = "MOVE [a-h][1-8][a-h][1-8][qrbn]? \\d+";

    static String uciOf(String moveLine) {
        return moveLine == null ? null : moveLine.split(" ")[1];
    }

    /** Xeque entra na partida (convidado) criada pelo outro app. */
    static void testGuest() throws Exception {
        title("1. O outro app cria a partida, o Xeque entra (motor contra motor)");
        Socket[] s = pair();
        XequeSide x = new XequeSide(s[0], false, true);
        try (Peer p = new Peer(s[1])) {
            p.send("START 1 0 1 Stock Heitor");
            p.expect("READY 1 Xeque");
            check(x.waitEvent("start").equals("start b 0 Stock Heitor true"), "o Xeque joga de pretas, 3+2, contra um motor");

            String m = p.pick();
            p.moves.add(m);
            p.send("MOVE " + m + " 179000");
            String r = p.expect(MOVE_RE);
            p.moves.add(uciOf(r));
            long ms = Long.parseLong(r.split(" ")[2]);
            check(ms > 170000 && ms <= 182000, "o tempo enviado pelo Xeque é plausível (" + ms + " ms)");

            title("2. Mensagens inválidas são ignoradas");
            p.send("MOVE e2e5 170000");
            check(x.waitEvent("ignored").contains("ilegal"), "lance ilegal ignorado");
            p.send("MOVE xx 1");
            check(x.waitEvent("ignored").contains("formato"), "formato desconhecido ignorado");
            p.send("OLÁ 123");
            check(x.waitEvent("ignored").contains("formato"), "mensagem desconhecida ignorada");
            StringBuilder big = new StringBuilder();
            for (int i = 0; i < 5000; i++) big.append('A');
            p.send(big.toString());
            System.out.println("    outro app → linha de 5000 caracteres (deve ser descartada em silêncio)");

            title("3. Lance fora da vez e relógio inflado");
            m = p.pick();
            p.moves.add(m);
            p.send("MOVE " + m + " 999999");  // tenta ganhar tempo extra
            String clockEv = x.waitEvent("ignored");
            check(clockEv != null && clockEv.contains("relógio"), "relógio inflado corrigido para o tempo medido");
            p.send("MOVE a2a3 170000");  // logo em seguida: não é a vez dele
            String outOfTurn = x.waitEvent("ignored");
            check(outOfTurn != null && (outOfTurn.contains("vez") || outOfTurn.contains("ilegal")), "lance fora da vez ignorado");
            r = p.expect(MOVE_RE);
            p.moves.add(uciOf(r));

            title("4. Desistência");
            p.send("RESIGN");
            check(x.waitEvent("end").startsWith("end win"), "o Xeque vence quando o outro desiste");

            title("5. Revanche com cores trocadas, depois FLAG");
            p.newGame();
            p.send("START 0 0 1 Stock Heitor");
            p.expect("READY 1 Xeque");
            check(x.waitEvent("start").startsWith("start w"), "agora o Xeque joga de brancas");
            r = p.expect(MOVE_RE);  // as brancas (Xeque) começam
            p.moves.add(uciOf(r));
            m = p.pick();
            p.moves.add(m);
            p.send("MOVE " + m + " 178000");
            r = p.expect(MOVE_RE);
            p.moves.add(uciOf(r));
            p.send("FLAG");
            check(x.waitEvent("end").startsWith("end win"), "o Xeque vence quando o tempo do outro acaba");

            title("6. Queda de conexão no meio da partida");
            p.newGame();
            p.send("START 1 1 0 Heitor");
            p.expect("READY 1 Xeque");
            check(x.waitEvent("start").equals("start b 1 Heitor false"), "5+0 contra uma pessoa (motor=0)");
            m = p.pick();
            p.moves.add(m);
            p.send("MOVE " + m + " 299000");
            p.expect(MOVE_RE);
        }
        check(x.waitEvent("end").startsWith("end aborted"), "a partida termina quando a conexão cai");
        x.close();
    }

    /** Xeque cria a partida (anfitrião). */
    static void testHost() throws Exception {
        title("7. O Xeque cria a partida, o outro app entra");
        Socket[] s = pair();
        XequeSide x = new XequeSide(s[0], true, true);
        try (Peer p = new Peer(s[1])) {
            x.session.hostStart(true, 2);
            p.expect("START 1 2 1 Xeque");
            p.send("READY 0 Heitor");
            check(x.waitEvent("start").equals("start w 2 Heitor false"), "o Xeque joga de brancas, 10+0, contra uma pessoa");
            String r = p.expect(MOVE_RE);
            p.moves.add(uciOf(r));
            String m = p.pick();
            p.moves.add(m);
            p.send("MOVE " + m + " 598000");
            p.expect(MOVE_RE);
            x.session.resign();
            p.expect("RESIGN");
            check(x.waitEvent("end").startsWith("end loss"), "quem desiste perde");

            x.session.rematch();
            p.expect("START 0 2 1 Xeque");
            p.send("READY 1 Stock Heitor");
            check(x.waitEvent("start").equals("start b 2 Stock Heitor true"), "revanche: o Xeque troca de cor");
        }
        x.close();
    }

    /** Ritmo lento: o motor acha o lance rápido, mas só envia depois do mínimo. */
    static void testPace() throws Exception {
        title("9. Ritmo lento: pelo menos 1,5 s por lance");
        Socket[] s = pair();
        XequeSide x = new XequeSide(s[0], false, true);
        x.session.setFixedMoveTime(50);
        x.session.setMinMoveTime(1500);
        try (Peer p = new Peer(s[1])) {
            p.send("START 1 3 1 Stock Heitor");
            p.expect("READY 1 Xeque");
            for (int i = 0; i < 2; i++) {
                String m = p.pick();
                p.moves.add(m);
                long t0 = System.currentTimeMillis();
                p.send("MOVE " + m + " 899000");
                String r = p.expect(MOVE_RE);
                long dt = System.currentTimeMillis() - t0;
                p.moves.add(uciOf(r));
                check(dt >= 1450, "o Xeque esperou o ritmo mínimo antes de responder (" + dt + " ms)");
            }
        }
        x.close();
    }

    /** Duas cópias do Xeque jogam uma partida inteira, cada uma com seu motor. */
    static void testFullGame() throws Exception {
        title("8. Partida completa: Xeque (anfitrião) contra Xeque (convidado)");
        Socket[] s = pair();
        XequeSide host = new XequeSide(s[0], true, true);
        XequeSide guest = new XequeSide(s[1], false, true);
        host.label = "Xeque anfitrião";
        guest.label = "Xeque convidado";
        host.session.setFixedMoveTime(40);
        guest.session.setFixedMoveTime(40);
        host.session.hostStart(true, 0);
        String endHost = host.waitEventLong("end");
        String endGuest = guest.waitEventLong("end");
        System.out.println("    resultado: anfitrião " + endHost + " | convidado " + endGuest);
        boolean consistent = endHost != null && endGuest != null &&
            ((endHost.startsWith("end win") && endGuest.startsWith("end loss")) ||
             (endHost.startsWith("end loss") && endGuest.startsWith("end win")) ||
             (endHost.startsWith("end draw") && endGuest.startsWith("end draw")));
        check(consistent, "os dois lados detectaram o mesmo fim de partida");
        host.close();
        guest.close();
    }

    public static void main(String[] args) throws Exception {
        enginePath = args.length > 0 ? args[0] : "xeque";
        testGuest();
        testHost();
        testPace();
        testFullGame();
        System.out.println("\n" + passed + " verificações passaram, " + failed + " falharam.");
        System.exit(failed == 0 ? 0 : 1);
    }
}
