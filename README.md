# Black Hole Test

Moteur de rendu **ray tracing** d'un trou noir, écrit en **C++ / OpenGL**,
pensé pour tourner en temps réel sur un PC modeste à carte graphique intégrée.

**Version minimale** : un trou noir seul, son disque d'accrétion et le fond
de galaxie déformé par la lentille gravitationnelle, avec un petit panneau de
contrôle.

![Rendu du trou noir avec son disque d'accrétion](blackhole/docs/rendu.jpg)

## L'idée

On ne simule pas les étoiles : on simule **la lumière**. Pour chaque pixel,
un rayon part de la caméra et on calcule sa trajectoire, courbée par la
gravité du trou noir (géodésiques de Schwarzschild). Selon l'endroit où il
finit, le pixel prend la couleur :

- de l'**horizon des événements** (noir) si le rayon tombe dans le trou noir ;
- du **disque d'accrétion** s'il le traverse ;
- du **fond de galaxie**, lu dans la direction *déviée* du rayon, s'il
  s'échappe. C'est ce qui produit la lentille gravitationnelle et l'anneau
  d'Einstein.

| Avec disque d'accrétion | Sans disque (lentille gravitationnelle seule) |
|---|---|
| ![rendu](blackhole/docs/rendu.jpg) | ![rendu sans disque](blackhole/docs/rendu-sans-disque.jpg) |

## Ce que fait le moteur

- Ray tracing sur la carte graphique, dans un fragment shader (1 pixel =
  1 rayon), intégration Runge-Kutta 4.
- Ombre du trou noir à la bonne taille (≈ 2,6 rayons de Schwarzschild).
- Disque d'accrétion animé : rotation képlérienne, amas chauds qui spiralent
  vers le centre, effet Doppler relativiste, décalage gravitationnel, retard
  de la lumière, gaz qui plonge sous la dernière orbite stable.
- Dessus **et** dessous du disque visibles autour de l'ombre.
- Caméra libre avec inertie, orbite automatique, pause.
- Résolution réglée automatiquement pour tenir ~30 FPS.
- **Panneau minimal** (`F1` ou `Tab`) : pause, masse (et donc taille) du
  trou noir, taille et température du disque, distance, hauteur, orbite
  automatique, recentrer, qualité, FPS.

![Panneau de contrôle](blackhole/docs/panneau.jpg)

## Démarrage rapide

Outils : **VS Code**, **CMake ≥ 3.16**, **git** et un **compilateur C++17**
(sous Windows : « Build Tools for Visual Studio » ou MinGW via MSYS2).
Une carte graphique compatible **OpenGL 3.3** suffit.

1. Ouvrir la racine du dépôt dans VS Code et accepter les extensions
   recommandées (C/C++, CMake Tools, Shader languages support).
2. `Ctrl+Maj+B` pour compiler, `F5` pour lancer.

En ligne de commande :

```
cmake -S blackhole -B build
cmake --build build --config Release
./build/bin/blackhole
```

Après avoir changé de version, supprimez le dossier `build` avant de
recompiler.

## Commandes

| Action | Effet |
|---|---|
| clic gauche + glisser, flèches, ZQSD / WASD | tourner autour du trou noir |
| molette, Page↑ / Page↓ | zoom |
| `Espace` | orbite automatique |
| `P` | pause |
| `H` | afficher / cacher le disque |
| `C` | recentrer la caméra |
| `F1` ou `Tab` | afficher / cacher le panneau |
| `Échap` | quitter |

## Machine cible et performances

Le projet doit tourner sur un **Intel Core i5 7e génération** avec sa
**carte graphique Intel HD 620** et 16 Go de RAM : OpenGL 3.3 core, fond de
ciel calculé une fois, ray tracing en résolution réduite puis agrandi, pas
d'intégration adaptatif, arrêt anticipé des rayons capturés.

En rendu logiciel (llvmpipe), cette version calcule une image en **12 ms**
contre 30 ms pour la version complète. Pour mesurer sur ta machine :
`./build/bin/blackhole --bench 50 --scale 0.5`.

La physique et l'organisation du code sont détaillées dans
[`blackhole/README.md`](blackhole/README.md).

## Version complète

La version avec étoiles, pulsars, quasar, système double, astéroïdes,
couronne et panneau à onglets reste dans l'historique git : commit
`775d37b` de `main`.

## Régénérer les images de ce README

```
./build/bin/blackhole --screenshot rendu.ppm --width 1280 --height 720 --time 40
./build/bin/blackhole --screenshot sans-disque.ppm --width 1280 --height 720 --no-disk
```

puis convertir les `.ppm` en `.jpg` dans `blackhole/docs/`.
