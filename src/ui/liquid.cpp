#include "liquid.hpp"

#include <raymath.h>

#include <algorithm>
#include <cmath>

namespace liquid {

void Sim::init(const vessel::Profile& p, float fill, float zeta, float temp) {
    prof_ = p;
    zeta_ = zeta;
    temp_ = temp;
    float R = prof_.rmax(), z0 = prof_.z0(), z1 = prof_.z1();
    h_ = R / 13;
    cell_vol_ = h_ * h_ * h_;
    cells_.clear();
    for (float z = z0 + h_ / 2; z < z1; z += h_)
        for (float y = -R + h_ / 2; y < R; y += h_)
            for (float x = -R + h_ / 2; x < R; x += h_)
                if (std::sqrt(x * x + y * y) < prof_.radius_at(z)) cells_.push_back({prof_.ax + x, prof_.ay + y, z});
    full_ = float(cells_.size()) * cell_vol_;
    vol_ = full_ * std::clamp(fill, 0.f, 1.f);
    n_ = {0, 0, 1}, w_ = {0, 0, 0};
    d_ = solve(n_, vol_);
    Vector3 cen;
    below(n_, d_, &cen);
    c_ = Vector3Add(cen, Vector3Scale(n_, d_ - Vector3DotProduct(cen, n_)));
    rs_ = prof_.radius_at(std::clamp(c_.z, prof_.z0() + 1e-4f, prof_.z1() - 1e-4f));
}

float Sim::below(Vector3 n, float d, Vector3* centroid) const {
    float v = 0;
    Vector3 c{0, 0, 0};
    for (Vector3 p : cells_) {
        // la parte del cubetto sotto il piano, contata in modo continuo (niente scalini quando il piano si muove)
        float f = std::clamp((d - Vector3DotProduct(p, n)) / h_ + 0.5f, 0.f, 1.f);
        v += f;
        if (centroid) c = Vector3Add(c, Vector3Scale(p, f));
    }
    if (centroid) *centroid = v > 0 ? Vector3Scale(c, 1 / v) : Vector3{prof_.ax, prof_.ay, prof_.z0()};
    return v * cell_vol_;
}

float Sim::solve(Vector3 n, float v) const {
    float lo = 1e9f, hi = -1e9f;
    for (Vector3 p : cells_) {
        float q = Vector3DotProduct(p, n);
        lo = std::min(lo, q), hi = std::max(hi, q);
    }
    lo -= h_, hi += h_;
    for (int it = 0; it < 26; ++it) {
        float mid = 0.5f * (lo + hi);
        if (below(n, mid, nullptr) < v) lo = mid;
        else hi = mid;
    }
    return 0.5f * (lo + hi);
}

void Sim::carry(const Matrix& rot) {
    n_ = Vector3Normalize(Vector3Transform(n_, rot));
    w_ = Vector3Transform(w_, rot);
}

float Sim::step(float dt, Vector3 g) {
    if (!ready() || dt <= 0) return 0;
    float gl = std::max(Vector3Length(g), 0.1f);
    Vector3 neq = Vector3Scale(g, -1 / gl); // la superficie a riposo: perpendicolare alla gravità sentita
    // l'onda: la frequenza del primo modo per il raggio e la profondità a cui sta il liquido
    float zc = c_.z;
    float R = std::max(prof_.radius_at(std::clamp(zc, prof_.z0() + 1e-4f, prof_.z1() - 1e-4f)), 0.01f);
    float depth = std::max(zc - prof_.z0(), 0.005f);
    float k = 1.841f / R;
    float w0 = std::sqrt(gl * k * std::tanh(k * depth));
    int n = std::max(1, int(std::ceil(dt * w0 / 0.15f)));
    float hstep = dt / float(n);
    for (int i = 0; i < n; ++i) {
        // il ritorno verso il riposo e lo smorzamento, sulla velocità angolare della superficie
        Vector3 torque = Vector3Scale(Vector3CrossProduct(n_, neq), w0 * w0);
        w_ = Vector3Add(w_, Vector3Scale(Vector3Subtract(torque, Vector3Scale(w_, 2 * zeta_ * w0)), hstep));
        w_ = Vector3Subtract(w_, Vector3Scale(n_, Vector3DotProduct(w_, n_))); // solo inclinazione, niente giro su sé stessa
        n_ = Vector3Normalize(Vector3Add(n_, Vector3Scale(Vector3CrossProduct(w_, n_), hstep)));
    }
    // il bordo: il suo punto più basso lungo la normale; quanto ci sta sotto il piano che passa di lì
    float spilled = 0;
    Vector2 rim = prof_.pts.back();
    for (int i = int(prof_.pts.size()) - 1; i >= 0; --i)
        if (prof_.pts[size_t(i)].x > 1e-4f) {
            rim = prof_.pts[size_t(i)];
            break;
        }
    float nxy = std::sqrt(n_.x * n_.x + n_.y * n_.y);
    Vector3 out = nxy > 1e-5f ? Vector3{-n_.x / nxy, -n_.y / nxy, 0} : Vector3{1, 0, 0};
    spill_ = {prof_.ax + out.x * rim.x, prof_.ay + out.y * rim.x, rim.y};
    float dmax = Vector3DotProduct(spill_, n_);
    float cap = below(n_, dmax, nullptr);
    if (vol_ > cap) { // esce dal bordo: in fretta, ma non tutto in un colpo
        spilled = (vol_ - cap) * std::min(1.f, dt * 8 + 0.02f);
        vol_ -= spilled;
    }
    d_ = solve(n_, vol_);
    Vector3 cen;
    below(n_, d_, &cen);
    c_ = Vector3Add(cen, Vector3Scale(n_, d_ - Vector3DotProduct(cen, n_))); // il baricentro, portato sulla superficie
    rs_ = prof_.radius_at(std::clamp(c_.z, prof_.z0() + 1e-4f, prof_.z1() - 1e-4f));
    // si raffredda verso l'aria della stanza (20 °C), in una ventina di minuti
    temp_ = 20 + (temp_ - 20) * std::exp(-dt / 1200.f);
    return spilled;
}

} // namespace liquid
