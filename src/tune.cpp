// Ajuste automático dos pesos da avaliação ("Texel tuning").
//
// Para cada posição de treino conhecemos o resultado da partida (1, 0.5 ou 0).
// Procuramos os pesos que fazem sigmoide(avaliação) prever esse resultado com o
// menor erro quadrático. A avaliação é linear nos pesos, exceto o perigo ao rei
// (quadrático), então guardamos os coeficientes de cada posição uma vez só e
// descemos o gradiente com Adam, sem precisar rodar o avaliador de novo.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "eval.h"
#include "eval_params.h"

namespace {

struct Coef {
    uint16_t idx;
    int16_t w, b;  // quantas vezes o termo aparece para brancas e pretas
};

struct Sample {
    uint32_t start;  // posição em `coefs`
    uint16_t count;
    uint8_t phase;   // 0..24
    uint8_t scale;   // em 64 avos
    uint8_t ksActive;
    float result;
};

std::vector<Coef> coefs;
std::vector<Sample> train, valid;

struct Params {
    double mg[NPARAMS], eg[NPARAMS];
};

// Avaliação (ponto de vista das brancas) a partir dos coeficientes guardados.
// Se `grad` não for nulo, também devolve as derivadas parciais em relação a cada peso.
double eval_sample(const Sample& s, const Params& p) {
    double mg = 0, eg = 0, sw = 0, sb = 0;
    for (uint32_t i = s.start; i < s.start + s.count; i++) {
        const Coef& c = coefs[i];
        if (prm::is_safety(c.idx)) {
            sw += p.mg[c.idx] * c.w;
            sb += p.mg[c.idx] * c.b;
        } else {
            const int d = c.w - c.b;
            mg += p.mg[c.idx] * d;
            eg += p.eg[c.idx] * d;
        }
    }
    if ((s.ksActive & 1) && sw > 0) mg -= sw * sw / 720, eg -= sw / 20;
    if ((s.ksActive & 2) && sb > 0) mg += sb * sb / 720, eg += sb / 20;
    return (mg * s.phase + eg * (24 - s.phase)) / 24 * s.scale / 64;
}

double sigmoid(double e, double k) { return 1.0 / (1.0 + std::pow(10.0, -k * e / 400.0)); }

int nthreads() { return std::max(1u, std::thread::hardware_concurrency()); }

double loss(const std::vector<Sample>& set, const Params& p, double k) {
    const int nt = nthreads();
    std::vector<double> part(nt, 0);
    std::vector<std::thread> ts;
    for (int t = 0; t < nt; t++)
        ts.emplace_back([&, t] {
            for (size_t i = t; i < set.size(); i += nt) {
                const double d = set[i].result - sigmoid(eval_sample(set[i], p), k);
                part[t] += d * d;
            }
        });
    for (auto& t : ts) t.join();
    double sum = 0;
    for (double v : part) sum += v;
    return sum / set.size();
}

void gradient(const Params& p, double k, Params& g) {
    const int nt = nthreads();
    std::vector<Params> parts(nt);
    std::vector<std::thread> ts;
    for (int t = 0; t < nt; t++)
        ts.emplace_back([&, t] {
            Params& gp = parts[t];
            std::fill(gp.mg, gp.mg + NPARAMS, 0.0);
            std::fill(gp.eg, gp.eg + NPARAMS, 0.0);
            for (size_t i = t; i < train.size(); i += nt) {
                const Sample& s = train[i];
                double mgL = 0, egL = 0, sw = 0, sb = 0;
                for (uint32_t j = s.start; j < s.start + s.count; j++) {
                    const Coef& c = coefs[j];
                    if (prm::is_safety(c.idx)) {
                        sw += p.mg[c.idx] * c.w;
                        sb += p.mg[c.idx] * c.b;
                    } else {
                        mgL += p.mg[c.idx] * (c.w - c.b);
                        egL += p.eg[c.idx] * (c.w - c.b);
                    }
                }
                const bool aw = (s.ksActive & 1) && sw > 0, ab = (s.ksActive & 2) && sb > 0;
                double mg = mgL, eg = egL;
                if (aw) mg -= sw * sw / 720, eg -= sw / 20;
                if (ab) mg += sb * sb / 720, eg += sb / 20;
                const double fm = s.phase / 24.0 * s.scale / 64, fe = (24 - s.phase) / 24.0 * s.scale / 64;
                const double e = mg * fm + eg * fe;
                const double sg = sigmoid(e, k);
                const double dE = -2 * (s.result - sg) * sg * (1 - sg) * k * std::log(10.0) / 400;
                for (uint32_t j = s.start; j < s.start + s.count; j++) {
                    const Coef& c = coefs[j];
                    if (prm::is_safety(c.idx)) {
                        double dmg = 0, deg = 0;
                        if (aw) dmg -= 2 * sw / 720 * c.w, deg -= c.w / 20.0;
                        if (ab) dmg += 2 * sb / 720 * c.b, deg += c.b / 20.0;
                        gp.mg[c.idx] += dE * (dmg * fm + deg * fe);
                    } else {
                        const int d = c.w - c.b;
                        gp.mg[c.idx] += dE * fm * d;
                        gp.eg[c.idx] += dE * fe * d;
                    }
                }
            }
        });
    for (auto& t : ts) t.join();
    std::fill(g.mg, g.mg + NPARAMS, 0.0);
    std::fill(g.eg, g.eg + NPARAMS, 0.0);
    for (auto& gp : parts)
        for (int i = 0; i < NPARAMS; i++) g.mg[i] += gp.mg[i] / train.size(), g.eg[i] += gp.eg[i] / train.size();
}

double fit_k(const Params& p) {
    double lo = 0.3, hi = 3.0;
    for (int it = 0; it < 30; it++) {  // busca da razão áurea
        const double a = lo + (hi - lo) * 0.382, b = lo + (hi - lo) * 0.618;
        if (loss(train, p, a) < loss(train, p, b)) hi = b;
        else lo = a;
    }
    return (lo + hi) / 2;
}

void load(const std::vector<std::string>& files, size_t maxPositions) {
    std::mt19937_64 rng(12345);
    static Params cur;
    for (int i = 0; i < NPARAMS; i++) cur.mg[i] = W[i].mg, cur.eg[i] = W[i].eg;
    double maxDiff = 0;
    Position pos;
    EvalTrace tr;
    for (const auto& f : files) {
        std::ifstream in(f);
        std::string line;
        while (std::getline(in, line) && train.size() + valid.size() < maxPositions) {
            const size_t sep = line.rfind(';');
            if (sep == std::string::npos || !pos.set_fen(line.substr(0, sep))) continue;
            eval_trace(pos, tr);
            Sample s;
            s.start = coefs.size();
            for (int i = 0; i < NPARAMS; i++)
                if (tr.coef[i][0] || tr.coef[i][1]) coefs.push_back({uint16_t(i), tr.coef[i][0], tr.coef[i][1]});
            s.count = coefs.size() - s.start;
            s.phase = std::min(pos.phase, 24);
            s.scale = tr.scale;
            s.ksActive = (tr.ksActive[WHITE] ? 1 : 0) | (tr.ksActive[BLACK] ? 2 : 0);
            s.result = std::stof(line.substr(sep + 1));
            if (train.size() + valid.size() < 20000) {  // confere: coeficientes reproduzem o avaliador
                const int real = pos.side == WHITE ? evaluate(pos) : -evaluate(pos);
                maxDiff = std::max(maxDiff, std::abs(eval_sample(s, cur) - real));
            }
            (rng() % 20 == 0 ? valid : train).push_back(s);
        }
    }
    std::printf("diferença máxima entre avaliador e coeficientes: %.2f\n", maxDiff);
}

void write_weights(const std::string& out, const Params& p) {
    std::ofstream f(out);
    f << "// Pesos ajustados automaticamente (xeque tune). Ordem: EVAL_TERMS em eval_params.h.\n";
    for (int i = 0; i < NPARAMS; i++) {
        int off;
        const char* name = eval_term_name(i, &off);
        char buf[128];
        std::snprintf(buf, sizeof(buf), "{%d, %d},  // %s[%d]\n", int(std::lround(p.mg[i])),
                      int(std::lround(p.eg[i])), name, off);
        f << buf;
    }
}

}  // namespace

void tune(const std::string& out, int epochs, const std::vector<std::string>& files) {
    load(files, 20000000);
    std::cout << "posições: " << train.size() << " de treino, " << valid.size() << " de validação, "
              << coefs.size() << " coeficientes" << std::endl;
    if (train.empty()) return;

    Params p, g, m{}, v{};
    for (int i = 0; i < NPARAMS; i++) p.mg[i] = W[i].mg, p.eg[i] = W[i].eg;

    const double k = fit_k(p);
    std::printf("K = %.4f  erro inicial: treino %.6f, validação %.6f\n", k, loss(train, p, k), loss(valid, p, k));
    std::fflush(stdout);

    const double b1 = 0.9, b2 = 0.999;
    for (int ep = 1; ep <= epochs; ep++) {
        const double lr = ep < epochs * 0.7 ? 1.0 : 0.25;
        gradient(p, k, g);
        for (int i = 0; i < NPARAMS; i++) {
            double* pv[2] = {&p.mg[i], &p.eg[i]};
            const double gv[2] = {g.mg[i], g.eg[i]};
            double* mv[2] = {&m.mg[i], &m.eg[i]};
            double* vv[2] = {&v.mg[i], &v.eg[i]};
            for (int j = 0; j < 2; j++) {
                *mv[j] = b1 * *mv[j] + (1 - b1) * gv[j];
                *vv[j] = b2 * *vv[j] + (1 - b2) * gv[j] * gv[j];
                const double mh = *mv[j] / (1 - std::pow(b1, ep)), vh = *vv[j] / (1 - std::pow(b2, ep));
                *pv[j] -= lr * mh / (std::sqrt(vh) + 1e-8);
            }
        }
        if (ep % 100 == 0 || ep == epochs) {
            std::printf("época %d: treino %.6f, validação %.6f\n", ep, loss(train, p, k), loss(valid, p, k));
            std::fflush(stdout);
            write_weights(out, p);
        }
    }
    std::cout << "pesos gravados em " << out << std::endl;
}
