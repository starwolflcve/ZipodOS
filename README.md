# ZipodOS

Un système d'exploitation basé sur **Linux** pour l'**iPod touch 5e génération**
(Apple A5, ARMv7 Cortex-A9).

> État : le système démarre sous QEMU, avec un shell complet, le réseau et
> environ 400 commandes Linux validées par un autotest (83/83). Le démarrage
> sur le vrai iPod demande encore le travail de bas niveau décrit dans
> [docs/BOOT.md](docs/BOOT.md) et [docs/HARDWARE.md](docs/HARDWARE.md).
> Prochaine étape : l'interface graphique.

## Architecture

```
┌─────────────────────────────────────────────┐
│ ZipodOS : zsplash, scripts zipod-*          │
├─────────────────────────────────────────────┤
│ BusyBox (init, shell, ~400 commandes)       │
│ + nano, htop, xz, e2fsprogs  — initramfs    │
├─────────────────────────────────────────────┤
│ Linux 6.12 LTS, ARM32 multiplatform         │
│   + device tree : QEMU vexpress-a9 / N78    │
├─────────────────────────────────────────────┤
│ Boot : checkm8 (A5) → shim zboot → zImage   │
└─────────────────────────────────────────────┘
```

Le kernel embarque l'initramfs : une seule image à charger en RAM. Rien n'est
écrit dans la flash de l'iPod, donc iOS reste intact.

## Démarrage rapide

Le kernel doit être compilé sous Linux. Sur macOS, on passe par Docker :

```sh
./scripts/docker.sh make                  # image QEMU (par défaut)
./scripts/docker.sh make TARGET=n78       # image iPod touch 5 (expérimental)
```

Le premier build télécharge et compile tout (kernel, BusyBox, outils) et prend
un moment ; les suivants ne recompilent que ce qui a changé. Les fichiers de
compilation sont dans le volume Docker `zipodos-build`, car le système de
fichiers de macOS, insensible à la casse, casse les sources du kernel.

Tester sous QEMU :

```sh
brew install qemu
./scripts/run-qemu.sh                     # fenêtre graphique + console série
NOGRAPHIC=1 ./scripts/run-qemu.sh         # console série seule
```

Vérifier que toutes les commandes système fonctionnent (83 tests, environ
30 s) :

```sh
./scripts/test-qemu.sh                    # ou make test
```

Sous Linux, `make`, `make run-qemu` et `make test` suffisent (paquets : voir
le `Dockerfile`). `make help` liste les autres cibles.

Les images produites :

| Fichier | Rôle |
|---|---|
| `out/qemu/zImage` + `zipod-qemu.dtb` | test sous QEMU |
| `out/n78/zipod-n78.img` | zImage + DTB concaténés, à charger sur l'iPod |

## Utiliser le système

Après le splash, un shell `root` s'ouvre dans la fenêtre QEMU et un autre
dans le terminal (console série, appuyer sur Entrée).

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
- **Arrêt** : `poweroff` ou `reboot`.

Le système tourne entièrement en RAM : tout changement (fichiers,
utilisateurs, clavier…) est perdu au redémarrage. Pour un changement
permanent, modifier `rootfs/overlay/` puis recompiler. `root` n'a pas de mot
de passe.

## Arborescence

```
config.mk                 versions (kernel, BusyBox, outils) et cible
kernel/configs/           fragments Kconfig : zipod (commun), qemu, n78
kernel/dts/               device trees : QEMU (corrigé) et iPod touch 5 (squelette)
rootfs/overlay/           fichiers de ZipodOS copiés dans l'initramfs
  etc/                    configuration (init, réseau, utilisateurs, fuseau…)
  usr/local/bin/          compléments : file, lsblk, locate, sudo, ss, man, zipod-selftest
  usr/sbin/               scripts zipod-* (shell à l'écran, clavier, USB)
userspace/                programmes ZipodOS en C (zsplash : écran de boot)
scripts/                  build-*.sh, run-qemu.sh, test-qemu.sh, docker.sh
docs/                     commandes disponibles, démarrage sur l'appareil, matériel
```

## Feuille de route

- [x] **Phase 0** : toolchain, kernel, initramfs BusyBox, splash, test QEMU
- [x] **Phase 0b** : commandes système complètes (réseau, journal, cron, utilisateurs, disques), autotest
- [ ] **Phase 1** : exécuter du code sur l'iPod (checkm8 A5) et colorer l'écran
- [ ] **Phase 2** : shim `zboot` (MMU off, framebuffer iBoot → DTB) : logs du kernel à l'écran
- [ ] **Phase 3** : contrôleur d'interruptions + timer dans le DTS : arrivée dans l'userspace
- [ ] **Phase 4** : USB `dwc2` en gadget : shell ZipodOS depuis l'ordinateur
- [ ] **Phase 5** : boutons, 2e cœur, tactile, Wi-Fi, batterie
- [ ] **Phase 6** : interface graphique ZipodOS (par ex. LVGL sur fbdev, pilotée au tactile)
