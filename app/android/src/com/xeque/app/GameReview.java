package com.xeque.app;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Revisão de partida estilo chess.com, gerada como texto (para a pessoa copiar e
 * enviar). Analisa lance a lance com um motor (de preferência o Stockfish) e
 * classifica cada lance: Brilhante, Melhor, Bom, Imprecisão, Erro, Erro grave e
 * Chance perdida. Calcula a precisão (%) de cada lado, lista os momentos-chave e
 * monta o PGN. O Xeque é usado de árbitro (lances legais e fim de partida); o
 * tabuleiro em Java (ChessBoard) reconstrói a posição para a notação e o material.
 */
public final class GameReview {
    public interface Progress {
        void onProgress(int done, int total);
    }

    public enum Tag {
        BRILHANTE("Brilhante", "!!"),
        MELHOR("Melhor", ""),
        BOM("Bom", ""),
        IMPRECISAO("Imprecisão", "?!"),
        ERRO("Erro", "?"),
        BLUNDER("Erro grave", "??"),
        PERDIDA("Chance perdida", "?!");

        final String nome, simbolo;
        Tag(String nome, String simbolo) { this.nome = nome; this.simbolo = simbolo; }
    }

    private static final double LN = 0.00368208;  // constante do win% (Lichess)

    /** Converte a avaliação (centésimos de peão, de quem joga) em chance de vitória 0..100. */
    private static double winPct(int cp) {
        if (cp >= 100000 - 2000) return 100;   // mate a favor
        if (cp <= -(100000 - 2000)) return 0;  // mate contra
        return 100.0 / (1.0 + Math.exp(-LN * cp));
    }

    /** Precisão de um lance, pela queda de chance de vitória (fórmula do Lichess). */
    private static double accuracyOf(double drop) {
        double a = 103.1668 * Math.exp(-0.04354 * drop) - 3.1669;
        return Math.max(0, Math.min(100, a));
    }

    private static String evalText(int cpWhitePov, boolean mate, int mateInWhitePov) {
        if (mate) return mateInWhitePov > 0 ? "M" + mateInWhitePov : "-M" + (-mateInWhitePov);
        double p = cpWhitePov / 100.0;
        return String.format(Locale.US, "%+.1f", p);
    }

    /**
     * Gera o texto da revisão. 'moves' são os lances em UCI; 'referee' é o Xeque
     * (lances legais e status); 'analyzer' é o motor que avalia (Stockfish ou o
     * próprio Xeque); 'movetimeMs' é o tempo por posição. 'progress' pode ser null.
     */
    public static String generate(List<String> moves, String whiteName, String blackName,
                                  String result, String reason, String tcLabel,
                                  UciEngine referee, UciEngine analyzer, long movetimeMs,
                                  String analyzerName, Progress progress) throws IOException {
        int n = moves.size();

        // Reconstrói as posições e pega, de cada uma, os lances legais e o status.
        ChessBoard[] board = new ChessBoard[n + 1];
        board[0] = new ChessBoard();
        for (int k = 0; k < n; k++) {
            board[k + 1] = board[k].copy();
            board[k + 1].apply(moves.get(k));
        }
        @SuppressWarnings("unchecked")
        List<String>[] legal = new List[n + 1];
        String[] status = new String[n + 1];
        List<String> pos = new ArrayList<>();
        for (int j = 0; j <= n; j++) {
            if (j > 0) pos.add(moves.get(j - 1));
            referee.setPosition(pos);
            status[j] = referee.status();
            legal[j] = status[j].equals("playing") ? referee.legalMoves() : new ArrayList<>();
        }

        // Analisa cada posição não-terminal.
        UciEngine.Analysis[] an = new UciEngine.Analysis[n + 1];
        int total = 0;
        for (int j = 0; j <= n; j++) if (status[j].equals("playing")) total++;
        int done = 0;
        pos = new ArrayList<>();
        for (int j = 0; j <= n; j++) {
            if (j > 0) pos.add(moves.get(j - 1));
            if (!status[j].equals("playing")) continue;
            analyzer.setPosition(pos);
            an[j] = analyzer.analyzeMovetime(movetimeMs);
            done++;
            if (progress != null) progress.onProgress(done, total);
        }

        // Classifica cada lance.
        int[] cntW = new int[Tag.values().length], cntB = new int[Tag.values().length];
        double accSumW = 0, accSumB = 0; int accNW = 0, accNB = 0;
        Tag[] tags = new Tag[n];
        String[] sanArr = new String[n];   // em português, para a pessoa ler
        String[] pgnArr = new String[n];    // em inglês, para o PGN
        String[] detail = new String[n];
        double[] swing = new double[n];  // variação de chance de vitória (para momentos-chave)

        for (int k = 0; k < n; k++) {
            boolean moverWhite = (k % 2 == 0);
            boolean mate = status[k + 1].equals("checkmate");
            boolean check = board[k + 1].inCheck(!moverWhite);
            sanArr[k] = board[k].san(moves.get(k), legal[k], mate, check, true);
            pgnArr[k] = board[k].san(moves.get(k), legal[k], mate, check, false);

            // Sem análise (posição terminal já na vez seguinte): ainda dá para o SAN,
            // mas não classificamos (raro: só se o motor não rodou). Marca como Melhor.
            if (an[k] == null) { tags[k] = Tag.MELHOR; continue; }

            double bestWin = winPct(an[k].cp);  // do ponto de vista de quem joga
            double playedWin;
            if (an[k + 1] != null) {
                playedWin = 100 - winPct(an[k + 1].cp);           // vira para o nosso ponto de vista
            } else {
                // posição seguinte terminal
                if (status[k + 1].equals("checkmate")) playedWin = 100;      // demos mate
                else playedWin = 50;                                          // empate (afogamento etc.)
            }
            double drop = Math.max(0, bestWin - playedWin);
            swing[k] = drop;

            boolean isTop = moves.get(k).equals(an[k].best);

            // Sacrifício? material líquido (nosso − do adversário) cai depois do nosso
            // lance e da melhor resposta, mas a avaliação continua boa.
            boolean sacrifice = false;
            if (an[k + 1] != null && an[k + 1].best != null && an[k + 1].best.length() >= 4) {
                int netBefore = board[k].material(moverWhite) - board[k].material(!moverWhite);
                ChessBoard after = board[k + 1].copy();
                try { after.apply(an[k + 1].best); } catch (RuntimeException ignored) {}
                int netAfter = after.material(moverWhite) - after.material(!moverWhite);
                sacrifice = (netBefore - netAfter) >= 2;
            }

            Tag tag;
            if ((isTop || drop <= 2) && sacrifice && playedWin >= 55 && bestWin <= 92) {
                tag = Tag.BRILHANTE;
            } else if (bestWin >= 80 && playedWin < 60 && drop >= 12) {
                tag = Tag.PERDIDA;
            } else if (isTop || drop <= 2) {
                tag = Tag.MELHOR;
            } else if (drop <= 5) {
                tag = Tag.BOM;
            } else if (drop <= 10) {
                tag = Tag.IMPRECISAO;
            } else if (drop <= 20) {
                tag = Tag.ERRO;
            } else {
                tag = Tag.BLUNDER;
            }
            tags[k] = tag;

            double acc = accuracyOf(drop);
            if (moverWhite) { cntW[tag.ordinal()]++; accSumW += acc; accNW++; }
            else { cntB[tag.ordinal()]++; accSumB += acc; accNB++; }

            // Detalhe dos lances que valem revisar.
            if (tag == Tag.IMPRECISAO || tag == Tag.ERRO || tag == Tag.BLUNDER
                    || tag == Tag.PERDIDA || tag == Tag.BRILHANTE) {
                int sign = moverWhite ? 1 : -1;
                String evBefore = evalText(sign * an[k].cp, an[k].mate, sign * an[k].mateIn);
                String evAfter;
                if (an[k + 1] != null) {
                    // avaliação da posição resultante, em ponto de vista das brancas
                    int signNext = (k + 1) % 2 == 0 ? 1 : -1;
                    evAfter = evalText(signNext * an[k + 1].cp, an[k + 1].mate, signNext * an[k + 1].mateIn);
                } else {
                    evAfter = status[k + 1].equals("checkmate") ? (moverWhite ? "mate" : "mate") : "=";
                }
                String rec = "";
                if (!isTop && an[k].best != null && an[k].best.length() >= 4) {
                    ChessBoard rb = board[k].copy();
                    boolean recCheck = false;
                    try { rb.apply(an[k].best); recCheck = rb.inCheck(rb.whiteToMove()); } catch (RuntimeException ignored) {}
                    String recSan = board[k].san(an[k].best, legal[k], false, recCheck, true);
                    rec = "  O melhor era " + recSan + ".";
                }
                String quem = moverWhite ? "brancas" : "pretas";
                int numero = k / 2 + 1;
                detail[k] = "Lance " + numero + " (" + quem + "): " + sanArr[k]
                        + " — " + tag.nome + ". Avaliação " + evBefore + " → " + evAfter + "." + rec;
            }
        }

        return render(moves, whiteName, blackName, result, reason, tcLabel, analyzerName,
                movetimeMs, sanArr, pgnArr, tags, detail, swing, cntW, cntB,
                accNW > 0 ? accSumW / accNW : 100, accNB > 0 ? accSumB / accNB : 100);
    }

    private static String render(List<String> moves, String whiteName, String blackName,
                                 String result, String reason, String tcLabel, String analyzerName,
                                 long movetimeMs, String[] sanArr, String[] pgnArr, Tag[] tags,
                                 String[] detail, double[] swing, int[] cntW, int[] cntB,
                                 double accW, double accB) {
        int n = moves.size();
        StringBuilder sb = new StringBuilder();
        sb.append("═══ REVISÃO DA PARTIDA — Xeque ═══\n");
        sb.append("Brancas: ").append(whiteName).append("   |   Pretas: ").append(blackName).append("\n");
        sb.append("Resultado: ").append(result);
        if (reason != null && !reason.isEmpty()) sb.append(" (").append(reason).append(")");
        sb.append("\n");
        if (tcLabel != null && !tcLabel.isEmpty()) sb.append("Ritmo: ").append(tcLabel).append("\n");
        sb.append("Análise: ").append(analyzerName).append(", ")
          .append(String.format(Locale.US, "%.1f", movetimeMs / 1000.0)).append(" s por lance\n\n");

        sb.append("PRECISÃO\n");
        sb.append(String.format(Locale.US, "  Brancas: %.1f%%   Pretas: %.1f%%\n\n", accW, accB));

        sb.append("RESUMO DE LANCES\n");
        sb.append(String.format("  %-16s %7s %7s\n", "", "Brancas", "Pretas"));
        for (Tag t : Tag.values())
            if (cntW[t.ordinal()] > 0 || cntB[t.ordinal()] > 0)
                sb.append(String.format("  %-16s %7d %7d\n", t.nome, cntW[t.ordinal()], cntB[t.ordinal()]));
        sb.append("\n");

        // Momentos-chave: as 3 maiores viradas de chance de vitória.
        Integer[] idx = new Integer[n];
        for (int i = 0; i < n; i++) idx[i] = i;
        java.util.Arrays.sort(idx, (a, b) -> Double.compare(swing[b], swing[a]));
        List<String> key = new ArrayList<>();
        for (int i = 0; i < n && key.size() < 3; i++) {
            int k = idx[i];
            if (swing[k] < 10) break;  // nada marcante
            if (detail[k] != null) key.add("  • " + detail[k]);
        }
        if (!key.isEmpty()) {
            sb.append("MOMENTOS-CHAVE\n");
            for (String s : key) sb.append(s).append("\n");
            sb.append("\n");
        }

        // Lances para revisar (todos os notáveis, em ordem).
        boolean anyDetail = false;
        for (int k = 0; k < n; k++) if (detail[k] != null) { anyDetail = true; break; }
        if (anyDetail) {
            sb.append("LANCES PARA REVISAR\n");
            for (int k = 0; k < n; k++) if (detail[k] != null) sb.append("  ").append(detail[k]).append("\n");
            sb.append("\n");
        }

        // Lances da partida em português, com os símbolos de classificação.
        sb.append("LANCES DA PARTIDA\n");
        StringBuilder pt = new StringBuilder("  ");
        for (int k = 0; k < n; k++) {
            if (k % 2 == 0) pt.append(k / 2 + 1).append(". ");
            pt.append(sanArr[k]).append(tags[k] != null ? tags[k].simbolo : "").append(" ");
            if (pt.length() > 70) { sb.append(pt).append("\n"); pt.setLength(0); pt.append("  "); }
        }
        if (pt.toString().trim().length() > 0) sb.append(pt).append("\n");
        sb.append("  (!! brilhante  ?! imprecisão  ? erro  ?? erro grave)\n\n");

        // Movetext com símbolos (serve de PGN). Notação internacional (K Q R B N).
        sb.append("PGN (notação internacional, para análise)\n");
        sb.append("[Event \"Xeque\"]\n");
        sb.append("[White \"").append(pgnTag(whiteName)).append("\"]\n");
        sb.append("[Black \"").append(pgnTag(blackName)).append("\"]\n");
        sb.append("[Result \"").append(result).append("\"]\n\n");
        StringBuilder line = new StringBuilder();
        for (int k = 0; k < n; k++) {
            if (k % 2 == 0) line.append(k / 2 + 1).append(". ");
            line.append(pgnArr[k]).append(tags[k] != null ? tags[k].simbolo : "").append(" ");
            if (line.length() > 72) { sb.append(line).append("\n"); line.setLength(0); }
        }
        line.append(result);
        sb.append(line).append("\n");
        return sb.toString();
    }

    private static String pgnTag(String s) {
        return s == null ? "?" : s.replace("\"", "'");
    }
}
