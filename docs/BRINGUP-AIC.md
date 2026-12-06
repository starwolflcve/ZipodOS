# Mise au point de l'AIC et du timer sur l'iPod

Le pilote `kernel/drivers/ipod/irq-ipod-aic.c` gère le contrôleur
d'interruptions (AIC) et le timer de l'Apple A5. Sans eux, Linux se fige au
démarrage. Le pilote compile et fait partie de l'image `make TARGET=n78`, mais
il n'a **jamais tourné sur un iPod** : Apple ne documente pas ces blocs.
Ce document explique comment le valider, et quoi changer s'il ne marche pas.

## Ce que fait le pilote

| Rôle | Mécanisme | Source de l'hypothèse |
|---|---|---|
| Recevoir les interruptions | lecture de `0x2004` (événement : type et numéro), masques `0x4100`/`0x4180`, destination `0x3000` | pilote AIC1 des Mac M1 dans Linux (même identifiant `aic,1`) |
| Mesurer le temps | compteur 64 bits à `0x20`/`0x28` | `AIC.h` de XNU (`kAICMainTimLo/Hi`) |
| Programmer le tic | décompteur `0x2014`, activation `0x2010`, acquittement `0x2018` | `AIC.h` de XNU (`kAICTmrCnt/Cfg/IntStat`) |
| Recevoir le tic | en FIQ, via un relais qui déclenche une IRQ logicielle de l'AIC ; ou comme événement de type 7 | XNU traite le timer en FIQ sur ces puces |
| Fréquence | 24 MHz par défaut (`clock-frequency` du nœud) | quartz des SoC S5L ; vraie valeur à lire dans iBoot |

Linux reçoit un seul cœur (noyau sans SMP). Le 2e cœur viendra ensuite.

## Prérequis

1. L'image démarre sur l'iPod : checkm8, puis le shim `zboot` (voir
   [BOOT.md](BOOT.md)).
2. **`zboot` recopie la vraie adresse du framebuffer** dans le DTB (nœud
   `framebuffer0`). Sans elle, les bandes de diagnostic sont dessinées ailleurs
   qu'à l'écran.
3. Si possible, `zboot` recopie aussi `timebase-frequency` (DeviceTree Apple
   transmis par iBoot) dans `clock-frequency` du nœud `aic`.

## Lire l'écran

Le pilote peint trois bandes en haut de l'écran, avant toute console :

| Bande | Couleur | Signification |
|---|---|---|
| 0 (en haut) | jaune | le pilote démarre ; s'il reste jaune, il a planté en lisant l'AIC |
| 0 | vert | AIC prêt : le nombre d'interruptions lu est cohérent |
| 0 | rouge | AIC absent ou incohérent (adresse fausse ?) |
| 1 | vert | le compteur du timer avance |
| 1 | rouge | le compteur n'avance pas : registres `0x20`/`0x28` faux |
| 2 | vert | **première interruption du timer reçue** : le noyau a son tic |

Si les trois bandes sont vertes, le noyau continue : la console (fbcon)
apparaît ensuite avec les messages du démarrage, dont
`ipod-aic : N interruptions` et `ipod-aic : timer à 24000000 Hz`.

## Si une étape échoue

**Bande 0 rouge.** Le registre `0x0004` ne donne pas un nombre d'interruptions
plausible. Vérifier l'adresse (`0x3F200000`) et que le bloc est alimenté.
Afficher la valeur lue avec une couleur calculée à partir d'elle, plutôt qu'en
rouge fixe.

**Bande 1 rouge.** Le compteur 64 bits n'est pas à `0x20`/`0x28`. Pistes :
- le compteur du PMGR (`0x3F100000`, déclaré « timer » dans le DeviceTree Apple) ;
- le timer global du Cortex-A9 : son adresse se lit dans le registre CP15 CBAR.

**Bandes 0 et 1 vertes, bande 2 jamais verte.** Le tic n'arrive pas. Dans
l'ordre :
1. Le tic n'arrive peut-être ni en FIQ ni en type 7, mais comme une
   interruption numérotée. Ajouter un compteur par type et par numéro dans
   `aic_handle_irq()`, puis l'afficher en couleurs.
2. Sinon, essayer sans le relais FIQ : ajouter `apple,no-timer-fiq;` au nœud
   `aic`. Si une FIQ inconnue arrive en boucle, le système se fige dès
   l'activation des FIQ.
3. Vérifier le sens du décompteur (`0x2014`) : décompte jusqu'à 0, ou
   comparaison avec le compteur.
4. L'IRQ logicielle du timer est la dernière de l'AIC (`nr_irq - 1`). Si elle
   est câblée à un vrai périphérique, en choisir une autre avec
   `apple,timer-soft-irq = <N>;`.

**Le système se fige après la bande 2.** Le timer marche ; le problème est
ailleurs (console, initramfs). La console fbcon doit alors montrer les
messages : sinon, vérifier `simple-framebuffer`.

## Ensuite

- Interruptions entre cœurs (`0x2008`, `0x200c`) et démarrage du 2e cœur par
  le PMGR, pour activer le SMP.
- Contrôleur GPIO (boutons), puis USB (`dwc2`) pour un shell depuis
  l'ordinateur.
