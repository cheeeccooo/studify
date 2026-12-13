// Le particelle delle stanze 3D: vedi particles3d.hpp.
#include "ui/particles3d.hpp"

#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>

namespace particles {

void System::init() {
    if (soft_.id) return;
    // un dischetto morbido (fuoco, scintille, polvere) e uno sbuffo irregolare (fumo), bianchi: il colore lo dà la particella
    const int S = 64;
    Image soft = GenImageColor(S, S, BLANK);
    Image noise = GenImagePerlinNoise(S, S, 0, 0, 4.0f);
    Image puff = GenImageColor(S, S, BLANK);
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x) {
            float dx = (float(x) + 0.5f) / S * 2 - 1, dy = (float(y) + 0.5f) / S * 2 - 1;
            float r = std::sqrt(dx * dx + dy * dy);
            float a = std::clamp(1 - r, 0.f, 1.f);
            ImageDrawPixel(&soft, x, y, Color{255, 255, 255, (unsigned char)(255 * a * a)});
            float n = GetImageColor(noise, x, y).r / 255.f;
            float b = std::clamp(1 - r * (0.75f + 0.5f * n), 0.f, 1.f);
            ImageDrawPixel(&puff, x, y, Color{255, 255, 255, (unsigned char)(255 * b * b * (0.6f + 0.4f * n))});
        }
    soft_ = LoadTextureFromImage(soft);
    smoke_ = LoadTextureFromImage(puff);
    SetTextureFilter(soft_, TEXTURE_FILTER_BILINEAR);
    SetTextureFilter(smoke_, TEXTURE_FILTER_BILINEAR);
    UnloadImage(soft), UnloadImage(noise), UnloadImage(puff);
}

void System::update(float dt, Vector3 lo, Vector3 hi) {
    for (auto& p : ps_) {
        p.age += dt;
        // il moto esatto con accelerazione costante a e resistenza k: la velocità tende a a/k esponenzialmente
        float k = p.drag;
        if (k > 1e-4f) {
            Vector3 vinf = Vector3Scale(p.accel, 1 / k);
            float e = std::exp(-k * dt);
            Vector3 dv = Vector3Subtract(p.v, vinf);
            p.x = Vector3Add(p.x, Vector3Add(Vector3Scale(vinf, dt), Vector3Scale(dv, (1 - e) / k)));
            p.v = Vector3Add(vinf, Vector3Scale(dv, e));
        } else {
            p.x = Vector3Add(p.x, Vector3Add(Vector3Scale(p.v, dt), Vector3Scale(p.accel, 0.5f * dt * dt)));
            p.v = Vector3Add(p.v, Vector3Scale(p.accel, dt));
        }
        p.rot += p.spin * dt;
        // le pareti: rimbalza o scivola (via la componente contro la parete, un po' d'attrito sul resto)
        float t = p.age / std::max(p.life, 1e-3f);
        float r = (p.size0 + (p.size1 - p.size0) * t) * 0.35f;
        auto wall = [&](float& x, float& v, float lo_, float hi_, float& ta, float& tb) {
            if (x < lo_ + r) {
                x = lo_ + r;
                if (v < 0) v = -v * p.bounce, ta *= 0.85f, tb *= 0.85f;
            } else if (x > hi_ - r) {
                x = hi_ - r;
                if (v > 0) v = -v * p.bounce, ta *= 0.85f, tb *= 0.85f;
            }
        };
        wall(p.x.x, p.v.x, lo.x, hi.x, p.v.y, p.v.z);
        wall(p.x.y, p.v.y, lo.y, hi.y, p.v.x, p.v.z);
        wall(p.x.z, p.v.z, lo.z, hi.z, p.v.x, p.v.y);
    }
    std::erase_if(ps_, [](const Particle& p) { return p.age >= p.life; });
}

void System::draw(Vector3 cam_pos, Vector3 cam_right, Vector3 cam_up, float light) {
    init();
    if (ps_.empty()) return;
    auto color_of = [&](const Particle& p, float t) {
        Color c{(unsigned char)(p.c0.r + (p.c1.r - p.c0.r) * t), (unsigned char)(p.c0.g + (p.c1.g - p.c0.g) * t),
                (unsigned char)(p.c0.b + (p.c1.b - p.c0.b) * t), (unsigned char)(p.c0.a + (p.c1.a - p.c0.a) * t)};
        float fade = std::min(1.f, t * 12) * (1 - t * t); // entra in fretta, esce piano
        c.a = (unsigned char)(c.a * std::clamp(fade, 0.f, 1.f));
        if (p.kind == Kind::Smoke || p.kind == Kind::Dust) {
            float l = std::min(light, 2.5f);
            c.r = (unsigned char)std::min(255.f, c.r * l), c.g = (unsigned char)std::min(255.f, c.g * l), c.b = (unsigned char)std::min(255.f, c.b * l);
        }
        return c;
    };
    auto quad = [&](const Particle& p) {
        float t = p.age / std::max(p.life, 1e-3f);
        float s = (p.size0 + (p.size1 - p.size0) * t) * 0.5f;
        Color c = color_of(p, t);
        float cr = std::cos(p.rot), sr = std::sin(p.rot);
        Vector3 rx = Vector3Add(Vector3Scale(cam_right, cr * s), Vector3Scale(cam_up, sr * s));
        Vector3 ry = Vector3Add(Vector3Scale(cam_right, -sr * s), Vector3Scale(cam_up, cr * s));
        if (p.kind == Kind::Spark) { // le scintille: una striscia lungo il moto
            Vector3 v = p.v;
            Vector3 along = Vector3Subtract(v, Vector3Scale(Vector3Normalize(Vector3Subtract(p.x, cam_pos)), Vector3DotProduct(v, Vector3Normalize(Vector3Subtract(p.x, cam_pos)))));
            float l = Vector3Length(along);
            if (l > 1e-3f) {
                ry = Vector3Scale(along, std::min(0.06f, l * 0.012f) / l + s / l);
                rx = Vector3Scale(Vector3Normalize(Vector3CrossProduct(along, Vector3Subtract(cam_pos, p.x))), s);
            }
        }
        rlColor4ub(c.r, c.g, c.b, c.a);
        Vector3 q[4] = {Vector3Subtract(Vector3Subtract(p.x, rx), ry), Vector3Subtract(Vector3Add(p.x, rx), ry), Vector3Add(Vector3Add(p.x, rx), ry),
                        Vector3Add(Vector3Subtract(p.x, rx), ry)};
        float uv[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
        for (int k = 0; k < 4; ++k) rlTexCoord2f(uv[k][0], uv[k][1]), rlVertex3f(q[k].x, q[k].y, q[k].z);
    };
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    // il fumo e la polvere: coprono, dal più lontano al più vicino
    std::vector<const Particle*> dark;
    for (const auto& p : ps_)
        if (p.kind == Kind::Smoke || p.kind == Kind::Dust) dark.push_back(&p);
    std::sort(dark.begin(), dark.end(), [&](const Particle* a, const Particle* b) {
        return Vector3DistanceSqr(a->x, cam_pos) > Vector3DistanceSqr(b->x, cam_pos);
    });
    BeginBlendMode(BLEND_ALPHA);
    rlSetTexture(smoke_.id);
    rlBegin(RL_QUADS);
    for (const Particle* p : dark) quad(*p);
    rlEnd();
    rlDrawRenderBatchActive();
    EndBlendMode();
    // il fuoco, le scintille, le braci: fanno luce, si sommano
    BeginBlendMode(BLEND_ADDITIVE);
    rlSetTexture(soft_.id);
    rlBegin(RL_QUADS);
    for (const auto& p : ps_)
        if (p.kind == Kind::Fire || p.kind == Kind::Spark || p.kind == Kind::Ember) quad(p);
    rlEnd();
    rlDrawRenderBatchActive();
    EndBlendMode();
    rlSetTexture(0);
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

} // namespace particles
