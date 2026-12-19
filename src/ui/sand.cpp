#include "sand.hpp"

#include <raymath.h>

#include <algorithm>
#include <cmath>
#include <random>

namespace sand {

namespace {
constexpr float kMuStatic = 0.55f;  // l'attrito tra i grani (la sabbia asciutta: un mucchio a circa 30 gradi)
constexpr float kMuDynamic = 0.42f;
constexpr float kMuWall = 0.3f;     // sul vetro liscio scivola di più
constexpr float kSub = 1.f / 150;   // il passo: a 1 m/s un grano si sposta meno di un suo diametro
constexpr int kIters = 2;           // le passate sui vincoli a ogni passo
} // namespace

void Sim::init(const vessel::Profile& p, float grain_r, float fill, bool start_top, unsigned seed) {
    prof_ = p;
    r_ = grain_r;
    x_.clear(), v_.clear(), p_.clear();
    // la parete: la distanza col segno in una tabella, con un margine intorno
    float R = prof_.rmax(), z0 = prof_.z0(), z1 = prof_.z1();
    dr_ = std::max(0.0015f, R / 90);
    nr_ = int(R / dr_) + 6;
    zlo_ = z0 - 4 * dr_;
    nz_ = int((z1 - z0) / dr_) + 9;
    sdf_.assign(size_t(nr_ * nz_), 0.f);
    for (int k = 0; k < nz_; ++k)
        for (int i = 0; i < nr_; ++i) sdf_[size_t(k * nr_ + i)] = prof_.signed_distance(float(i) * dr_, zlo_ + float(k) * dr_);
    // il collo: dove l'ampolla è più stretta, nella parte di mezzo
    float zm = 0.5f * (z0 + z1), rm = 1e9f;
    for (int i = 0; i <= 200; ++i) {
        float z = z0 + (z1 - z0) * (0.25f + 0.5f * float(i) / 200);
        float r = prof_.radius_at(z);
        if (r < rm) rm = r, zm = z;
    }
    // quanti grani: la parte riempita del volume dell'ampolla di partenza, impaccati come la sabbia (60%)
    float V = 0;
    for (int i = 0; i < 400; ++i) {
        float za = start_top ? zm + (z1 - zm) * float(i) / 400 : z0 + (zm - z0) * float(i) / 400;
        float dz = (start_top ? z1 - zm : zm - z0) / 400;
        float r = prof_.radius_at(za + dz / 2);
        V += PI * r * r * dz;
    }
    float vg = 4.f / 3 * PI * r_ * r_ * r_;
    int n = std::clamp(int(fill * V * 0.6f / vg), 50, 4500);
    // i posti: una griglia fitta dentro l'ampolla di partenza, appena mossa; i più vicini al collo
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> jit(-0.08f, 0.08f);
    float s = 2 * r_ * 1.04f;
    std::vector<Vector3> cand;
    for (float z = (start_top ? zm : z0) + r_; z < (start_top ? z1 : zm) - r_; z += s)
        for (float y = -R; y <= R; y += s)
            for (float x = -R; x <= R; x += s) {
                float rho = std::sqrt(x * x + y * y);
                if (prof_.signed_distance(rho, z) < -r_ * 1.1f) cand.push_back({prof_.ax + x + jit(rng) * r_, prof_.ay + y + jit(rng) * r_, z});
            }
    std::sort(cand.begin(), cand.end(), [&](Vector3 a, Vector3 b) { return std::fabs(a.z - zm) < std::fabs(b.z - zm); });
    if (int(cand.size()) > n) cand.resize(size_t(n));
    x_ = cand;
    p_ = x_;
    v_.assign(x_.size(), {0, 0, 0});
    id_.resize(x_.size());
    for (size_t i = 0; i < id_.size(); ++i) id_[i] = int(i);
    asleep_ = false, still_ = 0;
    // la griglia dei vicini: celle larghe un grano
    gcell_ = 2 * r_;
    glo_x_ = -R - 2 * r_;
    gx_ = int((2 * R + 4 * r_) / gcell_) + 1;
    glo_z_ = z0 - 2 * r_;
    gz_ = int((z1 - z0 + 4 * r_) / gcell_) + 1;
}

float Sim::sdf(float rho, float z, float* g_rho, float* g_z) const {
    auto at = [&](float r, float zz) {
        float fi = std::clamp(r / dr_, 0.f, float(nr_ - 1) - 1e-3f), fk = std::clamp((zz - zlo_) / dr_, 0.f, float(nz_ - 1) - 1e-3f);
        int i = int(fi), k = int(fk);
        float a = fi - float(i), b = fk - float(k);
        const float* row0 = &sdf_[size_t(k * nr_)];
        const float* row1 = &sdf_[size_t((k + 1) * nr_)];
        return (row0[i] * (1 - a) + row0[i + 1] * a) * (1 - b) + (row1[i] * (1 - a) + row1[i + 1] * a) * b;
    };
    float d = at(rho, z);
    if (g_rho) {
        float gr = (at(rho + dr_, z) - at(std::max(0.f, rho - dr_), z)) / (rho > dr_ ? 2 * dr_ : rho + dr_);
        float gzz = (at(rho, z + dr_) - at(rho, z - dr_)) / (2 * dr_);
        float l = std::sqrt(gr * gr + gzz * gzz);
        *g_rho = l > 1e-6f ? gr / l : 0.f;
        *g_z = l > 1e-6f ? gzz / l : 1.f;
    }
    return d;
}

void Sim::build_grid() {
    int nc = gx_ * gx_ * gz_;
    cell_start_.assign(size_t(nc + 1), 0);
    cell_of_.resize(p_.size());
    for (size_t i = 0; i < p_.size(); ++i) {
        int cx = std::clamp(int((p_[i].x - prof_.ax - glo_x_) / gcell_), 0, gx_ - 1);
        int cy = std::clamp(int((p_[i].y - prof_.ay - glo_x_) / gcell_), 0, gx_ - 1);
        int cz = std::clamp(int((p_[i].z - glo_z_) / gcell_), 0, gz_ - 1);
        int c = (cz * gx_ + cy) * gx_ + cx;
        cell_of_[i] = c;
        ++cell_start_[size_t(c + 1)];
    }
    for (int c = 0; c < nc; ++c) cell_start_[size_t(c + 1)] += cell_start_[size_t(c)];
    sorted_.resize(p_.size());
    std::vector<int> fill(cell_start_.begin(), cell_start_.end() - 1);
    for (size_t i = 0; i < p_.size(); ++i) sorted_[size_t(fill[size_t(cell_of_[i])]++)] = int(i);
    // i grani in ordine di cella anche in memoria: i vicini di un grano stanno vicini (molto più veloce da scorrere)
    auto reorder = [&](std::vector<Vector3>& a) {
        tmp_.resize(a.size());
        for (size_t k = 0; k < a.size(); ++k) tmp_[k] = a[size_t(sorted_[k])];
        a.swap(tmp_);
    };
    reorder(x_), reorder(p_), reorder(v_);
    tmpi_.resize(id_.size());
    for (size_t k = 0; k < id_.size(); ++k) tmpi_[k] = id_[size_t(sorted_[k])];
    id_.swap(tmpi_);
    std::vector<int> cells(cell_of_.size());
    for (size_t k = 0; k < cell_of_.size(); ++k) cells[k] = cell_of_[size_t(sorted_[k])];
    cell_of_.swap(cells);
    for (size_t k = 0; k < sorted_.size(); ++k) sorted_[k] = int(k);
}

void Sim::substep(float h, Vector3 g) {
    size_t n = x_.size();
    for (size_t i = 0; i < n; ++i) {
        v_[i] = Vector3Add(v_[i], Vector3Scale(g, h));
        p_[i] = Vector3Add(x_[i], Vector3Scale(v_[i], h));
    }
    build_grid();
    float d2min = 4 * r_ * r_;
    // l'attrito: lo spostamento di questo passo lungo il contatto si toglie tutto (statico) o in parte (dinamico)
    auto friction = [](Vector3 rel, Vector3 nrm, float pen, float mus, float muk) {
        Vector3 tan = Vector3Subtract(rel, Vector3Scale(nrm, Vector3DotProduct(rel, nrm)));
        float tl = Vector3Length(tan);
        if (tl < 1e-9f) return Vector3{0, 0, 0};
        float f = tl < mus * pen ? 1.f : std::min(1.f, muk * pen / tl);
        return Vector3Scale(tan, f);
    };
    for (int it = 0; it < kIters; ++it) {
        // i grani tra loro: ogni coppia una volta sola, la cella con sé stessa e con le tredici "in avanti"
        auto pair = [&](size_t i, size_t j) {
            Vector3 d = Vector3Subtract(p_[i], p_[j]);
            float dd = Vector3DotProduct(d, d);
            if (dd >= d2min || dd < 1e-14f) return;
            float dist = std::sqrt(dd);
            float pen = 2 * r_ - dist;
            Vector3 nrm = Vector3Scale(d, 1 / dist);
            Vector3 corr = Vector3Scale(nrm, pen * 0.5f);
            p_[i] = Vector3Add(p_[i], corr);
            p_[j] = Vector3Subtract(p_[j], corr);
            Vector3 rel = Vector3Subtract(Vector3Subtract(p_[i], x_[i]), Vector3Subtract(p_[j], x_[j]));
            Vector3 f = Vector3Scale(friction(rel, nrm, pen, kMuStatic, kMuDynamic), 0.5f);
            p_[i] = Vector3Subtract(p_[i], f);
            p_[j] = Vector3Add(p_[j], f);
        };
        static const int fwd[13][3] = {{1, 0, 0},  {-1, 1, 0}, {0, 1, 0},  {1, 1, 0},  {-1, -1, 1}, {0, -1, 1}, {1, -1, 1},
                                       {-1, 0, 1}, {0, 0, 1},  {1, 0, 1},  {-1, 1, 1}, {0, 1, 1},   {1, 1, 1}};
        int nc = gx_ * gx_ * gz_;
        for (int c = 0; c < nc; ++c) {
            int a0 = cell_start_[size_t(c)], a1 = cell_start_[size_t(c + 1)];
            if (a0 == a1) continue;
            int cx = c % gx_, cy = (c / gx_) % gx_, cz = c / (gx_ * gx_);
            for (int i = a0; i < a1; ++i)
                for (int j = i + 1; j < a1; ++j) pair(size_t(i), size_t(j));
            for (const auto& o : fwd) {
                int xx = cx + o[0], yy = cy + o[1], zz = cz + o[2];
                if (xx < 0 || xx >= gx_ || yy < 0 || yy >= gx_ || zz >= gz_) continue;
                int cc = (zz * gx_ + yy) * gx_ + xx;
                int b0 = cell_start_[size_t(cc)], b1 = cell_start_[size_t(cc + 1)];
                for (int i = a0; i < a1; ++i)
                    for (int j = b0; j < b1; ++j) pair(size_t(i), size_t(j));
            }
        }
        // la parete di vetro
        for (size_t i = 0; i < n; ++i) {
            float qx = p_[i].x - prof_.ax, qy = p_[i].y - prof_.ay;
            float rho = std::sqrt(qx * qx + qy * qy);
            float gr, gz;
            float pen = sdf(rho, p_[i].z, &gr, &gz) + r_;
            if (pen <= 0) continue;
            Vector3 radial = rho > 1e-6f ? Vector3{qx / rho, qy / rho, 0} : Vector3{1, 0, 0};
            Vector3 nrm{radial.x * gr, radial.y * gr, gz}; // verso fuori
            p_[i] = Vector3Subtract(p_[i], Vector3Scale(nrm, pen));
            Vector3 rel = Vector3Subtract(p_[i], x_[i]);
            p_[i] = Vector3Subtract(p_[i], friction(rel, nrm, pen, kMuWall, kMuWall * 0.8f));
        }
    }
    for (size_t i = 0; i < n; ++i) {
        Vector3 v = Vector3Scale(Vector3Subtract(p_[i], x_[i]), 1 / h);
        float l = Vector3Length(v);
        if (l > 4.f) v = Vector3Scale(v, 4.f / l); // un grano non va più veloce di così: i passi restano piccoli
        // il tremolio di un mucchio fermo (le poche passate a ogni passo non reggono del tutto il peso dei grani sopra):
        // le velocità sotto pochi centimetri al secondo si spengono, quelle di un grano che scorre restano
        else if (l < 0.06f) v = Vector3Scale(v, l < 0.03f ? 0.2f : 0.6f);
        v_[i] = v;
        x_[i] = p_[i];
    }
}

void Sim::step(float dt, Vector3 g) {
    if (x_.empty() || dt <= 0) return;
    if (asleep_) {
        if (Vector3Distance(g, g_sleep_) < 0.3f) return;
        asleep_ = false, still_ = 0;
    }
    int n = std::clamp(int(std::ceil(dt / kSub)), 1, 6);
    for (int k = 0; k < n; ++k) substep(dt / float(n), g);
    // tutta ferma? (in media sotto 7 mm/s e meno di un grano su cinquanta sopra 5 cm/s, per mezzo secondo: qualche grano
    // incastrato che trema non conta)
    float vsum = 0;
    int fast = 0;
    for (const auto& v : v_) {
        float l = Vector3Length(v);
        vsum += l, fast += l > 0.05f;
    }
    still_ = vsum / float(v_.size()) < 0.007f && fast * 50 < int(v_.size()) ? still_ + 1 : 0;
    if (still_ > 15) {
        asleep_ = true, g_sleep_ = g;
        for (auto& v : v_) v = {0, 0, 0};
    }
}

} // namespace sand
