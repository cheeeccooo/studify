// L'interno di un recipiente a simmetria di rivoluzione (le ampolle delle clessidre, le tazze, la coppa), letto da
// assets/models/<nome>.profile (scritto da tools/models/items.py): l'asse e i punti (raggio, altezza) dal basso in alto.
// Qui tutto in metri, nel riferimento dell'oggetto: le coordinate del modello per la sua grandezza nella stanza.
#pragma once

#include <raylib.h>

#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>
#include <vector>

namespace vessel {

struct Profile {
    float ax = 0, ay = 0;     // l'asse
    std::vector<Vector2> pts; // (raggio, altezza), l'altezza che cresce

    bool load(const std::string& path, float scale) {
        char* text = LoadFileText(path.c_str());
        if (!text) return false;
        std::istringstream in(text);
        UnloadFileText(text);
        pts.clear();
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            std::istringstream ls(line);
            if (line.rfind("asse", 0) == 0) {
                std::string tag;
                ls >> tag >> ax >> ay;
                ax *= scale, ay *= scale;
                continue;
            }
            Vector2 p;
            if (ls >> p.x >> p.y) pts.push_back({p.x * scale, p.y * scale});
        }
        std::stable_sort(pts.begin(), pts.end(), [](Vector2 a, Vector2 b) { return a.y < b.y; });
        return pts.size() >= 2;
    }
    float z0() const { return pts.front().y; }
    float z1() const { return pts.back().y; }
    float rmax() const {
        float r = 0;
        for (Vector2 p : pts) r = std::max(r, p.x);
        return r;
    }
    // il raggio dell'interno a quell'altezza (0 sotto il fondo e sopra la cima)
    float radius_at(float z) const {
        if (z <= z0() || z >= z1()) return 0;
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            const Vector2 &a = pts[i], &b = pts[i + 1];
            if (z >= a.y && z <= b.y) {
                float t = b.y - a.y > 1e-7f ? (z - a.y) / (b.y - a.y) : 1.f;
                return a.x + (b.x - a.x) * t;
            }
        }
        return 0;
    }
    // la distanza di (raggio, altezza) dalla parete (la spezzata del profilo), negativa dentro
    float signed_distance(float rho, float z) const {
        float best = 1e9f;
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            Vector2 a = pts[i], b = pts[i + 1];
            float ex = b.x - a.x, ez = b.y - a.y;
            float l2 = ex * ex + ez * ez;
            float t = l2 > 1e-12f ? std::clamp(((rho - a.x) * ex + (z - a.y) * ez) / l2, 0.f, 1.f) : 0.f;
            float dx = rho - (a.x + ex * t), dz = z - (a.y + ez * t);
            best = std::min(best, dx * dx + dz * dz);
        }
        best = std::sqrt(best);
        return rho < radius_at(z) ? -best : best;
    }
};

} // namespace vessel
