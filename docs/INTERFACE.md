# Interface graphique de ZipodOS

`zipod-ui` est l'interface qui s'affiche sur l'écran de l'iPod. Elle est
écrite en C avec la bibliothèque [LVGL](https://lvgl.io) 9.2. Elle pilote le
lecteur de musique `zmusic` et sera le point d'entrée des jeux.

Ce document part des composants de l'iPod touch 5e génération et montre ce
que chacun impose à l'interface.

## Composants de l'iPod touch 5e génération

Les références marquées *à confirmer* viennent de démontages publics. Elles
seront vérifiées dans le DeviceTree Apple (voir [HARDWARE.md](HARDWARE.md))
avant d'écrire les pilotes.

| Composant | Détail | Pilote Linux |
|---|---|---|
| Processeur | Apple A5 (S5L8942X, 32 nm) : 2 cœurs ARM Cortex-A9 (ARMv7-A, NEON), environ 800 MHz | natif |
| Processeur graphique | PowerVR SGX543MP2 | aucun pilote libre |
| Mémoire vive | 512 Mo LPDDR2 | natif |
| Stockage | Flash NAND de 16, 32 ou 64 Go, gérée par la couche FTL propriétaire d'Apple | à écrire (difficile) |
| Écran | LCD IPS 4 pouces, 640×1136, 326 ppp, format 16:9 | framebuffer laissé par iBoot |
| Tactile | Capacitif multipoint ; contrôleurs Broadcom et Texas Instruments *à confirmer* | à écrire (difficile) |
| Boutons | Principal (Home), marche/veille, volume + et volume −. Pas de bouton silence | `gpio-keys` |
| Son | Codec audio Cirrus Logic *à confirmer*, prise casque 3,5 mm, haut-parleur, micro | à écrire |
| Wi-Fi et Bluetooth | 802.11 a/b/g/n (2,4 et 5 GHz), Bluetooth 4.0 ; puce Broadcom BCM4334 *à confirmer* | `brcmfmac` |
| Capteurs | Accéléromètre, gyroscope 3 axes. Pas de capteur de luminosité ni de proximité | à écrire |
| Appareils photo | Arrière 5 Mpx avec flash (absent du modèle 16 Go de 2013), avant 1,2 Mpx | hors périmètre |
| Vibreur | Aucun | — |
| Connecteur | Lightning : USB 2.0 et charge | `dwc2` |
| Batterie | Lithium-polymère d'environ 1030 mAh, jusqu'à 40 h de musique selon Apple | PMU à identifier |
| Dimensions | 123,4 × 58,6 × 6,1 mm, 88 g | — |

## Ce que les composants imposent à l'interface

| Composant | Conséquence pour l'interface |
|---|---|
| Écran 640×1136 à 326 ppp | L'interface est dessinée en pixels de l'iPod. Toutes les tailles passent par `S()`, qui adapte le dessin à un autre écran. Le texte courant fait 34 px, soit environ 2,6 mm. |
| Tactile capacitif | Toute zone touchable mesure au moins 88 px, environ 7 mm, la taille d'un doigt. Les curseurs ont une zone de toucher élargie. Un glissé vers la droite revient à l'écran précédent. |
| Pas de pilote GPU | Le rendu est fait par le processeur. LVGL ne redessine que les zones modifiées, et les animations restent courtes (220 ms). |
| Bouton principal | Il revient toujours à l'accueil, quel que soit l'écran, et réveille l'appareil en veille. |
| Bouton marche/veille | Il éteint l'écran et ignore le tactile, mais la musique continue, comme sur un iPod. La mise en veille automatique est réglable. |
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
├── Jeux  (dossier Jeux du disque ZIPOD ; le format des jeux reste à choisir)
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
| `userspace/zipod-ui/main.c` | Démarrage, écran (framebuffer), tactile (evdev), boutons physiques, veille, rétroéclairage, batterie |
| `userspace/zipod-ui/ui.c` | Thème, polices, pile de navigation, barre d'état, listes, messages brefs |
| `userspace/zipod-ui/screens.c` | Accueil, Musique, Jeux, Réglages, mode disque |
| `userspace/zipod-ui/nowplaying.c` | Écran « En écoute » |
| `userspace/zipod-ui/zclient.c` | Dialogue avec le service `zmusic` (socket `/run/zmusic.sock`) |
| `userspace/zipod-ui/lv_conf.h` | Configuration de LVGL |

Au démarrage, `/usr/sbin/zipod-screenshell` lance l'interface sur l'écran
(tty1). init la relance si elle s'arrête. Le paramètre noyau `zipod.noui`
la remplace par un shell texte. Le shell reste disponible sur la console série.

La police est Inter (licence OFL). Les icônes viennent de la police
Montserrat intégrée à LVGL.

## Simulateur (QEMU)

QEMU émule une machine `virt` avec un processeur Cortex-A15, du même jeu
d'instructions ARMv7 que l'A5. Ses périphériques imitent ceux de l'iPod :

- un écran de 640×1136 ;
- une tablette, pour qu'un clic agisse comme un doigt ;
- un clavier pour les boutons.

| iPod | Clavier dans la fenêtre QEMU |
|---|---|
| Bouton principal | Échap |
| Marche/veille | P |
| Volume + / − | Flèche haut / bas |
| Lecture/pause (télécommande du casque) | Espace |
| Morceau suivant / précédent | Flèche droite / gauche |

La fenêtre se redimensionne en gardant les proportions de l'écran.
