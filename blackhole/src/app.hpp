#pragma once

// État de l'application partagé entre la boucle principale (main.cpp) et le
// panneau de contrôle (ui.cpp). Version minimale : un trou noir, son disque
// d'accrétion et le fond de galaxie déformé par la lentille gravitationnelle.

#include <algorithm>
#include <cmath>

struct Vec3 {
    float x, y, z;
};
inline Vec3 operator-(Vec3 a) { return {-a.x, -a.y, -a.z}; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vec3 normalize(Vec3 a)
{
    float l = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
    return {a.x / l, a.y / l, a.z / l};
}

// Unité de la scène : rayon de Schwarzschild d'un trou noir de 10 masses
// solaires (29,5 km). La caméra et le disque sont mesurés dans cette unité ;
// le trou noir, lui, grossit avec sa masse (rs = 2,95 km par masse solaire).
constexpr float kRefMass = 10.0f;       // masses solaires
constexpr float kUnitKm = 29.532f;      // km par unité de scène
constexpr float kMinMass = 3.0f;
constexpr float kMaxMass = 50.0f;

constexpr float kMinDistance = 2.5f;   // en unités de scène
constexpr float kMaxDistance = 150.0f;
constexpr float kMaxPitch = 1.5f;      // ~86°, évite le basculement aux pôles

constexpr float kMinScale = 0.25f;
constexpr float kMaxScale = 1.0f;

// Caméra en orbite autour du trou noir (placé à l'origine).
// Les vitesses donnent un mouvement fluide avec inertie.
struct OrbitCamera {
    float yaw = 0.0f;
    float pitch = 0.09f;      // légèrement au-dessus du disque
    float distance = 22.0f;
    float targetDistance = 22.0f;
    float fovY = 1.0f;        // ~57°

    float yawVel = 0.0f;      // rad/s
    float pitchVel = 0.0f;    // rad/s
    bool autoOrbit = false;
    float autoOrbitSpeed = 0.12f;   // rad/s

    Vec3 position() const
    {
        return {distance * std::cos(pitch) * std::sin(yaw),
                distance * std::sin(pitch),
                distance * std::cos(pitch) * std::cos(yaw)};
    }

    void update(float dt, bool dragging)
    {
        if (!dragging) {
            yaw += yawVel * dt;
            pitch += pitchVel * dt;
            float damping = std::exp(-3.0f * dt);
            yawVel *= damping;
            pitchVel *= damping;
        }
        if (autoOrbit)
            yaw += autoOrbitSpeed * dt;
        if (pitch > kMaxPitch || pitch < -kMaxPitch) {
            pitch = std::clamp(pitch, -kMaxPitch, kMaxPitch);
            pitchVel = 0.0f;
        }
        // Zoom lissé.
        distance += (targetDistance - distance) * (1.0f - std::exp(-8.0f * dt));
    }
};

// Disque d'accrétion (envoyé au shader comme uniforms).
struct DiskSettings {
    float innerRadius = 3.0f;       // en unités de scène ; jamais sous l'ISCO (3 rs)
    float outerRadius = 12.0f;
    float maxTemperature = 4500.0f; // K
    float brightness = 1.6f;
    int clumpCount = 14;            // amas de gaz chaud (32 au plus)
};

struct App {
    OrbitCamera camera;
    bool dragging = false;
    double lastX = 0.0, lastY = 0.0;
    double lastMoveTime = 0.0;
    bool showDisk = true;
    bool showUi = true;

    // Temps de simulation en unités rs/c. simSpeed = unités par seconde réelle.
    double simTime = 0.0;
    float simSpeed = 10.0f;
    bool paused = false;

    float renderScale = 0.5f;   // fraction de la taille de la fenêtre
    bool autoScale = true;      // résolution réglée pour tenir targetFps
    float targetFps = 30.0f;
    int maxSteps = 200;         // garde-fou : nombre max de pas par rayon
    float exposure = 1.0f;

    DiskSettings disk;
    float massSolar = kRefMass;  // masse du trou noir (masses solaires)

    // Rayon de l'horizon en unités de scène.
    float holeScale() const { return massSolar / kRefMass; }
};

// Garde le disque et la caméra hors du trou noir quand sa masse change :
// le bord intérieur ne descend pas sous la dernière orbite stable (3 rs).
inline void clampToHole(App& app)
{
    const float rs = app.holeScale();
    DiskSettings& d = app.disk;
    d.innerRadius = std::max(d.innerRadius, 3.0f * rs);
    d.outerRadius = std::max(d.outerRadius, d.innerRadius + 0.5f * rs);
    const float minCam = std::max(kMinDistance, 2.5f * rs);
    app.camera.targetDistance = std::max(app.camera.targetDistance, minCam);
    // La caméra elle-même aussi, sinon elle se retrouverait dans l'horizon
    // le temps que le zoom lissé la rattrape (image toute noire).
    app.camera.distance = std::max(app.camera.distance, minCam);
}

// Recentre la caméra (garde l'orbite automatique telle quelle).
inline void resetCamera(App& app)
{
    bool autoOrbit = app.camera.autoOrbit;
    app.camera = OrbitCamera{};
    app.camera.autoOrbit = autoOrbit;
}
