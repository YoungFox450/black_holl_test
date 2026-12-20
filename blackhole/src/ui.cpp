// Panneau de contrôle minimal, dessiné avec Dear ImGui par-dessus l'image.
// F1 (ou Tab) l'affiche ou le cache.
//
// Contenu : lecture / pause, distance et hauteur de la caméra, orbite
// automatique, disque d'accrétion, qualité de l'image, et les FPS en bas.

#include "ui.hpp"
#include "ui_kit.hpp"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

constexpr float kRad2Deg = 180.0f / 3.14159265f;

UiStats gStats;   // mesures de l'image en cours

ImU32 fpsColor(int fps, float target)
{
    if (fps >= target * 0.9f) return ui::color::good;
    if (fps >= target * 0.6f) return ui::color::warn;
    return ui::color::bad;
}

// Point coloré + "30 FPS".
void fpsBadge(const App& app)
{
    const ImU32 c = fpsColor(gStats.fps, app.targetFps);
    const float r = ImGui::GetFontSize() * 0.28f;
    const ImVec2 q = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(q.x + r, q.y + ImGui::GetTextLineHeight() * 0.5f), r, c);
    ImGui::Dummy(ImVec2(r * 2.0f, ImGui::GetTextLineHeight()));
    ImGui::SameLine();
    ImGui::PushFont(ui::boldFont());
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c), "%d FPS", gStats.fps);
    ImGui::PopFont();
}

// Titre et bouton × pour cacher le panneau.
void header(App& app)
{
    ImGui::PushFont(ui::boldFont());
    ImGui::SetWindowFontScale(1.2f);
    ImGui::TextUnformatted("Trou noir");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::PopFont();

    const float s = ImGui::GetFrameHeight();
    const ImVec2 cursor = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - s,
                               ImGui::GetStyle().WindowPadding.y));
    if (ImGui::InvisibleButton("##fermer", ImVec2(s, s)))
        app.showUi = false;
    const bool hovered = ImGui::IsItemHovered();
    ImGui::SetItemTooltip("Cacher le panneau (F1)");
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered) dl->AddRectFilled(a, b, ImGui::GetColorU32(ImGuiCol_FrameBgHovered), s * 0.5f);
    const float m = s * 0.32f;
    const ImU32 xc = hovered ? ImGui::GetColorU32(ImGuiCol_Text) : ui::color::muted;
    dl->AddLine(ImVec2(a.x + m, a.y + m), ImVec2(b.x - m, b.y - m), xc, 1.6f);
    dl->AddLine(ImVec2(b.x - m, a.y + m), ImVec2(a.x + m, b.y - m), xc, 1.6f);
    ImGui::SetCursorPos(cursor);
}

void panel(App& app)
{
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float m = ImGui::GetFontSize() * 0.8f;
    const float width = std::min(ImGui::GetFontSize() * 17.0f, vp->WorkSize.x * 0.45f);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + m, vp->WorkPos.y + m));
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f));   // hauteur ajustée au contenu
    ImGui::SetNextWindowBgAlpha(0.88f);
    ImGui::Begin("##panneau", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                 ImGuiWindowFlags_AlwaysAutoResize);

    header(app);
    ImGui::Dummy(ImVec2(0.0f, 2.0f));

    if (ui::button(app.paused ? "Reprendre" : "Pause", true))
        app.paused = !app.paused;
    ImGui::SetItemTooltip("Touche P");

    ui::beginCard("Vue");
    OrbitCamera& cam = app.camera;
    ui::slider("Distance", &cam.targetDistance, kMinDistance, kMaxDistance, "%.1f rs",
               "Molette de la souris. rs = rayon de l'horizon.", true);
    float pitchDeg = cam.pitch * kRad2Deg;
    if (ui::slider("Hauteur", &pitchDeg, -kMaxPitch * kRad2Deg, kMaxPitch * kRad2Deg, "%.0f°",
                   "0° : dans le plan du disque. 86° : vue de dessus.")) {
        cam.pitch = pitchDeg / kRad2Deg;
        cam.pitchVel = 0.0f;
    }
    ui::toggle("Orbite automatique", &cam.autoOrbit, "Touche Espace.");
    ui::toggle("Disque d'accrétion", &app.showDisk, "Touche H.");
    if (ui::button("Recentrer la vue"))
        resetCamera(app);
    ui::endCard();

    ui::beginCard("Qualité");
    ui::toggle("Résolution automatique", &app.autoScale,
               "Baisse ou monte la résolution pour garder environ 30 images par seconde.");
    if (ui::slider("Résolution", &app.renderScale, kMinScale, kMaxScale, "%.2f × fenêtre",
                   "Fraction de la taille de la fenêtre calculée par le ray tracer."))
        app.autoScale = false;
    ui::endCard();

    fpsBadge(app);
    ImGui::SameLine();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ui::color::muted), "·  %d × %d", gStats.traceWidth,
                       gStats.traceHeight);
    ImGui::End();
}

// Panneau caché : petite pastille cliquable en haut à gauche.
void collapsedPill(App& app)
{
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float m = ImGui::GetFontSize() * 0.8f;
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + m, vp->WorkPos.y + m));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ImGui::GetFontSize());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ImGui::GetFontSize() * 0.8f, ImGui::GetFontSize() * 0.4f));
    ImGui::SetNextWindowBgAlpha(0.75f);
    ImGui::Begin("##pastille", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImGui::BeginGroup();
    fpsBadge(app);
    ImGui::SameLine(0.0f, ImGui::GetFontSize());
    ImGui::PushFont(ui::boldFont());
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ui::color::accent), "F1");
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ui::color::muted), "Panneau");
    ImGui::EndGroup();
    const ImVec2 end = ImGui::GetItemRectMax();
    ImGui::SetCursorScreenPos(start);
    if (ImGui::InvisibleButton("##ouvrir", ImVec2(end.x - start.x, end.y - start.y)))
        app.showUi = true;
    ImGui::End();
    ImGui::PopStyleVar(2);
}

} // namespace

void uiInit(GLFWwindow* window)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;   // pas de fichier imgui.ini à côté du programme

    // Écrans haute densité : on agrandit police et marges.
    float xs = 1.0f, ys = 1.0f;
    glfwGetWindowContentScale(window, &xs, &ys);
    const float scale = std::max(1.0f, xs);

    ui::applyTheme(scale);
    ui::loadFonts(scale);

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330 core");
}

void uiShutdown()
{
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

bool uiWantsMouse() { return ImGui::GetIO().WantCaptureMouse; }
bool uiWantsKeyboard() { return ImGui::GetIO().WantCaptureKeyboard; }

void uiDraw(App& app, const UiStats& stats)
{
    gStats = stats;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    if (app.showUi) panel(app);
    else collapsedPill(app);

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
