// Protocolo UCI (Universal Chess Interface), usado por GUIs como
// Arena, Cute Chess, BanksiaGUI e pelo lichess-bot.

#include "uci.h"

#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>

#include "eval.h"
#include "nnue.h"
#include "search.h"
#include "tt.h"

namespace {

std::mutex ioMutex;

void set_position(Position& pos, std::istringstream& is) {
    std::string tok, fen;
    is >> tok;
    if (tok == "startpos") {
        fen = START_FEN;
        is >> tok;  // "moves" (se houver)
    } else if (tok == "fen") {
        while (is >> tok && tok != "moves") fen += tok + " ";
    } else {
        return;
    }
    if (!pos.set_fen(fen)) {
        uci_print("info string FEN invalida, usando a posicao inicial");
        pos.set_fen(START_FEN);
    }
    while (is >> tok) {
        Move m = pos.parse_move(tok);
        if (m == MOVE_NONE || !pos.make_move(m)) {
            uci_print("info string lance invalido: " + tok);
            break;
        }
    }
}

void print_help() {
    std::cout << "Xeque - motor de xadrez UCI\n"
                 "Comandos UCI: uci, isready, ucinewgame, position, go, stop, setoption, quit\n"
                 "Extras:\n"
                 "  d               mostra o tabuleiro\n"
                 "  eval            mostra a avaliacao estatica\n"
                 "  perft N         conta as posicoes ate a profundidade N (por lance)\n"
                 "  play            joga uma partida no terminal\n"
                 "  bench [N]       teste de velocidade com profundidade N\n"
              << std::flush;
}

}  // namespace

void uci_print(const std::string& s) {
    std::lock_guard<std::mutex> lock(ioMutex);
    std::cout << s << std::endl;
}

void uci_loop() {
    Position pos;
    std::thread searchThread;

    auto stop_search = [&]() {
        g_stop = true;
        if (searchThread.joinable()) searchThread.join();
    };

    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream is(line);
        std::string cmd;
        is >> cmd;

        if (cmd == "uci") {
            uci_print("id name Xeque 3.2");
            uci_print("id author Xeque");
            uci_print("option name Hash type spin default 64 min 1 max 4096");
            uci_print("option name Threads type spin default 1 min 1 max 256");
            uci_print("option name Clear Hash type button");
            uci_print(std::string("option name NNUE type check default ") + (nnue::enabled ? "true" : "false"));
            uci_print("option name EvalFile type string default <embutida>");
            uci_print("uciok");
        } else if (cmd == "isready") {
            uci_print("readyok");
        } else if (cmd == "ucinewgame") {
            stop_search();
            search_clear();
            pos.set_fen(START_FEN);
        } else if (cmd == "position") {
            stop_search();
            set_position(pos, is);
        } else if (cmd == "go") {
            stop_search();
            SearchLimits lim;
            std::string tok;
            bool perftMode = false;
            int perftDepth = 0;
            while (is >> tok) {
                if (tok == "wtime") is >> lim.wtime;
                else if (tok == "btime") is >> lim.btime;
                else if (tok == "winc") is >> lim.winc;
                else if (tok == "binc") is >> lim.binc;
                else if (tok == "movestogo") is >> lim.movestogo;
                else if (tok == "depth") is >> lim.depth;
                else if (tok == "nodes") is >> lim.nodes;
                else if (tok == "movetime") is >> lim.movetime;
                else if (tok == "infinite") lim.infinite = true;
                else if (tok == "perft") perftMode = true, is >> perftDepth;
            }
            if (perftMode) {
                perft_divide(pos, perftDepth);
                continue;
            }
            g_stop = false;
            searchThread = std::thread([pos, lim]() mutable { search_position(pos, lim, true); });
        } else if (cmd == "stop") {
            stop_search();
        } else if (cmd == "ponderhit") {
            // sem suporte a ponder
        } else if (cmd == "setoption") {
            stop_search();
            std::string tok, name, value;
            is >> tok;  // "name"
            while (is >> tok && tok != "value") name += (name.empty() ? "" : " ") + tok;
            is >> value;
            if (name == "Hash" && !value.empty()) TT.resize(std::stoul(value));
            else if (name == "Threads" && !value.empty()) search_set_threads(std::stoi(value));
            else if (name == "Clear Hash") search_clear();
            else if (name == "NNUE") {
                static bool loaded = nnue::enabled;
                nnue::enabled = loaded && value == "true";
                pos.refresh_accumulator();
            } else if (name == "EvalFile" && !value.empty() && value != "<embutida>") {
                if (!nnue::load_file(value.c_str())) uci_print("info string nao consegui ler a rede " + value);
                pos.refresh_accumulator();
            }
        } else if (cmd == "quit") {
            break;
        } else if (cmd == "d") {
            std::lock_guard<std::mutex> lock(ioMutex);
            pos.print();
        } else if (cmd == "eval") {
            uci_print("Avaliacao estatica (lado a jogar): " + std::to_string(evaluate(pos)) + " cp");
        } else if (cmd == "perft") {
            int d = 1;
            is >> d;
            stop_search();
            perft_divide(pos, d);
        } else if (cmd == "bench") {
            int d = 10;
            is >> d;
            stop_search();
            bench(d);
        } else if (cmd == "play") {
            stop_search();
            play_terminal();
        } else if (cmd == "legal") {  // extensão: lances legais da posição atual (usado pelo app)
            MoveList list;
            pos.gen_legal(list);
            std::string out = "legal";
            for (int i = 0; i < list.count; i++) out += " " + move_to_uci(list.moves[i]);
            uci_print(out);
        } else if (cmd == "status") {  // extensão: situação da partida e quem joga
            MoveList list;
            pos.gen_legal(list);
            const char* st = list.count == 0           ? (pos.in_check() ? "checkmate" : "stalemate")
                             : pos.halfmove >= 100     ? "fifty"
                             : pos.repetition_count() >= 2 ? "repetition"
                             : pos.insufficient_material() ? "material"
                                                           : "playing";
            uci_print(std::string("status ") + st + (pos.side == WHITE ? " w" : " b"));
        } else if (cmd == "help" || cmd == "ajuda") {
            print_help();
        } else if (!cmd.empty()) {
            uci_print("info string comando desconhecido: " + cmd);
        }
    }
    stop_search();
}
