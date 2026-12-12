#include "bitboard.h"

U64 PawnAttacks[2][64];
U64 KnightAttacks[64];
U64 KingAttacks[64];
U64 FileMask[8];
U64 RankMask[8];
U64 AdjFilesMask[8];
U64 PassedMask[2][64];

namespace {

// Direções: 0 N, 1 S, 2 L, 3 O, 4 NE, 5 NO, 6 SE, 7 SO
enum Dir { N, S, E, W, NE, NW, SE, SW };
const int DR[8] = {1, -1, 0, 0, 1, 1, -1, -1};
const int DF[8] = {0, 0, 1, -1, 1, -1, 1, -1};

U64 Rays[8][64];

bool on_board(int r, int f) { return r >= 0 && r < 8 && f >= 0 && f < 8; }

// Ataque deslizante numa direção: corta o raio no primeiro bloqueador.
// Direções "positivas" (índice da casa cresce) usam o bit menos significativo.
template <bool Positive>
inline U64 ray_attacks(int sq, U64 occ, int d) {
    U64 a = Rays[d][sq];
    U64 blockers = a & occ;
    if (blockers) {
        int s = Positive ? lsb(blockers) : msb(blockers);
        a ^= Rays[d][s];
    }
    return a;
}

}  // namespace

void init_bitboards() {
    const int knightD[8][2] = {{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
    const int kingD[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};

    for (int f = 0; f < 8; f++) FileMask[f] = 0x0101010101010101ULL << f;
    for (int r = 0; r < 8; r++) RankMask[r] = 0xFFULL << (8 * r);
    for (int f = 0; f < 8; f++)
        AdjFilesMask[f] = (f > 0 ? FileMask[f - 1] : 0) | (f < 7 ? FileMask[f + 1] : 0);

    for (int sq = 0; sq < 64; sq++) {
        int r = sq / 8, f = sq % 8;

        PawnAttacks[WHITE][sq] = PawnAttacks[BLACK][sq] = 0;
        for (int df : {-1, 1}) {
            if (on_board(r + 1, f + df)) PawnAttacks[WHITE][sq] |= bit((r + 1) * 8 + f + df);
            if (on_board(r - 1, f + df)) PawnAttacks[BLACK][sq] |= bit((r - 1) * 8 + f + df);
        }

        KnightAttacks[sq] = KingAttacks[sq] = 0;
        for (int i = 0; i < 8; i++) {
            if (on_board(r + knightD[i][0], f + knightD[i][1]))
                KnightAttacks[sq] |= bit((r + knightD[i][0]) * 8 + f + knightD[i][1]);
            if (on_board(r + kingD[i][0], f + kingD[i][1]))
                KingAttacks[sq] |= bit((r + kingD[i][0]) * 8 + f + kingD[i][1]);
        }

        for (int d = 0; d < 8; d++) {
            Rays[d][sq] = 0;
            int rr = r + DR[d], ff = f + DF[d];
            while (on_board(rr, ff)) {
                Rays[d][sq] |= bit(rr * 8 + ff);
                rr += DR[d];
                ff += DF[d];
            }
        }

        // Máscara de peão passado: casas à frente na mesma coluna e nas adjacentes
        PassedMask[WHITE][sq] = PassedMask[BLACK][sq] = 0;
        U64 files = FileMask[f] | AdjFilesMask[f];
        for (int rr = r + 1; rr < 8; rr++) PassedMask[WHITE][sq] |= files & RankMask[rr];
        for (int rr = r - 1; rr >= 0; rr--) PassedMask[BLACK][sq] |= files & RankMask[rr];
    }
}

U64 rook_attacks(int sq, U64 occ) {
    return ray_attacks<true>(sq, occ, N) | ray_attacks<false>(sq, occ, S) |
           ray_attacks<true>(sq, occ, E) | ray_attacks<false>(sq, occ, W);
}

U64 bishop_attacks(int sq, U64 occ) {
    return ray_attacks<true>(sq, occ, NE) | ray_attacks<true>(sq, occ, NW) |
           ray_attacks<false>(sq, occ, SE) | ray_attacks<false>(sq, occ, SW);
}
