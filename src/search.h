#pragma once
#include <atomic>

#include "position.h"

struct SearchLimits {
    int depth = MAX_PLY - 1;
    long long movetime = 0;          // ms por lance (0 = não definido)
    long long wtime = 0, btime = 0;  // relógio
    long long winc = 0, binc = 0;    // incremento
    int movestogo = 0;
    long long nodes = 0;
    bool infinite = false;
};

struct SearchResult {
    Move best = MOVE_NONE;
    int score = 0;
    int depth = 0;
    U64 nodes = 0;
};

extern std::atomic<bool> g_stop;

void search_init();
void search_clear();
void search_set_threads(int n);
int search_threads();
// uciOutput = true imprime linhas "info" e "bestmove" no protocolo UCI
SearchResult search_position(Position& pos, const SearchLimits& limits, bool uciOutput);
std::string score_to_string(int score);
