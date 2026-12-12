// Perft (contagem de nós) para validar a geração de lances, e bench de velocidade.

#include <chrono>
#include <iostream>

#include "search.h"
#include "tt.h"

U64 perft(Position& pos, int depth) {
    if (depth == 0) return 1;
    MoveList list;
    pos.gen_moves(list);
    U64 n = 0;
    for (int i = 0; i < list.count; i++) {
        if (pos.make_move(list.moves[i])) {
            n += perft(pos, depth - 1);
            pos.unmake_move(list.moves[i]);
        }
    }
    return n;
}

void perft_divide(Position& pos, int depth) {
    auto t0 = std::chrono::steady_clock::now();
    MoveList list;
    pos.gen_legal(list);
    U64 total = 0;
    for (int i = 0; i < list.count; i++) {
        pos.make_move(list.moves[i]);
        U64 n = depth > 1 ? perft(pos, depth - 1) : 1;
        pos.unmake_move(list.moves[i]);
        std::cout << move_to_uci(list.moves[i]) << ": " << n << "\n";
        total += n;
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "\nTotal: " << total << " nós em " << ms << " ms\n" << std::flush;
}

bool run_perft_suite() {
    struct Test { const char* fen; int depth; U64 expected; };
    const Test tests[] = {
        {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 5, 4865609ULL},
        {"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 4, 4085603ULL},
        {"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 5, 674624ULL},
        {"r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 4, 422333ULL},
        {"rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 4, 2103487ULL},
        {"r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 4, 3894594ULL},
    };
    bool ok = true;
    U64 totalNodes = 0;
    auto t0 = std::chrono::steady_clock::now();
    for (const auto& t : tests) {
        Position pos;
        pos.set_fen(t.fen);
        U64 n = perft(pos, t.depth);
        totalNodes += n;
        bool pass = n == t.expected;
        ok &= pass;
        std::cout << (pass ? "[OK]    " : "[FALHA] ") << "perft(" << t.depth << ") = " << n
                  << " (esperado " << t.expected << ")  " << t.fen << "\n" << std::flush;
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "\n" << (ok ? "Todos os testes passaram" : "Há testes falhando") << " — " << totalNodes
              << " nós em " << ms << " ms (" << (ms ? totalNodes / ms * 1000 : 0) << " nós/s)\n";
    return ok;
}

void bench(int depth) {
    const char* fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
        "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4",
        "6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1",
    };
    U64 total = 0;
    auto t0 = std::chrono::steady_clock::now();
    for (const char* f : fens) {
        Position pos;
        pos.set_fen(f);
        search_clear();
        SearchLimits lim;
        lim.depth = depth;
        g_stop = false;
        SearchResult r = search_position(pos, lim, false);
        total += r.nodes;
        std::cout << "profundidade " << r.depth << "  melhor " << move_to_uci(r.best) << "  placar "
                  << score_to_string(r.score) << "  nós " << r.nodes << "   " << f << "\n" << std::flush;
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "\nTotal: " << total << " nós em " << ms << " ms (" << (ms ? total * 1000 / ms : 0) << " nós/s)\n";
}
