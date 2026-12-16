#pragma once
// Avaliação por rede neural (NNUE): (768 -> 256) x 2 perspectivas -> 1, ativação SCReLU.
// O acumulador (primeira camada) vive dentro de Position e é atualizado a cada
// peça colocada ou retirada; a avaliação só calcula a camada de saída.

#include <cstdint>

#include "types.h"

namespace nnue {

#ifndef XQ_HID
#define XQ_HID 256  // tamanho da camada escondida; -DXQ_HID=512/1024 para redes maiores (precisa de rede treinada no mesmo tamanho)
#endif
constexpr int IN = 768, HID = XQ_HID;
constexpr int QA = 255, QB = 64, SCALE = 400;

struct Weights {
    alignas(64) int16_t w0[IN * HID];
    alignas(64) int16_t b0[HID];
    alignas(64) int16_t w1[2 * HID];
    int32_t b1;
};

extern Weights net;
extern bool enabled;  // há rede carregada e ela está em uso

bool load_file(const char* path);
bool load_embedded();  // a rede compilada junto com o motor (net.inc), se houver

// Índice do neurônio de entrada para a peça p na casa sq, visto pela perspectiva `persp`
inline int feature(Color persp, Piece p, int sq) {
    const int c = color_of(p), t = type_of(p);
    return persp == WHITE ? (c * 6 + t) * 64 + sq : ((1 - c) * 6 + t) * 64 + (sq ^ 56);
}

inline void add(int16_t acc[2][HID], Piece p, int sq) {
    const int16_t* a = &net.w0[feature(WHITE, p, sq) * HID];
    const int16_t* b = &net.w0[feature(BLACK, p, sq) * HID];
    for (int i = 0; i < HID; i++) acc[WHITE][i] += a[i];
    for (int i = 0; i < HID; i++) acc[BLACK][i] += b[i];
}

inline void sub(int16_t acc[2][HID], Piece p, int sq) {
    const int16_t* a = &net.w0[feature(WHITE, p, sq) * HID];
    const int16_t* b = &net.w0[feature(BLACK, p, sq) * HID];
    for (int i = 0; i < HID; i++) acc[WHITE][i] -= a[i];
    for (int i = 0; i < HID; i++) acc[BLACK][i] -= b[i];
}

inline void move(int16_t acc[2][HID], Piece p, int from, int to) {
    const int16_t* a0 = &net.w0[feature(WHITE, p, from) * HID];
    const int16_t* a1 = &net.w0[feature(WHITE, p, to) * HID];
    const int16_t* b0 = &net.w0[feature(BLACK, p, from) * HID];
    const int16_t* b1 = &net.w0[feature(BLACK, p, to) * HID];
    for (int i = 0; i < HID; i++) acc[WHITE][i] += a1[i] - a0[i];
    for (int i = 0; i < HID; i++) acc[BLACK][i] += b1[i] - b0[i];
}

// Saída da rede, em centipeões, do ponto de vista de quem joga
inline int output(const int16_t* us, const int16_t* them) {
    int32_t sum = 0;
    for (int i = 0; i < HID; i++) {
        const int32_t v = us[i] < 0 ? 0 : us[i] > QA ? QA : us[i];
        sum += v * net.w1[i] * v;
    }
    for (int i = 0; i < HID; i++) {
        const int32_t v = them[i] < 0 ? 0 : them[i] > QA ? QA : them[i];
        sum += v * net.w1[HID + i] * v;
    }
    return int((int64_t(sum) / QA + net.b1) * SCALE / (QA * QB));
}

}  // namespace nnue
