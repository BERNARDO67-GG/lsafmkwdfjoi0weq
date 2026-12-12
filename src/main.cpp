#include <iostream>
#include <string>
#include <vector>

#include "eval.h"
#include "nnue.h"
#include "search.h"
#include "tt.h"
#include "uci.h"

void datagen(const std::string& out, int games, unsigned long long seed, long long nodes);
void tune(const std::string& out, int epochs, const std::vector<std::string>& files);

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
        if (cmd == "datagen" && argc >= 6) {
            TT.resize(16);
            datagen(argv[2], std::stoi(argv[3]), std::stoull(argv[4]), std::stoll(argv[5]));
            return 0;
        }
        if (cmd == "tune" && argc >= 5) {
            nnue::enabled = false;  // o ajuste é da avaliação clássica
            tune(argv[2], std::stoi(argv[3]), std::vector<std::string>(argv + 4, argv + argc));
            return 0;
        }
        std::cout << "Uso: xeque [play | test | bench [profundidade]]\n"
                     "     xeque datagen <saída> <partidas> <semente> <nós por lance>\n"
                     "     xeque tune <weights.inc> <épocas> <dados...>\n"
                     "Sem argumentos, o motor fala o protocolo UCI pela entrada padrão.\n";
        return 0;
    }

    uci_loop();
    return 0;
}
