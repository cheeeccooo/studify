#include "ui/audio.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <random>
#include <vector>

namespace audio {

namespace {

constexpr int kRate = 44100;
constexpr double kPi = 3.14159265358979323846;

enum class Shape { Square, Triangle, Sine, Noise };

struct Buffer {
    std::vector<float> s;
    explicit Buffer(double seconds) : s(size_t(seconds * kRate), 0.f) {}

    // Una nota con inviluppo attacco/rilascio; freq_end != 0 fa uno slide di frequenza.
    void tone(double start, double dur, double freq, double vol, Shape w, double freq_end = 0) {
        static std::mt19937 rng(7);
        std::uniform_real_distribution<float> noise(-1.f, 1.f);
        size_t a = size_t(start * kRate), n = size_t(dur * kRate);
        double phase = 0;
        for (size_t i = 0; i < n && a + i < s.size(); ++i) {
            double t = double(i) / kRate;
            double f = freq_end > 0 ? freq + (freq_end - freq) * (t / dur) : freq;
            phase += f / kRate;
            double p = phase - std::floor(phase);
            double v = 0;
            switch (w) {
            case Shape::Square: v = p < 0.5 ? 1 : -1; break;
            case Shape::Triangle: v = 4 * std::fabs(p - 0.5) - 1; break;
            case Shape::Sine: v = std::sin(2 * kPi * p); break;
            case Shape::Noise: v = noise(rng); break;
            }
            double attack = std::min(1.0, t / 0.006);
            double release = std::min(1.0, (dur - t) / std::max(0.02, dur * 0.35));
            s[a + i] += float(v * vol * attack * release);
        }
    }

    Sound to_sound() const {
        auto* data = static_cast<int16_t*>(MemAlloc(unsigned(s.size() * sizeof(int16_t))));
        for (size_t i = 0; i < s.size(); ++i) data[i] = int16_t(std::clamp(s[i], -1.f, 1.f) * 32000); // oltre il fondo scala si taglia
        ::Wave wave{unsigned(s.size()), kRate, 16, 1, data};
        Sound snd = LoadSoundFromWave(wave);
        UnloadWave(wave);
        return snd;
    }
};

double note(int semitones_from_a4) { return 440.0 * std::pow(2.0, semitones_from_a4 / 12.0); }
// Note utili (semitoni da A4)
constexpr int C5 = 3, E5 = 7, G5 = 10, C6 = 15, E6 = 19, G6 = 22, C4 = -9, E4 = -5, G4 = -2, G3 = -14;

} // namespace

Sounds load() {
    Sounds out{};

    { // Arpeggio + accordo: traguardo e premio
        Buffer b(1.35);
        int seq[] = {C5, E5, G5, C6};
        for (int i = 0; i < 4; ++i) b.tone(i * 0.085, 0.11, note(seq[i]), 0.22, Shape::Square);
        for (int n : {C6, E6, G6}) b.tone(0.36, 0.85, note(n), 0.16, Shape::Triangle);
        b.tone(0.36, 0.6, note(C6), 0.07, Shape::Square);
        b.tone(0.95, 0.08, note(C6 + 12), 0.10, Shape::Square);
        b.tone(1.03, 0.25, note(G6 + 12), 0.10, Shape::Square);
        out.fanfare = b.to_sound();
    }
    { // L'allarme (DESIGN.md §4.5), in loop: deve dare fastidio anche a volume minimo. Onde quadre a fondo scala attorno
      // ai 3 kHz, dove l'orecchio è più sensibile, due voci stonate tra loro che battono, una sirena che sale sotto e
      // scariche di rumore; il taglio a fondo scala lo rende ancora più aspro
        Buffer b(2.4);
        std::mt19937 rng(11);
        std::uniform_real_distribution<float> noise(-1.f, 1.f);
        double p1 = 0, p2 = 0, p3 = 0;
        for (size_t i = 0; i < b.s.size(); ++i) {
            double t = double(i) / kRate;
            int step = int(t * 14);                                   // 14 scatti al secondo
            double f1 = (step % 2 ? 3136 : 2637) * (1 + 0.02 * std::sin(2 * kPi * 9 * t)); // due note a un tono, tremolanti
            double f2 = f1 * 1.06;                                    // la seconda voce, stonata: batte
            double f3 = 500 + 1900 * std::fmod(t, 0.8) / 0.8;         // la sirena, a dente di sega
            p1 += f1 / kRate, p2 += f2 / kRate, p3 += f3 / kRate;
            double v = (std::fmod(p1, 1.0) < 0.5 ? 1 : -1) * 0.75 + (std::fmod(p2, 1.0) < 0.5 ? 1 : -1) * 0.55 +
                       (2 * std::fmod(p3, 1.0) - 1) * 0.5;
            if (step % 7 == 6) v += noise(rng) * 0.9;                 // ogni mezzo secondo una scarica
            b.s[i] = float(v);
        }
        out.alarm = b.to_sound();
    }
    { // Colpo subito
        Buffer b(0.3);
        b.tone(0, 0.24, 420, 0.3, Shape::Square, 110);
        b.tone(0, 0.08, 0, 0.25, Shape::Noise);
        out.hurt = b.to_sound();
    }
    { // Morte: discesa
        Buffer b(1.4);
        int seq[] = {G4, E4, C4, G3};
        for (int i = 0; i < 4; ++i) b.tone(i * 0.2, 0.22, note(seq[i]), 0.25, Shape::Square);
        b.tone(0.8, 0.55, note(G3 - 12), 0.25, Shape::Triangle, note(G3 - 17));
        out.death = b.to_sound();
    }
    {
        Buffer b(0.05);
        b.tone(0, 0.035, 1300, 0.12, Shape::Sine);
        out.click = b.to_sound();
    }
    {
        Buffer b(0.35);
        b.tone(0, 0.07, note(E6 + 2), 0.18, Shape::Square);
        b.tone(0.07, 0.25, note(E6 + 7), 0.18, Shape::Square);
        out.coin = b.to_sound();
    }
    { // Run completata: fanfara lunga
        Buffer b(2.4);
        int seq[] = {G4, C5, E5, G5, E5, G5};
        double t = 0;
        for (int i = 0; i < 6; ++i, t += 0.14) b.tone(t, 0.16, note(seq[i]), 0.2, Shape::Square);
        for (int n : {C5, E5, G5, C6}) b.tone(t, 1.4, note(n), 0.12, Shape::Triangle);
        b.tone(t, 1.2, note(C6), 0.08, Shape::Square);
        out.complete = b.to_sound();
    }
    { // Timer scaduto: tre rintocchi di campanello
        Buffer b(1.3);
        for (int i = 0; i < 3; ++i) {
            b.tone(i * 0.3, 0.45, 1318.5, 0.22, Shape::Sine);
            b.tone(i * 0.3, 0.3, 2637, 0.06, Shape::Sine);
            b.tone(i * 0.3, 0.12, 1318.5, 0.08, Shape::Triangle);
        }
        out.timeup = b.to_sound();
    }
    { // Vittoria: tre colpi veloci e un accordo maggiore che resta, con un luccichio in cima
        Buffer b(2.2);
        for (int i = 0; i < 3; ++i) b.tone(i * 0.11, 0.09, note(G5), 0.2, Shape::Square);
        b.tone(0.33, 0.22, note(E5 + 12), 0.2, Shape::Square);
        for (int n : {C6, E6, G6, C6 + 12}) b.tone(0.55, 1.5, note(n), 0.12, Shape::Triangle);
        b.tone(0.55, 1.1, note(C6), 0.08, Shape::Square);
        for (int i = 0; i < 4; ++i) b.tone(0.75 + i * 0.09, 0.07, note(G6 + 12 + (i % 2) * 5), 0.06, Shape::Square);
        out.win = b.to_sound();
    }
    { // Sconfitta: il trombone triste, tre note che scivolano giù e l'ultima lunga e tremolante
        Buffer b(2.6);
        int seq[] = {E4, E4 - 1, E4 - 2};
        for (int i = 0; i < 3; ++i) {
            b.tone(i * 0.42, 0.38, note(seq[i]), 0.2, Shape::Triangle, note(seq[i]) * 0.97);
            b.tone(i * 0.42, 0.38, note(seq[i] - 12), 0.08, Shape::Square, note(seq[i] - 12) * 0.97);
        }
        double t = 1.26;
        for (int k = 0; k < 10; ++k, t += 0.11) { // il tremolo: piccole scivolate su e giù
            double f = note(E4 - 3) * (k % 2 ? 0.985 : 1.0);
            b.tone(t, 0.12, f, 0.2 * (1 - k / 14.0), Shape::Triangle, note(E4 - 3) * (k % 2 ? 1.0 : 0.985));
        }
        out.lose = b.to_sound();
    }
    { // Esplosione: un colpo di rumore che si spegne piano, con sotto un rombo basso che scende
        Buffer b(1.2);
        std::mt19937 rng(23);
        std::uniform_real_distribution<float> noise(-1.f, 1.f);
        double p = 0, lp = 0;
        for (size_t i = 0; i < b.s.size(); ++i) {
            double t = double(i) / kRate;
            double env = std::exp(-t * 5.5) * std::min(1.0, t / 0.003);
            lp += (noise(rng) - lp) * (0.08 + 0.5 * std::exp(-t * 12)); // il rumore si scurisce mentre si spegne
            double f = 70 * std::exp(-t * 1.5) + 28;
            p += f / kRate;
            double rumble = std::sin(2 * kPi * p) * std::exp(-t * 2.8);
            b.s[i] = float(lp * env * 1.6 + rumble * 0.75);
        }
        out.boom = b.to_sound();
    }
    return out;
}

void unload(Sounds& s) {
    for (Sound* snd : {&s.fanfare, &s.alarm, &s.hurt, &s.death, &s.click, &s.coin, &s.complete, &s.timeup, &s.win, &s.lose, &s.boom})
        UnloadSound(*snd);
}

} // namespace audio
