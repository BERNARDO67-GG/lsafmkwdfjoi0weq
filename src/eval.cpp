// Avaliação "afunilada" (tapered): mistura valores de meio-jogo e final
// conforme o material restante. Todos os pesos ficam na tabela W (eval_params.h);
// os valores iniciais vêm do PeSTO (Chess Programming Wiki) e de chutes, e o
// ajuste automático (tune.cpp) grava os pesos calibrados em weights.inc.

#include "eval.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "eval_params.h"
#include "nnue.h"

namespace {

const int MG_VALUE[6] = {82, 337, 365, 477, 1025, 0};
const int EG_VALUE[6] = {94, 281, 297, 512, 936, 0};

// Tabelas visualmente com a8 no índice 0 (ponto de vista das brancas)
const int MG_PST[6][64] = {
    {  // peão
       0,   0,   0,   0,   0,   0,  0,   0,
      98, 134,  61,  95,  68, 126, 34, -11,
      -6,   7,  26,  31,  65,  56, 25, -20,
     -14,  13,   6,  21,  23,  12, 17, -23,
     -27,  -2,  -5,  12,  17,   6, 10, -25,
     -26,  -4,  -4, -10,   3,   3, 33, -12,
     -35,  -1, -20, -23, -15,  24, 38, -22,
       0,   0,   0,   0,   0,   0,  0,   0},
    {  // cavalo
    -167, -89, -34, -49,  61, -97, -15, -107,
     -73, -41,  72,  36,  23,  62,   7,  -17,
     -47,  60,  37,  65,  84, 129,  73,   44,
      -9,  17,  19,  53,  37,  69,  18,   22,
     -13,   4,  16,  13,  28,  19,  21,   -8,
     -23,  -9,  12,  10,  19,  17,  25,  -16,
     -29, -53, -12,  -3,  -1,  18, -14,  -19,
    -105, -21, -58, -33, -17, -28, -19,  -23},
    {  // bispo
     -29,   4, -82, -37, -25, -42,   7,  -8,
     -26,  16, -18, -13,  30,  59,  18, -47,
     -16,  37,  43,  40,  35,  50,  37,  -2,
      -4,   5,  19,  50,  37,  37,   7,  -2,
      -6,  13,  13,  26,  34,  12,  10,   4,
       0,  15,  15,  15,  14,  27,  18,  10,
       4,  15,  16,   0,   7,  21,  33,   1,
     -33,  -3, -14, -21, -13, -12, -39, -21},
    {  // torre
      32,  42,  32,  51, 63,  9,  31,  43,
      27,  32,  58,  62, 80, 67,  26,  44,
      -5,  19,  26,  36, 17, 45,  61,  16,
     -24, -11,   7,  26, 24, 35,  -8, -20,
     -36, -26, -12,  -1,  9, -7,   6, -23,
     -45, -25, -16, -17,  3,  0,  -5, -33,
     -44, -16, -20,  -9, -1, 11,  -6, -71,
     -19, -13,   1,  17, 16,  7, -37, -26},
    {  // dama
     -28,   0,  29,  12,  59,  44,  43,  45,
     -24, -39,  -5,   1, -16,  57,  28,  54,
     -13, -17,   7,   8,  29,  56,  47,  57,
     -27, -27, -16, -16,  -1,  17,  -2,   1,
      -9, -26,  -9, -10,  -2,  -4,   3,  -3,
     -14,   2, -11,  -2,  -5,   2,  14,   5,
     -35,  -8,  11,   2,   8,  15,  -3,   1,
      -1, -18,  -9,  10, -15, -25, -31, -50},
    {  // rei
     -65,  23,  16, -15, -56, -34,   2,  13,
      29,  -1, -20,  -7,  -8,  -4, -38, -29,
      -9,  24,   2, -16, -20,   6,  22, -22,
     -17, -20, -12, -27, -30, -25, -14, -36,
     -49,  -1, -27, -39, -46, -44, -33, -51,
     -14, -14, -22, -46, -44, -30, -15, -27,
       1,   7,  -8, -64, -43, -16,   9,   8,
     -15,  36,  12, -54,   8, -28,  24,  14},
};

const int EG_PST[6][64] = {
    {  // peão
       0,   0,   0,   0,   0,   0,   0,   0,
     178, 173, 158, 134, 147, 132, 165, 187,
      94, 100,  85,  67,  56,  53,  82,  84,
      32,  24,  13,   5,  -2,   4,  17,  17,
      13,   9,  -3,  -7,  -7,  -8,   3,  -1,
       4,   7,  -6,   1,   0,  -5,  -1,  -8,
      13,   8,   8,  10,  13,   0,   2,  -7,
       0,   0,   0,   0,   0,   0,   0,   0},
    {  // cavalo
     -58, -38, -13, -28, -31, -27, -63, -99,
     -25,  -8, -25,  -2,  -9, -25, -24, -52,
     -24, -20,  10,   9,  -1,  -9, -19, -41,
     -17,   3,  22,  22,  22,  11,   8, -18,
     -18,  -6,  16,  25,  16,  17,   4, -18,
     -23,  -3,  -1,  15,  10,  -3, -20, -22,
     -42, -20, -10,  -5,  -2, -20, -23, -44,
     -29, -51, -23, -15, -22, -18, -50, -64},
    {  // bispo
     -14, -21, -11,  -8, -7,  -9, -17, -24,
      -8,  -4,   7, -12, -3, -13,  -4, -14,
       2,  -8,   0,  -1, -2,   6,   0,   4,
      -3,   9,  12,   9, 14,  10,   3,   2,
      -6,   3,  13,  19,  7,  10,  -3,  -9,
     -12,  -3,   8,  10, 13,   3,  -7, -15,
     -14, -18,  -7,  -1,  4,  -9, -15, -27,
     -23,  -9, -23,  -5, -9, -16,  -5, -17},
    {  // torre
      13, 10, 18, 15, 12,  12,   8,   5,
      11, 13, 13, 11, -3,   3,   8,   3,
       7,  7,  7,  5,  4,  -3,  -5,  -3,
       4,  3, 13,  1,  2,   1,  -1,   2,
       3,  5,  8,  4, -5,  -6,  -8, -11,
      -4,  0, -5, -1, -7, -12,  -8, -16,
      -6, -6,  0,  2, -9,  -9, -11,  -3,
      -9,  2,  3, -1, -5, -13,   4, -20},
    {  // dama
      -9,  22,  22,  27,  27,  19,  10,  20,
     -17,  20,  32,  41,  58,  25,  30,   0,
     -20,   6,   9,  49,  47,  35,  19,   9,
       3,  22,  24,  45,  57,  40,  57,  36,
     -18,  28,  19,  47,  31,  34,  39,  23,
     -16, -27,  15,   6,   9,  17,  10,   5,
     -22, -23, -30, -16, -16, -23, -36, -32,
     -33, -28, -22, -43,  -5, -32, -20, -41},
    {  // rei
     -74, -35, -18, -18, -11,  15,   4, -17,
     -12,  17,  14,  17,  17,  38,  23,  11,
      10,  17,  23,  15,  20,  45,  44,  13,
      -8,  22,  24,  27,  26,  33,  26,   3,
     -18,  -4,  21,  24,  27,  23,   9, -11,
     -19,  -3,  11,  21,  23,  16,   7,  -9,
     -27, -11,   4,  13,  14,   4,  -5, -17,
     -53, -34, -21, -11, -28, -14, -24, -43},
};

// Bônus de peão passado por fileira relativa
const int MOB_SIZE[4] = {9, 14, 15, 28};
const int MOB_BASE[4] = {prm::MOB_N, prm::MOB_B, prm::MOB_R, prm::MOB_Q};

int non_pawn_material(const Position& pos, Color c) {
    return popcount(pos.pieces(c, KNIGHT)) * MG_VALUE[KNIGHT] +
           popcount(pos.pieces(c, BISHOP)) * MG_VALUE[BISHOP] +
           popcount(pos.pieces(c, ROOK)) * MG_VALUE[ROOK] +
           popcount(pos.pieces(c, QUEEN)) * MG_VALUE[QUEEN];
}

#if __has_include("weights.inc")
const Score TUNED[] = {
#include "weights.inc"
};
#define XQ_HAS_TUNED 1
#endif

}  // namespace

Score W[NPARAMS];
int MgTable[12][64], EgTable[12][64];
const int PhaseInc[6] = {0, 1, 1, 2, 4, 0};

void eval_set_defaults() {
    using namespace prm;
    for (auto& w : W) w = Score{};
    const int mobMg[4] = {4, 5, 2, 1}, mobEg[4] = {4, 5, 4, 2}, mobTyp[4] = {4, 7, 7, 14};
    for (int pt = PAWN; pt <= KING; pt++) {
        W[VALUE + pt] = {MG_VALUE[pt], EG_VALUE[pt]};
        for (int i = 0; i < 64; i++) W[PST + pt * 64 + i] = {MG_PST[pt][i], EG_PST[pt][i]};
    }
    for (int k = 0; k < 4; k++)
        for (int m = 0; m < MOB_SIZE[k]; m++)
            W[MOB_BASE[k] + m] = {mobMg[k] * (m - mobTyp[k]), mobEg[k] * (m - mobTyp[k])};
    const int pm[8] = {0, 5, 10, 15, 30, 50, 80, 0}, pe[8] = {0, 10, 15, 25, 45, 75, 120, 0};
    const int conn[8] = {0, 4, 6, 9, 15, 25, 40, 0};
    for (int r = 0; r < 8; r++) {
        const int w = r >= 3 ? 5 * r - 13 : 0;
        W[PASSED + r] = {pm[r], pe[r]};
        W[PASSED_FREE + r] = {0, pe[r] / 3};
        W[PASSED_KTHEM + r] = {0, 2 * w};
        W[PASSED_KUS + r] = {0, -w};
        W[PASSED_BLOCKED + r] = {-pm[r] / 2, -pe[r] / 2};
        W[CONNECTED + r] = {conn[r], conn[r] / 2};
    }
    W[DOUBLED] = {-5, -15};
    W[ISOLATED] = {-10, -10};
    W[BACKWARD] = {-5, -5};
    W[OUTPOST] = {25, 12};
    W[OUTPOST + 1] = {12, 6};
    W[ROOK_OPEN] = {25, 10};
    W[ROOK_SEMI] = {12, 5};
    W[ROOK_7TH] = {15, 30};
    W[BISHOP_PAIR] = {30, 50};
    W[SHIELD] = {12, 0};
    W[SHIELD + 1] = {6, 0};
    W[SHIELD + 2] = {-18, 0};
    W[SHIELD + 3] = {-12, 0};
    W[THREAT_PAWN] = {50, 30};
    W[HANGING] = {20, 15};
    const Score tm[6] = {{5, 15}, {20, 20}, {20, 20}, {40, 30}, {40, 30}, {0, 0}};
    const Score tr[6] = {{2, 15}, {20, 20}, {20, 20}, {10, 10}, {40, 30}, {0, 0}};
    for (int i = 0; i < 6; i++) W[THREAT_MINOR + i] = tm[i], W[THREAT_ROOK + i] = tr[i];
    W[TEMPO] = {15, 15};
    const int zone[6] = {0, 8, 8, 10, 14, 0}, chk[6] = {0, 30, 20, 35, 25, 0};
    for (int i = 0; i < 6; i++) W[KS_ZONE + i] = {zone[i], 0}, W[KS_CHECK + i] = {chk[i], 0};
    W[KS_ATTACKERS] = {10, 0};
    W[KS_WEAK] = {8, 0};
    W[KS_NOQUEEN] = {-100, 0};
}

void eval_build_tables() {
    using namespace prm;
    for (int pt = PAWN; pt <= KING; pt++) {
        for (int sq = 0; sq < 64; sq++) {
            // Tabelas com a8 no índice 0: para as brancas, a casa a1=0 é o índice 56
            const Score v = W[VALUE + pt];
            const Score w = W[PST + pt * 64 + (sq ^ 56)], b = W[PST + pt * 64 + sq];
            MgTable[make_piece(WHITE, PieceType(pt))][sq] = v.mg + w.mg;
            EgTable[make_piece(WHITE, PieceType(pt))][sq] = v.eg + w.eg;
            MgTable[make_piece(BLACK, PieceType(pt))][sq] = v.mg + b.mg;
            EgTable[make_piece(BLACK, PieceType(pt))][sq] = v.eg + b.eg;
        }
    }
}

void init_eval() {
    eval_set_defaults();
#ifdef XQ_HAS_TUNED
    static_assert(sizeof(TUNED) / sizeof(TUNED[0]) == NPARAMS, "weights.inc não bate com eval_params.h");
    for (int i = 0; i < NPARAMS; i++) W[i] = TUNED[i];
#endif
    eval_build_tables();
    nnue::load_embedded();
}

const char* eval_term_name(int i, int* offset) {
    static const char* names[] = {
#define XQ_NAME(name, n) #name,
        EVAL_TERMS(XQ_NAME)
#undef XQ_NAME
    };
    static const int sizes[] = {
#define XQ_SIZE(name, n) n,
        EVAL_TERMS(XQ_SIZE)
#undef XQ_SIZE
    };
    int start = 0;
    for (int t = 0; t < int(sizeof(sizes) / sizeof(int)); t++) {
        if (i < start + sizes[t]) {
            *offset = i - start;
            return names[t];
        }
        start += sizes[t];
    }
    *offset = 0;
    return "?";
}

namespace {

template <bool TRACE>
int eval_impl(const Position& pos, EvalTrace* tr) {
    using namespace prm;
    int mg[2] = {0, 0}, eg[2] = {0, 0};
    int danger[2] = {0, 0};  // perigo contra o rei de cada cor
    auto add = [&](int c, int idx, int n) {
        mg[c] += W[idx].mg * n;
        eg[c] += W[idx].eg * n;
        if constexpr (TRACE) tr->coef[idx][c] += n;
    };
    auto add_ks = [&](int c, int idx, int n) {
        danger[c] += W[idx].mg * n;
        if constexpr (TRACE) tr->coef[idx][c] += n;
    };

    if constexpr (TRACE) {  // material e tabelas já vêm somados em pos.psqMg/psqEg
        for (int c = WHITE; c <= BLACK; c++)
            for (int pt = PAWN; pt <= KING; pt++) {
                U64 b = pos.pieces(Color(c), PieceType(pt));
                while (b) {
                    const int sq = pop_lsb(b);
                    tr->coef[VALUE + pt][c]++;
                    tr->coef[PST + pt * 64 + (c == WHITE ? sq ^ 56 : sq)][c]++;
                }
            }
    }

    const U64 all = pos.occ[2];
    const U64 pawns[2] = {pos.pieces(WHITE, PAWN), pos.pieces(BLACK, PAWN)};
    const U64 pawnAtt[2] = {pawn_attacks_bb(pawns[WHITE], WHITE), pawn_attacks_bb(pawns[BLACK], BLACK)};
    const int ksq[2] = {pos.king_sq(WHITE), pos.king_sq(BLACK)};
    U64 attackedBy[2][6] = {};
    U64 attacked[2];
    int zoneAttackers[2] = {0, 0};  // peças inimigas atacando a zona do rei de cada cor
    for (int c = WHITE; c <= BLACK; c++) {
        attackedBy[c][PAWN] = pawnAtt[c];
        attackedBy[c][KING] = KingAttacks[ksq[c]];
        attacked[c] = pawnAtt[c] | KingAttacks[ksq[c]];
    }

    // 1ª passagem: peças, mobilidade e mapas de ataque
    for (int c = WHITE; c <= BLACK; c++) {
        const Color us = Color(c), them = ~us;
        const U64 ourPawns = pawns[us], theirPawns = pawns[them];
        const U64 area = ~(ourPawns | pos.pieces(us, KING) | pawnAtt[them]);  // casas úteis
        const U64 zone = KingAttacks[ksq[them]] | bit(ksq[them]);

        for (int pt = KNIGHT; pt <= QUEEN; pt++) {
            U64 b = pos.pieces(us, PieceType(pt));
            while (b) {
                const int sq = pop_lsb(b);
                const int file = sq & 7, rr = us == WHITE ? (sq >> 3) : 7 - (sq >> 3);
                U64 att;
                switch (pt) {
                    case KNIGHT: att = KnightAttacks[sq]; break;
                    // bispos e torres "atravessam" a própria dama (bateria)
                    case BISHOP: att = bishop_attacks(sq, all ^ pos.pieces(us, QUEEN)); break;
                    case ROOK: att = rook_attacks(sq, all ^ pos.pieces(us, QUEEN) ^ pos.pieces(us, ROOK)); break;
                    default: att = queen_attacks(sq, all); break;
                }
                attacked[us] |= att;
                attackedBy[us][pt] |= att;
                add(us, MOB_BASE[pt - 1] + std::min(popcount(att & area), MOB_SIZE[pt - 1] - 1), 1);

                if (att & zone) {
                    zoneAttackers[them]++;
                    add_ks(them, KS_ZONE + pt, popcount(att & zone));
                }

                if (pt == KNIGHT || pt == BISHOP) {
                    // Posto avançado: protegido por peão e fora do alcance dos peões inimigos
                    if (rr >= 3 && rr <= 5 && (PawnAttacks[them][sq] & ourPawns) &&
                        !(PassedMask[us][sq] & AdjFilesMask[file] & theirPawns))
                        add(us, OUTPOST + (pt == BISHOP), 1);
                } else if (pt == ROOK) {
                    if (!(ourPawns & FileMask[file]))
                        add(us, (theirPawns & FileMask[file]) ? ROOK_SEMI : ROOK_OPEN, 1);
                    const int kr = us == WHITE ? (ksq[them] >> 3) : 7 - (ksq[them] >> 3);
                    if (rr == 6 && kr == 7) add(us, ROOK_7TH, 1);
                }
            }
        }
        if (popcount(pos.pieces(us, BISHOP)) >= 2) add(us, BISHOP_PAIR, 1);
    }

    // 2ª passagem: peões, rei e ameaças (precisam dos mapas de ataque completos)
    for (int c = WHITE; c <= BLACK; c++) {
        const Color us = Color(c), them = ~us;
        const U64 ourPawns = pawns[us], theirPawns = pawns[them];
        const int up = us == WHITE ? 8 : -8;

        U64 b = ourPawns;
        while (b) {
            const int sq = pop_lsb(b);
            const int file = sq & 7, rr = us == WHITE ? (sq >> 3) : 7 - (sq >> 3);
            const int stop = sq + up;
            const bool isolated = !(ourPawns & AdjFilesMask[file]);
            if (ForwardMask[us][sq] & ourPawns) add(us, DOUBLED, 1);
            if (isolated) add(us, ISOLATED, 1);
            const bool supported = PawnAttacks[them][sq] & ourPawns;
            const bool phalanx = AdjFilesMask[file] & RankMask[sq >> 3] & ourPawns;
            if (supported || phalanx)
                add(us, CONNECTED + rr, 1);
            else if (!isolated && !(ourPawns & AdjFilesMask[file] & PassedMask[them][stop]) &&
                     (pawnAtt[them] & bit(stop)))
                add(us, BACKWARD, 1);  // atrasado: sem apoio possível e casa da frente controlada

            if (!(theirPawns & PassedMask[us][sq])) {  // passado
                add(us, PASSED + rr, 1);
                add(us, PASSED_KTHEM + rr, std::min(Distance[ksq[them]][stop], 5));
                add(us, PASSED_KUS + rr, std::min(Distance[ksq[us]][stop], 5));
                if (!(ForwardMask[us][sq] & all)) add(us, PASSED_FREE + rr, 1);
                else if (pos.board[stop] != NO_PIECE) add(us, PASSED_BLOCKED + rr, 1);
            }
        }

        // Escudo de peões e colunas abertas perto do rei
        const int k = ksq[us], kf = k & 7;
        const int kr = us == WHITE ? (k >> 3) : 7 - (k >> 3);
        if (kr <= 1) {
            for (int f = std::max(0, kf - 1); f <= std::min(7, kf + 1); f++) {
                const U64 ours = ourPawns & FileMask[f], theirs = theirPawns & FileMask[f];
                if (!ours) {
                    add(us, SHIELD + 2, 1);
                    if (!theirs) add(us, SHIELD + 3, 1);
                } else {
                    const int s = us == WHITE ? lsb(ours) : msb(ours);
                    const int pr = us == WHITE ? (s >> 3) : 7 - (s >> 3);
                    if (pr == 1) add(us, SHIELD, 1);
                    else if (pr == 2) add(us, SHIELD + 1, 1);
                }
            }
        }

        // Ameaças nossas contra as peças deles
        const U64 theirPieces = pos.occ[them] & ~theirPawns & ~pos.pieces(them, KING);
        add(us, THREAT_PAWN, popcount(theirPieces & pawnAtt[us]));
        add(us, HANGING, popcount(theirPieces & attacked[us] & ~attacked[them]));
        const U64 byMinor = (theirPieces | (theirPawns & ~attacked[them])) &
                            (attackedBy[us][KNIGHT] | attackedBy[us][BISHOP]);
        const U64 byRook = (pos.pieces(them, QUEEN) | (pos.occ[them] & ~pos.pieces(them, KING) & ~attacked[them])) &
                           attackedBy[us][ROOK];
        for (int pt = PAWN; pt <= QUEEN; pt++) {
            const U64 tp = pos.pieces(them, PieceType(pt));
            if (byMinor & tp) add(us, THREAT_MINOR + pt, popcount(byMinor & tp));
            if (byRook & tp) add(us, THREAT_ROOK + pt, popcount(byRook & tp));
        }

        // Perigo ao nosso rei
        const U64 zone = KingAttacks[k] | bit(k);
        const U64 safe = ~attacked[us] & ~pos.occ[them];
        const U64 rookLines = rook_attacks(k, all), bishopLines = bishop_attacks(k, all);
        add_ks(us, KS_CHECK + KNIGHT, popcount(KnightAttacks[k] & safe & attackedBy[them][KNIGHT]));
        add_ks(us, KS_CHECK + BISHOP, popcount(bishopLines & safe & attackedBy[them][BISHOP]));
        add_ks(us, KS_CHECK + ROOK, popcount(rookLines & safe & attackedBy[them][ROOK]));
        add_ks(us, KS_CHECK + QUEEN, popcount((rookLines | bishopLines) & safe & attackedBy[them][QUEEN]));
        add_ks(us, KS_ATTACKERS, zoneAttackers[us]);
        const U64 defended = attackedBy[us][PAWN] | attackedBy[us][KNIGHT] | attackedBy[us][BISHOP] |
                             attackedBy[us][ROOK];
        add_ks(us, KS_WEAK, popcount(zone & attacked[them] & ~defended));
        const bool theyHaveQueen = pos.pieces(them, QUEEN);
        if (!theyHaveQueen) add_ks(us, KS_NOQUEEN, 1);
        const bool active = zoneAttackers[us] >= 2 || (zoneAttackers[us] >= 1 && theyHaveQueen);
        if constexpr (TRACE) tr->ksActive[us] = active;
        if (active && danger[us] > 0) {
            mg[us] -= danger[us] * danger[us] / 720;
            eg[us] -= danger[us] / 20;
        }
    }

    add(pos.side, TEMPO, 1);

    const int phase = pos.phase > 24 ? 24 : pos.phase;
    const int mgScore = pos.psqMg + mg[WHITE] - mg[BLACK];
    const int egScore = pos.psqEg + eg[WHITE] - eg[BLACK];
    int score = (mgScore * phase + egScore * (24 - phase)) / 24;

    // Fator de empate
    int scale = 64;
    const Color strong = score > 0 ? WHITE : BLACK;
    if (!pos.pieces(strong, PAWN) && non_pawn_material(pos, strong) - non_pawn_material(pos, ~strong) < 400) {
        scale = 8;  // final sem peões com pouca vantagem
    } else {
        // Bispos de cores opostas, sem outras peças
        const U64 wb = pos.pieces(WHITE, BISHOP), bb = pos.pieces(BLACK, BISHOP);
        const U64 others = pos.pieces(WHITE, KNIGHT) | pos.pieces(BLACK, KNIGHT) | pos.pieces(WHITE, ROOK) |
                           pos.pieces(BLACK, ROOK) | pos.pieces(WHITE, QUEEN) | pos.pieces(BLACK, QUEEN);
        const U64 light = 0x55AA55AA55AA55AAULL;
        if (!others && popcount(wb) == 1 && popcount(bb) == 1 && !(wb & light) != !(bb & light)) scale = 32;
    }
    if constexpr (TRACE) tr->scale = scale;
    score = score * scale / 64;

    return pos.side == WHITE ? score : -score;
}

}  // namespace

int evaluate(const Position& pos) {
    if (nnue::enabled) return nnue::output(pos.acc[pos.side], pos.acc[~pos.side]);
    return eval_impl<false>(pos, nullptr);
}

void eval_trace(const Position& pos, EvalTrace& t) {
    std::memset(&t, 0, sizeof(t));
    eval_impl<true>(pos, &t);
}
