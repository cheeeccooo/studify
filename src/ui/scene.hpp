#pragma once
// Il motore delle stanze 2.5D (roadto2_5D.md): una scena 3D vera, disegnata tutta in codice, con una luce calda, una
// fredda di riempimento e l'ambiente dal pavimento e dal soffitto; ombre morbide a macchia sotto gli oggetti; molle per
// gli oggetti che oscillano, si sollevano e si trascinano con un peso; particelle per esplosioni, fumo e scintille.
#include <raylib.h>
#include <raymath.h>

#include <string>
#include <vector>

namespace scene {

// Le forme base, una volta sola: cubo e sfera centrati, cilindro e cono con la base a y=0, toro attorno all'asse y
enum class Shape { Cube, Sphere, Cylinder, Cone, Torus, Plane, HemiSphere };

void init();     // dopo la finestra
void shutdown();

// La luce della stanza
struct Light {
    Vector3 key_dir{-0.4f, -1.0f, -0.55f}; // da dove viene la luce principale (verso)
    Color key{255, 236, 210, 255};
    Vector3 fill_pos{2.5f, 3.0f, 3.0f};
    Color fill{110, 130, 190, 255};
    Color sky{64, 58, 74, 255}, ground{36, 28, 26, 255};
    Color fog{20, 16, 20, 255};
    float fog_density = 0.035f;
};

// Inizio e fine della scena, dentro un BeginTextureMode/EndTextureMode (o sullo schermo)
void begin(const Camera3D& cam, const Light& light);
void end();

// Disegna una forma con una trasformazione. emissive: quanto brilla da sé; rim: il bordo di luce (hover)
void draw(Shape s, Matrix tr, Color c, float emissive = 0, float rim = 0.15f);
// Una faccia con una texture (le icone sui medaglioni, i simboli sulle porte): un quadrato 1x1 nel piano XY, verso +Z
void draw_textured(Texture2D tex, Matrix tr, Color tint = WHITE, float emissive = 0.25f);
// L'ombra morbida sul pavimento (y=0): r il raggio, a l'opacità
void shadow(Vector3 at, float r, float a = 0.55f);

// Trasformazioni: scala, rotazione (gradi, XYZ) e posizione
Matrix trs(Vector3 t, Vector3 rot_deg = {0, 0, 0}, Vector3 s = {1, 1, 1});
inline Matrix then(Matrix local, Matrix parent) { return MatrixMultiply(local, parent); }

// Una molla smorzata, per tutto quello che si muove con un peso
struct Spring {
    float x = 0, v = 0;
    void step(float target, float dt, float k = 140, float damp = 14) {
        float a = k * (target - x) - damp * v;
        v += a * dt;
        x += v * dt;
    }
};
struct Spring3 {
    Vector3 x{0, 0, 0}, v{0, 0, 0};
    void step(Vector3 target, float dt, float k = 140, float damp = 14) {
        Vector3 a = Vector3Subtract(Vector3Scale(Vector3Subtract(target, x), k), Vector3Scale(v, damp));
        v = Vector3Add(v, Vector3Scale(a, dt));
        x = Vector3Add(x, Vector3Scale(v, dt));
    }
};

// Un oggetto che si può toccare: si solleva sotto il mouse, oscilla quando il mouse ci passa vicino, si inclina verso di
// esso. update ritorna true se il mouse è sopra (il raggio colpisce la sua sfera)
struct Prop {
    Vector3 pos{0, 0, 0};
    float radius = 0.5f;
    Spring lift, tilt_x, tilt_z, glow;
    bool hover = false;
    bool update(const Ray& mouse, Vector3 mouse_vel, float dt, bool enabled = true);
    Matrix wobble() const; // inclinazione e sollevamento da applicare al modello
};

// Le particelle: schegge con la gravità, fumo che sale e si allarga, scintille, fuoco
struct Particle {
    Vector3 p, v;
    float life, age = 0, size;
    Color c;
    int kind = 0; // 0 scheggia, 1 fumo, 2 scintilla, 3 fuoco
    Vector3 spin{0, 0, 0};
};
struct Particles {
    std::vector<Particle> list;
    void explosion(Vector3 at, float scale = 1);
    void sparks(Vector3 at, int n);
    void dust(Vector3 at, int n, Color c);
    void update(float dt);
    void draw() const;
};

// Il raggio del mouse dentro un riquadro dello schermo in cui si disegna la scena
Ray mouse_ray(const Camera3D& cam, Rectangle view);
// Dove il raggio taglia il piano orizzontale y=h
bool ray_plane(const Ray& r, float h, Vector3* out);
// Da 3D a schermo, dentro il riquadro
Vector2 to_screen(Vector3 p, const Camera3D& cam, Rectangle view);

// Una texture con un disegno 2D (le icone di oggi), da usare come faccia di un oggetto
Texture2D bake(int size, const std::string& key, void (*draw_fn)(Vector2 c, float s, const std::string& key));

float ease_in_out(float t);
float ease_out_back(float t);

} // namespace scene
