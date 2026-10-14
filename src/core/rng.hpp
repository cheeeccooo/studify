#pragma once
#include <cstdint>

namespace st {

// SplitMix64: piccolo, veloce e deterministico. Tutta la casualità della run passa da qui.
inline uint64_t mix64(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

class Rng {
public:
    explicit Rng(uint64_t seed) : s_(seed) {}
    // Stream indipendente derivato dal seed: stesso seed + stesso salt = stessa sequenza.
    Rng(uint64_t seed, uint64_t salt) : s_(mix64(seed ^ mix64(salt))) {}

    uint64_t next() { s_ += 0x9E3779B97F4A7C15ull; return mix64(s_); }
    double uniform() { return (next() >> 11) * (1.0 / 9007199254740992.0); }
    double range(double a, double b) { return a + (b - a) * uniform(); }
    int irange(int a, int b) { return a + int(next() % uint64_t(b - a + 1)); } // estremi inclusi
    bool chance(double p) { return uniform() < p; }

private:
    uint64_t s_;
};

} // namespace st
