// Moteur de rendu ray tracing d'un trou noir (OpenGL 3.3 + GLFW + glad).
// Version minimale : le trou noir, son disque d'accrétion et le fond de
// galaxie déformé par la lentille gravitationnelle. Rien d'autre.
//
// Le CPU ne fait presque rien : il ouvre la fenêtre, gère la caméra et le
// temps, puis dessine des triangles plein écran. Tout le ray tracing se passe
// dans le fragment shader (shaders/blackhole.frag), un rayon par pixel.
//
// Pour tourner sur une carte graphique intégrée (Intel HD/UHD), trois passes :
//   1. au démarrage, le fond de galaxie est calculé une fois dans une cubemap
//      (shaders/sky.frag) : le ray tracer n'a plus qu'à lire une texture ;
//   2. à chaque image, le ray tracing est fait dans une image plus petite que
//      la fenêtre (résolution réglée automatiquement pour tenir ~30 FPS) ;
//   3. present.frag agrandit cette image à la taille de la fenêtre.
//
// Commandes :
//   clic gauche + glisser   : tourner autour du trou noir (avec inertie)
//   flèches ou ZQSD / WASD  : tourner autour du trou noir
//   molette ou Page↑ / Page↓: zoom
//   Espace                  : orbite automatique de la caméra
//   P                       : pause
//   H                       : afficher / cacher le disque d'accrétion
//   C                       : recentrer la caméra
//   F1 ou Tab               : afficher / cacher le panneau
//   Échap                   : quitter
//
// Options :
//   --fps N         : FPS visé par la résolution automatique (30 par défaut)
//   --scale S       : résolution fixe, S = fraction de la fenêtre (0.25 à 1)
//   --sky N         : taille d'une face du fond de ciel (1024 par défaut)
//   --screenshot image.ppm [--width W --height H] [--no-disk] [--time T]
//                [--yaw A] [--pitch A] [--distance D]
//                   : rend une seule image hors écran puis quitte
//   --bench N       : rend N images hors écran et affiche le temps moyen
//   --mass M        : masse du trou noir en masses solaires (3 à 50, 10 par défaut)
//   --disk-in K / --disk-out K : bords du disque en km
//   --disk-temp T   : température maximale du disque (K)

#include <glad/gl.h>
#include <GLFW/glfw3.h>

#include "app.hpp"
#include "shader.hpp"
#include "ui.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

std::string shaderDir = BH_SHADER_DIR;

bool hasShaders(const std::string& dir)
{
    return std::ifstream(dir + "/blackhole.frag").good() && std::ifstream(dir + "/sky.frag").good();
}

// Les shaders sont lus dans les sources. Si ce dossier a été déplacé, on
// prend la copie placée à côté de l'exécutable par CMake.
void findShaderDir(const char* argv0)
{
    if (hasShaders(shaderDir)) return;
    std::string exe = argv0 ? argv0 : "";
    const size_t slash = exe.find_last_of("/\\");
    const std::string besideExe = (slash == std::string::npos ? std::string(".") : exe.substr(0, slash)) + "/shaders";
    for (const std::string& dir : {besideExe, std::string("shaders"), std::string("blackhole/shaders")}) {
        if (hasShaders(dir)) {
            std::cerr << "Shaders introuvables dans " << shaderDir << ", utilisation de " << dir << "\n";
            shaderDir = dir;
            return;
        }
    }
    std::cerr << "Shaders introuvables dans " << shaderDir << ".\n"
              << "Recompilez le projet depuis un dossier complet (cmake --build build).\n";
}

// Les trois programmes et leurs uniforms (cherchés une seule fois).
struct Programs {
    GLuint sky = 0, trace = 0, present = 0;

    GLint skyFace = -1, skyFaceSize = -1;
    GLint resolution = -1, time = -1, camPos = -1, rayRight = -1, rayUp = -1, camForward = -1,
          disk = -1, maxSteps = -1, skyTex = -1;
    GLint diskIn = -1, diskOut = -1, diskTemp = -1, diskBrightness = -1, clumpCount = -1, obsShift = -1,
          skyShift = -1, clumpA = -1, clumpB = -1;
    GLint image = -1, outputSize = -1, exposure = -1;

    void destroy()
    {
        glDeleteProgram(sky);
        glDeleteProgram(trace);
        glDeleteProgram(present);
        sky = trace = present = 0;
    }
};

bool buildPrograms(Programs& out)
{
    const std::string vert = shaderDir + "/fullscreen.vert";
    const std::string noise = shaderDir + "/noise.glsl";
    Programs p;
    p.sky = loadShaderProgram({vert}, {noise, shaderDir + "/sky.frag"});
    p.trace = loadShaderProgram({vert}, {noise, shaderDir + "/blackhole.frag"});
    p.present = loadShaderProgram({vert}, {shaderDir + "/present.frag"});
    if (!p.sky || !p.trace || !p.present) {
        p.destroy();
        return false;
    }

    p.skyFace = glGetUniformLocation(p.sky, "uFace");
    p.skyFaceSize = glGetUniformLocation(p.sky, "uFaceSize");

    auto t = [&](const char* name) { return glGetUniformLocation(p.trace, name); };
    p.resolution = t("uResolution");
    p.time = t("uTime");
    p.camPos = t("uCamPos");
    p.rayRight = t("uRayRight");
    p.rayUp = t("uRayUp");
    p.camForward = t("uCamForward");
    p.disk = t("uDisk");
    p.maxSteps = t("uMaxSteps");
    p.skyTex = t("uSky");
    p.diskIn = t("uDiskIn");
    p.diskOut = t("uDiskOut");
    p.diskTemp = t("uDiskTemp");
    p.diskBrightness = t("uDiskBrightness");
    p.clumpCount = t("uClumpCount");
    p.obsShift = t("uObsShift");
    p.skyShift = t("uSkyShift");
    p.clumpA = t("uClumpA");
    p.clumpB = t("uClumpB");

    p.image = glGetUniformLocation(p.present, "uImage");
    p.outputSize = glGetUniformLocation(p.present, "uOutputSize");
    p.exposure = glGetUniformLocation(p.present, "uExposure");

    out = p;
    return true;
}

// Calcule le fond de galaxie une fois pour toutes dans une cubemap.
// R11F_G11F_B10F : couleurs HDR (étoiles > 1) pour 4 octets par texel.
GLuint bakeSky(const Programs& prog, GLuint vao, int size)
{
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_CUBE_MAP, tex);
    for (int face = 0; face < 6; ++face)
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_R11F_G11F_B10F, size, size, 0,
                     GL_RGB, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, size, size);
    glUseProgram(prog.sky);
    glUniform1f(prog.skyFaceSize, float(size));
    glBindVertexArray(vao);
    // Une face par appel (et glFinish) : chaque appel reste court, Windows ne
    // croit pas que la carte graphique est bloquée (délai TDR de 2 s).
    for (int face = 0; face < 6; ++face) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, tex, 0);
        glUniform1i(prog.skyFace, face);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glFinish();
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);

    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
    return tex;
}

// Image (basse résolution) dans laquelle le ray tracer dessine.
struct TraceTarget {
    GLuint tex = 0, fbo = 0;
    int width = 0, height = 0;

    void resize(int w, int h)
    {
        if (w == width && h == height) return;
        width = w;
        height = h;
        if (!tex) {
            glGenTextures(1, &tex);
            glGenFramebuffers(1, &fbo);
        }
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R11F_G11F_B10F, w, h, 0, GL_RGB, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void destroy()
    {
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &tex);
        *this = {};
    }
};

// Taille de l'image de ray tracing pour une fenêtre donnée. L'échelle est
// arrondie au 1/20 pour ne pas réallouer la texture à chaque image.
void traceSize(int outW, int outH, float scale, int& w, int& h)
{
    float s = std::round(scale * 20.0f) / 20.0f;
    w = std::max(1, int(std::lround(outW * s)));
    h = std::max(1, int(std::lround(outH * s)));
}

// Même tirage pseudo-aléatoire que hash33() dans shaders/noise.glsl.
void hash33(float x, float y, float z, float out[3])
{
    auto fract = [](float v) { return v - std::floor(v); };
    float p[3] = {fract(x * 0.1031f), fract(y * 0.1030f), fract(z * 0.0973f)};
    float d = p[0] * (p[1] + 33.33f) + p[1] * (p[0] + 33.33f) + p[2] * (p[2] + 33.33f);
    for (float& v : p) v += d;
    out[0] = fract((p[0] + p[1]) * p[2]);
    out[1] = fract((p[0] + p[0]) * p[1]);
    out[2] = fract((p[1] + p[0]) * p[0]);
}

// Constantes des amas de gaz chaud du disque (voir diskClumps() dans
// blackhole.frag). Elles ne dépendent que de l'amas et des rayons du disque :
// les calculer ici (32 amas, une fois par image) évite au GPU un tirage
// aléatoire, deux racines et une division par amas pour chaque pixel du disque.
// disk : rayons en rs du trou noir.
void setClumpUniforms(const Programs& prog, const DiskSettings& disk)
{
    constexpr int kMaxClumps = 32;
    constexpr float kClumpLife = 900.0f;   // durée moyenne de la chute jusqu'au bord intérieur
    const float twoSqrtM = 2.0f * std::sqrt(0.5f);
    float a[kMaxClumps * 4], b[kMaxClumps * 4];
    for (int i = 0; i < kMaxClumps; ++i) {
        float h[3];
        hash33(float(i) * 1.73f + 0.5f, 3.1f, 9.2f, h);
        float life = kClumpLife * (0.7f + 0.6f * h[0]);
        float r0 = std::max(disk.outerRadius - 1.0f - 2.5f * h[2], disk.innerRadius + 0.5f);
        float vr = (r0 - disk.innerRadius) / life;
        float k = twoSqrtM / vr;
        float* A = a + i * 4;
        float* B = b + i * 4;
        A[0] = life;
        A[1] = h[1] * life;
        A[2] = r0;
        A[3] = vr;
        B[0] = h[0] * 6.2831853f - k / std::sqrt(r0);
        B[1] = k;
        B[2] = 0.7f + 0.6f * h[1];
        B[3] = 0.0f;
    }
    glUniform4fv(prog.clumpA, kMaxClumps, a);
    glUniform4fv(prog.clumpB, kMaxClumps, b);
}

// Passe 2 : ray tracing dans target.
void traceFrame(const Programs& prog, GLuint vao, GLuint skyTex, const TraceTarget& target,
                const App& app, float time)
{
    const OrbitCamera& cam = app.camera;
    // Le shader compte en rayons de Schwarzschild du trou noir : on divise
    // les longueurs de la scène (caméra, disque) par sa taille, et le temps
    // aussi (un trou noir plus lourd fait tourner son gaz plus lentement).
    const float rs = app.holeScale();
    DiskSettings disk = app.disk;
    disk.innerRadius /= rs;
    disk.outerRadius /= rs;
    time /= rs;
    Vec3 world = cam.position();
    Vec3 pos = {world.x / rs, world.y / rs, world.z / rs};
    Vec3 forward = normalize(-pos);
    Vec3 right = normalize(cross(forward, {0.0f, 1.0f, 0.0f}));
    Vec3 up = cross(right, forward);

    glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
    glViewport(0, 0, target.width, target.height);
    glUseProgram(prog.trace);
    glUniform2f(prog.resolution, float(target.width), float(target.height));
    glUniform1f(prog.time, time);
    glUniform3f(prog.camPos, pos.x, pos.y, pos.z);
    // Champ de vision et proportions de l'image appliqués ici une fois pour
    // toutes, plutôt qu'une tangente et une division par pixel dans le shader.
    const float tanHalf = std::tan(cam.fovY * 0.5f);
    const float sx = tanHalf * float(target.width) / float(target.height);
    glUniform3f(prog.rayRight, right.x * sx, right.y * sx, right.z * sx);
    glUniform3f(prog.rayUp, up.x * tanHalf, up.y * tanHalf, up.z * tanHalf);
    glUniform3f(prog.camForward, forward.x, forward.y, forward.z);
    glUniform1i(prog.disk, app.showDisk ? 1 : 0);
    glUniform1i(prog.maxSteps, app.maxSteps);
    glUniform1f(prog.diskIn, disk.innerRadius);
    glUniform1f(prog.diskOut, disk.outerRadius);
    glUniform1f(prog.diskTemp, disk.maxTemperature);
    glUniform1f(prog.diskBrightness, disk.brightness);
    glUniform1i(prog.clumpCount, disk.clumpCount);
    setClumpUniforms(prog, disk);
    // Décalage vers le bleu reçu par la caméra immobile à la distance r :
    // g = 1 / sqrt(1 - rs / r). Le ciel reçoit ×g⁴ en luminosité et une
    // teinte plus bleue (0,72 ; 1 ; 1,38)^log2(g).
    const float g = 1.0f / std::sqrt(std::max(1.0f - rs / cam.distance, 0.05f));
    const float lg = std::log2(g), g4 = g * g * g * g;
    glUniform1f(prog.obsShift, g);
    glUniform3f(prog.skyShift, g4 * std::pow(0.72f, lg), g4, g4 * std::pow(1.38f, lg));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, skyTex);
    glUniform1i(prog.skyTex, 0);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

// Passe 3 : agrandissement, exposition, tone mapping vers outFbo (0 = fenêtre).
void presentFrame(const Programs& prog, GLuint vao, const TraceTarget& target, GLuint outFbo,
                  int outW, int outH, const App& app)
{
    glBindFramebuffer(GL_FRAMEBUFFER, outFbo);
    glViewport(0, 0, outW, outH);
    glUseProgram(prog.present);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, target.tex);
    glUniform1i(prog.image, 0);
    glUniform2f(prog.outputSize, float(outW), float(outH));
    glUniform1f(prog.exposure, app.exposure);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

App* appOf(GLFWwindow* window) { return static_cast<App*>(glfwGetWindowUserPointer(window)); }

void onMouseButton(GLFWwindow* window, int button, int action, int)
{
    App* app = appOf(window);
    if (button != GLFW_MOUSE_BUTTON_LEFT) return;
    if (action == GLFW_PRESS && uiWantsMouse()) return;   // clic sur le panneau
    double now = glfwGetTime();
    app->dragging = (action == GLFW_PRESS);
    // Au clic, ou si la souris était immobile avant le relâchement : pas d'élan.
    if (app->dragging || now - app->lastMoveTime > 0.1) {
        app->camera.yawVel = 0.0f;
        app->camera.pitchVel = 0.0f;
    }
    glfwGetCursorPos(window, &app->lastX, &app->lastY);
    app->lastMoveTime = now;
}

void onCursorPos(GLFWwindow* window, double x, double y)
{
    App* app = appOf(window);
    if (!app->dragging) return;
    const float k = 0.005f;
    float dYaw = -float(x - app->lastX) * k;
    float dPitch = float(y - app->lastY) * k;
    app->camera.yaw += dYaw;
    app->camera.pitch = std::clamp(app->camera.pitch + dPitch, -kMaxPitch, kMaxPitch);

    // On mémorise la vitesse du geste pour l'élan au relâchement.
    double now = glfwGetTime();
    float dt = float(std::max(now - app->lastMoveTime, 1e-3));
    app->camera.yawVel = std::clamp(dYaw / dt, -4.0f, 4.0f);
    app->camera.pitchVel = std::clamp(dPitch / dt, -4.0f, 4.0f);
    app->lastMoveTime = now;
    app->lastX = x;
    app->lastY = y;
}

void zoom(OrbitCamera& cam, float steps)
{
    cam.targetDistance = std::clamp(cam.targetDistance * std::pow(0.88f, steps), kMinDistance, kMaxDistance);
}

void onScroll(GLFWwindow* window, double, double dy)
{
    if (uiWantsMouse()) return;
    zoom(appOf(window)->camera, float(dy));
}

void onKey(GLFWwindow* window, int key, int, int action, int)
{
    if (action != GLFW_PRESS) return;
    App* app = appOf(window);
    if (key == GLFW_KEY_F1 || key == GLFW_KEY_TAB) {
        app->showUi = !app->showUi;
        return;
    }
    if (uiWantsKeyboard()) return;
    if (key == GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(window, GLFW_TRUE);
    if (key == GLFW_KEY_SPACE) app->camera.autoOrbit = !app->camera.autoOrbit;
}

// Les commandes "lettre" passent par les caractères tapés : elles suivent
// la disposition du clavier (AZERTY, QWERTY...).
void onChar(GLFWwindow* window, unsigned int c)
{
    if (uiWantsKeyboard()) return;
    App& a = *appOf(window);
    switch (c) {
    case 'p': case 'P': a.paused = !a.paused; break;
    case 'h': case 'H': a.showDisk = !a.showDisk; break;
    case 'c': case 'C': resetCamera(a); break;
    default: break;
    }
}

// Touches maintenues : rotation et zoom continus.
// ZQSD / WASD sont lues par position physique (GLFW_KEY_W = Z en AZERTY).
void handleHeldKeys(GLFWwindow* window, App& app, float dt)
{
    if (uiWantsKeyboard()) return;
    auto down = [&](int k) { return glfwGetKey(window, k) == GLFW_PRESS; };
    const float accel = 6.0f * dt;   // vitesse cible ~1,2 rad/s
    OrbitCamera& cam = app.camera;
    if (down(GLFW_KEY_LEFT)  || down(GLFW_KEY_A)) cam.yawVel   = std::max(cam.yawVel - accel, -1.2f);
    if (down(GLFW_KEY_RIGHT) || down(GLFW_KEY_D)) cam.yawVel   = std::min(cam.yawVel + accel,  1.2f);
    if (down(GLFW_KEY_UP)    || down(GLFW_KEY_W)) cam.pitchVel = std::min(cam.pitchVel + accel, 1.0f);
    if (down(GLFW_KEY_DOWN)  || down(GLFW_KEY_S)) cam.pitchVel = std::max(cam.pitchVel - accel, -1.0f);
    if (down(GLFW_KEY_PAGE_UP))   zoom(cam, 3.0f * dt);
    if (down(GLFW_KEY_PAGE_DOWN)) zoom(cam, -3.0f * dt);
}

bool writePPM(const std::string& path, int w, int h)
{
    std::vector<unsigned char> pixels(size_t(w) * h * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());

    std::ofstream out(path, std::ios::binary);
    if (!out) {
        std::cerr << "Impossible d'écrire " << path << "\n";
        return false;
    }
    out << "P6\n" << w << " " << h << "\n255\n";
    for (int y = h - 1; y >= 0; --y) // OpenGL lit de bas en haut
        out.write(reinterpret_cast<const char*>(&pixels[size_t(y) * w * 3]), std::streamsize(w) * 3);
    std::cout << "Image enregistrée : " << path << "\n";
    return true;
}

// Rendu hors écran : une image enregistrée en PPM (--screenshot), ou N images
// chronométrées (--bench).
int renderOffscreen(const Programs& prog, GLuint vao, GLuint skyTex, App& app, int w, int h,
                    const std::string& path, int benchFrames)
{
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        std::cerr << "Framebuffer incomplet\n";
        return EXIT_FAILURE;
    }

    TraceTarget target;
    int tw, th;
    traceSize(w, h, app.renderScale, tw, th);
    target.resize(tw, th);

    const int frames = std::max(1, benchFrames);
    const double t0 = app.simTime;
    // Une image de chauffe (compilation paresseuse des shaders par le pilote).
    traceFrame(prog, vao, skyTex, target, app, float(t0));
    glFinish();
    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < frames; ++i) {
        traceFrame(prog, vao, skyTex, target, app, float(t0 + i * app.simSpeed / 60.0));
        presentFrame(prog, vao, target, fbo, w, h, app);
        glFinish();
    }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

    int code = EXIT_SUCCESS;
    if (benchFrames > 0) {
        std::cout << "Rendu " << tw << "x" << th << " -> " << w << "x" << h << " : "
                  << ms / frames << " ms par image (" << 1000.0 * frames / ms << " FPS)\n";
    }
    if (!path.empty()) {
        traceFrame(prog, vao, skyTex, target, app, float(t0));
        presentFrame(prog, vao, target, fbo, w, h, app);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        if (!writePPM(path, w, h)) code = EXIT_FAILURE;
    }

    target.destroy();
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    return code;
}

// Résolution automatique : on mesure le temps GPU du ray tracing avec une
// requête de chronométrage (sans bloquer : le résultat est lu quand il est
// prêt) et on ajuste l'échelle pour tenir le budget. Le coût est
// proportionnel au nombre de pixels, donc à l'échelle au carré.
struct AutoResolution {
    GLuint query = 0;
    bool pending = false;
    float lastMs = 0.0f;   // dernier temps GPU mesuré

    void begin()
    {
        if (!query) glGenQueries(1, &query);
        if (!pending) glBeginQuery(GL_TIME_ELAPSED, query);
    }

    void end()
    {
        if (!pending) {
            glEndQuery(GL_TIME_ELAPSED);
            pending = true;
        }
    }

    void update(App& app)
    {
        if (!pending) return;
        GLint ready = 0;
        glGetQueryObjectiv(query, GL_QUERY_RESULT_AVAILABLE, &ready);
        if (!ready) return;
        GLuint64 ns = 0;
        glGetQueryObjectui64v(query, GL_QUERY_RESULT, &ns);
        pending = false;
        lastMs = float(ns / 1.0e6);
        if (!app.autoScale) return;
        double ms = std::max(0.1, ns / 1.0e6);
        // 85 % de la durée d'une image pour le ray tracing, le reste pour
        // l'affichage, le panneau et la synchronisation.
        double budgetMs = 0.85 * 1000.0 / app.targetFps;
        float ideal = app.renderScale * float(std::sqrt(budgetMs / ms));
        // Lissé pour éviter que la résolution ne "pompe".
        app.renderScale += 0.15f * (ideal - app.renderScale);
        app.renderScale = std::clamp(app.renderScale, kMinScale, kMaxScale);
    }
};

} // namespace

int main(int argc, char** argv)
{
    App app;
    std::string screenshotPath;
    int benchFrames = 0;
    int width = 1280, height = 720;
    float fixedScale = -1.0f;
    int skySize = 1024;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        bool hasValue = i + 1 < argc;
        if (arg == "--screenshot" && hasValue) screenshotPath = argv[++i];
        else if (arg == "--bench" && hasValue) benchFrames = std::max(1, std::atoi(argv[++i]));
        else if (arg == "--width" && hasValue) width = std::max(16, std::atoi(argv[++i]));
        else if (arg == "--height" && hasValue) height = std::max(16, std::atoi(argv[++i]));
        else if (arg == "--scale" && hasValue) fixedScale = float(std::atof(argv[++i]));
        else if (arg == "--fps" && hasValue) app.targetFps = float(std::max(5.0, std::atof(argv[++i])));
        else if (arg == "--sky" && hasValue) skySize = std::clamp(std::atoi(argv[++i]), 128, 4096);
        else if (arg == "--no-disk") app.showDisk = false;
        else if (arg == "--time" && hasValue) app.simTime = std::atof(argv[++i]);
        else if (arg == "--yaw" && hasValue) app.camera.yaw = float(std::atof(argv[++i]));
        else if (arg == "--pitch" && hasValue) app.camera.pitch = float(std::atof(argv[++i]));
        else if (arg == "--distance" && hasValue)
            app.camera.distance = app.camera.targetDistance =
                std::clamp(float(std::atof(argv[++i])), kMinDistance, kMaxDistance);
        else if (arg == "--shaders" && hasValue) shaderDir = argv[++i];
        else if (arg == "--mass" && hasValue)
            app.massSolar = std::clamp(float(std::atof(argv[++i])), kMinMass, kMaxMass);
        else if (arg == "--disk-in" && hasValue) app.disk.innerRadius = float(std::atof(argv[++i])) / kUnitKm;
        else if (arg == "--disk-out" && hasValue) app.disk.outerRadius = float(std::atof(argv[++i])) / kUnitKm;
        else if (arg == "--disk-temp" && hasValue) app.disk.maxTemperature = float(std::atof(argv[++i]));
    }
    findShaderDir(argc > 0 ? argv[0] : nullptr);
    clampToHole(app);
    app.camera.distance = std::max(app.camera.distance, app.camera.targetDistance);
    const bool offscreen = !screenshotPath.empty() || benchFrames > 0;

    if (!glfwInit()) {
        std::cerr << "Échec de l'initialisation de GLFW\n";
        return EXIT_FAILURE;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
    if (offscreen)
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);

    GLFWwindow* window = glfwCreateWindow(width, height, "Trou noir - ray tracing", nullptr, nullptr);
    if (!window) {
        std::cerr << "Impossible de créer la fenêtre OpenGL 3.3\n";
        glfwTerminate();
        return EXIT_FAILURE;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    if (!gladLoadGL(glfwGetProcAddress)) {
        std::cerr << "Impossible de charger les fonctions OpenGL (glad)\n";
        glfwTerminate();
        return EXIT_FAILURE;
    }
    std::cout << "OpenGL " << glGetString(GL_VERSION) << " - " << glGetString(GL_RENDERER) << "\n";

    // Supprime les coutures entre les faces de la cubemap du ciel.
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);

    Programs prog;
    if (!buildPrograms(prog)) {
        glfwTerminate();
        return EXIT_FAILURE;
    }

    // OpenGL core exige un VAO lié, même si le triangle n'a aucun attribut.
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);

    auto bakeStart = std::chrono::steady_clock::now();
    GLuint skyTex = bakeSky(prog, vao, skySize);
    std::cout << "Fond de ciel " << skySize << "x" << skySize << "x6 calculé en "
              << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - bakeStart).count()
              << " ms\n";

    if (fixedScale > 0.0f) {
        app.renderScale = std::clamp(fixedScale, kMinScale, kMaxScale);
        app.autoScale = false;
    } else if (offscreen) {
        app.renderScale = 1.0f; // capture : pleine résolution par défaut
        app.autoScale = false;
    }

    if (offscreen) {
        int code = renderOffscreen(prog, vao, skyTex, app, width, height, screenshotPath, benchFrames);
        prog.destroy();
        glfwTerminate();
        return code;
    }

    glfwSetWindowUserPointer(window, &app);
    glfwSetMouseButtonCallback(window, onMouseButton);
    glfwSetCursorPosCallback(window, onCursorPos);
    glfwSetScrollCallback(window, onScroll);
    glfwSetKeyCallback(window, onKey);
    glfwSetCharCallback(window, onChar);
    uiInit(window);   // après nos callbacks : ImGui les enchaîne

    TraceTarget target;
    AutoResolution autoRes;

    double lastFrame = glfwGetTime();
    double fpsTimer = lastFrame;
    int frames = 0;
    UiStats stats;

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();

        double now = glfwGetTime();
        float dt = float(std::min(now - lastFrame, 0.1)); // borne si la fenêtre a gelé
        lastFrame = now;

        handleHeldKeys(window, app, dt);
        clampToHole(app);
        app.camera.update(dt, app.dragging);
        if (!app.paused)
            app.simTime += double(dt) * app.simSpeed;

        int fbW, fbH;
        glfwGetFramebufferSize(window, &fbW, &fbH);
        if (fbW <= 0 || fbH <= 0) { // fenêtre réduite : on attend sans rien calculer
            glfwWaitEvents();
            lastFrame = glfwGetTime();
            continue;
        }

        autoRes.update(app);
        int tw, th;
        traceSize(fbW, fbH, app.renderScale, tw, th);
        target.resize(tw, th);

        autoRes.begin();
        traceFrame(prog, vao, skyTex, target, app, float(app.simTime));
        autoRes.end();
        presentFrame(prog, vao, target, 0, fbW, fbH, app);

        stats.traceWidth = tw;
        stats.traceHeight = th;
        stats.gpuMs = autoRes.lastMs;
        uiDraw(app, stats);

        glfwSwapBuffers(window);

        ++frames;
        if (now - fpsTimer >= 1.0) {
            char title[160];
            std::snprintf(title, sizeof(title), "Trou noir - ray tracing | %d FPS | rendu %dx%d", frames, tw, th);
            glfwSetWindowTitle(window, title);
            stats.fps = frames;
            frames = 0;
            fpsTimer = now;
        }
    }

    uiShutdown();
    target.destroy();
    glDeleteQueries(1, &autoRes.query);
    glDeleteTextures(1, &skyTex);
    glDeleteVertexArrays(1, &vao);
    prog.destroy();
    glfwDestroyWindow(window);
    glfwTerminate();
    return EXIT_SUCCESS;
}
