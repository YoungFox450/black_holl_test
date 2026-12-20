# Trou noir : moteur de rendu ray tracing (C++ / OpenGL)

Version minimale : **un trou noir seul**, avec son disque d'accrétion et le
fond de galaxie déformé par la lentille gravitationnelle. Rien d'autre.

On ne simule pas les étoiles : on simule la **lumière**. Pour chaque pixel, un
rayon part de la caméra et on calcule sa trajectoire courbée par la gravité du
trou noir. Selon l'endroit où il finit, le pixel prend la couleur de
l'horizon (noir), du disque d'accrétion ou du fond de galaxie.

| Avec disque d'accrétion | Sans disque (lentille gravitationnelle seule) |
|---|---|
| ![rendu](docs/rendu.jpg) | ![rendu sans disque](docs/rendu-sans-disque.jpg) |

## Organisation

```
blackhole/
├── CMakeLists.txt         build (télécharge GLFW automatiquement)
├── external/              glad (OpenGL 3.3 core) et Dear ImGui (panneau)
├── assets/fonts/          police Inter du panneau
├── shaders/
│   ├── fullscreen.vert    triangle plein écran : 1 pixel = 1 rayon
│   ├── noise.glsl         bruit procédural partagé
│   ├── sky.frag           fond de galaxie, calculé une fois dans une cubemap
│   ├── blackhole.frag     LE ray tracer : géodésiques, disque
│   └── present.frag       agrandit l'image + tone mapping
└── src/
    ├── main.cpp           fenêtre, caméra orbitale, boucle de rendu
    ├── app.hpp            état partagé (caméra, disque, réglages)
    ├── ui.cpp/.hpp        panneau de contrôle
    ├── ui_kit.cpp/.hpp    thème et widgets du panneau
    └── shader.cpp/.hpp    compilation des shaders
```

Tout le calcul se fait sur la carte graphique, dans `shaders/blackhole.frag`.
Le C++ ouvre la fenêtre, gère la caméra et dessine un triangle qui couvre
l'écran.

## Performances (carte graphique intégrée Intel)

Le moteur vise un PC modeste (i5 7e génération, Intel HD 620, OpenGL 3.3) :

1. **Fond de ciel précalculé** une seule fois au démarrage dans une cubemap.
2. **Rendu en résolution réduite, réglée automatiquement** pour tenir
   ~30 FPS (`--fps 60` pour viser plus).
3. **Pas d'intégration proportionnel à `r`** (~0,2 radian par pas).
4. **Arrêt anticipé** : un rayon qui descend sous la sphère de photons
   (1,5 rs) est forcément capturé.
5. **Rien d'inutile** : pas de halo, pas d'image accumulée, pas d'autres
   objets à tester le long de chaque rayon.
6. **Moins d'opérations lentes par pas** : la « force » de la gravité sur la
   lumière (1/r⁵) vient d'une seule racine inverse au lieu d'une racine et
   d'une division, et 1/r est partagé entre le test d'arrêt et Runge-Kutta.
7. **Ce qui est pareil pour tous les pixels est calculé par le C++** :
   constantes des amas de gaz chaud (plus de tirage aléatoire par pixel, et
   les amas trop loin sont écartés tout de suite), champ de vision, teinte
   bleutée du ciel près du trou noir.
8. **Fond de ciel 2 à 3 fois plus rapide à calculer** : 8 cellules d'étoiles
   testées au lieu de 27 (même image), et la lumière diffuse de la galaxie
   (le bruit fractal) calculée une fois par texel au lieu de quatre.

Mesuré avec le rendu logiciel llvmpipe (sans carte graphique), image
480×270 affichée en 960×540 : **12 ms par image**, contre 30 ms pour la
version complète du simulateur. Pour mesurer sur ta machine :

```
./build/bin/blackhole --bench 50 --scale 0.5
```

## La physique utilisée

Unités : `G = c = 1`, et le rayon de Schwarzschild `rs = 2GM/c² = 1`.

1. **Trajectoire de la lumière (géodésique nulle de Schwarzschild).**
   L'orbite d'un photon autour d'une masse vérifie l'équation de Binet :

   `d²u/dφ² + u = (3/2)·rs·u²`  avec `u = 1/r`

   Sans le terme de droite, le rayon irait tout droit. En coordonnées
   cartésiennes 3D, c'est équivalent à une accélération centrale :

   `d²x/dλ² = −(3/2)·rs·h²·x / r⁵`  où `h = |x × v|` est constant

   On l'intègre pas à pas avec **Runge-Kutta 4** (pas plus petits près du trou
   noir).

2. **Horizon des événements** : si le rayon passe sous `r = rs`, il ne
   ressortira jamais, le pixel est noir. L'ombre visible est plus grande que
   l'horizon : son rayon apparent vaut `(3√3/2)·rs ≈ 2,6 rs` (les rayons qui
   passent plus près tombent en spirale depuis la sphère de photons à
   `1,5 rs`). Le rendu retrouve bien cette taille.

3. **Disque d'accrétion** (dans le plan `y = 0`, de `3 rs` à `12 rs`).
   Le bord intérieur est l'ISCO, la dernière orbite circulaire stable
   (`6GM/c² = 3 rs`).
   - Température d'un disque mince : `T ∝ r^(−3/4)·(1 − √(r_in/r))^(1/4)`
   - Vitesse orbitale : `β = √(M / (r − 2M))`
   - Effet Doppler relativiste : `D = 1 / (γ·(1 − β·cos θ))`
     (le côté qui vient vers nous est plus brillant et plus bleu)
   - Décalage gravitationnel vers le rouge : `√(1 − rs/r)`
   - Intensité observée : `I_obs = g⁴·I_émis` avec `g = D·√(1 − rs/r)`

   On voit aussi le dessus **et** le dessous du disque au-dessus et
   au-dessous de l'ombre : c'est la lumière de l'arrière du disque, courbée
   par-dessus le trou noir.

4. **Fond de galaxie** : une fonction procédurale de la direction (étoiles,
   bande lumineuse type Voie lactée, poussière, nébuleuses). Quand un rayon
   s'échappe, on lit le fond dans sa direction **finale**, déviée : c'est ce
   qui produit l'effet de lentille gravitationnelle (images doubles, anneau
   d'Einstein).

5. **Animation du gaz.** Le temps de simulation `t` est en unités `rs/c`.
   - Le gaz tourne à la vitesse angulaire képlérienne vue depuis l'infini,
     `Ω(r) = dφ/dt = √(M/r³)` : l'intérieur tourne bien plus vite que
     l'extérieur, ce qui étire la matière en spirales.
   - Des amas de gaz chaud perdent lentement du moment cinétique et
     spiralent de ~10 rs jusqu'à l'ISCO. Leur angle est l'intégrale exacte
     de Ω : `φ(t) = φ0 + (2√M / v_r)·(1/√r(t) − 1/√r0)`. En tombant ils
     chauffent, car leur température suit `T(r)`.
   - Doppler et décalage gravitationnel s'appliquent à toute cette matière,
     donc un amas brille fort quand il arrive vers nous et s'éteint en
     repartant.

6. **Effets toujours actifs.** Le disque est vu tel qu'il était quand la
   lumière est partie (retard de la lumière), le gaz plonge en spirale sous
   l'ISCO, et la caméra proche du trou noir reçoit une lumière plus bleue
   (`1/√(1 − rs/r)`).

## Installer les outils

- **VS Code** avec les extensions recommandées (VS Code les propose à
  l'ouverture du dossier) : C/C++, CMake Tools, Shader languages support.
- **CMake ≥ 3.16** et **git** (GLFW est téléchargé au premier configure).
- **Un compilateur C++17** :
  - Windows : « Build Tools for Visual Studio » (charge de travail
    *Développement Desktop en C++*), puis ouvrir VS Code depuis
    « Developer PowerShell for VS ». MinGW via MSYS2 marche aussi.
  - Linux : `sudo apt install build-essential cmake git libgl1-mesa-dev
    libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev`
  - macOS : `xcode-select --install` et `brew install cmake`.
- Une carte graphique compatible **OpenGL 3.3**.

## Compiler et lancer dans VS Code

Ouvrir la **racine du dépôt** dans VS Code, puis :

- `Ctrl+Maj+B` : configure et compile (tâche « CMake: compiler »).
- `F5` : compile puis lance sous le débogueur (choisir la configuration
  « gdb / lldb » ou « Visual Studio / MSVC » selon le compilateur).
- Ou `Terminal > Exécuter la tâche… > Lancer le trou noir`.

En ligne de commande :

```
cmake -S blackhole -B build
cmake --build build --config Release
./build/bin/blackhole
```

Après un `git pull` ou un nouveau téléchargement, recompilez toujours avant
de relancer : un ancien `blackhole.exe` ne correspond plus aux shaders des
sources. Si le message « Impossible d'ouvrir …/shaders/… » apparaît, supprimez
le dossier `build` et recompilez. Les shaders sont aussi copiés dans
`build/bin/shaders`, utilisés si ceux des sources sont introuvables.

## Panneau de contrôle

`F1` ou `Tab` l'affiche ou le cache. Il ne contient que l'essentiel :

- **Pause / Reprendre**
- **Trou noir** : masse (3 à 50 masses solaires). Sa taille en découle :
  rayon de l'horizon = 2,95 km par masse solaire. Le panneau affiche le
  rayon de l'horizon, le diamètre de l'ombre et la dernière orbite stable.
  La scène (caméra, disque) est mesurée en km : un trou noir plus lourd
  paraît plus gros, avale le bord du disque et fait tourner son gaz plus
  lentement.
- **Disque d'accrétion** : afficher, bord intérieur (jamais sous la dernière
  orbite stable), bord extérieur, température (rouge vers 2 000 K, blanc vers
  6 500 K, bleu au-delà de 10 000 K)
- **Vue** : distance (en km), hauteur, orbite automatique, recentrer la vue
- **Qualité** : résolution automatique ou résolution fixe
- en bas : FPS et taille de l'image calculée

![Panneau de contrôle](docs/panneau.jpg)

## Commandes

| Action | Commande |
|---|---|
| Tourner autour du trou noir | clic gauche + glisser, flèches, ZQSD / WASD |
| Zoom | molette, Page↑ / Page↓ |
| Orbite automatique | Espace |
| Pause | P |
| Disque d'accrétion | H |
| Recentrer la caméra | C |
| Panneau | F1 ou Tab |
| Quitter | Échap |

Options en ligne de commande : `--fps N`, `--scale S`, `--sky N`,
`--bench N`, `--mass M`, `--disk-in KM`, `--disk-out KM`, `--disk-temp K`,
`--screenshot image.ppm [--width W --height H] [--no-disk]
[--time T] [--yaw A] [--pitch A] [--distance D]`.

## Version complète

La version avec étoiles, système double, astéroïdes, couronne, quasar et
le panneau à onglets reste dans l'historique git (commit `775d37b` de main).
