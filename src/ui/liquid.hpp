// Il liquido delle tazze e della coppa: un volume che si conserva, con la superficie libera. La superficie è il piano che
// lascia sotto di sé, dentro il recipiente, esattamente il volume del liquido; la sua inclinazione segue la gravità sentita
// (quella vera meno l'accelerazione del recipiente) col primo modo dell'onda nel recipiente, un oscillatore smorzato con la
// frequenza di quell'onda: ω² = g k tanh(k h), k = 1.841 / R (il primo zero della derivata di J1 sul raggio R, h la
// profondità). Così il liquido oscilla, si rovescia quando la superficie supera il bordo (esce dal punto più basso del
// bordo), e si raffredda come un corpo caldo nell'aria (la legge di Newton); finché è caldo fuma.
#pragma once

#include "vessel.hpp"

#include <raylib.h>

#include <vector>

namespace liquid {

class Sim {
public:
    // fill: quanto è pieno (0-1, fino al bordo); zeta: lo smorzamento dell'onda (più alto nei liquidi densi); temp: °C
    void init(const vessel::Profile& p, float fill, float zeta, float temp);
    // avanza di dt; g: la gravità sentita nel riferimento del recipiente. Ritorna il volume versato in questo passo (m³)
    float step(float dt, Vector3 g);
    // il recipiente è girato: rot porta i vettori dal suo riferimento di prima a quello di adesso. La superficie non gira
    // con lui (il liquido ha la sua inerzia): resta com'era nel mondo, e poi l'onda la riporta a riposo
    void carry(const Matrix& rot);
    bool ready() const { return full_ > 0; }
    float volume() const { return vol_; }
    float full() const { return full_; }
    Vector3 normal() const { return n_; } // la normale della superficie, verso l'alto del liquido
    float offset() const { return d_; }   // la superficie: i punti con dot(p, normale) = offset
    Vector3 center() const { return c_; } // il centro della superficie
    float surface_radius() const { return rs_; }
    Vector3 spill_point() const { return spill_; }
    float temperature() const { return temp_; }
    const vessel::Profile& profile() const { return prof_; }

private:
    vessel::Profile prof_;
    std::vector<Vector3> cells_; // il dentro del recipiente, a cubetti di lato h_
    float h_ = 0.01f, cell_vol_ = 0;
    float full_ = 0, vol_ = 0, zeta_ = 0.05f, temp_ = 20;
    Vector3 n_{0, 0, 1}, w_{0, 0, 0}, c_{0, 0, 0}, spill_{0, 0, 0};
    float d_ = 0, rs_ = 0;
    float below(Vector3 n, float d, Vector3* centroid) const; // il volume sotto il piano
    float solve(Vector3 n, float v) const;                     // l'offset del piano che lascia sotto il volume v
};

} // namespace liquid
