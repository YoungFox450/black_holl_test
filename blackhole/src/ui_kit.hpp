// Kit d'interface du panneau de contrôle : thème, polices et widgets.
// Tous les widgets prennent toute la largeur, avec l'étiquette au-dessus.

#pragma once

#include "app.hpp"

#include <imgui.h>

struct GLFWwindow;

namespace ui {

// Thème et polices (appelé une fois par uiInit).
void applyTheme(float scale);
void loadFonts(float scale);
ImFont* boldFont();   // Inter SemiBold, ou la police par défaut

// Couleurs du thème.
namespace color {
inline constexpr ImU32 accent = IM_COL32(255, 159, 67, 255);     // orange chaud
inline constexpr ImU32 good = IM_COL32(80, 200, 120, 255);
inline constexpr ImU32 warn = IM_COL32(255, 196, 70, 255);
inline constexpr ImU32 bad = IM_COL32(240, 90, 80, 255);
inline constexpr ImU32 muted = IM_COL32(140, 148, 165, 255);
}

// Widgets. Tous prennent toute la largeur, avec l'étiquette au-dessus ;
// "help" (facultatif) ajoute une bulle d'aide au survol de l'étiquette.
// Renvoient true quand la valeur change.
bool slider(const char* label, float* v, float lo, float hi, const char* fmt = "%.2f",
            const char* help = nullptr, bool log = false);
bool slider(const char* label, double* v, double lo, double hi, const char* fmt = "%.3g",
            const char* help = nullptr, bool log = false);
bool slider(const char* label, int* v, int lo, int hi, const char* fmt = "%d",
            const char* help = nullptr);
bool toggle(const char* label, bool* v, const char* help = nullptr);
bool button(const char* label, bool primary = false);   // pleine largeur

// Ligne "étiquette ........ valeur" pour les résultats calculés.
void value(const char* label, const char* fmt, ...) IM_FMTARGS(2);
// Sous-titre discret à l'intérieur d'une carte.
void subheading(const char* text);
// Texte d'aide grisé, sur plusieurs lignes.
void note(const char* text);

// Carte titrée (utilisée par le panneau pour chaque section).
void beginCard(const char* title);
void endCard();

} // namespace ui
