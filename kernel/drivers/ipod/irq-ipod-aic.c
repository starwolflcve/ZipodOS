// SPDX-License-Identifier: GPL-2.0
/*
 * ipodOS — contrôleur d'interruptions (AIC) et timer de l'Apple A5 (S5L8942X).
 *
 * L'A5 n'utilise pas le GIC d'ARM mais l'AIC d'Apple (« aic,1 » dans le
 * DeviceTree Apple, à 0x3F200000). Le timer fait partie du même bloc : un
 * compteur 64 bits qui tourne en continu et un décompteur qui déclenche une
 * interruption. Ce pilote gère donc les deux.
 *
 * Sources de la carte des registres (aucune documentation d'Apple) :
 *  - drivers/irqchip/irq-apple-aic.c (Linux) : AIC1 des Mac M1, même
 *    identifiant « aic,1 » que l'A5. Interruptions, masques, destinations.
 *  - pexpert/pexpert/arm/AIC.h (XNU, noyau open source d'Apple) : AIC des
 *    puces 32 bits, avec le timer (kAICMainTimLo/Hi, kAICTmrCfg/Cnt/IntStat).
 * Tout est à confirmer sur l'appareil : voir docs/BRINGUP-AIC.md.
 *
 * Arrivée du timer. Sur ces puces, XNU reçoit le timer en FIQ. Linux ARM32
 * n'utilise pas les FIQ : un petit relais en assembleur (ipod-aic-fiq.S)
 * acquitte le timer et déclenche par logiciel une interruption normale de
 * l'AIC, traitée ici. Si l'AIC signale au contraire le timer comme événement
 * de type 7, il est traité directement. Les deux chemins sont actifs, sauf si
 * le device tree contient « apple,no-timer-fiq ».
 *
 * Diagnostic sans console. Tant que le timer ne marche pas, l'iPod n'a aucune
 * console. Le pilote peint donc des bandes en haut de l'écran (framebuffer
 * laissé par iBoot) :
 *   bande 0 : jaune = AIC en cours d'initialisation, vert = AIC prêt,
 *             rouge = AIC introuvable ou incohérent
 *   bande 1 : vert = le compteur avance, rouge = compteur arrêté
 *   bande 2 : vert = première interruption du timer reçue (le noyau a son tic)
 *
 * Limites de cette première version : un seul cœur (pas d'interruptions
 * entre cœurs), pas de choix du type de déclenchement.
 */

#include <linux/bitfield.h>
#include <linux/bits.h>
#include <linux/clockchips.h>
#include <linux/clocksource.h>
#include <linux/cpumask.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/irq.h>
#include <linux/irqchip.h>
#include <linux/irqdomain.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/sched_clock.h>

#include <asm/delay.h>
#include <asm/exception.h>
#include <asm/fiq.h>

/* ---- Registres de l'AIC ---------------------------------------------------- */
#define AIC_INFO		0x0004
#define AIC_INFO_NR_IRQ		GENMASK(15, 0)
#define AIC_TIME_LO		0x0020		/* compteur 64 bits (XNU : kAICMainTimLo) */
#define AIC_TIME_HI		0x0028		/* (kAICMainTimHi) */
#define AIC_EVENT		0x2004		/* lire = acquitter et masquer (kAICIack) */
#define AIC_EVENT_TYPE		GENMASK(23, 16)
#define AIC_EVENT_NUM		GENMASK(15, 0)
#define AIC_EVENT_TYPE_IRQ	1
#define AIC_EVENT_TYPE_IPI	4
#define AIC_EVENT_TYPE_TIMER	7		/* (kAICIackVecTypeTimer) */
#define AIC_IPI_ACK		0x200c
#define AIC_IPI_OTHER		BIT(0)
#define AIC_IPI_SELF		BIT(31)
#define AIC_TMR_CFG		0x2010		/* (kAICTmrCfg) */
#define AIC_TMR_CFG_EN		BIT(0)
#define AIC_TMR_CNT		0x2014		/* décompteur (kAICTmrCnt) */
#define AIC_TMR_STAT		0x2018		/* (kAICTmrIntStat) */
#define AIC_TMR_STAT_PENDING	BIT(0)		/* écrire 1 = acquitter */
#define AIC_TARGET_CPU(i)	(0x3000 + (i) * 4)
#define AIC_SW_SET(i)		(0x4000 + (i) / 32 * 4)
#define AIC_SW_CLR(i)		(0x4080 + (i) / 32 * 4)
#define AIC_MASK_SET(i)		(0x4100 + (i) / 32 * 4)
#define AIC_MASK_CLR(i)		(0x4180 + (i) / 32 * 4)
#define AIC_BIT(i)		BIT((i) % 32)
#define AIC_MAX_IRQ		0x400

#define AIC_DEFAULT_FREQ	24000000	/* quartz de 24 MHz des SoC S5L */

static struct {
	void __iomem *base;
	struct irq_domain *domain;
	unsigned int nr_irq;
	unsigned int timer_hwirq;		/* IRQ logicielle qui porte le timer */
	u32 freq;
	bool ticked;
} aic;

static struct clock_event_device aic_clkevt;

/* ---- Bandes de diagnostic sur le framebuffer d'iBoot ----------------------- */
#define DBG_YELLOW	0xffffd200
#define DBG_GREEN	0xff22c55e
#define DBG_RED		0xffef4444

static void __iomem *dbg_fb;
static u32 dbg_stride, dbg_width;

static void __init dbg_map(void)
{
	struct device_node *np;
	struct resource res;

	np = of_find_compatible_node(NULL, NULL, "simple-framebuffer");
	if (!np)
		return;
	if (!of_address_to_resource(np, 0, &res) &&
	    !of_property_read_u32(np, "stride", &dbg_stride) &&
	    !of_property_read_u32(np, "width", &dbg_width))
		dbg_fb = ioremap(res.start, dbg_stride * 48);	/* 3 bandes de 16 lignes */
	of_node_put(np);
}

/* Bande n (12 lignes sur 16) en haut de l'écran, couleur ARGB. */
static void dbg_stripe(int n, u32 argb)
{
	int y;
	u32 x;

	if (!dbg_fb)
		return;
	for (y = n * 16; y < n * 16 + 12; y++)
		for (x = 0; x < dbg_width; x++)
			writel_relaxed(argb, dbg_fb + y * dbg_stride + x * 4);
}

/* ---- Contrôleur d'interruptions -------------------------------------------- */
static void aic_mask(struct irq_data *d)
{
	irq_hw_number_t hw = irqd_to_hwirq(d);

	writel_relaxed(AIC_BIT(hw), aic.base + AIC_SW_CLR(hw));
	writel_relaxed(AIC_BIT(hw), aic.base + AIC_MASK_SET(hw));
}

static void aic_unmask(struct irq_data *d)
{
	irq_hw_number_t hw = irqd_to_hwirq(d);

	writel_relaxed(AIC_BIT(hw), aic.base + AIC_MASK_CLR(hw));
}

/* La lecture de AIC_EVENT a masqué l'interruption : la démasquer en fin de traitement. */
static void aic_eoi(struct irq_data *d)
{
	if (!irqd_irq_masked(d))
		aic_unmask(d);
}

/* L'AIC ne permet pas de choisir le type de déclenchement. */
static int aic_set_type(struct irq_data *d, unsigned int type)
{
	return (type == IRQ_TYPE_LEVEL_HIGH || type == IRQ_TYPE_EDGE_RISING) ? 0 : -EINVAL;
}

static int aic_retrigger(struct irq_data *d)
{
	irq_hw_number_t hw = irqd_to_hwirq(d);

	writel_relaxed(AIC_BIT(hw), aic.base + AIC_MASK_CLR(hw));
	writel_relaxed(AIC_BIT(hw), aic.base + AIC_SW_SET(hw));
	return 1;
}

static struct irq_chip aic_chip = {
	.name		= "AIC",
	.irq_mask	= aic_mask,
	.irq_unmask	= aic_unmask,
	.irq_eoi	= aic_eoi,
	.irq_set_type	= aic_set_type,
	.irq_retrigger	= aic_retrigger,
};

static int aic_map(struct irq_domain *d, unsigned int virq, irq_hw_number_t hw)
{
	irq_set_chip_and_handler(virq, &aic_chip, handle_fasteoi_irq);
	irq_set_probe(virq);
	return 0;
}

static const struct irq_domain_ops aic_domain_ops = {
	.xlate	= irq_domain_xlate_onecell,
	.map	= aic_map,
};

static void aic_timer_tick(void);

static void __exception_irq_entry aic_handle_irq(struct pt_regs *regs)
{
	u32 event, type, num;

	do {
		/* lecture non relâchée : ordonnée avec les accès DMA */
		event = readl(aic.base + AIC_EVENT);
		type = FIELD_GET(AIC_EVENT_TYPE, event);
		num = FIELD_GET(AIC_EVENT_NUM, event);

		if (type == AIC_EVENT_TYPE_IRQ)
			generic_handle_domain_irq(aic.domain, num);
		else if (type == AIC_EVENT_TYPE_TIMER)
			aic_timer_tick();
		else if (type == AIC_EVENT_TYPE_IPI)	/* un seul cœur : acquitter */
			writel_relaxed(num == 1 ? AIC_IPI_OTHER : AIC_IPI_SELF,
				       aic.base + AIC_IPI_ACK);
		else if (event)
			pr_err_ratelimited("ipod-aic : événement inconnu %u:%u\n", type, num);
	} while (event);
}

static int __init aic_irq_init(struct device_node *node, struct device_node *parent)
{
	unsigned int i;

	dbg_map();
	dbg_stripe(0, DBG_YELLOW);

	aic.base = of_iomap(node, 0);
	if (!aic.base) {
		pr_err("ipod-aic : registres introuvables\n");
		dbg_stripe(0, DBG_RED);
		return -ENOMEM;
	}

	aic.nr_irq = FIELD_GET(AIC_INFO_NR_IRQ, readl_relaxed(aic.base + AIC_INFO));
	if (aic.nr_irq == 0 || aic.nr_irq > AIC_MAX_IRQ) {
		pr_err("ipod-aic : nombre d'interruptions incohérent (%u)\n", aic.nr_irq);
		dbg_stripe(0, DBG_RED);
		iounmap(aic.base);
		return -ENODEV;
	}

	/* Partir d'un état connu : tout masquer, effacer les IRQ logicielles,
	 * tout diriger vers le cœur 0. */
	for (i = 0; i < aic.nr_irq; i += 32) {
		writel_relaxed(~0u, aic.base + AIC_MASK_SET(i));
		writel_relaxed(~0u, aic.base + AIC_SW_CLR(i));
	}
	for (i = 0; i < aic.nr_irq; i++)
		writel_relaxed(BIT(0), aic.base + AIC_TARGET_CPU(i));

	aic.domain = irq_domain_add_linear(node, aic.nr_irq, &aic_domain_ops, NULL);
	if (!aic.domain) {
		dbg_stripe(0, DBG_RED);
		iounmap(aic.base);
		return -ENOMEM;
	}
	set_handle_irq(aic_handle_irq);

	pr_info("ipod-aic : %u interruptions\n", aic.nr_irq);
	dbg_stripe(0, DBG_GREEN);
	return 0;
}
IRQCHIP_DECLARE(ipod_aic, "apple,s5l8940x-aic", aic_irq_init);

/* ---- Timer ----------------------------------------------------------------- */
static u64 notrace aic_counter(void)
{
	u32 hi, lo, hi2;

	do {
		hi = readl_relaxed(aic.base + AIC_TIME_HI);
		lo = readl_relaxed(aic.base + AIC_TIME_LO);
		hi2 = readl_relaxed(aic.base + AIC_TIME_HI);
	} while (hi != hi2);
	return ((u64)hi << 32) | lo;
}

static u64 aic_cs_read(struct clocksource *cs)
{
	return aic_counter();
}

static struct clocksource aic_cs = {
	.name	= "apple-aic",
	.rating	= 400,
	.read	= aic_cs_read,
	.mask	= CLOCKSOURCE_MASK(64),
	.flags	= CLOCK_SOURCE_IS_CONTINUOUS,
};

static unsigned long aic_delay_read(void)
{
	return readl_relaxed(aic.base + AIC_TIME_LO);
}

static struct delay_timer aic_delay = {
	.read_current_timer = aic_delay_read,
};

static int aic_set_next_event(unsigned long delta, struct clock_event_device *evt)
{
	writel_relaxed(delta, aic.base + AIC_TMR_CNT);
	writel_relaxed(AIC_TMR_CFG_EN, aic.base + AIC_TMR_CFG);
	return 0;
}

static int aic_timer_shutdown(struct clock_event_device *evt)
{
	writel_relaxed(0, aic.base + AIC_TMR_CFG);
	writel_relaxed(AIC_TMR_STAT_PENDING, aic.base + AIC_TMR_STAT);
	return 0;
}

static void aic_timer_tick(void)
{
	writel_relaxed(AIC_TMR_STAT_PENDING, aic.base + AIC_TMR_STAT);
	if (unlikely(!aic.ticked)) {
		aic.ticked = true;
		dbg_stripe(2, DBG_GREEN);
	}
	if (aic_clkevt.event_handler)
		aic_clkevt.event_handler(&aic_clkevt);
}

/* IRQ logicielle déclenchée par le relais FIQ (ipod-aic-fiq.S). */
static irqreturn_t aic_soft_timer_irq(int irq, void *dev)
{
	writel_relaxed(AIC_BIT(aic.timer_hwirq), aic.base + AIC_SW_CLR(aic.timer_hwirq));
	aic_timer_tick();
	return IRQ_HANDLED;
}

extern unsigned char ipod_aic_fiq_start[], ipod_aic_fiq_end[];
static struct fiq_handler aic_fiq = { .name = "ipod-aic-timer" };

/*
 * Relais FIQ : le code de ipod-aic-fiq.S est copié sur le vecteur FIQ. Il
 * utilise les registres r8 à r11 propres au mode FIQ, préparés ici :
 * r8/r9 acquittent le timer, r10/r11 déclenchent l'IRQ logicielle.
 */
static int __init aic_timer_fiq_setup(void)
{
	struct pt_regs regs = { };

	if (claim_fiq(&aic_fiq))
		return -EBUSY;
	regs.ARM_r8 = (unsigned long)(aic.base + AIC_TMR_STAT);
	regs.ARM_r9 = AIC_TMR_STAT_PENDING;
	regs.ARM_r10 = (unsigned long)(aic.base + AIC_SW_SET(aic.timer_hwirq));
	regs.ARM_fp = AIC_BIT(aic.timer_hwirq);		/* r11 */
	set_fiq_regs(&regs);
	set_fiq_handler(ipod_aic_fiq_start, ipod_aic_fiq_end - ipod_aic_fiq_start);
	local_fiq_enable();
	return 0;
}

static int __init aic_timer_init(struct device_node *node)
{
	unsigned int virq, i;
	u64 t0, t1;
	int ret;

	if (!aic.base)
		return -ENODEV;			/* l'AIC n'a pas démarré */

	if (of_property_read_u32(node, "clock-frequency", &aic.freq))
		aic.freq = AIC_DEFAULT_FREQ;
	if (of_property_read_u32(node, "apple,timer-soft-irq", &aic.timer_hwirq))
		aic.timer_hwirq = aic.nr_irq - 1;
	if (aic.timer_hwirq >= aic.nr_irq)
		return -EINVAL;

	/* Le compteur doit avancer tout seul : sinon, rien ne marchera. */
	t0 = aic_counter();
	for (i = 0; i < 1000000; i++)
		cpu_relax();
	t1 = aic_counter();
	if (t1 == t0) {
		pr_err("ipod-aic : le compteur du timer n'avance pas\n");
		dbg_stripe(1, DBG_RED);
		return -ENODEV;
	}
	dbg_stripe(1, DBG_GREEN);

	clocksource_register_hz(&aic_cs, aic.freq);
	sched_clock_register(aic_counter, 64, aic.freq);
	aic_delay.freq = aic.freq;
	register_current_timer_delay(&aic_delay);	/* udelay sans calibrage */

	aic_timer_shutdown(NULL);
	virq = irq_create_mapping(aic.domain, aic.timer_hwirq);
	if (!virq)
		return -EINVAL;
	ret = request_irq(virq, aic_soft_timer_irq, IRQF_TIMER, "ipod-aic-timer", NULL);
	if (ret)
		return ret;

	if (!of_property_read_bool(node, "apple,no-timer-fiq")) {
		ret = aic_timer_fiq_setup();
		if (ret)
			pr_warn("ipod-aic : relais FIQ indisponible (%d)\n", ret);
	}

	aic_clkevt.name = "apple-aic";
	aic_clkevt.features = CLOCK_EVT_FEAT_ONESHOT;
	aic_clkevt.rating = 400;
	aic_clkevt.irq = virq;
	aic_clkevt.cpumask = cpumask_of(0);
	aic_clkevt.set_next_event = aic_set_next_event;
	aic_clkevt.set_state_shutdown = aic_timer_shutdown;
	aic_clkevt.set_state_oneshot_stopped = aic_timer_shutdown;
	clockevents_config_and_register(&aic_clkevt, aic.freq, 0xf, 0x7fffffff);

	pr_info("ipod-aic : timer à %u Hz, IRQ logicielle %u\n", aic.freq, aic.timer_hwirq);
	return 0;
}
TIMER_OF_DECLARE(ipod_aic_timer, "apple,s5l8940x-aic", aic_timer_init);
