# Démarrer Linux sur l'iPod touch 5

## Principe : un boot « tethered » depuis la RAM

ipodOS ne s'installe pas en flash. On charge l'image en RAM depuis un
ordinateur à chaque démarrage, et iOS reste intact sur la NAND : un simple
redémarrage relance iOS. Tant que rien n'écrit sur la NAND, on ne risque pas
de rendre l'appareil inutilisable.

```
Bootrom (SecureROM) --DFU--> [exploit checkm8] --> code non signé
     --> shim "zboot" --> Linux (zImage + DTB) --> initramfs ipodOS
```

## Étape 1 : exécuter du code non signé

La bootrom de l'A5 est vulnérable à **checkm8**, une faille matérielle que
Apple ne peut pas corriger par une mise à jour. Sur l'A5, l'exploit ne
fonctionne pas directement depuis un Mac : il faut un **Arduino + USB Host
Shield** qui pilote la connexion USB (projet open source « checkm8-a5 »).

Après l'exploit, l'appareil est en « pwned DFU » et accepte des images non
signées : un iBSS/iBEC patché, ou directement notre propre code.

## Étape 2 : le shim zboot (à écrire)

Linux ARM32 impose un état précis au moment où on saute dans la zImage :

- MMU désactivée, cache de données nettoyé puis désactivé ;
- `r0 = 0`, `r1 = 0xFFFFFFFF` (machine décrite par le DT), `r2` = adresse du DTB
  (ou `0` pour utiliser le DTB concaténé, `CONFIG_ARM_APPENDED_DTB`) ;
- CPU en mode SVC, interruptions masquées.

Le shim doit aussi lire la structure `boot_args` qu'iBoot passe à XNU (champ
`Video` : adresse, largeur, hauteur, stride et profondeur du framebuffer) et
reporter ces valeurs dans le nœud `simple-framebuffer` du DTB. C'est ainsi que
l'écran fonctionne sans driver d'affichage.

Deux façons de lancer le shim :

1. **Via iBoot patché** : charger l'image comme s'il s'agissait d'un kernel
   (commande `bootx`/`go` d'un iBEC patché). C'est le plus simple, et iBoot a
   déjà initialisé la RAM, les horloges et l'écran.
2. **Bootloader maison** : remplacer iBoot entièrement (comme pongoOS pour les
   appareils 64 bits). Bien plus long, car il faut initialiser la DRAM soi-même.

L'option 1 est recommandée.

## Étape 3 : premiers signes de vie

Jalons dans l'ordre :

1. Le shim remplit l'écran d'une couleur : le code s'exécute.
2. Les messages du kernel s'affichent à l'écran (fbcon sur simplefb) : le
   kernel décompresse et démarre.
3. Le pilote de l'AIC et du timer peint trois bandes en haut de l'écran : les
   trois vertes signifient que le noyau reçoit ses interruptions et son tic.
   Lecture des couleurs et marche à suivre : [BRINGUP-AIC.md](BRINGUP-AIC.md).
4. `zsplash` affiche le logo ipodOS : l'userspace tourne.
5. `dwc2` + gadget ACM : shell ipodOS depuis le Mac avec
   `screen /dev/tty.usbmodem* 115200`.

## Debug sans écran : l'UART Lightning

Le port Lightning expose une UART de debug, mais il faut un câble spécial qui
négocie ce mode avec la puce Tristar (câbles « DCSD » / « Kanzi », ou montage
DIY à base de microcontrôleur). Une fois câblé, ajouter le nœud UART au DTS et
`earlycon` dans `bootargs` pour lire les messages du kernel dès le début.
