package com.xeque.app;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;

/**
 * Uma partida por Bluetooth com o protocolo do Stock Heitor (ver Protocol).
 * Não depende do Android: recebe linhas (onLine), envia linhas (Sender) e avisa a
 * tela (Listener). O motor UCI joga quando é a nossa vez e o lado local é motor;
 * se o lado local é uma pessoa, a tela chama localMove.
 *
 * Regras: posição inicial normal; cada lado tem o próprio relógio e, ao receber
 * MOVE, o relógio do adversário vira o valor recebido; todo MOVE é validado
 * (legal e na vez certa) e ignorado se não for; fim de partida é detectado aqui.
 */
public final class MatchSession {
    public interface Sender {
        void send(String line);
    }

    public interface Listener {
        void onLog(boolean outgoing, String line);
        void onStart(boolean localWhite, int tc, boolean localEngine, String opponentName, boolean opponentEngine);
        void onMove(String uci, boolean byLocal, long whiteMs, long blackMs, boolean whiteToMove);
        /** result: "win", "loss", "draw" ou "aborted" (do ponto de vista local). */
        void onEnd(String result, String reason);
        void onIgnored(String line, String why);
    }

    private enum Phase { IDLE, WAIT_READY, PLAYING, OVER }

    private final boolean host;
    private final UciEngine engine;  // juiz: valida lances e detecta fim (sempre o Xeque)
    private UciEngine brain;         // cérebro opcional (Stockfish): só escolhe o lance
    private boolean pondering;       // o cérebro está pensando no tempo do adversário
    private String ponderPredict;    // lance previsto do adversário que estamos ponderando
    private final Sender out;
    private final Listener ui;
    private final boolean localEngine;
    private final String localName;
    private final long overheadMs;

    private Phase phase = Phase.IDLE;
    private boolean localWhite;
    private int tc;
    private long inc;
    private final long[] clock = new long[2];  // 0 = brancas, 1 = pretas
    private long turnStart;
    private static final long LATENCY_SLACK_MS = 1500;  // folga para a latência do Bluetooth
    private static final long FLAG_SLACK_MS = 5000;     // folga antes de declarar o tempo do adversário esgotado
    private final List<String> moves = new ArrayList<>();
    private List<String> legal = new ArrayList<>();
    private String status = "playing";
    private volatile int generation;
    private long minMoveMs;        // ritmo: tempo mínimo por lance do motor local (para dar para acompanhar)
    private long fixedMoveTimeMs;  // só para testes: tempo fixo por lance em vez do relógio
    private long testBaseMs = -1, testIncMs = -1;  // só para testes: relógio curto
    int ponderHits, ponderMisses;  // só para testes/diagnóstico: acertos e erros do ponder

    private final ExecutorService thinker = Executors.newSingleThreadExecutor();
    private final ScheduledExecutorService ticker = Executors.newSingleThreadScheduledExecutor();

    public MatchSession(boolean host, UciEngine engine, Sender out, Listener ui,
                        boolean localEngine, String localName, long overheadMs) {
        this.host = host;
        this.engine = engine;
        this.out = out;
        this.ui = ui;
        this.localEngine = localEngine;
        this.localName = Protocol.clean(localName);
        this.overheadMs = overheadMs;
        ticker.scheduleAtFixedRate(this::checkFlag, 100, 100, TimeUnit.MILLISECONDS);
    }

    /**
     * Define o motor que escolhe os lances (Stockfish). O Xeque continua de juiz.
     * Com cérebro, o motor pondera (pensa no tempo do adversário). Null = o Xeque joga.
     */
    public synchronized void setBrain(UciEngine brain) {
        this.brain = brain;
    }

    private static long now() {
        return System.nanoTime() / 1_000_000;
    }

    private void send(String line) {
        ui.onLog(true, line);
        out.send(line);
    }

    private boolean whiteToMove() {
        return moves.size() % 2 == 0;
    }

    private boolean localTurn() {
        return whiteToMove() == localWhite;
    }

    /** Anfitrião: começa uma partida (logo depois de conectar). */
    public synchronized void hostStart(boolean hostWhite, int timeControl) {
        if (!host) return;
        stopThinking();
        localWhite = hostWhite;
        tc = timeControl;
        phase = Phase.WAIT_READY;
        send(Protocol.start(hostWhite, timeControl, localEngine, localName));
    }

    /** Anfitrião: revanche na mesma conexão, com as cores trocadas. */
    public synchronized void rematch() {
        if (host && phase == Phase.OVER) hostStart(!localWhite, tc);
    }

    public synchronized void onLine(String line) {
        ui.onLog(false, line);
        Protocol.Message m = Protocol.parse(line);
        if (m == null) {
            ui.onIgnored(line, "formato desconhecido");
            return;
        }
        switch (m.type) {
            case "START":
                if (host) {
                    ui.onIgnored(line, "START só vem do anfitrião");
                    return;
                }
                stopThinking();
                localWhite = m.fields[0].equals("0");  // o anfitrião joga de brancas se 1
                tc = Integer.parseInt(m.fields[1]);
                send(Protocol.ready(localEngine, localName));
                begin(m.name, m.fields[2].equals("1"));
                break;
            case "READY":
                if (!host || phase != Phase.WAIT_READY) {
                    ui.onIgnored(line, "READY fora de hora");
                    return;
                }
                begin(m.name, m.fields[0].equals("1"));
                break;
            case "MOVE": {
                if (phase != Phase.PLAYING) {
                    ui.onIgnored(line, "não há partida em andamento");
                    return;
                }
                if (localTurn()) {
                    ui.onIgnored(line, "não é a vez do adversário");
                    return;
                }
                String uci = m.fields[0];
                if (!legal.contains(uci)) {
                    ui.onIgnored(line, "lance ilegal");
                    return;
                }
                // O relógio do adversário passa a ser o valor recebido, mas sem aceitar mais tempo
                // do que ele de fato tinha pela nossa medição (mais uma folga para a latência).
                int opp = localWhite ? 1 : 0;
                long measured = clock[opp] - (now() - turnStart) + inc + LATENCY_SLACK_MS;
                long reported = Long.parseLong(m.fields[1]);
                if (reported > measured) ui.onIgnored(line, "relógio enviado maior que o medido; usando o medido");
                clock[opp] = Math.max(0, Math.min(reported, measured));
                apply(uci, false);
                break;
            }
            case "RESIGN":
                if (phase == Phase.PLAYING) end("win", "o adversário desistiu");
                else ui.onIgnored(line, "não há partida em andamento");
                break;
            case "FLAG":
                if (phase == Phase.PLAYING) end("win", "o tempo do adversário acabou");
                else ui.onIgnored(line, "não há partida em andamento");
                break;
            default:
                break;
        }
    }

    private void begin(String opponentName, boolean opponentEngine) {
        generation++;
        moves.clear();
        clock[0] = clock[1] = testBaseMs >= 0 ? testBaseMs : Protocol.TIME_CONTROLS[tc][0];
        inc = testIncMs >= 0 ? testIncMs : Protocol.TIME_CONTROLS[tc][1];
        try {
            engine.newGame();
            refresh();
        } catch (IOException e) {
            phase = Phase.OVER;
            ui.onEnd("aborted", "erro no motor: " + e.getMessage());
            return;
        }
        phase = Phase.PLAYING;
        turnStart = now();
        ui.onStart(localWhite, tc, localEngine, opponentName, opponentEngine);
        think();
    }

    /** Lance do lado local (pessoa ou motor). Devolve false se não foi aceito. */
    public synchronized boolean localMove(String uci) {
        if (phase != Phase.PLAYING || !localTurn() || !legal.contains(uci)) return false;
        int me = localWhite ? 0 : 1;
        clock[me] -= now() - turnStart;
        if (clock[me] <= 0) {
            clock[me] = 0;
            flag();
            return false;
        }
        clock[me] += inc;
        send(Protocol.move(uci, clock[me]));
        apply(uci, true);
        return true;
    }

    private void apply(String uci, boolean byLocal) {
        moves.add(uci);
        try {
            refresh();
        } catch (IOException e) {
            end("aborted", "erro no motor: " + e.getMessage());
            return;
        }
        turnStart = now();
        ui.onMove(uci, byLocal, clock[0], clock[1], whiteToMove());
        switch (status) {
            case "playing":
                think();        // nossa vez: pensa e joga
                maybePonder();  // vez do adversário: pensa adiantado no tempo dele
                break;
            case "checkmate":
                end(byLocal ? "win" : "loss", "xeque-mate");
                break;
            case "stalemate":
                end("draw", "afogamento");
                break;
            case "fifty":
                end("draw", "regra dos 50 lances");
                break;
            case "repetition":
                end("draw", "repetição");
                break;
            default:
                end("draw", "material insuficiente");
                break;
        }
    }

    private void refresh() throws IOException {
        engine.setPosition(moves);
        legal = engine.legalMoves();
        status = engine.status();
    }

    private void think() {
        if (!localEngine || phase != Phase.PLAYING || !localTurn()) return;
        final int g = generation;
        final int me = localWhite ? 0 : 1;
        final long[] c = clock.clone();
        c[me] = Math.max(50, c[me] - overheadMs);  // margem pela latência do Bluetooth
        final long incNow = inc;
        final long t0 = turnStart, myClock = clock[me], minMs = minMoveMs;
        final UciEngine mind = brain != null ? brain : engine;
        // Teto adaptativo (só o cérebro): para no teto macio, a não ser que a posição
        // esteja crítica, e aí segue até o duro. Os tetos encolhem com o relógio curto.
        final long hardMs = Math.min(22000, Math.max(1500, myClock / 5));
        final long softMs = Math.min(6000, Math.max(700, hardMs / 3));
        // O cérebro já estava ponderando e o adversário jogou o lance previsto?
        final boolean hit = pondering && !moves.isEmpty()
                && moves.get(moves.size() - 1).equals(ponderPredict);
        final boolean wasPondering = pondering;
        pondering = false;
        thinker.execute(() -> {
            try {
                String best;
                if (hit) {
                    ponderHits++;
                    mind.ponderHit();                       // a busca do ponder vira a de verdade
                    best = mind.awaitAdaptive(softMs, hardMs);
                } else {
                    if (wasPondering) { ponderMisses++; mind.stopPonder(); }  // o ponder errou: descarta
                    if (mind != engine) mind.setPosition(moves);  // o Xeque já foi posicionado no refresh
                    if (fixedMoveTimeMs > 0) {
                        best = mind.goMovetime(fixedMoveTimeMs);
                    } else if (brain != null) {             // cérebro: relógio + teto adaptativo
                        mind.startClockSearch(c[0], c[1], incNow, incNow);
                        best = mind.awaitAdaptive(softMs, hardMs);
                    } else {                                // Xeque jogando sozinho: sem teto
                        best = mind.go(c[0], c[1], incNow, incNow);
                    }
                }
                // Ritmo lento: se achou o lance antes do mínimo, espera o resto,
                // sem nunca deixar menos de 5 s no relógio
                long elapsed = now() - t0;
                long wait = Math.min(minMs - elapsed, myClock - elapsed - 5000);
                while (wait > 0 && g == generation) {
                    Thread.sleep(Math.min(100, wait));
                    wait -= 100;
                }
                final String predict = mind.ponderMove();
                synchronized (MatchSession.this) {
                    if (g == generation && phase == Phase.PLAYING) {
                        ponderPredict = predict;
                        localMove(best);
                    }
                }
            } catch (IOException e) {
                synchronized (MatchSession.this) {
                    if (g == generation && phase == Phase.PLAYING) end("aborted", "erro no motor: " + e.getMessage());
                }
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        });
    }

    /** Depois do nosso lance, com o cérebro, começa a pensar no tempo do adversário. */
    private void maybePonder() {
        if (brain == null || !localEngine || phase != Phase.PLAYING || localTurn()) return;
        if (fixedMoveTimeMs > 0 || ponderPredict == null) return;
        final int me = localWhite ? 0 : 1;
        final long[] c = clock.clone();
        c[me] = Math.max(50, c[me] - overheadMs);
        try {
            List<String> pos = new ArrayList<>(moves);
            pos.add(ponderPredict);                   // supõe a resposta prevista do adversário
            brain.setPosition(pos);
            brain.startPonder(c[0], c[1], inc, inc);
            pondering = true;
        } catch (IOException e) {
            pondering = false;                        // sem ponder, a partida segue normal
        }
    }

    private void stopThinking() {
        generation++;
        if (pondering && brain != null) brain.stopPonder();
        pondering = false;
        ponderPredict = null;
        engine.stop();
        if (brain != null) brain.stop();
    }

    private synchronized void checkFlag() {
        if (phase != Phase.PLAYING) return;
        if (!localTurn()) {
            // Proteção: o adversário estourou o tempo pela nossa medição e não mandou FLAG
            int opp = localWhite ? 1 : 0;
            if (clock[opp] - (now() - turnStart) <= -FLAG_SLACK_MS) {
                clock[opp] = 0;
                end("win", "o tempo do adversário acabou (medido neste celular)");
            }
            return;
        }
        int me = localWhite ? 0 : 1;
        if (clock[me] - (now() - turnStart) <= 0) {
            clock[me] = 0;
            flag();
        }
    }

    private void flag() {
        send(Protocol.FLAG);
        end("loss", "seu tempo acabou");
    }

    public synchronized void resign() {
        if (phase != Phase.PLAYING) return;
        send(Protocol.RESIGN);
        end("loss", "você desistiu");
    }

    /** A conexão caiu: a partida em andamento termina. */
    public synchronized void connectionLost(String reason) {
        if (phase == Phase.PLAYING || phase == Phase.WAIT_READY) end("aborted", reason);
        phase = Phase.OVER;
    }

    private void end(String result, String reason) {
        stopThinking();
        phase = Phase.OVER;
        ui.onEnd(result, reason);
    }

    /** Ritmo: o motor local leva pelo menos este tempo por lance (0 = normal). */
    public synchronized void setMinMoveTime(long ms) {
        minMoveMs = Math.max(0, ms);
    }

    /** Só para testes: o motor pensa um tempo fixo por lance. */
    public synchronized void setFixedMoveTime(long ms) {
        fixedMoveTimeMs = ms;
    }

    /** Só para testes: relógio curto (base e incremento em ms) no lugar da tabela do protocolo. */
    public synchronized void setTestClock(long baseMs, long incMs) {
        testBaseMs = baseMs;
        testIncMs = incMs;
    }

    public synchronized boolean isHost() {
        return host;
    }

    public synchronized long[] clocks() {
        long[] c = clock.clone();
        if (phase == Phase.PLAYING) c[whiteToMove() ? 0 : 1] -= now() - turnStart;
        return c;
    }

    public void shutdown() {
        synchronized (this) {
            stopThinking();
            phase = Phase.OVER;
        }
        ticker.shutdownNow();
        thinker.shutdownNow();
    }
}
