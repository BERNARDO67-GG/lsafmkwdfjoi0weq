// Gerador de dados para o ajuste da avaliação: o Xeque joga contra si mesmo
// com poucos nós por lance, a partir de aberturas aleatórias, e grava posições
// "calmas" de cada partida junto com o resultado final.
//
// Formato de cada linha:  FEN;placar;resultado
// placar: resultado da busca em centipeões e resultado: 1, 0.5 ou 0, ambos do ponto de vista das brancas.

#include <chrono>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <vector>

#include "search.h"
#include "tt.h"

namespace {

bool is_quiet(Move m) { return !is_capture(m) && !is_promo(m); }

// Joga `plies` lances aleatórios a partir da posição inicial; false se a partida acabou no meio
bool random_opening(Position& pos, std::mt19937_64& rng, int plies) {
    pos.set_fen(START_FEN);
    for (int i = 0; i < plies; i++) {
        MoveList list;
        pos.gen_legal(list);
        if (list.count == 0) return false;
        pos.make_move(list.moves[rng() % list.count]);
    }
    MoveList list;
    pos.gen_legal(list);
    return list.count > 0;
}

}  // namespace

void datagen(const std::string& out, int games, unsigned long long seed, long long nodes) {
    std::mt19937_64 rng(seed);
    std::ofstream file(out, std::ios::app);
    long long positions = 0;
    const auto start = std::chrono::steady_clock::now();

    for (int g = 0; g < games; g++) {
        Position pos;
        if (!random_opening(pos, rng, 8 + rng() % 2)) {
            g--;
            continue;
        }
        search_clear();

        SearchLimits lim;
        lim.nodes = nodes;
        // Descarta aberturas aleatórias já perdidas
        g_stop = false;
        SearchResult first = search_position(pos, lim, false);
        if (std::abs(first.score) > 300) {
            g--;
            continue;
        }

        std::vector<std::pair<std::string, int>> fens;
        double result = -1;  // ponto de vista das brancas
        int winPlies = 0, drawPlies = 0;
        for (int ply = 0; ply < 400; ply++) {
            MoveList list;
            pos.gen_legal(list);
            if (list.count == 0) {
                result = pos.in_check() ? (pos.side == WHITE ? 0.0 : 1.0) : 0.5;
                break;
            }
            if (pos.halfmove >= 100 || pos.insufficient_material() || pos.repetition_count() >= 2) {
                result = 0.5;
                break;
            }

            lim.nodes = nodes + rng() % (nodes / 4 + 1);
            g_stop = false;
            const SearchResult r = search_position(pos, lim, false);
            if (r.best == MOVE_NONE) break;
            const int white = pos.side == WHITE ? r.score : -r.score;

            // Adjudicação: vitória clara por 4 lances seguidos, ou empate morto depois do lance 40
            winPlies = std::abs(white) >= 1000 ? winPlies + 1 : 0;
            drawPlies = (ply >= 80 && std::abs(white) <= 10) ? drawPlies + 1 : 0;
            if (winPlies >= 4) {
                result = white > 0 ? 1.0 : 0.0;
                break;
            }
            if (drawPlies >= 12) {
                result = 0.5;
                break;
            }

            if (!pos.in_check() && is_quiet(r.best) && std::abs(r.score) < 2000) fens.push_back({pos.fen(), white});
            pos.make_move(r.best);
        }
        if (result < 0) result = 0.5;  // limite de lances

        const char* res = result == 1.0 ? "1" : result == 0.0 ? "0" : "0.5";
        for (const auto& f : fens) file << f.first << ';' << f.second << ';' << res << '\n';
        file.flush();
        positions += fens.size();

        if ((g + 1) % 50 == 0) {
            const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            std::cout << "partidas " << g + 1 << "/" << games << ", posições " << positions << ", "
                      << int(s) << " s" << std::endl;
        }
    }
}
