#include "nnue.h"

#include <cstring>
#ifndef __wasm__
#include <fstream>
#include <iterator>
#include <string>
#endif

namespace nnue {

Weights net;
bool enabled = false;

namespace {

#if __has_include("net.inc")
const int16_t EMBEDDED[] = {
#include "net.inc"
};
#define XQ_HAS_NET 1
#endif

bool load_raw(const char* data, size_t size) {
    const size_t expected = sizeof(int16_t) * (IN * HID + HID + 2 * HID) + sizeof(int32_t);
    if (size != expected) return false;
    std::memcpy(net.w0, data, sizeof(net.w0));
    data += sizeof(net.w0);
    std::memcpy(net.b0, data, sizeof(net.b0));
    data += sizeof(net.b0);
    std::memcpy(net.w1, data, sizeof(net.w1));
    data += sizeof(net.w1);
    std::memcpy(&net.b1, data, sizeof(net.b1));
    enabled = true;
    return true;
}

}  // namespace

bool load_file(const char* path) {
#ifdef __wasm__
    (void)path;
    return false;  // sem sistema de arquivos no WebAssembly
#else
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::string buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return load_raw(buf.data(), buf.size());
#endif
}

bool load_embedded() {
#ifdef XQ_HAS_NET
    return load_raw(reinterpret_cast<const char*>(EMBEDDED), sizeof(EMBEDDED));
#else
    return false;
#endif
}

}  // namespace nnue
