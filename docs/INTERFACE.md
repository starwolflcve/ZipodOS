# Interface graphique d'ipodOS

`ipod-ui` est l'interface qui s'affiche sur l'écran de l'iPod. Elle est
écrite en C avec la bibliothèque [LVGL](https://lvgl.io) 9.2. Elle pilote le
lecteur de musique `zmusic` et sera le point d'entrée des jeux.

Ce document part des composants de l'iPod touch 5e génération et montre ce
que chacun impose à l'interface.

## Composants de l'iPod touch 5e génération

Les puces nommées viennent du DeviceTree Apple (voir
[DEVICETREE-N78.md](DEVICETREE-N78.md)). Celles marquées *à confirmer* n'y
sont pas nommées et viennent de démontages publics.

| Composant | Détail | Pilote Linux |
|---|---|---|
| Processeur | Apple A5 (S5L8942X, 32 nm) : 2 cœurs ARM Cortex-A9 (ARMv7-A, NEON), environ 800 MHz | natif |
| Processeur graphique | PowerVR SGX543MP2 | aucun pilote libre |
| Mémoire vive | 512 Mo LPDDR2 | natif |
| Stockage | Flash NAND de 16, 32 ou 64 Go, gérée par la couche FTL propriétaire d'Apple | à écrire (difficile) |
| Écran | LCD IPS 4 pouces, 640×1136, 326 ppp, format 16:9 | framebuffer laissé par iBoot |
| Tactile | Capacitif multipoint, contrôleur sur SPI1 avec firmware chargé par l'OS ; puces Broadcom et Texas Instruments *à confirmer* | à écrire (difficile) |
| Boutons | Principal (Home), marche/veille, volume + et volume −, sur les broches GPIO 0 à 3. Pas de bouton silence | `gpio-keys` (+ pilote GPIO à écrire) |
| Son | Codec audio Cirrus Logic CS42L81, ampli de haut-parleur CS35L19, prise casque 3,5 mm, haut-parleur, micro | à écrire |
| Wi-Fi et Bluetooth | 802.11 a/b/g/n (2,4 et 5 GHz), Bluetooth 4.0 ; puce Broadcom BCM4334 *à confirmer*. Wi-Fi relié en USB HSIC, Bluetooth en UART | à étudier |
| Capteurs | Accéléromètre et gyroscope 3 axes sur I2C (ST *à confirmer*). Pas de capteur de luminosité ni de proximité | `st_accel`, `st_gyro` probables |
| Appareils photo | Arrière 5 Mpx avec flash (absent du modèle 16 Go de 2013), avant 1,2 Mpx | hors périmètre |
| Vibreur | Aucun | — |
| Connecteur | Lightning : USB 2.0 et charge | `dwc2` |
| Batterie | Lithium-polymère de 1080 mAh, jusqu'à 40 h de musique selon Apple. Gérée par le PMU Dialog D1881 | à écrire |
| Dimensions | 123,4 × 58,6 × 6,1 mm, 88 g | — |

## Ce que les composants imposent à l'interface

| Composant | Conséquence pour l'interface |
|---|---|
| Écran 640×1136 à 326 ppp | L'interface est dessinée en pixels de l'iPod. Toutes les tailles passent par `S()`, qui adapte le dessin à un autre écran. Le texte courant fait 34 px, soit environ 2,6 mm. |
| Tactile capacitif multipoint | L'interface accepte un tactile qui ne signale que les axes multipoints, comme le vrai contrôleur ; c'est testé sous QEMU avec un périphérique multipoint. Les options du noyau `ipod.touch_swap`, `ipod.touch_invx` et `ipod.touch_invy` corrigent l'orientation pendant la mise au point sur l'appareil. Toute zone touchable mesure au moins 88 px, environ 7 mm, la taille d'un doigt. Les curseurs ont une zone de toucher élargie. Un glissé vers la droite revient à l'écran précédent. |
| Pas de pilote GPU | Le rendu est fait par le processeur. LVGL ne redessine que les zones modifiées, et les animations restent courtes (220 ms). |
| Bouton principal | Il revient toujours à l'accueil, quel que soit l'écran, et réveille l'appareil en veille. Deux appuis rapides ouvrent « En écoute ». |
| Bouton marche/veille | Un appui court éteint l'écran et ignore le tactile, mais la musique continue, comme sur un iPod. Maintenu 2 s, il propose d'éteindre. La mise en veille automatique est réglable. |
| Boutons de volume | Ils règlent le volume de `zmusic` à tout moment, même en veille, et affichent le niveau. |
| Pas de capteur de luminosité | La luminosité se règle à la main dans Réglages (rétroéclairage en sysfs). |
| Pas de bouton silence ni de vibreur | Aucun retour sonore ou vibrant n'est prévu ; tout est visuel. |
| Batterie | La barre d'état affiche le niveau quand le noyau fournit une batterie (absente sous QEMU). |
| Lightning (USB) | Le mode disque, dans Réglages, prête le stockage à l'ordinateur pour copier la musique. On ne quitte cet écran qu'avec « Terminer ». |
| Accéléromètre et gyroscope | L'interface reste en portrait. Ces capteurs serviront aux jeux. |
| 512 Mo de RAM | Les polices TrueType sont chargées en mémoire et LVGL utilise la libc. La marge est large. |

## Structure de l'interface

```
Accueil  (horloge, 4 applications, carte « lecture en cours »)
├── Musique
│   ├── Artistes ── albums de l'artiste ── morceaux
│   ├── Albums ── morceaux
│   ├── Morceaux
│   └── Lecture aléatoire
├── En écoute  (pochette, progression, commandes, volume, aléatoire, répétition)
├── Jeux  (dossier Jeux du disque IPOD ; le format des jeux reste à choisir)
└── Réglages
    ├── Musique : lecture aléatoire, répétition, actualiser la bibliothèque
    ├── Ordinateur : mode disque
    ├── Écran : luminosité, mise en veille
    └── Informations : version, modèle, processeur, mémoire, stockage
```

Une barre d'état reste visible au-dessus de tous les écrans. Elle affiche
l'état de lecture, l'heure et la batterie.

## Code

| Fichier | Rôle |
|---|---|
| `userspace/ipod-ui/main.c` | Démarrage, comportement des boutons (appuis courts, longs, doubles), veille, extinction |
| `userspace/ipod-ui/hal-linux.c` | Couche matérielle de l'iPod et de QEMU : écran (framebuffer), tactile et boutons (evdev), rétroéclairage, batterie, extinction, mode disque |
| `userspace/sim/hal-sim.c` | La même couche pour le simulateur sur ordinateur (SDL3) |
| `userspace/ipod-ui/ui.c` | Thème, polices, pile de navigation, barre d'état, listes, messages brefs |
| `userspace/ipod-ui/screens.c` | Accueil, Musique, Jeux, Réglages, mode disque |
| `userspace/ipod-ui/nowplaying.c` | Écran « En écoute » |
| `userspace/ipod-ui/zclient.c` | Dialogue avec le service `zmusic` (socket `/run/zmusic.sock`) |
| `userspace/ipod-ui/lv_conf.h` | Configuration de LVGL |

Au démarrage, `/usr/sbin/ipod-screenshell` lance l'interface sur l'écran
(tty1). init la relance si elle s'arrête. Le paramètre noyau `ipod.noui`
la remplace par un shell texte. Le shell reste disponible sur la console série.

La police est Inter (licence OFL). Les icônes viennent de la police
Montserrat intégrée à LVGL.

## Simulateur sur l'ordinateur (`make sim`)

`make sim` compile l'interface et `zmusic` pour le Mac et les lance dans une
fenêtre, sans QEMU ni Docker, en quelques secondes. C'est le moyen le plus
rapide de travailler sur l'interface.

Le code est celui de l'iPod. Seules deux pièces sont remplacées, dans
`userspace/sim/` :

- `hal-sim.c` à la place de `hal-linux.c` : fenêtre, souris, clavier,
  rétroéclairage et batterie simulés ;
- `pcm-sdl.c` à la place de `zmusic/pcm.c` : le son sort sur l'ordinateur.

Les chemins de l'iPod (`/media/ipod`, `/run/zmusic.sock`, polices) sont
préfixés par `IPOD_ROOT`, qui vaut `.` dans le simulateur : il tourne dans
`out/sim/`, une copie miniature de l'arborescence de l'iPod.

Différences avec QEMU :

| | Simulateur | QEMU |
|---|---|---|
| Démarrage | quelques secondes | build Docker, puis démarrage du noyau |
| Ce qui tourne | l'interface et `zmusic` | tout le système : noyau, init, shell, commandes |
| Écran | taille réelle, pixel pour pixel sur un écran Retina | réduit si l'écran du Mac est trop petit |
| Défilement | glisser, ou molette et trackpad | glisser |
| Luminosité | simulée (la fenêtre s'assombrit) | non réglable |
| Batterie | simulée : `IPOD_BATTERIE=15 make sim` | absente |
| Mode disque | ouvre le dossier de musique dans le Finder | `./scripts/ipod-disk.sh open`, iPod éteint |

Touches supplémentaires : `H` comme bouton principal, `C` pour une capture
d'écran dans `out/sim/captures/`. `IPOD_W` et `IPOD_H` changent la taille de
l'écran simulé, comme sous QEMU.

Pour les tests automatiques, `scripts/sim.sh --stdin` lit des commandes sur
l'entrée standard (`tap X Y`, `key home`, `wait 500`, `shot fichier.png`,
`quit`… ; la liste est en tête de `hal-sim.c`). Avec
`SDL_VIDEO_DRIVER=dummy`, il tourne sans fenêtre.

## Simulateur QEMU

QEMU émule une machine `virt` avec un processeur Cortex-A15, du même jeu
d'instructions ARMv7 que l'A5. Ses périphériques imitent ceux de l'iPod :

- un écran de 640×1136 ;
- une tablette, pour qu'un clic agisse comme un doigt ;
- un clavier pour les boutons.

| iPod | Clavier dans la fenêtre QEMU |
|---|---|
| Bouton principal : accueil, réveil | Échap |
| Bouton principal, deux appuis rapides : En écoute | Échap deux fois |
| Marche/veille : veille, réveil | P |
| Marche/veille maintenu 2 s : proposer d'éteindre | P maintenu |
| Volume + / − | Flèche haut / bas |
| Lecture/pause (télécommande du casque) | Espace |
| Morceau suivant / précédent | Flèche droite / gauche |

La fenêtre se redimensionne en gardant les proportions de l'écran. Si
1136 px ne tiennent pas dans l'écran du Mac, `run-qemu.sh` réduit l'écran
simulé (par exemple 440×781) ; `IPOD_SCALE=100` force la taille réelle.
