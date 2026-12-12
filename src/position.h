#pragma once
// Representação do tabuleiro, geração de lances e execução/desfazer lances.

#include <string>
#include <vector>

#include "bitboard.h"
#include "nnue.h"

extern const char* START_FEN;

struct MoveList {
    Move moves[256];
    int scores[256];
    int count = 0;
    void add(Move m) { moves[count++] = m; }
};

// Estado necessário para desfazer um lance
struct StateInfo {
    U64 key;
    int castling;
    int ep;
    int halfmove;
    Piece captured;
};

class Position {
public:
    U64 bb[12];        // um bitboard por peça
    U64 occ[3];        // ocupação: brancas, pretas, todas
    Piece board[64];   // peça em cada casa
    Color side;
    int castling;
    int ep;            // casa de en passant ou -1
    int halfmove;      // contador da regra dos 50 lances
    int fullmove;
    U64 key;           // hash Zobrist
    U64 pawnKey;       // hash só dos peões (para o histórico de correção)
    int psqMg, psqEg;  // material + tabelas posicionais (brancas - pretas), atualizados a cada lance
    int phase;         // fase do jogo (24 = todas as peças, 0 = só reis e peões)
    alignas(64) int16_t acc[2][nnue::HID];  // acumulador da rede neural, por perspectiva
    std::vector<StateInfo> history;

    static void init_zobrist();

    Position();
    bool set_fen(const std::string& fen);
    std::string fen() const;
    void print(bool flip = false) const;

    U64 pieces(Color c, PieceType t) const { return bb[c * 6 + t]; }
    int king_sq(Color c) const { return lsb(bb[make_piece(c, KING)]); }
    bool is_attacked(int sq, Color by) const;
    bool in_check() const { return is_attacked(king_sq(side), ~side); }
    U64 attackers_to(int sq, U64 occupied) const;
    int see(Move m) const;  // troca estática: ganho material esperado do lance, em centipeões

    // Lances pseudo-legais (legalidade é verificada em make_move)
    void gen_moves(MoveList& list, bool capturesOnly = false) const;
    void gen_legal(MoveList& list);

    bool make_move(Move m);   // retorna false (e desfaz) se o lance deixa o rei em xeque
    void unmake_move(Move m);
    void make_null();
    void unmake_null();

    bool is_repetition() const;
    int repetition_count() const;
    bool insufficient_material() const;
    bool has_non_pawn_material(Color c) const;
    U64 compute_key() const;
    void refresh_accumulator();  // recalcula o acumulador do zero

    Move parse_move(const std::string& s);  // aceita notação UCI (e2e4) ou SAN (Cf3, exd5, O-O)
    std::string move_to_san(Move m);

private:
    void put_piece(Piece p, int sq);
    void remove_piece(int sq);
    void move_piece(int from, int to);
};

std::string square_name(int sq);
std::string move_to_uci(Move m);

U64 perft(Position& pos, int depth);
void perft_divide(Position& pos, int depth);
bool run_perft_suite();
void bench(int depth);
