#pragma once
// Tipos básicos do motor: cores, peças, casas e codificação de lances.

#include <cstdint>
#include <string>

using U64 = uint64_t;

constexpr int MAX_PLY = 128;
constexpr int INF = 30000;
constexpr int MATE = 29000;
constexpr int MATE_BOUND = MATE - MAX_PLY;  // acima disto o placar é "mate em N"

enum Color { WHITE = 0, BLACK = 1 };
inline Color operator~(Color c) { return Color(c ^ 1); }

enum PieceType { PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING, NO_TYPE };
enum Piece { WP, WN, WB, WR, WQ, WK, BP, BN, BB, BR, BQ, BK, NO_PIECE };

inline Piece make_piece(Color c, PieceType t) { return Piece(c * 6 + t); }
inline PieceType type_of(Piece p) { return PieceType(p % 6); }
inline Color color_of(Piece p) { return Color(p / 6); }

// Casas: a1 = 0, b1 = 1, ..., h8 = 63
enum Square {
    A1, B1, C1, D1, E1, F1, G1, H1,
    A2, B2, C2, D2, E2, F2, G2, H2,
    A3, B3, C3, D3, E3, F3, G3, H3,
    A4, B4, C4, D4, E4, F4, G4, H4,
    A5, B5, C5, D5, E5, F5, G5, H5,
    A6, B6, C6, D6, E6, F6, G6, H6,
    A7, B7, C7, D7, E7, F7, G7, H7,
    A8, B8, C8, D8, E8, F8, G8, H8
};

// Direitos de roque
enum CastlingRight { WK_CASTLE = 1, WQ_CASTLE = 2, BK_CASTLE = 4, BQ_CASTLE = 8 };

// Lance em 16 bits: origem (6) | destino (6) | flags (4)
using Move = uint16_t;
constexpr Move MOVE_NONE = 0;

enum MoveFlag {
    QUIET = 0,
    DOUBLE_PUSH = 1,
    KING_CASTLE = 2,
    QUEEN_CASTLE = 3,
    CAPTURE = 4,
    EP_CAPTURE = 5,
    PROMO = 8,           // + (peça - CAVALO)
    PROMO_CAPTURE = 12   // + (peça - CAVALO)
};

inline Move encode_move(int from, int to, int flag) { return Move(from | (to << 6) | (flag << 12)); }
inline int from_sq(Move m) { return m & 63; }
inline int to_sq(Move m) { return (m >> 6) & 63; }
inline int move_flag(Move m) { return m >> 12; }
inline bool is_capture(Move m) { return (m >> 12) & 4; }
inline bool is_promo(Move m) { return (m >> 12) & 8; }
inline PieceType promo_type(Move m) { return PieceType(((m >> 12) & 3) + KNIGHT); }
