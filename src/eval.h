#pragma once
#include "position.h"

void init_eval();
// Avaliação estática em centipeões, do ponto de vista de quem joga
int evaluate(const Position& pos);
