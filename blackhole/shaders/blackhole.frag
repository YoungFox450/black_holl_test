// =============================================================================
//  Ray tracing d'un trou noir de Schwarzschild
//
//  Un rayon par pixel part de la caméra. On ne suit pas les étoiles : on suit
//  la LUMIÈRE (le photon) en remontant le temps, de l'œil vers la scène.
//  La gravité courbe sa trajectoire ; à la fin on regarde où il a fini :
//    - dans l'horizon des événements  -> noir (la lumière ne ressort jamais)
//    - à travers le disque d'accrétion -> on ajoute la lumière du gaz chaud
//    - parti à l'infini               -> on lit le fond de galaxie dans la
//                                        direction FINALE (déviée) du rayon
//
//  Unités : G = c = 1 et rayon de Schwarzschild rs = 2GM/c² = 1.
//
//  Ce shader écrit une couleur HDR (non bornée) dans une image de plus basse
//  résolution que la fenêtre ; present.frag l'agrandit puis fait le tone
//  mapping. Le #version et noise.glsl sont ajoutés par le C++.
// =============================================================================

out vec4 FragColor;

uniform vec2  uResolution;
uniform float uTime;
uniform vec3  uCamPos;
uniform vec3  uCamForward;
uniform vec3  uRayRight;  // droite de la caméra × tan(fov / 2) × largeur / hauteur
uniform vec3  uRayUp;     // haut de la caméra × tan(fov / 2)
uniform int   uDisk;      // 1 = disque d'accrétion visible
uniform int   uMaxSteps;  // nombre max de pas d'intégration par rayon
uniform samplerCube uSky; // fond de galaxie précalculé (voir sky.frag)

// Disque d'accrétion (valeurs fixées dans src/app.hpp).
uniform float uDiskIn;          // rayon intérieur (3 rs = ISCO)
uniform float uDiskOut;         // rayon extérieur
uniform float uDiskTemp;        // température maximale du gaz (K)
uniform float uDiskBrightness;  // multiplicateur de luminosité
uniform int   uClumpCount;      // nombre d'amas de gaz chaud (0 à MAX_CLUMPS)
uniform float uObsShift;        // décalage vers le bleu reçu par la caméra : 1 / sqrt(1 - rs / r_caméra)
uniform vec3  uSkyShift;        // même décalage pour le ciel : luminosité ×g⁴ et teinte (calculé par le C++)
// Constantes des amas de gaz chaud, calculées une fois par le C++ (clumpUniforms
// dans src/main.cpp) au lieu d'être retirées au sort pour chaque pixel :
//   uClumpA = (durée de vie, décalage de phase, rayon de départ r0, vitesse radiale v_r)
//   uClumpB = (angle de départ - k / sqrt(r0), k = 2 sqrt(M) / v_r, éclat, inutilisé)
uniform vec4  uClumpA[32];
uniform vec4  uClumpB[32];

const float RS         = 1.0;   // rayon de Schwarzschild (horizon)
const float ESCAPE_R   = 60.0;  // au-delà, le rayon est considéré libre
const float PHOTON_R   = 1.5;   // sphère de photons : 3GM/c² = 1,5 rs
const float STEP       = 0.2;   // pas = STEP * r : environ 0,2 radian d'arc par pas
const float PI         = 3.14159265359;

// -----------------------------------------------------------------------------
//  Couleur approchée d'un corps noir de température T (Kelvin).
// -----------------------------------------------------------------------------
vec3 blackbody(float T)
{
    T = clamp(T, 1000.0, 40000.0) / 100.0;
    vec3 c;
    c.r = T <= 66.0 ? 1.0 : clamp(1.29293618 * pow(T - 60.0, -0.1332047592), 0.0, 1.0);
    c.g = T <= 66.0 ? clamp(0.39008157 * log(T) - 0.63184144, 0.0, 1.0)
                    : clamp(1.12989086 * pow(T - 60.0, -0.0755148492), 0.0, 1.0);
    c.b = T >= 66.0 ? 1.0 : (T <= 19.0 ? 0.0 : clamp(0.54320678 * log(T - 10.0) - 1.19625408, 0.0, 1.0));
    // Cette approximation donne une couleur sRGB (déjà corrigée gamma). Le rendu
    // travaille en lumière linéaire et present.frag réapplique le gamma : sans
    // cette conversion, les couleurs sont délavées (une étoile à 3000 K paraît
    // crème au lieu d'orangée).
    return pow(c, vec3(2.2));
}

// -----------------------------------------------------------------------------
//  Dynamique du gaz dans le disque
//
//  Le gaz tourne à la vitesse angulaire képlérienne. En Schwarzschild, vue
//  depuis l'infini (temps coordonnée t), elle garde la forme newtonienne :
//      Ω(r) = dφ/dt = sqrt(M / r³)        avec M = rs / 2
//  Le centre tourne donc beaucoup plus vite que le bord : le gaz se cisaille
//  en longues traînées spirales. uTime est ce temps t, en unités rs/c.
// -----------------------------------------------------------------------------
const float M          = 0.5 * RS;
const int   MAX_CLUMPS = 32;      // amas de gaz chaud qui spiralent vers le trou noir
const float FLOW_CYCLE = 60.0;    // période de renouvellement de la texture

float keplerOmega(float r)
{
    float ir = inversesqrt(r);
    return sqrt(M) * ir * ir * ir;   // sqrt(M / r³) avec une seule racine
}

// Turbulence transportée par l'écoulement képlérien. Au bout d'un moment le
// cisaillement étirerait la texture en anneaux infiniment fins ; on mélange
// donc deux couches décalées d'une demi-période qui se renouvellent tour à
// tour (technique du "flow map"), invisible à l'œil.
float diskTurbulence(float r, float phi, float t)
{
    float omega = keplerOmega(r);
    float c0 = t / FLOW_CYCLE;
    float c1 = c0 + 0.5;
    float a0 = phi - omega * fract(c0) * FLOW_CYCLE;
    float a1 = phi - omega * fract(c1) * FLOW_CYCLE;
    float n0 = fbm(vec3(r * 1.6, cos(a0) * 3.0, sin(a0) * 3.0) + floor(c0) * 7.31, 4);
    float n1 = fbm(vec3(r * 1.6, cos(a1) * 3.0, sin(a1) * 3.0) + floor(c1) * 7.31 + 3.7, 4);
    float w0 = 1.0 - abs(2.0 * fract(c0) - 1.0);   // w0 + w1 = 1
    float n = mix(n1, n0, w0);
    // Le mélange adoucit le contraste : on le rétablit.
    return clamp((n - 0.5) * 1.6 + 0.5, 0.0, 1.0);
}

// Amas de gaz chaud. Chacun orbite à Ω(r) tout en perdant lentement du
// moment cinétique (viscosité) : son rayon diminue de r0 à l'ISCO à vitesse
// radiale constante v_r. L'angle s'obtient en intégrant Ω exactement :
//     φ(t) = φ0 + ∫ Ω dt = φ0 + (2 sqrt(M) / v_r) (1/sqrt(r(t)) - 1/sqrt(r0))
// En tombant, l'amas chauffe : sa température suit T(r) du disque.
// Tout ce qui ne dépend que de l'amas vient du C++ (uClumpA, uClumpB), et un
// amas trop loin en rayon (|r - rc| > 1,3 : exp(-8 dr²) < 1e-5, invisible)
// est écarté avant le calcul de l'angle et de l'exponentielle.
float diskClumps(float r, float phi, float t)
{
    float sum = 0.0;
    for (int i = 0; i < MAX_CLUMPS; ++i) {
        if (i >= uClumpCount) break;
        vec4 A = uClumpA[i];
        float life = A.x;
        float age  = mod(t + A.y, life);
        float rc   = A.z - A.w * age;
        float dr   = r - rc;
        if (abs(dr) > 1.3) continue;
        vec4 B = uClumpB[i];
        float ang  = B.x + B.y * inversesqrt(rc);

        float dPhi = mod(phi - ang + PI, 2.0 * PI) - PI;   // écart angulaire dans [-π, π]
        float arc  = dPhi * rc;                             // distance le long de l'orbite
        // Forme allongée le long de l'orbite (cisaillement).
        float blob = exp(-dr * dr * 8.0 - arc * arc * 0.35);

        float s = age / life;
        float fade = smoothstep(0.0, 0.08, s) * (1.0 - smoothstep(0.92, 1.0, s));   // (bord0 > bord1 : non défini en GLSL)
        sum += blob * fade * B.z;
    }
    return sum;
}

// -----------------------------------------------------------------------------
//  Disque d'accrétion mince dans le plan y = 0.
//  p      : point où le rayon traverse le plan
//  rayDir : direction de propagation du rayon (de la caméra vers la scène)
//  Retourne couleur (rgb) et opacité (a).
// -----------------------------------------------------------------------------
vec4 plungingGas(float r, float phi, vec3 rayDir, float tEmit);

vec4 accretionDisk(vec3 p, vec3 rayDir, float tEmit)
{
    float r = length(p.xz);
    if (r > uDiskOut) return vec4(0.0);
    float phi = atan(p.z, p.x);
    if (r < uDiskIn) return plungingGas(r, phi, rayDir, tEmit);

    // Profil de température d'un disque mince (Shakura-Sunyaev) :
    //   T(r) ∝ r^(-3/4) * (1 - sqrt(r_in / r))^(1/4)
    float x = uDiskIn / r;
    float profile = pow(x, 0.75) * pow(max(1.0 - sqrt(x), 0.0), 0.25);
    float T = uDiskTemp * profile / 0.488;  // 0,488 = maximum du profil : T max = uDiskTemp

    // Gaz turbulent et amas chauds : plus de matière = plus de chaleur.
    float turb   = diskTurbulence(r, phi, tEmit);
    float clumps = diskClumps(r, phi, tEmit);
    float rings  = 0.75 + 0.25 * sin(r * 5.0 + turb * 6.0);
    float heat   = (0.35 + 1.1 * turb * rings) + 2.2 * clumps;
    T *= 0.9 + 0.15 * turb + 0.35 * clumps;

    // Vitesse orbitale circulaire (vue par un observateur statique) :
    //   v = sqrt(M / (r - 2M)) = sqrt(0.5 / (r - 1))   avec rs = 2M = 1
    float beta  = sqrt(M / (r - RS));
    float gamma = 1.0 / sqrt(1.0 - beta * beta);
    vec3 orbitDir = vec3(-sin(phi), 0.0, cos(phi));    // sens de rotation du gaz (φ croissant)

    // Effet Doppler relativiste : le côté qui vient vers nous est plus
    // lumineux et plus bleu. La lumière va du disque vers la caméra = -rayDir.
    float cosTheta = dot(orbitDir, -normalize(rayDir));
    float doppler  = 1.0 / (gamma * (1.0 - beta * cosTheta));

    // Décalage gravitationnel vers le rouge : la lumière perd de l'énergie
    // en sortant du puits de potentiel.
    // uObsShift : la caméra, elle aussi dans le puits, reçoit la lumière un
    // peu plus énergétique (vaut 1 loin du trou noir).
    float gravShift = sqrt(1.0 - RS / r) * uObsShift;

    float g = doppler * gravShift;
    vec3 color = blackbody(T * g);
    float intensity = pow(g, 4.0) * profile * uDiskBrightness * heat;   // I_obs = g^4 * I_émis

    // Bords adoucis.
    // (smoothstep avec bord0 > bord1 n'est pas défini en GLSL : 1 - smoothstep.)
    float fadeOut = min(4.0, 0.4 * (uDiskOut - uDiskIn));
    float edge = smoothstep(uDiskIn, uDiskIn + 0.3, r) * (1.0 - smoothstep(uDiskOut - fadeOut, uDiskOut, r));
    float alpha = clamp(edge * (0.55 + 0.6 * turb + 0.5 * clumps), 0.0, 1.0);

    return vec4(color * intensity * edge, alpha);
}

// -----------------------------------------------------------------------------
//  Gaz qui plonge sous l'ISCO
//
//  Sous la dernière orbite stable (3 rs), le gaz ne peut plus tourner en
//  rond : il tombe en spirale vers l'horizon en quelques tours. Il est
//  moins dense (il va très vite) et rayonne peu : un voile pâle entre le
//  bord du disque et l'ombre, étiré en spirale, très décalé par la gravité.
// -----------------------------------------------------------------------------
vec4 plungingGas(float r, float phi, vec3 rayDir, float tEmit)
{
    if (r < 1.05 * RS || uDiskIn < 2.0) return vec4(0.0);
    float x = (r - RS) / (uDiskIn - RS);           // 0 à l'horizon, 1 à l'ISCO
    float density = x * x * sqrt(x);               // s'éclaircit en tombant
    // Spirale : l'angle avance de plus en plus vite en tombant.
    float spiral = phi + 2.5 * log(r);
    float turb = diskTurbulence(uDiskIn, spiral, tEmit);

    // Vitesse : orbitale (bornée) + chute ; on garde la partie orbitale pour
    // le Doppler, la chute est surtout perpendiculaire à la ligne de visée.
    float beta  = min(sqrt(M / max(r - RS, 1e-3)), 0.85);
    float gamma = 1.0 / sqrt(1.0 - beta * beta);
    vec3 orbitDir = vec3(-sin(phi), 0.0, cos(phi));
    float cosTheta = dot(orbitDir, -normalize(rayDir));
    float doppler = 1.0 / (gamma * (1.0 - beta * cosTheta));
    float gravShift = sqrt(max(1.0 - RS / r, 0.0)) * uObsShift;
    float g = doppler * gravShift;

    float T = uDiskTemp * 0.75;
    vec3 color = blackbody(T * g);
    float intensity = pow(g, 4.0) * 0.18 * uDiskBrightness * density * (0.4 + turb);
    float alpha = clamp(0.35 * density * (0.5 + turb), 0.0, 1.0);
    return vec4(color * intensity, alpha);
}

// -----------------------------------------------------------------------------
//  Équation des géodésiques nulles (trajectoires de la lumière).
//
//  En Schwarzschild, la trajectoire d'un photon vérifie (équation de Binet) :
//      d²u/dφ² + u = (3/2) rs u²        avec u = 1/r
//  Le terme (3/2) rs u² est la correction de la relativité générale (sans lui
//  le rayon irait tout droit). Écrite en coordonnées cartésiennes 3D, cela
//  revient à une "force" centrale sur le photon :
//      d²x/dλ² = -(3/2) rs h² x / r^5      avec h = |x × dx/dλ| constant
//  (h = moment cinétique du photon, conservé car la force est centrale).
// -----------------------------------------------------------------------------
//
//  Optimisation : k = -(3/2) rs h² est calculé une fois par pixel, et 1/r^5
//  vient d'une seule racine inverse (inversesqrt, une instruction sur le GPU)
//  au lieu d'une racine puis d'une division. ir = 1/r est passé en argument
//  quand on le connaît déjà.
// -----------------------------------------------------------------------------
vec3 geodesicAccelIr(vec3 x, float k, float ir)
{
    float ir2 = ir * ir;
    return (k * ir2 * ir2 * ir) * x;
}

vec3 geodesicAccel(vec3 x, float k)
{
    return geodesicAccelIr(x, k, inversesqrt(dot(x, x)));
}

void main()
{
    // Rayon primaire : de la caméra à travers le pixel.
    // (Champ de vision et proportions déjà appliqués aux axes par le C++.)
    vec2 ndc = (gl_FragCoord.xy / uResolution) * 2.0 - 1.0;
    vec3 dir = normalize(uCamForward + ndc.x * uRayRight + ndc.y * uRayUp);

    vec3 pos = uCamPos;
    vec3 vel = dir;
    vec3 c = cross(pos, vel);
    float k = -1.5 * RS * dot(c, c);   // h² : moment cinétique du photon, conservé

    vec3  color = vec3(0.0);
    float alpha = 0.0;           // opacité accumulée (disque semi-transparent)
    bool  captured = false;
    float travel = 0.0;          // chemin parcouru par la lumière (rs) : retard

    for (int i = 0; i < uMaxSteps; ++i) {
        float ir = inversesqrt(dot(pos, pos));   // 1/r, resservi par Runge-Kutta
        float r = 1.0 / ir;
        float radial = dot(pos, vel);   // < 0 : le rayon se rapproche du trou noir

        // Sous la sphère de photons et en train de descendre : aucune
        // trajectoire de lumière ne remonte de là, le rayon finira dans
        // l'horizon. Inutile de le suivre jusqu'au bout.
        if (r < RS || (r < PHOTON_R && radial < 0.0)) { captured = true; break; }

        // Assez loin et s'éloignant : la déviation restante est négligeable.
        if (r > ESCAPE_R && radial > 0.0) break;

        // Pas adaptatif proportionnel à r : chaque pas balaie ~0,2 radian
        // autour du trou noir, la même précision partout.
        float dt = clamp(STEP * r, 0.02, 8.0);

        vec3 prev = pos;
        travel += dt * length(vel);

        // Intégration Runge-Kutta d'ordre 4.
        vec3 k1v = geodesicAccelIr(pos, k, ir);
        vec3 k1x = vel;
        vec3 k2v = geodesicAccel(pos + 0.5 * dt * k1x, k);
        vec3 k2x = vel + 0.5 * dt * k1v;
        vec3 k3v = geodesicAccel(pos + 0.5 * dt * k2x, k);
        vec3 k3x = vel + 0.5 * dt * k2v;
        vec3 k4v = geodesicAccel(pos + dt * k3x, k);
        vec3 k4x = vel + dt * k3v;

        pos += dt / 6.0 * (k1x + 2.0 * k2x + 2.0 * k3x + k4x);
        vel += dt / 6.0 * (k1v + 2.0 * k2v + 2.0 * k3v + k4v);

        // Le rayon a-t-il traversé le plan du disque pendant ce pas ?
        if (uDisk == 1 && prev.y * pos.y < 0.0) {
            float t = prev.y / (prev.y - pos.y);
            vec3 hit = mix(prev, pos, t);
            // Temps d'émission : la lumière a mis "travel" (rs/c) à venir.
            // L'image secondaire (lumière qui a fait le tour) est donc en
            // retard sur l'image principale.
            vec4 d = accretionDisk(hit, vel, uTime - travel);
            color += (1.0 - alpha) * d.rgb * d.a;
            alpha += (1.0 - alpha) * d.a;
            if (alpha > 0.99) break;
        }
    }

    // Lecture du ciel HORS de tout "if" : la carte graphique calcule le niveau
    // de mipmap à partir des pixels voisins, ce qui n'est défini que si tous
    // les pixels exécutent la lecture. Les mipmaps lissent le ciel là où la
    // lentille le comprime énormément (près de l'ombre) : pas de scintillement.
    // Près du trou noir, la caméra reçoit la lumière des étoiles décalée vers
    // le bleu d'un facteur g = uObsShift (luminosité ×g⁴, teinte approchée) :
    // uSkyShift, le même pour tous les pixels, est calculé par le C++.
    vec3 sky = texture(uSky, vel).rgb * uSkyShift;

    if (!captured && alpha < 0.99) {
        // Le rayon s'est échappé : on lit le ciel dans sa direction déviée.
        color += (1.0 - alpha) * sky;
    }

    FragColor = vec4(color, 1.0);
}
