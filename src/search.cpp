// Busca: aprofundamento iterativo + alfa-beta (negamax/PVS) com tabela de
// transposição compartilhada e várias threads (Lazy SMP).
//
// Técnicas: janela de aspiração, poda de lance nulo, poda reversa de futilidade,
// razoring, poda de futilidade, poda por contagem de lances (LMP), poda por SEE,
// redução de lances tardios (LMR), redução iterativa interna, extensão de xeque,
// ordenação por lance da TT, SEE + MVV-LVA, killers, contra-lance, histórico e
// histórico de continuação, histórico de capturas; histórico de correção da
// avaliação estática pela estrutura de peões; quiescência com TT e poda delta.

#include "search.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>
#include <vector>
#ifndef __wasm__
#include <thread>
#endif

#include "eval.h"
#include "tt.h"
#include "uci.h"

std::atomic<bool> g_stop{false};

namespace {

using Clock = std::chrono::steady_clock;

#ifndef XQ_SINGULAR
#define XQ_SINGULAR 0  // testado: não ganhou Elo em partidas rápidas; ative com -DXQ_SINGULAR=1
#endif

#ifndef XQ_PROBCUT
#define XQ_PROBCUT 0  // candidato: ligue com -DXQ_PROBCUT=1 para testar por SPRT
#endif

constexpr Move MOVE_NULL = 65;  // origem igual ao destino: nunca é um lance real
constexpr int HIST_MAX = 16384;
constexpr int CORR_SIZE = 16384, CORR_GRAIN = 256, CORR_MAX = 128 * CORR_GRAIN;
const int PIECE_VAL[7] = {100, 320, 330, 500, 900, 0, 0};

Clock::time_point startTime;
long long softLimit = 0, hardLimit = 0, nodeLimit = 0;
SearchLimits limits;
bool uciOut = false;
int lmrTable[64][64];

long long elapsed_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - startTime).count();
}

void update_hist(int16_t& h, int bonus) {
    int v = h;
    v += bonus - v * std::abs(bonus) / HIST_MAX;
    h = int16_t(std::clamp(v, -HIST_MAX, HIST_MAX));
}

struct StackEntry {
    int staticEval = EVAL_NONE;
    Move move = MOVE_NONE;
    Piece piece = NO_PIECE;
    Move excluded = MOVE_NONE;  // lance excluído na busca de singularidade
};

struct Thread;
std::vector<std::unique_ptr<Thread>> threads;
void check_limits();

struct Thread {
    int id = 0;
    Position pos;
    std::atomic<U64> nodes{0};
    int selDepth = 0;

    Move killers[MAX_PLY + 2][2];
    Move counter[12][64];
    int16_t history[12][64];
    std::vector<int16_t> cont;  // [peça anterior][destino anterior][peça][destino]
    int16_t capHist[12][64][6];  // [peça][destino][tipo capturado]
    int corr[2][CORR_SIZE];      // correção da avaliação por estrutura de peões

    Move pv[MAX_PLY + 1][MAX_PLY + 1];
    int pvLen[MAX_PLY + 1];
    StackEntry stackBuf[MAX_PLY + 4];
    StackEntry* ss = stackBuf + 2;  // ss[-1] e ss[-2] existem

    Move bestMove = MOVE_NONE;
    int bestScore = 0;
    int completed = 0;

    explicit Thread(int i) : id(i), cont(12 * 64 * 12 * 64, 0) { clear(); }

    void clear() {
        std::memset(killers, 0, sizeof(killers));
        std::memset(counter, 0, sizeof(counter));
        std::memset(history, 0, sizeof(history));
        std::fill(cont.begin(), cont.end(), 0);
        std::memset(capHist, 0, sizeof(capHist));
        std::memset(corr, 0, sizeof(corr));
    }

    int& corr_entry() { return corr[pos.side][pos.pawnKey & (CORR_SIZE - 1)]; }
    int corrected(int raw) {
        return std::clamp(raw + corr_entry() / CORR_GRAIN, -MATE_BOUND + 1, MATE_BOUND - 1);
    }
    void update_corr(int diff, int depth) {
        int& e = corr_entry();
        const int w = std::min(depth + 1, 16);
        e = (e * (256 - w) + std::clamp(diff, -256, 256) * CORR_GRAIN * w) / 256;
        e = std::clamp(e, -CORR_MAX, CORR_MAX);
    }
    int16_t& cap_hist(Move m) {
        const PieceType victim = move_flag(m) == EP_CAPTURE ? PAWN : type_of(pos.board[to_sq(m)]);
        return capHist[pos.board[from_sq(m)]][to_sq(m)][victim];
    }

    void tick() {
        const U64 n = nodes.load(std::memory_order_relaxed) + 1;
        nodes.store(n, std::memory_order_relaxed);
        if (id == 0 && (n & 1023) == 0) check_limits();
    }

    int16_t* cont_of(int ply) {
        const StackEntry& e = ss[ply];
        if (e.move == MOVE_NONE || e.move == MOVE_NULL || e.piece == NO_PIECE) return nullptr;
        return &cont[(size_t(e.piece) * 64 + to_sq(e.move)) * 768];
    }

    void score_moves(MoveList& list, Move ttMove, int ply) {
        const Move k0 = killers[ply][0], k1 = killers[ply][1];
        const StackEntry& prev = ss[ply - 1];
        const Move cm = (prev.move != MOVE_NONE && prev.move != MOVE_NULL && prev.piece != NO_PIECE)
                            ? counter[prev.piece][to_sq(prev.move)] : MOVE_NONE;
        const int16_t* c1 = cont_of(ply - 1);
        const int16_t* c2 = cont_of(ply - 2);
        for (int i = 0; i < list.count; i++) {
            const Move m = list.moves[i];
            int s;
            if (m == ttMove) {
                s = 10000000;
            } else if (is_capture(m)) {
                const PieceType victim = move_flag(m) == EP_CAPTURE ? PAWN : type_of(pos.board[to_sq(m)]);
                s = (pos.see(m) >= 0 ? 2000000 : -1000000) + 8 * PIECE_VAL[victim] + cap_hist(m) / 2;
                if (is_promo(m) && promo_type(m) == QUEEN) s += 50;
            } else if (is_promo(m)) {
                s = promo_type(m) == QUEEN ? 1900000 : -2000000;
            } else if (m == k0) {
                s = 900000;
            } else if (m == k1) {
                s = 800000;
            } else if (m == cm) {
                s = 700000;
            } else {
                const int p = pos.board[from_sq(m)], to = to_sq(m);
                s = history[p][to] + (c1 ? c1[p * 64 + to] : 0) + (c2 ? c2[p * 64 + to] : 0);
            }
            list.scores[i] = s;
        }
    }

    static Move pick_move(MoveList& list, int i) {
        int best = i;
        for (int j = i + 1; j < list.count; j++)
            if (list.scores[j] > list.scores[best]) best = j;
        std::swap(list.moves[i], list.moves[best]);
        std::swap(list.scores[i], list.scores[best]);
        return list.moves[i];
    }

    void update_quiet_stats(int ply, Move m, int depth, const Move* quiets, int nq) {
        if (killers[ply][0] != m) {
            killers[ply][1] = killers[ply][0];
            killers[ply][0] = m;
        }
        const StackEntry& prev = ss[ply - 1];
        if (prev.move != MOVE_NONE && prev.move != MOVE_NULL && prev.piece != NO_PIECE)
            counter[prev.piece][to_sq(prev.move)] = m;

        const int bonus = std::min(16 * depth * depth + 32 * depth, 1600);
        int16_t* c1 = cont_of(ply - 1);
        int16_t* c2 = cont_of(ply - 2);
        auto apply = [&](Move mv, int b) {
            const int p = pos.board[from_sq(mv)], to = to_sq(mv);
            update_hist(history[p][to], b);
            if (c1) update_hist(c1[p * 64 + to], b);
            if (c2) update_hist(c2[p * 64 + to], b);
        };
        apply(m, bonus);
        for (int i = 0; i < nq; i++)
            if (quiets[i] != m) apply(quiets[i], -bonus);
    }

    int qsearch(int alpha, int beta, int ply) {
        tick();
        if (g_stop) return 0;
        if (ply > selDepth) selDepth = ply;
        const bool inCheck = pos.in_check();
        if (ply >= MAX_PLY - 1) return inCheck ? 0 : evaluate(pos);

        TTData tt;
        const bool ttHit = TT.probe(pos.key, tt);
        const int ttScore = ttHit ? score_from_tt(tt.score, ply) : 0;
        if (ttHit && (tt.bound == BOUND_EXACT || (tt.bound == BOUND_LOWER && ttScore >= beta) ||
                      (tt.bound == BOUND_UPPER && ttScore <= alpha)))
            return ttScore;

        int best, staticEval = EVAL_NONE;
        if (inCheck) {
            best = -MATE + ply;  // em xeque: procura todas as evasões
        } else {
            staticEval = (ttHit && tt.eval != EVAL_NONE) ? tt.eval : evaluate(pos);
            best = corrected(staticEval);
            if (ttHit && (tt.bound == BOUND_EXACT || (tt.bound == BOUND_LOWER && ttScore > best) ||
                          (tt.bound == BOUND_UPPER && ttScore < best)))
                best = ttScore;
            if (best >= beta) {
                if (!ttHit) TT.store(pos.key, MOVE_NONE, score_to_tt(best, ply), staticEval, 0, BOUND_LOWER);
                return best;
            }
            if (best > alpha) alpha = best;
        }

        MoveList list;
        pos.gen_moves(list, !inCheck);
        score_moves(list, ttHit ? tt.move : MOVE_NONE, ply);

        Move bestMove = MOVE_NONE;
        int legal = 0;
        for (int i = 0; i < list.count; i++) {
            const Move m = pick_move(list, i);
            if (!inCheck) {
                if (list.scores[i] < 0) continue;  // capturas que perdem material (SEE < 0)
                if (!is_promo(m)) {                // poda delta
                    const PieceType victim = move_flag(m) == EP_CAPTURE ? PAWN : type_of(pos.board[to_sq(m)]);
                    if (best + PIECE_VAL[victim] + 200 <= alpha) continue;
                }
            }
            if (!pos.make_move(m)) continue;
            legal++;
            const int score = -qsearch(-beta, -alpha, ply + 1);
            pos.unmake_move(m);
            if (g_stop) return 0;
            if (score > best) {
                best = score;
                if (score > alpha) {
                    alpha = score;
                    bestMove = m;
                    if (score >= beta) break;
                }
            }
        }
        if (inCheck && legal == 0) return -MATE + ply;

        const int bound = best >= beta ? BOUND_LOWER : bestMove != MOVE_NONE ? BOUND_EXACT : BOUND_UPPER;
        TT.store(pos.key, bestMove, score_to_tt(best, ply), staticEval, 0, bound);
        return best;
    }

    int negamax(int alpha, int beta, int depth, int ply) {
        const bool pvNode = beta - alpha > 1;
        const bool root = ply == 0;
        pvLen[ply] = ply;

        if (!root) {
            if (pos.halfmove >= 100 || pos.is_repetition() || pos.insufficient_material()) return 0;
            alpha = std::max(alpha, -MATE + ply);  // poda por distância de mate
            beta = std::min(beta, MATE - ply - 1);
            if (alpha >= beta) return alpha;
        }

        const bool inCheck = pos.in_check();
        if (inCheck) depth++;  // extensão de xeque
        if (depth <= 0) return qsearch(alpha, beta, ply);

        tick();
        if (g_stop) return 0;
        if (ply >= MAX_PLY - 1) return inCheck ? 0 : evaluate(pos);
        if (ply > selDepth) selDepth = ply;

        // Tabela de transposição
        const Move excluded = ss[ply].excluded;
        TTData tt;
        const bool ttHit = !excluded && TT.probe(pos.key, tt);
        const Move ttMove = ttHit ? tt.move : MOVE_NONE;
        const int ttScore = ttHit ? score_from_tt(tt.score, ply) : 0;
        if (!pvNode && ttHit && tt.depth >= depth &&
            (tt.bound == BOUND_EXACT || (tt.bound == BOUND_LOWER && ttScore >= beta) ||
             (tt.bound == BOUND_UPPER && ttScore <= alpha)))
            return ttScore;

        // Avaliação estática (refinada pelo placar da TT quando ele é mais preciso)
        int rawEval = EVAL_NONE, staticEval = EVAL_NONE, eval = EVAL_NONE;
        if (excluded) {
            staticEval = eval = ss[ply].staticEval;  // mesma posição da busca de fora
        } else if (!inCheck) {
            rawEval = (ttHit && tt.eval != EVAL_NONE) ? tt.eval : evaluate(pos);
            staticEval = eval = corrected(rawEval);
            if (ttHit && (tt.bound == BOUND_EXACT || (tt.bound == BOUND_LOWER && ttScore > eval) ||
                          (tt.bound == BOUND_UPPER && ttScore < eval)))
                eval = ttScore;
        }
        ss[ply].staticEval = staticEval;
        const bool improving = !inCheck && ss[ply - 2].staticEval != EVAL_NONE && staticEval > ss[ply - 2].staticEval;
        if (!excluded) killers[ply + 1][0] = killers[ply + 1][1] = MOVE_NONE;

        if (!pvNode && !inCheck && !excluded) {
            // Razoring: muito abaixo de alfa, confere só com a quiescência
            if (depth <= 3 && eval + 200 + 250 * depth <= alpha) {
                const int v = qsearch(alpha, alpha + 1, ply);
                if (v <= alpha) return v;
            }
            // Poda reversa de futilidade
            if (depth <= 8 && eval - 75 * (depth - improving) >= beta && eval < MATE_BOUND) return eval;

            // Poda de lance nulo
            if (ss[ply - 1].move != MOVE_NULL && depth >= 3 && eval >= beta && staticEval >= beta &&
                pos.has_non_pawn_material(pos.side)) {
                const int R = 4 + depth / 4 + std::min((eval - beta) / 200, 3);
                ss[ply].move = MOVE_NULL;
                ss[ply].piece = NO_PIECE;
                pos.make_null();
                const int v = -negamax(-beta, -beta + 1, depth - R, ply + 1);
                pos.unmake_null();
                if (g_stop) return 0;
                if (v >= beta) return v >= MATE_BOUND ? beta : v;
            }

#if XQ_PROBCUT
            // ProbCut: uma captura que supera um beta elevado numa busca rasa
            // provavelmente supera beta de verdade — então podamos este ramo.
            const int probBeta = beta + 200 - 50 * improving;
            if (depth >= 5 && std::abs(beta) < MATE_BOUND &&
                !(ttHit && tt.depth >= depth - 3 && ttScore != EVAL_NONE && ttScore < probBeta)) {
                MoveList caps;
                pos.gen_moves(caps, true);  // só capturas e promoções
                score_moves(caps, ttMove, ply);
                for (int i = 0; i < caps.count; i++) {
                    const Move m = pick_move(caps, i);
                    if (m == excluded || caps.scores[i] < 0) continue;  // pula capturas com SEE < 0
                    const Piece cpc = pos.board[from_sq(m)];
                    if (!pos.make_move(m)) continue;
                    ss[ply].move = m;
                    ss[ply].piece = cpc;
                    // confirma primeiro na quiescência, depois numa busca rasa
                    int v = -qsearch(-probBeta, -probBeta + 1, ply + 1);
                    if (v >= probBeta) v = -negamax(-probBeta, -probBeta + 1, depth - 4, ply + 1);
                    pos.unmake_move(m);
                    if (g_stop) return 0;
                    if (v >= probBeta) {
                        TT.store(pos.key, m, score_to_tt(v, ply), rawEval, depth - 3, BOUND_LOWER);
                        return v;
                    }
                }
            }
#endif
        }

        // Redução iterativa interna: sem lance da TT, busca um pouco mais rasa
        if (depth >= 4 && ttMove == MOVE_NONE && !excluded) depth--;

        MoveList list;
        pos.gen_moves(list);
        score_moves(list, ttMove, ply);

        int best = -INF, legal = 0;
        Move bestMove = MOVE_NONE;
        Move quiets[64], captures[32];
        int nq = 0, nc = 0;
        const int lmpLimit = (3 + depth * depth) / (2 - improving);

        for (int i = 0; i < list.count; i++) {
            const Move m = pick_move(list, i);
            if (m == excluded) continue;
            const bool quiet = !is_capture(m) && !is_promo(m);
            const Piece moved = pos.board[from_sq(m)];

            // Extensão singular: se o lance da TT é muito melhor que todos os outros
            // (busca rasa sem ele falha baixo), ele merece ser buscado mais fundo.
            int extension = 0;
            if (XQ_SINGULAR && !root && m == ttMove && depth >= 7 && tt.depth >= depth - 3 && tt.bound != BOUND_UPPER &&
                std::abs(ttScore) < MATE_BOUND) {
                const int singularBeta = ttScore - 2 * depth;
                ss[ply].excluded = m;
                const int v = negamax(singularBeta - 1, singularBeta, (depth - 1) / 2, ply);
                ss[ply].excluded = MOVE_NONE;
                pvLen[ply] = ply;
                if (g_stop) return 0;
                if (v < singularBeta) extension = 1;
                else if (singularBeta >= beta) return singularBeta;  // vários lances batem beta
                else if (ttScore >= beta) extension = -1;
            }

            // Podas antes de jogar o lance (só depois de achar um lance que não perde)
            if (!root && best > -MATE_BOUND) {
                if (quiet) {
                    if (!pvNode && !inCheck && legal >= lmpLimit) continue;
                    if (!pvNode && !inCheck && depth <= 8 && staticEval + 120 + 90 * depth <= alpha &&
                        list.scores[i] < 700000)
                        continue;
                    if (depth <= 8 && pos.see(m) < -25 * depth * depth) continue;
                } else if (depth <= 6 && list.scores[i] < 0 && pos.see(m) < -90 * depth) {
                    continue;
                }
            }

            if (!pos.make_move(m)) continue;
            legal++;
            TT.prefetch(pos.key);
            ss[ply].move = m;
            ss[ply].piece = moved;
            const bool givesCheck = pos.in_check();
            const int newDepth = depth - 1 + extension;

            int score;
            if (legal == 1) {
                score = -negamax(-beta, -alpha, newDepth, ply + 1);
            } else {
                int R = 0;
                if (depth >= 3 && quiet && legal > 1 + pvNode) {
                    R = lmrTable[std::min(depth, 63)][std::min(legal, 63)];
                    R += !pvNode;
                    R += !improving;
                    R -= givesCheck;
                    if (list.scores[i] >= 700000) R--;  // killers e contra-lance
                    else R -= list.scores[i] / 8192;    // histórico bom reduz menos
                    R = std::clamp(R, 0, newDepth - 1);
                }
                score = -negamax(-alpha - 1, -alpha, newDepth - R, ply + 1);
                if (score > alpha && R > 0) score = -negamax(-alpha - 1, -alpha, newDepth, ply + 1);
                if (score > alpha && score < beta) score = -negamax(-beta, -alpha, newDepth, ply + 1);
            }
            pos.unmake_move(m);
            if (g_stop) return 0;

            if (score > best) {
                best = score;
                if (score > alpha) {
                    alpha = score;
                    bestMove = m;
                    pv[ply][ply] = m;
                    for (int j = ply + 1; j < pvLen[ply + 1]; j++) pv[ply][j] = pv[ply + 1][j];
                    pvLen[ply] = std::max(pvLen[ply + 1], ply + 1);
                    if (score >= beta) {
                        const int bonus = std::min(16 * depth * depth + 32 * depth, 1600);
                        if (quiet) update_quiet_stats(ply, m, depth, quiets, nq);
                        else if (is_capture(m)) update_hist(cap_hist(m), bonus);
                        for (int j = 0; j < nc; j++) update_hist(cap_hist(captures[j]), -bonus);
                        break;
                    }
                }
            }
            if (quiet && nq < 64) quiets[nq++] = m;
            else if (is_capture(m) && nc < 32) captures[nc++] = m;
        }

        if (legal == 0) return excluded ? alpha : inCheck ? -MATE + ply : 0;  // mate ou afogamento
        if (excluded) return best;

        const int bound = best >= beta ? BOUND_LOWER : bestMove != MOVE_NONE ? BOUND_EXACT : BOUND_UPPER;
        // A busca diz quanto a avaliação estática errou: aprende a correção para esta estrutura de peões
        if (!inCheck && std::abs(best) < MATE_BOUND && (bestMove == MOVE_NONE || (!is_capture(bestMove) && !is_promo(bestMove))) &&
            !(bound == BOUND_LOWER && best <= staticEval) && !(bound == BOUND_UPPER && best >= staticEval))
            update_corr(best - staticEval, depth);
        TT.store(pos.key, bestMove, score_to_tt(best, ply), rawEval, depth, bound);
        return best;
    }

    void iterate(bool main) {
        int prevScore = 0, stable = 0;
        Move prevBest = MOVE_NONE;
        const int startDepth = main ? 1 : 1 + (id % 2);

        for (int depth = startDepth; depth <= limits.depth && depth < MAX_PLY - 1; depth++) {
            selDepth = 0;
            int alpha = -INF, beta = INF, delta = 20, score = 0;
            if (depth >= 5) {
                alpha = std::max(-INF, prevScore - delta);
                beta = std::min(INF, prevScore + delta);
            }
            // Janela de aspiração: começa estreita e alarga quando o placar cai fora
            while (true) {
                score = negamax(alpha, beta, depth, 0);
                if (g_stop) break;
                if (score <= alpha) {
                    beta = (alpha + beta) / 2;
                    alpha = std::max(-INF, score - delta);
                } else if (score >= beta) {
                    beta = std::min(INF, score + delta);
                } else {
                    break;
                }
                delta += delta;
                if (delta > 1000) alpha = -INF, beta = INF;
            }
            if (g_stop && completed > 0) break;  // iteração incompleta: usa a anterior

            if (pvLen[0] > 0) bestMove = pv[0][0];
            bestScore = score;
            completed = depth;
            if (!main) continue;

            U64 total = 0;
            for (auto& t : threads) total += t->nodes.load(std::memory_order_relaxed);
            if (uciOut) {
                const long long ms = elapsed_ms();
                std::ostringstream os;
                os << "info depth " << depth << " seldepth " << selDepth << " score " << score_to_string(score)
                   << " nodes " << total << " nps " << (ms > 0 ? total * 1000 / ms : total) << " time " << ms
                   << " hashfull " << TT.hashfull() << " pv";
                for (int i = 0; i < pvLen[0]; i++) os << " " << move_to_uci(pv[0][i]);
                uci_print(os.str());
            }
            if (g_stop) break;

            // Gestão de tempo: com o melhor lance estável, para mais cedo
            if (softLimit) {
                stable = bestMove == prevBest ? stable + 1 : 0;
                static const double factor[5] = {2.0, 1.5, 1.2, 1.0, 0.85};
                double f = factor[std::min(stable, 4)];
                if (score < prevScore - 25) f *= 1.3;
                if (elapsed_ms() >= softLimit * f * 0.6) break;
            }
            prevBest = bestMove;
            prevScore = score;
        }
    }
};

void check_limits() {
    if (nodeLimit) {
        U64 total = 0;
        for (auto& t : threads) total += t->nodes.load(std::memory_order_relaxed);
        if (total >= (U64)nodeLimit) g_stop = true;
    }
    if (hardLimit && elapsed_ms() >= hardLimit) g_stop = true;
}

void setup_time(const Position& pos, const SearchLimits& lim) {
    hardLimit = softLimit = 0;
    nodeLimit = lim.nodes;
    if (lim.infinite) return;
    if (lim.movetime > 0) {
        hardLimit = std::max(1LL, lim.movetime - 20);
        return;
    }
    const long long t = pos.side == WHITE ? lim.wtime : lim.btime;
    const long long inc = pos.side == WHITE ? lim.winc : lim.binc;
    if (t <= 0) return;
    const long long overhead = 30;
    const int mtg = lim.movestogo > 0 ? std::min(lim.movestogo, 30) : 20;
    const long long soft = t / mtg + inc * 3 / 4;
    long long hard = std::min(soft * 4, t * 6 / 10);
    hard = std::min(hard, t - overhead);
    hardLimit = std::max(hard, 5LL);
    softLimit = std::max(std::min(soft, hardLimit), 1LL);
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
            lmrTable[d][m] = (d == 0 || m == 0) ? 0 : int(0.5 + std::log(d) * std::log(m) / 2.5);
    if (threads.empty()) search_set_threads(1);
}

void search_set_threads(int n) {
#ifdef __wasm__
    n = 1;
#endif
    n = std::clamp(n, 1, 256);
    threads.clear();
    for (int i = 0; i < n; i++) threads.push_back(std::make_unique<Thread>(i));
}

int search_threads() { return (int)threads.size(); }

void search_clear() {
    TT.clear();
    for (auto& t : threads) t->clear();
}

SearchResult search_position(Position& pos, const SearchLimits& lim, bool uciOutput) {
    startTime = Clock::now();
    limits = lim;
    uciOut = uciOutput;
    setup_time(pos, lim);
    TT.new_search();

    SearchResult result;
    MoveList legal;
    pos.gen_legal(legal);
    if (legal.count == 0) {
        if (uciOutput) uci_print("bestmove 0000");
        return result;
    }

    for (auto& t : threads) {
        t->pos = pos;
        t->nodes = 0;
        t->bestMove = legal.moves[0];
        t->bestScore = 0;
        t->completed = 0;
        std::memset(t->killers, 0, sizeof(t->killers));
        for (auto& row : t->history)
            for (int16_t& h : row) h /= 2;
        for (StackEntry& e : t->stackBuf) e = StackEntry();
    }

#ifndef __wasm__
    std::vector<std::thread> helpers;
    for (size_t i = 1; i < threads.size(); i++) helpers.emplace_back([i] { threads[i]->iterate(false); });
#endif
    Thread& main = *threads[0];
    main.iterate(true);

    // Em "go infinite" o protocolo exige esperar o "stop"
#ifndef __wasm__
    if (lim.infinite && uciOutput)
        while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(2));
#endif
    g_stop = true;
#ifndef __wasm__
    for (auto& h : helpers) h.join();
#endif

    result.best = main.bestMove;
    result.score = main.bestScore;
    result.depth = main.completed;
    for (auto& t : threads) result.nodes += t->nodes.load();
    if (uciOutput) uci_print("bestmove " + move_to_uci(result.best));
    return result;
}
