# ZipodOS

Un système d'exploitation basé sur **Linux** pour l'**iPod touch 5e génération**
(Apple A5, ARMv7 Cortex-A9).

ZipodOS garde l'usage d'origine de l'iPod : on branche l'appareil à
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
│ zipod-ui : interface tactile (LVGL)         │
├─────────────────────────────────────────────┤
│ ZipodOS : zmusic, zsplash, scripts zipod-*  │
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
sur une partition FAT32 nommée `ZIPOD` (voir [Musique](#musique)).

## Démarrage rapide

Le kernel doit être compilé sous Linux. Sur macOS, on passe par Docker :

```sh
./scripts/docker.sh make                  # image QEMU (par défaut)
./scripts/docker.sh make TARGET=n78       # image iPod touch 5 (expérimental)
```

Le premier build télécharge et compile tout (kernel, BusyBox, outils, LVGL) et prend
un moment ; les suivants ne recompilent que ce qui a changé. Il crée aussi le
disque de musique de QEMU, avec trois morceaux de démo. Les fichiers de
compilation sont dans le volume Docker `zipodos-build`, car le système de
fichiers de macOS, insensible à la casse, casse les sources du kernel.

Tester sous QEMU :

```sh
brew install qemu
./scripts/run-qemu.sh                     # écran de l'iPod + console série + son
NOGRAPHIC=1 ./scripts/run-qemu.sh         # console série seule
QEMU_AUDIO=none ./scripts/run-qemu.sh     # sans son
```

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
| `out/qemu/zipod-disk.img` | disque de musique de QEMU (jamais effacé par `make clean`) |
| `out/n78/zipod-n78.img` | zImage + DTB concaténés, à charger sur l'iPod |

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
`zipod.noui` aux paramètres du kernel dans `scripts/run-qemu.sh`.

- **Clavier** : AZERTY Mac par défaut dans la fenêtre. `zipod-keymap fr` passe
  en AZERTY PC, `zipod-keymap us` en QWERTY (`zipod-keymap` seul liste les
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
(`/media/zipod`) est conservée. `root` n'a pas de mot de passe.

## Musique

La musique vit sur une partition FAT32 nommée `ZIPOD`, montée sur
`/media/zipod` : `Musique/` pour les morceaux, `Jeux/` pour les futurs jeux.
FAT32 est lu par tous les ordinateurs sans logiciel à installer.

**Copier de la musique.** Sur l'iPod, le *mode disque* (`zipod-storage disk
on`) fait apparaître le stockage comme une clé USB sur l'ordinateur. Sous QEMU,
le script suivant joue le même rôle, avec ZipodOS éteint :

```sh
./scripts/zipod-disk.sh open     # le disque ZIPOD s'ouvre dans le Finder
# glisser la musique dans Musique/, par ex. Musique/Artiste/Album/01 Titre.mp3
./scripts/zipod-disk.sh eject    # puis relancer ./scripts/run-qemu.sh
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
kernel/configs/           fragments Kconfig : zipod (commun), qemu, n78
kernel/dts/               device tree de l'iPod touch 5 (squelette)
rootfs/overlay/           fichiers de ZipodOS copiés dans l'initramfs
  etc/                    configuration (init, réseau, utilisateurs, fuseau…)
  usr/local/bin/          compléments : file, lsblk, locate, sudo, ss, man, zipod-selftest
  usr/sbin/               scripts zipod-* (stockage, shell à l'écran, clavier, USB)
userspace/                programmes ZipodOS en C
  zipod-ui/               interface graphique (LVGL)
  zmusic/                 lecteur de musique (service + commande)
  zsplash/                écran de démarrage
  third_party/            décodeurs audio libres (minimp3, dr_flac, dr_wav, stb_vorbis)
scripts/                  build-*.sh, run-qemu.sh, test-qemu.sh, zipod-disk.sh, docker.sh
  qemu-machine.sh         machine QEMU commune à run-qemu.sh et test-qemu.sh
docs/                     commandes, interface, démarrage sur l'appareil, matériel
```

## Feuille de route

Le logiciel avance sous QEMU ; le matériel de l'iPod suit en parallèle.

**Logiciel (sous QEMU)**

- [x] Toolchain, kernel, initramfs BusyBox, splash
- [x] Commandes système complètes (réseau, journal, cron, utilisateurs, disques), autotest
- [x] Musique : service de lecture `zmusic`, stockage `ZIPOD`, copie depuis l'ordinateur
- [x] Interface graphique façon iPod : accueil, Musique (artistes, albums, morceaux), lecture en cours, réglages
- [ ] Jeux : format d'installation dans `Jeux/` et premiers jeux
- [ ] Lecture AAC/M4A, pochettes d'album

**Matériel (iPod touch 5)**

- [ ] Exécuter du code sur l'iPod (checkm8 A5) et colorer l'écran
- [ ] Shim `zboot` (MMU off, framebuffer iBoot → DTB) : logs du kernel à l'écran
- [ ] Contrôleur d'interruptions + timer dans le DTS : arrivée dans l'userspace
- [ ] USB `dwc2` en gadget : shell et mode disque depuis l'ordinateur
- [ ] Codec audio : le son sur la prise casque et le haut-parleur
- [ ] NAND : garder la musique entre deux démarrages (difficile)
- [ ] Boutons, tactile, 2e cœur, batterie, Wi-Fi
