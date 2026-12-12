// API do motor para o app web (compilada para WebAssembly).
// O JavaScript escreve a entrada em xq_input() e lê as respostas em JSON.

#include <string>
#include <vector>

#include "../src/eval.h"
#include "../src/search.h"
#include "../src/tt.h"

#define EXPORT(name) extern "C" __attribute__((export_name(name)))

void uci_print(const std::string&) {}

// O motor é compilado sem exceções; a libc++ do sistema ainda referencia
// estas funções (só usadas se faltar memória), então elas apenas abortam.
extern "C" void* __cxa_allocate_exception(unsigned long) { __builtin_trap(); }
extern "C" void __cxa_throw(void*, void*, void (*)(void*)) { __builtin_trap(); }

namespace {

Position game;
std::vector<Move> played;
std::vector<std::string> sans;
char input[1024];
std::string output;

const char* status_of(Position& pos) {
    MoveList legal;
    pos.gen_legal(legal);
    if (legal.count == 0) return pos.in_check() ? "checkmate" : "stalemate";
    if (pos.halfmove >= 100) return "fifty";
    if (pos.repetition_count() >= 2) return "repetition";
    if (pos.insufficient_material()) return "material";
    return "playing";
}

const char* state_json() {
    MoveList legal;
    game.gen_legal(legal);
    std::string s = "{\"fen\":\"" + game.fen() + "\",\"turn\":\"" + (game.side == WHITE ? "w" : "b") +
                    "\",\"check\":" + (game.in_check() ? "true" : "false") + ",\"status\":\"" +
                    status_of(game) + "\",\"moves\":[";
    for (int i = 0; i < legal.count; i++) s += (i ? ",\"" : "\"") + move_to_uci(legal.moves[i]) + "\"";
    s += "],\"history\":[";
    for (size_t i = 0; i < sans.size(); i++) s += (i ? ",\"" : "\"") + sans[i] + "\"";
    s += "],\"uci\":[";
    for (size_t i = 0; i < played.size(); i++) s += (i ? ",\"" : "\"") + move_to_uci(played[i]) + "\"";
    s += "]}";
    output = s;
    return output.c_str();
}

bool play(Move m) {
    if (m == MOVE_NONE) return false;
    std::string san = game.move_to_san(m);
    if (!game.make_move(m)) return false;
    played.push_back(m);
    sans.push_back(san);
    return true;
}

}  // namespace

EXPORT("xq_input") char* xq_input() { return input; }

EXPORT("xq_init") void xq_init() {
    init_bitboards();
    Position::init_zobrist();
    init_eval();
    search_init();
    TT.resize(16);
    game.set_fen(START_FEN);
}

// Começa uma partida a partir do FEN em input (vazio = posição inicial)
EXPORT("xq_new_game") const char* xq_new_game() {
    std::string fen(input);
    if (fen.empty() || !game.set_fen(fen)) game.set_fen(START_FEN);
    played.clear();
    sans.clear();
    search_clear();
    return state_json();
}

EXPORT("xq_state") const char* xq_state() { return state_json(); }

// Joga o lance UCI em input. Retorna o novo estado ou "" se for ilegal.
EXPORT("xq_move") const char* xq_move() {
    if (!play(game.parse_move(input))) {
        output.clear();
        return output.c_str();
    }
    return state_json();
}

EXPORT("xq_undo") const char* xq_undo(int n) {
    while (n-- > 0 && !played.empty()) {
        game.unmake_move(played.back());
        played.pop_back();
        sans.pop_back();
    }
    return state_json();
}

// Busca o melhor lance (sem jogá-lo)
EXPORT("xq_search") const char* xq_search(int ms, int depth) {
    SearchLimits lim;
    lim.movetime = ms;
    if (depth > 0) lim.depth = depth;
    g_stop = false;
    SearchResult r = search_position(game, lim, false);
    const int white = game.side == WHITE ? r.score : -r.score;
    std::string mate = "null";
    if (r.score >= MATE_BOUND || r.score <= -MATE_BOUND) {
        int n = r.score > 0 ? (MATE - r.score + 1) / 2 : (MATE + r.score + 1) / 2;
        mate = std::to_string(white > 0 ? n : -n);
    }
    output = "{\"best\":\"" + move_to_uci(r.best) + "\",\"san\":\"" +
             (r.best ? game.move_to_san(r.best) : std::string()) + "\",\"score\":" + std::to_string(white) +
             ",\"mate\":" + mate + ",\"depth\":" + std::to_string(r.depth) +
             ",\"nodes\":" + std::to_string(r.nodes) + "}";
    return output.c_str();
}
