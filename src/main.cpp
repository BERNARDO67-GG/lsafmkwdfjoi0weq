#include <iostream>
#include <string>

#include "eval.h"
#include "search.h"
#include "tt.h"
#include "uci.h"

int main(int argc, char** argv) {
    init_bitboards();
    Position::init_zobrist();
    init_eval();
    search_init();
    TT.resize(64);

    if (argc > 1) {
        const std::string cmd = argv[1];
        if (cmd == "play") {
            play_terminal();
            return 0;
        }
        if (cmd == "test") return run_perft_suite() ? 0 : 1;
        if (cmd == "bench") {
            bench(argc > 2 ? std::stoi(argv[2]) : 10);
            return 0;
        }
        std::cout << "Uso: xeque [play | test | bench [profundidade]]\n"
                     "Sem argumentos, o motor fala o protocolo UCI pela entrada padrão.\n";
        return 0;
    }

    uci_loop();
    return 0;
}
