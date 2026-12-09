# Interface graphique d'ipodOS

`ipod-ui` est l'interface qui s'affiche sur l'écran de l'iPod. Elle est
écrite en C avec la bibliothèque [LVGL](https://lvgl.io) 9.2. Elle pilote le
lecteur de musique `zmusic` et le service Bluetooth `zbt`, et sera le point
d'entrée des jeux.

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
| Wi-Fi et Bluetooth | 802.11 a/b/g/n (2,4 et 5 GHz), Bluetooth 4.0 ; puce Broadcom BCM4334 *à confirmer*. Wi-Fi relié en USB HSIC, Bluetooth en UART | Bluetooth : `hci_uart` et `btbcm` (micrologiciel `BCM4334B0.hcd`) ; Wi-Fi : à étudier |
| Capteurs | Accéléromètre et gyroscope 3 axes sur I2C (ST *à confirmer*). Pas de capteur de luminosité ni de proximité | `st_accel`, `st_gyro` probables |
| Appareils photo | Arrière 5 Mpx avec flash (absent du modèle 16 Go de 2013), avant 1,2 Mpx | hors périmètre |
| Vibreur | Aucun | — |
| Connecteur | Lightning : USB 2.0 et charge | `dwc2` |
| Batterie | Lithium-polymère de 1080 mAh, jusqu'à 40 h de musique selon Apple. Gérée par le PMU Dialog D1881 | à écrire |
| Dimensions | 123,4 × 58,6 × 6,1 mm, 88 g | — |

## Ce que les composants imposent à l'interface

| Composant | Conséquence pour l'interface |
|---|---|
| Écran 640×1136 à 326 ppp | L'interface est dessinée en pixels de l'iPod. Toutes les tailles passent par `S()`, qui adapte le dessin à un autre écran : l'échelle est la plus petite des deux (largeur / 640, hauteur / 1136), pour que chaque écran tienne en entier, même avec d'autres proportions. Le texte courant fait 34 px, soit environ 2,6 mm. |
| Tactile capacitif multipoint | L'interface accepte un tactile qui ne signale que les axes multipoints, comme le vrai contrôleur ; c'est testé sous QEMU avec un périphérique multipoint. Les options du noyau `ipod.touch_swap`, `ipod.touch_invx` et `ipod.touch_invy` corrigent l'orientation pendant la mise au point sur l'appareil. Toute zone touchable mesure au moins 88 px, environ 7 mm, la taille d'un doigt. Les curseurs ont une zone de toucher élargie. Un glissé vers la droite revient à l'écran précédent. |
| Pas de pilote GPU | Le rendu est fait par le processeur. LVGL ne redessine que les zones modifiées, et les animations restent courtes (220 ms). |
| Bouton principal | Il revient toujours à l'accueil, quel que soit l'écran, et réveille l'appareil en veille. Deux appuis rapides ouvrent « En écoute ». Sur l'écran de verrouillage, il est sans effet : on déverrouille avec la glissière. |
| Bouton marche/veille | Un appui court éteint l'écran et ignore le tactile, mais la musique continue, comme sur un iPod. Au réveil, l'écran de verrouillage attend. Maintenu 2 s, le bouton propose d'éteindre. La mise en veille automatique est réglable ; l'écran verrouillé, lui, s'éteint après 10 s sans toucher, comme sur l'iPhone (sauf avec le réglage « Jamais »). |
| Boutons de volume | Ils règlent le volume de `zmusic` à tout moment, même en veille, et affichent le niveau. |
| Pas de capteur de luminosité | La luminosité se règle à la main dans Réglages (rétroéclairage en sysfs). |
| Pas de bouton silence ni de vibreur | Aucun retour sonore ou vibrant n'est prévu ; tout est visuel. |
| Batterie | La barre d'état affiche le niveau quand le noyau fournit une batterie (absente sous QEMU). |
| Lightning (USB) | Le mode disque, dans Réglages, prête le stockage à l'ordinateur pour copier la musique. On ne quitte cet écran qu'avec « Terminer ». |
| Bluetooth | Réglages > Bluetooth jumelle et connecte casques, enceintes, manettes, claviers et souris. Le service `zbt` fait le travail ; l'interface le relit chaque seconde pour la barre d'état et affiche les demandes de code par-dessus tout. |
| Accéléromètre et gyroscope | L'interface reste en portrait. Ces capteurs serviront aux jeux. |
| 512 Mo de RAM | Les polices TrueType sont chargées en mémoire et LVGL utilise la libc. La marge est large. |

## Structure de l'interface

```
Écran de verrouillage  (au démarrage et à chaque réveil ; glisser pour ouvrir)
Accueil  (horloge ; widget « En écoute » ; dock : Musique, Jeux, Réglages)
├── Musique
│   ├── Artistes ── albums de l'artiste ── morceaux
│   ├── Albums ── morceaux
│   ├── Morceaux
│   └── Lecture aléatoire
├── En écoute  (par le widget ou deux appuis sur le bouton principal :
│               pochette, progression, commandes, volume, aléatoire, répétition)
├── Jeux  (dossier Jeux du disque IPOD ; le format des jeux reste à choisir)
└── Réglages
    ├── Sans fil : Bluetooth ── un appareil (se connecter, se déconnecter, oublier)
    ├── Musique : lecture aléatoire, répétition, actualiser la bibliothèque
    ├── Ordinateur : mode disque
    ├── Écran : luminosité, mise en veille
    ├── Apparence : sombre ou claire
    └── Informations : version, modèle, processeur, mémoire, stockage
```

Une barre d'état reste visible au-dessus de tous les écrans. C'est la même
partout, écran de verrouillage compris : verre noir et texte blanc, quelle
que soit l'apparence. Elle affiche l'état de lecture, le Bluetooth et la
batterie, mais pas l'heure, déjà en grand sur l'accueil et l'écran
verrouillé. L'icône Bluetooth apparaît quand il est allumé : estompée, puis
nette dès qu'un appareil est connecté. Sur l'écran de verrouillage, un
cadenas s'y ajoute au milieu.

L'accueil se lit de haut en bas : la date et l'heure, puis le widget
« En écoute » (pochette, titre, artiste, album, progression, boutons
précédent, lecture/pause et suivant), puis le dock des applications, posé
en bas de l'écran comme sur l'iPod. Les trois blocs se partagent la hauteur
en trois espaces égaux (sous la barre d'état, entre l'heure et le widget,
au-dessus du dock), calculés d'après la hauteur de l'écran. Toucher le
widget en dehors de ses boutons ouvre l'écran En écoute.

L'horloge de l'accueil est dessinée en Inter Medium (180 px), un trait
franc comme les horloges des iOS récents, sans être gras. Inter place le deux-points
pour les minuscules, trop bas pour des chiffres : `clock_create()` (ui.c)
pose donc les heures, le deux-points et les minutes séparément, remonte le
deux-points au milieu des chiffres et resserre ses espaces d'après les
mesures de la police. Les chiffres eux-mêmes sont rapprochés de 0,022 em :
en très grand, l'espacement prévu pour le texte paraît trop lâche.
Au-dessus de l'heure, la date : le jour en gras, le reste en gris. Dessous,
un filet bleu court la souligne.

## Écran de verrouillage

C'est l'accueil sans le dock, dans l'apparence choisie :

- le même fond, et la date et l'heure exactement à la même place ;
- au milieu, rien, ou le widget « En écoute » de l'accueil quand un morceau
  est en cours (en lecture ou en pause). Ses boutons précédent,
  lecture/pause et suivant marchent sans déverrouiller ; le toucher
  n'ouvre rien ;
- à la place du dock, la glissière « faire glisser pour déverrouiller » :
  une capsule du verre du dock, centrée au même endroit, et un bouton rond
  comme celui de lecture (disque de la couleur du texte, flèche en
  négatif). Un reflet parcourt le texte en boucle : une bande douce
  (masque A8 en sinus²) découvre une copie du texte, de la couleur du
  texte, posée exactement sur le texte gris.

L'accueil et l'écran de verrouillage partagent le code de l'heure
(`clock_block()`) et du widget (`np_widget_create()`, screens.c), et la
même disposition (`home_gap()`).

Le bouton, grisé tant qu'on le tient, suit le doigt là où on l'a saisi,
même hors de la capsule. Une traînée le suit depuis la gauche et
le texte s'efface à mesure qu'il avance. Au lâcher, la vitesse du doigt
(mesurée sur les 100 dernières ms) projette son point d'arrivée, comme un
défilement qui ralentit (décélération 0,99) : un geste vif vers la droite
suffit, le bouton finit sa course seul. Lâché lentement ou après un arrêt,
il revient au départ, et on peut le rattraper pendant ce retour. Au bout,
l'écran s'efface d'un bloc (un calque, `opa_layered`) sur celui qu'on avait
quitté. Sur l'accueil, le fond, la date et l'heure ne bougent pas : seule la
glissière laisse la place au dock, et le widget apparaît.

L'écran de verrouillage s'affiche au démarrage et au moment de la mise en
veille, pour être déjà là au réveil. C'est une couche posée sur l'écran en
cours (`lv_layer_top`), sous la barre d'état et les messages brefs : les
boutons de volume affichent donc toujours le niveau. Le texte de la
glissière tient sur une ligne ; sur un petit écran, une police plus petite
prend le relais si l'arrondi des caractères l'allonge trop.

## Bluetooth

Réglages > Bluetooth reprend l'écran de l'iPhone :

- l'interrupteur **Bluetooth**, mémorisé d'un démarrage à l'autre ;
- **Mes appareils** : les appareils jumelés, leur type et leur état
  (Connecté, Non connecté, Connexion…). Toucher l'un d'eux ouvre son écran :
  se connecter ou se déconnecter, type, adresse, et « Oublier cet appareil »
  après confirmation ;
- **Autres appareils** : ce que trouve la recherche, lancée tant que l'écran
  est ouvert (une petite roue tourne à côté du titre). Toucher un appareil
  le jumelle puis le connecte.

Pendant un jumelage, un code peut s'afficher par-dessus n'importe quel
écran, écran verrouillé compris. Un téléphone ou un ordinateur montre le
même code : on touche « Jumeler » s'ils sont identiques. Un clavier demande
de taper le code affiché, puis Entrée. Casques, enceintes et manettes se
jumellent sans code. Un échec (appareil éteint, hors de portée) s'affiche en
message bref.

| Appareil | Profils | Effet |
|---|---|---|
| Casque, enceinte | A2DP (son SBC, 44,1 ou 48 kHz), AVRCP | La musique passe par l'appareil. Ses boutons lecture/pause, suivant, précédent et volume commandent `zmusic`. S'il se déconnecte, la lecture se met en pause, comme sur l'iPod. |
| Manette, clavier, souris | HID | Le noyau en fait des périphériques d'entrée ordinaires (`/dev/input/event*`), prêts pour les jeux. Pilotes des manettes PlayStation, Nintendo et Xbox inclus. |
| Téléphone, ordinateur | — | Jumelés seulement. |

Le service `zbt` (`userspace/zbt/`), lancé au démarrage, fait le travail sans
BlueZ : il pilote directement l'API Bluetooth du noyau (mgmt, L2CAP, HIDP)
et garde les appareils jumelés et leurs clés dans
`/media/ipod/.ipod/bluetooth.conf`. L'interface lui parle comme à `zmusic`,
par une ligne de texte sur `/run/zbt.sock` (commandes dans le
[README](../README.md#bluetooth)). `zmusic` envoie son son à `zbt` sur
`/run/zbt-audio.sock` quand un casque est connecté.

Ce qui est testé. QEMU n'émule pas de Bluetooth : l'autotest branche un
adaptateur virtuel (`btfake`, par `/dev/vhci`) et vérifie la détection,
l'allumage, la recherche (un casque et une manette), le message d'échec de
connexion et l'extinction mémorisée. L'écran se teste dans le simulateur,
avec des appareils imaginaires. Le son vers un vrai casque et les vraies
manettes restent à essayer : il faut l'iPod, ou une clé Bluetooth USB prêtée
à QEMU (`IPOD_BT_USB=vendeur:produit ./scripts/run-qemu.sh`, pas encore
essayé).

## Style et apparence

Le style d'ipodOS reprend les premiers iOS, dessinés à plat comme
aujourd'hui. Les couleurs sont minimalistes : des gris, et une seule
couleur, le bleu, réservée à ce qui se touche et aux états actifs.

Ce qui vient des premiers iOS :

- le noir du premier iPhone, à l'accueil, sur l'écran verrouillé et au
  démarrage (fond noir, logo blanc) ;
- les listes groupées des Réglages : sous un titre de section, les lignes
  forment un bloc arrondi en retrait. Les longues listes (artistes, albums,
  morceaux) prennent toute la largeur ;
- la barre de titre en léger dégradé, avec le titre au centre et le retour
  en bleu à gauche ;
- les curseurs à remplissage bleu et bouton blanc, et les interrupteurs
  bleus ;
- le gris de la pochette par défaut, avec une note ;
- le rouge de « éteindre ».

Ce qui est moderne :

- pas de relief ni de reflet appuyé ;
- des lignes de 88 px (44 points, la hauteur des lignes d'iOS) ;
- un bouton de lecture monochrome, disque plein de la couleur du texte, qui
  s'enfonce dès que le doigt le touche (`button_primary()`, ui.c).

Deux apparences déclinent ces couleurs, comme les deux faces avant de
l'iPod touch 5 (noire et blanche) :

| | Sombre (par défaut) | Claire |
|---|---|---|
| Fond | noir ; à l'accueil, dégradé vers un gris anthracite | gris très clair, dégradé vers un gris un peu plus soutenu à l'accueil |
| Listes, widget « En écoute » | gris anthracite | blanc ; le widget a une ombre légère |
| Texte | blanc ; secondaire gris | noir ; secondaire gris |
| La couleur : retour, curseurs, interrupteurs, aléatoire actif | bleu vif (#0A84FF), lisible sur noir | bleu (#007AFF) |
| Bouton de lecture (et de la glissière) | disque blanc, symbole noir | disque noir, symbole blanc |
| Dock (et glissière) | verre clair (blanc à 8 %) et liseré de lumière | verre blanc à 70 % |

Les icônes d'applications et la barre d'état (verre noir) sont les mêmes
dans les deux apparences ; l'écran de verrouillage suit l'apparence, comme
l'accueil. « Éteindre » est
rouge, « Terminer » (mode disque) bleu.

Le choix se fait dans Réglages > Apparence, entre deux iPod miniatures qui
montrent l'accueil de chaque apparence. Il est enregistré dans
`/media/ipod/.ipod/ipod-ui.conf` (ligne `apparence=sombre` ou
`apparence=clair`) et repris au démarrage. LVGL pose les styles à la création
des objets : changer d'apparence recrée donc l'accueil et les Réglages, puis
passe des anciens écrans aux nouveaux en fondu.

Les deux palettes sont dans `ui.c` (`theme_dark`, `theme_light`). Le code
désigne les couleurs par `COL_BG`, `COL_TEXT`, `COL_ACCENT`…, qui suivent
l'apparence en cours. Seule couleur fixe : `COL_RED`. Les lignes de liste
passent par `list_section()` et `list_row()`, qui forment les groupes
d'elles-mêmes, et les curseurs par `slider_style()`.

## Code

| Fichier | Rôle |
|---|---|
| `userspace/ipod-ui/main.c` | Démarrage, comportement des boutons (appuis courts, longs, doubles), veille, extinction |
| `userspace/ipod-ui/hal-linux.c` | Couche matérielle de l'iPod et de QEMU : écran (framebuffer), tactile et boutons (evdev), rétroéclairage, batterie, extinction, mode disque |
| `userspace/sim/hal-sim.c` | La même couche pour le simulateur sur ordinateur (SDL3) |
| `userspace/ipod-ui/ui.c` | Apparences sombre et claire, polices, horloge, pile de navigation, barre d'état, listes, messages brefs |
| `userspace/ipod-ui/screens.c` | Accueil, Musique, Jeux, Réglages, mode disque |
| `userspace/ipod-ui/lock.c` | Écran de verrouillage |
| `userspace/ipod-ui/nowplaying.c` | Écran « En écoute » |
| `userspace/ipod-ui/bluetooth.c` | Réglages > Bluetooth, demandes de code de jumelage, état pour la barre d'état |
| `userspace/ipod-ui/zclient.c` | Dialogue avec les services `zmusic` (`/run/zmusic.sock`) et `zbt` (`/run/zbt.sock`) |
| `userspace/zbt/` | Service Bluetooth : jumelage, casques (A2DP, AVRCP), manettes et claviers (HID), annuaire SDP ; `btfake.c` : adaptateur virtuel de l'autotest |
| `userspace/sim/bt-sim.c` | Bluetooth imaginaire du simulateur |
| `userspace/ipod-ui/lv_conf.h` | Configuration de LVGL |

Au démarrage, `/usr/sbin/ipod-screenshell` lance l'interface sur l'écran
(tty1). init la relance si elle s'arrête. Le paramètre noyau `ipod.noui`
la remplace par un shell texte. Le shell reste disponible sur la console série.

La police est Inter (licence OFL), en trois graisses : Regular et SemiBold
pour le texte, Medium pour les deux horloges. Les symboles (lecture, retour, batterie…) viennent
de la police Montserrat intégrée à LVGL.

Les icônes d'applications du dock sont des images PNG de 256×256 pixels à
coins transparents, dans `rootfs/overlay/usr/share/ipod-ui/icons/` :
`musique.png`, `jeux.png` et `reglages.png`. Elles arrivent dans
`/usr/share/ipod-ui/icons/` sur l'iPod et dans `out/sim/` pour le
simulateur. Au premier affichage, `ipod-ui` les décode avec lodepng (fourni
avec LVGL) et les réduit à la taille de l'écran par moyenne des surfaces.
Pour changer une icône, il suffit de remplacer le fichier. Si un fichier
manque, une icône dessinée (dégradé et symbole) le remplace.

## Simulateur sur l'ordinateur (`make sim`)

`make sim` compile l'interface, `zmusic` et `zbt` pour le Mac et les lance
dans une fenêtre, sans QEMU ni Docker, en quelques secondes. C'est le moyen le plus
rapide de travailler sur l'interface.

Le code est celui de l'iPod. Seules trois pièces sont remplacées, dans
`userspace/sim/` :

- `hal-sim.c` à la place de `hal-linux.c` : fenêtre, souris, clavier,
  rétroéclairage et batterie simulés ;
- `pcm-sdl.c` à la place de `zmusic/pcm.c` : le son sort sur l'ordinateur ;
- `bt-sim.c` à la place de ce qui, dans `zbt`, parle au noyau : un
  contrôleur Bluetooth imaginaire. La recherche trouve un casque, une
  manette, une enceinte, un clavier, un téléphone et un « Casque cassé »
  qui refuse la connexion. Le téléphone demande de confirmer un code ; le
  clavier affiche un code, « tapé » tout seul au bout de 4 s. Le son reste
  sur l'ordinateur.

Les chemins de l'iPod (`/media/ipod`, `/run/zmusic.sock`, polices) sont
préfixés par `IPOD_ROOT`, qui vaut `.` dans le simulateur : il tourne dans
`out/sim/`, une copie miniature de l'arborescence de l'iPod.

Différences avec QEMU :

| | Simulateur | QEMU |
|---|---|---|
| Démarrage | quelques secondes | build Docker, puis démarrage du noyau |
| Ce qui tourne | l'interface, `zmusic` et `zbt` | tout le système : noyau, init, shell, commandes |
| Écran | taille réelle, pixel pour pixel sur un écran Retina | réduit si l'écran du Mac est trop petit |
| Défilement | glisser, ou molette et trackpad | glisser |
| Luminosité | simulée (la fenêtre s'assombrit) | non réglable |
| Batterie | simulée : `IPOD_BATTERIE=15 make sim` | absente |
| Mode disque | ouvre le dossier de musique dans le Finder | `./scripts/ipod-disk.sh open`, iPod éteint |
| Bluetooth | imaginaire : quelques appareils pour essayer l'écran | aucun adaptateur (`btfake &` en branche un virtuel), ou une clé USB prêtée (`IPOD_BT_USB`) |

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
| Bouton principal : accueil, réveil (sans effet si verrouillé) | Échap |
| Bouton principal, deux appuis rapides : En écoute | Échap deux fois |
| Marche/veille : veille, réveil | P |
| Marche/veille maintenu 2 s : proposer d'éteindre | P maintenu |
| Volume + / − | Flèche haut / bas |
| Lecture/pause (télécommande du casque) | Espace |
| Morceau suivant / précédent | Flèche droite / gauche |

La fenêtre se redimensionne en gardant les proportions de l'écran. Si
1136 px ne tiennent pas dans l'écran du Mac, `run-qemu.sh` réduit l'écran
simulé (par exemple 440×781) ; `IPOD_SCALE=100` force la taille réelle.
