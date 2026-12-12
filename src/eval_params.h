#pragma once
// Pesos da avaliação, todos numa tabela só para que o ajuste automático
// (Texel tuning, ver tune.cpp) consiga mexer em cada um deles.

#include <cstdint>

#include "position.h"

struct Score {
    int mg = 0, eg = 0;  // meio-jogo e final
};

// Cada termo: nome e quantidade de pesos. Os termos KS_* formam o "perigo ao rei",
// que entra de forma quadrática (só o valor mg é usado).
#define EVAL_TERMS(X)                                                                          \
    X(VALUE, 6)           /* material por tipo de peça */                                     \
    X(PST, 384)           /* tabelas posicionais [peça][casa] */                              \
    X(MOB_N, 9)           /* mobilidade do cavalo */                                          \
    X(MOB_B, 14)          /* mobilidade do bispo */                                           \
    X(MOB_R, 15)          /* mobilidade da torre */                                           \
    X(MOB_Q, 28)          /* mobilidade da dama */                                            \
    X(PASSED, 8)          /* peão passado, por fileira */                                     \
    X(PASSED_FREE, 8)     /* peão passado com caminho livre */                                \
    X(PASSED_KTHEM, 8)    /* distância do rei inimigo à casa de parada, por fileira */        \
    X(PASSED_KUS, 8)      /* distância do nosso rei à casa de parada, por fileira */          \
    X(PASSED_BLOCKED, 8)  /* casa de parada ocupada */                                        \
    X(CONNECTED, 8)       /* peão apoiado ou lado a lado, por fileira */                      \
    X(DOUBLED, 1)                                                                              \
    X(ISOLATED, 1)                                                                             \
    X(BACKWARD, 1)                                                                             \
    X(OUTPOST, 2)         /* cavalo, bispo em posto avançado */                               \
    X(ROOK_OPEN, 1)                                                                            \
    X(ROOK_SEMI, 1)                                                                            \
    X(ROOK_7TH, 1)                                                                             \
    X(BISHOP_PAIR, 1)                                                                          \
    X(SHIELD, 4)          /* peão na 2ª, peão na 3ª, coluna sem peão, coluna totalmente aberta */ \
    X(THREAT_PAWN, 1)     /* peça atacada por peão */                                         \
    X(HANGING, 1)         /* peça atacada e indefesa */                                       \
    X(THREAT_MINOR, 6)    /* alvo atacado por cavalo/bispo, por tipo do alvo */               \
    X(THREAT_ROOK, 6)     /* alvo atacado por torre, por tipo do alvo */                      \
    X(TEMPO, 1)                                                                                \
    X(KS_ZONE, 6)         /* casas da zona do rei atacadas, por tipo do atacante */           \
    X(KS_CHECK, 6)        /* xeques seguros disponíveis, por tipo */                          \
    X(KS_ATTACKERS, 1)    /* número de peças atacando a zona */                               \
    X(KS_WEAK, 1)         /* casas da zona atacadas e mal defendidas */                       \
    X(KS_NOQUEEN, 1)      /* atacante sem dama */

namespace prm {
#define XQ_ENUM(name, n) name, name##_LAST = name + (n) - 1,
enum : int { EVAL_TERMS(XQ_ENUM) COUNT };
#undef XQ_ENUM
inline bool is_safety(int i) { return i >= KS_ZONE; }
}  // namespace prm

constexpr int NPARAMS = prm::COUNT;

extern Score W[NPARAMS];  // pesos em uso

// Coeficientes de cada peso numa posição (para o ajuste): quantas vezes cada termo
// aparece para cada cor, mais o que é fixo durante o ajuste.
struct EvalTrace {
    int16_t coef[NPARAMS][2];
    bool ksActive[2];  // o perigo ao rei de cada cor entrou na conta
    int scale;         // fator de empate, em 64 avos
};

void eval_set_defaults();
void eval_trace(const Position& pos, EvalTrace& t);
const char* eval_term_name(int i, int* offset);
