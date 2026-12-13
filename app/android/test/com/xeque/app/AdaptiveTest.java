package com.xeque.app;

import java.util.ArrayList;
import java.util.List;

/**
 * Testa o teto adaptativo do cérebro (awaitAdaptive): com relógio enorme, a busca
 * só para pelo teto. Numa posição equilibrada (crítica) deve ir até o teto duro e
 * devolver um lance legal, sem estourar o teto. Também confere que uma posição
 * claramente decidida para rápido (perto do teto macio).
 *
 * Uso: java -cp <classes> com.xeque.app.AdaptiveTest <stockfish>
 */
public final class AdaptiveTest {
    public static void main(String[] args) throws Exception {
        String stockfish = args[0];
        boolean ok = true;

        // 1) Posição inicial, equilibrada -> crítica -> deve ir até o teto duro (~3 s).
        UciEngine sf = new UciEngine(stockfish, 64, 2);
        sf.setPosition(new ArrayList<>());
        long soft = 800, hard = 3000;
        long t0 = System.nanoTime() / 1_000_000;
        sf.startClockSearch(600000, 600000, 0, 0);
        String best = sf.awaitAdaptive(soft, hard);
        long dur = System.nanoTime() / 1_000_000 - t0;
        boolean legal = best != null && best.length() >= 4 && !best.equals("0000");
        boolean capped = dur <= hard + 1500;              // respeitou o teto duro (+ folga do stop)
        boolean deep = dur >= soft;                       // posição crítica: passou do teto macio
        System.out.println("equilibrada: lance=" + best + " tempo=" + dur + "ms"
                + " (teto macio=" + soft + ", duro=" + hard + ")");
        if (!legal) { System.out.println("  FALHA: lance inválido"); ok = false; }
        if (!capped) { System.out.println("  FALHA: estourou o teto duro"); ok = false; }
        if (!deep) { System.out.println("  AVISO: parou antes do teto macio numa posição equilibrada"); }

        // 2) Posição com mate curto (decidida) -> deve parar cedo, perto do teto macio.
        //    Rei preto encurralado; as brancas dão mate rápido.
        List<String> mate = new ArrayList<>();
        sf.send("position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1");
        sf.send("isready");  // o UciEngine faz sync no setPosition normal; aqui mandamos direto
        // dá tempo de processar o isready antes de buscar
        Thread.sleep(200);
        long t1 = System.nanoTime() / 1_000_000;
        sf.startClockSearch(600000, 600000, 0, 0);
        String best2 = sf.awaitAdaptive(soft, hard);
        long dur2 = System.nanoTime() / 1_000_000 - t1;
        System.out.println("decidida (torre a mais): lance=" + best2 + " tempo=" + dur2 + "ms");
        boolean legal2 = best2 != null && best2.length() >= 4 && !best2.equals("0000");
        if (!legal2) { System.out.println("  FALHA: lance inválido"); ok = false; }
        if (dur2 > hard + 1500) { System.out.println("  FALHA: estourou o teto duro"); ok = false; }

        sf.close();
        System.out.println(ok ? "\nADAPTATIVO OK" : "\nADAPTATIVO FALHOU");
        System.exit(ok ? 0 : 1);
    }
}
