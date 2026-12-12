package com.xeque.app;

/**
 * Protocolo de texto da partida por Bluetooth (compatível com o app "Stock Heitor").
 * Uma mensagem por linha, campos separados por um espaço:
 *
 *   START <hostBrancas 0|1> <tc 0..3> <motor 0|1> <nome...>   anfitrião, ao conectar ou na revanche
 *   READY <motor 0|1> <nome...>                               convidado, em resposta ao START
 *   MOVE <uci> <ms>                                           quem jogou; ms = tempo que lhe sobrou
 *   RESIGN                                                    quem enviou desistiu
 *   FLAG                                                      o tempo de quem enviou acabou
 *
 * O formato não pode mudar: o outro app já está pronto.
 */
public final class Protocol {
    private Protocol() {}

    /** Controles de tempo: {base em ms, incremento em ms}, pelo índice tc. */
    public static final long[][] TIME_CONTROLS = {
        {180000, 2000},  // 0: Blitz 3+2
        {300000, 0},     // 1: Blitz 5+0
        {600000, 0},     // 2: Rápida 10+0
        {900000, 10000}, // 3: Rápida 15+10
    };
    public static final String[] TIME_CONTROL_NAMES = {"Blitz 3+2", "Blitz 5+0", "Rápida 10+0", "Rápida 15+10"};

    public static String start(boolean hostWhite, int tc, boolean engine, String name) {
        return "START " + (hostWhite ? 1 : 0) + " " + tc + " " + (engine ? 1 : 0) + " " + clean(name);
    }

    public static String ready(boolean engine, String name) {
        return "READY " + (engine ? 1 : 0) + " " + clean(name);
    }

    public static String move(String uci, long msLeft) {
        return "MOVE " + uci + " " + Math.max(0, msLeft);
    }

    public static final String RESIGN = "RESIGN";
    public static final String FLAG = "FLAG";

    /** Nome sem quebras de linha (o nome é o resto da linha). */
    static String clean(String name) {
        String n = name == null ? "" : name.replace('\r', ' ').replace('\n', ' ').trim();
        return n.isEmpty() ? "Xeque" : n;
    }

    /** Mensagem recebida, já separada em campos. */
    public static final class Message {
        public final String type;
        public final String[] fields;  // campos depois do tipo (sem o nome)
        public final String name;      // START/READY: resto da linha

        Message(String type, String[] fields, String name) {
            this.type = type;
            this.fields = fields;
            this.name = name;
        }
    }

    /** Separa a linha; devolve null se ela não tiver o formato esperado. */
    public static Message parse(String line) {
        if (line == null) return null;
        String l = line.trim();
        if (l.isEmpty()) return null;
        String[] p = l.split(" ", -1);
        try {
            switch (p[0]) {
                case "START": {
                    if (p.length < 4) return null;
                    int hw = Integer.parseInt(p[1]), tc = Integer.parseInt(p[2]), eng = Integer.parseInt(p[3]);
                    if ((hw != 0 && hw != 1) || tc < 0 || tc >= TIME_CONTROLS.length || (eng != 0 && eng != 1)) return null;
                    return new Message("START", new String[] {p[1], p[2], p[3]}, rest(p, 4));
                }
                case "READY": {
                    if (p.length < 2) return null;
                    int eng = Integer.parseInt(p[1]);
                    if (eng != 0 && eng != 1) return null;
                    return new Message("READY", new String[] {p[1]}, rest(p, 2));
                }
                case "MOVE": {
                    if (p.length != 3 || !p[1].matches("[a-h][1-8][a-h][1-8][qrbn]?")) return null;
                    Long.parseLong(p[2]);
                    return new Message("MOVE", new String[] {p[1], p[2]}, null);
                }
                case "RESIGN":
                case "FLAG":
                    return p.length == 1 ? new Message(p[0], new String[0], null) : null;
                default:
                    return null;
            }
        } catch (NumberFormatException e) {
            return null;
        }
    }

    private static String rest(String[] p, int from) {
        StringBuilder sb = new StringBuilder();
        for (int i = from; i < p.length; i++) {
            if (sb.length() > 0) sb.append(' ');
            sb.append(p[i]);
        }
        return sb.toString();
    }
}
