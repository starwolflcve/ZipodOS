/* SPDX-License-Identifier: GPL-2.0 */
/*
 * ipodOS — relais FIQ du timer de l'AIC (Apple A5).
 *
 * Copié sur le vecteur FIQ par set_fiq_handler() : code ARM, sans pile ni
 * données, indépendant de son adresse. En mode FIQ, r8 à r12 sont des
 * registres propres, préparés par aic_timer_fiq_setup() :
 *   r8  = adresse de AIC_TMR_STAT    r9  = 1 (acquitter le timer)
 *   r10 = adresse du mot AIC_SW_SET  r11 = bit de l'IRQ logicielle
 * Le timer est acquitté, puis une IRQ normale de l'AIC est déclenchée par
 * logiciel : Linux traite le tic dans aic_soft_timer_irq().
 */
#include <linux/linkage.h>

	.text
	.arm

	.global	ipod_aic_fiq_start
	.global	ipod_aic_fiq_end
ipod_aic_fiq_start:
	str	r9, [r8]		@ acquitter le timer
	str	r11, [r10]		@ déclencher l'IRQ logicielle
	subs	pc, lr, #4		@ retour d'exception FIQ
ipod_aic_fiq_end:
