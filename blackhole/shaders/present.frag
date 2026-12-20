// =============================================================================
//  Affichage : agrandit l'image HDR du ray tracer (calculée en basse
//  résolution) à la taille de la fenêtre, puis exposition, tone mapping et
//  gamma. Le filtrage bilinéaire fait l'agrandissement gratuitement.
// =============================================================================

uniform sampler2D uImage;        // image HDR du ray tracer
uniform vec2      uOutputSize;   // taille de la fenêtre en pixels
uniform float     uExposure;     // luminosité globale (1 = normale)

out vec4 FragColor;

void main()
{
    vec2 uv = gl_FragCoord.xy / uOutputSize;
    vec3 color = texture(uImage, uv).rgb * uExposure;

    // Tone mapping (ACES approché) + correction gamma.
    color = (color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14);
    color = pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2));
    FragColor = vec4(color, 1.0);
}
