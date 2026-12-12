#include "position.h"

#include "eval.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <iostream>
#include <sstream>

const char* START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

namespace {

U64 zPiece[12][64], zCastle[16], zEp[8], zSide;
int CastleMask[64];
const char* PIECE_CHARS = "PNBRQKpnbrqk";

}  // namespace

std::string square_name(int sq) {
    std::string s;
    s += char('a' + (sq & 7));
    s += char('1' + (sq >> 3));
    return s;
}

std::string move_to_uci(Move m) {
    if (m == MOVE_NONE) return "0000";
    std::string s = square_name(from_sq(m)) + square_name(to_sq(m));
    if (is_promo(m)) s += "nbrq"[promo_type(m) - KNIGHT];
    return s;
}

void Position::init_zobrist() {
    U64 s = 0x9E3779B97F4A7C15ULL;
    auto rnd = [&s]() {
        s ^= s >> 12;
        s ^= s << 25;
        s ^= s >> 27;
        return s * 2685821657736338717ULL;
    };
    for (auto& p : zPiece)
        for (auto& k : p) k = rnd();
    for (auto& k : zCastle) k = rnd();
    for (auto& k : zEp) k = rnd();
    zSide = rnd();

    for (int& m : CastleMask) m = 15;
    CastleMask[A1] = 15 & ~WQ_CASTLE;
    CastleMask[H1] = 15 & ~WK_CASTLE;
    CastleMask[E1] = 15 & ~(WK_CASTLE | WQ_CASTLE);
    CastleMask[A8] = 15 & ~BQ_CASTLE;
    CastleMask[H8] = 15 & ~BK_CASTLE;
    CastleMask[E8] = 15 & ~(BK_CASTLE | BQ_CASTLE);
}

Position::Position() { set_fen(START_FEN); }

void Position::put_piece(Piece p, int sq) {
    bb[p] |= bit(sq);
    occ[color_of(p)] |= bit(sq);
    occ[2] |= bit(sq);
    board[sq] = p;
    key ^= zPiece[p][sq];
    if (type_of(p) == PAWN) pawnKey ^= zPiece[p][sq];
    if (nnue::enabled) nnue::add(acc, p, sq);
    const int s = color_of(p) == WHITE ? 1 : -1;
    psqMg += s * MgTable[p][sq];
    psqEg += s * EgTable[p][sq];
    phase += PhaseInc[type_of(p)];
}

void Position::remove_piece(int sq) {
    Piece p = board[sq];
    bb[p] &= ~bit(sq);
    occ[color_of(p)] &= ~bit(sq);
    occ[2] &= ~bit(sq);
    board[sq] = NO_PIECE;
    key ^= zPiece[p][sq];
    if (type_of(p) == PAWN) pawnKey ^= zPiece[p][sq];
    if (nnue::enabled) nnue::sub(acc, p, sq);
    const int s = color_of(p) == WHITE ? 1 : -1;
    psqMg -= s * MgTable[p][sq];
    psqEg -= s * EgTable[p][sq];
    phase -= PhaseInc[type_of(p)];
}

void Position::move_piece(int from, int to) {
    Piece p = board[from];
    U64 m = bit(from) | bit(to);
    bb[p] ^= m;
    occ[color_of(p)] ^= m;
    occ[2] ^= m;
    board[to] = p;
    board[from] = NO_PIECE;
    key ^= zPiece[p][from] ^ zPiece[p][to];
    if (type_of(p) == PAWN) pawnKey ^= zPiece[p][from] ^ zPiece[p][to];
    if (nnue::enabled) nnue::move(acc, p, from, to);
    const int s = color_of(p) == WHITE ? 1 : -1;
    psqMg += s * (MgTable[p][to] - MgTable[p][from]);
    psqEg += s * (EgTable[p][to] - EgTable[p][from]);
}

void Position::refresh_accumulator() {
    for (int c = 0; c < 2; c++) std::memcpy(acc[c], nnue::net.b0, sizeof(acc[c]));
    if (!nnue::enabled) return;
    for (int sq = 0; sq < 64; sq++)
        if (board[sq] != NO_PIECE) nnue::add(acc, board[sq], sq);
}

U64 Position::compute_key() const {
    U64 k = 0;
    for (int sq = 0; sq < 64; sq++)
        if (board[sq] != NO_PIECE) k ^= zPiece[board[sq]][sq];
    k ^= zCastle[castling];
    if (ep != -1) k ^= zEp[ep & 7];
    if (side == BLACK) k ^= zSide;
    return k;
}

bool Position::set_fen(const std::string& f) {
    for (auto& b : bb) b = 0;
    occ[0] = occ[1] = occ[2] = 0;
    for (auto& p : board) p = NO_PIECE;
    history.clear();
    key = pawnKey = 0;
    psqMg = psqEg = phase = 0;
    refresh_accumulator();

    std::istringstream is(f);
    std::string placement, stm = "w", cast = "-", eps = "-";
    is >> placement >> stm >> cast >> eps;
    int hm = 0, fm = 1;
    if (!(is >> hm)) hm = 0;
    if (!(is >> fm)) fm = 1;

    int r = 7, file = 0;
    for (char c : placement) {
        if (c == '/') {
            r--;
            file = 0;
        } else if (std::isdigit((unsigned char)c)) {
            file += c - '0';
        } else {
            const char* p = std::strchr(PIECE_CHARS, c);
            if (!p || file > 7 || r < 0) return false;
            put_piece(Piece(p - PIECE_CHARS), r * 8 + file);
            file++;
        }
    }

    side = (stm == "b") ? BLACK : WHITE;
    castling = 0;
    for (char c : cast) {
        if (c == 'K') castling |= WK_CASTLE;
        if (c == 'Q') castling |= WQ_CASTLE;
        if (c == 'k') castling |= BK_CASTLE;
        if (c == 'q') castling |= BQ_CASTLE;
    }
    ep = -1;
    if (eps.size() == 2 && eps[0] >= 'a' && eps[0] <= 'h' && eps[1] >= '1' && eps[1] <= '8')
        ep = (eps[0] - 'a') + (eps[1] - '1') * 8;
    halfmove = hm;
    fullmove = fm;
    key = compute_key();

    return popcount(bb[WK]) == 1 && popcount(bb[BK]) == 1;
}

std::string Position::fen() const {
    std::string s;
    for (int r = 7; r >= 0; r--) {
        int empty = 0;
        for (int f = 0; f < 8; f++) {
            Piece p = board[r * 8 + f];
            if (p == NO_PIECE) {
                empty++;
            } else {
                if (empty) s += char('0' + empty), empty = 0;
                s += PIECE_CHARS[p];
            }
        }
        if (empty) s += char('0' + empty);
        if (r > 0) s += '/';
    }
    s += side == WHITE ? " w " : " b ";
    std::string c;
    if (castling & WK_CASTLE) c += 'K';
    if (castling & WQ_CASTLE) c += 'Q';
    if (castling & BK_CASTLE) c += 'k';
    if (castling & BQ_CASTLE) c += 'q';
    s += c.empty() ? "-" : c;
    s += " " + (ep == -1 ? std::string("-") : square_name(ep));
    s += " " + std::to_string(halfmove) + " " + std::to_string(fullmove);
    return s;
}

void Position::print(bool flip) const {
    const std::string line = "   +---+---+---+---+---+---+---+---+\n";
    std::cout << "\n" << line;
    for (int i = 0; i < 8; i++) {
        int r = flip ? i : 7 - i;
        std::cout << " " << r + 1 << " |";
        for (int j = 0; j < 8; j++) {
            int f = flip ? 7 - j : j;
            Piece p = board[r * 8 + f];
            std::cout << " " << (p == NO_PIECE ? ' ' : PIECE_CHARS[p]) << " |";
        }
        std::cout << "\n" << line;
    }
    std::cout << (flip ? "     h   g   f   e   d   c   b   a\n" : "     a   b   c   d   e   f   g   h\n");
    std::cout << "\nFEN: " << fen() << "\n";
}

bool Position::is_attacked(int sq, Color by) const {
    if (PawnAttacks[~by][sq] & pieces(by, PAWN)) return true;
    if (KnightAttacks[sq] & pieces(by, KNIGHT)) return true;
    if (KingAttacks[sq] & pieces(by, KING)) return true;
    U64 bq = pieces(by, BISHOP) | pieces(by, QUEEN);
    if (bq && (bishop_attacks(sq, occ[2]) & bq)) return true;
    U64 rq = pieces(by, ROOK) | pieces(by, QUEEN);
    if (rq && (rook_attacks(sq, occ[2]) & rq)) return true;
    return false;
}

U64 Position::attackers_to(int sq, U64 o) const {
    return (PawnAttacks[BLACK][sq] & bb[WP]) | (PawnAttacks[WHITE][sq] & bb[BP]) |
           (KnightAttacks[sq] & (bb[WN] | bb[BN])) | (KingAttacks[sq] & (bb[WK] | bb[BK])) |
           (bishop_attacks(sq, o) & (bb[WB] | bb[BB] | bb[WQ] | bb[BQ])) |
           (rook_attacks(sq, o) & (bb[WR] | bb[BR] | bb[WQ] | bb[BQ]));
}

// Troca estática (SEE): simula a sequência de capturas na casa de destino,
// sempre com a peça menos valiosa, e devolve o saldo material para quem joga.
int Position::see(Move m) const {
    static const int V[7] = {100, 320, 330, 500, 900, 20000, 0};
    const int from = from_sq(m), to = to_sq(m), flag = move_flag(m);
    if (flag == KING_CASTLE || flag == QUEEN_CASTLE) return 0;

    int gain[32], d = 0;
    U64 o = occ[2];
    PieceType onSquare = type_of(board[from]);
    if (flag == EP_CAPTURE) {
        gain[0] = V[PAWN];
        o ^= bit(to + (side == WHITE ? -8 : 8));
    } else {
        gain[0] = board[to] != NO_PIECE ? V[type_of(board[to])] : 0;
    }
    if (is_promo(m)) {
        gain[0] += V[promo_type(m)] - V[PAWN];
        onSquare = promo_type(m);
    }
    o ^= bit(from);
    U64 attackers = attackers_to(to, o) & o;
    const U64 diag = bb[WB] | bb[BB] | bb[WQ] | bb[BQ];
    const U64 straight = bb[WR] | bb[BR] | bb[WQ] | bb[BQ];
    Color stm = ~side;

    while (true) {
        const U64 mine = attackers & occ[stm];
        if (!mine) break;
        int pt = PAWN, sq = -1;
        for (; pt <= KING; pt++) {
            U64 b = mine & bb[stm * 6 + pt];
            if (b) { sq = lsb(b); break; }
        }
        // O rei só captura se a casa não estiver mais defendida
        if (pt == KING && (attackers & occ[~stm] & ~bit(sq))) break;
        d++;
        gain[d] = V[onSquare] - gain[d - 1];
        if (std::max(-gain[d - 1], gain[d]) < 0) break;
        o ^= bit(sq);
        attackers |= (bishop_attacks(to, o) & diag) | (rook_attacks(to, o) & straight);
        attackers &= o;
        onSquare = PieceType(pt);
        stm = ~stm;
    }
    while (d > 0) {
        gain[d - 1] = -std::max(-gain[d - 1], gain[d]);
        d--;
    }
    return gain[0];
}

void Position::gen_moves(MoveList& list, bool capsOnly) const {
    const Color us = side, them = ~side;
    const U64 own = occ[us], enemy = occ[them], all = occ[2];
    const int up = us == WHITE ? 8 : -8;
    const int promoRank = us == WHITE ? 6 : 1;
    const int startRank = us == WHITE ? 1 : 6;

    // Peões
    U64 pawns = pieces(us, PAWN);
    while (pawns) {
        int from = pop_lsb(pawns);
        int rank = from >> 3;
        int to = from + up;
        U64 att = PawnAttacks[us][from] & enemy;
        if (rank == promoRank) {
            if (!(all & bit(to))) {
                list.add(encode_move(from, to, PROMO | 3));
                if (!capsOnly)
                    for (int pt = 0; pt < 3; pt++) list.add(encode_move(from, to, PROMO | pt));
            }
            while (att) {
                int t = pop_lsb(att);
                list.add(encode_move(from, t, PROMO_CAPTURE | 3));
                if (!capsOnly)
                    for (int pt = 0; pt < 3; pt++) list.add(encode_move(from, t, PROMO_CAPTURE | pt));
            }
        } else {
            if (!capsOnly && !(all & bit(to))) {
                list.add(encode_move(from, to, QUIET));
                if (rank == startRank && !(all & bit(to + up)))
                    list.add(encode_move(from, to + up, DOUBLE_PUSH));
            }
            while (att) list.add(encode_move(from, pop_lsb(att), CAPTURE));
            if (ep != -1 && (PawnAttacks[us][from] & bit(ep)))
                list.add(encode_move(from, ep, EP_CAPTURE));
        }
    }

    // Peças
    for (int pt = KNIGHT; pt <= KING; pt++) {
        U64 b = pieces(us, PieceType(pt));
        while (b) {
            int from = pop_lsb(b);
            U64 att;
            switch (pt) {
                case KNIGHT: att = KnightAttacks[from]; break;
                case BISHOP: att = bishop_attacks(from, all); break;
                case ROOK: att = rook_attacks(from, all); break;
                case QUEEN: att = queen_attacks(from, all); break;
                default: att = KingAttacks[from]; break;
            }
            att &= capsOnly ? enemy : ~own;
            while (att) {
                int t = pop_lsb(att);
                list.add(encode_move(from, t, (enemy & bit(t)) ? CAPTURE : QUIET));
            }
        }
    }

    // Roques (o rei não pode estar em xeque nem passar por casa atacada)
    if (capsOnly) return;
    if (us == WHITE) {
        if ((castling & WK_CASTLE) && board[H1] == WR && !(all & (bit(F1) | bit(G1))) &&
            !is_attacked(E1, them) && !is_attacked(F1, them) && !is_attacked(G1, them))
            list.add(encode_move(E1, G1, KING_CASTLE));
        if ((castling & WQ_CASTLE) && board[A1] == WR && !(all & (bit(B1) | bit(C1) | bit(D1))) &&
            !is_attacked(E1, them) && !is_attacked(D1, them) && !is_attacked(C1, them))
            list.add(encode_move(E1, C1, QUEEN_CASTLE));
    } else {
        if ((castling & BK_CASTLE) && board[H8] == BR && !(all & (bit(F8) | bit(G8))) &&
            !is_attacked(E8, them) && !is_attacked(F8, them) && !is_attacked(G8, them))
            list.add(encode_move(E8, G8, KING_CASTLE));
        if ((castling & BQ_CASTLE) && board[A8] == BR && !(all & (bit(B8) | bit(C8) | bit(D8))) &&
            !is_attacked(E8, them) && !is_attacked(D8, them) && !is_attacked(C8, them))
            list.add(encode_move(E8, C8, QUEEN_CASTLE));
    }
}

void Position::gen_legal(MoveList& list) {
    MoveList pseudo;
    gen_moves(pseudo);
    list.count = 0;
    for (int i = 0; i < pseudo.count; i++) {
        if (make_move(pseudo.moves[i])) {
            unmake_move(pseudo.moves[i]);
            list.add(pseudo.moves[i]);
        }
    }
}

bool Position::make_move(Move m) {
    const int from = from_sq(m), to = to_sq(m), flag = move_flag(m);
    const Color us = side, them = ~side;
    const Piece p = board[from];

    history.push_back({key, castling, ep, halfmove, NO_PIECE});
    StateInfo& st = history.back();

    halfmove++;
    if (ep != -1) {
        key ^= zEp[ep & 7];
        ep = -1;
    }

    if (flag == EP_CAPTURE) {
        int cap = to + (us == WHITE ? -8 : 8);
        st.captured = board[cap];
        remove_piece(cap);
    } else if (is_capture(m)) {
        st.captured = board[to];
        remove_piece(to);
    }
    if (st.captured != NO_PIECE) halfmove = 0;

    move_piece(from, to);

    if (type_of(p) == PAWN) {
        halfmove = 0;
        if (flag == DOUBLE_PUSH) {
            ep = from + (us == WHITE ? 8 : -8);
            key ^= zEp[ep & 7];
        } else if (is_promo(m)) {
            remove_piece(to);
            put_piece(make_piece(us, promo_type(m)), to);
        }
    } else if (flag == KING_CASTLE) {
        move_piece(to + 1, to - 1);
    } else if (flag == QUEEN_CASTLE) {
        move_piece(to - 2, to + 1);
    }

    key ^= zCastle[castling];
    castling &= CastleMask[from] & CastleMask[to];
    key ^= zCastle[castling];

    if (us == BLACK) fullmove++;
    side = them;
    key ^= zSide;

    if (is_attacked(king_sq(us), them)) {
        unmake_move(m);
        return false;
    }
    return true;
}

void Position::unmake_move(Move m) {
    const StateInfo st = history.back();
    history.pop_back();

    side = ~side;
    const Color us = side;
    const int from = from_sq(m), to = to_sq(m), flag = move_flag(m);

    if (is_promo(m)) {
        remove_piece(to);
        put_piece(make_piece(us, PAWN), to);
    }
    move_piece(to, from);

    if (flag == KING_CASTLE)
        move_piece(to - 1, to + 1);
    else if (flag == QUEEN_CASTLE)
        move_piece(to + 1, to - 2);

    if (flag == EP_CAPTURE)
        put_piece(st.captured, to + (us == WHITE ? -8 : 8));
    else if (st.captured != NO_PIECE)
        put_piece(st.captured, to);

    if (us == BLACK) fullmove--;
    castling = st.castling;
    ep = st.ep;
    halfmove = st.halfmove;
    key = st.key;
}

void Position::make_null() {
    history.push_back({key, castling, ep, halfmove, NO_PIECE});
    if (ep != -1) {
        key ^= zEp[ep & 7];
        ep = -1;
    }
    halfmove = 0;  // evita detectar repetições "através" do lance nulo
    side = ~side;
    key ^= zSide;
}

void Position::unmake_null() {
    const StateInfo st = history.back();
    history.pop_back();
    side = ~side;
    castling = st.castling;
    ep = st.ep;
    halfmove = st.halfmove;
    key = st.key;
}

bool Position::is_repetition() const {
    const int n = (int)history.size();
    const int lim = std::max(0, n - halfmove);
    for (int i = n - 2; i >= lim; i -= 2)
        if (history[i].key == key) return true;
    return false;
}

int Position::repetition_count() const {
    const int n = (int)history.size();
    const int lim = std::max(0, n - halfmove);
    int count = 0;
    for (int i = n - 2; i >= lim; i -= 2)
        if (history[i].key == key) count++;
    return count;
}

bool Position::insufficient_material() const {
    if (bb[WP] | bb[BP] | bb[WR] | bb[BR] | bb[WQ] | bb[BQ]) return false;
    return popcount(bb[WN] | bb[BN] | bb[WB] | bb[BB]) <= 1;
}

bool Position::has_non_pawn_material(Color c) const {
    return pieces(c, KNIGHT) | pieces(c, BISHOP) | pieces(c, ROOK) | pieces(c, QUEEN);
}

std::string Position::move_to_san(Move m) {
    const int from = from_sq(m), to = to_sq(m), flag = move_flag(m);
    std::string s;

    if (flag == KING_CASTLE) {
        s = "O-O";
    } else if (flag == QUEEN_CASTLE) {
        s = "O-O-O";
    } else {
        const PieceType pt = type_of(board[from]);
        if (pt == PAWN) {
            if (is_capture(m)) s += char('a' + (from & 7)), s += 'x';
            s += square_name(to);
            if (is_promo(m)) s += '=', s += "NBRQ"[promo_type(m) - KNIGHT];
        } else {
            s += "PNBRQK"[pt];
            // Desambiguação quando outra peça igual pode ir para a mesma casa
            MoveList list;
            gen_legal(list);
            bool ambiguous = false, sameFile = false, sameRank = false;
            for (int i = 0; i < list.count; i++) {
                Move o = list.moves[i];
                if (o == m || to_sq(o) != to || from_sq(o) == from) continue;
                if (type_of(board[from_sq(o)]) != pt) continue;
                ambiguous = true;
                if ((from_sq(o) & 7) == (from & 7)) sameFile = true;
                if ((from_sq(o) >> 3) == (from >> 3)) sameRank = true;
            }
            if (ambiguous) {
                if (!sameFile)
                    s += char('a' + (from & 7));
                else if (!sameRank)
                    s += char('1' + (from >> 3));
                else
                    s += square_name(from);
            }
            if (is_capture(m)) s += 'x';
            s += square_name(to);
        }
    }

    if (make_move(m)) {
        if (in_check()) {
            MoveList replies;
            gen_legal(replies);
            s += replies.count ? '+' : '#';
        }
        unmake_move(m);
    }
    return s;
}

Move Position::parse_move(const std::string& input) {
    std::string str = input;
    MoveList list;
    gen_legal(list);

    // Notação UCI (e2e4, e7e8q). Sem a peça de promoção, assume dama.
    std::string lower = str;
    for (char& c : lower) c = (char)std::tolower((unsigned char)c);
    for (int i = 0; i < list.count; i++) {
        std::string u = move_to_uci(list.moves[i]);
        if (u == lower || (lower.size() == 4 && u == lower + "q")) return list.moves[i];
    }

    // SAN (aceita também 0-0 e as letras em português: C=cavalo, B=bispo, T=torre, D=dama, R=rei)
    auto clean = [](std::string s) {
        std::string r;
        for (char c : s)
            if (c != '+' && c != '#' && c != '!' && c != '?' && c != '=') r += c;
        for (char& c : r)
            if (c == '0') c = 'O';
        return r;
    };
    std::string target = clean(str);
    std::string targetPt = target;
    if (!targetPt.empty()) {
        // Converte iniciais em português para as inglesas (peça no início)
        switch (targetPt[0]) {
            case 'C': targetPt[0] = 'N'; break;
            case 'T': targetPt[0] = 'R'; break;
            case 'D': targetPt[0] = 'Q'; break;
            case 'R': targetPt[0] = 'K'; break;
            default: break;
        }
        // Promoção em português no final (ex.: e8D)
        char& last = targetPt.back();
        if (targetPt.size() > 2 && std::islower((unsigned char)targetPt[0])) {
            if (last == 'D') last = 'Q';
            else if (last == 'T') last = 'R';
            else if (last == 'C') last = 'N';
        }
    }
    for (int i = 0; i < list.count; i++) {
        std::string san = clean(move_to_san(list.moves[i]));
        if (san == target || san == targetPt) return list.moves[i];
    }
    return MOVE_NONE;
}
