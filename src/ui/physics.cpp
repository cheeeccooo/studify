// La fisica dei corpi rigidi con Jolt Physics: vedi physics.hpp.
#include "ui/physics.hpp"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>
#include <unordered_map>

#include <raymath.h>

using namespace JPH;

namespace physics {

namespace {

// Gli strati: i corpi fermi urtano solo quelli che si muovono; la mano non urta niente
namespace Layers {
constexpr ObjectLayer STATIC = 0, MOVING = 1, HAND = 2;
}
namespace BPLayers {
constexpr BroadPhaseLayer STATIC(0), MOVING(1);
}

class BPLayerInterface final : public BroadPhaseLayerInterface {
public:
    uint GetNumBroadPhaseLayers() const override { return 2; }
    BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer layer) const override { return layer == Layers::STATIC ? BPLayers::STATIC : BPLayers::MOVING; }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(BroadPhaseLayer layer) const override { return layer == BPLayers::STATIC ? "static" : "moving"; }
#endif
};

class ObjectVsBroadPhase final : public ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(ObjectLayer layer, BroadPhaseLayer bp) const override {
        if (layer == Layers::HAND) return false;
        if (layer == Layers::STATIC) return bp == BPLayers::MOVING;
        return true;
    }
};

class ObjectPair final : public ObjectLayerPairFilter {
public:
    bool ShouldCollide(ObjectLayer a, ObjectLayer b) const override {
        if (a == Layers::HAND || b == Layers::HAND) return false;
        if (a == Layers::STATIC) return b == Layers::MOVING;
        return true;
    }
};

Vec3 J(Vector3 v) { return {v.x, v.y, v.z}; }
Vector3 R(Vec3 v) { return {v.GetX(), v.GetY(), v.GetZ()}; }

// Jolt si prepara una volta sola per tutto il programma
void init_jolt() {
    static std::once_flag once;
    std::call_once(once, [] {
        RegisterDefaultAllocator();
        Factory::sInstance = new Factory();
        RegisterTypes();
    });
}

constexpr float kStep = 1.f / 120.f;
constexpr int kMaxImpacts = 4096;

} // namespace

// Gli urti: la velocità d'impatto lungo la normale, per il suono (chiamato dai thread di Jolt)
class Impacts final : public ContactListener {
public:
    std::array<std::atomic<float>, kMaxImpacts> speed{};
    void record(const Body& a, const Body& b, const ContactManifold& m) {
        Vec3 p = m.GetWorldSpaceContactPointOn1(0);
        float v = std::fabs((b.GetPointVelocity(p) - a.GetPointVelocity(p)).Dot(m.mWorldSpaceNormal));
        for (const Body* body : {&a, &b}) {
            uint64 id = body->GetUserData();
            if (id == 0 || id >= kMaxImpacts) continue;
            float old = speed[id].load();
            while (v > old && !speed[id].compare_exchange_weak(old, v)) {}
        }
    }
    void OnContactAdded(const Body& a, const Body& b, const ContactManifold& m, ContactSettings&) override { record(a, b, m); }
};

struct World::Impl {
    std::unique_ptr<TempAllocatorImpl> temp;
    std::unique_ptr<JobSystemThreadPool> jobs;
    BPLayerInterface bp;
    ObjectVsBroadPhase obp;
    ObjectPair pair;
    PhysicsSystem sys;
    Impacts impacts;
    std::unordered_map<int, BodyID> bodies;
    std::unordered_map<int, RMat44> prev; // la posa al passo prima, per interpolare
    std::unordered_map<int, float> mass;
    struct Joint {
        Constraint* c;
        int a, b;
    };
    std::vector<Joint> joints;
    int next_id = 1;
    float acc = 0;
    // la mano: il corpo tenuto resta un corpo libero, spinto verso il punto della mano da una forza limitata (come un
    // braccio forte): i leggeri seguono subito, i pesanti arrancano, i troppo pesanti si trascinano soltanto
    int held = -1;
    Quat hold_rot = Quat::sIdentity();
    Vector3 hand_target{0, 0, 1}, hand_vel{0, 0, 0};

    BodyInterface& bi() { return sys.GetBodyInterface(); }
};

World::World() : d(std::make_unique<Impl>()) {
    init_jolt();
    d->temp = std::make_unique<TempAllocatorImpl>(16 * 1024 * 1024);
    int threads = std::max(1, std::min(4, int(std::thread::hardware_concurrency()) - 1));
    d->jobs = std::make_unique<JobSystemThreadPool>(cMaxPhysicsJobs, cMaxPhysicsBarriers, threads);
    d->sys.Init(1024, 0, 4096, 2048, d->bp, d->obp, d->pair);
    d->sys.SetGravity(Vec3(0, 0, -9.81f));
    d->sys.SetContactListener(&d->impacts);
}

World::~World() {
    release();
    for (auto& j : d->joints) d->sys.RemoveConstraint(j.c), j.c->Release();
    for (auto& [id, b] : d->bodies) d->bi().RemoveBody(b), d->bi().DestroyBody(b);
}

void World::add_static_box(Vector3 center, Vector3 half) {
    BodyCreationSettings s(new BoxShape(J(half), 0.01f), RVec3(center.x, center.y, center.z), Quat::sIdentity(), EMotionType::Static, Layers::STATIC);
    s.mFriction = 0.7f, s.mRestitution = 0.3f;
    d->bi().CreateAndAddBody(s, EActivation::DontActivate);
}

void World::finish_static() { d->sys.OptimizeBroadPhase(); }

int World::add_bomb(Vector3 pos, Quaternion rot, float radius, Vector3 sphere_at, float cap_radius, float cap_height, Vector3 cap_at, float mass) {
    StaticCompoundShapeSettings cs;
    cs.AddShape(J(sphere_at), Quat::sIdentity(), new SphereShape(radius));
    cs.AddShape(J(cap_at), Quat::sRotation(Vec3::sAxisX(), 0.5f * JPH_PI), new CylinderShape(cap_height / 2, cap_radius, 0.002f)); // in Jolt il cilindro sta lungo y
    ShapeSettings::ShapeResult shape = cs.Create();
    BodyCreationSettings s(shape.Get(), RVec3(pos.x, pos.y, pos.z), Quat(rot.x, rot.y, rot.z, rot.w), EMotionType::Dynamic, Layers::MOVING);
    s.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
    s.mMassPropertiesOverride.mMass = mass;
    s.mFriction = 0.55f;
    s.mRestitution = 0.38f;
    s.mLinearDamping = 0.08f;  // l'aria
    s.mAngularDamping = 0.35f; // e il rotolare su pietra, che a poco a poco ferma
    s.mMotionQuality = EMotionQuality::LinearCast; // veloce non passa i muri
    s.mAllowDynamicOrKinematic = true;             // tenuto in mano diventa guidato
    int id = d->next_id++;
    s.mUserData = uint64(id);
    BodyID b = d->bi().CreateAndAddBody(s, EActivation::Activate);
    d->bodies[id] = b;
    d->prev[id] = d->bi().GetWorldTransform(b);
    d->mass[id] = mass;
    return id;
}

namespace {
int add_simple(World::Impl& d, const Shape* shape, Vector3 pos, Quaternion rot, float mass, float friction, float restitution, float ang_damp,
               bool asleep = false) {
    BodyCreationSettings s(shape, RVec3(pos.x, pos.y, pos.z), Quat(rot.x, rot.y, rot.z, rot.w), EMotionType::Dynamic, Layers::MOVING);
    s.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
    s.mMassPropertiesOverride.mMass = mass;
    s.mFriction = friction;
    s.mRestitution = restitution;
    s.mLinearDamping = 0.05f;
    s.mAngularDamping = ang_damp;
    s.mMotionQuality = EMotionQuality::LinearCast;
    int id = d.next_id++;
    s.mUserData = uint64(id);
    BodyID b = d.sys.GetBodyInterface().CreateAndAddBody(s, asleep ? EActivation::DontActivate : EActivation::Activate);
    d.bodies[id] = b;
    d.prev[id] = d.sys.GetBodyInterface().GetWorldTransform(b);
    d.mass[id] = mass;
    return id;
}
} // namespace

int World::add_cylinder(Vector3 pos, Quaternion rot, float radius, float half_height, float mass, float friction, float restitution, bool asleep) {
    // in Jolt il cilindro sta lungo y: girato perché stia lungo z
    RotatedTranslatedShapeSettings rs(Vec3::sZero(), Quat::sRotation(Vec3::sAxisX(), 0.5f * JPH_PI), new CylinderShape(half_height, radius, std::min(half_height, radius) * 0.4f));
    return add_simple(*d, rs.Create().Get(), pos, rot, mass, friction, restitution, 0.25f, asleep);
}

int World::add_capsule(Vector3 pos, Quaternion rot, float radius, float half_height, float mass, float friction, float restitution) {
    RotatedTranslatedShapeSettings rs(Vec3::sZero(), Quat::sRotation(Vec3::sAxisX(), 0.5f * JPH_PI), new CapsuleShape(half_height, radius));
    return add_simple(*d, rs.Create().Get(), pos, rot, mass, friction, restitution, 0.3f);
}

int World::add_sphere(Vector3 pos, float radius, float mass, float friction, float restitution) {
    return add_simple(*d, new SphereShape(radius), pos, QuaternionIdentity(), mass, friction, restitution, 0.6f);
}

int World::add_compound(Vector3 pos, Quaternion rot, const std::vector<HullPart>& parts, bool fixed, float density, float friction, float restitution,
                        const std::vector<Vector3>* fixed_triangles) {
    if (fixed && fixed_triangles && fixed_triangles->size() >= 3) { // fermo: la forma esatta, coi suoi triangoli
        TriangleList tl;
        for (size_t i = 0; i + 2 < fixed_triangles->size(); i += 3)
            tl.push_back(Triangle(Float3((*fixed_triangles)[i].x, (*fixed_triangles)[i].y, (*fixed_triangles)[i].z),
                                  Float3((*fixed_triangles)[i + 1].x, (*fixed_triangles)[i + 1].y, (*fixed_triangles)[i + 1].z),
                                  Float3((*fixed_triangles)[i + 2].x, (*fixed_triangles)[i + 2].y, (*fixed_triangles)[i + 2].z)));
        MeshShapeSettings ms(tl);
        ShapeSettings::ShapeResult shape = ms.Create();
        if (shape.IsValid()) {
            BodyCreationSettings s(shape.Get(), RVec3(pos.x, pos.y, pos.z), Quat(rot.x, rot.y, rot.z, rot.w), EMotionType::Static, Layers::STATIC);
            s.mFriction = friction;
            s.mRestitution = restitution;
            int id = d->next_id++;
            s.mUserData = uint64(id);
            BodyID b = d->bi().CreateAndAddBody(s, EActivation::DontActivate);
            d->bodies[id] = b;
            d->prev[id] = d->bi().GetWorldTransform(b);
            d->mass[id] = 0;
            return id;
        }
    }
    StaticCompoundShapeSettings cs;
    for (const auto& part : parts) {
        Array<Vec3> pts;
        for (const auto& q : part.points) pts.push_back(J(q));
        ConvexHullShapeSettings hs(pts, 0.004f);
        hs.mDensity = density;
        ShapeSettings::ShapeResult r = hs.Create();
        if (r.IsValid()) {
            cs.AddShape(J(part.offset), Quat::sIdentity(), r.Get());
        } else { // un guscio che non si fa (troppo sottile): una pallina grande uguale
            float rad = 0.01f;
            for (const auto& q : part.points) rad = std::max(rad, Vector3Length(q) * 0.6f);
            SphereShapeSettings ss(rad);
            ss.mDensity = density;
            cs.AddShape(J(part.offset), Quat::sIdentity(), ss.Create().Get());
        }
    }
    ShapeSettings::ShapeResult shape = cs.Create();
    if (!shape.IsValid()) return -1;
    BodyCreationSettings s(shape.Get(), RVec3(pos.x, pos.y, pos.z), Quat(rot.x, rot.y, rot.z, rot.w), fixed ? EMotionType::Static : EMotionType::Dynamic,
                           fixed ? Layers::STATIC : Layers::MOVING);
    s.mFriction = friction;
    s.mRestitution = restitution;
    s.mLinearDamping = 0.04f;
    s.mAngularDamping = 0.2f;
    if (!fixed) s.mMotionQuality = EMotionQuality::LinearCast;
    int id = d->next_id++;
    s.mUserData = uint64(id);
    BodyID b = d->bi().CreateAndAddBody(s, fixed ? EActivation::DontActivate : EActivation::Activate);
    d->bodies[id] = b;
    d->prev[id] = d->bi().GetWorldTransform(b);
    d->mass[id] = shape.Get()->GetMassProperties().mMass;
    return id;
}

Vector3 World::point_velocity(int id, Vector3 point) const {
    auto it = d->bodies.find(id);
    if (it == d->bodies.end()) return {0, 0, 0};
    return R(d->sys.GetBodyInterface().GetPointVelocity(it->second, RVec3(point.x, point.y, point.z)));
}

Vector3 World::angular_velocity(int id) const {
    auto it = d->bodies.find(id);
    if (it == d->bodies.end()) return {0, 0, 0};
    return R(d->sys.GetBodyInterface().GetAngularVelocity(it->second));
}

void World::add_impulse(int id, Vector3 impulse, Vector3 point) {
    auto it = d->bodies.find(id);
    if (it == d->bodies.end()) return;
    d->bi().AddImpulse(it->second, J(impulse), RVec3(point.x, point.y, point.z));
}

float World::mass(int id) const {
    auto it = d->mass.find(id);
    return it == d->mass.end() ? 0.f : it->second;
}

void World::joint(int a, int b, Vector3 world_point) {
    auto ib = d->bodies.find(b);
    if (ib == d->bodies.end()) return;
    PointConstraintSettings ps;
    ps.mSpace = EConstraintSpace::WorldSpace;
    ps.mPoint1 = ps.mPoint2 = RVec3(world_point.x, world_point.y, world_point.z);
    Constraint* c = nullptr;
    if (a < 0) {
        BodyLockWrite lb(d->sys.GetBodyLockInterface(), ib->second);
        if (lb.Succeeded()) c = ps.Create(Body::sFixedToWorld, lb.GetBody());
    } else {
        auto ia = d->bodies.find(a);
        if (ia == d->bodies.end()) return;
        BodyLockWrite la(d->sys.GetBodyLockInterface(), ia->second);
        BodyLockWrite lb(d->sys.GetBodyLockInterface(), ib->second);
        if (la.Succeeded() && lb.Succeeded()) c = ps.Create(la.GetBody(), lb.GetBody());
    }
    if (!c) return;
    c->AddRef();
    d->sys.AddConstraint(c);
    d->joints.push_back({c, a, b});
}

int World::add_box(Vector3 pos, Quaternion rot, Vector3 half, float mass, float friction, float restitution) {
    float cr = std::min({half.x, half.y, half.z}) * 0.3f;
    BodyCreationSettings s(new BoxShape(J(half), cr), RVec3(pos.x, pos.y, pos.z), Quat(rot.x, rot.y, rot.z, rot.w), EMotionType::Dynamic, Layers::MOVING);
    s.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
    s.mMassPropertiesOverride.mMass = mass;
    s.mFriction = friction;
    s.mRestitution = restitution;
    s.mLinearDamping = 0.05f;
    s.mAngularDamping = 0.2f;
    s.mMotionQuality = EMotionQuality::LinearCast; // le schegge vanno forte: non passano i muri
    int id = d->next_id++;
    s.mUserData = uint64(id);
    BodyID b = d->bi().CreateAndAddBody(s, EActivation::Activate);
    d->bodies[id] = b;
    d->prev[id] = d->bi().GetWorldTransform(b);
    d->mass[id] = mass;
    return id;
}

void World::remove(int id) {
    for (auto& j : d->joints)
        if (j.a == id || j.b == id) d->sys.RemoveConstraint(j.c), j.c->Release(), j.c = nullptr;
    std::erase_if(d->joints, [](const Impl::Joint& j) { return j.c == nullptr; });
    auto it = d->bodies.find(id);
    if (it == d->bodies.end()) return;
    if (d->held == id) release();
    d->bi().RemoveBody(it->second);
    d->bi().DestroyBody(it->second);
    d->bodies.erase(it);
    d->prev.erase(id);
    d->mass.erase(id);
}

void World::set_velocity(int id, Vector3 linear, Vector3 angular) {
    auto it = d->bodies.find(id);
    if (it == d->bodies.end()) return;
    d->bi().SetLinearAndAngularVelocity(it->second, J(linear), J(angular));
}

void World::step(float dt, const std::function<void(float)>& after_step) {
    d->acc += std::min(dt, 0.1f);
    while (d->acc >= kStep) {
        for (auto& [id, b] : d->bodies) d->prev[id] = d->bi().GetWorldTransform(b);
        // il corpo tenuto: la velocità che lo porta alla mano (12 al secondo della distanza, al più 18 m/s), raggiunta con
        // una forza al più di 950 N che tiene conto anche del suo peso; la rotazione portata a com'era quando lo si è preso,
        // tanto più lentamente quanto più è pesante
        if (auto it = d->bodies.find(d->held); it != d->bodies.end()) {
            BodyID b = it->second;
            float m = d->mass.count(d->held) ? std::max(d->mass[d->held], 0.01f) : 1.f;
            Vec3 x = Vec3(d->bi().GetCenterOfMassPosition(b));
            Vec3 v = d->bi().GetLinearVelocity(b);
            Vec3 vdes = (J(d->hand_target) - x) * 12.f;
            if (vdes.Length() > 18.f) vdes = vdes.Normalized() * 18.f;
            Vec3 F = (vdes - v) * (m / kStep) + Vec3(0, 0, 9.81f * m);
            const float Fmax = 950.f;
            if (F.Length() > Fmax) F = F.Normalized() * Fmax;
            d->bi().AddForce(b, F);
            Quat q = d->bi().GetRotation(b);
            Quat dq = (d->hold_rot * q.Conjugated()).Normalized();
            if (dq.GetW() < 0) dq = -dq;
            Vec3 axis;
            float ang;
            dq.GetAxisAngle(axis, ang);
            Vec3 wdes = ang > 1e-4f ? axis * (ang * 8.f) : Vec3::sZero();
            Vec3 w = d->bi().GetAngularVelocity(b);
            float k = std::min(1.f, 3.f / (m + 2.f));
            d->bi().SetAngularVelocity(b, w + (wdes - w) * k);
            d->hand_vel = R(v);
        }
        d->sys.Update(kStep, 1, d->temp.get(), d->jobs.get());
        if (after_step) after_step(kStep);
        d->acc -= kStep;
    }
}

float World::alpha() const { return d->acc / kStep; }

::Matrix World::transform(int id, bool interpolated) const {
    auto it = d->bodies.find(id);
    if (it == d->bodies.end()) return MatrixIdentity();
    RMat44 now = d->sys.GetBodyInterface().GetWorldTransform(it->second);
    Quat q = now.GetQuaternion();
    Vec3 p = Vec3(now.GetTranslation());
    if (interpolated) {
        auto pv = d->prev.find(id);
        if (pv != d->prev.end()) {
            float a = alpha();
            Quat q0 = pv->second.GetQuaternion();
            q = q0.SLERP(q, a);
            p = Vec3(pv->second.GetTranslation()) * (1 - a) + p * a;
        }
    }
    ::Matrix r = QuaternionToMatrix({q.GetX(), q.GetY(), q.GetZ(), q.GetW()});
    return MatrixMultiply(r, MatrixTranslate(p.GetX(), p.GetY(), p.GetZ()));
}

Vector3 World::velocity(int id) const {
    auto it = d->bodies.find(id);
    if (it == d->bodies.end()) return {0, 0, 0};
    return R(d->sys.GetBodyInterface().GetLinearVelocity(it->second));
}

bool World::asleep(int id) const {
    auto it = d->bodies.find(id);
    return it == d->bodies.end() || !d->sys.GetBodyInterface().IsActive(it->second);
}

void World::grab(int id, Vector3 world_point) {
    release();
    auto it = d->bodies.find(id);
    if (it == d->bodies.end() || !is_dynamic(id)) return;
    d->hold_rot = d->bi().GetRotation(it->second);
    d->hand_target = world_point, d->hand_vel = {0, 0, 0};
    d->held = id;
    d->bi().ActivateBody(it->second);
}

void World::hand_to(Vector3 target) { d->hand_target = target; }

void World::release() { d->held = -1; } // lasciato, va con la velocità che ha (il lancio)

void World::release(Vector3 velocity, Vector3 spin) {
    auto it = d->bodies.find(d->held);
    d->held = -1;
    if (it == d->bodies.end()) return;
    d->bi().SetLinearAndAngularVelocity(it->second, J(velocity), J(spin));
}

Vector3 World::hand_velocity() const { return d->hand_vel; }

void World::punt(int id, Vector3 dir, float impulse, Vector3 point, float max_speed) {
    auto it = d->bodies.find(id);
    if (it == d->bodies.end() || !is_dynamic(id)) return;
    float m = d->mass.count(id) ? std::max(d->mass[id], 0.01f) : 1.f;
    float j = std::min(impulse, m * max_speed);
    d->bi().AddImpulse(it->second, J(Vector3Scale(Vector3Normalize(dir), j)), RVec3(point.x, point.y, point.z));
}

bool World::is_dynamic(int id) const {
    auto it = d->bodies.find(id);
    return it != d->bodies.end() && d->sys.GetBodyInterface().GetMotionType(it->second) == EMotionType::Dynamic;
}

void World::set_mass(int id, float mass) {
    auto it = d->bodies.find(id);
    if (it == d->bodies.end() || mass <= 0) return;
    BodyLockWrite lock(d->sys.GetBodyLockInterface(), it->second);
    if (!lock.Succeeded()) return;
    MotionProperties* mp = lock.GetBody().GetMotionProperties();
    if (!mp) return;
    MassProperties props = lock.GetBody().GetShape()->GetMassProperties();
    props.ScaleToMass(mass);
    mp->SetMassProperties(EAllowedDOFs::All, props);
    d->mass[id] = mass;
}

int World::held() const { return d->held; }

int World::pick(Ray ray, float max_dist, Vector3* hit) const {
    RRayCast rc{RVec3(ray.position.x, ray.position.y, ray.position.z), J(Vector3Scale(ray.direction, max_dist))};
    RayCastResult res;
    if (!d->sys.GetNarrowPhaseQuery().CastRay(rc, res)) return -1;
    for (const auto& [id, b] : d->bodies)
        if (b == res.mBodyID) {
            if (hit) *hit = R(Vec3(rc.GetPointOnRay(res.mFraction)));
            return id;
        }
    return -1;
}

bool World::raycast(Vector3 origin, Vector3 dir, float max_dist, Vector3* hit, Vector3* normal) const {
    RRayCast rc{RVec3(origin.x, origin.y, origin.z), J(Vector3Scale(Vector3Normalize(dir), max_dist))};
    RayCastResult res;
    if (!d->sys.GetNarrowPhaseQuery().CastRay(rc, res)) return false;
    RVec3 p = rc.GetPointOnRay(res.mFraction);
    if (hit) *hit = R(Vec3(p));
    if (normal) {
        BodyLockRead lock(d->sys.GetBodyLockInterface(), res.mBodyID);
        if (lock.Succeeded()) *normal = R(lock.GetBody().GetWorldSpaceSurfaceNormal(res.mSubShapeID2, p));
    }
    return true;
}

void World::blast(Vector3 center, float radius, float impulse, float max_speed) {
    for (auto& [id, b] : d->bodies) {
        if (id == d->held) continue;
        Vec3 p = Vec3(d->bi().GetCenterOfMassPosition(b));
        Vec3 dv = p - J(center);
        float dist = dv.Length();
        if (dist > radius) continue;
        float k = 1 - dist / radius;
        Vec3 dir = dist > 1e-3f ? dv / dist : Vec3(0, 0, 1);
        dir = (dir + Vec3(0, 0, 0.35f)).Normalized(); // l'onda solleva un po'
        float m = d->mass.count(id) ? d->mass[id] : 1.f;
        float J = std::min(impulse, m * max_speed) * k * k;
        d->bi().AddImpulse(b, dir * J);
        d->bi().AddAngularImpulse(b, Vec3(dir.GetY(), -dir.GetX(), 0.3f) * (J * 0.02f * std::min(1.f, m * 5)));
    }
}

float World::take_impact(int id) {
    if (id <= 0 || id >= kMaxImpacts) return 0;
    return d->impacts.speed[size_t(id)].exchange(0);
}

} // namespace physics
