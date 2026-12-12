#pragma once
// Bitboards: tabelas de ataque (magic bitboards para peças deslizantes) e utilitários de bits.

#include "types.h"

inline U64 bit(int sq) { return 1ULL << sq; }
inline int lsb(U64 b) { return __builtin_ctzll(b); }
inline int msb(U64 b) { return 63 - __builtin_clzll(b); }
inline int popcount(U64 b) { return __builtin_popcountll(b); }
inline int pop_lsb(U64& b) { int s = lsb(b); b &= b - 1; return s; }

extern U64 PawnAttacks[2][64];
extern U64 KnightAttacks[64];
extern U64 KingAttacks[64];
extern U64 FileMask[8];
extern U64 RankMask[8];
extern U64 AdjFilesMask[8];
extern U64 PassedMask[2][64];
extern U64 ForwardMask[2][64];   // casas à frente na mesma coluna
extern int Distance[64][64];     // distância de rei (Chebyshev)

struct Magic {
    U64 mask;
    U64 magic;
    U64* attacks;
    int shift;
    unsigned index(U64 occ) const { return unsigned(((occ & mask) * magic) >> shift); }
};
extern Magic RookMagics[64];
extern Magic BishopMagics[64];

void init_bitboards();

inline U64 bishop_attacks(int sq, U64 occ) { return BishopMagics[sq].attacks[BishopMagics[sq].index(occ)]; }
inline U64 rook_attacks(int sq, U64 occ) { return RookMagics[sq].attacks[RookMagics[sq].index(occ)]; }
inline U64 queen_attacks(int sq, U64 occ) { return bishop_attacks(sq, occ) | rook_attacks(sq, occ); }

inline U64 pawn_attacks_bb(U64 pawns, Color c) {
    const U64 notA = ~FileMask[0], notH = ~FileMask[7];
    return c == WHITE ? (((pawns & notA) << 7) | ((pawns & notH) << 9))
                      : (((pawns & notA) >> 9) | ((pawns & notH) >> 7));
}
