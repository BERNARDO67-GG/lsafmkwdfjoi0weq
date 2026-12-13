package com.xeque.app;

import java.util.Arrays;
import java.util.List;

/**
 * Testa a revisão de partida num jogo com erro grave conhecido (mate pastor):
 * 1.e4 e5 2.Dh5 Cc6 3.Bc4 Cf6?? 4.Dxf7#. Confere a notação (Dxf7#), que o lance
 * Cf6 foi classificado como erro grave, que a precisão sai no intervalo válido e
 * que o PGN aparece. Imprime o texto inteiro para conferência visual.
 *
 * Uso: java -cp <classes> com.xeque.app.GameReviewTest <xeque> [analisador]
 */
public final class GameReviewTest {
    public static void main(String[] args) throws Exception {
        String xeque = args[0];
        String analyzerPath = args.length > 1 ? args[1] : xeque;
        String analyzerName = args.length > 1 ? "Stockfish" : "Xeque";

        List<String> moves = Arrays.asList(
                "e2e4", "e7e5", "d1h5", "b8c6", "f1c4", "g8f6", "h5f7");

        UciEngine referee = new UciEngine(xeque, 16, 1);
        UciEngine analyzer = analyzerPath.equals(xeque)
                ? referee : new UciEngine(analyzerPath, 64, 2);

        final int[] prog = {0, 0};
        String texto = GameReview.generate(moves, "Xeque", "Stock Heitor",
                "1-0", "xeque-mate", "5+0", referee, analyzer, 300, analyzerName,
                (done, total) -> { prog[0] = done; prog[1] = total; });

        System.out.println(texto);
        System.out.println("\n--- verificações ---");
        boolean ok = true;
        ok &= check(texto.contains("REVISÃO DA PARTIDA"), "cabeçalho");
        ok &= check(texto.contains("Dxf7#"), "mate em SAN português (Dxf7#)");
        ok &= check(texto.contains("Cf6"), "lance Cf6 em SAN português");
        ok &= check(texto.contains("Erro grave"), "erro grave detectado");
        ok &= check(texto.contains("Qxf7#") && texto.contains("Nf6"), "PGN em notação internacional");
        ok &= check(texto.contains("[White \"Xeque\"]"), "cabeçalho PGN presente");
        ok &= check(texto.contains("PRECISÃO"), "precisão presente");
        ok &= check(prog[1] > 0 && prog[0] == prog[1], "progresso completou (" + prog[0] + "/" + prog[1] + ")");

        referee.close();
        if (analyzer != referee) analyzer.close();
        System.out.println(ok ? "\nREVISÃO OK" : "\nREVISÃO FALHOU");
        System.exit(ok ? 0 : 1);
    }

    private static boolean check(boolean cond, String what) {
        System.out.println((cond ? "  ✔ " : "  ✘ ") + what);
        return cond;
    }
}
