# Commandes disponibles dans ZipodOS

ZipodOS fournit environ 400 commandes Linux standard via **BusyBox**. Il y
ajoute de vrais outils compilés pour ARM et quelques scripts de compatibilité.
`zipod-selftest` vérifie l'ensemble (102 tests), et `make test` le lance dans
QEMU.

## Gestion du système

| Besoin | Commandes |
|---|---|
| Infos système | `uname -a`, `cat /etc/os-release`, `hostname`, `uptime`, `free -m`, `nproc`, `cat /proc/cpuinfo` |
| Processus | `ps`, `top`, **`htop`**, `pstree`, `pidof`, `pgrep`, `kill`, `killall`, `pkill`, `nice`, `renice`, `lsof`, `watch`, `time` |
| Journal | `dmesg` (noyau), `logread` (journal système), `logread -f` (en direct), `logger` (écrire au journal) |
| Tâches planifiées | `crontab -e`, `crontab -l` (le service `crond` tourne au démarrage) |
| Utilisateurs | `id`, `whoami`, `adduser`, `deluser`, `addgroup`, `delgroup`, `passwd`, `chpasswd`, `su`, **`sudo`** |
| Date et heure | `date`, `hwclock`, fuseau horaire dans `/etc/TZ` (Europe/Paris par défaut) |
| Noyau | `sysctl`, `lsmod`, `zcat /proc/config.gz` (configuration du noyau) |
| Clavier | `zipod-keymap` (mac-fr, fr, us) |
| Arrêt | `poweroff`, `reboot`, `halt` |

## Fichiers et recherche

| Besoin | Commandes |
|---|---|
| Manipuler | `ls`, `cp`, `mv`, `rm`, `mkdir`, `ln`, `touch`, `chmod`, `chown`, `stat`, `tree` |
| Espace disque | `du -sh`, `df -h` |
| Chercher un fichier | `find / -name "*.conf"`, **`locate`** (`updatedb` pour réindexer), `which` |
| Chercher dans les fichiers | `grep -rn MOT /etc`, `grep -E`, `grep -i` |
| Type de fichier | **`file`** |
| Lire / éditer | `cat`, `less`, `more`, `head`, `tail -f`, **`nano`**, `vi` |
| Traiter du texte | `sed`, `awk`, `sort`, `uniq`, `wc`, `cut`, `tr`, `xargs`, `diff`, `patch`, `bc` |
| Archives | `tar`, `gzip`, **`xz`**, `bzip2`, `unzip`, `cpio` |
| Contrôle | `md5sum`, `sha256sum`, `hexdump`, `xxd`, `strings` |
| Aide | **`man COMMANDE`** (aide intégrée), `COMMANDE --help` |

## Musique

| Besoin | Commandes |
|---|---|
| Lister | **`zmusic list`** |
| Lire | **`zmusic play N`**, `pause`, `play`, `toggle`, `stop`, `next`, `prev`, `seek +30` |
| Réglages | **`zmusic volume 60`**, `shuffle on/off`, `repeat off/all/one` |
| État | **`zmusic status`** |
| Après une copie | **`zmusic scan`** |
| Stockage | **`zipod-storage status`**, `zipod-storage disk on/off` (mode disque USB, sur l'iPod) |

## Interface graphique

| Besoin | Commandes |
|---|---|
| Relancer l'interface | `killall zipod-ui` (init la relance aussitôt) |
| Shell à l'écran au lieu de l'interface | paramètre kernel `zipod.noui` |

L'interface elle-même est décrite dans [INTERFACE.md](INTERFACE.md).

## Disques

| Besoin | Commandes |
|---|---|
| Lister | **`lsblk`**, `blkid`, `fdisk -l`, `mount` |
| Formater | **`mkfs.ext4`** (ext2/3/4), `mkfs.vfat` |
| Vérifier / modifier | **`e2fsck`**, **`tune2fs`**, **`resize2fs`**, **`e2label`** |
| Monter une image | `mount -o loop image.img /mnt` |

## Réseau

Dans QEMU, l'adresse est obtenue automatiquement (DHCP) et l'accès à
internet passe par la machine hôte.

| Besoin | Commandes |
|---|---|
| Configuration | `ip addr`, `ip route`, `ifconfig`, `udhcpc -i eth0` |
| Diagnostic | `ping`, `traceroute`, `nslookup`, `netstat -tulpn`, **`ss -tuln`** |
| Transfert | `wget` (http et https), `nc`, `ftpget`, `tftp` |
| Serveurs simples | `httpd`, `telnetd` |

## Ce qui diffère d'un Linux de bureau

Les commandes en **gras** ne viennent pas de BusyBox :

- **Vrais outils** compilés pour ARM : `htop`, `nano`, `xz`, `mkfs.ext4`,
  `e2fsck`, `tune2fs`, `resize2fs`.
- **Programmes de ZipodOS** : `zmusic` (lecteur de musique), `zipod-storage`
  (stockage de la musique), `zipod-keymap` (clavier).
- **Versions légères** écrites pour ZipodOS (scripts dans `/usr/local/bin`) :
  `file`, `lsblk`, `locate`/`updatedb`, `sudo`, `ss`, `man`. Elles couvrent les
  usages courants, mais pas toutes les options des versions GNU.

D'autres différences tiennent au fonctionnement du système :

- Pas de pages de manuel complètes : `man` affiche l'aide intégrée.
- Le système tourne **en RAM** : tout changement (fichiers, utilisateurs,
  disposition du clavier…) est perdu au redémarrage, sauf ce qui est dans
  `/media/zipod` (musique, jeux). Pour un changement
  permanent, modifier `rootfs/overlay/` puis recompiler.
- Pas de gestionnaire de paquets : les logiciels s'ajoutent au build
  (`scripts/build-extras.sh`).
- `root` n'a pas de mot de passe.
