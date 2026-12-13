package com.xeque.app;

import java.util.List;

/**
 * Tabuleiro de xadrez em Java puro (sem depender do Android nem do motor), só o
 * suficiente para a revisão de partida: aplicar lances em UCI, gerar a notação
 * SAN (com desambiguação e sufixo de xeque), contar material e dizer se um rei
 * está atacado. A legalidade e o fim de partida continuam a cargo do motor Xeque;
 * aqui só reconstruímos a posição para descrever os lances.
 *
 * Casas: 0 = a1, 7 = h1, 56 = a8, 63 = h8. coluna = casa % 8, linha = casa / 8.
 * Peças: 'P' 'N' 'B' 'R' 'Q' 'K' brancas, minúsculas pretas, '.' vazio.
 */
public final class ChessBoard {
    private final char[] sq = new char[64];
    private boolean whiteToMove = true;
    private boolean cwK = true, cwQ = true, cbK = true, cbQ = true;  // direitos de roque
    private int ep = -1;  // casa de en passant, ou -1

    public ChessBoard() {
        String back = "RNBQKBNR";
        for (int f = 0; f < 8; f++) {
            sq[f] = back.charAt(f);
            sq[8 + f] = 'P';
            for (int r = 2; r < 6; r++) sq[r * 8 + f] = '.';
            sq[48 + f] = 'p';
            sq[56 + f] = Character.toLowerCase(back.charAt(f));
        }
    }

    private ChessBoard(ChessBoard o) {
        System.arraycopy(o.sq, 0, sq, 0, 64);
        whiteToMove = o.whiteToMove;
        cwK = o.cwK; cwQ = o.cwQ; cbK = o.cbK; cbQ = o.cbQ;
        ep = o.ep;
    }

    public ChessBoard copy() {
        return new ChessBoard(this);
    }

    public boolean whiteToMove() {
        return whiteToMove;
    }

    public char pieceAt(int s) {
        return sq[s];
    }

    private static int sqOf(String uci, int i) {
        return (uci.charAt(i + 1) - '1') * 8 + (uci.charAt(i) - 'a');
    }

    private static boolean white(char p) {
        return p >= 'A' && p <= 'Z';
    }

    private static int value(char p) {
        switch (Character.toUpperCase(p)) {
            case 'P': return 1;
            case 'N': case 'B': return 3;
            case 'R': return 5;
            case 'Q': return 9;
            default: return 0;  // rei não conta
        }
    }

    /** Material total de um lado (peão 1, cavalo/bispo 3, torre 5, dama 9). */
    public int material(boolean forWhite) {
        int m = 0;
        for (char p : sq)
            if (p != '.' && white(p) == forWhite) m += value(p);
        return m;
    }

    /** Aplica um lance em UCI (ex.: e2e4, e7e8q, e1g1 roque). Assume que é legal. */
    public void apply(String uci) {
        int from = sqOf(uci, 0), to = sqOf(uci, 2);
        char piece = sq[from];
        boolean isWhite = white(piece);
        char up = Character.toUpperCase(piece);
        boolean capture = sq[to] != '.';

        // En passant: peão vai para a casa de ep e a captura é "no ar"
        if (up == 'P' && to == ep && sq[to] == '.') {
            sq[to - (isWhite ? 8 : -8)] = '.';
            capture = true;
        }

        // Roque: move também a torre
        if (up == 'K' && Math.abs(to - from) == 2) {
            int rank = from - (from % 8);
            if (to > from) { sq[rank + 5] = sq[rank + 7]; sq[rank + 7] = '.'; }  // lado do rei
            else { sq[rank + 3] = sq[rank]; sq[rank] = '.'; }                     // lado da dama
        }

        // Move a peça (com promoção, se houver)
        char moved = piece;
        if (up == 'P' && uci.length() == 5) {
            char pr = Character.toUpperCase(uci.charAt(4));
            moved = isWhite ? pr : Character.toLowerCase(pr);
        }
        sq[to] = moved;
        sq[from] = '.';

        // Direitos de roque: rei ou torre que saem, ou torre capturada
        if (up == 'K') { if (isWhite) { cwK = cwQ = false; } else { cbK = cbQ = false; } }
        if (from == 0 || to == 0) cwQ = false;
        if (from == 7 || to == 7) cwK = false;
        if (from == 56 || to == 56) cbQ = false;
        if (from == 63 || to == 63) cbK = false;

        // Casa de en passant: só num avanço duplo de peão
        ep = (up == 'P' && Math.abs(to - from) == 16) ? (from + to) / 2 : -1;

        whiteToMove = !whiteToMove;
        // 'capture' calculado acima fica disponível para quem precisar via wasCapture
        lastWasCapture = capture;
    }

    private boolean lastWasCapture;

    /** Diz se a casa s é atacada por peças do lado byWhite (ignora cravadas). */
    public boolean isAttacked(int s, boolean byWhite) {
        int f = s % 8, r = s / 8;
        // Peões
        if (byWhite) {
            if (f > 0 && r > 0 && sq[s - 9] == 'P') return true;
            if (f < 7 && r > 0 && sq[s - 7] == 'P') return true;
        } else {
            if (f > 0 && r < 7 && sq[s + 7] == 'p') return true;
            if (f < 7 && r < 7 && sq[s + 9] == 'p') return true;
        }
        // Cavalos
        int[][] kn = {{1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2}};
        char N = byWhite ? 'N' : 'n';
        for (int[] d : kn) {
            int nf = f + d[0], nr = r + d[1];
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8 && sq[nr * 8 + nf] == N) return true;
        }
        // Rei
        char K = byWhite ? 'K' : 'k';
        for (int df = -1; df <= 1; df++)
            for (int dr = -1; dr <= 1; dr++) {
                if (df == 0 && dr == 0) continue;
                int nf = f + df, nr = r + dr;
                if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8 && sq[nr * 8 + nf] == K) return true;
            }
        // Deslizantes: torre/dama nas retas, bispo/dama nas diagonais
        char R = byWhite ? 'R' : 'r', B = byWhite ? 'B' : 'b', Q = byWhite ? 'Q' : 'q';
        int[][] straight = {{1,0},{-1,0},{0,1},{0,-1}};
        int[][] diag = {{1,1},{1,-1},{-1,1},{-1,-1}};
        if (ray(f, r, straight, R, Q)) return true;
        if (ray(f, r, diag, B, Q)) return true;
        return false;
    }

    private boolean ray(int f, int r, int[][] dirs, char p1, char p2) {
        for (int[] d : dirs) {
            int nf = f + d[0], nr = r + d[1];
            while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                char c = sq[nr * 8 + nf];
                if (c != '.') {
                    if (c == p1 || c == p2) return true;
                    break;
                }
                nf += d[0]; nr += d[1];
            }
        }
        return false;
    }

    private int kingSquare(boolean forWhite) {
        char k = forWhite ? 'K' : 'k';
        for (int i = 0; i < 64; i++) if (sq[i] == k) return i;
        return -1;
    }

    /** O rei do lado indicado está em xeque? */
    public boolean inCheck(boolean forWhite) {
        int ks = kingSquare(forWhite);
        return ks >= 0 && isAttacked(ks, !forWhite);
    }

    private static String sqName(int s) {
        return "" + (char) ('a' + s % 8) + (char) ('1' + s / 8);
    }

    /** Letra da peça em inglês (PGN padrão): K Q R B N. */
    private static char enLetter(char up) {
        return up;
    }

    /** Letra da peça em português: R D T B C (rei, dama, torre, bispo, cavalo). */
    private static char ptLetter(char up) {
        switch (up) {
            case 'K': return 'R';
            case 'Q': return 'D';
            case 'R': return 'T';
            case 'B': return 'B';
            case 'N': return 'C';
            default: return up;
        }
    }

    /** SAN em inglês (para o PGN). */
    public String san(String uci, List<String> legal, boolean mate, boolean check) {
        return san(uci, legal, mate, check, false);
    }

    /**
     * Notação SAN do lance uci nesta posição. 'legal' é a lista de lances legais
     * (em UCI) desta posição, usada para desambiguar. 'mate' e 'check' indicam o
     * sufixo (# ou +); quem chama sabe disso pelo motor depois de aplicar o lance.
     * 'pt' = true usa as letras em português (D C B T R) para a pessoa ler.
     */
    public String san(String uci, List<String> legal, boolean mate, boolean check, boolean pt) {
        int from = sqOf(uci, 0), to = sqOf(uci, 2);
        char piece = sq[from];
        char up = Character.toUpperCase(piece);
        String suffix = mate ? "#" : (check ? "+" : "");

        if (up == 'K' && Math.abs(to - from) == 2)
            return (to > from ? "O-O" : "O-O-O") + suffix;

        boolean capture = sq[to] != '.' || (up == 'P' && to == ep);
        StringBuilder sb = new StringBuilder();
        if (up == 'P') {
            if (capture) sb.append((char) ('a' + from % 8)).append('x');
            sb.append(sqName(to));
            if (uci.length() == 5) sb.append('=').append(pt ? ptLetter(Character.toUpperCase(uci.charAt(4)))
                                                              : Character.toUpperCase(uci.charAt(4)));
        } else {
            sb.append(pt ? ptLetter(up) : enLetter(up));
            sb.append(disambig(from, to, piece, legal));
            if (capture) sb.append('x');
            sb.append(sqName(to));
        }
        return sb.append(suffix).toString();
    }

    /** Parte de desambiguação (coluna, linha ou as duas) para peças iguais. */
    private String disambig(int from, int to, char piece, List<String> legal) {
        boolean other = false, sameFile = false, sameRank = false;
        for (String mv : legal) {
            int mf = sqOf(mv, 0), mt = sqOf(mv, 2);
            if (mf == from || mt != to) continue;
            if (sq[mf] != piece) continue;  // mesmo tipo e cor
            other = true;
            if (mf % 8 == from % 8) sameFile = true;
            if (mf / 8 == from / 8) sameRank = true;
        }
        if (!other) return "";
        if (!sameFile) return "" + (char) ('a' + from % 8);
        if (!sameRank) return "" + (char) ('1' + from / 8);
        return sqName(from);
    }
}
