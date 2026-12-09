# Matériel : iPod touch 5e génération

| | |
|---|---|
| Nom de code | N78AP (N78aAP pour la révision 2014) |
| SoC | Apple A5, S5L8942X (32 nm) |
| CPU | 2x ARM Cortex-A9 (ARMv7-A, NEON), ~800 MHz à 1 GHz |
| GPU | PowerVR SGX543MP2 |
| RAM | 512 Mo LPDDR2, à partir de 0x80000000 |
| Écran | 4", 640x1136, 326 ppp, tactile capacitif |
| Boutons | principal, marche/veille, volume + et - |
| Stockage | NAND brute (FTL Apple) |
| Connecteur | Lightning (USB 2.0 + UART de debug avec un câble spécial) |

La liste complète des composants, et ce qu'ils imposent à l'interface, est
dans [INTERFACE.md](INTERFACE.md).

## État des drivers dans ipodOS

Les adresses, interruptions, broches et puces viennent du DeviceTree Apple
(iOS 9.3.5). Le détail est dans [DEVICETREE-N78.md](DEVICETREE-N78.md).

| Bloc | Ce que dit le DeviceTree Apple | Pilote Linux | État |
|---|---|---|---|
| CPU Cortex-A9 | 2 cœurs ; le 2e démarre par le PMGR | natif ARMv7 | OK (testé sous QEMU) ; sur l'iPod, noyau sans SMP (un seul cœur) en attendant le démarrage du 2e cœur |
| Contrôleur d'interruptions | **AIC Apple** (`aic,1`) à `0x3F200000`, pas un GIC | `kernel/drivers/ipod/irq-ipod-aic.c` | **écrit, à valider sur l'appareil** ([BRINGUP-AIC.md](BRINGUP-AIC.md)) |
| Timer | compteur et décompteur dans l'AIC (d'après XNU) ; le PMGR est aussi déclaré « timer » | même pilote que l'AIC | **écrit, à valider sur l'appareil** |
| Framebuffer | adresse remplie par iBoot au démarrage | `simple-framebuffer` | `zboot` doit recopier l'adresse |
| UART | `uart-1,samsung`, `0x32600000`… | `samsung_tty` (`apple,s5l-uart`) | horloges à décrire |
| USB (mode appareil) | `0x36100000`, interruption 0x0B | `dwc2` probable | à confirmer sur l'appareil |
| Contrôleur GPIO | `gpio,s5l8940x`, `0x3FA00000`, 28 ports | à écrire | requis pour les boutons et le tactile |
| Boutons (power, volume, home) | port 0, broches 0 à 3 | `gpio-keys` | nœud complet dans le DTS, gestion complète dans `ipod-ui` ; attend le pilote GPIO |
| Écran tactile | `multi-touch,n78` sur SPI1, firmware chargé par l'OS | à écrire (difficile) | `ipod-ui` prêt pour le multipoint (testé sous QEMU) |
| Rétroéclairage | allumage par le PMU, réglage par le bloc DWI | à écrire | réglage déjà prévu dans `ipod-ui` |
| NAND | `fmi,s5l8940x`, FTL Apple propriétaire | à écrire (difficile) | **requis pour garder la musique** ; en attendant, tout est en RAM |
| Codec audio | **Cirrus Logic CS42L81** (SPI2 + I2S0), ampli **CS35L19** (I2C0) | à écrire | **requis pour la musique** |
| PMU / batterie | **Dialog D1881** (I2C0, `0x74`), batterie 1080 mAh | à écrire | |
| Wi-Fi / Bluetooth | Wi-Fi en **USB HSIC** (pas SDIO), Bluetooth sur UART3 | Bluetooth : `hci_uart` + `btbcm` (nœud `brcm,bcm4334-bt` dans le DTS) ; Wi-Fi : à étudier | Bluetooth : il faut l'UART (horloges) et le micrologiciel `brcm/BCM4334B0.hcd` dans `/lib/firmware`, à récupérer (Broadcom ne le diffuse pas librement) ; le service `zbt` et l'interface sont prêts |
| Accéléromètre, gyroscope | I2C2 : `0x1D` et `0x6A` (ST probable) | `st_accel` / `st_gyro` probables | pour les jeux |
| GPU | PowerVR SGX543MP2, `0x35100000` | aucun pilote libre | probablement jamais |

## Le DeviceTree Apple

Chaque firmware iOS contient un `DeviceTree.n78ap.img3` qui décrit tout le
matériel : nœuds, `compatible`, adresses (`reg`) et interruptions. Il joue le
même rôle que le `.dts` Linux, dans un format binaire propre à Apple.

`make devicetree` le télécharge chez Apple, le déchiffre et le convertit en
texte dans `out/devicetree/`. La méthode et le résumé sont dans
[DEVICETREE-N78.md](DEVICETREE-N78.md).
