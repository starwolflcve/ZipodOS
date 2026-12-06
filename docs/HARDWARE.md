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

## État des drivers dans ZipodOS

Les drivers marqués « à identifier » demandent d'abord de relever l'adresse
MMIO et le type du bloc dans le DeviceTree Apple (voir plus bas).

| Bloc | Driver Linux envisagé | État |
|---|---|---|
| CPU Cortex-A9 | natif ARMv7 | OK (testé sous QEMU) |
| Contrôleur d'interruptions | GIC (`arm,cortex-a9-gic`) ou AIC Apple | à identifier : **bloquant** |
| Timer | TWD/global timer A9, ou timer Apple | à identifier : **bloquant** |
| Framebuffer | `simple-framebuffer` (laissé allumé par iBoot) | adresse à confirmer |
| UART | `samsung_tty` (lignée S5L) | à identifier |
| USB OTG | `dwc2` (Synopsys DesignWare) | à identifier |
| Démarrage du 2e cœur | `enable-method` à écrire | plus tard (`maxcpus=1`) |
| Boutons (power, volume, home) | `gpio-keys` | à faire |
| Écran tactile | contrôleur SPI, firmware chargé par l'OS | à faire (difficile) |
| NAND | FTL Apple propriétaire | à faire (difficile) : **requis pour garder la musique** ; en attendant, système et musique en RAM |
| Codec audio | I2S + codec Cirrus Logic/Apple sur I2C, à identifier | à faire : **requis pour la musique** (prise casque, haut-parleur) |
| Wi-Fi/Bluetooth | Broadcom (`brcmfmac` en SDIO, à confirmer) | à faire |
| PMIC / batterie | Dialog (I2C) | à faire |
| GPU | aucun driver libre | probablement jamais |

## Trouver les adresses : le DeviceTree Apple

Chaque IPSW iOS contient un `DeviceTree.n78ap.img3` qui décrit tout le matériel :
nœuds, `compatible`, adresses (`reg`) et interruptions. Il joue le même rôle
que le `.dts` Linux, dans un format binaire propre à Apple.

1. Télécharger l'IPSW iOS 6 à 9 de l'iPod touch 5 (N78AP).
2. Extraire `Firmware/all_flash/.../DeviceTree.n78ap.img3`.
3. Le déchiffrer si besoin (clés publiées pour la plupart des versions sur
   The Apple Wiki) avec un outil img3 (xpwntool, img3tool…).
4. Le convertir en texte avec un parseur de DeviceTree Apple, puis reporter les
   blocs utiles dans `kernel/dts/zipod-n78.dts`.

Le point de départ : les nœuds `arm-io` (adresse de base des périphériques),
`aic`/`interrupt-controller`, `timer`, `uart0` et `usb-complex`/`otgphy`.
