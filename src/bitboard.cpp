#include "bitboard.h"

#include <algorithm>
#include <cstdlib>

U64 PawnAttacks[2][64];
U64 KnightAttacks[64];
U64 KingAttacks[64];
U64 FileMask[8];
U64 RankMask[8];
U64 AdjFilesMask[8];
U64 PassedMask[2][64];
U64 ForwardMask[2][64];
int Distance[64][64];
Magic RookMagics[64];
Magic BishopMagics[64];

namespace {

U64 RookTable[0x19000];   // 102400 entradas
U64 BishopTable[0x1480];  // 5248 entradas

bool on_board(int r, int f) { return r >= 0 && r < 8 && f >= 0 && f < 8; }

// Ataque deslizante "lento", casa a casa; usado só para montar as tabelas
U64 slide(int sq, U64 occ, const int dirs[4][2]) {
    U64 a = 0;
    for (int d = 0; d < 4; d++) {
        int r = sq / 8 + dirs[d][0], f = sq % 8 + dirs[d][1];
        while (on_board(r, f)) {
            a |= bit(r * 8 + f);
            if (occ & bit(r * 8 + f)) break;
            r += dirs[d][0];
            f += dirs[d][1];
        }
    }
    return a;
}

const int ROOK_DIRS[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
const int BISHOP_DIRS[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

// Procura, para cada casa, um número "mágico" que leva cada ocupação relevante
// a um índice sem colisões destrutivas na tabela de ataques.
void init_magics(Magic* magics, U64* table, const int dirs[4][2]) {
    U64 seed = 0x2545F4914F6CDD1DULL;
    auto rnd = [&seed]() {
        seed ^= seed >> 12;
        seed ^= seed << 25;
        seed ^= seed >> 27;
        return seed * 2685821657736338717ULL;
    };
    static U64 occs[4096], refs[4096];
    static int epoch[4096];
    int attempt = 0;
    U64* next = table;

    for (int sq = 0; sq < 64; sq++) {
        Magic& m = magics[sq];
        const U64 edges = ((RankMask[0] | RankMask[7]) & ~RankMask[sq / 8]) |
                          ((FileMask[0] | FileMask[7]) & ~FileMask[sq % 8]);
        m.mask = slide(sq, 0, dirs) & ~edges;
        const int bits = popcount(m.mask);
        m.shift = 64 - bits;
        m.attacks = next;
        const int size = 1 << bits;
        next += size;

        // Enumera todos os subconjuntos da máscara (carry-rippler)
        int n = 0;
        U64 b = 0;
        do {
            occs[n] = b;
            refs[n] = slide(sq, b, dirs);
            n++;
            b = (b - m.mask) & m.mask;
        } while (b);

        for (int i = 0; i < 4096; i++) epoch[i] = 0;
        while (true) {
            do m.magic = rnd() & rnd() & rnd();
            while (popcount((m.mask * m.magic) >> 56) < 6);
            attempt++;
            bool ok = true;
            for (int i = 0; i < n && ok; i++) {
                unsigned idx = m.index(occs[i]);
                if (epoch[idx] < attempt) {
                    epoch[idx] = attempt;
                    m.attacks[idx] = refs[i];
                } else if (m.attacks[idx] != refs[i]) {
                    ok = false;
                }
            }
            if (ok) break;
        }
    }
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
        const int r = sq / 8, f = sq % 8;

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

        PassedMask[WHITE][sq] = PassedMask[BLACK][sq] = 0;
        ForwardMask[WHITE][sq] = ForwardMask[BLACK][sq] = 0;
        const U64 files = FileMask[f] | AdjFilesMask[f];
        for (int rr = r + 1; rr < 8; rr++) {
            PassedMask[WHITE][sq] |= files & RankMask[rr];
            ForwardMask[WHITE][sq] |= FileMask[f] & RankMask[rr];
        }
        for (int rr = r - 1; rr >= 0; rr--) {
            PassedMask[BLACK][sq] |= files & RankMask[rr];
            ForwardMask[BLACK][sq] |= FileMask[f] & RankMask[rr];
        }

        for (int s2 = 0; s2 < 64; s2++)
            Distance[sq][s2] = std::max(std::abs(r - s2 / 8), std::abs(f - s2 % 8));
    }

    init_magics(RookMagics, RookTable, ROOK_DIRS);
    init_magics(BishopMagics, BishopTable, BISHOP_DIRS);
}
