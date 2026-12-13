// Le particelle delle stanze 3D: fuoco, fumo, scintille, polvere, braci. Ognuna si muove con la soluzione esatta del moto
// con un'accelerazione costante (la gravità, o la spinta in su dell'aria calda) e una resistenza dell'aria proporzionale
// alla velocità, e urta le pareti della stanza (una scatola): rimbalza, o ci scivola sopra (il fumo sotto il soffitto).
// Si disegnano rivolte a chi guarda, nascoste da quello che hanno davanti; il fumo sopra il resto in ordine di distanza.
#pragma once

#include <raylib.h>

#include <vector>

namespace particles {

enum class Kind { Fire, Smoke, Spark, Dust, Ember };

struct Particle {
    Kind kind = Kind::Fire;
    Vector3 x{0, 0, 0}, v{0, 0, 0};
    Vector3 accel{0, 0, 0}; // costante: la gravità, o la spinta in su
    float drag = 1;         // 1/s: la resistenza dell'aria
    float bounce = 0;       // urtando una parete: quanto rimbalza (0 scivola)
    float age = 0, life = 1;
    float size0 = 0.1f, size1 = 0.3f; // il lato, all'inizio e alla fine (m)
    float rot = 0, spin = 0;
    Color c0 = WHITE, c1 = WHITE;     // il colore all'inizio e alla fine (con l'alfa)
};

class System {
public:
    void add(const Particle& p) { ps_.push_back(p); }
    // lo, hi: la scatola della stanza
    void update(float dt, Vector3 lo, Vector3 hi);
    // Dentro il passaggio 3D (proiezione e camera già impostate). light: quanto è illuminato il fumo (1 normale, di più
    // nel lampo di un'esplosione)
    void draw(Vector3 cam_pos, Vector3 cam_right, Vector3 cam_up, float light);
    size_t count() const { return ps_.size(); }
    void clear() { ps_.clear(); }

private:
    std::vector<Particle> ps_;
    Texture2D soft_{}, smoke_{};
    void init();
};

} // namespace particles
