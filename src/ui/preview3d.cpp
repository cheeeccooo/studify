// TEST NEW FEATURE (menu di debug), branch 3d_dipinto: la cripta del branch 2d, rifatta in 3D vero con lo stesso stile
// dipinto. La stanza si costruisce con le stesse funzioni e gli stessi numeri del 2d (mattoni, lastre, travi, colonne,
// torce, ragnatele, catene, ossa, monete, la porta), ma una volta sola, in una mesh per la scheda grafica; lo z-buffer fa
// il lavoro dell'ordine per distanza. La luce è la stessa del 2d (ambiente, torce che calano con la distanza, buio con la
// distanza, la curva dei colori) in uno shader: sui vertici come nel 2d, oppure su ogni pixel (tasto L). Gli oggetti sono
// modelli fatti in Blender (assets/models/*.mesh): per ora la bomba. Non tocca run, profilo o salvataggi.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <atomic>
#include <chrono>
#include <sstream>
#include <thread>
#include <unordered_map>

#include "ui/app_state.hpp"
#include "ui/liquid.hpp"
#include "ui/particles3d.hpp"
#include "ui/physics.hpp"
#include "ui/sand.hpp"

#include <raymath.h> // dopo raylib.h
#include <rlgl.h>

namespace sapp {

namespace {

// ---------------------------------------------------------------- numeri a caso, ripetibili

struct Rnd {
    uint32_t s;
    explicit Rnd(uint32_t seed) : s(seed * 2654435761u + 1) {}
    float f() {
        s ^= s << 13, s ^= s >> 17, s ^= s << 5;
        return float(s & 0xffffff) / float(0x1000000);
    }
    float r(float a, float b) { return a + (b - a) * f(); }
};

Color mix(Color a, Color b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    return {(unsigned char)(a.r + (b.r - a.r) * t), (unsigned char)(a.g + (b.g - a.g) * t), (unsigned char)(a.b + (b.b - a.b) * t),
            (unsigned char)(a.a + (b.a - a.a) * t)};
}
Color shade(Color c, float k) {
    return {(unsigned char)std::clamp(c.r * k, 0.f, 255.f), (unsigned char)std::clamp(c.g * k, 0.f, 255.f),
            (unsigned char)std::clamp(c.b * k, 0.f, 255.f), c.a};
}

// ---------------------------------------------------------------- la camera e la luce

// Il mondo: x a destra, y in avanti (verso il fondo della stanza), z in alto. La camera è quella del 2d: la stessa
// proiezione, così la scena si inquadra allo stesso modo
struct Cam {
    Vector3 pos{0, 0, 1.65f};
    float yaw = 0, pitch = 0; // radianti; pitch negativo guarda in basso
    float fov = 62;           // verticale, gradi
    Rectangle view{0, 0, 800, 600};
    Vector3 f, r, u;
    float focal = 500, cx = 400, cy = 300;
    void setup() {
        f = {std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
        r = {std::cos(yaw), -std::sin(yaw), 0};
        u = Vector3CrossProduct(r, f);
        focal = view.height / 2 / std::tan(fov * DEG2RAD / 2);
        cx = view.x + view.width / 2, cy = view.y + view.height / 2;
    }
    Vector3 to_cam(Vector3 p) const {
        Vector3 d = Vector3Subtract(p, pos);
        return {Vector3DotProduct(d, r), Vector3DotProduct(d, u), Vector3DotProduct(d, f)};
    }
    Vector2 proj(Vector3 c) const { return {cx + c.x / c.z * focal, cy - c.y / c.z * focal}; }
    bool screen(Vector3 world, Vector2* out, float* depth = nullptr) const {
        Vector3 c = to_cam(world);
        if (c.z < 0.06f) return false;
        *out = proj(c);
        if (depth) *depth = c.z;
        return true;
    }
    float px(float size, float depth) const { return size * focal / std::max(depth, 0.06f); }
    Ray mouse_ray() const {
        Vector2 m = GetMousePosition();
        float x = (m.x - cx) / focal, y = -(m.y - cy) / focal;
        Vector3 d = Vector3Normalize(Vector3Add(Vector3Add(f, Vector3Scale(r, x)), Vector3Scale(u, y)));
        return {pos, d};
    }
};

struct PointLight {
    Vector3 p;
    Vector3 col;
    float power;
};

// La luce del 2d, uguale: serve anche qui per quello che si disegna senza shader (le linee sottili, la polvere)
struct Lights {
    std::vector<PointLight> pts;
    Vector3 ambient{0.3f, 0.27f, 0.32f};
    Vector3 fog{0.03f, 0.025f, 0.03f};
    float fog_k = 0.075f;
    Vector3 cam{0, 0, 0};
    Color lit(Color base, Vector3 p, Vector3 n) const {
        Vector3 c = Vector3Scale(ambient, 0.75f + 0.35f * std::max(n.z, 0.f));
        for (const auto& L : pts) {
            Vector3 d = Vector3Subtract(L.p, p);
            float dist = Vector3Length(d);
            float diff = std::max(Vector3DotProduct(n, Vector3Scale(d, 1 / std::max(dist, 0.01f))), 0.f);
            float att = L.power / (1 + dist * dist * 0.55f);
            c = Vector3Add(c, Vector3Scale(L.col, att * (0.25f + 0.75f * diff)));
        }
        float k = std::exp(-Vector3Distance(p, cam) * fog_k);
        Vector3 b{base.r / 255.f, base.g / 255.f, base.b / 255.f};
        Vector3 o{b.x * c.x * k + fog.x * (1 - k), b.y * c.y * k + fog.y * (1 - k), b.z * c.z * k + fog.z * (1 - k)};
        auto to8 = [](float v) { return (unsigned char)std::clamp(std::pow(v, 0.85f) * 255.f, 0.f, 255.f); };
        return {to8(o.x), to8(o.y), to8(o.z), base.a};
    }
};

// ---------------------------------------------------------------- lo shader: la luce del 2d sulla scheda grafica

// Ogni vertice porta: il colore di base (sRGB, come nel 2d), la normale, il materiale (quanto riflette, lucentezza/100;
// nella fiamma: l'altezza) e il tipo (0 normale, 1 contorno con le normali rovesciate, 2 fiamma) con il lato doppio
const char* kLightGLSL = R"(
uniform vec3 viewPos;
uniform int nLights;
uniform vec3 lightPos[8];
uniform vec3 lightCol[8];
uniform float lightPow[8];
uniform vec3 ambient;
uniform vec3 fogColor;
uniform float fogK;
uniform sampler2D texture0;   // le mappe d'ombra: per ogni torcia sei facce da 512 px, 3 x 2
uniform mat4 lightVP[42];
uniform int lightShadow[8];   // la riga della torcia nella mappa, -1 senza ombre
uniform vec2 atlasTiles;      // le facce nella mappa: 3 x (2 per torcia)
uniform float giOn;           // la luce cotta col path tracing: 1 accesa
uniform float giScale;        // quanto tremano le torce, in media (la luce cotta trema con loro)
uniform float probeOn;        // per gli oggetti senza luce cotta: la luce della stanza dalla sonda, nelle sei direzioni
uniform vec3 probe[6];
uniform int nOcc;             // gli oggetti che si muovono, come sfere: tolgono luce rimbalzata a quello che hanno vicino
uniform vec4 occ[6];
// quanto una sfera copre del cielo di un punto (la formula esatta per una sfera, verso la normale)
float sphereOcc(vec3 p, vec3 n, vec4 s) {
    vec3 r = s.xyz - p;
    float l = length(r);
    return clamp(dot(n, r) * s.w * s.w / (l * l * l), 0.0, 1.0);
}
const float SHADOW_NEAR = 0.05;
const float SHADOW_FAR = 30.0;
// Quanto un punto vede la torcia: 1 in luce, 0 in ombra; i bordi morbidi su 3 x 3 campioni. Il confronto è in metri,
// lungo l'asse della faccia, con il punto spostato un poco lungo la normale (niente macchie sulle facce in luce)
float shadowVis(int li, vec3 p, vec3 n) {
    int slot = lightShadow[li];
    if (slot < 0) return 1.0;
    vec3 d = p - lightPos[li];
    vec3 a = abs(d);
    int face = (a.x >= a.y && a.x >= a.z) ? (d.x > 0.0 ? 0 : 1) : (a.y >= a.z ? (d.y > 0.0 ? 2 : 3) : (d.z > 0.0 ? 4 : 5));
    float dist = length(d);
    vec3 q = p + n * (0.012 + 0.006 * dist);
    vec3 dq = abs(q - lightPos[li]);
    float axis = face < 2 ? dq.x : face < 4 ? dq.y : dq.z;
    vec4 c = lightVP[slot * 6 + face] * vec4(q, 1.0);
    vec2 uv = c.xy / c.w * 0.5 + 0.5;
    vec2 tile = vec2(float(face % 3), float(face / 3 + 2 * slot));
    float texel = 1.0 / 512.0;
    float vis = 0.0;
    for (int x = -1; x <= 1; x++)
        for (int y = -1; y <= 1; y++) {
            vec2 u = clamp(uv + vec2(float(x), float(y)) * texel * 1.25, vec2(texel), vec2(1.0 - texel));
            float stored = textureLod(texture0, (tile + u) / atlasTiles, 0.0).r * 2.0 - 1.0;
            float lin = 2.0 * SHADOW_NEAR * SHADOW_FAR / (SHADOW_FAR + SHADOW_NEAR - stored * (SHADOW_FAR - SHADOW_NEAR));
            vis += axis - 0.02 <= lin ? 1.0 : 0.0;
        }
    return vis / 9.0;
}
// Il riflesso delle luci, a parte (per i metalli e gli smalti): Blinn-Phong con le ombre
vec3 specSum(vec3 p, vec3 n, float shin) {
    vec3 V = normalize(viewPos - p);
    vec3 sp = vec3(0.0);
    for (int i = 0; i < 8; i++) {
        if (i >= nLights) break;
        vec3 d = lightPos[i] - p;
        float dist = length(d);
        vec3 l = d / max(dist, 0.01);
        if (dot(n, l) <= 0.0) continue;
        float att = lightPow[i] / (1.0 + dist * dist * 0.55);
        sp += lightCol[i] * att * pow(max(dot(n, normalize(l + V)), 0.0), shin) * shadowVis(i, p, n);
    }
    return sp;
}
vec3 fixNormal(vec3 n, vec3 p, vec2 kind) {
    if (kind.x > 0.5 && kind.x < 1.5) n = -n;                       // lo scafo del contorno
    if (kind.y > 0.5 && dot(n, viewPos - p) < 0.0) n = -n;           // le facce a due lati: verso chi guarda
    return n;
}
// la luce di un punto, come Lights::lit del 2d; il riflesso delle torce si somma dopo la curva dei colori
// Le bruciature delle esplosioni sulla stanza: nere vicino, con i bordi irregolari (rumore), e un velo di fuliggine più
// largo; più forti sulle facce rivolte all'esplosione. xyz il centro, w il raggio
uniform int nScorch;
uniform vec4 scorch[12];
float hash3(vec3 q) {
    q = fract(q * 0.3183099 + 0.1);
    q *= 17.0;
    return fract(q.x * q.y * q.z * (q.x + q.y + q.z));
}
float vnoise(vec3 x) {
    vec3 i = floor(x), f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(hash3(i), hash3(i + vec3(1, 0, 0)), f.x), mix(hash3(i + vec3(0, 1, 0)), hash3(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(hash3(i + vec3(0, 0, 1)), hash3(i + vec3(1, 0, 1)), f.x), mix(hash3(i + vec3(0, 1, 1)), hash3(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
float scorchAt(vec3 p, vec3 n) {
    float sc = 0.0;
    for (int i = 0; i < 12; i++) {
        if (i >= nScorch) break;
        vec3 d = scorch[i].xyz - p;
        float dist = length(d), r = scorch[i].w;
        if (dist > r * 3.4) continue;
        float facing = 0.5 + 0.5 * max(dot(n, d / max(dist, 1e-3)), 0.0);
        float nz = vnoise(p * 5.0) * 0.6 + vnoise(p * 19.0) * 0.4;
        float core = 1.0 - smoothstep(r * 0.15, r, dist + (nz - 0.5) * r * 0.6);
        float soot = (1.0 - smoothstep(r * 0.4, r * 3.4, dist)) * 0.5;
        sc = max(sc, max(core * 0.96, soot) * facing);
    }
    return sc;
}
vec3 litColor(vec3 base, vec3 p, vec3 n, vec2 mat, vec4 gi) {
    if (gi.w >= 0.0 && nScorch > 0) base *= 1.0 - scorchAt(p, n); // solo la stanza si brucia
    // con la luce cotta: il rimbalzo vero delle torce prende il posto di quello finto (il quarto di luce che arrivava
    // ovunque), e l'ambiente cala negli angoli e nelle fessure, dove il punto vede poco della stanza
    bool baked = giOn > 0.5 && gi.w >= 0.0;
    bool probed = giOn > 0.5 && gi.w < 0.0 && probeOn > 0.5;
    float fake = (baked || probed) ? 0.0 : 0.25;
    vec3 c = ambient * (0.75 + 0.35 * max(n.z, 0.0));
    // il rimbalzo, più forte del vero (le pietre scure ne rimanderebbero poco); l'ambiente cala dove il punto vede poco
    if (baked) {
        float vis = 1.0;
        for (int i = 0; i < 6; i++) {
            if (i >= nOcc) break;
            vis *= 1.0 - sphereOcc(p, n, occ[i]);
        }
        c = (c * 0.6 * (0.12 + 0.88 * gi.w * gi.w) + gi.rgb * giScale * 4.0) * vis;
    }
    if (probed) {
        vec3 n2 = n * n;
        vec3 g = n2.x * (n.x > 0.0 ? probe[0] : probe[1]) + n2.y * (n.y > 0.0 ? probe[2] : probe[3]) + n2.z * (n.z > 0.0 ? probe[4] : probe[5]);
        c = c * 0.6 + g * giScale * 4.0;
    }
    vec3 V = normalize(viewPos - p);
    vec3 spec = vec3(0.0);
    for (int i = 0; i < 8; i++) {
        if (i >= nLights) break;
        vec3 d = lightPos[i] - p;
        float dist = length(d);
        vec3 l = d / max(dist, 0.01);
        float nl = dot(n, l);
        float att = lightPow[i] / (1.0 + dist * dist * 0.55);
        float vis = (nl > -0.2) ? shadowVis(i, p, n) : 0.0;
        // nel 2d un quarto della luce di una torcia arrivava ovunque: in ombra ne resta un po', come la luce che rimbalza
        c += lightCol[i] * att * (fake * (0.35 + 0.65 * vis) + 0.75 * max(nl, 0.0) * vis);
        if (mat.x > 0.0 && nl > 0.0) spec += lightCol[i] * pow(max(dot(n, normalize(l + V)), 0.0), mat.y * 100.0) * mat.x * att * vis;
    }
    float k = exp(-length(p - viewPos) * fogK);
    vec3 o = base * c * k + fogColor * (1.0 - k);
    return pow(max(o, vec3(0.0)), vec3(0.85)) + spec * k;
}
)";

const char* kVertexHead = R"(#version 330
in vec3 vertexPosition;
in vec3 vertexNormal;
in vec4 vertexColor;
in vec2 vertexTexCoord;
in vec2 vertexTexCoord2;
in vec4 vertexTangent;
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
uniform vec4 colDiffuse; // il colore di un oggetto disegnato più volte (i frammenti)
uniform int perPixel;
uniform float uTime;     // i secondi: il fuoco si muove
out vec3 fPos;
out vec3 fN;
out vec4 fCol;
out vec2 fMat;
out vec2 fKind;
out vec3 fLit;
out vec3 fObj; // la posizione nel modello: i disegni dei materiali (trama, venature) restano attaccati all'oggetto
out vec4 fGI;
)";
const char* kVertexMain = R"(
void main() {
    vec3 vp = vertexPosition;
    if (vertexTexCoord2.x > 1.5 && vertexTexCoord2.x < 2.5) { // il fuoco: trema, di più in cima
        float h = vertexTexCoord.y, sd = vertexTexCoord2.y * 3.0;
        vp.x += (sin(uTime * 9.0 + vp.z * 24.0 + sd) + 0.5 * sin(uTime * 15.3 + sd)) * 0.03 * h * h;
        vp.y += cos(uTime * 7.1 + vp.z * 19.0 + sd) * 0.02 * h * h;
        vp.z *= 1.0 + 0.05 * sin(uTime * 12.0 + sd) * h;
    }
    fPos = vec3(matModel * vec4(vp, 1.0));
    fN = normalize(vec3(matNormal * vec4(vertexNormal, 0.0)));
    fCol = vertexColor * colDiffuse;
    fMat = vertexTexCoord;
    fKind = vertexTexCoord2;
    fGI = vertexTangent;
    fObj = vp;
    fLit = vec3(0.0);
    if (perPixel == 0 && (fKind.x < 1.5 || fKind.x > 3.5)) fLit = litColor(fCol.rgb, fPos, fixNormal(fN, fPos, fKind), fMat, fGI);
    gl_Position = mvp * vec4(vp, 1.0);
}
)";
const char* kFragmentHead = R"(#version 330
in vec3 fPos;
in vec3 fN;
in vec4 fCol;
in vec2 fMat;
in vec2 fKind;
in vec3 fLit;
in vec3 fObj;
in vec4 fGI;
uniform int perPixel;
uniform float hudMode;   // nella HUD: i colori dell'icona, piatti, scuri solo sul bordo, e il riflesso di una luce fissa
uniform vec3 hudLight;
// il liquido: 1 tagliato sopra la sua superficie (il piano, nel riferimento del recipiente); 2 la superficie, tagliata
// fuori dal recipiente (il raggio dell'interno a 32 altezze, dal fondo alla cima, intorno all'asse)
uniform int liqMode;
uniform vec4 liqPlane;
uniform float liqProf[32];
uniform vec2 liqZ;
uniform vec2 liqAxis;
out vec4 finalColor;
)";
const char* kFragmentMain = R"(
void main() {
    if (liqMode == 1 && dot(fObj, liqPlane.xyz) > liqPlane.w) discard;
    if (liqMode == 2) {
        float t = (fObj.z - liqZ.x) / (liqZ.y - liqZ.x);
        if (t < 0.0 || t > 1.0) discard;
        float ft = t * 31.0;
        int i = min(int(floor(ft)), 30);
        if (length(fObj.xy - liqAxis) > mix(liqProf[i], liqProf[i + 1], ft - float(i))) discard;
    }
    vec3 n = normalize(fN);
    vec3 col;
    float alpha = fCol.a;
    if (fKind.x > 8.5) {
        // il vetro: trasparente di fronte, più pieno di taglio (Fresnel), coi riflessi netti delle luci; disegnato dopo
        // tutto il resto, mescolato sopra
        vec3 nn = fixNormal(n, fPos, fKind);
        vec3 V = normalize(viewPos - fPos);
        float k = exp(-length(fPos - viewPos) * fogK * 0.6);
        float fres = pow(1.0 - abs(dot(nn, V)), 3.0);
        vec3 lit = perPixel == 1 ? litColor(fCol.rgb, fPos, nn, fMat, fGI) : fLit;
        vec3 spec = specSum(fPos, nn, 90.0) * 1.6 * k;
        col = lit * 0.6 + spec + fCol.rgb * fres * 0.35 * k;
        alpha = clamp(fCol.a + fres * 0.55 + dot(spec, vec3(0.33)), 0.0, 0.95);
    } else if (fKind.x > 3.5) {
        // i materiali speciali dei modelli: 4 metallo (oro, ferro, acciaio), 5 tela, 6 legno, 7 smalto, 8 fluorescente
        vec3 nn = fixNormal(n, fPos, fKind);
        vec3 V = normalize(viewPos - fPos);
        float k = exp(-length(fPos - viewPos) * fogK * 0.6);
        vec3 base = fCol.rgb;
        if (fKind.x > 4.5 && fKind.x < 5.5) { // la tela: più chiara e opaca, la trama fine del tessuto
            // il colore della juta, più chiaro e meno rosso del legno; la trama sparisce quando è più fine dei pixel
            float f = 180.0;
            float fade = clamp(1.0 - max(fwidth(fObj.x * f), fwidth(fObj.z * f)) * 0.8, 0.0, 1.0);
            float w = (sin(fObj.x * f) * sin(fObj.z * f)) * fade;
            base = mix(base, vec3(0.56, 0.44, 0.29), 0.6) * (0.95 + 0.07 * w);
        } else if (fKind.x > 5.5 && fKind.x < 6.5) { // il legno: le venature lungo le assi, scure e chiare
            float g = sin(fObj.z * 150.0 + 5.0 * sin(fObj.x * 9.0 + fObj.y * 13.0) + 2.0 * sin(fObj.x * 31.0));
            float ring = smoothstep(0.55, 1.0, g);
            base *= 0.9 + 0.12 * g - 0.18 * ring;
        }
        vec3 lit = perPixel == 1 ? litColor(base, fPos, nn, fMat, fGI) : fLit;
        if (fKind.x < 4.5) { // il metallo: il suo colore pieno, il volume delle torce, il riflesso tinto del metallo
            vec3 tint = base / max(max(base.r, base.g), max(base.b, 0.01));
            col = base * (0.55 * k + 0.08) + lit * mix(vec3(1.0), tint, 0.5) * 0.95 + specSum(fPos, nn, 40.0) * tint * 1.6 * k;
        } else if (fKind.x < 5.5) { // la tela: opaca, con una lucentezza morbida di taglio
            col = lit * 0.95 + base * pow(1.0 - max(dot(nn, V), 0.0), 3.0) * 0.35 * k;
        } else if (fKind.x < 6.5) {
            col = lit;
        } else if (fKind.x < 7.5) { // lo smalto: colore saturo e riflessi bianchi netti
            col = base * (0.4 * k + 0.06) + lit * 0.7 + specSum(fPos, nn, 70.0) * 1.4 * k + vec3(pow(1.0 - max(dot(nn, V), 0.0), 4.0) * 0.12 * k);
        } else { // fluorescente: si illumina da sé
            col = lit * 0.6 + base * (0.55 + 0.08 * sin(fObj.z * 40.0 + fObj.x * 10.0)) + specSum(fPos, nn, 50.0) * 0.6 * k;
        }
    } else if (fKind.x > 2.5) {
        col = fCol.rgb; // senza luce
    } else if (fKind.x > 1.5) {
        // la fiamma: fasce nette dal centro (verso chi guarda) al bordo e dal basso in alto, come un disegno
        float v = (1.0 - abs(dot(n, normalize(viewPos - fPos)))) + 0.55 * fMat.y;
        if (fKind.y > 0.5) // il fuoco viola della fiamma eterna: il cuore bianco, il lilla, il viola, il bordo scuro
            col = v < 0.2 ? vec3(1.0, 0.97, 1.0) : v < 0.42 ? vec3(0.78, 0.66, 1.0) : v < 0.88 ? vec3(0.55, 0.41, 0.98) : vec3(0.33, 0.2, 0.74);
        else
            col = v < 0.2 ? vec3(1.0, 0.965, 0.824) : v < 0.42 ? vec3(0.957, 0.753, 0.251) : v < 0.88 ? vec3(0.925, 0.549, 0.196) : vec3(0.808, 0.353, 0.141);
        col *= 0.4 + 0.6 * exp(-length(fPos - viewPos) * fogK);
    } else if (perPixel == 1) {
        col = litColor(fCol.rgb, fPos, fixNormal(n, fPos, fKind), fMat, fGI);
    } else {
        col = fLit;
    }
    // come nell'icona: i colori piatti, scuri solo sul bordo, il riflesso grigio di una luce fissa; hudMode li mescola
    // con la luce della stanza (1 nella casella, poi via via la stanza mentre la bomba ne esce)
    if (hudMode > 0.0 && (fKind.x < 1.5 || fKind.x > 3.5)) {
        vec3 V = normalize(viewPos - fPos);
        float facing = 1.0 - abs(dot(n, V));
        vec3 hud = fCol.rgb * (fKind.x > 0.5 ? 1.0 : mix(1.0, 0.55, smoothstep(0.85, 1.0, facing)));
        if (fMat.x > 0.0) hud += vec3(pow(max(dot(n, normalize(hudLight + V)), 0.0), fMat.y * 40.0) * fMat.x * 0.55);
        col = mix(col, hud, hudMode);
        if (fKind.x > 8.5) alpha = mix(alpha, fCol.a + 0.6 * facing * facing, hudMode); // il vetro nella casella: chiaro sul bordo
    }
    finalColor = vec4(col, alpha);
}
)";

// Le mappe d'ombra: per ogni torcia la scena vista dalla torcia nelle sei direzioni (90 gradi ciascuna), solo la profondità
// (il contorno dei modelli, lo scafo appena più grande dell'oggetto, non fa ombra: coprirebbe l'oggetto stesso)
const char* kDepthVS = R"(#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord2;
uniform mat4 mvp;
out float kind;
void main() { kind = vertexTexCoord2.x; gl_Position = mvp * vec4(vertexPosition, 1.0); }
)";
const char* kDepthFS = R"(#version 330
in float kind;
out vec4 finalColor;
void main() { if ((kind > 0.5 && kind < 1.5) || kind > 8.5) discard; finalColor = vec4(1.0); }
)";

struct Shadows {
    static constexpr int S = 512, MAXL = 7;
    unsigned fbo = 0, depth = 0;
    Shader sh{};
    Material mat{};
    bool ready = false, ok = false;
    std::array<Matrix, MAXL * 6> vp{};
    void init() {
        if (ready) return;
        ready = true;
        fbo = rlLoadFramebuffer();
        depth = rlLoadTextureDepth(3 * S, 2 * S * MAXL, false);
        rlFramebufferAttach(fbo, depth, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
        ok = rlFramebufferComplete(fbo);
        sh = LoadShaderFromMemory(kDepthVS, kDepthFS);
        mat = LoadMaterialDefault();
        mat.shader = sh;
    }
    Texture2D texture() const { return {depth, 3 * S, 2 * S * MAXL, 1, 19}; }
    // lights: le posizioni delle torce con l'ombra (al più MAXL); draw: la scena con il materiale dato
    void render(const std::vector<Vector3>& lights, const std::function<void(const Material&)>& draw) {
        init();
        if (!ok) return;
        rlDrawRenderBatchActive();
        rlEnableFramebuffer(fbo);
        rlViewport(0, 0, 3 * S, 2 * S * MAXL);
        rlClearScreenBuffers();
        rlEnableDepthTest();
        rlDisableBackfaceCulling();
        rlMatrixMode(RL_PROJECTION);
        rlPushMatrix();
        static const Vector3 dirs[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        Matrix proj = MatrixPerspective(PI / 2, 1, 0.05, 30.0);
        for (size_t i = 0; i < lights.size() && i < size_t(MAXL); ++i)
            for (int f = 0; f < 6; ++f) {
                Vector3 up = f < 4 ? Vector3{0, 0, 1} : Vector3{0, 1, 0};
                Matrix view = MatrixLookAt(lights[i], Vector3Add(lights[i], dirs[f]), up);
                vp[i * 6 + size_t(f)] = MatrixMultiply(view, proj);
                rlViewport((f % 3) * S, (f / 3 + 2 * int(i)) * S, S, S);
                rlMatrixMode(RL_PROJECTION);
                rlLoadIdentity();
                rlMultMatrixf(MatrixToFloat(proj));
                rlMatrixMode(RL_MODELVIEW);
                rlLoadIdentity();
                rlMultMatrixf(MatrixToFloat(view));
                draw(mat);
            }
        rlDrawRenderBatchActive();
        rlMatrixMode(RL_PROJECTION);
        rlPopMatrix();
        rlMatrixMode(RL_MODELVIEW);
        rlLoadIdentity();
        rlDisableFramebuffer();
        rlEnableBackfaceCulling();
        rlDisableDepthTest();
        rlViewport(0, 0, GetRenderWidth(), GetRenderHeight());
    }
};

Shadows& shadows() {
    static Shadows s;
    s.init();
    return s;
}

struct Renderer {
    Shader sh{};
    Material mat{};
    int loc_view = -1, loc_n = -1, loc_pos = -1, loc_col = -1, loc_pow = -1, loc_amb = -1, loc_fog = -1, loc_fogk = -1, loc_pp = -1;
    int loc_shadow = -1, loc_tiles = -1, loc_gi = -1, loc_gis = -1, loc_probe_on = -1, loc_probe = -1, loc_nocc = -1, loc_occ = -1, loc_hud = -1,
        loc_hudl = -1;
    std::array<int, 42> loc_vp{};
    int loc_nscorch = -1, loc_scorch = -1;
    int loc_time = -1, loc_liq_mode = -1, loc_liq_plane = -1, loc_liq_prof = -1, loc_liq_z = -1, loc_liq_axis = -1;
    bool ready = false;
    void init() {
        if (ready) return;
        std::string vs = std::string(kVertexHead) + kLightGLSL + kVertexMain;
        std::string fs = std::string(kFragmentHead) + kLightGLSL + kFragmentMain;
        sh = LoadShaderFromMemory(vs.c_str(), fs.c_str());
        sh.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(sh, "matModel");
        sh.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(sh, "matNormal");
        loc_view = GetShaderLocation(sh, "viewPos");
        loc_n = GetShaderLocation(sh, "nLights");
        loc_pos = GetShaderLocation(sh, "lightPos");
        loc_col = GetShaderLocation(sh, "lightCol");
        loc_pow = GetShaderLocation(sh, "lightPow");
        loc_amb = GetShaderLocation(sh, "ambient");
        loc_fog = GetShaderLocation(sh, "fogColor");
        loc_fogk = GetShaderLocation(sh, "fogK");
        loc_pp = GetShaderLocation(sh, "perPixel");
        loc_shadow = GetShaderLocation(sh, "lightShadow");
        loc_tiles = GetShaderLocation(sh, "atlasTiles");
        loc_gi = GetShaderLocation(sh, "giOn");
        loc_gis = GetShaderLocation(sh, "giScale");
        loc_probe_on = GetShaderLocation(sh, "probeOn");
        loc_probe = GetShaderLocation(sh, "probe");
        loc_nocc = GetShaderLocation(sh, "nOcc");
        loc_occ = GetShaderLocation(sh, "occ");
        loc_hud = GetShaderLocation(sh, "hudMode");
        loc_hudl = GetShaderLocation(sh, "hudLight");
        for (int k = 0; k < 42; ++k) loc_vp[size_t(k)] = GetShaderLocation(sh, TextFormat("lightVP[%i]", k));
        loc_nscorch = GetShaderLocation(sh, "nScorch");
        loc_scorch = GetShaderLocation(sh, "scorch");
        loc_time = GetShaderLocation(sh, "uTime");
        loc_liq_mode = GetShaderLocation(sh, "liqMode");
        loc_liq_plane = GetShaderLocation(sh, "liqPlane");
        loc_liq_prof = GetShaderLocation(sh, "liqProf");
        loc_liq_z = GetShaderLocation(sh, "liqZ");
        loc_liq_axis = GetShaderLocation(sh, "liqAxis");
        mat = LoadMaterialDefault();
        mat.shader = sh;
        ready = true;
    }
    // shadow: per ogni luce la sua riga nelle mappe d'ombra, -1 senza
    void set_lights(const Lights& L, Vector3 cam, bool per_pixel, const std::array<int, 8>& shadow, const Shadows& S) {
        std::array<int, 8> sl = shadow;
        if (!S.ok) sl.fill(-1);
        SetShaderValueV(sh, loc_shadow, sl.data(), SHADER_UNIFORM_INT, 8);
        Vector2 tiles{3, float(2 * Shadows::MAXL)};
        SetShaderValue(sh, loc_tiles, &tiles, SHADER_UNIFORM_VEC2);
        for (int k = 0; k < 42; ++k) SetShaderValueMatrix(sh, loc_vp[size_t(k)], S.vp[size_t(k)]);
        mat.maps[MATERIAL_MAP_DIFFUSE].texture = S.texture();
        int n = std::min(int(L.pts.size()), 8);
        std::array<Vector3, 8> p{}, c{};
        std::array<float, 8> w{};
        for (int i = 0; i < n; ++i) p[size_t(i)] = L.pts[size_t(i)].p, c[size_t(i)] = L.pts[size_t(i)].col, w[size_t(i)] = L.pts[size_t(i)].power;
        int pp = per_pixel ? 1 : 0;
        SetShaderValue(sh, loc_view, &cam, SHADER_UNIFORM_VEC3);
        SetShaderValue(sh, loc_n, &n, SHADER_UNIFORM_INT);
        SetShaderValueV(sh, loc_pos, p.data(), SHADER_UNIFORM_VEC3, 8);
        SetShaderValueV(sh, loc_col, c.data(), SHADER_UNIFORM_VEC3, 8);
        SetShaderValueV(sh, loc_pow, w.data(), SHADER_UNIFORM_FLOAT, 8);
        SetShaderValue(sh, loc_amb, &L.ambient, SHADER_UNIFORM_VEC3);
        SetShaderValue(sh, loc_fog, &L.fog, SHADER_UNIFORM_VEC3);
        SetShaderValue(sh, loc_fogk, &L.fog_k, SHADER_UNIFORM_FLOAT);
        SetShaderValue(sh, loc_pp, &pp, SHADER_UNIFORM_INT);
    }
    void set_time(float t) { SetShaderValue(sh, loc_time, &t, SHADER_UNIFORM_FLOAT); }
    // il liquido del prossimo oggetto (mode 0: niente): il piano della superficie e il profilo, nel riferimento del recipiente
    void set_liquid(int mode, Vector4 plane = {}, const std::array<float, 32>* prof = nullptr, Vector2 z = {}, Vector2 axis = {}) {
        SetShaderValue(sh, loc_liq_mode, &mode, SHADER_UNIFORM_INT);
        if (mode == 0) return;
        SetShaderValue(sh, loc_liq_plane, &plane, SHADER_UNIFORM_VEC4);
        if (prof) SetShaderValueV(sh, loc_liq_prof, prof->data(), SHADER_UNIFORM_FLOAT, 32);
        SetShaderValue(sh, loc_liq_z, &z, SHADER_UNIFORM_VEC2);
        SetShaderValue(sh, loc_liq_axis, &axis, SHADER_UNIFORM_VEC2);
    }
    void set_scorch(const std::vector<Vector4>& marks) {
        int n = std::min(int(marks.size()), 12);
        std::array<Vector4, 12> a{};
        for (int i = 0; i < n; ++i) a[size_t(i)] = marks[marks.size() - size_t(n) + size_t(i)];
        SetShaderValue(sh, loc_nscorch, &n, SHADER_UNIFORM_INT);
        SetShaderValueV(sh, loc_scorch, a.data(), SHADER_UNIFORM_VEC4, 12);
    }
    void set_gi(bool on, float scale) {
        float o = on ? 1.f : 0.f;
        SetShaderValue(sh, loc_gi, &o, SHADER_UNIFORM_FLOAT);
        SetShaderValue(sh, loc_gis, &scale, SHADER_UNIFORM_FLOAT);
        set_probe(nullptr);
    }
    void set_occluders(const std::vector<Vector4>& o) {
        int n = std::min(int(o.size()), 6);
        std::array<Vector4, 6> a{};
        for (int i = 0; i < n; ++i) a[size_t(i)] = o[size_t(i)];
        SetShaderValue(sh, loc_nocc, &n, SHADER_UNIFORM_INT);
        SetShaderValueV(sh, loc_occ, a.data(), SHADER_UNIFORM_VEC4, 6);
    }
    void set_hud(float o) { // 0 la luce della stanza, 1 quella dell'icona
        Vector3 l = Vector3Normalize({-0.63f, -0.46f, 0.63f}); // in alto a sinistra, davanti
        SetShaderValue(sh, loc_hud, &o, SHADER_UNIFORM_FLOAT);
        SetShaderValue(sh, loc_hudl, &l, SHADER_UNIFORM_VEC3);
    }
    // la sonda per il prossimo oggetto disegnato (nullptr: niente)
    void set_probe(const std::array<Vector3, 6>* p) {
        float o = p ? 1.f : 0.f;
        SetShaderValue(sh, loc_probe_on, &o, SHADER_UNIFORM_FLOAT);
        if (p) SetShaderValueV(sh, loc_probe, p->data(), SHADER_UNIFORM_VEC3, 6);
    }
};

Renderer& renderer() {
    static Renderer r;
    r.init();
    return r;
}

// ---------------------------------------------------------------- il costruttore della geometria

// I triangoli di una mesh, finché si costruisce
struct MeshData {
    std::vector<float> pos, nrm, uv, uv2, tan; // tan: la luce cotta (rgb) e quanto cielo vede il punto (a); a = -1: niente
    std::vector<unsigned char> col;
    void vert(Vector3 p, Vector3 n, Color c, Vector2 mat, Vector2 kind) {
        tan.insert(tan.end(), {0, 0, 0, -1});
        pos.insert(pos.end(), {p.x, p.y, p.z});
        nrm.insert(nrm.end(), {n.x, n.y, n.z});
        col.insert(col.end(), {c.r, c.g, c.b, c.a});
        uv.insert(uv.end(), {mat.x, mat.y});
        uv2.insert(uv2.end(), {kind.x, kind.y});
    }
    int count() const { return int(pos.size() / 3); }
    // In una mesh di raylib, sulla scheda grafica
    Mesh upload() const {
        Mesh m{};
        m.vertexCount = count();
        m.triangleCount = m.vertexCount / 3;
        auto copy = [](const auto& v) {
            using T = typename std::decay_t<decltype(v)>::value_type;
            T* p = (T*)MemAlloc((unsigned)(v.size() * sizeof(T)));
            std::copy(v.begin(), v.end(), p);
            return p;
        };
        m.vertices = copy(pos);
        m.normals = copy(nrm);
        m.colors = copy(col);
        m.texcoords = copy(uv);
        m.texcoords2 = copy(uv2);
        m.tangents = copy(tan);
        UploadMesh(&m, false);
        return m;
    }
};

// Una linea sottile (crepe, venature, ragnatele, muschio): un nastro rivolto a chi guarda, rifatto a ogni immagine, largo
// almeno un pixel come nel 2d
struct Ribbon {
    Vector3 a, b;
    float w;
    Color c;
};

// La stessa interfaccia del disegnatore del 2d (poly, quad, obox, box, cylinder, sphere, line), che però accumula
// triangoli nel mondo invece di proiettarli
struct Builder {
    MeshData solid;   // facce a un lato, con le facce girate scartate dalla scheda grafica
    MeshData sided;   // facce a due lati
    std::vector<Ribbon> ribbons;
    Vector2 mat{0, 0}; // il materiale corrente: quanto riflette, lucentezza/100
    bool unlit = false; // colori pieni, senza luce (come le monete disegnate del 2d)
    std::vector<std::pair<Vector3, Vector3>> colliders; // per la fisica: scatole ferme (centro, mezze misure)
    struct Spawn {
        int kind; // 0 moneta, 1 osso, 2 teschio
        Vector3 p;
        float ang;
    };
    std::vector<Spawn> spawns; // gli oggetti che si muovono, da mettere nel mondo fisico

    void poly(std::initializer_list<Vector3> pts, Vector3 n, Color base, float bias = 0, bool two_sided = false) {
        poly_n(pts.begin(), int(pts.size()), n, base, two_sided);
        (void)bias;
    }
    float max_edge = 0; // > 0: i quadrilateri si dividono in pezzi con i lati al più di tanto
    void poly_n(const Vector3* p, int count, Vector3 n, Color base, bool two_sided = false) {
        if (count < 3) return;
        if (count == 4 && max_edge > 0) {
            int nu = std::max(1, int(std::ceil(Vector3Distance(p[0], p[1]) / max_edge)));
            int nv = std::max(1, int(std::ceil(Vector3Distance(p[0], p[3]) / max_edge)));
            if (nu > 1 || nv > 1) {
                auto at = [&](int i, int j) {
                    float u = float(i) / float(nu), v = float(j) / float(nv);
                    return Vector3Lerp(Vector3Lerp(p[0], p[1], u), Vector3Lerp(p[3], p[2], u), v);
                };
                float keep = max_edge;
                max_edge = 0;
                for (int j = 0; j < nv; ++j)
                    for (int i = 0; i < nu; ++i) {
                        Vector3 q[4] = {at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)};
                        poly_n(q, 4, n, base, two_sided);
                    }
                max_edge = keep;
                return;
            }
        }
        n = Vector3Normalize(n);
        // il verso dei triangoli segue la normale: la scheda grafica scarta quelli girati
        Vector3 cr = Vector3CrossProduct(Vector3Subtract(p[1], p[0]), Vector3Subtract(p[2], p[0]));
        bool flip = Vector3DotProduct(cr, n) < 0;
        MeshData& m = two_sided ? sided : solid;
        Vector2 kind{unlit ? 3.f : 0.f, two_sided ? 1.f : 0.f};
        for (int i = 1; i + 1 < count; ++i) {
            int a = 0, b = flip ? i + 1 : i, c = flip ? i : i + 1;
            m.vert(p[a], n, base, mat, kind), m.vert(p[b], n, base, mat, kind), m.vert(p[c], n, base, mat, kind);
        }
    }
    void quad(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color base, float bias = 0, bool two_sided = false) {
        Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(d, a)));
        poly({a, b, c, d}, n, base, bias, two_sided);
    }
    void obox(Vector3 c, Vector3 ex, Vector3 ey, Vector3 ez, Color base, float bias = 0, float top_light = 1.12f) {
        auto P = [&](float sx, float sy, float sz) {
            return Vector3Add(c, Vector3Add(Vector3Scale(ex, sx), Vector3Add(Vector3Scale(ey, sy), Vector3Scale(ez, sz))));
        };
        Vector3 nx = Vector3Normalize(ex), ny = Vector3Normalize(ey), nz = Vector3Normalize(ez);
        poly({P(1, -1, -1), P(1, 1, -1), P(1, 1, 1), P(1, -1, 1)}, nx, base, bias);
        poly({P(-1, 1, -1), P(-1, -1, -1), P(-1, -1, 1), P(-1, 1, 1)}, Vector3Negate(nx), base, bias);
        poly({P(1, 1, -1), P(-1, 1, -1), P(-1, 1, 1), P(1, 1, 1)}, ny, base, bias);
        poly({P(-1, -1, -1), P(1, -1, -1), P(1, -1, 1), P(-1, -1, 1)}, Vector3Negate(ny), base, bias);
        poly({P(-1, -1, 1), P(1, -1, 1), P(1, 1, 1), P(-1, 1, 1)}, nz, shade(base, top_light), bias);
        poly({P(-1, 1, -1), P(1, 1, -1), P(1, -1, -1), P(-1, -1, -1)}, Vector3Negate(nz), base, bias);
    }
    void box(Vector3 c, Vector3 size, Color base, float bias = 0) {
        obox(c, {size.x / 2, 0, 0}, {0, size.y / 2, 0}, {0, 0, size.z / 2}, base, bias);
        colliders.push_back({c, Vector3Scale(size, 0.5f)});
    }
    // Un cilindro verticale (base a z0), con il coperchio
    void cylinder(Vector3 base, float rad, float h, Color col, int seg = 18, float bias = 0, float r_top = -1) {
        if (r_top < 0) r_top = rad;
        for (int i = 0; i < seg; ++i) {
            float a0 = 2 * PI * float(i) / float(seg), a1 = 2 * PI * float(i + 1) / float(seg), am = (a0 + a1) / 2;
            Vector3 n{std::cos(am), std::sin(am), (rad - r_top) / std::max(h, 0.01f)};
            poly({{base.x + std::cos(a0) * rad, base.y + std::sin(a0) * rad, base.z}, {base.x + std::cos(a1) * rad, base.y + std::sin(a1) * rad, base.z},
                  {base.x + std::cos(a1) * r_top, base.y + std::sin(a1) * r_top, base.z + h}, {base.x + std::cos(a0) * r_top, base.y + std::sin(a0) * r_top, base.z + h}},
                 Vector3Normalize(n), col, bias);
        }
        if (r_top > 0.001f)
            for (int i = 0; i < seg; i += 2) {
                float a0 = 2 * PI * float(i) / float(seg), a1 = 2 * PI * float(i + 1) / float(seg), a2 = 2 * PI * float(i + 2) / float(seg);
                poly({{base.x, base.y, base.z + h}, {base.x + std::cos(a0) * r_top, base.y + std::sin(a0) * r_top, base.z + h},
                      {base.x + std::cos(a1) * r_top, base.y + std::sin(a1) * r_top, base.z + h}, {base.x + std::cos(a2) * r_top, base.y + std::sin(a2) * r_top, base.z + h}},
                     {0, 0, 1}, shade(col, 1.1f), bias);
            }
    }
    // Una sfera vera (nel 2d era un cerchio sfumato): le normali lisce, e il riflesso delle torce se lucida
    void sphere(Vector3 c, float rad, Color base, float gloss = 0.4f, float bias = 0) {
        (void)bias;
        Vector2 keep = mat;
        mat = {gloss * 0.6f, 0.3f};
        const int A = 14, B = 9;
        auto pt = [&](int i, int j) {
            float th = 2 * PI * float(i) / A, ph = PI * float(j) / B - PI / 2;
            return Vector3{std::cos(ph) * std::cos(th), std::cos(ph) * std::sin(th), std::sin(ph)};
        };
        for (int j = 0; j < B; ++j)
            for (int i = 0; i < A; ++i) {
                Vector3 n[4] = {pt(i, j), pt(i + 1, j), pt(i + 1, j + 1), pt(i, j + 1)};
                int order[2][3] = {{0, 1, 2}, {0, 2, 3}};
                for (auto& o : order)
                    for (int k : o) solid.vert(Vector3Add(c, Vector3Scale(n[k], rad)), n[k], base, mat, {0, 0});
            }
        mat = keep;
    }
    // Un tubo dritto tra due punti, di sei lati (i manici, le ossa)
    void tube(Vector3 a, Vector3 b, float rad, Color col, int seg = 6) {
        Vector3 ax = Vector3Normalize(Vector3Subtract(b, a));
        Vector3 ref = std::fabs(ax.z) < 0.9f ? Vector3{0, 0, 1} : Vector3{1, 0, 0};
        Vector3 e1 = Vector3Normalize(Vector3CrossProduct(ax, ref)), e2 = Vector3CrossProduct(ax, e1);
        for (int i = 0; i < seg; ++i) {
            float t0 = 2 * PI * float(i) / float(seg), t1 = 2 * PI * float(i + 1) / float(seg);
            Vector3 o0 = Vector3Add(Vector3Scale(e1, std::cos(t0)), Vector3Scale(e2, std::sin(t0)));
            Vector3 o1 = Vector3Add(Vector3Scale(e1, std::cos(t1)), Vector3Scale(e2, std::sin(t1)));
            Vector3 q[4] = {Vector3Add(a, Vector3Scale(o0, rad)), Vector3Add(a, Vector3Scale(o1, rad)), Vector3Add(b, Vector3Scale(o1, rad)),
                            Vector3Add(b, Vector3Scale(o0, rad))};
            Vector3 nn[4] = {o0, o1, o1, o0};
            int order[2][3] = {{0, 1, 2}, {0, 2, 3}};
            for (auto& o : order) {
                Vector3 cr = Vector3CrossProduct(Vector3Subtract(q[o[1]], q[o[0]]), Vector3Subtract(q[o[2]], q[o[0]]));
                bool flip = Vector3DotProduct(cr, Vector3Add(o0, o1)) < 0;
                int idx[3] = {o[0], flip ? o[2] : o[1], flip ? o[1] : o[2]};
                for (int k : idx) solid.vert(q[k], nn[k], col, mat, {0, 0});
            }
        }
    }
    // Una linea del 2d: spessa (manici, ossa) diventa un tubo, sottile un nastro rifatto a ogni immagine
    void line(Vector3 a, Vector3 b, float w, Color col, float bias = 0) {
        (void)bias;
        if (w >= 0.045f) tube(a, b, w / 2, col);
        else ribbons.push_back({a, b, w, col});
    }
    // Un anello nel piano di due assi (l'anello della porta, le maglie delle catene)
    void ring(Vector3 c, Vector3 ex, Vector3 ez, float ra, float rb, float tube_r, Color col, int seg = 20) {
        for (int i = 0; i < seg; ++i) {
            float t0 = 2 * PI * float(i) / float(seg), t1 = 2 * PI * float(i + 1) / float(seg);
            Vector3 p0 = Vector3Add(c, Vector3Add(Vector3Scale(ex, std::cos(t0) * ra), Vector3Scale(ez, std::sin(t0) * rb)));
            Vector3 p1 = Vector3Add(c, Vector3Add(Vector3Scale(ex, std::cos(t1) * ra), Vector3Scale(ez, std::sin(t1) * rb)));
            tube(p0, p1, tube_r, col, 5);
        }
    }
};

// ---------------------------------------------------------------- la cripta: gli stessi numeri del 2d

constexpr float RW = 10, RD = 13, RH = 4.4f; // larghezza, profondità, altezza; la porta d'ingresso a y = 0
constexpr float DOOR_W = 1.9f, DOOR_H = 2.7f;

const Color kStoneA{108, 100, 104, 255}, kStoneB{80, 74, 80, 255}, kMortar{26, 22, 24, 255};
const Color kWoodA{118, 74, 40, 255}, kWoodB{86, 52, 28, 255}, kIron{62, 62, 70, 255};

// Un muro di mattoni in un rettangolo verticale: origine o, direzione lungo il muro e altezza; la normale verso la stanza.
// hole: un buco per la porta (in coordinate lungo il muro)
void brick_wall(Builder& P, Vector3 o, Vector3 along, float length, float height, Vector3 n, uint32_t seed, float hole_a = -1, float hole_b = -1,
                float hole_h = 0) {
    Rnd R(seed);
    Vector3 up{0, 0, 1};
    {
        Vector3 c = Vector3Add(Vector3Add(o, Vector3Scale(along, length / 2)), Vector3Add(Vector3Scale(up, height / 2), Vector3Scale(n, -0.135f)));
        Vector3 ha = Vector3Scale(along, length / 2), hn = Vector3Scale(n, 0.165f);
        P.colliders.push_back({c, {std::fabs(ha.x) + std::fabs(hn.x), std::fabs(ha.y) + std::fabs(hn.y), height / 2}});
    }
    auto at = [&](float s, float z, float out) { return Vector3Add(Vector3Add(o, Vector3Scale(along, s)), Vector3Add(Vector3Scale(up, z), Vector3Scale(n, out))); };
    float row_h = 0.36f;
    int rows = int(height / row_h);
    // la malta dietro, senza coprire il buco della porta
    for (int k = 0; k < rows; ++k) {
        float z0 = float(k) * row_h, z1 = z0 + row_h;
        for (float a = 0; a < length - 0.01f; a += 1.0f) {
            float b = std::min(a + 1.0f, length);
            if (hole_a >= 0 && z0 < hole_h && b > hole_a && a < hole_b) {
                if (a < hole_a) P.quad(at(a, z0, -0.02f), at(hole_a, z0, -0.02f), at(hole_a, z1, -0.02f), at(a, z1, -0.02f), kMortar);
                if (b > hole_b) P.quad(at(hole_b, z0, -0.02f), at(b, z0, -0.02f), at(b, z1, -0.02f), at(hole_b, z1, -0.02f), kMortar);
                continue;
            }
            P.quad(at(a, z0, -0.02f), at(b, z0, -0.02f), at(b, z1, -0.02f), at(a, z1, -0.02f), kMortar);
        }
    }
    for (int k = 0; k < rows; ++k) {
        float z0 = float(k) * row_h + 0.02f, z1 = z0 + row_h - 0.04f;
        float s = k % 2 ? -0.35f : 0;
        while (s < length) {
            float w = R.r(0.55f, 0.95f);
            float a = std::max(s, 0.f) + 0.02f, b = std::min(s + w, length) - 0.02f;
            s += w;
            if (b - a < 0.08f) continue;
            if (hole_a >= 0 && z0 < hole_h && b > hole_a && a < hole_b) { // il buco della porta
                if (a < hole_a) b = hole_a - 0.02f;
                else if (b > hole_b) a = hole_b + 0.02f;
                else continue;
                if (b - a < 0.08f) continue;
            }
            float out = R.r(0.0f, 0.06f);
            Color c = mix(kStoneB, kStoneA, R.f());
            if (R.f() < 0.12f) c = mix(c, Color{70, 84, 62, 255}, 0.45f); // il muschio
            // la faccia e i quattro bordi che sporgono: sopra più chiaro, sotto più scuro
            P.quad(at(a, z0, out), at(b, z0, out), at(b, z1, out), at(a, z1, out), c);
            P.poly({at(a, z1, out), at(b, z1, out), at(b, z1, -0.02f), at(a, z1, -0.02f)}, up, shade(c, 1.25f));
            P.poly({at(a, z0, -0.02f), at(b, z0, -0.02f), at(b, z0, out), at(a, z0, out)}, Vector3Negate(up), shade(c, 0.6f));
            P.poly({at(a, z0, -0.02f), at(a, z0, out), at(a, z1, out), at(a, z1, -0.02f)}, Vector3Negate(along), shade(c, 0.8f));
            P.poly({at(b, z0, out), at(b, z0, -0.02f), at(b, z1, -0.02f), at(b, z1, out)}, along, shade(c, 0.9f));
            if (R.f() < 0.1f) { // una crepa
                float cx = R.r(a, b), cz = R.r(z0, z1);
                P.line(at(cx, cz, out + 0.005f), at(cx + R.r(-0.15f, 0.15f), cz + R.r(-0.12f, 0.12f), out + 0.005f), 0.012f, Color{20, 18, 20, 255});
            }
        }
    }
}

// Il pavimento a lastre, con le loro fughe, qualche crepa e il muschio
void flagstones(Builder& P, float x0, float x1, float y0, float y1, uint32_t seed) {
    Rnd R(seed);
    float tile = 0.95f;
    for (float y = y0; y < y1 - 0.01f; y += tile)
        for (float x = x0; x < x1 - 0.01f; x += tile) {
            float a = x + 0.03f, b = std::min(x + tile, x1) - 0.03f, c = y + 0.03f, d = std::min(y + tile, y1) - 0.03f;
            float h = R.r(0.0f, 0.03f);
            Color col = mix(Color{84, 78, 82, 255}, Color{118, 110, 112, 255}, R.f());
            float bx = std::min(x + tile, x1), by = std::min(y + tile, y1);
            P.quad({x, y, -0.02f}, {bx, y, -0.02f}, {bx, by, -0.02f}, {x, by, -0.02f}, kMortar); // la fuga
            P.quad({a, c, h}, {b, c, h}, {b, d, h}, {a, d, h}, col);
            P.colliders.push_back({{(x + bx) / 2, (y + by) / 2, (h - 0.3f) / 2}, {(bx - x) / 2, (by - y) / 2, (h + 0.3f) / 2}});
            P.poly({{a, c, -0.02f}, {b, c, -0.02f}, {b, c, h}, {a, c, h}}, {0, -1, 0}, shade(col, 0.7f));
            // nel 2d gli altri tre bordi non si vedevano mai (coperti dall'ordine): in 3D chiudono la lastra
            P.poly({{b, d, -0.02f}, {a, d, -0.02f}, {a, d, h}, {b, d, h}}, {0, 1, 0}, shade(col, 0.7f));
            P.poly({{a, d, -0.02f}, {a, c, -0.02f}, {a, c, h}, {a, d, h}}, {-1, 0, 0}, shade(col, 0.75f));
            P.poly({{b, c, -0.02f}, {b, d, -0.02f}, {b, d, h}, {b, c, h}}, {1, 0, 0}, shade(col, 0.75f));
            if (R.f() < 0.14f) { // una crepa a zig zag
                Vector3 p{R.r(a, b), R.r(c, d), h + 0.003f};
                for (int k = 0; k < 3; ++k) {
                    Vector3 q{std::clamp(p.x + R.r(-0.25f, 0.25f), a, b), std::clamp(p.y + R.r(-0.25f, 0.25f), c, d), p.z};
                    P.line(p, q, 0.012f, Color{30, 26, 28, 255});
                    p = q;
                }
            }
            if (R.f() < 0.12f) // muschio nelle fughe
                P.line({a, d + 0.02f, 0.0f}, {b, d + 0.02f, 0.0f}, 0.035f, Color{60, 80, 50, 255});
        }
}

// Una torcia sul muro: staffa di ferro, manico, il bicchiere; la fiamma si disegna a parte, a ogni immagine
void torch(Builder& P, Vector3 at, Vector3 n) {
    P.obox(Vector3Add(at, Vector3Scale(n, 0.06f)), {0.07f, 0, 0}, Vector3Scale(n, 0.06f), {0, 0, 0.12f}, kIron);
    Vector3 tip = Vector3Add(at, Vector3Add(Vector3Scale(n, 0.32f), {0, 0, 0.38f}));
    Vector3 bot = Vector3Add(at, Vector3Add(Vector3Scale(n, 0.1f), {0, 0, -0.05f}));
    P.line(bot, tip, 0.06f, kWoodB);
    P.cylinder(Vector3Add(tip, {0, 0, -0.06f}), 0.08f, 0.1f, kIron, 10, 0, 0.1f);
}
Vector3 torch_flame(Vector3 at, Vector3 n) { return Vector3Add(at, Vector3Add(Vector3Scale(n, 0.32f), {0, 0, 0.38f + 0.18f})); }

// La porta d'ingresso nel muro davanti (a y = 0), chiusa: stipite di pietra, anta di assi con fasce di ferro e borchie,
// l'anello, il buco della serratura
void door(Builder& P, float angle_deg) {
    float x0 = -DOOR_W / 2, x1 = DOOR_W / 2;
    Color frame = Color{70, 64, 68, 255};
    P.box({x0 - 0.18f, 0, DOOR_H / 2}, {0.36f, 0.5f, DOOR_H}, frame);
    P.box({x1 + 0.18f, 0, DOOR_H / 2}, {0.36f, 0.5f, DOOR_H}, frame);
    P.box({0, 0, DOOR_H + 0.2f}, {DOOR_W + 0.9f, 0.56f, 0.4f}, shade(frame, 0.95f));
    P.box({0, 0, 0.03f}, {DOOR_W, 0.5f, 0.06f}, shade(frame, 0.8f));
    float a = angle_deg * DEG2RAD;
    Vector3 hinge{x0, 0.05f, 0};
    Vector3 ax{std::cos(a), std::sin(a), 0}, ay{-std::sin(a), std::cos(a), 0};
    auto L = [&](float u, float v, float z) { return Vector3Add(hinge, Vector3Add(Vector3Scale(ax, u), Vector3Add(Vector3Scale(ay, v), {0, 0, z}))); };
    Rnd R(91);
    for (int i = 0; i < 5; ++i) {
        float u = 0.02f + float(i) * DOOR_W / 5, w = DOOR_W / 5 - 0.025f;
        Color c = mix(kWoodB, kWoodA, R.f());
        P.obox(L(u + w / 2, 0, DOOR_H / 2 - 0.02f), Vector3Scale(ax, w / 2), Vector3Scale(ay, 0.05f), {0, 0, DOOR_H / 2 - 0.03f}, c, 0, 1);
        for (int g = 0; g < 4; ++g) { // le venature
            float uu = u + w * R.r(0.2f, 0.8f);
            P.line(L(uu, -0.052f, R.r(0.1f, 0.6f)), L(uu + R.r(-0.02f, 0.02f), -0.052f, R.r(1.6f, 2.6f)), 0.008f, shade(c, 0.7f));
        }
    }
    for (float z : {0.45f, 1.35f, 2.25f}) { // le fasce di ferro con le borchie
        P.obox(L(DOOR_W / 2, -0.07f, z), Vector3Scale(ax, DOOR_W / 2 - 0.02f), Vector3Scale(ay, 0.015f), {0, 0, 0.07f}, kIron);
        for (int b = 0; b < 6; ++b) P.sphere(L(0.12f + float(b) * (DOOR_W - 0.24f) / 5, -0.09f, z), 0.025f, Color{120, 120, 130, 255}, 0.8f);
    }
    // l'anello e la serratura
    P.mat = {0.4f, 0.25f};
    P.ring(L(DOOR_W - 0.3f, -0.11f, 1.15f), ax, {0, 0, 1}, 0.0825f, 0.0825f, 0.0125f, Color{150, 120, 60, 255});
    P.mat = {0, 0};
    P.obox(L(DOOR_W - 0.3f, -0.08f, 1.38f), Vector3Scale(ax, 0.06f), Vector3Scale(ay, 0.01f), {0, 0, 0.09f}, Color{150, 120, 60, 255});
    P.obox(L(DOOR_W - 0.3f, -0.091f, 1.37f), Vector3Scale(ax, 0.008f), Vector3Scale(ay, 0.002f), {0, 0, 0.025f}, Color{8, 6, 6, 255});
    P.cylinder(Vector3Add(L(DOOR_W - 0.3f, -0.093f, 1.40f), {0, 0, -0.0015f}), 0.018f, 0.003f, Color{8, 6, 6, 255}, 10);
}

// La cripta, ferma: pavimento, muri, soffitto a travi, colonne, torce, ragnatele, ossa, il teschio, monete sparse, la porta
void build_crypt(Builder& P) {
    flagstones(P, -RW / 2, RW / 2, 0, RD, 7);
    for (float y = 0; y < RD - 0.01f; y += 1.0f)
        for (float x = -RW / 2; x < RW / 2 - 0.01f; x += 1.0f)
            P.quad({x, y + 1, RH}, {x + 1, y + 1, RH}, {x + 1, y, RH}, {x, y, RH}, Color{40, 34, 36, 255});
    for (float y = 1.0f; y < RD; y += 2.2f) // le travi
        P.box({0, y, RH - 0.18f}, {RW, 0.36f, 0.36f}, kWoodB);
    brick_wall(P, {-RW / 2, RD, 0}, {1, 0, 0}, RW, RH, {0, -1, 0}, 3);
    brick_wall(P, {-RW / 2, 0, 0}, {0, 1, 0}, RD, RH, {1, 0, 0}, 4);
    brick_wall(P, {RW / 2, RD, 0}, {0, -1, 0}, RD, RH, {-1, 0, 0}, 5);
    brick_wall(P, {RW / 2, 0, 0}, {-1, 0, 0}, RW, RH, {0, 1, 0}, 6, RW / 2 - DOOR_W / 2 - 0.02f, RW / 2 + DOOR_W / 2 + 0.02f, DOOR_H + 0.02f);
    for (float x : {-RW / 2 + 0.35f, RW / 2 - 0.35f})
        for (float y : {3.5f, 8.0f, RD - 0.35f}) {
            P.box({x, y, RH / 2}, {0.6f, 0.6f, RH}, Color{96, 88, 92, 255});
            P.box({x, y, 0.15f}, {0.8f, 0.8f, 0.3f}, Color{78, 72, 76, 255});
            P.box({x, y, RH - 0.5f}, {0.8f, 0.8f, 0.25f}, Color{78, 72, 76, 255});
        }
    torch(P, {-RW / 2, 6.5f, 2.2f}, {1, 0, 0});
    torch(P, {RW / 2, 6.5f, 2.2f}, {-1, 0, 0});
    torch(P, {-2.2f, RD, 2.2f}, {0, -1, 0});
    torch(P, {2.2f, RD, 2.2f}, {0, -1, 0});
    torch(P, {-2.2f, 0, 2.2f}, {0, 1, 0}); // sulla parete dietro la camera, a specchio di quelle in fondo
    torch(P, {2.2f, 0, 2.2f}, {0, 1, 0});
    // le ragnatele negli angoli in alto
    for (float sx : {-1.f, 1.f}) {
        Vector3 c{sx * (RW / 2 - 0.65f), RD - 0.02f, RH - 0.38f};
        for (int i = 0; i < 6; ++i) {
            float a = float(i) * 0.3f;
            P.line(c, {c.x - sx * std::cos(a) * 1.1f, c.y, c.z - std::sin(a) * 1.1f}, 0.006f, Color{200, 200, 210, 160});
        }
        for (float rr : {0.35f, 0.65f, 0.95f})
            for (int i = 0; i < 5; ++i) {
                float a0 = float(i) * 0.3f, a1 = float(i + 1) * 0.3f;
                P.line({c.x - sx * std::cos(a0) * rr, c.y, c.z - std::sin(a0) * rr}, {c.x - sx * std::cos(a1) * rr * 0.92f, c.y, c.z - std::sin(a1) * rr * 0.92f},
                       0.005f, Color{190, 190, 200, 140});
            }
    }
    // ossa e un teschio nell'angolo, monete sparse
    // ossa, teschio, monete: corpi fisici (dove stanno all'inizio; gli stessi numeri del 2d)
    Rnd R(17);
    for (int i = 0; i < 5; ++i) {
        Vector3 a{-RW / 2 + R.r(0.5f, 1.6f), RD - R.r(0.5f, 1.8f), 0.06f};
        float ang = R.r(0, 3.14f);
        P.spawns.push_back({1, {a.x + std::cos(ang) * 0.2f, a.y + std::sin(ang) * 0.2f, 0.06f}, ang});
    }
    P.spawns.push_back({2, {-RW / 2 + 0.9f, RD - 0.9f, 0.16f}, 0});
    for (int i = 0; i < 26; ++i) {
        Vector3 c{R.r(-3.5f, 3.5f), R.r(6.5f, RD - 1), 0.06f};
        P.spawns.push_back({0, c, R.r(0, 6.28f)});
    }
    door(P, 0);
    P.colliders.push_back({{0, RD / 2, RH + 0.25f}, {RW / 2, RD / 2, 0.25f}}); // il soffitto
}

// ---------------------------------------------------------------- la luce cotta: path tracing nella cripta

// Le torce sui muri, ferme: dove stanno, il colore e la forza (la stessa luce del disegno, senza il tremolio)
struct StaticLight {
    Vector3 p, col;
    float power;
};
const StaticLight kTorches[6] = {{{-RW / 2 + 0.6f, 6.5f, 2.6f}, {1.0f, 0.55f, 0.22f}, 2.6f},
                                 {{RW / 2 - 0.6f, 6.5f, 2.6f}, {1.0f, 0.55f, 0.22f}, 2.6f},
                                 {{-2.2f, RD - 0.6f, 2.6f}, {1.0f, 0.6f, 0.25f}, 2.8f},
                                 {{2.2f, RD - 0.6f, 2.6f}, {1.0f, 0.6f, 0.25f}, 2.8f},
                                 {{-2.2f, 0.6f, 2.6f}, {1.0f, 0.6f, 0.25f}, 2.8f}, // sulla parete dietro la camera, a specchio
                                 {{2.2f, 0.6f, 2.6f}, {1.0f, 0.6f, 0.25f}, 2.8f}};

// Un albero di scatole sui triangoli della stanza, per tirare raggi in fretta
struct BVH {
    struct Tri {
        Vector3 a, e1, e2, n; // n: la faccia davanti
        int u[3];             // i punti della luce cotta ai tre angoli
        bool two;             // a due lati
    };
    struct Node {
        Vector3 lo, hi;
        int left = -1, right = -1, start = 0, count = 0;
    };
    std::vector<Tri> tris;
    std::vector<int> idx;
    std::vector<Node> nodes;
    struct Hit {
        float t, u, v;
        int tri;
    };
    Vector3 centroid(const Tri& t) const {
        return Vector3Add(t.a, Vector3Scale(Vector3Add(t.e1, t.e2), 1.f / 3));
    }
    int build(int s, int e) {
        Node nd;
        nd.lo = {1e9f, 1e9f, 1e9f}, nd.hi = {-1e9f, -1e9f, -1e9f};
        Vector3 clo = nd.lo, chi = nd.hi;
        for (int i = s; i < e; ++i) {
            const Tri& t = tris[size_t(idx[size_t(i)])];
            for (Vector3 p : {t.a, Vector3Add(t.a, t.e1), Vector3Add(t.a, t.e2)}) nd.lo = Vector3Min(nd.lo, p), nd.hi = Vector3Max(nd.hi, p);
            Vector3 c = centroid(t);
            clo = Vector3Min(clo, c), chi = Vector3Max(chi, c);
        }
        int me = int(nodes.size());
        nodes.push_back(nd);
        if (e - s <= 4) {
            nodes[size_t(me)].start = s, nodes[size_t(me)].count = e - s;
            return me;
        }
        Vector3 ext = Vector3Subtract(chi, clo);
        int axis = ext.x > ext.y && ext.x > ext.z ? 0 : ext.y > ext.z ? 1 : 2;
        int mid = (s + e) / 2;
        auto key = [&](int i) { Vector3 c = centroid(tris[size_t(i)]); return axis == 0 ? c.x : axis == 1 ? c.y : c.z; };
        std::nth_element(idx.begin() + s, idx.begin() + mid, idx.begin() + e, [&](int a, int b) { return key(a) < key(b); });
        int l = build(s, mid), r = build(mid, e);
        nodes[size_t(me)].left = l, nodes[size_t(me)].right = r;
        return me;
    }
    void build() {
        idx.resize(tris.size());
        for (size_t i = 0; i < idx.size(); ++i) idx[i] = int(i);
        nodes.reserve(tris.size() * 2 / 3 + 16);
        build(0, int(tris.size()));
    }
    // il primo triangolo colpito entro tmax; any: basta uno qualsiasi (per le ombre)
    bool trace(Vector3 o, Vector3 d, float tmax, Hit* h, bool any) const {
        Vector3 inv{1 / (std::fabs(d.x) > 1e-9f ? d.x : 1e-9f), 1 / (std::fabs(d.y) > 1e-9f ? d.y : 1e-9f), 1 / (std::fabs(d.z) > 1e-9f ? d.z : 1e-9f)};
        int stack[64], sp = 0;
        stack[sp++] = 0;
        bool found = false;
        float best = tmax;
        while (sp > 0) {
            const Node& n = nodes[size_t(stack[--sp])];
            float t0 = 0, t1 = best;
            for (int a = 0; a < 3; ++a) {
                float oa = a == 0 ? o.x : a == 1 ? o.y : o.z, ia = a == 0 ? inv.x : a == 1 ? inv.y : inv.z;
                float lo = a == 0 ? n.lo.x : a == 1 ? n.lo.y : n.lo.z, hi = a == 0 ? n.hi.x : a == 1 ? n.hi.y : n.hi.z;
                float ta = (lo - oa) * ia, tb = (hi - oa) * ia;
                if (ta > tb) std::swap(ta, tb);
                t0 = std::max(t0, ta), t1 = std::min(t1, tb);
                if (t0 > t1) break;
            }
            if (t0 > t1) continue;
            if (n.count > 0) {
                for (int k = n.start; k < n.start + n.count; ++k) {
                    const Tri& t = tris[size_t(idx[size_t(k)])];
                    Vector3 pv = Vector3CrossProduct(d, t.e2);
                    float det = Vector3DotProduct(t.e1, pv);
                    if (std::fabs(det) < 1e-12f) continue;
                    float id = 1 / det;
                    Vector3 tv = Vector3Subtract(o, t.a);
                    float u = Vector3DotProduct(tv, pv) * id;
                    if (u < 0 || u > 1) continue;
                    Vector3 qv = Vector3CrossProduct(tv, t.e1);
                    float v = Vector3DotProduct(d, qv) * id;
                    if (v < 0 || u + v > 1) continue;
                    float tt = Vector3DotProduct(t.e2, qv) * id;
                    if (tt <= 1e-4f || tt >= best) continue;
                    best = tt, found = true;
                    if (h) *h = {tt, u, v, idx[size_t(k)]};
                    if (any) return true;
                }
            } else if (sp < 62) {
                stack[sp++] = n.left, stack[sp++] = n.right;
            }
        }
        return found;
    }
};

// La luce cotta della cripta: per ogni punto (gli angoli dei triangoli, presi una volta sola) la luce diretta delle torce
// con le ombre, poi due rimbalzi: raggi a caso verso la stanza (più verso la normale), e quello che colpiscono rimanda la
// sua luce tinta del suo colore. Quanto del mondo il punto vede vicino (entro un metro) fa gli angoli scuri.
// Si calcola in sottofondo, su tutti i core; finito, le tangenti delle mesh si aggiornano.
struct Bake {
    std::vector<Vector3> up, un, ualb; // i punti: posizione, normale, colore
    std::vector<int> map_solid, map_sided; // vertice della mesh -> punto
    std::vector<Vector3> direct, indirect;
    std::vector<float> sky;
    BVH bvh;
    std::atomic<int> progress{0}; // per mille
    std::atomic<bool> done{false};
    double seconds = 0;
    std::thread th;
    std::vector<float> tan_solid, tan_sided;
    // le sonde: in una griglia nella stanza, la luce che arriva da sei direzioni, per gli oggetti che si muovono
    static constexpr int PX = 13, PY = 17, PZ = 5;
    static constexpr float P0X = -4.5f, P0Y = 0.75f, P0Z = 0.3f, PSX = 0.75f, PSY = 0.75f, PSZ = 0.5f;
    std::vector<std::array<Vector3, 6>> probes;
    std::vector<float> probe_ok; // quanto la sonda è valida (fuori da colonne e muri)
    void add(const MeshData& m, std::vector<int>& map, std::unordered_map<std::string, int>& seen, bool two) {
        map.resize(size_t(m.count()));
        for (int i = 0; i < m.count(); ++i) {
            Vector3 p{m.pos[size_t(i) * 3], m.pos[size_t(i) * 3 + 1], m.pos[size_t(i) * 3 + 2]};
            Vector3 n{m.nrm[size_t(i) * 3], m.nrm[size_t(i) * 3 + 1], m.nrm[size_t(i) * 3 + 2]};
            char key[96];
            std::snprintf(key, sizeof key, "%d %d %d %d %d %d", int(std::lround(p.x * 500)), int(std::lround(p.y * 500)), int(std::lround(p.z * 500)),
                          int(std::lround(n.x * 50)), int(std::lround(n.y * 50)), int(std::lround(n.z * 50)));
            auto it = seen.find(key);
            if (it == seen.end()) {
                it = seen.emplace(key, int(up.size())).first;
                up.push_back(p), un.push_back(n);
                ualb.push_back({m.col[size_t(i) * 4] / 255.f, m.col[size_t(i) * 4 + 1] / 255.f, m.col[size_t(i) * 4 + 2] / 255.f});
            }
            map[size_t(i)] = it->second;
        }
        for (int i = 0; i + 2 < m.count(); i += 3) {
            BVH::Tri t;
            Vector3 a{m.pos[size_t(i) * 3], m.pos[size_t(i) * 3 + 1], m.pos[size_t(i) * 3 + 2]};
            Vector3 b{m.pos[size_t(i + 1) * 3], m.pos[size_t(i + 1) * 3 + 1], m.pos[size_t(i + 1) * 3 + 2]};
            Vector3 c{m.pos[size_t(i + 2) * 3], m.pos[size_t(i + 2) * 3 + 1], m.pos[size_t(i + 2) * 3 + 2]};
            t.a = a, t.e1 = Vector3Subtract(b, a), t.e2 = Vector3Subtract(c, a);
            Vector3 cr = Vector3CrossProduct(t.e1, t.e2);
            if (Vector3Length(cr) < 1e-10f) continue;
            t.n = Vector3Normalize(cr);
            t.u[0] = map[size_t(i)], t.u[1] = map[size_t(i + 1)], t.u[2] = map[size_t(i + 2)];
            t.two = two;
            bvh.tris.push_back(t);
        }
    }

    // su tutti i core, i punti a pezzi
    template <class F>
    void parallel(int n, int pass, int passes, F fn) {
        std::atomic<int> next{0};
        int workers = std::max(1u, std::thread::hardware_concurrency());
        std::vector<std::thread> ts;
        for (int w = 0; w < workers; ++w)
            ts.emplace_back([&] {
                for (;;) {
                    int s = next.fetch_add(256);
                    if (s >= n) break;
                    for (int i = s; i < std::min(n, s + 256); ++i) fn(i);
                    progress = int(1000.0 * (double(pass) + double(std::min(n, s + 256)) / double(n)) / double(passes));
                }
            });
        for (auto& t : ts) t.join();
    }

    void run() {
        auto t0 = std::chrono::steady_clock::now();
        bvh.build();
        int n = int(up.size());
        direct.assign(size_t(n), {0, 0, 0});
        indirect.assign(size_t(n), {0, 0, 0});
        sky.assign(size_t(n), 1);
        const int passes = 4;
        // la luce diretta, con le ombre (come nello shader, senza il quarto di luce finta)
        parallel(n, 0, passes, [&](int i) {
            Vector3 p = up[size_t(i)], nn = un[size_t(i)];
            Vector3 o = Vector3Add(p, Vector3Scale(nn, 0.01f));
            Vector3 sum{0, 0, 0};
            for (const auto& L : kTorches) {
                Vector3 d = Vector3Subtract(L.p, o);
                float dist = Vector3Length(d);
                Vector3 l = Vector3Scale(d, 1 / dist);
                float nl = Vector3DotProduct(nn, l);
                if (nl <= 0) continue;
                if (bvh.trace(o, l, dist - 0.15f, nullptr, true)) continue;
                sum = Vector3Add(sum, Vector3Scale(L.col, L.power / (1 + dist * dist * 0.55f) * 0.75f * nl));
            }
            direct[size_t(i)] = sum;
        });
        // due rimbalzi
        for (int bounce = 0; bounce < 2; ++bounce) {
            std::vector<Vector3> fresh(static_cast<size_t>(n), Vector3{0, 0, 0});
            const int S = bounce == 0 ? 128 : 64;
            parallel(n, bounce + 1, passes, [&](int i) {
                Vector3 p = up[size_t(i)], nn = un[size_t(i)];
                Vector3 o = Vector3Add(p, Vector3Scale(nn, 0.008f));
                Vector3 t1 = Vector3Normalize(Vector3CrossProduct(nn, std::fabs(nn.z) < 0.9f ? Vector3{0, 0, 1} : Vector3{1, 0, 0}));
                Vector3 t2 = Vector3CrossProduct(nn, t1);
                Rnd R(uint32_t(i * 7919 + bounce * 104729 + 1));
                Vector3 sum{0, 0, 0};
                int near = 0;
                for (int k = 0; k < S; ++k) {
                    // a strati: S celle sull'emisfero, un raggio a caso in ognuna (con il coseno: più verso la normale)
                    float r1 = (float(k % 12) + R.f()) / 12.f, r2 = (float(k / 12) + R.f()) / float((S + 11) / 12);
                    float rr = std::sqrt(r1), ph = 2 * PI * r2;
                    Vector3 d = Vector3Add(Vector3Add(Vector3Scale(t1, rr * std::cos(ph)), Vector3Scale(t2, rr * std::sin(ph))), Vector3Scale(nn, std::sqrt(std::max(0.f, 1 - r1))));
                    BVH::Hit h;
                    if (!bvh.trace(o, d, 40, &h, false)) continue;
                    if (h.t < 1.0f) ++near;
                    const BVH::Tri& t = bvh.tris[size_t(h.tri)];
                    if (!t.two && Vector3DotProduct(t.n, d) > 0) continue; // il retro di una faccia: buio
                    float w0 = 1 - h.u - h.v;
                    Vector3 lin = {0, 0, 0}, alb = {0, 0, 0};
                    for (int c = 0; c < 3; ++c) {
                        float w = c == 0 ? w0 : c == 1 ? h.u : h.v;
                        int u = t.u[c];
                        Vector3 L = Vector3Add(direct[size_t(u)], bounce ? indirect[size_t(u)] : Vector3{0, 0, 0});
                        lin = Vector3Add(lin, Vector3Scale(L, w));
                        alb = Vector3Add(alb, Vector3Scale(ualb[size_t(u)], w));
                    }
                    sum = Vector3Add(sum, Vector3Multiply(lin, alb));
                }
                fresh[size_t(i)] = Vector3Scale(sum, 1.f / float(S));
                if (bounce == 0) sky[size_t(i)] = 1 - float(near) / float(S);
            });
            indirect = fresh;
        }
        compute_probes();
        seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        auto fill = [&](const std::vector<int>& map, std::vector<float>& out) {
            out.resize(map.size() * 4);
            for (size_t i = 0; i < map.size(); ++i) {
                int u = map[i];
                out[i * 4] = indirect[size_t(u)].x, out[i * 4 + 1] = indirect[size_t(u)].y, out[i * 4 + 2] = indirect[size_t(u)].z;
                out[i * 4 + 3] = sky[size_t(u)];
            }
        };
        fill(map_solid, tan_solid);
        fill(map_sided, tan_sided);
        progress = 1000;
        done = true;
    }

    // la luce rimandata da quello che un raggio colpisce (con i rimbalzi già calcolati)
    Vector3 radiance(const BVH::Hit& h, Vector3 d) const {
        const BVH::Tri& t = bvh.tris[size_t(h.tri)];
        if (!t.two && Vector3DotProduct(t.n, d) > 0) return {0, 0, 0};
        float w0 = 1 - h.u - h.v;
        Vector3 out{0, 0, 0};
        for (int c = 0; c < 3; ++c) {
            float w = c == 0 ? w0 : c == 1 ? h.u : h.v;
            int u = t.u[c];
            out = Vector3Add(out, Vector3Scale(Vector3Multiply(Vector3Add(direct[size_t(u)], indirect[size_t(u)]), ualb[size_t(u)]), w));
        }
        return out;
    }

    void compute_probes() {
        static const Vector3 axes[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        int n = PX * PY * PZ;
        probes.assign(size_t(n), {});
        probe_ok.assign(size_t(n), 0);
        parallel(n, 3, 4, [&](int i) {
            int ix = i % PX, iy = (i / PX) % PY, iz = i / (PX * PY);
            Vector3 at{P0X + float(ix) * PSX, P0Y + float(iy) * PSY, P0Z + float(iz) * PSZ};
            std::array<Vector3, 6> sum{};
            std::array<float, 6> wsum{};
            Rnd R(uint32_t(i * 31 + 7));
            int front = 0, total = 0;
            for (int k = 0; k < 384; ++k) {
                float z = R.r(-1, 1), ph = R.r(0, 2 * PI), rr = std::sqrt(std::max(0.f, 1 - z * z));
                Vector3 d{rr * std::cos(ph), rr * std::sin(ph), z};
                BVH::Hit h;
                if (!bvh.trace(at, d, 40, &h, false)) continue;
                ++total;
                const BVH::Tri& t = bvh.tris[size_t(h.tri)];
                if (t.two || Vector3DotProduct(t.n, d) < 0) ++front;
                Vector3 L = radiance(h, d);
                for (int a = 0; a < 6; ++a) {
                    float w = std::max(Vector3DotProduct(d, axes[a]), 0.f);
                    sum[size_t(a)] = Vector3Add(sum[size_t(a)], Vector3Scale(L, w)), wsum[size_t(a)] += w;
                }
            }
            for (int a = 0; a < 6; ++a) probes[size_t(i)][size_t(a)] = Vector3Scale(sum[size_t(a)], 1 / std::max(wsum[size_t(a)], 1e-6f));
            probe_ok[size_t(i)] = total > 0 && float(front) / float(total) > 0.9f ? 1.f : 0.f; // dentro una colonna: no
        });
    }

    // la luce delle sonde in un punto: tra le otto intorno, pesate per distanza e per validità
    std::array<Vector3, 6> probe_at(Vector3 p) const {
        std::array<Vector3, 6> out{};
        if (probes.empty()) return out;
        float fx = std::clamp((p.x - P0X) / PSX, 0.f, float(PX - 1) - 0.001f), fy = std::clamp((p.y - P0Y) / PSY, 0.f, float(PY - 1) - 0.001f),
              fz = std::clamp((p.z - P0Z) / PSZ, 0.f, float(PZ - 1) - 0.001f);
        int x0 = int(fx), y0 = int(fy), z0 = int(fz);
        float wsum = 0;
        for (int c = 0; c < 8; ++c) {
            int x = x0 + (c & 1), y = y0 + ((c >> 1) & 1), z = z0 + ((c >> 2) & 1);
            float w = ((c & 1) ? fx - float(x0) : 1 - (fx - float(x0))) * (((c >> 1) & 1) ? fy - float(y0) : 1 - (fy - float(y0))) *
                      (((c >> 2) & 1) ? fz - float(z0) : 1 - (fz - float(z0)));
            int i = x + y * PX + z * PX * PY;
            w *= probe_ok[size_t(i)];
            for (int a = 0; a < 6; ++a) out[size_t(a)] = Vector3Add(out[size_t(a)], Vector3Scale(probes[size_t(i)][size_t(a)], w));
            wsum += w;
        }
        for (auto& v : out) v = Vector3Scale(v, 1 / std::max(wsum, 1e-6f));
        return out;
    }

    void start(const MeshData& solid, const MeshData& sided) {
        std::unordered_map<std::string, int> seen;
        add(solid, map_solid, seen, false);
        add(sided, map_sided, seen, true);
        TraceLog(LOG_INFO, "PATHTRACING: %d punti, %d triangoli", int(up.size()), int(bvh.tris.size()));
        th = std::thread([this] { run(); });
    }
};

// Gli oggetti che si muovono: le forme da disegnare (nel loro corpo, all'origine)
enum PropKind { kCoin, kBone, kSkull, kLinkFlat, kLinkEdge, kPropKinds };

struct PropMeshes {
    std::array<Mesh, kPropKinds> mesh{};
    bool ready = false;
    void init() {
        if (ready) return;
        ready = true;
        { // la moneta: il bordo (con la luce), le due facce d'oro piene come nel 2d
            Builder b;
            b.mat = {0.5f, 0.25f};
            b.cylinder({0, 0, -0.011f}, 0.078f, 0.022f, Color{170, 120, 30, 255}, 16);
            b.unlit = true;
            for (float side : {1.f, -1.f})
                for (int i = 0; i < 16; i += 2) {
                    float a0 = 2 * PI * float(i) / 16, a1 = 2 * PI * float(i + 1) / 16, a2 = 2 * PI * float(i + 2) / 16;
                    float z = 0.0115f * side, r = 0.07f;
                    b.poly({{0, 0, z}, {std::cos(a0) * r, std::sin(a0) * r, z}, {std::cos(a1) * r, std::sin(a1) * r, z}, {std::cos(a2) * r, std::sin(a2) * r, z}},
                           {0, 0, side}, Color{236, 186, 60, 255});
                }
            mesh[kCoin] = b.solid.upload();
        }
        { // l'osso: un tubo con le due teste, lungo z
            Builder b;
            b.tube({0, 0, -0.17f}, {0, 0, 0.17f}, 0.025f, Color{210, 200, 176, 255}, 8);
            b.sphere({0, 0, -0.19f}, 0.04f, Color{214, 204, 180, 255}, 0.1f);
            b.sphere({0, 0, 0.19f}, 0.04f, Color{214, 204, 180, 255}, 0.1f);
            mesh[kBone] = b.solid.upload();
        }
        { // il teschio con gli occhi (davanti: -y)
            Builder b;
            b.sphere({0, 0, 0}, 0.14f, Color{220, 210, 186, 255}, 0.2f);
            for (float sx : {-0.045f, 0.045f}) b.sphere({sx, -0.115f, 0.02f}, 0.035f, Color{30, 24, 24, 255}, 0);
            mesh[kSkull] = b.solid.upload();
        }
        { // le maglie della catena: una di piatto, una di taglio
            Builder a, b;
            a.mat = b.mat = {0.35f, 0.2f};
            a.ring({0, 0, 0}, {1, 0, 0}, {0, 0, 1}, 0.03f, 0.06f, 0.008f, Color{110, 110, 120, 255}, 14);
            b.ring({0, 0, 0}, {0, 1, 0}, {0, 0, 1}, 0.03f, 0.06f, 0.008f, Color{140, 140, 150, 255}, 14);
            mesh[kLinkFlat] = a.solid.upload(), mesh[kLinkEdge] = b.solid.upload();
        }
    }
};

PropMeshes& prop_meshes() {
    static PropMeshes m;
    m.init();
    return m;
}

struct Prop {
    int body = -1;
    PropKind kind = kCoin;
};

// ---------------------------------------------------------------- i modelli da Blender

// assets/models/<nome>.mesh: materiali (colore dell'icona, quanto riflette, lucentezza, tipo) e triangoli con le normali
struct Model {
    Mesh all{};       // tutto, com'è nell'icona (la HUD)
    Mesh body{};      // senza miccia e fiamma (nella stanza la miccia si piega e la fiamma sta dritta)
    Mesh flame{};     // la fiamma, centrata nel suo mezzo
    Mesh glass{};     // il vetro, trasparente: si disegna dopo tutto il resto
    Vector3 flame_at{0, 0, 0}; // il mezzo della fiamma, nel modello
};

const Model* game_model(const std::string& name) {
    static std::map<std::string, Model> cache;
    static std::map<std::string, bool> tried;
    if (auto it = cache.find(name); it != cache.end()) return &it->second;
    if (tried[name]) return nullptr;
    tried[name] = true;
    char* text = LoadFileText((app->root + "/assets/models/" + name + ".mesh").c_str());
    if (!text) return nullptr;
    std::istringstream in(text);
    UnloadFileText(text);
    struct Mat {
        std::string name;
        Color c;
        float spec, shin;
        float kind;
    };
    std::vector<Mat> mats;
    MeshData all, body, flame, glass;
    std::vector<Vector3> fp, fn;
    std::vector<float> fh, fpal;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string tag;
        ls >> tag;
        if (tag == "mat") {
            std::string kind;
            int r, g, b;
            Mat m;
            ls >> m.name >> r >> g >> b >> m.spec >> m.shin >> kind;
            float alpha = 1;
            if (kind == "glass" && !(ls >> alpha)) alpha = 0.15f; // il vetro: quanto copre, di fronte
            m.c = {(unsigned char)r, (unsigned char)g, (unsigned char)b, (unsigned char)std::lround(std::clamp(alpha, 0.f, 1.f) * 255)};
            // i materiali speciali, dal nome: metallo, tela, legno, smalto, fluorescente; la luce senza ombre; il vetro
            const std::string& nm = m.name;
            auto starts = [&](const char* p) { return nm.rfind(p, 0) == 0; };
            float special = 0;
            if (starts("oro") || nm == "dollaro" || starts("acciaio") || nm == "ferro") special = 4;
            else if (nm == "tela" || nm == "corda") special = 5;
            else if (starts("legno")) special = 6;
            else if (nm == "rosso" || starts("blu") || starts("viola") || nm == "bianco") special = 7;
            else if (nm == "verde") special = 8;
            if (nm == "luce") special = 3;
            m.kind = kind == "flame" ? 2.f : kind == "glass" ? 9.f : nm == "contorno" ? 1.f : special;
            mats.push_back(m);
        } else if (tag == "t") {
            int mi;
            ls >> mi;
            const Mat& m = mats[size_t(mi)];
            for (int k = 0; k < 3; ++k) {
                Vector3 p, n;
                float h;
                ls >> p.x >> p.y >> p.z >> n.x >> n.y >> n.z >> h;
                // il materiale: quanto riflette e lucentezza/100; nella fiamma l'altezza
                Vector2 mat = m.kind > 1.5f && m.kind < 2.5f ? Vector2{0, h} : Vector2{m.spec, m.shin / 100};
                if (m.kind > 8.5f) {
                    glass.vert(p, n, m.c, mat, {m.kind, 0});
                    continue;
                }
                // il fuoco: arancione, o viola se il materiale lo dice (la fiamma eterna)
                float pal = m.kind > 1.5f && m.kind < 2.5f && m.name.find("viola") != std::string::npos ? 1.f : 0.f;
                all.vert(p, n, m.c, mat, {m.kind, pal});
                if (m.kind > 1.5f && m.kind < 2.5f) fp.push_back(p), fn.push_back(n), fh.push_back(h), fpal.push_back(pal);
                else if (m.name != "miccia") body.vert(p, n, m.c, mat, {m.kind, 0});
            }
        }
    }
    if (all.count() == 0 && glass.count() == 0) return nullptr;
    Model& M = cache[name];
    M.all = all.upload();
    M.body = body.upload();
    if (glass.count() > 0) M.glass = glass.upload();
    if (!fp.empty()) {
        Vector3 lo = fp[0], hi = fp[0];
        for (Vector3 q : fp) lo = Vector3Min(lo, q), hi = Vector3Max(hi, q);
        M.flame_at = Vector3Scale(Vector3Add(lo, hi), 0.5f);
        for (size_t i = 0; i < fp.size(); ++i) flame.vert(Vector3Subtract(fp[i], M.flame_at), fn[i], Color{236, 140, 50, 255}, {0, fh[i]}, {2, fpal[i]});
        M.flame = flame.upload();
    }
    return &M;
}

// ---------------------------------------------------------------- la miccia: XPBD

// La miccia è una catena di punti: quelli dentro il tappo seguono la bomba; gli altri hanno massa, una lunghezza fissa tra
// loro e una molla che li riporta alla forma dell'icona (nel corpo della bomba). Senza gravità: ferma, la miccia è
// esattamente quella dell'icona; quando la bomba accelera, gira o urta, resta indietro e si piega, poi torna oscillando.
// Il metodo è XPBD a passi piccoli (Macklin et al. 2019): quattro sotto-passi per ogni passo della fisica, una passata di
// vincoli ciascuno; lo smorzamento è esatto (esponenziale).
struct Fuse {
    static constexpr int N = 12;
    // la spezzata della miccia nel modello (come in Blender): dentro il tappo, fuori, la piega, la punta
    static constexpr std::array<Vector3, 5> kPath = {{{-0.03f, 0, 0.22f}, {-0.03f, 0, 0.285f}, {-0.015f, 0.005f, 0.312f}, {0.12f, 0.03f, 0.42f}, {0.255f, 0, 0.362f}}};
    static constexpr float kRadius = 0.0175f; // nel modello
    static constexpr float kMass = 0.002f;    // kg per punto
    static constexpr float kFreq = 5.0f;      // Hz: quanto è rigida
    static constexpr float kDamp = 3.0f;      // 1/s
    std::array<Vector3, N> rest{}, x{}, v{}, last{};
    std::array<bool, N> pinned{};
    std::array<float, N - 1> len{};
    bool ready = false;

    void init(const Matrix& tr, float size) {
        // i punti a distanze uguali lungo la spezzata
        float total = 0;
        for (size_t i = 0; i + 1 < kPath.size(); ++i) total += Vector3Distance(kPath[i], kPath[i + 1]);
        for (int k = 0; k < N; ++k) {
            float want = total * float(k) / float(N - 1), acc = 0;
            for (size_t i = 0; i + 1 < kPath.size(); ++i) {
                float l = Vector3Distance(kPath[i], kPath[i + 1]);
                if (acc + l >= want - 1e-6f || i + 2 == kPath.size()) {
                    rest[size_t(k)] = Vector3Lerp(kPath[i], kPath[i + 1], std::clamp((want - acc) / l, 0.f, 1.f));
                    break;
                }
                acc += l;
            }
            pinned[size_t(k)] = rest[size_t(k)].z < 0.3f; // dentro il tappo (la cima a 0.3)
        }
        for (int k = 0; k + 1 < N; ++k) len[size_t(k)] = Vector3Distance(rest[size_t(k)], rest[size_t(k + 1)]) * size;
        for (int k = 0; k < N; ++k) x[size_t(k)] = last[size_t(k)] = Vector3Transform(rest[size_t(k)], tr), v[size_t(k)] = {0, 0, 0};
        ready = true;
    }

    // tr: il modello nel mondo (con la grandezza), all'ultimo passo della fisica; h: il passo
    void step(const Matrix& tr, float h) {
        last = x;
        const int S = 4;
        float hs = h / float(S);
        float w = 1 / kMass;
        float k = kMass * (2 * PI * kFreq) * (2 * PI * kFreq);
        float alpha = 1 / k; // la cedevolezza della molla verso la forma
        float damp = std::exp(-kDamp * hs);
        std::array<Vector3, N> target;
        for (int i = 0; i < N; ++i) target[size_t(i)] = Vector3Transform(rest[size_t(i)], tr);
        for (int sub = 0; sub < S; ++sub) {
            std::array<Vector3, N> p;
            for (int i = 0; i < N; ++i) {
                if (pinned[size_t(i)]) p[size_t(i)] = target[size_t(i)];
                else v[size_t(i)] = Vector3Scale(v[size_t(i)], damp), p[size_t(i)] = Vector3Add(x[size_t(i)], Vector3Scale(v[size_t(i)], hs));
            }
            // la molla verso la forma dell'icona
            for (int i = 0; i < N; ++i) {
                if (pinned[size_t(i)]) continue;
                Vector3 d = Vector3Subtract(p[size_t(i)], target[size_t(i)]);
                float C = Vector3Length(d);
                if (C < 1e-7f) continue;
                float dl = -C / (w + alpha / (hs * hs));
                p[size_t(i)] = Vector3Add(p[size_t(i)], Vector3Scale(d, w * dl / C));
            }
            // la lunghezza: rigida, avanti e indietro lungo la catena
            for (int pass = 0; pass < 2; ++pass)
                for (int j = 0; j + 1 < N; ++j) {
                    int a = pass == 0 ? j : N - 2 - j, b = a + 1;
                    float wa = pinned[size_t(a)] ? 0 : w, wb = pinned[size_t(b)] ? 0 : w;
                    if (wa + wb <= 0) continue;
                    Vector3 d = Vector3Subtract(p[size_t(a)], p[size_t(b)]);
                    float l = Vector3Length(d);
                    if (l < 1e-7f) continue;
                    float C = l - len[size_t(a)];
                    Vector3 nrm = Vector3Scale(d, 1 / l);
                    p[size_t(a)] = Vector3Subtract(p[size_t(a)], Vector3Scale(nrm, wa * C / (wa + wb)));
                    p[size_t(b)] = Vector3Add(p[size_t(b)], Vector3Scale(nrm, wb * C / (wa + wb)));
                }
            // il pavimento e i muri
            for (auto& q : p) {
                q.z = std::max(q.z, 0.015f);
                q.x = std::clamp(q.x, -RW / 2 + 0.05f, RW / 2 - 0.05f), q.y = std::clamp(q.y, 0.05f, RD - 0.05f);
            }
            for (int i = 0; i < N; ++i) {
                if (!pinned[size_t(i)]) v[size_t(i)] = Vector3Scale(Vector3Subtract(p[size_t(i)], x[size_t(i)]), 1 / hs);
                x[size_t(i)] = p[size_t(i)];
            }
        }
    }

    Vector3 at(int i, float a) const { return Vector3Lerp(last[size_t(i)], x[size_t(i)], a); }
};

// Il tubo della miccia, rifatto a ogni immagine lungo i punti: otto lati, normali lisce, il colore del legno
struct FuseTube {
    static constexpr int SIDES = 8;
    Mesh mesh{};
    std::vector<float> pos, nrm;
    // end: fin dove arriva la miccia (indice dei punti, con la parte frazionaria): il resto è bruciato
    void build(const Fuse& f, float a, float radius, float end = Fuse::N - 1) {
        const int N = Fuse::N;
        std::array<Vector3, N> c;
        for (int i = 0; i < N; ++i) {
            float e = std::min(float(i), end);
            int i0 = int(e), i1 = std::min(i0 + 1, N - 1);
            c[size_t(i)] = Vector3Lerp(f.at(i0, a), f.at(i1, a), e - float(i0));
        }
        pos.clear(), nrm.clear();
        // un riferimento che scorre lungo il tubo senza girare su se stesso (trasporto parallelo)
        Vector3 t0 = Vector3Normalize(Vector3Subtract(c[1], c[0]));
        Vector3 ref = std::fabs(t0.z) < 0.9f ? Vector3{0, 0, 1} : Vector3{1, 0, 0};
        Vector3 e1 = Vector3Normalize(Vector3CrossProduct(t0, ref));
        std::array<Vector3, N> E1, E2;
        Vector3 tp = t0;
        for (int i = 0; i < N; ++i) {
            Vector3 t = Vector3Normalize(Vector3Subtract(c[size_t(std::min(i + 1, N - 1))], c[size_t(std::max(i - 1, 0))]));
            Vector3 ax = Vector3CrossProduct(tp, t);
            if (Vector3Length(ax) > 1e-6f) e1 = Vector3RotateByAxisAngle(e1, Vector3Normalize(ax), std::acos(std::clamp(Vector3DotProduct(tp, t), -1.f, 1.f)));
            e1 = Vector3Normalize(Vector3Subtract(e1, Vector3Scale(t, Vector3DotProduct(e1, t))));
            E1[size_t(i)] = e1, E2[size_t(i)] = Vector3CrossProduct(t, e1), tp = t;
        }
        auto ring = [&](int i, int k) {
            float ang = 2 * PI * float(k) / SIDES;
            return Vector3Add(Vector3Scale(E1[size_t(i)], std::cos(ang)), Vector3Scale(E2[size_t(i)], std::sin(ang)));
        };
        auto put = [&](Vector3 q, Vector3 n) { pos.insert(pos.end(), {q.x, q.y, q.z}), nrm.insert(nrm.end(), {n.x, n.y, n.z}); };
        for (int i = 0; i + 1 < N; ++i)
            for (int k = 0; k < SIDES; ++k) {
                Vector3 n00 = ring(i, k), n01 = ring(i, k + 1), n10 = ring(i + 1, k), n11 = ring(i + 1, k + 1);
                Vector3 p00 = Vector3Add(c[size_t(i)], Vector3Scale(n00, radius)), p01 = Vector3Add(c[size_t(i)], Vector3Scale(n01, radius));
                Vector3 p10 = Vector3Add(c[size_t(i + 1)], Vector3Scale(n10, radius)), p11 = Vector3Add(c[size_t(i + 1)], Vector3Scale(n11, radius));
                put(p00, n00), put(p01, n01), put(p11, n11);
                put(p00, n00), put(p11, n11), put(p10, n10);
            }
        if (mesh.vertexCount == 0) {
            MeshData md;
            for (size_t i = 0; i < pos.size() / 3; ++i)
                md.vert({pos[i * 3], pos[i * 3 + 1], pos[i * 3 + 2]}, {nrm[i * 3], nrm[i * 3 + 1], nrm[i * 3 + 2]}, Color{122, 78, 44, 255}, {0.06f, 0.08f}, {0, 0});
            mesh.vertexCount = md.count();
            mesh.triangleCount = md.count() / 3;
            auto copy = [](const auto& v) {
                using T = typename std::decay_t<decltype(v)>::value_type;
                T* q = (T*)MemAlloc((unsigned)(v.size() * sizeof(T)));
                std::copy(v.begin(), v.end(), q);
                return q;
            };
            mesh.vertices = copy(md.pos), mesh.normals = copy(md.nrm), mesh.colors = copy(md.col), mesh.texcoords = copy(md.uv);
            mesh.texcoords2 = copy(md.uv2), mesh.tangents = copy(md.tan);
            UploadMesh(&mesh, true);
        } else {
            UpdateMeshBuffer(mesh, RL_DEFAULT_SHADER_ATTRIB_LOCATION_POSITION, pos.data(), int(pos.size() * sizeof(float)), 0);
            UpdateMeshBuffer(mesh, RL_DEFAULT_SHADER_ATTRIB_LOCATION_NORMAL, nrm.data(), int(nrm.size() * sizeof(float)), 0);
        }
    }
    void unload() {
        if (mesh.vertexCount) UnloadMesh(mesh);
        mesh = Mesh{};
    }
};

// ---------------------------------------------------------------- lo stato

// Una bomba nella stanza: un corpo del mondo fisico, la sua miccia e il tubo che la disegna
constexpr float kFuseTime = 5.0f; // secondi dalla casella all'esplosione

struct Bomb {
    int body = -1;
    float lit = 0; // da quanto brucia la miccia
    Fuse fuse;
    std::shared_ptr<FuseTube> tube = std::make_shared<FuseTube>();
};
constexpr float kBombSize = 0.9f; // l'icona larga 1 diventa larga tanto

// Fin dove arriva la miccia che brucia (indice dei punti): dalla punta giù fino al tappo, in kFuseTime secondi
float fuse_end(const Bomb& b) {
    int first = 0;
    while (first < Fuse::N - 1 && b.fuse.pinned[size_t(first + 1)]) ++first; // l'ultimo punto dentro il tappo
    float burnt = std::clamp(b.lit / kFuseTime, 0.f, 1.f);
    return float(Fuse::N - 1) - burnt * float(Fuse::N - 1 - first);
}
Vector3 fuse_point(const Bomb& b, float e, float a) {
    int i0 = std::min(int(e), Fuse::N - 1), i1 = std::min(i0 + 1, Fuse::N - 1);
    return Vector3Lerp(b.fuse.at(i0, a), b.fuse.at(i1, a), e - float(i0));
}

// Un frammento a terra o in volo: un corpo del mondo fisico (una scatola), la sua misura e il colore
struct Debris {
    int body = -1;
    Vector3 half{0.02f, 0.02f, 0.02f};
    Color col = GRAY;
};

// Un'esplosione: dove, e da quanto (per la sua luce)
struct Blast {
    Vector3 at{0, 0, 0};
    float t = 0;
    float power() const { return 60.f * std::exp(-t * 10.f) + 6.f * std::exp(-t * 1.5f); } // il lampo, poi il fuoco che si spegne
};

// Il mondo fisico della cripta: le scatole ferme dalla stanza costruita (lastre, muri, colonne, porta, soffitto)
physics::World& world() {
    static std::unique_ptr<physics::World> w;
    if (!w) {
        w = std::make_unique<physics::World>();
        Builder b;
        build_crypt(b);
        for (const auto& [c, h] : b.colliders) w->add_static_box(c, h);
        w->finish_static();
    }
    return *w;
}

// Gli oggetti che si muovono nella cripta: monete, ossa, teschio (dai posti del 2d) e le due catene appese al soffitto,
// maglie vere unite da snodi sferici
std::vector<Prop>& props() {
    static std::vector<Prop> v;
    return v;
}


// ---------------------------------------------------------------- la statua che si rompe

// La statua del drago, rotta in Blender in frammenti di Voronoi (tools/models/statua.py, assets/models/statua.frac): ogni
// frammento ha massa (pietra, 2400 kg/m3), un guscio convesso per la fisica e la sua parte di statua da disegnare; i
// frammenti che si toccano sono legati, con una resistenza che cresce con l'area di contatto; quelli sul pavimento sono
// ancorati. I frammenti ancora legati tra loro sono un corpo solo (fermo se ancorato). Un'esplosione spinge ogni
// frammento (più la superficie esposta, meno la distanza, quasi niente se coperto da altro): i legami che non reggono la
// differenza di spinta tra due frammenti si spezzano, e le parti rimaste unite diventano corpi nuovi, con la velocità
// che avevano più la spinta ricevuta. Un pezzo che urta forte si rompe ancora.
struct Statue {
    struct Chunk {
        Vector3 c{0, 0, 0}; // il baricentro, nella statua
        float vol = 0, mass = 0, r = 0;
        std::vector<Vector3> pts; // il guscio, rispetto al baricentro
        MeshData md;              // la sua parte di statua, rispetto al baricentro
        bool anchored = false;
        float anchor_area = 0;
    };
    struct Bond {
        int a, b;
        float area;
        bool broken = false;
    };
    struct Cluster {
        int body = -1;
        std::vector<int> ch;
        std::vector<Vector3> off; // i baricentri dei frammenti nel corpo
        Mesh mesh{};
        bool fixed = false;
    };
    static constexpr float kDensity = 2400.f;
    static constexpr float kStrength = 150.f;        // N s per m2 di legame (pietra scolpita, già incrinata)
    static constexpr float kAnchorStrength = 500.f; // N s per m2 di appoggio
    std::vector<Chunk> chunks;
    std::vector<Bond> bonds;
    std::vector<Cluster> clusters;
    Vector3 origin{0, RD - 2.0f, 0};
    bool loaded = false;
    std::vector<int> head;     // i frammenti della testa
    std::vector<bool> is_head;
    static constexpr float kHeadWeakness = 0.3f; // i legami della testa (anche quello col collo) reggono il 30%
    bool destroyed = false;    // la testa è saltata via
    float crumble = -1;        // fra quanto si disintegra il resto (s), -1 niente

    void load() {
        if (loaded) return;
        loaded = true;
        char* text = LoadFileText((app->root + "/assets/models/statua.frac").c_str());
        if (!text) return;
        std::istringstream in(text);
        UnloadFileText(text);
        std::string line;
        std::map<long long, bool> seen;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            std::istringstream ls(line);
            std::string tag;
            ls >> tag;
            if (tag == "chunk") {
                Chunk c;
                int i;
                ls >> i >> c.c.x >> c.c.y >> c.c.z >> c.vol;
                c.mass = std::max(0.2f, c.vol * kDensity);
                c.r = std::cbrt(3 * c.vol / (4 * PI));
                chunks.push_back(std::move(c));
                seen.clear();
            } else if (tag == "t" && !chunks.empty()) {
                Chunk& c = chunks.back();
                int r, g, b, inner;
                ls >> r >> g >> b >> inner;
                Color col{(unsigned char)r, (unsigned char)g, (unsigned char)b, 255};
                Vector2 mat = inner ? Vector2{0.02f, 0.1f} : Vector2{0.12f, 0.18f};
                for (int k = 0; k < 3; ++k) {
                    Vector3 q, n;
                    ls >> q.x >> q.y >> q.z >> n.x >> n.y >> n.z;
                    c.md.vert(q, n, col, mat, {0, 0});
                    long long key = (long long)std::lround(q.x * 200) * 1000003LL * 1000003LL + (long long)std::lround(q.y * 200) * 1000003LL + std::lround(q.z * 200);
                    if (!seen[key]) seen[key] = true, c.pts.push_back(q);
                }
            } else if (tag == "bond") {
                Bond b{};
                ls >> b.a >> b.b >> b.area;
                bonds.push_back(b);
            } else if (tag == "anchor") {
                int i;
                float a;
                ls >> i >> a;
                if (i >= 0 && i < int(chunks.size())) chunks[size_t(i)].anchored = true, chunks[size_t(i)].anchor_area = a;
            }
        }
        // la testa: i frammenti sopra il collo, davanti
        for (size_t i = 0; i < chunks.size(); ++i)
            if (chunks[i].c.z > 2.2f && chunks[i].c.y < 0.05f) head.push_back(int(i));
        is_head.assign(chunks.size(), false);
        for (int i : head) is_head[size_t(i)] = true;
        // i gusci: al più 160 punti (i più lontani dal centro contano di più per la forma)
        for (auto& c : chunks)
            if (c.pts.size() > 160) {
                std::sort(c.pts.begin(), c.pts.end(), [](Vector3 a, Vector3 b) { return Vector3LengthSqr(a) > Vector3LengthSqr(b); });
                std::vector<Vector3> keep(c.pts.begin(), c.pts.begin() + 120);
                for (size_t i = 120; i < c.pts.size() && keep.size() < 160; i += (c.pts.size() - 120) / 40 + 1) keep.push_back(c.pts[i]);
                c.pts = keep;
            }
    }

    void clear(physics::World& W) {
        for (auto& cl : clusters) {
            W.remove(cl.body);
            if (cl.mesh.vertexCount) UnloadMesh(cl.mesh);
        }
        clusters.clear();
    }

    // Un corpo nuovo con questi frammenti (off: i loro baricentri nel corpo)
    void make_cluster(physics::World& W, Cluster cl, Vector3 pos, Quaternion rot) {
        std::vector<physics::World::HullPart> parts;
        MeshData md;
        for (size_t k = 0; k < cl.ch.size(); ++k) {
            const Chunk& c = chunks[size_t(cl.ch[k])];
            parts.push_back({cl.off[k], c.pts});
            for (int v = 0; v < c.md.count(); ++v) {
                size_t i = size_t(v);
                md.vert(Vector3Add({c.md.pos[i * 3], c.md.pos[i * 3 + 1], c.md.pos[i * 3 + 2]}, cl.off[k]), {c.md.nrm[i * 3], c.md.nrm[i * 3 + 1], c.md.nrm[i * 3 + 2]},
                        Color{c.md.col[i * 4], c.md.col[i * 4 + 1], c.md.col[i * 4 + 2], 255}, {c.md.uv[i * 2], c.md.uv[i * 2 + 1]}, {0, 0});
            }
        }
        std::vector<Vector3> tris; // ferma: la forma esatta (concava), per appoggiarci le monete e i pezzi
        if (cl.fixed)
            for (size_t i = 0; i < md.pos.size() / 3; ++i) tris.push_back({md.pos[i * 3], md.pos[i * 3 + 1], md.pos[i * 3 + 2]});
        cl.body = W.add_compound(pos, rot, parts, cl.fixed, kDensity, 0.7f, 0.15f, cl.fixed ? &tris : nullptr);
        cl.mesh = md.upload();
        clusters.push_back(std::move(cl));
    }

    // Intera, ferma, al suo posto
    void spawn(physics::World& W) {
        load();
        clear(W);
        for (auto& b : bonds) b.broken = false;
        destroyed = false, crumble = -1;
        Cluster cl;
        cl.fixed = true;
        for (size_t i = 0; i < chunks.size(); ++i) cl.ch.push_back(int(i)), cl.off.push_back(chunks[i].c);
        for (auto& c : chunks) c.anchored = c.anchor_area > 0;
        if (!cl.ch.empty()) make_cluster(W, cl, origin, QuaternionIdentity());
    }

    // Una spinta da at: K la forza (N s per m2 a un metro); only: solo quel corpo (-1 tutti). Rompe quello che non regge
    template <class Rng>
    // all: si disintegra tutto (ogni frammento da solo, con una spinta piccola a caso)
    void damage(physics::World& W, Vector3 at, float K, int only, particles::System& fx, Rng&& rnd, bool all = false) {
        if (clusters.empty()) return;
        std::vector<Vector3> J(chunks.size(), {0, 0, 0}), dv(chunks.size(), {0, 0, 0}), wc(chunks.size(), {0, 0, 0});
        std::vector<int> owner(chunks.size(), -1);
        for (size_t ci = 0; ci < clusters.size(); ++ci) {
            const Cluster& cl = clusters[ci];
            Matrix T = W.transform(cl.body, false);
            for (size_t k = 0; k < cl.ch.size(); ++k) {
                int i = cl.ch[k];
                owner[size_t(i)] = int(ci);
                wc[size_t(i)] = Vector3Transform(cl.off[k], T);
                if (only >= 0 && int(ci) != only) continue;
                const Chunk& c = chunks[size_t(i)];
                Vector3 d = Vector3Subtract(wc[size_t(i)], at);
                float dist = Vector3Length(d);
                if (dist > 10.f) continue;
                Vector3 dir = dist > 1e-3f ? Vector3Scale(d, 1 / dist) : Vector3{0, 0, 1};
                float vis = 1;
                Vector3 hit;
                if (W.raycast(at, dir, dist, &hit, nullptr) && Vector3Distance(at, hit) < dist - 1.4f * c.r - 0.05f) vis = 0.22f; // coperto
                float area = PI * c.r * c.r;
                float j = K * area * vis / (dist * dist + 0.08f);
                J[size_t(i)] = Vector3Scale(dir, j);
                dv[size_t(i)] = Vector3Scale(dir, j / c.mass);
            }
        }
        // i legami che non reggono
        std::vector<bool> changed(clusters.size(), false);
        if (all) {
            for (auto& b : bonds) b.broken = true;
            for (auto& c : chunks) c.anchored = false;
            for (size_t i = 0; i < chunks.size(); ++i) {
                if (owner[i] < 0) continue;
                changed[size_t(owner[i])] = true;
                Vector3 out = Vector3Subtract(wc[i], {origin.x, origin.y, wc[i].z - 0.5f});
                out = Vector3Normalize(Vector3Add(out, {rnd(-0.6f, 0.6f), rnd(-0.6f, 0.6f), rnd(0.f, 0.8f)}));
                J[i] = Vector3Scale(out, chunks[i].mass * rnd(0.6f, 2.2f));
                for (int k = 0; k < 2; ++k) { // la polvere della pietra che si sbriciola
                    particles::Particle pp;
                    pp.kind = particles::Kind::Dust;
                    pp.x = wc[i];
                    pp.v = {rnd(-0.8f, 0.8f), rnd(-0.8f, 0.8f), rnd(0.f, 0.9f)};
                    pp.drag = 2.0f, pp.accel = {0, 0, 0.1f};
                    pp.life = rnd(2.f, 4.f), pp.size0 = rnd(0.25f, 0.4f), pp.size1 = rnd(0.9f, 1.6f);
                    pp.rot = rnd(0, 6.28f), pp.spin = rnd(-1, 1);
                    pp.c0 = Color{140, 132, 126, 180}, pp.c1 = Color{122, 116, 112, 0};
                    fx.add(pp);
                }
            }
        }
        for (auto& b : bonds) {
            if (b.broken || owner[size_t(b.a)] < 0 || owner[size_t(b.a)] != owner[size_t(b.b)]) continue;
            const Chunk &ca = chunks[size_t(b.a)], &cb = chunks[size_t(b.b)];
            float mred = ca.mass * cb.mass / (ca.mass + cb.mass);
            float load = Vector3Length(Vector3Subtract(dv[size_t(b.a)], dv[size_t(b.b)])) * mred;
            float strength = kStrength * b.area * ((is_head[size_t(b.a)] || is_head[size_t(b.b)]) ? kHeadWeakness : 1.f);
            if (load > strength) {
                b.broken = true;
                changed[size_t(owner[size_t(b.a)])] = true;
                Vector3 mid = Vector3Lerp(wc[size_t(b.a)], wc[size_t(b.b)], 0.5f);
                for (int k = 0; k < 2; ++k) { // la polvere della rottura
                    particles::Particle pp;
                    pp.kind = particles::Kind::Dust;
                    pp.x = mid;
                    pp.v = {rnd(-1.2f, 1.2f), rnd(-1.2f, 1.2f), rnd(0.2f, 1.4f)};
                    pp.drag = 2.2f, pp.accel = {0, 0, 0.15f};
                    pp.life = rnd(1.5f, 3.f), pp.size0 = rnd(0.2f, 0.35f), pp.size1 = rnd(0.7f, 1.3f);
                    pp.rot = rnd(0, 6.28f), pp.spin = rnd(-1, 1);
                    pp.c0 = Color{138, 130, 124, 170}, pp.c1 = Color{120, 114, 110, 0};
                    fx.add(pp);
                }
            }
        }
        for (auto& c : chunks) {
            size_t i = size_t(&c - chunks.data());
            if (c.anchored && owner[i] >= 0 && Vector3Length(dv[i]) * c.mass > kAnchorStrength * c.anchor_area)
                c.anchored = false, changed[size_t(owner[i])] = true;
        }
        // i corpi: quelli che si rompono si rifanno a pezzi; agli altri (liberi) la spinta
        std::vector<Cluster> old;
        old.swap(clusters);
        for (size_t ci = 0; ci < old.size(); ++ci) {
            Cluster& cl = old[ci];
            if (!changed[ci]) {
                if (!cl.fixed)
                    for (int i : cl.ch)
                        if (Vector3LengthSqr(J[size_t(i)]) > 0) W.add_impulse(cl.body, J[size_t(i)], wc[size_t(i)]);
                clusters.push_back(std::move(cl));
                continue;
            }
            Matrix T = W.transform(cl.body, false);
            Quaternion q = QuaternionFromMatrix(T);
            // le parti ancora legate (unione per legami intatti)
            std::map<int, int> slot;
            for (size_t k = 0; k < cl.ch.size(); ++k) slot[cl.ch[k]] = int(k);
            std::vector<int> parent(cl.ch.size());
            for (size_t k = 0; k < parent.size(); ++k) parent[k] = int(k);
            std::function<int(int)> find = [&](int x) { return parent[size_t(x)] == x ? x : parent[size_t(x)] = find(parent[size_t(x)]); };
            for (const auto& b : bonds)
                if (!b.broken && slot.count(b.a) && slot.count(b.b)) parent[size_t(find(slot[b.a]))] = find(slot[b.b]);
            std::map<int, std::vector<int>> comps;
            for (size_t k = 0; k < cl.ch.size(); ++k) comps[find(int(k))].push_back(int(k));
            for (auto& [root, ks] : comps) {
                Cluster nc;
                float m = 0;
                Vector3 com{0, 0, 0};
                for (int k : ks) {
                    const Chunk& c = chunks[size_t(cl.ch[size_t(k)])];
                    m += c.mass, com = Vector3Add(com, Vector3Scale(cl.off[size_t(k)], c.mass));
                    nc.fixed = nc.fixed || c.anchored;
                }
                com = Vector3Scale(com, 1 / m);
                for (int k : ks) nc.ch.push_back(cl.ch[size_t(k)]), nc.off.push_back(Vector3Subtract(cl.off[size_t(k)], com));
                Vector3 pos = Vector3Transform(com, T);
                make_cluster(W, nc, pos, q);
                Cluster& made = clusters.back();
                if (!made.fixed) {
                    if (!cl.fixed) W.set_velocity(made.body, W.point_velocity(cl.body, pos), W.angular_velocity(cl.body));
                    for (int i : made.ch)
                        if (Vector3LengthSqr(J[size_t(i)]) > 0) W.add_impulse(made.body, J[size_t(i)], wc[size_t(i)]);
                }
            }
            W.remove(cl.body);
            if (cl.mesh.vertexCount) UnloadMesh(cl.mesh);
        }
        // il drago è distrutto se la testa non è più attaccata alla statua (ferma): fra poco si disintegra il resto
        if (!destroyed && !head.empty()) {
            int attached = 0;
            for (const auto& cl : clusters)
                if (cl.fixed)
                    for (int i : cl.ch)
                        if (std::find(head.begin(), head.end(), i) != head.end()) ++attached;
            if (attached * 2 < int(head.size())) destroyed = true, crumble = 0.35f;
        }
    }
};

Statue& statue() {
    static Statue st;
    return st;
}

// Le monete, tutte in una mesh sola rifatta a ogni immagine (sono tante: una chiamata invece di centinaia)
struct CoinBatch {
    Mesh mesh{};
    int capacity = 0, per = 0, count = 0;
    std::vector<float> pos, nrm;
    void update(physics::World& W, const std::vector<int>& bodies, const Mesh& coin) {
        count = int(bodies.size());
        if (bodies.empty()) return;
        bool update = true;
        per = coin.vertexCount;
        if (int(bodies.size()) > capacity) {
            if (mesh.vertexCount) UnloadMesh(mesh);
            capacity = int(bodies.size()) + 32;
            MeshData md;
            for (int c = 0; c < capacity; ++c)
                for (int v = 0; v < per; ++v)
                    md.vert({0, 0, 0}, {0, 0, 1}, Color{coin.colors[v * 4], coin.colors[v * 4 + 1], coin.colors[v * 4 + 2], 255},
                            {coin.texcoords[v * 2], coin.texcoords[v * 2 + 1]}, {coin.texcoords2[v * 2], coin.texcoords2[v * 2 + 1]});
            Mesh m{};
            m.vertexCount = md.count();
            m.triangleCount = md.count() / 3;
            auto copy = [](const auto& v) {
                using T = typename std::decay_t<decltype(v)>::value_type;
                T* q = (T*)MemAlloc((unsigned)(v.size() * sizeof(T)));
                std::copy(v.begin(), v.end(), q);
                return q;
            };
            m.vertices = copy(md.pos), m.normals = copy(md.nrm), m.colors = copy(md.col), m.texcoords = copy(md.uv), m.texcoords2 = copy(md.uv2), m.tangents = copy(md.tan);
            UploadMesh(&m, true);
            mesh = m;
            update = true;
        }
        if (update) {
            pos.assign(size_t(capacity * per * 3), 0.f), nrm.assign(size_t(capacity * per * 3), 0.f);
            for (size_t c = 0; c < bodies.size(); ++c) {
                Matrix T = W.transform(bodies[c]);
                Matrix R = T;
                R.m12 = R.m13 = R.m14 = 0;
                for (int v = 0; v < per; ++v) {
                    Vector3 p = Vector3Transform({coin.vertices[v * 3], coin.vertices[v * 3 + 1], coin.vertices[v * 3 + 2]}, T);
                    Vector3 n = Vector3Transform({coin.normals[v * 3], coin.normals[v * 3 + 1], coin.normals[v * 3 + 2]}, R);
                    size_t o = (c * size_t(per) + size_t(v)) * 3;
                    pos[o] = p.x, pos[o + 1] = p.y, pos[o + 2] = p.z, nrm[o] = n.x, nrm[o + 1] = n.y, nrm[o + 2] = n.z;
                }
            }
            UpdateMeshBuffer(mesh, RL_DEFAULT_SHADER_ATTRIB_LOCATION_POSITION, pos.data(), int(pos.size() * sizeof(float)), 0);
            UpdateMeshBuffer(mesh, RL_DEFAULT_SHADER_ATTRIB_LOCATION_NORMAL, nrm.data(), int(nrm.size() * sizeof(float)), 0);
        }
    }
    void draw(const Material& mat) const {
        if (count > 0 && mesh.vertexCount) DrawMesh(mesh, mat, MatrixIdentity());
    }
};

void spawn_props() {
    physics::World& W = world();
    for (const auto& p : props()) W.remove(p.body);
    props().clear();
    statue().spawn(W); // la statua intera, ferma
    Builder b;
    build_crypt(b);
    for (const auto& sp : b.spawns) {
        Prop p;
        if (sp.kind == 0) {
            p.kind = kCoin;
            p.body = W.add_cylinder(sp.p, QuaternionFromEuler(0, 0, sp.ang), 0.078f, 0.011f, 0.15f, 0.45f, 0.35f); // una moneta d'oro larga 16 cm
        } else if (sp.kind == 1) {
            p.kind = kBone;
            // l'osso sdraiato: l'asse z del corpo in orizzontale, lungo l'angolo
            Quaternion q = QuaternionMultiply(QuaternionFromAxisAngle({0, 0, 1}, sp.ang), QuaternionFromAxisAngle({0, 1, 0}, PI / 2));
            p.body = W.add_capsule(sp.p, q, 0.035f, 0.17f, 0.35f, 0.6f, 0.25f);
        } else {
            p.kind = kSkull;
            p.body = W.add_sphere(sp.p, 0.14f, 1.1f, 0.7f, 0.2f);
        }
        props().push_back(p);
    }
    for (float x : {-3.2f, 3.2f}) {
        int prev = -1;
        for (int i = 0; i < 10; ++i) {
            Vector3 c{x, 9.5f, RH - 0.2f - float(i) * 0.16f};
            Prop p;
            p.kind = i % 2 ? kLinkFlat : kLinkEdge;
            p.body = W.add_capsule(c, QuaternionIdentity(), 0.014f, 0.045f, 0.08f, 0.5f, 0.1f);
            W.joint(prev < 0 ? -1 : props()[size_t(prev)].body, p.body, {c.x, c.y, c.z + 0.08f}); // la prima al soffitto
            props().push_back(p);
            prev = int(props().size()) - 1;
        }
    }
    // il mucchio d'oro: monete vere sul basamento della statua, intorno al drago; piatte, a file sfalsate da uno strato
    // all'altro (ognuna poggia su quelle sotto, come nei mucchi veri), più strati verso il drago; si mettono solo dove
    // dall'alto si vede il basamento, poi la fisica le fa assestare
    Vector3 o = statue().origin;
    Rnd R(808);
    int pile = 0;
    // il mucchio sul basamento: uno strato basso intorno, e la montagnola davanti al drago, nella conca tra le zampe e la
    // coda, alta come il ventre, su cui il drago sta seduto. Le monete nascono a riposo, già assestate, coricate sul
    // pendio; si svegliano quando qualcosa le tocca (un'esplosione, una bomba, un pezzo di statua)
    auto pile_h = [](float x, float y) {
        float rr = std::sqrt(x * x + y * y);
        float low = rr > 0.9f ? 0.f : (1 - std::pow(rr / 0.95f, 1.5f)) * 0.07f;
        float dx = x / 0.72f, dy = (y + 0.42f) / 0.55f;
        float m2 = dx * dx + dy * dy;
        float mound = m2 < 1 ? 0.42f * std::pow(1 - m2, 0.85f) : 0.f;
        return std::max(low, mound);
    };
    const float layer = 0.0235f;
    // la statua sotto ogni posto, guardata prima di mettere le monete
    std::map<std::pair<int, int>, float> under;
    for (int par = 0; par < 2; ++par)
        for (float y = -0.96f + par * 0.08f; y <= 0.96f; y += 0.16f)
            for (float x = -0.96f + par * 0.08f; x <= 0.96f; x += 0.16f) {
                Vector3 hit;
                // dall'altezza del mucchio in giù: sotto la testa e il collo c'è posto, sotto il ventre no
                float from = 0.66f + pile_h(x, y) + 0.1f;
                under[{int(std::lround(x * 100)), int(std::lround(y * 100))}] = W.raycast({o.x + x, o.y + y, from}, {0, 0, -1}, from + 0.5f, &hit, nullptr) ? hit.z : -1.f;
            }
    for (int k = 0; k < 18; ++k) {
        float sh = (k % 2) * 0.08f; // ogni strato spostato di mezza moneta
        for (float y = -0.96f + sh; y <= 0.96f; y += 0.16f)
            for (float x = -0.96f + sh; x <= 0.96f; x += 0.16f) {
                if (std::sqrt(x * x + y * y) > 0.92f) continue;
                float h = pile_h(x, y);
                if (float(k) * layer > h) continue;
                float hz = under[{int(std::lround(x * 100)), int(std::lround(y * 100))}];
                if (hz < 0) continue;
                bool on_base = hz <= 0.7f; // sul basamento; nella montagnola le monete possono coprire zampe e coda
                float z = 0.66f + 0.012f + float(k) * layer;
                if (!on_base && z < hz + 0.02f) continue; // dentro la statua: no
                // coricata sul pendio (in cima allo strato che la copre: sotto, quasi piatta)
                float e = 0.02f;
                Vector3 n = Vector3Normalize({-(pile_h(x + e, y) - pile_h(x - e, y)) / (2 * e), -(pile_h(x, y + e) - pile_h(x, y - e)) / (2 * e), 1});
                float top = std::clamp(1 - (h - float(k) * layer) / 0.06f, 0.f, 1.f);
                n = Vector3Normalize(Vector3Lerp({0, 0, 1}, n, top * 0.85f));
                Quaternion tilt = QuaternionFromVector3ToVector3({0, 0, 1}, n);
                Quaternion q = QuaternionMultiply(tilt, QuaternionFromAxisAngle({0, 0, 1}, R.r(0, 6.28f)));
                Prop p;
                p.kind = kCoin;
                Vector3 at{o.x + x + R.r(-0.012f, 0.012f), o.y + y + R.r(-0.012f, 0.012f), z};
                p.body = W.add_cylinder(at, q, 0.078f, 0.011f, 0.15f, 0.85f, 0.2f, true);
                props().push_back(p);
                ++pile;
            }
    }
    TraceLog(LOG_INFO, "STATUA: %d monete nel mucchio", pile);
    // le altre (ossa, teschio, monete per terra, catene) si assestano; il mucchio resta a riposo
    for (int i = 0; i < 150; ++i) W.step(1.f / 60.f); // si assestano, prima di guardare
    if (std::getenv("STUDIFY_DEBUG_PILE")) {
        int n = 0;
        for (const auto& pr : props())
            if (pr.kind == kCoin && W.transform(pr.body, false).m14 > 0.8f) ++n;
        std::fprintf(stderr, "mucchio %d monete, sopra 0.8 m dopo l'assestamento: %d\n", pile, n);
    }
}

// Le caselle della HUD: la bomba e i pickup (assets/models/<modello>.mesh, fatti in Blender da tools/models/pickups.py):
// quanto è largo il modello nella stanza (l'icona larga 1 diventa larga size metri) e quanto pesa
struct PickupKind {
    const char* model;
    const char* label;
    float size, mass;
};
// Le masse, per com'è fatto ognuno alla sua grandezza nella stanza: la bomba di ghisa cava con la polvere, la chiave
// d'ottone, il sacco pieno di monete, il forziere di legno rinforzato, vuoto, la cassaforte d'acciaio
const PickupKind kKinds[] = {{"bomba", "Bomba", 0.9f, 12.0f},       {"chiave", "Chiave", 0.6f, 0.4f},      {"cuore", "Cuore", 0.6f, 1.0f},
                             {"moneta", "Moneta", 0.35f, 0.5f},     {"batteria", "Batteria", 0.6f, 2.5f},  {"token", "Token", 0.45f, 0.15f},
                             {"megatoken", "Mega", 0.5f, 0.2f},     {"score", "Score", 0.6f, 0.8f},        {"sacco", "Sacco", 0.9f, 15.0f},
                             {"forziere", "Forziere", 1.1f, 35.0f}, {"cassaforte", "Cassaforte", 1.0f, 150.0f},
                             // gli item (tools/models/items.py), grandi come oggetti veri alla scala della stanza: il legno e il
                             // vetro della clessidra, la coppa sottile, la piuma che quasi non pesa, il teschio d'oro pieno
                             {"clessidra", "Clessidra", 0.8f, 4.0f}, {"dado", "Dado", 0.5f, 1.5f}, {"orologio", "Orologio", 0.6f, 1.2f},
                             {"mappa", "Mappa", 0.8f, 0.3f}, {"scudo", "Scudo", 0.9f, 6.0f}, {"salvadanaio", "Maialino", 0.7f, 3.0f},
                             {"sconto", "Sconto", 0.6f, 0.1f}, {"bar", "Bar", 0.6f, 0.6f}, {"espresso", "Tè", 0.6f, 0.5f},
                             {"amaca", "Amaca", 1.0f, 5.0f}, {"calamita", "Calamita", 0.6f, 2.0f}, {"pane", "Pane", 0.7f, 1.0f},
                             {"zaino", "Zaino", 0.8f, 3.0f}, {"bussola", "Bussola", 0.5f, 0.6f}, {"gomma", "Gomma", 0.4f, 0.15f},
                             {"piede_porco", "Piede porco", 0.9f, 3.5f}, {"campanello", "Campanello", 0.6f, 1.2f}, {"cuffie", "Cuffie", 0.7f, 0.8f},
                             {"camomilla", "Camomilla", 0.6f, 0.5f}, {"cuscino", "Cuscino", 0.8f, 0.8f}, {"lente", "Lente", 0.6f, 0.4f},
                             {"mazzo_chiavi", "Chiavi", 0.5f, 0.4f}, {"abaco", "Abaco", 0.7f, 1.5f}, {"caricabatterie", "Caricatore", 0.5f, 0.3f},
                             {"rosario", "Rosario", 0.5f, 0.15f}, {"aureola", "Aureola", 0.7f, 0.8f}, {"piuma", "Piuma", 0.7f, 0.05f},
                             {"pace_eterna", "Pace eterna", 0.8f, 0.4f}, {"holy_mantle", "Mantle", 0.9f, 2.0f}, {"eucarestia", "Eucarestia", 0.7f, 1.5f},
                             {"golden_requiem", "Requiem", 0.9f, 1.5f}, {"redenzione", "Redenzione", 0.8f, 5.0f}, {"d6", "D6", 0.5f, 1.5f},
                             {"quadrifoglio", "Quadrifoglio", 0.6f, 0.05f}, {"more_options", "Opzioni", 0.7f, 0.2f}, {"void", "Void", 0.9f, 2.0f},
                             {"esc_key", "Esc", 0.6f, 0.2f}, {"patto_sangue", "Patto", 0.8f, 0.4f}, {"corno", "Corno", 0.9f, 3.0f},
                             {"occhio_diavolo", "Occhio", 0.8f, 0.8f}, {"sigillo", "Sigillo", 0.7f, 1.0f}, {"zoccolo", "Zoccolo", 0.7f, 2.0f},
                             {"blood_thirst", "Blood thirst", 0.8f, 0.6f}, {"false_redemption", "False red.", 0.8f, 5.0f},
                             {"king_crimson", "King crimson", 0.8f, 3.0f}, {"teschio_oro", "Teschio", 0.7f, 8.0f}, {"anello_patto", "Anello", 0.5f, 0.3f},
                             {"fiamma_eterna", "Fiamma", 0.8f, 4.0f}};
constexpr int kKindCount = int(sizeof(kKinds) / sizeof(kKinds[0]));
constexpr int kPickupCount = 11; // la bomba e i pickup; dopo, gli item
// Le pagine della HUD: la prima la bomba e i pickup, poi gli item a dodici per pagina (Tab o la rotella sulle caselle)
constexpr int kItemsPerPage = 12;
constexpr int kHudPages = 1 + (kKindCount - kPickupCount + kItemsPerPage - 1) / kItemsPerPage;
int page_first(int page) { return page == 0 ? 0 : kPickupCount + (page - 1) * kItemsPerPage; }
int page_end(int page) { return page == 0 ? kPickupCount : std::min(kKindCount, page_first(page) + kItemsPerPage); }
int page_of(int kind) { return kind < kPickupCount ? 0 : 1 + (kind - kPickupCount) / kItemsPerPage; }

// Un pickup nella stanza (non la bomba): un corpo del mondo fisico col guscio convesso del modello
struct Thing {
    int body = -1;
    int kind = 1;
};

Matrix thing_matrix(const Thing& t, bool interpolated = true) {
    float sz = kKinds[t.kind].size;
    return MatrixMultiply(MatrixScale(sz, sz, sz), world().transform(t.body, interpolated));
}

// Un pickup nuovo: il guscio convesso dei punti del modello (al più ~900), la densità dalla massa
Thing make_thing(int kind, Vector3 pos, Quaternion rot) {
    Thing t;
    t.kind = kind;
    const Model* M = game_model(kKinds[kind].model);
    if (!M) return t;
    float sz = kKinds[kind].size;
    physics::World::HullPart part{{0, 0, 0}, {}};
    Vector3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    // anche il vetro (è la forma della clessidra e della coppa); il fuoco no, non è un solido
    for (const Mesh* mesh : {M->flame.vertexCount ? &M->body : &M->all, &M->glass}) {
        int n = mesh->vertexCount, step = std::max(1, n / 900); // abbastanza punti da non perdere il fondo che poggia
        for (int i = 0; i < n; i += step) {
            Vector3 q = Vector3Scale({mesh->vertices[i * 3], mesh->vertices[i * 3 + 1], mesh->vertices[i * 3 + 2]}, sz);
            part.points.push_back(q);
            lo = Vector3Min(lo, q), hi = Vector3Max(hi, q);
        }
    }
    Vector3 ext = Vector3Subtract(hi, lo);
    float vol = std::max(1e-5f, ext.x * ext.y * ext.z * 0.55f);
    t.body = world().add_compound(pos, rot, {part}, false, kKinds[kind].mass / vol, 0.6f, 0.3f);
    world().set_mass(t.body, kKinds[kind].mass);
    return t;
}

// Una bomba nuova: la forma (la sfera del corpo con il contorno, il cilindro del tappo) dalle misure del modello; 2 kg
Bomb make_bomb(Vector3 pos, Quaternion rot) {
    float sz = kBombSize;
    Bomb b;
    b.body = world().add_bomb(pos, rot, 0.30f * sz, Vector3Scale({-0.03f, 0, -0.08f}, sz), 0.07f * sz, 0.1f * sz, Vector3Scale({-0.03f, 0, 0.25f}, sz),
                                 kKinds[0].mass);
    return b;
}

Matrix bomb_matrix(const Bomb& b, bool interpolated = true) {
    return MatrixMultiply(MatrixScale(kBombSize, kBombSize, kBombSize), world().transform(b.body, interpolated));
}

// ---------------------------------------------------------------- la sabbia e i liquidi nei recipienti

// Gli item che contengono qualcosa: la sabbia nelle clessidre (in False redemption risale), il caffè, il tè, la camomilla
// calda e il sangue nei recipienti (assets/models/<modello>.profile: com'è fatto il dentro)
struct VesselKind {
    const char* model;
    bool sand;
    Color color;
    float fill;       // quanto è pieno (la sabbia: dell'ampolla di partenza; il liquido: fino al bordo)
    float zeta, temp; // il liquido: lo smorzamento dell'onda, la temperatura (°C)
    bool rising;      // la sabbia che sale
};
const VesselKind kVessels[] = {
    {"clessidra", true, {226, 186, 100, 255}, 0.42f, 0, 0, false},  {"redenzione", true, {246, 204, 92, 255}, 0.42f, 0, 0, false},
    {"false_redemption", true, {204, 40, 52, 255}, 0.42f, 0, 0, true}, {"bar", false, {62, 36, 20, 255}, 0.75f, 0.05f, 82, false},
    {"espresso", false, {168, 90, 30, 255}, 0.78f, 0.05f, 85, false}, {"camomilla", false, {224, 178, 82, 255}, 0.78f, 0.05f, 80, false},
    {"blood_thirst", false, {120, 10, 20, 255}, 0.7f, 0.12f, 37, false}};

const VesselKind* vessel_of(int kind) {
    for (const auto& v : kVessels)
        if (std::string(v.model) == kKinds[kind].model) return &v;
    return nullptr;
}

struct Vessel {
    int body = -1;
    const VesselKind* kind = nullptr;
    sand::Sim sand;
    liquid::Sim liq;
    Mesh mesh{}; // i grani, o la superficie del liquido
    Mesh wall{}; // il liquido contro la parete (si vede attraverso il vetro)
    std::array<float, 32> prof{};
    Vector3 v_prev{0, 0, 0}, acc{0, 0, 0};
    Vector3 g{0, 0, -9.81f}, g_last{0, 0, -9.81f}; // la gravità sentita dalla sabbia, adesso e l'immagine prima
    Matrix rot_prev = MatrixIdentity();
    bool first = true;
    float steam = 0, drops = 0;
    void unload() {
        if (mesh.vaoId) UnloadMesh(mesh);
        if (wall.vaoId) UnloadMesh(wall);
        mesh = {}, wall = {};
    }
};

// I grani come ottaedri (sei vertici, otto facce): le normali dal centro li fanno sembrare sferette alla luce
const Vector3 kOcta[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
Mesh grains_mesh(int n, Color base, unsigned seed) {
    static const int tri[8][3] = {{0, 2, 4}, {2, 1, 4}, {1, 3, 4}, {3, 0, 4}, {2, 0, 5}, {1, 2, 5}, {3, 1, 5}, {0, 3, 5}};
    Mesh m{};
    m.vertexCount = n * 6;
    m.triangleCount = n * 8;
    m.vertices = (float*)MemAlloc(unsigned(n * 6 * 3) * sizeof(float));
    m.normals = (float*)MemAlloc(unsigned(n * 6 * 3) * sizeof(float));
    m.colors = (unsigned char*)MemAlloc(unsigned(n * 6 * 4));
    m.texcoords = (float*)MemAlloc(unsigned(n * 6 * 2) * sizeof(float));
    m.texcoords2 = (float*)MemAlloc(unsigned(n * 6 * 2) * sizeof(float));
    m.tangents = (float*)MemAlloc(unsigned(n * 6 * 4) * sizeof(float));
    m.indices = (unsigned short*)MemAlloc(unsigned(n * 24) * sizeof(unsigned short));
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(0.82f, 1.1f);
    for (int i = 0; i < n; ++i) {
        float k = u(rng);
        Color c{(unsigned char)std::min(255.f, base.r * k), (unsigned char)std::min(255.f, base.g * k), (unsigned char)std::min(255.f, base.b * k), 255};
        for (int v = 0; v < 6; ++v) {
            int q = i * 6 + v;
            m.normals[q * 3] = kOcta[v].x, m.normals[q * 3 + 1] = kOcta[v].y, m.normals[q * 3 + 2] = kOcta[v].z;
            m.colors[q * 4] = c.r, m.colors[q * 4 + 1] = c.g, m.colors[q * 4 + 2] = c.b, m.colors[q * 4 + 3] = 255;
            m.texcoords[q * 2] = 0.12f, m.texcoords[q * 2 + 1] = 0.15f; // poco lucidi
            m.texcoords2[q * 2] = 0, m.texcoords2[q * 2 + 1] = 0;
            m.tangents[q * 4] = 0, m.tangents[q * 4 + 1] = 0, m.tangents[q * 4 + 2] = 0, m.tangents[q * 4 + 3] = -1;
            m.vertices[q * 3] = m.vertices[q * 3 + 1] = m.vertices[q * 3 + 2] = 0;
        }
        for (int t = 0; t < 8; ++t)
            for (int k3 = 0; k3 < 3; ++k3) m.indices[i * 24 + t * 3 + k3] = (unsigned short)(i * 6 + tri[t][k3]);
    }
    UploadMesh(&m, true);
    return m;
}

struct State {
    bool exported = false;
    float t = 0;
    std::vector<Bomb> bombs;
    std::vector<Thing> things; // i pickup tirati fuori dalla HUD
    std::vector<Vessel> vessels; // la sabbia e i liquidi degli item che contengono qualcosa
    int hud_kind = 0;          // quale casella si sta tirando fuori
    int hud_page = 0;          // la pagina della HUD che si vede
    bool auto_hand = false; // la prova: la mano porta da sola una bomba avanti e indietro (per gli screenshot)
    // la bomba presa dalla casella: il modello 3D sotto il puntatore, grande come l'icona e con la sua luce, che cresce
    // mentre esce dalla casella; cresciuto del tutto diventa un corpo fisico tenuto in mano
    bool from_hud = false;
    float grow = 0;
    float hold_dist = 2.0f; // la distanza dell'oggetto tenuto (la rotella)
    // le esplosioni: le particelle, le luci, i frammenti, le bruciature, il tremore e il lampo sullo schermo
    particles::System fx;
    std::vector<Blast> blasts;
    std::vector<Debris> debris;
    std::vector<Vector4> scorch;
    float shake = 0, flash = 0;
    bool demo_cam = false; // le demo di un solo argomento: la camera vicina, un po' dall'alto
    Vector3 demo_pos{0, 0, 0};
    float demo_pitch = 0;
    bool per_pixel = true; // la luce su ogni pixel (L: sui vertici, come nel 2d)
    bool gi = true;        // la luce cotta col path tracing (G: spenta, per confrontare)
};

State& st() {
    static State s;
    return s;
}

void reset() {
    State& s = st();
    world().release();
    for (auto& b : s.bombs) world().remove(b.body), b.tube->unload();
    for (auto& d : s.debris) world().remove(d.body);
    for (auto& t : s.things) world().remove(t.body);
    for (auto& v : s.vessels) v.unload();
    s.fx.clear();
    spawn_props(); // monete, ossa, teschio e catene al loro posto
    State fresh;
    fresh.t = s.t;
    fresh.per_pixel = s.per_pixel;
    fresh.gi = s.gi;
    s = fresh;
}

// I recipienti seguono gli oggetti: uno nuovo per ogni clessidra o tazza nella stanza, via quelli degli oggetti spariti
void sync_vessels(State& s) {
    std::erase_if(s.vessels, [&](Vessel& v) {
        bool alive = std::any_of(s.things.begin(), s.things.end(), [&](const Thing& t) { return t.body == v.body; });
        if (!alive) v.unload();
        return !alive;
    });
    for (const auto& t : s.things) {
        const VesselKind* vk = vessel_of(t.kind);
        if (!vk || t.body < 0 || std::any_of(s.vessels.begin(), s.vessels.end(), [&](const Vessel& v) { return v.body == t.body; })) continue;
        vessel::Profile prof;
        float sz = kKinds[t.kind].size;
        if (!prof.load(app->root + "/assets/models/" + vk->model + ".profile", sz)) continue;
        Vessel V;
        V.body = t.body;
        V.kind = vk;
        for (int i = 0; i < 32; ++i) { // il profilo per lo shader, appena dentro la parete
            float z = prof.z0() + (prof.z1() - prof.z0()) * float(i) / 31;
            V.prof[size_t(i)] = std::max(0.f, prof.radius_at(std::clamp(z, prof.z0() + 1e-4f, prof.z1() - 1e-4f)) - 0.0006f);
        }
        if (vk->sand) {
            // grani di 5,5 mm alla grandezza della clessidra nella stanza: il collo largo cinque grani li lascia scorrere
            V.sand.init(prof, 0.0055f * sz / 0.8f, vk->fill, !vk->rising, unsigned(t.body * 7919 + 13));
            if (!V.sand.ready()) continue;
            V.mesh = grains_mesh(V.sand.count(), vk->color, unsigned(t.body));
        } else {
            V.liq.init(prof, vk->fill, vk->zeta, vk->temp);
            // la superficie: un disco a ventaglio (rifatto a ogni immagine), tagliato dallo shader fuori dal recipiente
            MeshData cap;
            for (int k = 0; k < 48; ++k)
                for (int j = 0; j < 3; ++j) cap.vert({0, 0, 0}, {0, 0, 1}, vk->color, {0.7f, 0.75f}, {7, 0});
            V.mesh = cap.upload();
            // il liquido contro la parete: il dentro del recipiente, appena più stretto, tagliato sopra la superficie
            MeshData wall;
            const auto& P = prof.pts;
            auto at = [&](size_t j, int i) {
                float a = 2 * PI * float(i) / 48, r = std::max(0.f, P[j].x - 0.0008f);
                return Vector3{prof.ax + std::cos(a) * r, prof.ay + std::sin(a) * r, P[j].y};
            };
            auto nrm = [&](size_t j, int i) {
                size_t j0 = j > 0 ? j - 1 : j, j1 = std::min(j + 1, P.size() - 1);
                float dr = P[j1].x - P[j0].x, dz = P[j1].y - P[j0].y;
                float l = std::max(std::sqrt(dr * dr + dz * dz), 1e-6f);
                float a = 2 * PI * float(i) / 48;
                return Vector3{std::cos(a) * dz / l, std::sin(a) * dz / l, -dr / l};
            };
            for (size_t j = 0; j + 1 < P.size(); ++j)
                for (int i = 0; i < 48; ++i) {
                    size_t jj[6] = {j, j, j + 1, j, j + 1, j + 1};
                    int ii[6] = {i, i + 1, i + 1, i, i + 1, i};
                    for (int k = 0; k < 6; ++k) wall.vert(at(jj[k], ii[k]), nrm(jj[k], ii[k]), vk->color, {0.7f, 0.75f}, {7, 0});
                }
            V.wall = wall.upload();
        }
        s.vessels.push_back(V);
    }
}

// Un vettore del mondo nel riferimento di un corpo (la sua rotazione al contrario)
Vector3 to_local(const Matrix& T, Vector3 v) {
    return {T.m0 * v.x + T.m1 * v.y + T.m2 * v.z, T.m4 * v.x + T.m5 * v.y + T.m6 * v.z, T.m8 * v.x + T.m9 * v.y + T.m10 * v.z};
}

// La camera di chi è entrato nella stanza (la stessa del 2d a fine cammino)
Cam room_cam(Rectangle view, Vector2 shake) {
    Cam c;
    c.view = view;
    c.pos = {shake.x * 0.02f, -4.2f + 4.6f + 1.9f, 1.62f + shake.y * 0.02f};
    c.pitch = -0.04f - 0.13f;
    c.fov = 64;
    // STUDIFY_CAM="x,y,z,pitch,yaw": un'altra camera, per gli screenshot (radianti)
    if (const char* e = std::getenv("STUDIFY_CAM")) {
        float x, y, z, p, yw = 0;
        if (std::sscanf(e, "%f,%f,%f,%f,%f", &x, &y, &z, &p, &yw) >= 4) c.pos = {x, y, z}, c.pitch = p, c.yaw = yw;
    }
    return c;
}

// Il pezzo 3D della vista: viewport sul rettangolo, la proiezione della camera, lo z-buffer
struct Pass3D {
    explicit Pass3D(const Cam& c) {
        rlDrawRenderBatchActive();
        float sx = float(GetRenderWidth()) / float(GetScreenWidth()), sy = float(GetRenderHeight()) / float(GetScreenHeight());
        rlViewport(int(c.view.x * sx), int(float(GetRenderHeight()) - (c.view.y + c.view.height) * sy), int(c.view.width * sx), int(c.view.height * sy));
        rlMatrixMode(RL_PROJECTION);
        rlPushMatrix();
        rlLoadIdentity();
        rlMultMatrixf(MatrixToFloat(MatrixPerspective(c.fov * DEG2RAD, c.view.width / c.view.height, 0.05, 80.0)));
        rlMatrixMode(RL_MODELVIEW);
        rlLoadIdentity();
        rlMultMatrixf(MatrixToFloat(MatrixLookAt(c.pos, Vector3Add(c.pos, c.f), c.u)));
        rlEnableDepthTest();
    }
    ~Pass3D() {
        rlDrawRenderBatchActive();
        rlMatrixMode(RL_PROJECTION);
        rlPopMatrix();
        rlMatrixMode(RL_MODELVIEW);
        rlLoadIdentity();
        rlViewport(0, 0, GetRenderWidth(), GetRenderHeight());
        rlDisableDepthTest();
        rlEnableBackfaceCulling();
    }
};

// Le linee sottili: nastri rivolti a chi guarda, larghi almeno un pixel, con la luce del 2d (verso chi guarda)
void draw_ribbons(const std::vector<Ribbon>& rs, const Cam& c, const Lights& L) {
    rlDisableBackfaceCulling();
    rlBegin(RL_TRIANGLES);
    for (const auto& r : rs) {
        Vector3 mid = Vector3Lerp(r.a, r.b, 0.5f);
        Vector3 to_cam = Vector3Subtract(c.pos, mid);
        float d = Vector3Length(to_cam);
        to_cam = Vector3Scale(to_cam, 1 / std::max(d, 0.01f));
        Vector3 side = Vector3CrossProduct(Vector3Subtract(r.b, r.a), to_cam);
        float sl = Vector3Length(side);
        if (sl < 1e-6f) continue;
        float w = std::max(r.w, d / c.focal) / 2;
        side = Vector3Scale(side, w / sl);
        Vector3 lift = Vector3Scale(to_cam, 0.004f); // un soffio verso chi guarda: sopra la faccia su cui sta
        Vector3 a0 = Vector3Add(Vector3Subtract(r.a, side), lift), a1 = Vector3Add(Vector3Add(r.a, side), lift);
        Vector3 b0 = Vector3Add(Vector3Subtract(r.b, side), lift), b1 = Vector3Add(Vector3Add(r.b, side), lift);
        Color col = L.lit(r.c, mid, to_cam);
        rlColor4ub(col.r, col.g, col.b, col.a);
        for (Vector3 v : {a0, a1, b1, a0, b1, b0}) rlVertex3f(v.x, v.y, v.z);
    }
    rlEnd();
    rlEnableBackfaceCulling();
}

// La polvere nella luce delle torce: puntini che galleggiano, nascosti da quello che hanno davanti
void draw_dust(const Cam& c, float t) {
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);
    rlBegin(RL_TRIANGLES);
    rlColor4ub(255, 200, 140, 89);
    for (int i = 0; i < 40; ++i) {
        Rnd D(uint32_t(100 + i));
        float x = D.r(-RW / 2 + 0.5f, RW / 2 - 0.5f), y = D.r(1, RD - 0.5f), z = D.r(0.4f, RH - 0.5f);
        z += std::fmod(t * 0.05f * D.r(0.5f, 1.5f), 1.0f) - 0.5f;
        x += std::sin(t * 0.3f + float(i)) * 0.2f;
        Vector3 p{x, y, z};
        float d = Vector3Distance(p, c.pos);
        float rad = std::max(0.008f, d / c.focal);
        for (int k = 0; k < 10; ++k) { // un dischetto rivolto a chi guarda, come i puntini del 2d
            float a0 = float(k) * 2 * PI / 10, a1 = float(k + 1) * 2 * PI / 10;
            Vector3 q0 = Vector3Add(p, Vector3Add(Vector3Scale(c.r, std::cos(a0) * rad), Vector3Scale(c.u, std::sin(a0) * rad)));
            Vector3 q1 = Vector3Add(p, Vector3Add(Vector3Scale(c.r, std::cos(a1) * rad), Vector3Scale(c.u, std::sin(a1) * rad)));
            rlVertex3f(p.x, p.y, p.z), rlVertex3f(q0.x, q0.y, q0.z), rlVertex3f(q1.x, q1.y, q1.z);
        }
    }
    rlEnd();
    rlDrawRenderBatchActive();
    EndBlendMode();
    rlEnableDepthMask();
}

// La fiamma di una torcia e il suo alone, disegnati sopra la scena come nel 2d
void draw_flame(Vector2 s, float k, float t, float seed) {
    float f = 0.85f + 0.15f * std::sin(t * 13 + seed) * std::sin(t * 7.3f + seed * 2);
    BeginBlendMode(BLEND_ADDITIVE);
    DrawCircleGradient({float(s.x), float(s.y)}, std::min(k * 0.7f * f, 160.f), Fade(Color{255, 140, 50, 255}, 0.35f), Fade(Color{255, 120, 40, 255}, 0));
    for (int i = 0; i < 3; ++i) { // tre lingue di fuoco, dal rosso al giallo
        float w = k * (0.12f - 0.03f * float(i)) * f, h = k * (0.36f - 0.07f * float(i)) * f;
        float sway = std::sin(t * 9 + float(i) + seed) * k * 0.025f;
        Color c = i == 0 ? Color{255, 110, 30, 220} : i == 1 ? Color{255, 180, 60, 230} : Color{255, 245, 190, 255};
        DrawEllipse(int(s.x), int(s.y), w, w * 0.9f, c);
        ui::triangle({s.x - w, s.y}, {s.x + w, s.y}, {s.x + sway, s.y - h}, c);
    }
    EndBlendMode();
}


// Un'esplosione nel punto at. Si adatta a quello che ha intorno: prima si guarda intorno con dei raggi (pavimento, muri,
// soffitto, altri oggetti) e poi: il fuoco si ferma sulle superfici vicine e ci scivola sopra (a terra mezza sfera, contro
// un muro si allarga sul muro, in aria una sfera), il fumo sale e si spande sotto il soffitto, dal pavimento vicino si
// alza un anello di polvere, dalle superfici vicine saltano schegge di pietra, il guscio della bomba si rompe in pezzi di
// metallo; l'onda d'urto spinge i corpi intorno (e fa esplodere le bombe vicine); restano le bruciature e i frammenti
template <class Rng>
void explode(Vector3 at, float cam_dist, Rng&& rnd) {
    State& s = st();
    physics::World& W = world();
    // intorno: 42 raggi, a sfera
    struct Hit {
        Vector3 dir, p, n;
        float d;
    };
    std::vector<Hit> hits;
    const float reach = 4.4f;
    for (int i = 0; i < 42; ++i) {
        float z = 1 - 2 * (float(i) + 0.5f) / 42.f, ph = float(i) * 2.39996f, rr = std::sqrt(std::max(0.f, 1 - z * z));
        Vector3 d{rr * std::cos(ph), rr * std::sin(ph), z};
        Vector3 p, n;
        if (W.raycast(at, d, reach, &p, &n)) hits.push_back({d, p, n, Vector3Distance(at, p)});
    }
    auto distance_along = [&](Vector3 d, Vector3* n) { // la superficie più vicina in quella direzione (tra i raggi)
        float best = 1e9f;
        for (const auto& h : hits)
            if (Vector3DotProduct(h.dir, d) > 0.93f && h.d < best) best = h.d, *n = h.n;
        return best;
    };
    Vector3 dn;
    float ground = distance_along({0, 0, -1}, &dn); // l'altezza dal pavimento
    auto rand_dir = [&] {
        float z = rnd(-1, 1), ph = rnd(0, 2 * PI), rr = std::sqrt(std::max(0.f, 1 - z * z));
        return Vector3{rr * std::cos(ph), rr * std::sin(ph), z};
    };
    // il fuoco: palle che si gonfiano e salgono; dove c'è una superficie vicina si fermano lì e scivolano lungo di lei
    const float fire_r = 2.2f;
    for (int i = 0; i < 170; ++i) {
        Vector3 d = rand_dir();
        Vector3 n{0, 0, 1};
        float wall = distance_along(d, &n);
        float drag = 6.f;
        float travel = rnd(0.35f, 1.0f) * fire_r; // quanto va lontano (con la resistenza: v0 / k)
        Vector3 v;
        if (wall < travel + 0.15f) {
            // contro la superficie: arriva fin lì, il resto lo spende scivolando sulla superficie
            Vector3 along = Vector3Subtract(d, Vector3Scale(n, Vector3DotProduct(d, n)));
            if (Vector3Length(along) < 0.1f) along = Vector3Normalize(Vector3CrossProduct(n, rand_dir()));
            along = Vector3Normalize(along);
            v = Vector3Add(Vector3Scale(d, std::max(0.f, wall - 0.12f) * drag), Vector3Scale(along, (travel - wall + 0.25f) * drag * 1.2f));
        } else {
            v = Vector3Scale(d, travel * drag);
        }
        particles::Particle p;
        p.kind = particles::Kind::Fire;
        p.x = Vector3Add(at, Vector3Scale(d, rnd(0, 0.12f)));
        p.v = v, p.drag = drag, p.accel = {0, 0, rnd(1.5f, 3.5f)};
        p.life = rnd(0.55f, 1.15f), p.size0 = rnd(0.5f, 0.9f), p.size1 = rnd(1.8f, 3.2f);
        p.rot = rnd(0, 6.28f), p.spin = rnd(-2, 2);
        p.c0 = rnd(0, 1) < 0.35f ? Color{255, 250, 225, 255} : Color{255, 214, 120, 235};
        p.c1 = Color{190, 50, 15, 0};
        s.fx.add(p);
    }
    // il fumo: dal fuoco, scuro, sale e si allarga; sotto il soffitto si ferma e scorre
    for (int i = 0; i < 55; ++i) {
        Vector3 d = rand_dir();
        if (ground < 1.5f && d.z < 0) d.z = -d.z * 0.3f; // a terra il fumo non va sotto
        particles::Particle p;
        p.kind = particles::Kind::Smoke;
        p.x = Vector3Add(at, Vector3Scale(d, rnd(0.2f, 1.2f)));
        p.v = Vector3Add(Vector3Scale(d, rnd(1.6f, 5.6f)), {0, 0, rnd(0.4f, 2.0f)});
        p.drag = 1.1f, p.accel = {0, 0, rnd(0.5f, 1.1f)}, p.bounce = 0;
        p.life = rnd(4.f, 8.f), p.size0 = rnd(0.8f, 1.6f), p.size1 = rnd(3.6f, 6.4f);
        p.rot = rnd(0, 6.28f), p.spin = rnd(-0.4f, 0.4f);
        unsigned char g = (unsigned char)rnd(38, 70);
        p.c0 = Color{g, (unsigned char)(g * 0.93f), (unsigned char)(g * 0.88f), 215};
        p.c1 = Color{(unsigned char)(g + 30), (unsigned char)(g + 28), (unsigned char)(g + 26), 0};
        s.fx.add(p);
    }
    // le scintille: volano, cadono, rimbalzano
    for (int i = 0; i < 70; ++i) {
        Vector3 d = rand_dir();
        d.z = std::fabs(d.z) * 0.8f + 0.2f;
        particles::Particle p;
        p.kind = particles::Kind::Spark;
        p.x = at;
        p.v = Vector3Scale(Vector3Normalize(d), rnd(3.5f, 11.f));
        p.drag = 0.35f, p.accel = {0, 0, -9.81f}, p.bounce = 0.45f;
        p.life = rnd(0.7f, 1.9f), p.size0 = p.size1 = rnd(0.018f, 0.032f);
        p.c0 = Color{255, 236, 170, 255}, p.c1 = Color{255, 110, 30, 180};
        s.fx.add(p);
    }
    // vicino al pavimento: un anello di polvere radente
    if (ground < 2.8f) {
        float k = 1 - ground / 2.8f;
        for (int i = 0; i < int(40 * k) + 8; ++i) {
            float a = rnd(0, 2 * PI);
            Vector3 d{std::cos(a), std::sin(a), 0};
            particles::Particle p;
            p.kind = particles::Kind::Dust;
            p.x = {at.x + d.x * 0.25f, at.y + d.y * 0.25f, 0.12f};
            p.v = Vector3Add(Vector3Scale(d, rnd(6.f, 14.f) * (0.5f + k)), {0, 0, rnd(0.2f, 1.2f)});
            p.drag = 2.6f, p.accel = {0, 0, 0.25f};
            p.life = rnd(1.6f, 3.2f), p.size0 = rnd(0.25f, 0.45f), p.size1 = rnd(1.0f, 1.8f);
            p.rot = rnd(0, 6.28f), p.spin = rnd(-1, 1);
            p.c0 = Color{128, 116, 104, 170}, p.c1 = Color{110, 102, 96, 0};
            s.fx.add(p);
        }
    }
    // l'onda d'urto sui corpi intorno, e le bombe vicine esplodono a catena
    W.blast(at, 7.6f, 25.5f, 22.f); // il doppio più larga, il 50% più forte
    statue().damage(W, at, 2100.f, -1, s.fx, rnd);                          // la statua: si rompe quello che non regge
    for (auto& b : s.bombs) {
        float dist = Vector3Distance(Vector3Transform({-0.03f, 0, -0.08f}, bomb_matrix(b, false)), at);
        if (dist < 3.8f) b.lit = std::max(b.lit, kFuseTime - (0.12f + dist * 0.08f));
    }
    // il guscio della bomba: pezzi di metallo scuro
    auto add_debris = [&](Vector3 p, Vector3 v, Vector3 half, Color col, float mass, float restitution) {
        Debris d;
        d.half = half, d.col = col;
        d.body = W.add_box(p, QuaternionFromEuler(rnd(0, 6.28f), rnd(0, 6.28f), rnd(0, 6.28f)), half, mass, 0.6f, restitution);
        W.set_velocity(d.body, v, {rnd(-20, 20), rnd(-20, 20), rnd(-20, 20)});
        s.debris.push_back(d);
    };
    for (int i = 0; i < 12; ++i) {
        Vector3 d = rand_dir();
        add_debris(Vector3Add(at, Vector3Scale(d, 0.2f)), Vector3Scale(d, rnd(5.f, 11.f)), {rnd(0.025f, 0.045f), rnd(0.02f, 0.04f), rnd(0.006f, 0.01f)},
                   Color{(unsigned char)rnd(36, 52), 34, (unsigned char)rnd(38, 48), 255}, 0.05f, 0.25f);
    }
    // le schegge di pietra dalle superfici vicine: più sono vicine, più ne saltano
    int chips = 0;
    for (const auto& h : hits) {
        if (h.d > 2.2f || chips > 40) continue;
        int n = int((2.2f - h.d) * 2.0f) + (rnd(0, 1) < 0.4f ? 1 : 0);
        bool floor = h.n.z > 0.7f;
        for (int k = 0; k < n; ++k, ++chips) {
            Vector3 v = Vector3Add(Vector3Scale(h.n, rnd(2.f, 5.5f)), Vector3Add(Vector3Scale(rand_dir(), 1.4f), {0, 0, rnd(0.5f, 2.f)}));
            Color col = floor ? Color{(unsigned char)rnd(86, 116), (unsigned char)rnd(80, 108), (unsigned char)rnd(82, 110), 255}
                              : Color{(unsigned char)rnd(80, 108), (unsigned char)rnd(74, 100), (unsigned char)rnd(78, 104), 255};
            add_debris(Vector3Add(h.p, Vector3Scale(h.n, 0.05f)), v, {rnd(0.015f, 0.04f), rnd(0.012f, 0.035f), rnd(0.01f, 0.025f)}, col, 0.04f, 0.2f);
        }
    }
    while (s.debris.size() > 160) W.remove(s.debris.front().body), s.debris.erase(s.debris.begin()); // i più vecchi se ne vanno
    // il segno: la bruciatura, dove c'era l'esplosione (lo shader la mette sulle superfici vicine)
    s.scorch.push_back({at.x, at.y, at.z, 2.6f});
    if (s.scorch.size() > 12) s.scorch.erase(s.scorch.begin());
    // la luce, il tremore, il lampo, il suono
    s.blasts.push_back({at, 0});
    s.shake = std::max(s.shake, 2.0f * std::exp(-cam_dist / 7.f));
    s.flash = std::max(s.flash, std::exp(-cam_dist / 7.f));
    PlaySound(app->snd.boom);
}

} // namespace

void preview_demo(int test, int state) {
    (void)test;
    reset();
    State& s = st();
    // 1: quattro bombe lanciate nella stanza (rimbalzano, rotolano, si fermano); 20 in poi: la luce sui vertici;
    // 40 in poi: senza la luce cotta
    if (state % 20 >= 1) {
        struct Throw {
            Vector3 p, v, w;
        };
        for (const Throw& t : {Throw{{0.6f, 3.4f, 1.6f}, {0.3f, 1.2f, 1.0f}, {2, 0, 1}}, Throw{{-1.5f, 4.0f, 1.8f}, {-0.4f, 2.6f, 0.5f}, {0, 3, 0}},
                               Throw{{1.5f, 4.5f, 2.0f}, {0.6f, 4.0f, 0.0f}, {-3, 0, 2}}, Throw{{-0.3f, 3.6f, 1.3f}, {0.0f, 1.0f, 2.0f}, {1, 1, 0}}}) {
            Bomb b = make_bomb(t.p, QuaternionFromEuler(0.3f, 0, t.p.x));
            world().set_velocity(b.body, t.v, t.w);
            s.bombs.push_back(b);
        }
    }
    // 2: una bomba presa per il tappo, che la mano porta avanti e indietro da sola
    if (state % 20 == 2) {
        for (auto& b : s.bombs) world().remove(b.body), b.tube->unload();
        s.bombs.clear();
        s.auto_hand = true;
    }
    // 3: due bombe a terra vicino al muro di sinistra, la prima a un soffio dall'esplosione (la seconda esplode a catena)
    if (state % 20 == 3) {
        for (auto& b : s.bombs) world().remove(b.body), b.tube->unload();
        s.bombs.clear();
        Bomb a = make_bomb({-0.7f, 6.0f, 0.42f}, QuaternionIdentity());
        a.lit = kFuseTime - 0.15f;
        Bomb b = make_bomb({0.5f, 6.4f, 0.42f}, QuaternionFromEuler(0, 0, 0.8f));
        b.lit = 1.0f;
        s.bombs.push_back(a), s.bombs.push_back(b);
    }
    // 4: una bomba in aria vicino al muro di fondo, che esplode cadendo (il fuoco si schiaccia sul muro, il segno resta lì)
    if (state % 20 == 4) {
        for (auto& b : s.bombs) world().remove(b.body), b.tube->unload();
        s.bombs.clear();
        Bomb a = make_bomb({0.9f, RD - 0.6f, 1.9f}, QuaternionIdentity());
        a.lit = kFuseTime - 0.15f;
        s.bombs.push_back(a);
    }
    // 5: una bomba sul basamento davanti al drago, a un soffio dall'esplosione
    if (state % 20 == 5) {
        for (auto& b : s.bombs) world().remove(b.body), b.tube->unload();
        s.bombs.clear();
        Bomb a = make_bomb({0.35f, RD - 2.0f - 0.85f, 0.95f}, QuaternionIdentity());
        a.lit = kFuseTime - 0.25f;
        s.bombs.push_back(a);
    }
    // 6: un esemplare di ogni pickup, lasciati cadere in due file davanti alla camera
    if (state % 20 == 6) {
        for (auto& b : s.bombs) world().remove(b.body), b.tube->unload();
        s.bombs.clear();
        for (int k = 1; k < kPickupCount; ++k) {
            int i = k - 1;
            float x = -2.0f + float(i % 5) * 1.0f, y = 5.4f + float(i / 5) * 1.6f;
            Thing t = make_thing(k, {x, y, 0.9f}, QuaternionFromAxisAngle({1, 0, 0}, -0.17f));
            if (t.body >= 0) s.things.push_back(t);
        }
    }
    // 8, 9, 10: soltanto la fiamma eterna; le tre clessidre con la sabbia vera; le tazze e la coppa col liquido vero
    auto only = [&](std::initializer_list<std::pair<const char*, Vector3>> items) {
        for (auto& b : s.bombs) world().remove(b.body), b.tube->unload();
        s.bombs.clear();
        for (const auto& [model, at] : items)
            for (int k = 0; k < kKindCount; ++k)
                if (std::string(kKinds[k].model) == model) {
                    Thing t = make_thing(k, at, QuaternionIdentity());
                    if (t.body >= 0) s.things.push_back(t);
                }
    };
    if (state % 20 == 8) {
        only({{"fiamma_eterna", {0, 4.0f, 0.48f}}});
        s.demo_cam = true, s.demo_pos = {0, 2.7f, 0.95f}, s.demo_pitch = -0.2f;
    }
    if (state % 20 == 9) {
        only({{"clessidra", {-0.75f, 4.2f, 0.38f}}, {"redenzione", {0, 4.2f, 0.4f}}, {"false_redemption", {0.75f, 4.2f, 0.38f}}});
        s.demo_cam = true, s.demo_pos = {0, 2.45f, 0.75f}, s.demo_pitch = -0.08f;
    }
    if (state % 20 == 10) {
        only({{"bar", {-0.75f, 4.0f, 0.17f}}, {"espresso", {-0.25f, 4.0f, 0.17f}}, {"camomilla", {0.25f, 4.0f, 0.21f}}, {"blood_thirst", {0.78f, 4.0f, 0.32f}}});
        s.demo_cam = true, s.demo_pos = {0, 2.7f, 1.05f}, s.demo_pitch = -0.42f;
    }
    // 7: tutti gli item, lasciati cadere a file di otto nella stanza
    if (state % 20 == 7) {
        for (auto& b : s.bombs) world().remove(b.body), b.tube->unload();
        s.bombs.clear();
        for (int k = kPickupCount; k < kKindCount; ++k) {
            int i = k - kPickupCount;
            float x = -3.5f + float(i % 8) * 1.0f, y = 3.4f + float(i / 8) * 1.15f;
            Thing t = make_thing(k, {x, y, 0.9f + 0.15f * float(i % 3)}, QuaternionFromAxisAngle({1, 0, 0}, -0.17f));
            if (t.body >= 0) s.things.push_back(t);
        }
    }
    s.per_pixel = state < 20;
    s.gi = state < 40;
}

// ---------------------------------------------------------------- la pagina

void draw_preview(double now) {
    (void)now;
    State& s = st();
    float W = app_width(), H = float(GetScreenHeight());
    float dt = std::min(GetFrameTime(), 1 / 30.f);
    s.t += dt;
    Vector2 m = GetMousePosition();
    // STUDIFY_EXPORT_ICON: le icone a 512 px su fondo trasparente, per rifarle in Blender. Un file .png: la bomba; una
    // cartella: tutte le icone dei pickup (cuore.png, chiave.png, ...)
    if (const char* path = std::getenv("STUDIFY_EXPORT_ICON"); path && !s.exported) {
        s.exported = true;
        auto save = [](const Offer& o, const std::string& file) {
            RenderTexture2D rt = LoadRenderTexture(512, 512);
            BeginTextureMode(rt);
            ClearBackground(BLANK);
            // l'alfa si somma (sopra un pixel pieno resta pieno): i riflessi semitrasparenti non bucano l'immagine
            rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_FUNC_ADD);
            BeginBlendMode(BLEND_CUSTOM_SEPARATE);
            draw_goods_icon(o, {256, 256}, 512, 0);
            EndBlendMode();
            EndTextureMode();
            Image img = LoadImageFromTexture(rt.texture);
            ImageFlipVertical(&img);
            ExportImage(img, file.c_str());
            UnloadImage(img);
            UnloadRenderTexture(rt);
        };
        std::string pth = path;
        if (pth.size() > 4 && pth.substr(pth.size() - 4) == ".png") {
            save(Offer{Goods::Bomb, "", 1, 0, false}, pth);
        } else {
            struct G {
                Goods g;
                int amount;
                const char* name;
            };
            for (const G& g : {G{Goods::Heart, 1, "cuore"}, G{Goods::Key, 1, "chiave"}, G{Goods::Bomb, 1, "bomba"}, G{Goods::Battery, 1, "batteria"},
                               G{Goods::Token, 1, "token"}, G{Goods::Megatoken, 1, "megatoken"}, G{Goods::Score, 1, "score"}, G{Goods::Coins, 1, "moneta"},
                               G{Goods::Coins, 12, "monete"}, G{Goods::Sack, 1, "sacco"}, G{Goods::Chest, 1, "forziere"}, G{Goods::Vault, 1, "cassaforte"}})
                save(Offer{g.g, "", g.amount, 0, false}, pth + "/" + g.name + ".png");
            // e gli item, in item_<id>.png
            for (const char* id : {"clessidra", "dado", "orologio", "mappa", "scudo", "salvadanaio", "sconto", "bar", "espresso", "amaca", "calamita", "pane", "zaino", "bussola", "gomma", "piede_porco", "campanello", "cuffie", "camomilla", "cuscino", "lente", "mazzo_chiavi", "abaco", "caricabatterie", "rosario", "aureola", "piuma", "pace_eterna", "holy_mantle", "eucarestia", "golden_requiem", "redenzione", "d6", "quadrifoglio", "more_options", "void", "esc_key", "patto_sangue", "corno", "occhio_diavolo", "sigillo", "zoccolo", "blood_thirst", "false_redemption", "king_crimson", "teschio_oro", "anello_patto", "fiamma_eterna"})
                save(Offer{Goods::Item, id, 1, 0, false}, pth + "/item_" + id + ".png");
        }
    }
    if (IsKeyPressed(KEY_L)) s.per_pixel = !s.per_pixel;
    if (IsKeyPressed(KEY_G)) s.gi = !s.gi;
    draw_title("TEST NEW FEATURE", std::string(s.gi ? "path tracing: luce cotta, " : "luce cotta spenta, ") +
                                       (s.per_pixel ? "ombre delle torce, luce su ogni pixel" : "luce sui vertici come nel 2d"));
    if (btn({W - 220, 30, 190, 50}, "< DEBUG", true, col::panel_hi, 20) || back_pressed()) {
        go(Screen::Debug);
        return;
    }
    float lx = 24, ly = 120;
    btn({lx, ly, 300, 48}, "La bomba 3D", true, col::gold, 18);
    ly += 58;
    ui::text_wrapped("Tira fuori la bomba, un pickup o un item da una casella in alto (Tab o la rotella sulle caselle: le pagine degli "
                     "item). Clic sinistro su qualunque oggetto che si muove per "
                     "prenderlo; la rotella lo avvicina e lo allontana; lascialo mentre lo muovi per lanciarlo. Tasto destro: il colpo (anche "
                     "su un oggetto che non tieni). Il peso conta: la cassaforte la trascini soltanto. La bomba esplode dopo 5 s. "
                     "G: luce cotta accesa o spenta; L: luce su ogni pixel o sui vertici come nel 2d.",
                     lx, ly + 10, 300, 16, col::dim, 16);
    if (btn({lx, H - 70, 300, 46}, "RICOMINCIA LA PROVA", true, col::panel_hi, 16)) reset();

    Rectangle view{344, 110, W - 364, H - 130};
    bool inside = CheckCollisionPointRec(m, view);
    DrawRectangleRec(view, Color{6, 5, 6, 255});
    s.shake *= std::exp(-dt * 4.f), s.flash *= std::exp(-dt * 9.f);
    Cam c = room_cam(view, {std::sin(s.t * 71.f) * s.shake * 6.f, std::cos(s.t * 63.f) * s.shake * 6.f});
    if (s.demo_cam && !std::getenv("STUDIFY_CAM")) c.pos = s.demo_pos, c.pitch = s.demo_pitch;
    c.setup();

    // la stanza, costruita una volta: fine (i quadrilateri a pezzi di 18 cm, per la luce cotta) per vederla, grossa per le
    // ombre; la luce cotta si calcola in sottofondo (per gli screenshot subito, aspettando)
    static Builder crypt, coarse;
    static Mesh crypt_solid{}, crypt_sided{}, coarse_solid{}, coarse_sided{};
    static bool built = false, gi_uploaded = false;
    static Bake bake;
    if (!built) {
        crypt.max_edge = 0.18f;
        build_crypt(crypt);
        build_crypt(coarse);
        crypt_solid = crypt.solid.upload();
        if (crypt.sided.count() > 0) crypt_sided = crypt.sided.upload();
        coarse_solid = coarse.solid.upload();
        if (coarse.sided.count() > 0) coarse_sided = coarse.sided.upload();
        bake.start(crypt.solid, crypt.sided);
        if (std::getenv("STUDIFY_SHOT")) bake.th.join();
        built = true;
    }
    if (bake.done && !gi_uploaded) {
        if (bake.th.joinable()) bake.th.join();
        UpdateMeshBuffer(crypt_solid, RL_DEFAULT_SHADER_ATTRIB_LOCATION_TANGENT, bake.tan_solid.data(), int(bake.tan_solid.size() * sizeof(float)), 0);
        if (crypt.sided.count() > 0)
            UpdateMeshBuffer(crypt_sided, RL_DEFAULT_SHADER_ATTRIB_LOCATION_TANGENT, bake.tan_sided.data(), int(bake.tan_sided.size() * sizeof(float)), 0);
        gi_uploaded = true;
    }
    if (props().empty()) spawn_props();
    Renderer& R = renderer();
    const Model* bomb = game_model("bomba");

    // le caselle della HUD: ogni modello visto di fronte, con i colori dell'icona; disegnato una volta in una texture
    static std::array<RenderTexture2D, kKindCount> hud_rt{};
    shadows(); // prima: preparare le mappe d'ombra cambia il framebuffer attivo, e la texture della HUD resterebbe vuota
    for (int k = page_first(s.hud_page); k < page_end(s.hud_page); ++k) { // solo quelle della pagina, quando si vedono
        const Model* M = game_model(kKinds[k].model);
        if (!M || hud_rt[size_t(k)].id) continue;
        RenderTexture2D& rt = hud_rt[size_t(k)];
        rt = LoadRenderTexture(256, 256);
        BeginTextureMode(rt);
        ClearBackground(BLANK);
        rlDrawRenderBatchActive();
        rlMatrixMode(RL_PROJECTION);
        rlPushMatrix();
        rlLoadIdentity();
        rlMultMatrixf(MatrixToFloat(MatrixOrtho(-0.55, 0.55, -0.55, 0.55, 0.01, 100.0)));
        rlMatrixMode(RL_MODELVIEW);
        rlLoadIdentity();
        rlMultMatrixf(MatrixToFloat(MatrixLookAt({0, -50, 0}, {0, 0, 0}, {0, 0, 1})));
        rlEnableDepthTest();
        rlEnableBackfaceCulling();
        Lights none;
        none.fog_k = 0; // nella HUD niente buio della distanza
        std::array<int, 8> no_shadow;
        no_shadow.fill(-1);
        R.set_lights(none, {0, -50, 0}, true, no_shadow, shadows());
        R.set_time(0);
        R.set_hud(1);
        DrawMesh(M->all, R.mat, MatrixIdentity());
        if (M->glass.vertexCount) {
            rlDrawRenderBatchActive();
            rlDisableDepthMask();
            BeginBlendMode(BLEND_ALPHA);
            DrawMesh(M->glass, R.mat, MatrixIdentity());
            EndBlendMode();
            rlEnableDepthMask();
        }
        rlDrawRenderBatchActive();
        R.set_hud(0);
        rlDisableDepthTest();
        rlMatrixMode(RL_PROJECTION);
        rlPopMatrix();
        rlMatrixMode(RL_MODELVIEW);
        rlLoadIdentity();
        EndTextureMode();
        GenTextureMipmaps(&rt.texture);
        SetTextureFilter(rt.texture, TEXTURE_FILTER_TRILINEAR);
    }

    // la presa, come nei giochi in prima persona: clic sinistro su un oggetto che si muove (qualunque: pickup, bombe, monete,
    // ossa, maglie delle catene, pezzi della statua) e lo si tiene alla distanza a cui lo si è preso, sul raggio del
    // puntatore; la rotella lo avvicina e lo allontana. Lo tiene una forza limitata: il peso conta. Lasciato va con la
    // velocità che ha (il lancio); col tasto destro il colpo, un impulso lungo il raggio (anche senza tenerlo)
    physics::World& PW = world();
    // le caselle (strette quanto serve perché una pagina stia nella vista), e quanto è grande il modello dentro
    const float slot_gap = 6, slot_w = std::min(62.f, (view.width - 24) / float(kItemsPerPage) - slot_gap), hud_px = slot_w * 0.65f;
    auto slot_of = [&](int k) {
        float i = float(k - page_first(page_of(k)));
        return Rectangle{view.x + 12 + i * (slot_w + slot_gap), view.y + 12, slot_w, slot_w};
    };
    // le pagine: Tab, o la rotella sopra le caselle
    Rectangle hud_row{view.x + 6, view.y + 6, float(kItemsPerPage) * (slot_w + slot_gap) + 12, slot_w + 12};
    bool over_hud = CheckCollisionPointRec(m, hud_row);
    static bool page_env = false; // STUDIFY_HUD_PAGE=n: la HUD parte dalla pagina n (per gli screenshot)
    if (const char* e = std::getenv("STUDIFY_HUD_PAGE"); e && !page_env) page_env = true, s.hud_page = std::clamp(std::atoi(e), 0, kHudPages - 1);
    if (!s.from_hud) {
        int turn = IsKeyPressed(KEY_TAB) ? (IsKeyDown(KEY_LEFT_SHIFT) ? -1 : 1) : 0;
        if (over_hud && PW.held() < 0) {
            float w = GetMouseWheelMove();
            turn += w < 0 ? 1 : w > 0 ? -1 : 0;
        }
        s.hud_page = (s.hud_page + turn + kHudPages) % kHudPages;
    }
    int slot_hover = -1;
    if (PW.held() < 0 && !s.from_hud)
        for (int k = page_first(s.hud_page); k < page_end(s.hud_page); ++k)
            if (CheckCollisionPointRec(m, slot_of(k))) slot_hover = k;
    Rectangle slot = slot_of(s.hud_kind);
    Vector2 slot_c{slot.x + slot_w / 2, slot.y + slot_w / 2 - 6};
    auto screen_dir = [&](Vector2 sp) {
        float x = (sp.x - c.cx) / c.focal, y = -(sp.y - c.cy) / c.focal;
        return Vector3Normalize(Vector3Add(Vector3Add(c.f, Vector3Scale(c.r, x)), Vector3Scale(c.u, y)));
    };
    auto hold_point = [&](Vector2 sp) { // il punto della mano: sul raggio, alla distanza scelta, dentro la stanza
        Vector3 p = Vector3Add(c.pos, Vector3Scale(screen_dir(sp), s.hold_dist));
        p.x = std::clamp(p.x, -RW / 2 + 0.45f, RW / 2 - 0.45f);
        p.y = std::clamp(p.y, 0.6f, RD - 0.45f);
        p.z = std::clamp(p.z, 0.2f, RH - 0.35f);
        return p;
    };
    const Vector3 body_center{-0.03f, 0, -0.08f}; // la bomba: il centro del corpo nel modello
    Quaternion facing = QuaternionFromAxisAngle({1, 0, 0}, c.pitch); // girata verso chi guarda, come nell'icona
    if (inside && !s.from_hud && !(over_hud && PW.held() < 0)) s.hold_dist = std::clamp(s.hold_dist + GetMouseWheelMove() * 0.3f, 0.9f, 9.0f);
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && PW.held() < 0 && !s.from_hud) {
        if (slot_hover >= 0) {
            s.from_hud = true, s.grow = 0, s.hud_kind = slot_hover, s.hold_dist = 2.0f;
        } else if (inside) {
            Vector3 hit;
            int id = PW.pick(c.mouse_ray(), 40, &hit);
            if (id >= 0 && PW.is_dynamic(id)) {
                s.hold_dist = std::clamp(Vector3Distance(c.pos, hit), 0.9f, 9.0f);
                PW.grab(id, hold_point(m));
            }
        }
    }
    // il colpo, col tasto destro: all'oggetto tenuto (lasciandolo) o a quello sotto il puntatore
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) && inside && !s.from_hud) {
        Ray r = c.mouse_ray();
        const float J = 55.f;
        if (PW.held() >= 0) {
            int id = PW.held();
            PW.release();
            Matrix T = PW.transform(id, false);
            PW.punt(id, r.direction, J, {T.m12, T.m13, T.m14});
            PlaySound(app->snd.click);
        } else {
            Vector3 hit;
            int id = PW.pick(r, 12, &hit);
            if (id >= 0 && PW.is_dynamic(id)) PW.punt(id, r.direction, J, hit), PlaySound(app->snd.click);
        }
    }
    // dalla casella: cresce con la distanza dalla casella, sul raggio del puntatore alla distanza della mano
    Matrix hud_tr = MatrixIdentity();
    if (s.from_hud) {
        float g = std::clamp(Vector2Distance(m, slot_c) / 220.f, 0.f, 1.f);
        s.grow = g * g * (3 - 2 * g);
        Vector3 d = screen_dir(m);
        float depth = s.hold_dist * Vector3DotProduct(d, c.f);
        // grande come l'icona nella casella (hud_px per 1.1 del modello), poi la grandezza vera
        const PickupKind& K = kKinds[s.hud_kind];
        Vector3 bc = s.hud_kind == 0 ? body_center : Vector3{0, 0, 0};
        float s0 = hud_px * depth / (1.1f * K.size * c.focal);
        float sc = K.size * (s0 + (1 - s0) * s.grow);
        Vector3 cen = Vector3Transform(Vector3Scale(bc, sc), QuaternionToMatrix(facing));
        Vector3 at = Vector3Subtract(Vector3Add(c.pos, Vector3Scale(d, s.hold_dist)), Vector3Scale(cen, s.grow)); // poi il centro sul raggio
        hud_tr = MatrixMultiply(MatrixMultiply(MatrixScale(sc, sc, sc), QuaternionToMatrix(facing)), MatrixTranslate(at.x, at.y, at.z));
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && s.grow < 0.999f) s.from_hud = false; // lasciata prima: torna nella casella
        else if (s.grow >= 0.999f) {
            if (s.hud_kind == 0) {
                Bomb b = make_bomb({hud_tr.m12, hud_tr.m13, hud_tr.m14}, facing);
                s.bombs.push_back(b);
                if (s.bombs.size() > 6) PW.remove(s.bombs.front().body), s.bombs.front().tube->unload(), s.bombs.erase(s.bombs.begin());
                PW.grab(b.body, hold_point(m));
            } else {
                Thing t = make_thing(s.hud_kind, {hud_tr.m12, hud_tr.m13, hud_tr.m14}, facing);
                if (t.body >= 0) {
                    s.things.push_back(t);
                    if (s.things.size() > 24) PW.remove(s.things.front().body), s.things.erase(s.things.begin());
                    PW.grab(t.body, hold_point(m));
                }
            }
            s.from_hud = false;
        }
    }
    if (s.auto_hand) {
        Vector2 sp{view.x + view.width * (0.5f + 0.3f * std::sin(s.t * 3.2f)), view.y + view.height * 0.62f};
        if (s.bombs.empty()) {
            Bomb b = make_bomb(Vector3Subtract(hold_point(sp), Vector3Scale(body_center, kBombSize)), facing);
            s.bombs.push_back(b);
            PW.grab(b.body, hold_point(sp));
        }
        PW.hand_to(hold_point(sp));
    } else if (PW.held() >= 0) {
        PW.hand_to(hold_point(m));
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) PW.release(); // va con la velocità che ha: il lancio
    }
    // la fisica: i passi fissi, e dopo ognuno le micce
    PW.step(dt, [&](float h) {
        for (auto& b : s.bombs) {
            Matrix tr = bomb_matrix(b, false);
            if (!b.fuse.ready) b.fuse.init(tr, kBombSize);
            b.fuse.step(tr, h);
        }
    });
    for (auto& b : s.bombs)
        if (PW.take_impact(b.body) > 1.3f) PlaySound(app->snd.click);
    // le micce accese: bruciano, fanno scintille dove arriva il fuoco; a tempo la bomba esplode (anche in mano)
    {
        auto rnd = [](float a, float b) { return a + (b - a) * float(GetRandomValue(0, 100000)) / 100000.f; };
        for (auto& b : s.bombs) {
            b.lit += dt;
            if (!b.fuse.ready) continue;
            Vector3 fp = fuse_point(b, fuse_end(b), 1);
            for (int k = 0; k < 2; ++k) {
                particles::Particle e;
                e.kind = particles::Kind::Ember;
                e.x = fp;
                e.v = {rnd(-0.9f, 0.9f), rnd(-0.9f, 0.9f), rnd(0.3f, 1.6f)};
                e.drag = 1.5f, e.accel = {0, 0, -4.f}, e.bounce = 0.3f;
                e.life = rnd(0.2f, 0.45f), e.size0 = 0.035f, e.size1 = 0.01f;
                e.c0 = Color{255, 230, 150, 255}, e.c1 = Color{255, 110, 30, 200};
                s.fx.add(e);
            }
        }
        for (size_t i = 0; i < s.bombs.size();) {
            Bomb& b = s.bombs[i];
            if (b.lit < kFuseTime) {
                ++i;
                continue;
            }
            if (PW.held() == b.body) PW.release();
            Vector3 at = Vector3Transform({-0.03f, 0, -0.08f}, bomb_matrix(b, false));
            PW.remove(b.body);
            b.tube->unload();
            s.bombs.erase(s.bombs.begin() + long(i));
            explode(at, Vector3Distance(at, c.pos), rnd);
        }
        // il drago senza testa: fra poco si sbriciola tutto
        if (statue().crumble > 0) {
            statue().crumble -= dt;
            if (statue().crumble <= 0) {
                statue().crumble = -1;
                statue().damage(PW, statue().origin, 0, -1, s.fx, rnd, true);
                PlaySound(app->snd.boom);
                s.shake = std::max(s.shake, 0.5f);
            }
        }
        // un pezzo di statua che urta forte si rompe ancora, dal punto più basso
        for (size_t ci = 0; ci < statue().clusters.size(); ++ci) {
            const auto& cl = statue().clusters[ci];
            if (cl.fixed || cl.ch.size() < 2) continue;
            float v = PW.take_impact(cl.body);
            if (v < 4.f) continue;
            Matrix T = PW.transform(cl.body, false);
            Vector3 low{0, 0, 1e9f};
            for (const auto& off : cl.off) {
                Vector3 w = Vector3Transform(off, T);
                if (w.z < low.z) low = w;
            }
            statue().damage(PW, Vector3Add(low, {0, 0, -0.25f}), 6.f * v * v, int(ci), s.fx, rnd);
            break; // uno per immagine
        }
        for (auto& bl : s.blasts) bl.t += dt;
        std::erase_if(s.blasts, [](const Blast& b) { return b.t > 3.f; });
        s.fx.update(dt, {-RW / 2 + 0.03f, 0.03f, 0.0f}, {RW / 2 - 0.03f, RD - 0.03f, RH - 0.2f});
        // la sabbia e i liquidi: la gravità che sentono è quella vera meno l'accelerazione del recipiente
        sync_vessels(s);
        for (auto& V : s.vessels) {
            Matrix T = PW.transform(V.body, false);
            Vector3 vel = PW.velocity(V.body);
            Matrix rot = T;
            rot.m12 = rot.m13 = rot.m14 = 0;
            if (V.first) V.v_prev = vel, V.rot_prev = rot, V.first = false;
            Vector3 a = Vector3Scale(Vector3Subtract(vel, V.v_prev), 1 / std::max(dt, 1e-4f));
            V.v_prev = vel;
            V.acc = Vector3Lerp(V.acc, a, std::min(1.f, dt * 15));
            if (Vector3Length(V.acc) > 40) V.acc = Vector3Scale(Vector3Normalize(V.acc), 40);
            Vector3 g = to_local(T, Vector3Subtract({0, 0, -9.81f}, V.acc));
            if (V.kind->sand) {
                V.g = V.kind->rising ? Vector3Negate(g) : g; // la sabbia avanza dopo, tutte le clessidre insieme
                continue;
            }
            V.liq.carry(MatrixMultiply(V.rot_prev, MatrixTranspose(rot)));
            V.rot_prev = rot;
            float spilled = V.liq.step(dt, g);
            Vector3 n = V.liq.normal(), sc = V.liq.center();
            Vector3 e1 = Vector3Normalize(Vector3CrossProduct(std::fabs(n.z) < 0.9f ? Vector3{0, 0, 1} : Vector3{1, 0, 0}, n));
            Vector3 e2 = Vector3CrossProduct(n, e1);
            auto U = [&](int) { return rnd(0, 1); };
            // il vapore, finché è caldo: più fitto più è caldo
            if (V.liq.volume() > 1e-6f) V.steam += dt * std::max(0.f, V.liq.temperature() - 45) / 40 * 16;
            for (; V.steam >= 1; V.steam -= 1) {
                float r = V.liq.surface_radius() * 0.8f * std::sqrt(U(0)), th = 2 * PI * U(0);
                Vector3 q = Vector3Add(sc, Vector3Add(Vector3Scale(e1, r * std::cos(th)), Vector3Scale(e2, r * std::sin(th))));
                particles::Particle p;
                p.kind = particles::Kind::Smoke;
                p.x = Vector3Transform(q, T);
                p.v = {(U(0) - 0.5f) * 0.04f, (U(0) - 0.5f) * 0.04f, 0.1f};
                p.accel = {0, 0, 0.22f}; // l'aria calda sale
                p.drag = 1.6f;
                p.life = 2.2f + U(0);
                p.size0 = 0.03f, p.size1 = 0.16f;
                p.rot = U(0) * 6.28f, p.spin = (U(0) - 0.5f) * 1.2f;
                p.c0 = {236, 234, 240, 55}, p.c1 = {236, 234, 240, 0};
                s.fx.add(p);
            }
            // quello che esce dal bordo: gocce che cadono
            V.drops += spilled / 3e-7f;
            int nd = 0;
            for (; V.drops >= 1 && nd < 40; V.drops -= 1, ++nd) {
                particles::Particle p;
                p.kind = particles::Kind::Dust;
                p.x = Vector3Transform(V.liq.spill_point(), T);
                Vector3 out = Vector3Normalize(Vector3Subtract(p.x, Vector3Transform(sc, T)));
                p.v = Vector3Add(vel, Vector3Add(Vector3Scale(out, 0.3f + U(0) * 0.3f), {(U(0) - 0.5f) * 0.2f, (U(0) - 0.5f) * 0.2f, 0}));
                p.accel = {0, 0, -9.81f};
                p.drag = 0.2f, p.bounce = 0.05f;
                p.life = 1.2f + U(0) * 0.6f;
                p.size0 = 0.018f, p.size1 = 0.03f;
                p.c0 = {V.kind->color.r, V.kind->color.g, V.kind->color.b, 235}, p.c1 = {V.kind->color.r, V.kind->color.g, V.kind->color.b, 200};
                s.fx.add(p);
            }
            V.drops = std::min(V.drops, 40.f);
        }
        // la sabbia: ogni clessidra sveglia nel suo filo
        {
            std::vector<std::thread> th;
            for (auto& V : s.vessels)
                if (V.kind->sand && !(V.sand.asleep() && Vector3Distance(V.g, V.g_last) < 0.3f)) th.emplace_back([&V, dt] { V.sand.step(dt, V.g); });
            for (auto& V : s.vessels) V.g_last = V.g;
            for (auto& t : th) t.join();
        }
    }

    // la luce: le sei torce che tremano, la luce morbida di chi guarda
    auto flick = [&](float sd) { return 0.85f + 0.15f * std::sin(s.t * 11 + sd) * std::sin(s.t * 6.1f + sd * 3); };
    Lights L;
    L.cam = c.pos;
    for (int i = 0; i < 6; ++i) L.pts.push_back({kTorches[i].p, kTorches[i].col, kTorches[i].power * flick(float(i + 1))});
    L.pts.push_back({Vector3Add(c.pos, {0, 0.6f, 0.6f}), {0.55f, 0.5f, 0.55f}, s.gi && gi_uploaded ? 0.5f : 1.1f});
    const Blast* boom = nullptr;
    for (const auto& b : s.blasts)
        if (!boom || b.power() > boom->power()) boom = &b;
    float boom_power = boom ? boom->power() : 0.f;
    if (boom) {
        Vector3 lp = boom->at;
        lp.z = std::max(lp.z, 0.25f);
        L.pts.push_back({lp, {1.0f, 0.72f, 0.42f}, boom_power});
    }
    // la fiamma eterna fa luce, viola, e trema anche lei
    for (const auto& t : s.things)
        if (const Model* M = game_model(kKinds[t.kind].model); M && M->flame.vertexCount && L.pts.size() < 8) {
            Vector3 fp = Vector3Transform(M->flame_at, thing_matrix(t));
            L.pts.push_back({Vector3Add(fp, {0, 0, 0.05f}), {0.62f, 0.45f, 1.0f}, 1.1f * flick(9.f + float(t.body))});
        }
    float gi_scale = 0;
    for (int i = 0; i < 6; ++i) gi_scale += flick(float(i + 1)) / 6;

    // le micce: i tubi lungo i punti, interpolati come i corpi
    float pa = PW.alpha();
    for (auto& b : s.bombs)
        if (b.fuse.ready) b.tube->build(b.fuse, pa, Fuse::kRadius * kBombSize, fuse_end(b));
    auto flame_tr = [&](const Bomb& b) { // la fiamma dove brucia la miccia, dritta: il fuoco va sempre in alto
        Vector3 tip = fuse_point(b, fuse_end(b), pa);
        Vector3 off = Vector3Scale(Vector3Subtract(bomb ? bomb->flame_at : Vector3{0, 0, 0}, Fuse::kPath.back()), kBombSize);
        return MatrixMultiply(MatrixScale(kBombSize, kBombSize, kBombSize), MatrixTranslate(tip.x + off.x, tip.y + off.y, tip.z + off.z));
    };
    static Mesh cube{};
    if (cube.vertexCount == 0) {
        Builder cb;
        cb.mat = {0.25f, 0.2f};
        cb.box({0, 0, 0}, {2, 2, 2}, WHITE);
        cube = cb.solid.upload();
    }
    auto debris_tr = [&](const Debris& d) { return MatrixMultiply(MatrixScale(d.half.x, d.half.y, d.half.z), PW.transform(d.body)); };
    static CoinBatch coins;
    std::vector<int> coin_bodies;
    for (const auto& pr : props())
        if (pr.kind == kCoin) coin_bodies.push_back(pr.body);
    coins.update(PW, coin_bodies, prop_meshes().mesh[kCoin]); // una volta per immagine, poi la si disegna in ogni passaggio
    auto draw_scene = [&](const Material& mt) { // per le ombre: la stanza grossa basta
        DrawMesh(coarse_solid, mt, MatrixIdentity());
        if (coarse.sided.count() > 0) DrawMesh(coarse_sided, mt, MatrixIdentity());
        for (const auto& pr : props())
            if (pr.kind != kCoin) DrawMesh(prop_meshes().mesh[pr.kind], mt, PW.transform(pr.body));
        coins.draw(mt);
        for (const auto& cl : statue().clusters) DrawMesh(cl.mesh, mt, PW.transform(cl.body));
        if (bomb)
            for (const auto& b : s.bombs) {
                DrawMesh(bomb->body, mt, bomb_matrix(b));
                if (b.tube->mesh.vertexCount) DrawMesh(b.tube->mesh, mt, MatrixIdentity());
            }
        for (const auto& d : s.debris) DrawMesh(cube, mt, debris_tr(d));
        for (const auto& t : s.things)
            if (const Model* M = game_model(kKinds[t.kind].model)) DrawMesh(M->flame.vertexCount ? M->body : M->all, mt, thing_matrix(t));
    };
    // le ombre: le sei torce (la luce di chi guarda no: le sue ombre stanno dietro le cose)
    std::array<int, 8> shadow_of;
    shadow_of.fill(-1);
    std::vector<Vector3> shadow_lights;
    for (int i = 0; i < 6; ++i) shadow_of[size_t(i)] = i, shadow_lights.push_back(L.pts[size_t(i)].p);
    if (boom) shadow_of[7] = 6, shadow_lights.push_back(L.pts[7].p); // anche l'esplosione fa ombre
    Shadows& SH = shadows();
    SH.render(shadow_lights, draw_scene);
    // le bombe come sfere: tolgono luce rimbalzata a pavimento e muri vicini
    std::vector<Vector4> occl;
    for (const auto& b : s.bombs) {
        Vector3 cc = Vector3Transform({-0.03f, 0, -0.08f}, bomb_matrix(b));
        occl.push_back({cc.x, cc.y, cc.z, 0.3f * kBombSize});
    }
    {
        Pass3D pass(c);
        R.set_lights(L, c.pos, s.per_pixel, shadow_of, SH);
        R.set_time(s.t);
        R.set_gi(s.gi && gi_uploaded, gi_scale);
        R.set_occluders(occl);
        R.set_scorch(s.scorch);
        rlEnableBackfaceCulling();
        DrawMesh(crypt_solid, R.mat, MatrixIdentity());
        if (crypt.sided.count() > 0) {
            rlDisableBackfaceCulling();
            DrawMesh(crypt_sided, R.mat, MatrixIdentity());
            rlEnableBackfaceCulling();
        }
        R.set_occluders({});
        R.set_scorch({});
        coins.draw(R.mat);
        for (const auto& cl : statue().clusters) {
            Matrix tr = PW.transform(cl.body);
            std::array<Vector3, 6> prb = bake.probe_at({tr.m12, tr.m13, tr.m14 + 1.0f});
            if (s.gi && gi_uploaded) R.set_probe(&prb);
            DrawMesh(cl.mesh, R.mat, tr);
            R.set_probe(nullptr);
        }
        for (const auto& pr : props()) {
            if (pr.kind == kCoin) continue;
            Matrix tr = PW.transform(pr.body);
            std::array<Vector3, 6> prb = bake.probe_at({tr.m12, tr.m13, tr.m14});
            if (s.gi && gi_uploaded) R.set_probe(&prb);
            DrawMesh(prop_meshes().mesh[pr.kind], R.mat, tr);
            R.set_probe(nullptr);
        }
        for (const auto& d : s.debris) {
            Matrix tr = debris_tr(d);
            std::array<Vector3, 6> pr = bake.probe_at({tr.m12, tr.m13, tr.m14});
            if (s.gi && gi_uploaded) R.set_probe(&pr);
            R.mat.maps[MATERIAL_MAP_DIFFUSE].color = d.col;
            DrawMesh(cube, R.mat, tr);
            R.set_probe(nullptr);
        }
        R.mat.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
        if (bomb)
            for (const auto& b : s.bombs) {
                Matrix tr = bomb_matrix(b);
                std::array<Vector3, 6> pr = bake.probe_at({tr.m12, tr.m13, tr.m14});
                if (s.gi && gi_uploaded) R.set_probe(&pr);
                DrawMesh(bomb->body, R.mat, tr);
                if (b.tube->mesh.vertexCount) DrawMesh(b.tube->mesh, R.mat, MatrixIdentity());
                if (bomb->flame.vertexCount) DrawMesh(bomb->flame, R.mat, flame_tr(b));
                R.set_probe(nullptr);
            }
        for (const auto& t : s.things)
            if (const Model* M = game_model(kKinds[t.kind].model)) {
                Matrix tr = thing_matrix(t);
                std::array<Vector3, 6> pr = bake.probe_at({tr.m12, tr.m13, tr.m14});
                if (s.gi && gi_uploaded) R.set_probe(&pr);
                if (M->flame.vertexCount) { // il fuoco sta sempre dritto, dove arde
                    DrawMesh(M->body, R.mat, tr);
                    Vector3 fp = Vector3Transform(M->flame_at, tr);
                    float sz = kKinds[t.kind].size;
                    DrawMesh(M->flame, R.mat, MatrixMultiply(MatrixScale(sz, sz, sz), MatrixTranslate(fp.x, fp.y, fp.z)));
                } else {
                    DrawMesh(M->all, R.mat, tr);
                }
                R.set_probe(nullptr);
            }
        // dentro i recipienti: i grani, la superficie del liquido e il liquido contro la parete
        for (auto& V : s.vessels) {
            Matrix tr = PW.transform(V.body, true);
            std::array<Vector3, 6> pr = bake.probe_at({tr.m12, tr.m13, tr.m14});
            if (s.gi && gi_uploaded) R.set_probe(&pr);
            if (V.kind->sand) {
                const auto& xs = V.sand.positions();
                const auto& ids = V.sand.ids();
                float rv = V.sand.radius() * 1.25f;
                for (size_t i = 0; i < xs.size(); ++i)
                    for (int k = 0; k < 6; ++k) {
                        float* q = &V.mesh.vertices[(size_t(ids[i]) * 6 + size_t(k)) * 3];
                        q[0] = xs[i].x + kOcta[k].x * rv, q[1] = xs[i].y + kOcta[k].y * rv, q[2] = xs[i].z + kOcta[k].z * rv;
                    }
                UpdateMeshBuffer(V.mesh, 0, V.mesh.vertices, V.mesh.vertexCount * 3 * int(sizeof(float)), 0);
                DrawMesh(V.mesh, R.mat, tr);
            } else if (V.liq.volume() > 1e-7f) {
                Vector3 n = V.liq.normal(), sc = V.liq.center();
                Vector3 e1 = Vector3Normalize(Vector3CrossProduct(std::fabs(n.z) < 0.9f ? Vector3{0, 0, 1} : Vector3{1, 0, 0}, n));
                Vector3 e2 = Vector3CrossProduct(n, e1);
                float rr = V.liq.profile().rmax() * 1.6f;
                for (int k = 0; k < 48; ++k) {
                    float a0 = 2 * PI * float(k) / 48, a1 = 2 * PI * float(k + 1) / 48;
                    Vector3 pts[3] = {sc, Vector3Add(sc, Vector3Scale(Vector3Add(Vector3Scale(e1, std::cos(a0)), Vector3Scale(e2, std::sin(a0))), rr)),
                                      Vector3Add(sc, Vector3Scale(Vector3Add(Vector3Scale(e1, std::cos(a1)), Vector3Scale(e2, std::sin(a1))), rr))};
                    for (int j = 0; j < 3; ++j) {
                        float* q = &V.mesh.vertices[(k * 3 + j) * 3];
                        float* nn = &V.mesh.normals[(k * 3 + j) * 3];
                        q[0] = pts[j].x, q[1] = pts[j].y, q[2] = pts[j].z;
                        nn[0] = n.x, nn[1] = n.y, nn[2] = n.z;
                    }
                }
                UpdateMeshBuffer(V.mesh, 0, V.mesh.vertices, V.mesh.vertexCount * 3 * int(sizeof(float)), 0);
                UpdateMeshBuffer(V.mesh, 2, V.mesh.normals, V.mesh.vertexCount * 3 * int(sizeof(float)), 0);
                const auto& P = V.liq.profile();
                R.set_liquid(2, {}, &V.prof, {P.z0(), P.z1()}, {P.ax, P.ay});
                DrawMesh(V.mesh, R.mat, tr);
                R.set_liquid(1, {n.x, n.y, n.z, V.liq.offset()});
                DrawMesh(V.wall, R.mat, tr);
                rlDrawRenderBatchActive();
                R.set_liquid(0);
            }
            R.set_probe(nullptr);
        }
        if (const Model* HM = game_model(kKinds[s.hud_kind].model); HM && s.from_hud) { // dalla casella: il modello intero, la luce dell'icona che sfuma
            std::array<Vector3, 6> pr = bake.probe_at({hud_tr.m12, hud_tr.m13, hud_tr.m14});
            if (s.gi && gi_uploaded) R.set_probe(&pr);
            R.set_hud(1 - s.grow);
            DrawMesh(HM->all, R.mat, hud_tr);
            rlDrawRenderBatchActive();
            R.set_hud(0);
            R.set_probe(nullptr);
        }
        // il vetro, dopo tutto il resto: mescolato sopra, senza scrivere la profondità (dietro si vede ancora)
        rlDrawRenderBatchActive();
        rlDisableDepthMask();
        BeginBlendMode(BLEND_ALPHA);
        for (const auto& t : s.things)
            if (const Model* M = game_model(kKinds[t.kind].model); M && M->glass.vertexCount) {
                Matrix tr = thing_matrix(t);
                std::array<Vector3, 6> pr = bake.probe_at({tr.m12, tr.m13, tr.m14});
                if (s.gi && gi_uploaded) R.set_probe(&pr);
                DrawMesh(M->glass, R.mat, tr);
                rlDrawRenderBatchActive();
                R.set_probe(nullptr);
            }
        if (const Model* HM = game_model(kKinds[s.hud_kind].model); HM && s.from_hud && HM->glass.vertexCount) {
            R.set_hud(1 - s.grow);
            DrawMesh(HM->glass, R.mat, hud_tr);
            rlDrawRenderBatchActive();
            R.set_hud(0);
        }
        EndBlendMode();
        rlEnableDepthMask();
        rlDrawRenderBatchActive();
        draw_ribbons(crypt.ribbons, c, L);
        draw_dust(c, s.t);
        s.fx.draw(c.pos, c.r, c.u, 1.f + boom_power * 0.12f);
    }

    // sopra la scena: le fiamme delle torce, la HUD
    BeginScissorMode(int(view.x), int(view.y), int(view.width), int(view.height));
    struct Flame {
        Vector3 p;
        float seed;
    };
    Flame flames[] = {{torch_flame({-RW / 2, 6.5f, 2.2f}, {1, 0, 0}), 1}, {torch_flame({RW / 2, 6.5f, 2.2f}, {-1, 0, 0}), 2},
                      {torch_flame({-2.2f, RD, 2.2f}, {0, -1, 0}), 3},     {torch_flame({2.2f, RD, 2.2f}, {0, -1, 0}), 4},
                      {torch_flame({-2.2f, 0, 2.2f}, {0, 1, 0}), 5},       {torch_flame({2.2f, 0, 2.2f}, {0, 1, 0}), 6}};
    for (const auto& f : flames) {
        Vector2 sc;
        float d;
        if (c.screen(f.p, &sc, &d)) draw_flame(sc, c.px(1, d), s.t, f.seed);
    }
    if (s.flash > 0.01f) DrawRectangleRec(view, Fade(Color{255, 226, 180, 255}, s.flash * 0.55f)); // il lampo
    // la vignettatura
    DrawRectangleGradientV(int(view.x), int(view.y), int(view.width), int(view.height * 0.25f), Fade(BLACK, 0.55f), Fade(BLACK, 0));
    DrawRectangleGradientV(int(view.x), int(view.y + view.height * 0.75f), int(view.width), int(view.height * 0.25f), Fade(BLACK, 0), Fade(BLACK, 0.6f));
    DrawRectangleGradientH(int(view.x), int(view.y), int(view.width * 0.18f), int(view.height), Fade(BLACK, 0.5f), Fade(BLACK, 0));
    DrawRectangleGradientH(int(view.x + view.width * 0.82f), int(view.y), int(view.width * 0.18f), int(view.height), Fade(BLACK, 0), Fade(BLACK, 0.5f));
    // le caselle, come nel 2d: la bomba e i pickup
    for (int k = page_first(s.hud_page); k < page_end(s.hud_page); ++k) {
        Rectangle b = slot_of(k);
        bool hv = slot_hover == k;
        DrawRectangleRounded(b, 0.25f, 8, Fade(BLACK, hv ? 0.6f : 0.45f));
        DrawRectangleRoundedLinesEx(b, 0.25f, 8, 2, Fade(col::gold, hv ? 0.9f : 0.4f));
        if (hud_rt[size_t(k)].id && !(s.from_hud && s.hud_kind == k)) {
            float sz = hv ? hud_px + 4 : hud_px;
            DrawTexturePro(hud_rt[size_t(k)].texture, {0, 0, 256, -256}, {b.x + slot_w / 2 - sz / 2, b.y + slot_w / 2 - 6 - sz / 2 - (hv ? 2.f : 0.f), sz, sz}, {0, 0}, 0,
                           WHITE);
        }
        ui::text_center(kKinds[k].label, b.x + slot_w / 2, b.y + slot_w - 15, 11, col::text);
    }
    ui::text(TextFormat("%s  %d/%d  (Tab)", s.hud_page == 0 ? "Pickup" : "Item", s.hud_page + 1, kHudPages), view.x + 14, view.y + 16 + slot_w, 12, col::dim);

    // la luce cotta: a che punto è
    if (!gi_uploaded) ui::text_center(TextFormat("Path tracing della luce: %d%%", bake.progress.load() / 10), view.x + view.width / 2, view.y + view.height - 34, 16, col::text, true);
    else ui::text_center(TextFormat(s.gi ? "Luce cotta col path tracing in %.1f s (G: spenta)" : "Luce cotta spenta (G: accesa)", bake.seconds), view.x + view.width / 2,
                         view.y + view.height - 34, 14, col::dim);
    if (!bomb) ui::text_center("manca assets/models/bomba.mesh", view.x + view.width / 2, view.y + view.height / 2, 18, col::red);
    EndScissorMode();
}

} // namespace sapp
