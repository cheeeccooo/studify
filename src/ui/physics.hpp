// La fisica dei corpi rigidi nelle stanze 3D, con Jolt Physics: corpi fermi (pavimento, muri, colonne) e corpi che si
// muovono (le bombe, poi gli altri oggetti), con urti, attrito, rimbalzo, rotolamento e collisione continua. Il tempo va
// a passi fissi (1/120 s); il disegno interpola tra l'ultimo passo e quello prima. Coordinate del mondo: z in alto.
// Jolt resta qui dentro: chi usa il mondo vede solo tipi di raylib.
#pragma once

#include <raylib.h>

#include <functional>
#include <memory>
#include <vector>

namespace physics {

class World {
public:
    World();
    ~World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // I corpi fermi: una scatola allineata agli assi (centro e mezze misure); poi finish_static, una volta
    void add_static_box(Vector3 center, Vector3 half);
    void finish_static();

    // Una bomba: una sfera (raggio, centro nelle coordinate del corpo) e il tappo, un cilindro verticale; la massa in kg.
    // Restituisce il suo numero
    int add_bomb(Vector3 pos, Quaternion rot, float radius, Vector3 sphere_at, float cap_radius, float cap_height, Vector3 cap_at, float mass);
    // Una scatola che si muove (frammenti, detriti): centro, rotazione, mezze misure, massa, attrito, rimbalzo
    int add_box(Vector3 pos, Quaternion rot, Vector3 half, float mass, float friction, float restitution);
    // Un cilindro (asse z: le monete), una capsula (asse z: ossa, maglie di catena), una sfera (il teschio)
    // asleep: nasce fermo, a riposo (un mucchio già assestato), finché qualcosa non lo tocca
    int add_cylinder(Vector3 pos, Quaternion rot, float radius, float half_height, float mass, float friction, float restitution, bool asleep = false);
    int add_capsule(Vector3 pos, Quaternion rot, float radius, float half_height, float mass, float friction, float restitution);
    int add_sphere(Vector3 pos, float radius, float mass, float friction, float restitution);
    // Un corpo fatto di pezzi (i frammenti di una statua): per ogni pezzo la posizione nel corpo e i punti del suo guscio
    // convesso; la massa dalla densità (kg/m3). Fermo (la parte ancora attaccata al pavimento) o libero
    struct HullPart {
        Vector3 offset;
        std::vector<Vector3> points;
    };
    // fixed con i triangoli (a tre a tre, nel corpo): la forma esatta, anche concava (solo i corpi fermi possono averla)
    int add_compound(Vector3 pos, Quaternion rot, const std::vector<HullPart>& parts, bool fixed, float density, float friction, float restitution,
                     const std::vector<Vector3>* fixed_triangles = nullptr);
    Vector3 point_velocity(int id, Vector3 point) const; // la velocità di un punto del corpo (con la rotazione)
    Vector3 angular_velocity(int id) const;
    void add_impulse(int id, Vector3 impulse, Vector3 point);
    float mass(int id) const;
    // Uno snodo sferico in un punto del mondo: tra due corpi, o (a = -1) tra un corpo e il mondo fermo (le catene appese)
    void joint(int a, int b, Vector3 world_point);
    void remove(int id); // anche gli snodi del corpo
    void set_velocity(int id, Vector3 linear, Vector3 angular);

    // Fa avanzare il tempo di dt: tanti passi fissi quanti ne servono; after_step a ogni passo (per la miccia)
    void step(float dt, const std::function<void(float h)>& after_step = {});
    float alpha() const; // dove sta il disegno tra il passo prima (0) e l'ultimo (1)

    // Dove sta il corpo e come è girato: all'ultimo passo, o interpolato per il disegno
    Matrix transform(int id, bool interpolated = true) const;
    Vector3 velocity(int id) const;
    bool asleep(int id) const;

    // La mano: tiene un corpo (il suo centro va verso il punto della mano, con una forza limitata: il peso conta), e va dove
    // le si dice; lasciato, il corpo va con la velocità che ha
    void grab(int id, Vector3 world_point);
    void hand_to(Vector3 target);
    void release();                                   // lascia con la velocità della mano
    void release(Vector3 velocity, Vector3 spin);     // lascia con questa velocità (un lancio)
    Vector3 hand_velocity() const;
    int held() const;
    // Il colpo: un impulso (N s) al corpo in un punto, al più quanto basta per max_speed
    void punt(int id, Vector3 dir, float impulse, Vector3 point, float max_speed = 25.f);
    bool is_dynamic(int id) const;
    void set_mass(int id, float mass); // la massa (kg), con l'inerzia della sua forma

    // Il corpo che si muove sotto un raggio (-1 nessuno, o c'è un muro davanti); hit: il punto colpito
    int pick(Ray ray, float max_dist, Vector3* hit) const;
    // Un raggio contro tutto (anche la stanza): il primo punto colpito e la normale della superficie lì
    bool raycast(Vector3 origin, Vector3 dir, float max_dist, Vector3* hit, Vector3* normal) const;
    // L'onda d'urto: una spinta (impulso, N s) a ogni corpo che si muove entro il raggio, via dal centro, che cala col
    // quadrato della distanza dal bordo; ai corpi leggeri al più max_speed (m/s): la spinta dipende dalla superficie
    // esposta, non dalla massa, e una moneta non può partire a centinaia di metri al secondo
    void blast(Vector3 center, float radius, float impulse, float max_speed = 14.f);
    // L'urto più forte subito dal corpo dall'ultima volta che lo si è chiesto (la velocità d'impatto, m/s)
    float take_impact(int id);

    struct Impl; // definito in physics.cpp

private:
    std::unique_ptr<Impl> d;
};

} // namespace physics
