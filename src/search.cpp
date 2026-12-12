// Busca: aprofundamento iterativo + alfa-beta (negamax/PVS) com
// tabela de transposição, poda de lance nulo, reduções de lances tardios (LMR),
// poda reversa de futilidade, killers, heurística de histórico e
// busca de quiescência.

#include "search.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <sstream>
#ifndef __wasm__
#include <thread>
#endif

#include "eval.h"
#include "tt.h"
#include "uci.h"

std::atomic<bool> g_stop{false};

namespace {

using Clock = std::chrono::steady_clock;

Clock::time_point startTime;
long long hardLimit = 0, softLimit = 0;  // ms (0 = sem limite)
long long nodeLimit = 0;
U64 nodes = 0;
int selDepth = 0;

Move killers[MAX_PLY][2];
int historyTable[12][64];
Move pvTable[MAX_PLY][MAX_PLY];
int pvLen[MAX_PLY];
int lmrTable[64][64];

const int SEE_VALUE[6] = {100, 320, 330, 500, 900, 0};
constexpr int HISTORY_MAX = 16384;

long long elapsed_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - startTime).count();
}

void check_limits() {
    if (nodeLimit && nodes >= (U64)nodeLimit) g_stop = true;
    if (hardLimit && elapsed_ms() >= hardLimit) g_stop = true;
}

void update_history(int& h, int bonus) {
    h += bonus - h * std::abs(bonus) / HISTORY_MAX;
}

void score_moves(const Position& pos, MoveList& list, Move ttMove, int ply) {
    for (int i = 0; i < list.count; i++) {
        const Move m = list.moves[i];
        int s;
        if (m == ttMove) {
            s = 10000000;
        } else if (is_capture(m)) {
            // MVV-LVA: vítima mais valiosa primeiro, atacante menos valioso primeiro
            PieceType victim = move_flag(m) == EP_CAPTURE ? PAWN : type_of(pos.board[to_sq(m)]);
            PieceType attacker = type_of(pos.board[from_sq(m)]);
            s = 1000000 + victim * 100 - attacker * 10;
            if (is_promo(m) && promo_type(m) == QUEEN) s += 500;
        } else if (is_promo(m)) {
            s = promo_type(m) == QUEEN ? 950000 : -100000;
        } else if (m == killers[ply][0]) {
            s = 900000;
        } else if (m == killers[ply][1]) {
            s = 800000;
        } else {
            s = historyTable[pos.board[from_sq(m)]][to_sq(m)];
        }
        list.scores[i] = s;
    }
}

// Seleciona o melhor lance restante e o traz para a posição i
Move pick_move(MoveList& list, int i) {
    int best = i;
    for (int j = i + 1; j < list.count; j++)
        if (list.scores[j] > list.scores[best]) best = j;
    std::swap(list.moves[i], list.moves[best]);
    std::swap(list.scores[i], list.scores[best]);
    return list.moves[i];
}

int qsearch(Position& pos, int alpha, int beta, int ply) {
    if ((++nodes & 2047) == 0) check_limits();
    if (g_stop) return 0;
    if (ply > selDepth) selDepth = ply;
    if (ply >= MAX_PLY - 1) return evaluate(pos);

    const bool inCheck = pos.in_check();
    int best;
    if (inCheck) {
        best = -MATE + ply;  // em xeque: procura todas as evasões
    } else {
        int stand = evaluate(pos);
        if (stand >= beta) return stand;
        if (stand > alpha) alpha = stand;
        best = stand;
    }

    MoveList list;
    pos.gen_moves(list, !inCheck);
    score_moves(pos, list, MOVE_NONE, ply);

    for (int i = 0; i < list.count; i++) {
        const Move m = pick_move(list, i);

        // Poda delta: nem ganhando a peça alcançamos alfa
        if (!inCheck && !is_promo(m)) {
            PieceType victim = move_flag(m) == EP_CAPTURE ? PAWN : type_of(pos.board[to_sq(m)]);
            if (best + SEE_VALUE[victim] + 200 <= alpha) continue;
        }

        if (!pos.make_move(m)) continue;
        int score = -qsearch(pos, -beta, -alpha, ply + 1);
        pos.unmake_move(m);
        if (g_stop) return 0;

        if (score > best) {
            best = score;
            if (score > alpha) {
                alpha = score;
                if (score >= beta) break;
            }
        }
    }
    return best;
}

int negamax(Position& pos, int alpha, int beta, int depth, int ply, bool allowNull) {
    const bool pvNode = beta - alpha > 1;
    const bool root = ply == 0;
    pvLen[ply] = ply;

    if (!root) {
        if (pos.halfmove >= 100 || pos.is_repetition() || pos.insufficient_material()) return 0;
        // Poda por distância de mate
        alpha = std::max(alpha, -MATE + ply);
        beta = std::min(beta, MATE - ply - 1);
        if (alpha >= beta) return alpha;
    }

    const bool inCheck = pos.in_check();
    if (inCheck) depth++;  // extensão de xeque
    if (depth <= 0) return qsearch(pos, alpha, beta, ply);

    if ((++nodes & 2047) == 0) check_limits();
    if (g_stop) return 0;
    if (ply >= MAX_PLY - 1) return evaluate(pos);
    if (ply > selDepth) selDepth = ply;

    // Tabela de transposição
    Move ttMove = MOVE_NONE;
    if (TTEntry* tte = TT.probe(pos.key)) {
        ttMove = tte->move;
        const int ttScore = score_from_tt(tte->score, ply);
        if (!pvNode && tte->depth >= depth) {
            if (tte->flag == TT_EXACT) return ttScore;
            if (tte->flag == TT_LOWER && ttScore >= beta) return ttScore;
            if (tte->flag == TT_UPPER && ttScore <= alpha) return ttScore;
        }
    }

    const int staticEval = inCheck ? -INF : evaluate(pos);

    if (!pvNode && !inCheck) {
        // Poda reversa de futilidade
        if (depth <= 6 && staticEval - 80 * depth >= beta && std::abs(beta) < MATE_BOUND)
            return staticEval;

        // Poda de lance nulo
        if (allowNull && depth >= 3 && staticEval >= beta && pos.has_non_pawn_material(pos.side)) {
            const int R = 3 + depth / 6;
            pos.make_null();
            int score = -negamax(pos, -beta, -beta + 1, depth - 1 - R, ply + 1, false);
            pos.unmake_null();
            if (g_stop) return 0;
            if (score >= beta) return score >= MATE_BOUND ? beta : score;
        }
    }

    // Redução iterativa interna: sem lance da TT, busca um pouco mais rasa
    if (ttMove == MOVE_NONE && depth >= 4) depth--;

    MoveList list;
    pos.gen_moves(list);
    score_moves(pos, list, ttMove, ply);

    const int origAlpha = alpha;
    int best = -INF, legal = 0;
    Move bestMove = MOVE_NONE;
    Move quiets[256];
    int quietCount = 0;

    for (int i = 0; i < list.count; i++) {
        const Move m = pick_move(list, i);
        const bool quiet = !is_capture(m) && !is_promo(m);

        if (!pos.make_move(m)) continue;
        legal++;
        const bool givesCheck = pos.in_check();

        // Podas de lances tranquilos tardios em profundidade baixa
        if (!root && !pvNode && !inCheck && quiet && !givesCheck && best > -MATE_BOUND) {
            if (depth <= 4 && legal > 3 + 2 * depth * depth) {  // late move pruning
                pos.unmake_move(m);
                continue;
            }
            if (depth <= 3 && staticEval + 100 + 100 * depth <= alpha) {  // futilidade
                pos.unmake_move(m);
                continue;
            }
        }

        int score;
        if (legal == 1) {
            score = -negamax(pos, -beta, -alpha, depth - 1, ply + 1, true);
        } else {
            int R = 0;
            if (depth >= 3 && quiet && !inCheck && !givesCheck) {
                R = lmrTable[std::min(depth, 63)][std::min(legal, 63)];
                if (pvNode) R--;
                if (m == killers[ply][0] || m == killers[ply][1]) R--;
                R = std::clamp(R, 0, depth - 2);
            }
            score = -negamax(pos, -alpha - 1, -alpha, depth - 1 - R, ply + 1, true);
            if (score > alpha && R > 0)
                score = -negamax(pos, -alpha - 1, -alpha, depth - 1, ply + 1, true);
            if (score > alpha && score < beta)
                score = -negamax(pos, -beta, -alpha, depth - 1, ply + 1, true);
        }
        pos.unmake_move(m);
        if (g_stop) return 0;

        if (score > best) {
            best = score;
            bestMove = m;
            if (score > alpha) {
                alpha = score;
                pvTable[ply][ply] = m;
                for (int j = ply + 1; j < pvLen[ply + 1]; j++) pvTable[ply][j] = pvTable[ply + 1][j];
                pvLen[ply] = std::max(pvLen[ply + 1], ply + 1);

                if (score >= beta) {
                    if (quiet) {
                        if (killers[ply][0] != m) {
                            killers[ply][1] = killers[ply][0];
                            killers[ply][0] = m;
                        }
                        const int bonus = std::min(depth * depth, 1200);
                        update_history(historyTable[pos.board[from_sq(m)]][to_sq(m)], bonus);
                        for (int q = 0; q < quietCount; q++)
                            update_history(historyTable[pos.board[from_sq(quiets[q])]][to_sq(quiets[q])], -bonus);
                    }
                    break;
                }
            }
        }
        if (quiet) quiets[quietCount++] = m;
    }

    if (legal == 0) return inCheck ? -MATE + ply : 0;  // mate ou afogamento

    const int flag = best >= beta ? TT_LOWER : best > origAlpha ? TT_EXACT : TT_UPPER;
    TT.store(pos.key, flag == TT_UPPER ? ttMove : bestMove, score_to_tt(best, ply), depth, flag);
    return best;
}

void setup_time(const Position& pos, const SearchLimits& lim) {
    hardLimit = softLimit = 0;
    nodeLimit = lim.nodes;
    if (lim.infinite) return;
    if (lim.movetime > 0) {
        hardLimit = softLimit = std::max(1LL, lim.movetime - 20);
        return;
    }
    const long long t = pos.side == WHITE ? lim.wtime : lim.btime;
    const long long inc = pos.side == WHITE ? lim.winc : lim.binc;
    if (t <= 0) return;
    const int mtg = lim.movestogo > 0 ? std::min(lim.movestogo, 40) : 30;
    long long soft = t / mtg + inc * 3 / 4;
    long long hard = std::min(soft * 3, t - 50);
    hard = std::max(hard, 5LL);
    softLimit = std::min(soft, hard);
    hardLimit = hard;
}

}  // namespace

std::string score_to_string(int score) {
    if (score >= MATE_BOUND) return "mate " + std::to_string((MATE - score + 1) / 2);
    if (score <= -MATE_BOUND) return "mate " + std::to_string(-(MATE + score) / 2);
    return "cp " + std::to_string(score);
}

void search_init() {
    for (int d = 0; d < 64; d++)
        for (int m = 0; m < 64; m++)
            lmrTable[d][m] = (d == 0 || m == 0) ? 0 : int(0.75 + std::log(d) * std::log(m) / 2.25);
}

void search_clear() {
    TT.clear();
    std::memset(historyTable, 0, sizeof(historyTable));
    std::memset(killers, 0, sizeof(killers));
}

SearchResult search_position(Position& pos, const SearchLimits& lim, bool uciOutput) {
    startTime = Clock::now();
    nodes = 0;
    setup_time(pos, lim);
    std::memset(killers, 0, sizeof(killers));
    for (auto& row : historyTable)
        for (int& h : row) h /= 2;

    SearchResult result;
    MoveList legal;
    pos.gen_legal(legal);
    if (legal.count == 0) {
        if (uciOutput) uci_print("bestmove 0000");
        return result;
    }
    result.best = legal.moves[0];

    int prevScore = 0;
    for (int depth = 1; depth <= lim.depth && depth < MAX_PLY; depth++) {
        selDepth = 0;
        int alpha = -INF, beta = INF, delta = 25, score = 0;
        if (depth >= 5) {
            alpha = std::max(-INF, prevScore - delta);
            beta = std::min(INF, prevScore + delta);
        }
        // Janela de aspiração: começa estreita e alarga quando o placar cai fora
        while (true) {
            score = negamax(pos, alpha, beta, depth, 0, true);
            if (g_stop) break;
            if (score <= alpha) {
                beta = (alpha + beta) / 2;
                alpha = std::max(-INF, score - delta);
            } else if (score >= beta) {
                beta = std::min(INF, score + delta);
            } else {
                break;
            }
            delta *= 2;
            if (delta > 1000) alpha = -INF, beta = INF;
        }

        if (g_stop && depth > 1) break;  // iteração incompleta: usa a anterior

        if (pvLen[0] > 0) result.best = pvTable[0][0];
        result.score = prevScore = score;
        result.depth = depth;
        result.nodes = nodes;

        if (uciOutput) {
            const long long ms = elapsed_ms();
            std::ostringstream os;
            os << "info depth " << depth << " seldepth " << selDepth << " score " << score_to_string(score)
               << " nodes " << nodes << " nps " << (ms > 0 ? nodes * 1000 / ms : nodes) << " time " << ms
               << " hashfull " << TT.hashfull() << " pv";
            for (int i = 0; i < pvLen[0]; i++) os << " " << move_to_uci(pvTable[0][i]);
            uci_print(os.str());
        }

        if (g_stop) break;
        if (softLimit && elapsed_ms() >= softLimit) break;
    }

    // Em "go infinite" o protocolo exige esperar o "stop"
#ifndef __wasm__
    if (lim.infinite && uciOutput)
        while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(2));
#endif

    result.nodes = nodes;
    if (uciOutput) uci_print("bestmove " + move_to_uci(result.best));
    return result;
}
