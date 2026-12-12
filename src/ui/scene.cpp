// Il motore delle stanze 2.5D: vedi scene.hpp.
#include "ui/scene.hpp"

#include <rlgl.h> // dopo raylib.h

#include <algorithm>
#include <cmath>
#include <map>

namespace scene {

namespace {

const char* kVertex = R"(#version 330
in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
out vec3 fragPos;
out vec2 fragUV;
out vec3 fragNormal;
out vec4 fragColor;
void main() {
    fragPos = vec3(matModel * vec4(vertexPosition, 1.0));
    fragUV = vertexTexCoord;
    fragNormal = normalize(vec3(matNormal * vec4(vertexNormal, 0.0)));
    fragColor = vertexColor;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)";

// Luce principale con il riflesso, riempimento puntiforme che cala con la distanza, ambiente a due colori (cielo e
// pavimento), bordo di luce, emissione e nebbia leggera; i colori passano da sRGB a lineare e ritorno
const char* kFragment = R"(#version 330
in vec3 fragPos;
in vec2 fragUV;
in vec3 fragNormal;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform vec3 viewPos;
uniform vec3 keyDir;
uniform vec3 keyColor;
uniform vec3 fillPos;
uniform vec3 fillColor;
uniform vec3 skyColor;
uniform vec3 groundColor;
uniform vec3 fogColor;
uniform float fogDensity;
uniform float emissive;
uniform float rim;
out vec4 finalColor;
vec3 lin(vec3 c) { return pow(c, vec3(2.2)); }
void main() {
    vec4 tex = texture(texture0, fragUV) * colDiffuse * fragColor;
    vec3 base = lin(tex.rgb);
    vec3 n = normalize(fragNormal);
    if (!gl_FrontFacing) n = -n;
    vec3 v = normalize(viewPos - fragPos);
    vec3 amb = mix(lin(groundColor), lin(skyColor), n.y * 0.5 + 0.5);
    vec3 l = normalize(-keyDir);
    float diff = max(dot(n, l), 0.0);
    float wrap = max((dot(n, l) + 0.35) / 1.35, 0.0) * 0.35;
    vec3 h = normalize(l + v);
    float spec = pow(max(dot(n, h), 0.0), 40.0) * 0.45;
    vec3 tf = fillPos - fragPos;
    float d = length(tf);
    float fill = max(dot(n, tf / d), 0.0) / (1.0 + 0.06 * d * d);
    float r = pow(1.0 - max(dot(n, v), 0.0), 3.0) * rim;
    vec3 col = base * (amb + lin(keyColor) * (diff + wrap) + lin(fillColor) * fill * 1.6) + lin(keyColor) * spec + vec3(r)
             + base * emissive;
    float fog = 1.0 - exp(-fogDensity * length(viewPos - fragPos));
    col = mix(col, lin(fogColor), clamp(fog, 0.0, 0.55));
    finalColor = vec4(pow(col, vec3(1.0 / 2.2)), tex.a);
}
)";

Shader g_shader{};
Material g_mat{}, g_shadow_mat{};
Mesh g_mesh[7];
Mesh g_quad{};
Texture2D g_blob{};
int loc_view = -1, loc_key_dir = -1, loc_key = -1, loc_fill_pos = -1, loc_fill = -1, loc_sky = -1, loc_ground = -1,
    loc_fog = -1, loc_fog_d = -1, loc_emissive = -1, loc_rim = -1;
bool g_ready = false;
std::map<std::string, RenderTexture2D> g_baked;

Vector3 rgb(Color c) { return {c.r / 255.f, c.g / 255.f, c.b / 255.f}; }

void set3(int loc, Vector3 v) { SetShaderValue(g_shader, loc, &v, SHADER_UNIFORM_VEC3); }
void set1(int loc, float f) { SetShaderValue(g_shader, loc, &f, SHADER_UNIFORM_FLOAT); }

} // namespace

void init() {
    if (g_ready) return;
    g_shader = LoadShaderFromMemory(kVertex, kFragment);
    g_shader.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(g_shader, "matModel");
    g_shader.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(g_shader, "matNormal");
    loc_view = GetShaderLocation(g_shader, "viewPos");
    loc_key_dir = GetShaderLocation(g_shader, "keyDir");
    loc_key = GetShaderLocation(g_shader, "keyColor");
    loc_fill_pos = GetShaderLocation(g_shader, "fillPos");
    loc_fill = GetShaderLocation(g_shader, "fillColor");
    loc_sky = GetShaderLocation(g_shader, "skyColor");
    loc_ground = GetShaderLocation(g_shader, "groundColor");
    loc_fog = GetShaderLocation(g_shader, "fogColor");
    loc_fog_d = GetShaderLocation(g_shader, "fogDensity");
    loc_emissive = GetShaderLocation(g_shader, "emissive");
    loc_rim = GetShaderLocation(g_shader, "rim");
    g_mat = LoadMaterialDefault();
    g_mat.shader = g_shader;
    g_mesh[int(Shape::Cube)] = GenMeshCube(1, 1, 1);
    g_mesh[int(Shape::Sphere)] = GenMeshSphere(0.5f, 20, 24);
    g_mesh[int(Shape::Cylinder)] = GenMeshCylinder(0.5f, 1, 28);
    g_mesh[int(Shape::Cone)] = GenMeshCone(0.5f, 1, 28);
    g_mesh[int(Shape::Torus)] = GenMeshTorus(0.25f, 1, 24, 32);
    g_mesh[int(Shape::Plane)] = GenMeshPlane(1, 1, 1, 1);
    g_mesh[int(Shape::HemiSphere)] = GenMeshHemiSphere(0.5f, 14, 24);
    g_quad = GenMeshPlane(1, 1, 1, 1);
    // L'ombra a macchia: nera al centro, trasparente sul bordo
    Image img = GenImageGradientRadial(128, 128, 0.0f, Color{0, 0, 0, 255}, Color{0, 0, 0, 0});
    g_blob = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(g_blob, TEXTURE_FILTER_BILINEAR);
    g_shadow_mat = LoadMaterialDefault();
    g_shadow_mat.maps[MATERIAL_MAP_DIFFUSE].texture = g_blob;
    g_ready = true;
}

void shutdown() {
    if (!g_ready) return;
    for (auto& m : g_mesh) UnloadMesh(m);
    UnloadMesh(g_quad);
    UnloadTexture(g_blob);
    for (auto& [k, rt] : g_baked) UnloadRenderTexture(rt);
    g_baked.clear();
    UnloadShader(g_shader);
    g_ready = false;
}

void begin(const Camera3D& cam, const Light& light) {
    init();
    BeginMode3D(cam);
    set3(loc_view, cam.position);
    set3(loc_key_dir, Vector3Normalize(light.key_dir));
    set3(loc_key, rgb(light.key));
    set3(loc_fill_pos, light.fill_pos);
    set3(loc_fill, rgb(light.fill));
    set3(loc_sky, rgb(light.sky));
    set3(loc_ground, rgb(light.ground));
    set3(loc_fog, rgb(light.fog));
    set1(loc_fog_d, light.fog_density);
}

void end() { EndMode3D(); }

void draw(Shape s, Matrix tr, Color c, float emissive, float rim) {
    set1(loc_emissive, emissive);
    set1(loc_rim, rim);
    g_mat.maps[MATERIAL_MAP_DIFFUSE].color = c;
    g_mat.maps[MATERIAL_MAP_DIFFUSE].texture = Texture2D{rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    DrawMesh(g_mesh[int(s)], g_mat, tr);
}

void draw_textured(Texture2D tex, Matrix tr, Color tint, float emissive) {
    set1(loc_emissive, emissive);
    set1(loc_rim, 0.f);
    g_mat.maps[MATERIAL_MAP_DIFFUSE].color = tint;
    g_mat.maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    // Il piano sta in XZ verso +Y: lo si raddrizza verso +Z
    DrawMesh(g_quad, g_mat, MatrixMultiply(MatrixRotateX(PI / 2), tr));
    g_mat.maps[MATERIAL_MAP_DIFFUSE].texture = Texture2D{rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
}

void shadow(Vector3 at, float r, float a) {
    g_shadow_mat.maps[MATERIAL_MAP_DIFFUSE].color = Fade(WHITE, std::clamp(a, 0.f, 1.f));
    rlDisableDepthMask();
    DrawMesh(g_quad, g_shadow_mat, MatrixMultiply(MatrixScale(r * 2, 1, r * 2), MatrixTranslate(at.x, 0.012f, at.z)));
    rlEnableDepthMask();
}

Matrix trs(Vector3 t, Vector3 r, Vector3 s) {
    Matrix m = MatrixScale(s.x, s.y, s.z);
    m = MatrixMultiply(m, MatrixRotateXYZ({r.x * DEG2RAD, r.y * DEG2RAD, r.z * DEG2RAD}));
    return MatrixMultiply(m, MatrixTranslate(t.x, t.y, t.z));
}

bool Prop::update(const Ray& mouse, Vector3 mouse_vel, float dt, bool enabled) {
    RayCollision hit = GetRayCollisionSphere(mouse, {pos.x, pos.y + lift.x, pos.z}, radius);
    hover = enabled && hit.hit;
    // Il mouse che passa vicino spinge l'oggetto: una spinta proporzionale alla velocità, che cala con la distanza
    Vector3 to = Vector3Subtract(pos, mouse.position);
    float along = Vector3DotProduct(to, mouse.direction);
    Vector3 closest = Vector3Add(mouse.position, Vector3Scale(mouse.direction, along));
    float d = Vector3Distance(closest, pos);
    if (enabled && d < radius * 2.2f) {
        float k = (1 - d / (radius * 2.2f)) * 9;
        tilt_x.v += mouse_vel.z * k;
        tilt_z.v -= mouse_vel.x * k;
    }
    lift.step(hover ? 0.18f : 0.f, dt, 120, 12);
    glow.step(hover ? 1.f : 0.f, dt, 90, 14);
    // Sotto il mouse si inclina un poco verso di esso
    float lean_x = hover ? std::clamp((closest.z - pos.z) * 14.f, -8.f, 8.f) : 0;
    float lean_z = hover ? std::clamp(-(closest.x - pos.x) * 14.f, -8.f, 8.f) : 0;
    tilt_x.step(lean_x, dt, 60, 5);
    tilt_z.step(lean_z, dt, 60, 5);
    return hover;
}

Matrix Prop::wobble() const {
    return MatrixMultiply(MatrixRotateXYZ({tilt_x.x * DEG2RAD, 0, tilt_z.x * DEG2RAD}), MatrixTranslate(0, lift.x, 0));
}

void Particles::explosion(Vector3 at, float scale) {
    for (int i = 0; i < 26; ++i) { // le schegge
        float a = float(GetRandomValue(0, 628)) / 100, up = float(GetRandomValue(30, 100)) / 100;
        float sp = float(GetRandomValue(30, 80)) / 10 * scale;
        list.push_back({at, {std::cos(a) * sp * (1 - up * 0.5f), up * sp * 1.2f, std::sin(a) * sp * (1 - up * 0.5f)},
                        1.6f, 0, 0.08f + float(GetRandomValue(0, 10)) / 100 * scale, Color{110, 100, 96, 255}, 0,
                        {float(GetRandomValue(-600, 600)), float(GetRandomValue(-600, 600)), float(GetRandomValue(-600, 600))}});
    }
    for (int i = 0; i < 10; ++i) { // il fuoco
        Vector3 d{float(GetRandomValue(-10, 10)) / 10, float(GetRandomValue(0, 10)) / 10, float(GetRandomValue(-10, 10)) / 10};
        list.push_back({Vector3Add(at, Vector3Scale(d, 0.2f * scale)), Vector3Scale(d, 2.2f * scale), 0.45f, 0, 0.5f * scale,
                        i % 2 ? Color{255, 170, 60, 255} : Color{255, 230, 140, 255}, 3});
    }
    for (int i = 0; i < 14; ++i) { // il fumo
        Vector3 d{float(GetRandomValue(-10, 10)) / 10, 0.6f + float(GetRandomValue(0, 10)) / 10, float(GetRandomValue(-10, 10)) / 10};
        list.push_back({Vector3Add(at, Vector3Scale(d, 0.3f * scale)), Vector3Scale(d, 0.9f * scale), 1.6f + float(i % 4) * 0.2f, 0,
                        0.35f * scale, Color{120, 116, 120, 255}, 1});
    }
    sparks(at, 24);
}

void Particles::sparks(Vector3 at, int n) {
    for (int i = 0; i < n; ++i) {
        float a = float(GetRandomValue(0, 628)) / 100, sp = float(GetRandomValue(10, 60)) / 10;
        list.push_back({at, {std::cos(a) * sp, float(GetRandomValue(10, 60)) / 10, std::sin(a) * sp}, 0.5f + float(GetRandomValue(0, 40)) / 100, 0,
                        0.035f, i % 2 ? Color{255, 220, 120, 255} : Color{255, 150, 50, 255}, 2});
    }
}

void Particles::dust(Vector3 at, int n, Color c) {
    for (int i = 0; i < n; ++i) {
        Vector3 d{float(GetRandomValue(-10, 10)) / 10, float(GetRandomValue(2, 10)) / 10, float(GetRandomValue(-10, 10)) / 10};
        list.push_back({Vector3Add(at, Vector3Scale(d, 0.2f)), Vector3Scale(d, 0.8f), 1.0f, 0, 0.18f, c, 1});
    }
}

void Particles::update(float dt) {
    for (auto& p : list) {
        p.age += dt;
        if (p.kind == 0 || p.kind == 2) { // con la gravità, e rimbalzano sul pavimento
            p.v.y -= 14 * dt;
            p.p = Vector3Add(p.p, Vector3Scale(p.v, dt));
            if (p.p.y < p.size * 0.5f) {
                p.p.y = p.size * 0.5f;
                p.v.y *= -0.35f;
                p.v.x *= 0.6f, p.v.z *= 0.6f;
                p.spin = Vector3Scale(p.spin, 0.5f);
            }
        } else if (p.kind == 1) { // il fumo sale, rallenta e si allarga
            p.v = Vector3Scale(p.v, 1 - dt * 1.5f);
            p.v.y += 0.4f * dt;
            p.p = Vector3Add(p.p, Vector3Scale(p.v, dt));
        } else {
            p.v = Vector3Scale(p.v, 1 - dt * 4);
            p.p = Vector3Add(p.p, Vector3Scale(p.v, dt));
        }
    }
    std::erase_if(list, [](const Particle& p) { return p.age > p.life; });
}

void Particles::draw() const {
    for (const auto& p : list) {
        float q = p.age / p.life;
        switch (p.kind) {
        case 0:
            scene::draw(Shape::Cube, trs(p.p, Vector3Scale(p.spin, p.age), {p.size, p.size * 0.6f, p.size * 0.8f}), Fade(p.c, std::min(1.f, (1 - q) * 3)));
            break;
        case 1: {
            float s = p.size * (1 + q * 2.5f);
            scene::draw(Shape::Sphere, trs(p.p, {0, 0, 0}, {s, s, s}), Fade(p.c, 0.45f * (1 - q)), 0.1f, 0);
            break;
        }
        case 2: scene::draw(Shape::Sphere, trs(p.p, {0, 0, 0}, {p.size, p.size, p.size}), p.c, 2.5f, 0); break;
        default: {
            float s = p.size * (0.6f + q * 1.6f);
            scene::draw(Shape::Sphere, trs(p.p, {0, 0, 0}, {s, s, s}), Fade(p.c, 1 - q), 2.0f, 0);
        }
        }
    }
}

Ray mouse_ray(const Camera3D& cam, Rectangle view) {
    Vector2 m = GetMousePosition();
    return GetScreenToWorldRayEx({m.x - view.x, m.y - view.y}, cam, int(view.width), int(view.height));
}

bool ray_plane(const Ray& r, float h, Vector3* out) {
    if (std::fabs(r.direction.y) < 1e-5f) return false;
    float t = (h - r.position.y) / r.direction.y;
    if (t < 0) return false;
    *out = Vector3Add(r.position, Vector3Scale(r.direction, t));
    return true;
}

Vector2 to_screen(Vector3 p, const Camera3D& cam, Rectangle view) {
    Vector2 s = GetWorldToScreenEx(p, cam, int(view.width), int(view.height));
    return {s.x + view.x, s.y + view.y};
}

Texture2D bake(int size, const std::string& key, void (*draw_fn)(Vector2 c, float s, const std::string& key)) {
    auto it = g_baked.find(key);
    if (it != g_baked.end()) return it->second.texture;
    RenderTexture2D rt = LoadRenderTexture(size, size);
    BeginTextureMode(rt);
    ClearBackground(BLANK);
    draw_fn({size / 2.f, size / 2.f}, size * 0.9f, key);
    EndTextureMode();
    SetTextureFilter(rt.texture, TEXTURE_FILTER_BILINEAR);
    g_baked[key] = rt;
    return rt.texture;
}

float ease_in_out(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.f) / 2;
}

float ease_out_back(float t) {
    t = std::clamp(t, 0.f, 1.f);
    const float c1 = 1.70158f, c3 = c1 + 1;
    return 1 + c3 * std::pow(t - 1, 3.f) + c1 * std::pow(t - 1, 2.f);
}

} // namespace scene
