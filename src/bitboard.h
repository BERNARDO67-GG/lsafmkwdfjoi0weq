#pragma once
// Bitboards: tabelas de ataque e utilitários de bits.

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

void init_bitboards();
U64 bishop_attacks(int sq, U64 occ);
U64 rook_attacks(int sq, U64 occ);
inline U64 queen_attacks(int sq, U64 occ) { return bishop_attacks(sq, occ) | rook_attacks(sq, occ); }
