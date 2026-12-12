// Partida interativa no terminal contra o motor.

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <vector>

#include "eval.h"
#include "search.h"
#include "uci.h"

namespace {

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Converte SAN em inglês (N, B, R, Q, K) para português (C, B, T, D, R)
std::string san_pt(std::string s) {
    for (char& c : s) {
        switch (c) {
            case 'N': c = 'C'; break;
            case 'R': c = 'T'; break;
            case 'Q': c = 'D'; break;
            case 'K': c = 'R'; break;
            default: break;
        }
    }
    return s;
}

std::string format_score(int scoreWhite) {
    if (scoreWhite >= MATE_BOUND) return "brancas dão mate em " + std::to_string((MATE - scoreWhite + 1) / 2);
    if (scoreWhite <= -MATE_BOUND) return "pretas dão mate em " + std::to_string((MATE + scoreWhite + 1) / 2);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%+.2f", scoreWhite / 100.0);
    return buf;
}

void print_help() {
    std::cout << "\nComo jogar:\n"
                 "  - Digite o lance em notação UCI (e2e4, g1f3, e7e8q) ou algébrica (e4, Cf3, Nf3, exd5, O-O).\n"
                 "    Peças em português: C=cavalo, B=bispo, T=torre, D=dama, R=rei.\n"
                 "  - Comandos: ajuda, voltar (desfaz sua última jogada), dica, fen, virar, sair\n\n";
}

// Retorna uma mensagem se a partida acabou, ou string vazia
std::string game_over(Position& pos) {
    MoveList legal;
    pos.gen_legal(legal);
    if (legal.count == 0) {
        if (pos.in_check())
            return std::string("Xeque-mate! Vitória das ") + (pos.side == WHITE ? "pretas." : "brancas.");
        return "Afogamento: empate.";
    }
    if (pos.halfmove >= 100) return "Empate pela regra dos 50 lances.";
    if (pos.repetition_count() >= 2) return "Empate por tripla repetição.";
    if (pos.insufficient_material()) return "Empate por material insuficiente.";
    return "";
}

}  // namespace

void play_terminal() {
    Position pos;
    std::vector<Move> played;
    std::string line;

    std::cout << "\n=== Xeque: partida no terminal ===\n";
    std::cout << "Você quer jogar de [b]rancas ou [p]retas? (b) ";
    if (!std::getline(std::cin, line)) return;
    line = trim(line);
    const Color human = (!line.empty() && (line[0] == 'p' || line[0] == 'P')) ? BLACK : WHITE;

    std::cout << "Tempo de pensamento do motor, em segundos? (3) ";
    if (!std::getline(std::cin, line)) return;
    double seconds = 3.0;
    try {
        if (!trim(line).empty()) seconds = std::stod(trim(line));
    } catch (...) {
    }
    if (seconds < 0.05) seconds = 0.05;
    const long long thinkMs = (long long)(seconds * 1000);

    bool flip = human == BLACK;
    print_help();

    while (true) {
        pos.print(flip);
        std::string over = game_over(pos);
        if (!over.empty()) {
            std::cout << "\n" << over << "\n\n";
            return;
        }
        if (pos.in_check()) std::cout << "Xeque!\n";

        if (pos.side == human) {
            std::cout << "\nSeu lance: " << std::flush;
            if (!std::getline(std::cin, line)) return;
            line = trim(line);
            if (line.empty()) continue;

            if (line == "sair") return;
            if (line == "ajuda") { print_help(); continue; }
            if (line == "fen") { std::cout << pos.fen() << "\n"; continue; }
            if (line == "virar") { flip = !flip; continue; }
            if (line == "voltar") {
                if (played.size() >= 2) {
                    for (int i = 0; i < 2; i++) {
                        pos.unmake_move(played.back());
                        played.pop_back();
                    }
                } else {
                    std::cout << "Não há lance seu para desfazer.\n";
                }
                continue;
            }
            if (line == "dica") {
                SearchLimits lim;
                lim.movetime = std::min(thinkMs, 1000LL);
                g_stop = false;
                SearchResult r = search_position(pos, lim, false);
                std::cout << "Sugestão: " << san_pt(pos.move_to_san(r.best)) << "\n";
                continue;
            }

            Move m = pos.parse_move(line);
            if (m == MOVE_NONE) {
                std::cout << "Lance inválido. Digite 'ajuda' para ver os formatos aceitos.\n";
                continue;
            }
            pos.make_move(m);
            played.push_back(m);
        } else {
            std::cout << "\nO motor está pensando..." << std::endl;
            SearchLimits lim;
            lim.movetime = thinkMs;
            g_stop = false;
            SearchResult r = search_position(pos, lim, false);
            const std::string san = san_pt(pos.move_to_san(r.best));
            const int scoreWhite = pos.side == WHITE ? r.score : -r.score;
            pos.make_move(r.best);
            played.push_back(r.best);
            std::cout << "Xeque joga: " << san << "   (avaliação " << format_score(scoreWhite)
                      << ", profundidade " << r.depth << ", " << r.nodes << " nós)\n";
        }
    }
}
