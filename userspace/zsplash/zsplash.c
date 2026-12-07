/*
 * zsplash — écran de démarrage d'ipodOS, dessiné directement sur /dev/fb0.
 *
 *   zsplash [message]
 *
 * Fonctionne quel que soit le format du framebuffer (16, 24 ou 32 bpp) en
 * lisant les décalages RGB fournis par le driver. Pensé pour l'écran 640x1136
 * de l'iPod touch 5, mais s'adapte à toute résolution.
 */
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static struct fb_var_screeninfo vi;
static struct fb_fix_screeninfo fi;
static uint8_t *fb;

/* ---- pixels -------------------------------------------------------------- */

static uint32_t chan(uint8_t v, const struct fb_bitfield *f)
{
	if (f->length == 0)
		return 0;
	uint32_t x = f->length >= 8 ? v : (uint32_t)v >> (8 - f->length);
	return x << f->offset;
}

static uint32_t rgb(uint8_t r, uint8_t g, uint8_t b)
{
	return chan(r, &vi.red) | chan(g, &vi.green) | chan(b, &vi.blue) |
	       chan(0xff, &vi.transp);
}

static void pixel(int x, int y, uint32_t c)
{
	if (x < 0 || y < 0 || x >= (int)vi.xres || y >= (int)vi.yres)
		return;
	unsigned bpp = vi.bits_per_pixel / 8;
	uint8_t *p = fb + (y + vi.yoffset) * fi.line_length + (x + vi.xoffset) * bpp;
	switch (bpp) {
	case 2: *(uint16_t *)p = (uint16_t)c; break;
	case 3: p[0] = c; p[1] = c >> 8; p[2] = c >> 16; break;
	case 4: *(uint32_t *)p = c; break;
	}
}

static void rect(int x, int y, int w, int h, uint32_t c)
{
	for (int j = y; j < y + h; j++)
		for (int i = x; i < x + w; i++)
			pixel(i, j, c);
}

/* ---- police -------------------------------------------------------------
 * Chaque caractère fait 5 points de large et 9 de haut : 7 jusqu'à la ligne
 * de base (capitales, chiffres, hampes de b, d, l…), 2 en dessous pour les
 * jambages de g, j, p, q, y. L'œil des minuscules occupe les lignes 2 à 6 ;
 * leurs accents, les lignes 0 et 1. Bit 0x10 = colonne de gauche. */
#define GLYPH_H 9

static const uint8_t upper[26][GLYPH_H] = {
	['A' - 'A'] = {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11},
	['B' - 'A'] = {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
	['C' - 'A'] = {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
	['D' - 'A'] = {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E},
	['E' - 'A'] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
	['F' - 'A'] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
	['G' - 'A'] = {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F},
	['H' - 'A'] = {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
	['I' - 'A'] = {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
	['J' - 'A'] = {0x07,0x02,0x02,0x02,0x02,0x12,0x0C},
	['K' - 'A'] = {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
	['L' - 'A'] = {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
	['M' - 'A'] = {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
	['N' - 'A'] = {0x11,0x11,0x19,0x15,0x13,0x11,0x11},
	['O' - 'A'] = {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
	['P' - 'A'] = {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},
	['Q' - 'A'] = {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
	['R' - 'A'] = {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
	['S' - 'A'] = {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},
	['T' - 'A'] = {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
	['U' - 'A'] = {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
	['V' - 'A'] = {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},
	['W' - 'A'] = {0x11,0x11,0x11,0x15,0x15,0x15,0x0A},
	['X' - 'A'] = {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
	['Y' - 'A'] = {0x11,0x11,0x11,0x0A,0x04,0x04,0x04},
	['Z' - 'A'] = {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
};

static const uint8_t lower[26][GLYPH_H] = {
	['a' - 'a'] = {0x00,0x00,0x0E,0x01,0x0F,0x11,0x0F},
	['b' - 'a'] = {0x10,0x10,0x16,0x19,0x11,0x11,0x1E},
	['c' - 'a'] = {0x00,0x00,0x0E,0x10,0x10,0x11,0x0E},
	['d' - 'a'] = {0x01,0x01,0x0D,0x13,0x11,0x11,0x0F},
	['e' - 'a'] = {0x00,0x00,0x0E,0x11,0x1F,0x10,0x0E},
	['f' - 'a'] = {0x06,0x09,0x08,0x1C,0x08,0x08,0x08},
	['g' - 'a'] = {0x00,0x00,0x0F,0x11,0x11,0x11,0x0F,0x01,0x0E},
	['h' - 'a'] = {0x10,0x10,0x16,0x19,0x11,0x11,0x11},
	['i' - 'a'] = {0x04,0x00,0x0C,0x04,0x04,0x04,0x0E},
	['j' - 'a'] = {0x02,0x00,0x06,0x02,0x02,0x02,0x02,0x12,0x0C},
	['k' - 'a'] = {0x10,0x10,0x12,0x14,0x18,0x14,0x12},
	['l' - 'a'] = {0x0C,0x04,0x04,0x04,0x04,0x04,0x0E},
	['m' - 'a'] = {0x00,0x00,0x1A,0x15,0x15,0x15,0x15},
	['n' - 'a'] = {0x00,0x00,0x16,0x19,0x11,0x11,0x11},
	['o' - 'a'] = {0x00,0x00,0x0E,0x11,0x11,0x11,0x0E},
	['p' - 'a'] = {0x00,0x00,0x1E,0x11,0x11,0x11,0x1E,0x10,0x10},
	['q' - 'a'] = {0x00,0x00,0x0F,0x11,0x11,0x11,0x0F,0x01,0x01},
	['r' - 'a'] = {0x00,0x00,0x16,0x19,0x10,0x10,0x10},
	['s' - 'a'] = {0x00,0x00,0x0F,0x10,0x0E,0x01,0x1E},
	['t' - 'a'] = {0x08,0x08,0x1C,0x08,0x08,0x09,0x06},
	['u' - 'a'] = {0x00,0x00,0x11,0x11,0x11,0x13,0x0D},
	['v' - 'a'] = {0x00,0x00,0x11,0x11,0x11,0x0A,0x04},
	['w' - 'a'] = {0x00,0x00,0x11,0x11,0x15,0x15,0x0A},
	['x' - 'a'] = {0x00,0x00,0x11,0x0A,0x04,0x0A,0x11},
	['y' - 'a'] = {0x00,0x00,0x11,0x11,0x11,0x11,0x0F,0x01,0x0E},
	['z' - 'a'] = {0x00,0x00,0x1F,0x02,0x04,0x08,0x1F},
};

static const uint8_t digits[10][GLYPH_H] = {
	{0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
	{0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},
	{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
	{0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
	{0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
};

/* Ponctuation et minuscules accentuées du français */
static const struct {
	uint32_t code;
	uint8_t g[GLYPH_H];
} extra[] = {
	{ '.',    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C} },
	{ '-',    {0x00,0x00,0x00,0x1F} },
	{ ':',    {0x00,0x0C,0x0C,0x00,0x0C,0x0C} },
	{ 0x2026, {0x00,0x00,0x00,0x00,0x00,0x00,0x15} },          /* … */
	{ 0xE0,   {0x08,0x04,0x0E,0x01,0x0F,0x11,0x0F} },          /* à */
	{ 0xE2,   {0x04,0x0A,0x0E,0x01,0x0F,0x11,0x0F} },          /* â */
	{ 0xE7,   {0x00,0x00,0x0E,0x10,0x10,0x11,0x0E,0x04,0x0C} }, /* ç */
	{ 0xE8,   {0x08,0x04,0x0E,0x11,0x1F,0x10,0x0E} },          /* è */
	{ 0xE9,   {0x02,0x04,0x0E,0x11,0x1F,0x10,0x0E} },          /* é */
	{ 0xEA,   {0x04,0x0A,0x0E,0x11,0x1F,0x10,0x0E} },          /* ê */
	{ 0xEB,   {0x0A,0x00,0x0E,0x11,0x1F,0x10,0x0E} },          /* ë */
	{ 0xEE,   {0x04,0x0A,0x0C,0x04,0x04,0x04,0x0E} },          /* î */
	{ 0xEF,   {0x0A,0x00,0x0C,0x04,0x04,0x04,0x0E} },          /* ï */
	{ 0xF4,   {0x04,0x0A,0x0E,0x11,0x11,0x11,0x0E} },          /* ô */
	{ 0xF9,   {0x08,0x04,0x11,0x11,0x11,0x13,0x0D} },          /* ù */
	{ 0xFB,   {0x04,0x0A,0x11,0x11,0x11,0x13,0x0D} },          /* û */
};

/* Caractère suivant d'un texte UTF-8 (jusqu'à U+FFFF) ; avance *s. */
static uint32_t next_char(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	uint32_t c = *p++;
	if (c >= 0xE0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80) {
		c = (c & 0x0F) << 12 | (uint32_t)(p[0] & 0x3F) << 6 | (p[1] & 0x3F);
		p += 2;
	} else if (c >= 0xC0 && (p[0] & 0xC0) == 0x80) {
		c = (c & 0x1F) << 6 | (p[0] & 0x3F);
		p++;
	}
	*s = (const char *)p;
	return c;
}

static const uint8_t *glyph(uint32_t c)
{
	for (size_t i = 0; i < sizeof extra / sizeof extra[0]; i++)
		if (extra[i].code == c)
			return extra[i].g;
	/* Autres lettres accentuées (U+00C0 à U+00FD) : la lettre sans accent.
	 * Les capitales n'ont pas la place d'un accent au-dessus. */
	if (c >= 0xC0 && c <= 0xFD)
		c = (unsigned char)"AAAAAAACEEEEIIIIDNOOOOO OUUUUY  "
				   "aaaaaaaceeeeiiiidnooooo ouuuuy"[c - 0xC0];
	if (c >= 'A' && c <= 'Z') return upper[c - 'A'];
	if (c >= 'a' && c <= 'z') return lower[c - 'a'];
	if (c >= '0' && c <= '9') return digits[c - '0'];
	return NULL; /* espace ou caractère inconnu */
}

/* Texte centré horizontalement, chaque point de police fait s x s pixels. */
static void text_centered(const char *str, int y, int s, uint32_t c)
{
	int adv = 6 * s, n = 0;
	for (const char *p = str; *p; n++)
		next_char(&p);
	int x = ((int)vi.xres - n * adv + s) / 2;
	for (const char *p = str; *p; x += adv) {
		const uint8_t *g = glyph(next_char(&p));
		if (!g)
			continue;
		for (int row = 0; row < GLYPH_H; row++)
			for (int col = 0; col < 5; col++)
				if (g[row] & (0x10 >> col))
					rect(x + col * s, y + row * s, s, s, c);
	}
}

/* ---- logo ---------------------------------------------------------------- */

/* Couleur de la tuile au point (i, j) : gris anthracite, plus clair en
 * haut, comme les icônes d'applications */
static void tile_color(int i, int j, int size, int c[3])
{
	(void)i;
	c[0] = 62 - 34 * j / size;
	c[1] = 62 - 34 * j / size;
	c[2] = 65 - 35 * j / size;
}

/* Le « i » du logo, en coordonnées de la tuile (0..size) : un point rond
 * au-dessus d'une barre aux bouts arrondis. */
struct letter_i {
	float cx;              /* axe vertical */
	float dot_y, dot_r;    /* centre et rayon du point */
	float stem_y0, stem_y1, stem_r;   /* centres des bouts arrondis, demi-largeur */
};

static int inside_i(const struct letter_i *l, float x, float y)
{
	float dx = x - l->cx, dy = y - l->dot_y;
	if (dx * dx + dy * dy <= l->dot_r * l->dot_r)
		return 1;
	float yc = y < l->stem_y0 ? l->stem_y0 : y > l->stem_y1 ? l->stem_y1 : y;
	dy = y - yc;
	return dx * dx + dy * dy <= l->stem_r * l->stem_r;
}

/* Tuile arrondie façon icône, avec un « i » blanc. */
static void logo(int cx, int cy, int size)
{
	int x0 = cx - size / 2, y0 = cy - size / 2, r = size / 5;
	int c[3];

	for (int j = 0; j < size; j++) {
		for (int i = 0; i < size; i++) {
			int dx = i < r ? r - i : (i >= size - r ? i - (size - r - 1) : 0);
			int dy = j < r ? r - j : (j >= size - r ? j - (size - r - 1) : 0);
			if (dx * dx + dy * dy > r * r)
				continue;
			tile_color(i, j, size, c);
			pixel(x0 + i, y0 + j, rgb(c[0], c[1], c[2]));
		}
	}

	/* Proportions du « i » : hauteur 58 % de la tuile, centrée ; barre de
	 * 15 % de large ; point un peu plus gros que la barre. */
	float h = size * 0.58f, top = (size - h) / 2, sw = size * 0.15f;
	struct letter_i l = {
		.cx = size / 2.0f,
		.dot_r = sw * 0.62f,
		.stem_r = sw / 2,
	};
	l.dot_y = top + l.dot_r;
	l.stem_y0 = top + 2 * l.dot_r + sw * 0.55f + l.stem_r;
	l.stem_y1 = top + h - l.stem_r;

	/* Bords lissés : chaque pixel est mélangé selon la part couverte par la
	 * lettre (4 x 4 échantillons). */
	const int ink[3] = { 255, 255, 255 };
	int ix0 = (int)(l.cx - l.dot_r) - 1, ix1 = (int)(l.cx + l.dot_r) + 2;
	int iy0 = (int)top - 1, iy1 = (int)(top + h) + 2;
	for (int j = iy0; j < iy1; j++) {
		for (int i = ix0; i < ix1; i++) {
			int n = 0;
			for (int sy = 0; sy < 4; sy++)
				for (int sx = 0; sx < 4; sx++)
					n += inside_i(&l, i + (sx + 0.5f) / 4, j + (sy + 0.5f) / 4);
			if (!n)
				continue;
			tile_color(i, j, size, c);
			pixel(x0 + i, y0 + j, rgb((c[0] * (16 - n) + ink[0] * n) / 16,
						  (c[1] * (16 - n) + ink[1] * n) / 16,
						  (c[2] * (16 - n) + ink[2] * n) / 16));
		}
	}
}

/* ---- main ---------------------------------------------------------------- */

int main(int argc, char **argv)
{
	const char *msg = argc > 1 ? argv[1] : "";
	int fd = open("/dev/fb0", O_RDWR);
	if (fd < 0) {
		perror("zsplash: /dev/fb0");
		return 1;
	}
	if (ioctl(fd, FBIOGET_VSCREENINFO, &vi) || ioctl(fd, FBIOGET_FSCREENINFO, &fi)) {
		perror("zsplash: ioctl");
		return 1;
	}
	fb = mmap(NULL, fi.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (fb == MAP_FAILED) {
		perror("zsplash: mmap");
		return 1;
	}

	int W = vi.xres, H = vi.yres;
	int unit = (W < H ? W : H) / 64; /* échelle : ~10 px sur l'iPod */
	if (unit < 1)
		unit = 1;

	/* Fond noir, comme le démarrage du premier iPhone */
	rect(0, 0, W, H, rgb(0, 0, 0));

	logo(W / 2, H * 2 / 5, unit * 24);
	text_centered("ipodOS", H * 2 / 5 + unit * 16, unit, rgb(255, 255, 255));
	/* message sous le titre, après les jambages de « p » (lignes 7 et 8) */
	text_centered(msg, H * 2 / 5 + unit * 28, unit / 2 ? unit / 2 : 1,
		      rgb(142, 142, 147));

	munmap(fb, fi.smem_len);
	close(fd);
	return 0;
}
