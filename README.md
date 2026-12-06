# ipodOS

Un système d'exploitation basé sur **Linux** pour l'**iPod touch 5e génération**
(Apple A5, ARMv7 Cortex-A9).

ipodOS garde l'usage d'origine de l'iPod : on branche l'appareil à
l'ordinateur pour y copier sa musique, puis on l'écoute partout, sans
connexion. On pourra aussi y ajouter des jeux.

> État : sous QEMU, le système démarre sur une interface tactile façon iPod
> (accueil, Musique, En écoute, Jeux, Réglages). Il a aussi un shell complet,
> le réseau, environ 400 commandes Linux et le lecteur de musique, validés par
> un autotest. Le démarrage sur le vrai iPod demande encore le travail de bas
> niveau décrit dans [docs/BOOT.md](docs/BOOT.md) et
> [docs/HARDWARE.md](docs/HARDWARE.md). Prochaine étape : les jeux.

## Architecture

```
┌─────────────────────────────────────────────┐
│ ipod-ui : interface tactile (LVGL)          │
├─────────────────────────────────────────────┤
│ ipodOS : zmusic, zsplash, scripts ipod-*    │
├─────────────────────────────────────────────┤
│ BusyBox (init, shell, ~400 commandes)       │
│ + nano, htop, xz, e2fsprogs  — initramfs    │
├─────────────────────────────────────────────┤
│ Linux 6.12 LTS, ARM32 multiplatform         │
│   + device tree : QEMU virt / iPod N78      │
├─────────────────────────────────────────────┤
│ Boot : checkm8 (A5) → shim zboot → zImage   │
└─────────────────────────────────────────────┘
```

Le kernel embarque l'initramfs : une seule image à charger en RAM. Rien n'est
écrit dans la flash de l'iPod, donc iOS reste intact. La musique est à part,
sur une partition FAT32 nommée `IPOD` (voir [Musique](#musique)).

## Démarrage rapide

### Essayer l'interface sur le Mac (simulateur)

Le plus rapide pour essayer ou modifier l'interface : elle s'ouvre dans une
fenêtre du Mac en quelques secondes, sans Docker ni QEMU.

```sh
brew install sdl3
make sim                                  # compile si besoin, puis lance
make sim MUSIQUE=~/Music/Album            # avec la musique d'un dossier du Mac
```

C'est le même code que sur l'iPod : seule la couche matérielle change
(`userspace/sim/`). La fenêtre montre l'écran en taille réelle, pixel pour
pixel sur un écran Retina, et se redimensionne. La souris sert de doigt ; la
molette ou le trackpad font défiler. Les touches sont celles de QEMU (voir
[Interface](#interface)), plus `C` pour une capture d'écran. Le son sort sur
le Mac.

La musique du simulateur est dans `out/sim/musique` : trois morceaux de démo
au premier lancement. Le mode disque des Réglages ouvre ce dossier dans le
Finder. `make clean` ne touche pas à `out/sim`. Le simulateur ne fait tourner
que l'interface et le lecteur : pour le noyau, le shell et les commandes, il
faut l'image complète sous QEMU.
Détails : [docs/INTERFACE.md](docs/INTERFACE.md#simulateur-sur-lordinateur-make-sim).

### Système complet sous QEMU

Le kernel doit être compilé sous Linux. Sur macOS, on passe par Docker :

```sh
./scripts/docker.sh make                  # image QEMU (par défaut)
./scripts/docker.sh make TARGET=n78       # image iPod touch 5 (expérimental)
```

Le premier build télécharge et compile tout (kernel, BusyBox, outils, LVGL) et prend
un moment ; les suivants ne recompilent que ce qui a changé. Il crée aussi le
disque de musique de QEMU, avec trois morceaux de démo. Les fichiers de
compilation sont dans le volume Docker `ipodos-build`, car le système de
fichiers de macOS, insensible à la casse, casse les sources du kernel.

Tester sous QEMU :

```sh
brew install qemu
./scripts/run-qemu.sh                     # écran de l'iPod + console série + son
NOGRAPHIC=1 ./scripts/run-qemu.sh         # console série seule
QEMU_AUDIO=none ./scripts/run-qemu.sh     # sans son
IPOD_SCALE=100 ./scripts/run-qemu.sh      # écran à la taille réelle (640x1136)
```

L'écran de l'iPod (1136 px de haut) dépasse souvent celui du Mac. Le script
réduit alors l'écran simulé, avec les mêmes proportions, pour que la fenêtre
tienne en entier ; l'interface s'adapte. `IPOD_SCALE=60` force 60 %.

Vérifier que les commandes système, la musique et l'interface fonctionnent
(environ 1 min) :

```sh
./scripts/test-qemu.sh                    # ou make test
```

Sous Linux, `make`, `make run-qemu` et `make test` suffisent (paquets : voir
le `Dockerfile`). `make help` liste les autres cibles.

Les images produites :

| Fichier | Rôle |
|---|---|
| `out/qemu/zImage` | test sous QEMU (QEMU fournit lui-même le device tree) |
| `out/qemu/ipod-disk.img` | disque de musique de QEMU (jamais effacé par `make clean`) |
| `out/n78/ipod-n78.img` | zImage + DTB concaténés, à charger sur l'iPod |

## Interface

Après le splash, la fenêtre QEMU affiche l'écran de l'iPod (640×1136, en
portrait). La souris joue le rôle du doigt : un clic touche, un glissé fait
défiler, un glissé vers la droite revient en arrière. Le clavier remplace les
boutons de l'iPod :

| iPod | Touche |
|---|---|
| Bouton principal (retour à l'accueil, réveil) | Échap |
| Marche/veille (la musique continue) | P |
| Volume + / − | Flèche haut / bas |
| Lecture/pause | Espace |
| Morceau suivant / précédent | Flèche droite / gauche |

L'accueil donne accès à quatre applications :

- **Musique** : artistes, albums, morceaux, lecture aléatoire ;
- **En écoute** : pochette, progression, commandes, volume, aléatoire,
  répétition ;
- **Jeux** : les dossiers de `Jeux/` (le format des jeux reste à choisir) ;
- **Réglages** : musique, mode disque, luminosité, mise en veille,
  informations.

L'interface est conçue à partir des composants de l'iPod touch 5 (écran
326 ppp, tactile, boutons, pas de GPU libre…). La liste des composants et
leurs conséquences sont dans [docs/INTERFACE.md](docs/INTERFACE.md).

## Utiliser le shell

Le shell `root` est dans le terminal (console série, appuyer sur Entrée). Pour
avoir aussi le shell dans la fenêtre à la place de l'interface, ajouter
`ipod.noui` aux paramètres du kernel dans `scripts/run-qemu.sh`.

- **Clavier** : AZERTY Mac par défaut dans la fenêtre. `ipod-keymap fr` passe
  en AZERTY PC, `ipod-keymap us` en QWERTY (`ipod-keymap` seul liste les
  choix). La console série utilise le clavier du terminal.
- **Réseau** : adresse obtenue automatiquement au démarrage ; internet passe
  par la machine hôte (`ping`, `wget`, `nslookup`…).
- **Services** : journal système (`logread`, `dmesg`) et tâches planifiées
  (`crontab`).
- **Outils** : `htop`, `nano`, `find`, `grep`, `locate`, `tar`, `xz`,
  `mkfs.ext4`, `sudo`… La liste complète est dans
  [docs/COMMANDES.md](docs/COMMANDES.md). `man COMMANDE` affiche l'aide.
- **Musique** : `zmusic list`, `zmusic play 0`, `zmusic status` (voir
  ci-dessous).
- **Arrêt** : `poweroff` ou `reboot`.

Le système tourne entièrement en RAM : tout changement (fichiers,
utilisateurs, clavier…) est perdu au redémarrage. Pour un changement
permanent, modifier `rootfs/overlay/` puis recompiler. Seule la musique
(`/media/ipod`) est conservée. `root` n'a pas de mot de passe.

## Musique

La musique vit sur une partition FAT32 nommée `IPOD`, montée sur
`/media/ipod` : `Musique/` pour les morceaux, `Jeux/` pour les futurs jeux.
FAT32 est lu par tous les ordinateurs sans logiciel à installer.

**Copier de la musique.** Sur l'iPod, le *mode disque* (`ipod-storage disk
on`) fait apparaître le stockage comme une clé USB sur l'ordinateur. Sous QEMU,
le script suivant joue le même rôle, avec ipodOS éteint :

```sh
./scripts/ipod-disk.sh open     # le disque IPOD s'ouvre dans le Finder
# glisser la musique dans Musique/, par ex. Musique/Artiste/Album/01 Titre.mp3
./scripts/ipod-disk.sh eject    # puis relancer ./scripts/run-qemu.sh
```

**Écouter.** Depuis l'interface (Musique, puis En écoute), ou en ligne de
commande. Le service `zmusic` démarre avec le système et joue en
arrière-plan : la musique continue quand on change d'écran ou que l'écran se
met en veille.

| Commande | Effet |
|---|---|
| `zmusic list` | morceaux, triés par artiste, album et numéro de piste |
| `zmusic play N` | lire le morceau N puis la suite |
| `zmusic pause`, `play`, `toggle`, `stop` | contrôle de la lecture |
| `zmusic next`, `prev`, `seek +30` | morceau suivant, précédent, avancer |
| `zmusic volume 60`, `shuffle on`, `repeat all` | volume, aléatoire, répétition |
| `zmusic status` | morceau en cours |
| `zmusic scan` | relire `Musique/` après une copie |

Formats lus : MP3, FLAC, OGG Vorbis et WAV. Le titre, l'artiste et l'album
viennent des étiquettes du fichier, sinon des noms de dossiers. Les fichiers
AAC/M4A (ceux d'iTunes) ne sont pas encore lus, et les morceaux protégés
d'Apple Music ne le seront jamais.

## Arborescence

```
config.mk                 versions (kernel, BusyBox, outils, LVGL, police) et cible
kernel/configs/           fragments Kconfig : ipod (commun), qemu, n78
kernel/dts/               device tree de l'iPod touch 5
kernel/drivers/ipod/      pilotes propres à l'iPod (AIC et timer), ajoutés au noyau
rootfs/overlay/           fichiers d'ipodOS copiés dans l'initramfs
  etc/                    configuration (init, réseau, utilisateurs, fuseau…)
  usr/local/bin/          compléments : file, lsblk, locate, sudo, ss, man, ipod-selftest
  usr/sbin/               scripts ipod-* (stockage, shell à l'écran, clavier, USB)
userspace/                programmes ipodOS en C
  ipod-ui/                interface graphique (LVGL) ; hal-linux.c : couche matérielle
  sim/                    simulateur sur ordinateur : couche matérielle et son (SDL3)
  zmusic/                 lecteur de musique (service + commande)
  zsplash/                écran de démarrage
  third_party/            décodeurs audio libres (minimp3, dr_flac, dr_wav, stb_vorbis)
scripts/                  build-*.sh, run-qemu.sh, test-qemu.sh, ipod-disk.sh, docker.sh
  sim.sh                  simulateur sur l'ordinateur (make sim)
  qemu-machine.sh         machine QEMU commune à run-qemu.sh et test-qemu.sh
  extract-devicetree.sh   DeviceTree Apple de l'iPod en texte (make devicetree)
  tools/                  outils Python : lecture d'archive à distance, img3, DeviceTree
docs/                     commandes, interface, démarrage, matériel, DeviceTree Apple
```

## Feuille de route

Le logiciel avance sous QEMU ; le matériel de l'iPod suit en parallèle.

**Logiciel (sous QEMU)**

- [x] Toolchain, kernel, initramfs BusyBox, splash
- [x] Commandes système complètes (réseau, journal, cron, utilisateurs, disques), autotest
- [x] Musique : service de lecture `zmusic`, stockage `IPOD`, copie depuis l'ordinateur
- [x] Interface graphique façon iPod : accueil, Musique (artistes, albums, morceaux), lecture en cours, réglages
- [x] Simulateur sur le Mac (`make sim`) : l'interface et la musique sans QEMU
- [ ] Jeux : format d'installation dans `Jeux/` et premiers jeux
- [ ] Lecture AAC/M4A, pochettes d'album

**Matériel (iPod touch 5)**

- [x] DeviceTree Apple extrait : adresses, interruptions, broches et puces de
  tous les composants ([docs/DEVICETREE-N78.md](docs/DEVICETREE-N78.md))
- [ ] Exécuter du code sur l'iPod (checkm8 A5) et colorer l'écran
- [ ] Shim `zboot` (MMU off, framebuffer iBoot → DTB) : logs du kernel à l'écran
- [ ] Contrôleur d'interruptions (AIC) et timer : pilote écrit
  (`kernel/drivers/ipod`), à valider sur l'appareil
  ([docs/BRINGUP-AIC.md](docs/BRINGUP-AIC.md))
- [ ] USB `dwc2` en gadget : shell et mode disque depuis l'ordinateur
- [ ] Codec audio : le son sur la prise casque et le haut-parleur
- [ ] NAND : garder la musique entre deux démarrages (difficile)
- [ ] Boutons, tactile, 2e cœur, batterie, Wi-Fi

## Mentions

ipodOS est un projet indépendant, sans lien avec Apple. iPod et iPod touch
sont des marques d'Apple Inc.
