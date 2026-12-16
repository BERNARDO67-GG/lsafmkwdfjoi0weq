// Treinador da rede neural (NNUE) do Xeque.
//
// Arquitetura: (768 -> 256) x 2 perspectivas -> 1, ativação SCReLU.
// Entrada: um neurônio por (cor relativa, tipo de peça, casa), visto por cada lado.
// Alvo: mistura do placar da busca (passado por uma sigmoide) com o resultado da partida.
//
// Compilar:  g++ -O3 -march=native -fopenmp -std=c++17 -o treino tools/treino_nnue.cpp -pthread
// Usar:      ./treino <saída.bin> <épocas> <dados...>
//            dados no formato do "xeque datagen": FEN;placar;resultado

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <string>
#include <thread>
#include <vector>

#ifndef XQ_HID
#define XQ_HID 256  // tamanho da camada escondida; compile com -DXQ_HID=512 ou 1024 para redes maiores
#endif
constexpr int IN = 768, HID = XQ_HID;
constexpr int QA = 255, QB = 64, SCALE = 400;
constexpr float LAMBDA = 0.75f;  // peso do placar no alvo (o resto vem do resultado)
constexpr float CLIP = 1.98f;    // limite dos pesos, para caberem em int16 depois de quantizar

struct Sample {
    uint16_t feat[32];  // índices do ponto de vista das brancas: (cor*6 + tipo)*64 + casa
    uint8_t n;
    uint8_t stm;        // 0 = brancas jogam
    uint8_t noCastle;   // sem direitos de roque: pode espelhar as colunas
    float target;       // do ponto de vista de quem joga, entre 0 e 1
};

inline int flip_feature(int f) {  // mesmo neurônio visto pelas pretas
    const int piece = f / 64, sq = f % 64;
    const int color = piece / 6, type = piece % 6;
    return ((1 - color) * 6 + type) * 64 + (sq ^ 56);
}

bool parse(const std::string& line, Sample& s) {
    const size_t a = line.find(';'), b = line.rfind(';');
    if (a == std::string::npos) return false;
    const std::string fen = line.substr(0, a);
    const bool hasScore = a != b;  // dados antigos: só FEN;resultado
    const float score = hasScore ? std::stof(line.substr(a + 1, b - a - 1)) : 0;
    const float result = std::stof(line.substr(b + 1));

    s.n = 0;
    int r = 7, f = 0;
    size_t i = 0;
    for (; i < fen.size() && fen[i] != ' '; i++) {
        const char c = fen[i];
        if (c == '/') {
            r--, f = 0;
        } else if (c >= '1' && c <= '8') {
            f += c - '0';
        } else {
            const char* pcs = "PNBRQKpnbrqk";
            const char* p = std::strchr(pcs, c);
            if (!p || s.n >= 32) return false;
            const int idx = int(p - pcs);  // 0..11 = cor*6 + tipo
            s.feat[s.n++] = uint16_t(idx * 64 + r * 8 + f);
            f++;
        }
    }
    s.stm = (i + 1 < fen.size() && fen[i + 1] == 'b') ? 1 : 0;
    s.noCastle = (i + 3 < fen.size() && fen[i + 3] == '-') ? 1 : 0;
    float wdl = hasScore ? LAMBDA / (1 + std::exp(-score / SCALE)) + (1 - LAMBDA) * result : result;  // brancas
    s.target = s.stm ? 1 - wdl : wdl;
    return true;
}

struct Net {
    std::vector<float> w0, b0, w1;  // w0[IN][HID], b0[HID], w1[2*HID]
    float b1 = 0;
    Net() : w0(IN * HID), b0(HID), w1(2 * HID) {}
    size_t size() const { return w0.size() + b0.size() + w1.size() + 1; }
    float* at(size_t i) {
        if (i < w0.size()) return &w0[i];
        i -= w0.size();
        if (i < b0.size()) return &b0[i];
        i -= b0.size();
        if (i < w1.size()) return &w1[i];
        return &b1;
    }
};

inline float screlu(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x;
}

// Avança e (se grad != nullptr) acumula o gradiente do erro quadrático; devolve o erro
float step(const Net& net, const Sample& s, Net* grad) {
    float acc[2][HID];
    int feats[2][32];
    for (int k = 0; k < s.n; k++) {
        const int w = s.feat[k], b = flip_feature(w);
        feats[0][k] = s.stm ? b : w;  // perspectiva de quem joga
        feats[1][k] = s.stm ? w : b;
    }
    for (int p = 0; p < 2; p++) {
        std::memcpy(acc[p], net.b0.data(), sizeof(float) * HID);
        for (int k = 0; k < s.n; k++) {
            const float* row = &net.w0[size_t(feats[p][k]) * HID];
            for (int h = 0; h < HID; h++) acc[p][h] += row[h];
        }
    }
    float out = net.b1;
    for (int p = 0; p < 2; p++)
        for (int h = 0; h < HID; h++) out += screlu(acc[p][h]) * net.w1[p * HID + h];

    const float pred = 1 / (1 + std::exp(-out));
    const float err = pred - s.target;
    if (!grad) return err * err;

    const float dOut = 2 * err * pred * (1 - pred);
    grad->b1 += dOut;
    for (int p = 0; p < 2; p++) {
        float dAcc[HID];
        for (int h = 0; h < HID; h++) {
            const float x = acc[p][h];
            grad->w1[p * HID + h] += dOut * screlu(x);
            dAcc[h] = (x > 0 && x < 1) ? dOut * net.w1[p * HID + h] * 2 * x : 0;
            grad->b0[h] += dAcc[h];
        }
        for (int k = 0; k < s.n; k++) {
            float* row = &grad->w0[size_t(feats[p][k]) * HID];
            for (int h = 0; h < HID; h++) row[h] += dAcc[h];
        }
    }
    return err * err;
}

void save(const Net& net, const std::string& path) {
    // Quantizado: w0, b0 em int16 (x QA); w1 em int16 (x QB); b1 em int32 (x QA*QB)
    std::ofstream f(path, std::ios::binary);
    auto put16 = [&](float v, int q) {
        const int16_t x = int16_t(std::lround(v * q));
        f.write(reinterpret_cast<const char*>(&x), 2);
    };
    for (float v : net.w0) put16(v, QA);
    for (float v : net.b0) put16(v, QA);
    for (float v : net.w1) put16(v, QB);
    const int32_t b = int32_t(std::lround(net.b1 * QA * QB));
    f.write(reinterpret_cast<const char*>(&b), 4);
}

// Carrega uma rede já quantizada (.bin) de volta para floats, para continuar o
// treino a partir dela (fine-tuning) em vez de começar do zero.
bool load(Net& net, const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    auto get16 = [&](float q) -> float {
        int16_t x = 0;
        f.read(reinterpret_cast<char*>(&x), 2);
        return float(x) / q;
    };
    for (float& v : net.w0) v = get16(QA);
    for (float& v : net.b0) v = get16(QA);
    for (float& v : net.w1) v = get16(QB);
    int32_t b = 0;
    f.read(reinterpret_cast<char*>(&b), 4);
    net.b1 = float(b) / (float(QA) * QB);
    return bool(f);
}

// Lê amostras dos arquivos em streaming, sem carregar tudo na RAM. Mantém um
// buffer de embaralhamento de tamanho fixo: a cada lote, sorteia amostras do
// buffer e o reabastece lendo mais linhas do disco. Assim a memória fica limitada
// (o buffer), seja a base de 60M ou de 1 bilhão de posições. Linhas inválidas
// (inclusive uma última linha cortada de um datagen morto) são simplesmente puladas.
struct Reader {
    bool mirror;
    size_t cap;
    std::mt19937_64 rng;
    std::vector<Sample> buf;
    std::vector<std::ifstream> streams;  // todos os arquivos abertos ao mesmo tempo
    std::vector<char> alive;
    size_t rr = 0, aliveCount = 0;

    Reader(const std::vector<std::string>& files, bool mir, size_t capacity, uint64_t seed)
        : mirror(mir), cap(capacity), rng(seed) {
        buf.reserve(cap + 2);
        streams.resize(files.size());
        for (size_t i = 0; i < files.size(); i++) {
            streams[i].open(files[i]);
            const bool ok = bool(streams[i]);
            alive.push_back(ok ? 1 : 0);
            if (ok) aliveCount++;
        }
    }

    // Lê em rodízio: uma linha de cada arquivo por vez. Assim o buffer mistura os
    // 28 arquivos continuamente, dando bom embaralhamento mesmo em 1 bilhão de
    // posições (não depende do buffer caber numa fração grande dos dados).
    void refill() {
        std::string line;
        Sample s;
        while (buf.size() < cap && aliveCount > 0) {
            while (!alive[rr]) rr = (rr + 1) % streams.size();
            const size_t i = rr;
            rr = (rr + 1) % streams.size();
            if (!std::getline(streams[i], line)) {
                alive[i] = 0;
                aliveCount--;
                continue;
            }
            if (parse(line, s)) {
                buf.push_back(s);
                if (mirror && s.noCastle) {  // espelho a<->h (só sem direito a roque)
                    for (int k = 0; k < s.n; k++) s.feat[k] ^= 7;
                    buf.push_back(s);
                }
            }
        }
    }

    // Preenche out[0..batch) com amostras sorteadas (swap-remove); devolve quantas
    // foram (0 = acabou a época).
    size_t next_batch(Sample* out, size_t batch) {
        refill();
        const size_t n = std::min(batch, buf.size());
        for (size_t i = 0; i < n; i++) {
            const size_t j = rng() % buf.size();
            out[i] = buf[j];
            buf[j] = buf.back();
            buf.pop_back();
        }
        return n;
    }
};

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "uso: treino <saída.bin> <épocas> <dados...>\n";
        return 1;
    }
    const std::string out = argv[1];
    const int epochs = std::stoi(argv[2]);
    const bool mirror = !std::getenv("SEM_ESPELHO");

    std::vector<std::string> files;
    for (int i = 3; i < argc; i++) files.push_back(argv[i]);
    std::mt19937_64 rng(42);

    // Streaming: não carregamos todos os dados na RAM. Só o conjunto de validação
    // fica fixo em memória (lido uma vez); o treino lê o resto do disco em pedaços.
    const size_t nValid = 200000;
    std::vector<Sample> valid;
    valid.reserve(nValid);
    {
        Sample s;
        std::string line;
        for (const auto& f : files) {
            std::ifstream in(f);
            while (valid.size() < nValid && std::getline(in, line))
                if (parse(line, s)) valid.push_back(s);
            if (valid.size() >= nValid) break;
        }
    }
    const size_t bufCap = std::getenv("BUFFER") ? std::stoul(std::getenv("BUFFER")) : (2u << 20);  // ~2M amostras
    std::printf("streaming de %zu arquivos; validação: %zu posições; buffer: %zu amostras\n",
                files.size(), valid.size(), bufCap);

    Net net;
    {  // inicialização: pesos pequenos aleatórios
        std::normal_distribution<float> d0(0, 1.0f / std::sqrt(32.0f)), d1(0, 1.0f / std::sqrt(float(2 * HID)));
        for (auto& v : net.w0) v = d0(rng) * 0.5f;
        for (auto& v : net.b0) v = 0.1f;
        for (auto& v : net.w1) v = d1(rng);
    }
    // Fine-tuning: se REDE_INICIAL apontar para um .bin, começa dali em vez do zero.
    if (const char* rp = std::getenv("REDE_INICIAL")) {
        if (load(net, rp))
            std::printf("rede inicial carregada de %s (fine-tuning)\n", rp);
        else {
            std::fprintf(stderr, "erro: nao consegui carregar REDE_INICIAL=%s\n", rp);
            return 1;
        }
    }

    const int nt = std::max(1u, std::thread::hardware_concurrency());
    const size_t batch = std::getenv("LOTE") ? std::stoul(std::getenv("LOTE")) : 16384;  // tamanho do lote
    // Taxa de aprendizado base. No fine-tuning convém baixar (ex.: LR_MAX=0.0002),
    // para refinar a rede sem destruir o que ela já sabe.
    const float lrMax = std::getenv("LR_MAX") ? std::stof(std::getenv("LR_MAX")) : 0.001f;
    std::vector<Net> grads(nt);
    std::vector<float> m(net.size(), 0), v(net.size(), 0);
    const float b1 = 0.9f, b2 = 0.999f;
    long long t = 0;

    auto validation = [&] {
        std::vector<double> part(nt, 0);
        std::vector<std::thread> ts;
        for (int k = 0; k < nt; k++)
            ts.emplace_back([&, k] {
                for (size_t i = k; i < valid.size(); i += nt) part[k] += step(net, valid[i], nullptr);
            });
        for (auto& th : ts) th.join();
        double sum = 0;
        for (double x : part) sum += x;
        return sum / valid.size();
    };
    std::printf("erro inicial na validação: %.6f\n", validation());
    std::fflush(stdout);

    std::vector<Sample> batchBuf(batch);
    const auto start = std::chrono::steady_clock::now();
    for (int ep = 1; ep <= epochs; ep++) {
        const float lr = ep <= epochs * 0.6 ? lrMax : ep <= epochs * 0.85 ? lrMax * 0.3f : lrMax * 0.1f;
        std::shuffle(files.begin(), files.end(), rng);  // varia a ordem dos arquivos a cada época
        Reader reader(files, mirror, bufCap, rng());
        double trainLoss = 0;
        size_t seen = 0, nb;
        while ((nb = reader.next_batch(batchBuf.data(), batch)) > 0) {
            std::vector<double> part(nt, 0);
            std::vector<std::thread> ts;
            for (int k = 0; k < nt; k++)
                ts.emplace_back([&, k] {
                    Net& g = grads[k];
                    std::fill(g.w0.begin(), g.w0.end(), 0.0f);
                    std::fill(g.b0.begin(), g.b0.end(), 0.0f);
                    std::fill(g.w1.begin(), g.w1.end(), 0.0f);
                    g.b1 = 0;
                    for (size_t i = k; i < nb; i += nt) part[k] += step(net, batchBuf[i], &g);
                });
            for (auto& th : ts) th.join();
            for (double x : part) trainLoss += x;
            seen += nb;

            // Adam, em paralelo por fatias dos parâmetros
            t++;
            const float c1 = 1 - std::pow(b1, float(t)), c2 = 1 - std::pow(b2, float(t));
            const size_t n = net.size();
            ts.clear();
            for (int k = 0; k < nt; k++)
                ts.emplace_back([&, k] {
                    for (size_t i = n * k / nt; i < n * (k + 1) / nt; i++) {
                        float gsum = 0;
                        for (int j = 0; j < nt; j++) gsum += *grads[j].at(i);
                        gsum /= float(nb);
                        m[i] = b1 * m[i] + (1 - b1) * gsum;
                        v[i] = b2 * v[i] + (1 - b2) * gsum * gsum;
                        float* w = net.at(i);
                        *w -= lr * (m[i] / c1) / (std::sqrt(v[i] / c2) + 1e-8f);
                        if (i < net.w0.size() + net.b0.size() + net.w1.size()) *w = std::clamp(*w, -CLIP, CLIP);
                    }
                });
            for (auto& th : ts) th.join();
        }
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::printf("época %d: treino %.6f, validação %.6f (%.0f s), %zu posições\n",
                    ep, seen ? trainLoss / double(seen) : 0.0, validation(), s, seen);
        std::fflush(stdout);
        save(net, out);
    }
    return 0;
}
