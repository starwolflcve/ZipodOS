# Le matériel de l'iPod touch 5 d'après le DeviceTree Apple

Ce document résume le DeviceTree d'Apple pour l'iPod touch 5 (N78AP, iOS 9.3.5,
build 13G36). C'est la description officielle du matériel, celle qu'iBoot
transmet au noyau d'iOS. Elle sert de référence pour `kernel/dts/ipod-n78.dts`
et pour les pilotes à écrire.

## Obtenir le DeviceTree

```sh
make devicetree        # ou ./scripts/extract-devicetree.sh [build]
```

Le script tourne sur l'ordinateur (curl, openssl, python3), sans Docker :

1. il demande l'adresse du firmware à api.ipsw.me : c'est un fichier d'Apple ;
2. il télécharge seulement `DeviceTree.n78ap.img3` dans l'archive, par requêtes
   HTTP partielles : environ 80 Ko au lieu de 1,6 Go ;
3. il déchiffre le fichier (AES-256) avec la clé publiée pour cette version ;
4. il convertit le format binaire d'Apple en texte, dans
   `out/devicetree/n78ap-13G36.txt`.

Le fichier d'Apple et sa transcription complète restent dans `out/`, qui n'est
pas versionné : ce sont des données d'Apple. Seuls les faits techniques
(adresses, broches, puces) sont repris ici.

**Valeurs remplies au démarrage.** Certaines valeurs sont à zéro dans le
fichier, car iBoot les remplit au démarrage : taille de la RAM, adresse du
framebuffer, numéros de série. Le shim `zboot` les lira dans `boot_args` (voir
[BOOT.md](BOOT.md)).

## Lire les valeurs

- **Adresses.** Tous les périphériques sont sous le nœud `arm-io`, dont la
  plage commence à l'adresse physique `0x30000000`. Une adresse `reg = 0x0f200000`
  dans un nœud fils correspond donc à l'adresse physique `0x3F200000`. Les
  adresses ci-dessous sont déjà converties.
- **Interruptions.** Les numéros sont ceux du contrôleur d'interruptions AIC,
  sauf ceux marqués « GPIO », qui passent par le contrôleur GPIO.
- **Broches GPIO.** Une valeur `0xPPNN` désigne la broche `NN` du port `PP`.
  Par exemple, `0x0604` est la broche 4 du port 6. Les ports ont 8 broches (de 0
  à 7) et le contrôleur a 28 ports. Le numéro Linux envisagé est
  `port × 8 + broche`.
- **« via PMU ».** Certaines broches et alimentations appartiennent au circuit
  d'alimentation (Dialog D1881), et non au SoC.

## Cœur du système (indispensable pour démarrer Linux)

| Bloc | Adresse physique | Détails | Pilote Linux |
|---|---|---|---|
| Processeurs | — | 2 × Cortex-A9 (`ARM,cortex-a9`). Le 2e cœur démarre par le PMGR (`function-enable_core`) | natif ; démarrage du 2e cœur à écrire |
| Contrôleur d'interruptions | `0x3F200000` (64 Ko) | `aic,1` : contrôleur maison d'Apple, **pas un GIC**. Les interruptions entre cœurs passent aussi par lui (numéros 0xC0 à 0xC3) | pilote écrit d'après l'AIC1 du M1 et le `AIC.h` de XNU : `kernel/drivers/ipod/irq-ipod-aic.c`, à valider ([BRINGUP-AIC.md](BRINGUP-AIC.md)) |
| Timer | `0x3F100000` (dans le PMGR) | le PMGR est déclaré `device_type = "timer"` | le pilote utilise le timer intégré à l'AIC (d'après XNU) ; pistes de repli : PMGR, timer global du Cortex-A9 |
| Gestion d'énergie (PMGR) | `0x3F100000` (+ blocs à `0x38C00000`…`0x3A600000`) | horloges, alimentation des blocs, démarrage du 2e cœur | à écrire |
| Chien de garde | `0x3F103020` | interruption 4 ; sert aussi à redémarrer | à écrire (simple) |
| Cache L2 | `0x3E000000`, `0x3FD00000` | `pl310,s5l8940x` | `cache-l2x0` probablement, à vérifier |
| Contrôleur GPIO | `0x3FA00000` | `gpio,s5l8940x`, 28 ports, interruption 0x77 ; c'est aussi un contrôleur d'interruptions | à écrire ; **les boutons et le tactile en dépendent** |

## Écran et rétroéclairage

| Bloc | Adresse physique | Détails | Pilote Linux |
|---|---|---|---|
| Contrôleur d'affichage (CLCD) | `0x3A100000`, `0x39200000`, `0x39300000` | interruptions 0x2B et 0x2A | inutile au début : `simple-framebuffer` réutilise l'écran allumé par iBoot |
| Liaison MIPI DSI | `0x39500000` | `mipi-dsim-1,samsung` : bloc Samsung | proche du pilote `samsung-dsim` (Exynos), plus tard |
| Dalle LCD | — | `lcd,pinot` ; reset broche `0x0206`, alimentation via PMU | plus tard |
| Rétroéclairage | DWI `0x3F700000` | allumage via PMU, réglage par le bloc DWI (interruption 6) | à écrire (`/sys/class/backlight`) |

## Boutons

| Bouton | Broche GPIO | Interruption GPIO | Réveil |
|---|---|---|---|
| Principal (« menu ») | `0x0000` (port 0, broche 0) | 0, type 7 | via PMU |
| Marche/veille (« hold ») | `0x0001` (port 0, broche 1) | 1, type 7 | via PMU |
| Volume + | `0x0002` (port 0, broche 2) | 2, type 5 | — |
| Volume − | `0x0003` (port 0, broche 3) | 3, type 5 | — |

Le type 7 signale sans doute les deux fronts (appui et relâchement), et le type
5 un seul front : à confirmer. Le niveau actif (bas ou haut) n'est pas indiqué.
Le nœud `gpio-keys` de `ipod-n78.dts` reprend ces broches. Il reste désactivé
tant que le contrôleur GPIO n'a pas de pilote.

## Tactile

| Élément | Valeur |
|---|---|
| Bus | SPI1, `0x32100000`, interruption 0x1D |
| Contrôleur | `multi-touch,n78` (puce non nommée dans le DeviceTree) |
| Interruption du contrôleur | GPIO 0x15 |
| Reset | broche `0x0106` (port 1, broche 6) |
| Sélection de puce | broche `0x0C07` (port 12, broche 7) |
| Alimentations | deux régulateurs du PMU (`0x20C`, `0x213`) |

Le contrôleur exécute un firmware chargé par iOS au démarrage. Linux devra
charger ce firmware, extrait d'iOS (il n'est pas redistribuable), puis parler
le protocole multipoint d'Apple sur SPI. C'est le pilote le plus difficile.
`ipod-ui` est déjà prêt à recevoir les événements multipoints qu'il produira.

## Son

| Élément | Valeur | Pilote Linux |
|---|---|---|
| Codec audio | **Cirrus Logic CS42L81** : commande par SPI2 (`0x32200000`, interruption GPIO 0x1E), données par I2S0 (`0x34190000`) | pas de pilote connu, à écrire (famille proche du CS42L73) |
| Ampli du haut-parleur | **Cirrus Logic CS35L19**, I2C0 adresse `0x40` ; reset broche `0x0107` | à écrire |
| I2S | I2S0 `0x34190000` (codec), I2S2 `0x34192000` (Bluetooth) ; `i2s-1,samsung` | proche des pilotes I2S Samsung |

## Alimentation, batterie et connecteur

| Élément | Valeur |
|---|---|
| PMU | **Dialog D1881**, I2C0 (`0x33200000`) adresse `0x74`. Il gère les régulateurs, des GPIO, le réveil par les boutons et le rétroéclairage |
| Batterie | capacité déclarée `1080 mAh` (`battery-capacity`) |
| Lightning | puce Tristar (`ths7383` / NXP `cbtl1608`), I2C0 adresse `0x1A` |
| USB (mode appareil) | `0x36100000`, interruption 0x0B ; contrôleur `usb-device,s5l8940x`, de la lignée Synopsys DesignWare d'après openiBoot, à confirmer pour `dwc2`. PHY : `0x36000000` |
| USB hôte | EHCI `0x36400000` (0x0C), OHCI `0x36500000` et `0x36600000` |

## Sans fil et capteurs

| Élément | Valeur |
|---|---|
| Wi-Fi | relié en **USB HSIC** (port 1 de l'EHCI), et non en SDIO. Reset via PMU, broches `0x0100`/`0x0101` (prêt), `0x0006` (réveil) |
| Bluetooth | UART3 (`0x32800000`, interruption 0x18). Alimentation via PMU, réveil broche `0x0007` |
| Accéléromètre | `ap3dsh` (nom Apple ; ST LIS3DSH probable), I2C2 (`0x33400000`) adresse `0x1D` |
| Gyroscope | `ap3gdl` (ST L3GD20 probable), I2C2 adresse `0x6A` |

## Autres blocs

| Bloc | Adresse physique | Détails |
|---|---|---|
| UART1 à UART4 | `0x32600000`, `0x32700000`, `0x32800000`, `0x32900000` | `uart-1,samsung`, interruptions 0x16 à 0x19 : accessoires (UART1, UART2), Bluetooth (UART3), débogage Wi-Fi (UART4). L'UART de débogage du câble Lightning n'est pas décrite |
| I2C0, I2C2 | `0x33200000`, `0x33400000` | interruptions 0x12 et 0x14 |
| NAND | `0x31200000`… (6 blocs) | `fmi,s5l8940x`, interruptions 0x21 et 0x22 |
| DMA | `0x37000000`, `0x37800000` | `cdma` |
| GPU | `0x35100000` | PowerVR SGX543MP2 (`gpu,s5l8940x`), interruption 0x31 : pas de pilote libre |
| PWM | `0x33500000` | interruption 0x10 |
