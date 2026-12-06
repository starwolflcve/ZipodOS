/*
 * zsplash — écran de démarrage d'ipodOS, dessiné directement sur /dev/fb0.
 *
 *   zsplash [message]
 *
 * Fonctionne quel que soit le format du framebuffer (16, 24 ou 32 bpp) en
 * lisant les décalages RGB fournis par le driver. Pensé pour l'écran 640x1136
 * de l'iPod touch 5, mais s'adapte à toute résolution.
 */
#include <ctype.h>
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

/* ---- police 5x7 ---------------------------------------------------------- */

static const uint8_t font[][7] = {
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

static const uint8_t digits[][7] = {
	{0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
	{0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},
	{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
	{0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
	{0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
};

static const uint8_t glyph_dot[7]   = {0, 0, 0, 0, 0, 0x0C, 0x0C};
static const uint8_t glyph_dash[7]  = {0, 0, 0, 0x1F, 0, 0, 0};
static const uint8_t glyph_colon[7] = {0, 0x0C, 0x0C, 0, 0x0C, 0x0C, 0};

static const uint8_t *glyph(char ch)
{
	ch = toupper((unsigned char)ch);
	if (ch >= 'A' && ch <= 'Z') return font[ch - 'A'];
	if (ch >= '0' && ch <= '9') return digits[ch - '0'];
	if (ch == '.') return glyph_dot;
	if (ch == '-') return glyph_dash;
	if (ch == ':') return glyph_colon;
	return NULL; /* espace ou caractère inconnu */
}

/* Texte centré horizontalement, chaque point de police fait s x s pixels. */
static void text_centered(const char *str, int y, int s, uint32_t c)
{
	int adv = 6 * s;
	int x = ((int)vi.xres - (int)strlen(str) * adv + s) / 2;
	for (; *str; str++, x += adv) {
		const uint8_t *g = glyph(*str);
		if (!g)
			continue;
		for (int row = 0; row < 7; row++)
			for (int col = 0; col < 5; col++)
				if (g[row] & (0x10 >> col))
					rect(x + col * s, y + row * s, s, s, c);
	}
}

/* ---- logo ---------------------------------------------------------------- */

/* Tuile arrondie façon icône, avec un « Z » blanc. */
static void logo(int cx, int cy, int size)
{
	int x0 = cx - size / 2, y0 = cy - size / 2, r = size / 5;

	for (int j = 0; j < size; j++) {
		for (int i = 0; i < size; i++) {
			int dx = i < r ? r - i : (i >= size - r ? i - (size - r - 1) : 0);
			int dy = j < r ? r - j : (j >= size - r ? j - (size - r - 1) : 0);
			if (dx * dx + dy * dy > r * r)
				continue;
			int t = 255 * (i + j) / (2 * size);
			pixel(x0 + i, y0 + j, rgb(212 - t / 2, 241 - t / 3, 252 - t / 8)); /* glacier */
		}
	}

	uint32_t w = rgb(10, 31, 68); /* lettre bleu marine */
	int m = size / 4, th = size / 9;
	int zx = x0 + m, zy = y0 + m, zs = size - 2 * m;

	rect(zx, zy, zs, th, w);              /* barre du haut */
	rect(zx, zy + zs - th, zs, th, w);    /* barre du bas  */
	for (int t = 0; t < zs - 2 * th; t++) /* diagonale     */
		rect(zx + zs - th - t * (zs - th) / (zs - 2 * th),
		     zy + th + t, th, 1, w);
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

	/* Fond : dégradé vertical bleu marine */
	for (int y = 0; y < H; y++)
		rect(0, y, W, 1, rgb(8 + 11 * y / H, 24 + 27 * y / H, 51 + 51 * y / H));

	logo(W / 2, H * 2 / 5, unit * 24);
	text_centered("ipodOS", H * 2 / 5 + unit * 16, unit, rgb(255, 255, 255));
	text_centered(msg, H * 2 / 5 + unit * 26, unit / 2 ? unit / 2 : 1,
		      rgb(159, 186, 214));

	munmap(fb, fi.smem_len);
	close(fd);
	return 0;
}
