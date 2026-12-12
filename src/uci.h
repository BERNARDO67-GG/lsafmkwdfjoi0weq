#pragma once
#include <string>

void uci_print(const std::string& s);  // imprime uma linha de forma segura entre threads
void uci_loop();
void play_terminal();
