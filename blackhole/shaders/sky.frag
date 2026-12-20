// =============================================================================
//  Fond de l'univers : champ d'étoiles + bande de galaxie (type Voie lactée).
//
//  Le fond ne dépend que de la DIRECTION. Au lieu de le recalculer pour chaque
//  pixel à chaque image (~300 appels de bruit par pixel, le plus gros coût sur
//  une carte graphique intégrée), on le calcule UNE fois au démarrage dans une
//  cubemap (6 faces). Le ray tracer n'a plus qu'à lire une texture.
// =============================================================================

uniform int   uFace;      // face de la cubemap en cours de calcul (0..5)
uniform float uFaceSize;  // taille d'une face en texels

out vec4 FragColor;

vec3 starLayer(vec3 dir, float scale, float density)
{
    vec3 p = dir * scale;
    vec3 cell = floor(p);
    vec3 col = vec3(0.0);
    // On regarde la cellule et ses voisines pour éviter les étoiles coupées.
    // Une étoile mesure au plus 0,16 cellule et se trouve dans sa cellule :
    // seule la voisine du côté le plus proche (par axe) peut en déborder
    // jusqu'à p. 2×2×2 = 8 cellules au lieu de 27, pour la même image.
    vec3 side = step(0.5, p - cell) * 2.0 - 1.0;   // -1 : voisine à gauche, +1 : à droite
    for (int x = 0; x <= 1; ++x)
    for (int y = 0; y <= 1; ++y)
    for (int z = 0; z <= 1; ++z) {
        vec3 c = cell + vec3(x, y, z) * side;
        vec3 h = hash33(c);
        if (h.x > density) continue;
        vec3 starPos = c + h;                      // position de l'étoile dans la cellule
        float d = length(p - starPos);
        float size = 0.06 + 0.10 * h.y;
        // smoothstep(a, b, x) avec a > b n'est pas défini en GLSL (les pilotes
        // Intel peuvent renvoyer n'importe quoi) : on écrit 1 - smoothstep.
        float b = 1.0 - smoothstep(0.0, size, d);
        float temp = h.z;                           // couleur : rouge -> bleu
        vec3 tint = mix(vec3(1.0, 0.75, 0.55), vec3(0.65, 0.8, 1.0), temp);
        col += tint * b * b * (0.6 + 2.0 * h.y);
    }
    return col;
}

// Bande galactique : "latitude" galactique et position vers le centre.
const vec3 GAL_N = normalize(vec3(0.25, 1.0, -0.35));   // pôle du plan galactique (incliné)

float galacticBand(vec3 dir, out float toCenter)
{
    vec3 galCenter = normalize(cross(GAL_N, vec3(0.0, 0.0, 1.0)));
    float lat = dot(dir, GAL_N);
    toCenter  = dot(dir, galCenter) * 0.5 + 0.5;
    // Bande lumineuse diffuse, plus épaisse et brillante vers le centre.
    float width = mix(0.05, 0.16, pow(toCenter, 3.0));
    return exp(-lat * lat / (width * width));
}

// Lumière diffuse (bande, poussière, nébuleuses) : 4 bruits fractals de 5
// octaves, le plus gros du calcul. Elle varie lentement : un échantillon au
// centre du texel suffit (les étoiles, elles, en prennent 4, voir main).
vec3 diffuseBackground(vec3 dir)
{
    dir = normalize(dir);
    float toCenter;
    float band = galacticBand(dir, toCenter);
    float clouds = fbm(dir * 6.0, 5);
    float dust   = smoothstep(0.45, 0.75, fbm(dir * 11.0 + 3.0, 5));  // bandes de poussière
    float glow   = band * (0.35 + 0.9 * clouds) * (1.0 - 0.8 * dust * band);
    glow *= 0.4 + 1.6 * pow(toCenter, 4.0);

    vec3 bandCol = mix(vec3(0.35, 0.45, 0.9), vec3(1.0, 0.8, 0.55), pow(toCenter, 2.0));
    vec3 col = bandCol * glow * 0.35;

    // Nébuleuses colorées très diffuses.
    float neb = fbm(dir * 2.5 + 11.0, 5);
    col += vec3(0.5, 0.15, 0.35) * pow(neb, 6.0) * 0.25;
    col += vec3(0.1, 0.3, 0.5)   * pow(fbm(dir * 3.0 - 7.0, 5), 6.0) * 0.3;
    return col;
}

// Étoiles : plus nombreuses dans la bande galactique.
vec3 starBackground(vec3 dir)
{
    dir = normalize(dir);
    float toCenter;
    float band = galacticBand(dir, toCenter);
    return starLayer(dir, 80.0, 0.12 + 0.3 * band)
         + starLayer(dir, 220.0, 0.10 + 0.3 * band) * 0.7;
}

// Direction 3D d'un point (s, t) ∈ [-1, 1]² d'une face, convention OpenGL.
vec3 cubeDirection(int face, vec2 st)
{
    float s = st.x, t = st.y;
    if (face == 0) return vec3( 1.0,  -t,  -s);   // +X
    if (face == 1) return vec3(-1.0,  -t,   s);   // -X
    if (face == 2) return vec3(   s, 1.0,   t);   // +Y
    if (face == 3) return vec3(   s, -1.0, -t);   // -Y
    if (face == 4) return vec3(   s,  -t, 1.0);   // +Z
    return               vec3(  -s,  -t, -1.0);   // -Z
}

void main()
{
    // 4 échantillons par texel pour les étoiles : les petites tombent rarement
    // pile au centre d'un texel, sans ça une partie d'entre elles disparaîtrait.
    vec3 stars = vec3(0.0);
    for (int i = 0; i < 4; ++i) {
        vec2 offset = vec2(i & 1, i >> 1) * 0.5 + 0.25;
        vec2 st = (floor(gl_FragCoord.xy) + offset) / uFaceSize * 2.0 - 1.0;
        stars += starBackground(cubeDirection(uFace, st));
    }
    vec2 center = (floor(gl_FragCoord.xy) + 0.5) / uFaceSize * 2.0 - 1.0;
    FragColor = vec4(stars * 0.25 + diffuseBackground(cubeDirection(uFace, center)), 1.0);
}
