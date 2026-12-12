#pragma once
#include "position.h"

extern int MgTable[12][64], EgTable[12][64];  // material + posição, por peça e casa
extern const int PhaseInc[6];

void init_eval();
void eval_build_tables();  // refaz MgTable/EgTable a partir dos pesos atuais
// Avaliação estática em centipeões, do ponto de vista de quem joga
int evaluate(const Position& pos);
