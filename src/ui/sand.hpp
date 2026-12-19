// La sabbia delle clessidre: grani veri. Ogni grano è una sferetta che cade, urta gli altri e le pareti di vetro e ci
// attrita (attrito statico e dinamico): il mucchio prende la sua pendenza, il collo lascia passare la sabbia al ritmo che
// la sua larghezza permette, e se la clessidra si gira, si scuote o si rovescia, la sabbia la segue.
// Il metodo: dinamica basata sulle posizioni a passi piccoli (Müller et al. 2007; l'attrito dei contatti come in Macklin et
// al. 2014, "Unified particle physics for real-time applications"), i vicini in una griglia, la parete come distanza dal
// profilo dell'ampolla in una tabella (raggio, altezza). Tutto nel riferimento della clessidra: la gravità che sente la
// sabbia è quella vera meno l'accelerazione della clessidra, girata nel suo riferimento.
#pragma once

#include "vessel.hpp"

#include <raylib.h>

#include <vector>

namespace sand {

class Sim {
public:
    // grani di raggio grain_r che riempiono fill dell'ampolla di partenza (in alto, o in basso), ammucchiati verso il
    // collo; seed: la loro disposizione
    void init(const vessel::Profile& p, float grain_r, float fill, bool start_top, unsigned seed);
    // avanza di dt secondi; g: la gravità sentita, nel riferimento della clessidra (m/s²)
    void step(float dt, Vector3 g);
    int count() const { return int(x_.size()); }
    const std::vector<Vector3>& positions() const { return x_; }
    const std::vector<int>& ids() const { return id_; } // quale grano è (i grani si riordinano, il colore resta suo)
    float radius() const { return r_; }
    bool ready() const { return !x_.empty(); }
    bool asleep() const { return asleep_; }

private:
    vessel::Profile prof_;
    float r_ = 0.005f;
    std::vector<Vector3> x_, p_, v_;
    // la parete: la distanza col segno in una tabella (raggio, altezza)
    std::vector<float> sdf_;
    int nr_ = 0, nz_ = 0;
    float dr_ = 0.002f, zlo_ = 0;
    // la griglia dei vicini
    std::vector<int> cell_start_, cell_of_, sorted_;
    int gx_ = 0, gz_ = 0;
    float glo_x_ = 0, glo_z_ = 0, gcell_ = 0.01f;
    std::vector<Vector3> tmp_;
    std::vector<int> id_, tmpi_;
    // ferma: tutti i grani quasi immobili per un po' e la gravità sentita sempre quella; si sveglia appena cambia
    bool asleep_ = false;
    int still_ = 0;
    Vector3 g_sleep_{0, 0, 0};
    float sdf(float rho, float z, float* g_rho, float* g_z) const;
    void build_grid();
    void substep(float h, Vector3 g);
};

} // namespace sand
