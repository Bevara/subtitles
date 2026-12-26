/*
 *  EBU STL (.stl, EBU Tech 3264): the exchange format of European television,
 *  a header of 1024 bytes and blocks of 128, one or several for each subtitle.
 *
 *  This file is part of the Bevara filters, LGPL-2.1-or-later.
 */
#include "subs.h"

#include <stdio.h>
#include <string.h>

/* 0xa0 to 0xff of ISO 6937; 0: a letter that is not used, or an accent, which
 * comes before the letter it goes on */
static const uint16_t latin[96] = {
	0x00a0, 0x00a1, 0x00a2, 0x00a3, 0x0024, 0x00a5, 0x0023, 0x00a7, 0x00a4, 0x2018, 0x201c, 0x00ab, 0x2190, 0x2191, 0x2192, 0x2193,
	0x00b0, 0x00b1, 0x00b2, 0x00b3, 0x00d7, 0x00b5, 0x00b6, 0x00b7, 0x00f7, 0x2019, 0x201d, 0x00bb, 0x00bc, 0x00bd, 0x00be, 0x00bf,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0x2015, 0x00b9, 0x00ae, 0x00a9, 0x2122, 0x266a, 0x00ac, 0x00a6, 0, 0, 0, 0, 0x215b, 0x215c, 0x215d, 0x215e,
	0x2126, 0x00c6, 0x0110, 0x00aa, 0x0126, 0, 0x0132, 0x013f, 0x0141, 0x00d8, 0x0152, 0x00ba, 0x00de, 0x0166, 0x014a, 0x0149,
	0x0138, 0x00e6, 0x0111, 0x00f0, 0x0127, 0x0131, 0x0133, 0x0140, 0x0142, 0x00f8, 0x0153, 0x00df, 0x00fe, 0x0167, 0x014b, 0x00ad};

/* the accents 0xc1 to 0xcf, as marks that follow their letter in Unicode */
static const uint16_t mark[16] = {0, 0x300, 0x301, 0x302, 0x303, 0x304, 0x306, 0x307, 0x308, 0, 0x30a, 0x327, 0, 0x30b, 0x328, 0x30c};

/* the letters that exist with their accent: letter, mark, character */
static const uint16_t joined[][3] = {
	{'A', 0x300, 0xc0}, {'A', 0x301, 0xc1}, {'A', 0x302, 0xc2}, {'A', 0x303, 0xc3}, {'A', 0x308, 0xc4}, {'A', 0x30a, 0xc5}, {'C', 0x327, 0xc7},
	{'E', 0x300, 0xc8}, {'E', 0x301, 0xc9}, {'E', 0x302, 0xca}, {'E', 0x308, 0xcb}, {'I', 0x300, 0xcc}, {'I', 0x301, 0xcd}, {'I', 0x302, 0xce},
	{'I', 0x308, 0xcf}, {'N', 0x303, 0xd1}, {'O', 0x300, 0xd2}, {'O', 0x301, 0xd3}, {'O', 0x302, 0xd4}, {'O', 0x303, 0xd5}, {'O', 0x308, 0xd6},
	{'U', 0x300, 0xd9}, {'U', 0x301, 0xda}, {'U', 0x302, 0xdb}, {'U', 0x308, 0xdc}, {'Y', 0x301, 0xdd},
	{'a', 0x300, 0xe0}, {'a', 0x301, 0xe1}, {'a', 0x302, 0xe2}, {'a', 0x303, 0xe3}, {'a', 0x308, 0xe4}, {'a', 0x30a, 0xe5}, {'c', 0x327, 0xe7},
	{'e', 0x300, 0xe8}, {'e', 0x301, 0xe9}, {'e', 0x302, 0xea}, {'e', 0x308, 0xeb}, {'i', 0x300, 0xec}, {'i', 0x301, 0xed}, {'i', 0x302, 0xee},
	{'i', 0x308, 0xef}, {'n', 0x303, 0xf1}, {'o', 0x300, 0xf2}, {'o', 0x301, 0xf3}, {'o', 0x302, 0xf4}, {'o', 0x303, 0xf5}, {'o', 0x308, 0xf6},
	{'u', 0x300, 0xf9}, {'u', 0x301, 0xfa}, {'u', 0x302, 0xfb}, {'u', 0x308, 0xfc}, {'y', 0x301, 0xfd}, {'y', 0x308, 0xff},
	{'A', 0x304, 0x100}, {'a', 0x304, 0x101}, {'A', 0x306, 0x102}, {'a', 0x306, 0x103}, {'A', 0x328, 0x104}, {'a', 0x328, 0x105},
	{'C', 0x301, 0x106}, {'c', 0x301, 0x107}, {'C', 0x302, 0x108}, {'c', 0x302, 0x109}, {'C', 0x307, 0x10a}, {'c', 0x307, 0x10b},
	{'C', 0x30c, 0x10c}, {'c', 0x30c, 0x10d}, {'D', 0x30c, 0x10e}, {'d', 0x30c, 0x10f}, {'E', 0x304, 0x112}, {'e', 0x304, 0x113},
	{'E', 0x307, 0x116}, {'e', 0x307, 0x117}, {'E', 0x328, 0x118}, {'e', 0x328, 0x119}, {'E', 0x30c, 0x11a}, {'e', 0x30c, 0x11b},
	{'G', 0x302, 0x11c}, {'g', 0x302, 0x11d}, {'G', 0x306, 0x11e}, {'g', 0x306, 0x11f}, {'G', 0x307, 0x120}, {'g', 0x307, 0x121},
	{'G', 0x327, 0x122}, {'g', 0x327, 0x123}, {'H', 0x302, 0x124}, {'h', 0x302, 0x125}, {'I', 0x303, 0x128}, {'i', 0x303, 0x129},
	{'I', 0x304, 0x12a}, {'i', 0x304, 0x12b}, {'I', 0x328, 0x12e}, {'i', 0x328, 0x12f}, {'I', 0x307, 0x130}, {'J', 0x302, 0x134},
	{'j', 0x302, 0x135}, {'K', 0x327, 0x136}, {'k', 0x327, 0x137}, {'L', 0x301, 0x139}, {'l', 0x301, 0x13a}, {'L', 0x327, 0x13b},
	{'l', 0x327, 0x13c}, {'L', 0x30c, 0x13d}, {'l', 0x30c, 0x13e}, {'N', 0x301, 0x143}, {'n', 0x301, 0x144}, {'N', 0x327, 0x145},
	{'n', 0x327, 0x146}, {'N', 0x30c, 0x147}, {'n', 0x30c, 0x148}, {'O', 0x304, 0x14c}, {'o', 0x304, 0x14d}, {'O', 0x30b, 0x150},
	{'o', 0x30b, 0x151}, {'R', 0x301, 0x154}, {'r', 0x301, 0x155}, {'R', 0x327, 0x156}, {'r', 0x327, 0x157}, {'R', 0x30c, 0x158},
	{'r', 0x30c, 0x159}, {'S', 0x301, 0x15a}, {'s', 0x301, 0x15b}, {'S', 0x302, 0x15c}, {'s', 0x302, 0x15d}, {'S', 0x327, 0x15e},
	{'s', 0x327, 0x15f}, {'S', 0x30c, 0x160}, {'s', 0x30c, 0x161}, {'T', 0x327, 0x162}, {'t', 0x327, 0x163}, {'T', 0x30c, 0x164},
	{'t', 0x30c, 0x165}, {'U', 0x303, 0x168}, {'u', 0x303, 0x169}, {'U', 0x304, 0x16a}, {'u', 0x304, 0x16b}, {'U', 0x306, 0x16c},
	{'u', 0x306, 0x16d}, {'U', 0x30a, 0x16e}, {'u', 0x30a, 0x16f}, {'U', 0x30b, 0x170}, {'u', 0x30b, 0x171}, {'U', 0x328, 0x172},
	{'u', 0x328, 0x173}, {'W', 0x302, 0x174}, {'w', 0x302, 0x175}, {'Y', 0x302, 0x176}, {'y', 0x302, 0x177}, {'Y', 0x308, 0x178},
	{'Z', 0x301, 0x179}, {'z', 0x301, 0x17a}, {'Z', 0x307, 0x17b}, {'z', 0x307, 0x17c}, {'Z', 0x30c, 0x17d}, {'z', 0x30c, 0x17e}};

/* ISO 8859-5 to 8859-8, that the header names 01 to 04 */
static uint32_t other_alphabet(int table, unsigned c)
{
	if (c < 0xa1)
		return c == 0xa0 ? 0xa0 : 0;
	switch (table)
	{
	case 1: /* Cyrillic */
		return c == 0xad ? 0xad : c == 0xf0 ? 0x2116 : c == 0xfd ? 0xa7 : 0x400 + c - 0xa0;
	case 2: /* Arabic */
		return c == 0xa4 ? 0xa4 : c == 0xad ? 0xad : c == 0xac || c == 0xbb || c == 0xbf || (c >= 0xc1 && c <= 0xda) || (c >= 0xe0 && c <= 0xf2) ? 0x600 + c - 0xa0 : 0;
	case 3: /* Greek */
		if (c == 0xa1 || c == 0xa2)
			return 0x2018 + c - 0xa1;
		if (c == 0xa4)
			return 0x20ac;
		if (c == 0xa5)
			return 0x20af;
		if (c == 0xaa)
			return 0x37a;
		if (c == 0xaf)
			return 0x2015;
		if (c == 0xae || c == 0xd2 || c == 0xff)
			return 0;
		return c == 0xa3 || (c >= 0xa6 && c <= 0xad) || (c >= 0xb0 && c <= 0xb3) || c == 0xb7 || c == 0xbb || c == 0xbd ? c : 0x370 + c - 0xa0;
	default: /* Hebrew */
		if (c >= 0xe0 && c <= 0xfa)
			return 0x5d0 + c - 0xe0;
		return c == 0xaa ? 0xd7 : c == 0xba ? 0xf7 : c == 0xdf ? 0x2017 : c == 0xfd ? 0x200e : c == 0xfe ? 0x200f : c < 0xbf ? c : 0;
	}
}

static int digits(const unsigned char *p, int n)
{
	int v = 0;
	while (n--)
	{
		if (*p < '0' || *p > '9')
			return -1;
		v = v * 10 + *p++ - '0';
	}
	return v;
}

static int64_t time_of(const unsigned char *p, int fps)
{
	return (((int64_t)p[0] * 60 + p[1]) * 60 + p[2]) * 1000 + (p[3] * 1000 + fps / 2) / fps;
}

typedef struct
{
	int italic, underline, colour;
	int open_italic, open_underline, open_colour, open;
} EbuLook;

static void look_close(Subs *s, EbuLook *l)
{
	if (l->open)
		style_close(s, 0, l->open_italic, l->open_underline, l->open_colour);
	l->open = 0;
}

static void look_open(Subs *s, EbuLook *l)
{
	if (l->open && l->open_italic == l->italic && l->open_underline == l->underline && l->open_colour == l->colour)
		return;
	look_close(s, l);
	l->open_italic = l->italic;
	l->open_underline = l->underline;
	l->open_colour = l->colour;
	l->open = l->italic || l->underline || l->colour >= 0;
	style_open(s, 0, l->italic, l->underline, l->colour);
}

static void put(Subs *s, EbuLook *l, uint32_t c, int *spaces, int *start)
{
	char b[2];
	if (c == ' ')
	{
		*spaces = !*start;
		return;
	}
	if (*spaces)
		text_str(&s->text, " ");
	*spaces = *start = 0;
	look_open(s, l);
	b[0] = (char)c;
	if (c < 0x80)
		text_escaped(&s->text, b, 1);
	else
		text_char(&s->text, c);
}

int read_ebu(Subs *s, const unsigned char *data, size_t size)
{
	static const uint32_t colours[8] = {0x000000, 0xff0000, 0x00ff00, 0xffff00, 0x0000ff, 0xff00ff, 0x00ffff, 0xffffff};
	const int fps = digits(data + 6, 2), table = digits(data + 12, 2), teletext = data[11] == '1' || data[11] == '2';
	int rows = digits(data + 253, 2), open = 0, sn = -1, spaces = 0, start = 1;
	int64_t zero = 0;
	size_t at, k;
	EbuLook l;
	Cue *c = NULL;
	if (fps < 1)
	{
		snprintf(s->message, sizeof(s->message), "The header of this file gives no frame rate");
		return SUBS_ERR_DATA;
	}
	if (table < 0 || table > 4)
	{
		snprintf(s->message, sizeof(s->message), "The characters of this file are of a table that is not known");
		return SUBS_ERR_DATA;
	}
	if (rows < 1 || teletext)
		rows = 23;
	/* the programme often starts at 10:00:00:00, and the header says so */
	if (digits(data + 256, 8) > 0)
	{
		unsigned char p[4];
		for (k = 0; k < 4; k++)
			p[k] = (unsigned char)digits(data + 256 + k * 2, 2);
		zero = time_of(p, fps);
		for (at = 1024; size - at >= 128; at += 128)
			if (data[at + 3] != 0xfe && !data[at + 15] && time_of(data + at + 5, fps) < zero)
				zero = 0;
	}
	memset(&l, 0, sizeof(l));
	l.colour = -1;
	for (at = 1024; size - at >= 128 && !s->failed && !s->text.failed; at += 128)
	{
		const unsigned char *b = data + at;
		const int number = b[1] | b[2] << 8;
		/* user data, comments */
		if (b[3] == 0xfe || b[15])
			continue;
		if (!open || number != sn)
		{
			if (open)
			{
				look_close(s, &l);
				cue_end(s);
			}
			c = cue_begin(s, time_of(b + 5, fps) - zero, time_of(b + 9, fps) - zero);
			c->align = b[14] == 1 ? ALIGN_LEFT : b[14] == 3 ? ALIGN_RIGHT : ALIGN_CENTRE;
			if (b[14] == 1 || b[14] == 3)
				c->position = b[14] == 1 ? 10 : 90;
			memset(&l, 0, sizeof(l));
			l.colour = -1;
			open = 1;
			sn = number;
			spaces = 0;
			start = 1;
		}
		for (k = 16; k < 128 && b[k] != 0x8f; k++)
		{
			const unsigned v = b[k];
			if (v < 0x08)
			{
				/* a teletext colour takes the place of a space */
				l.colour = subs_colour(s, colours[v]);
				put(s, &l, ' ', &spaces, &start);
			}
			else if (v < 0x20)
				put(s, &l, ' ', &spaces, &start);
			else if (v == 0x80 || v == 0x81)
				l.italic = v == 0x80;
			else if (v == 0x82 || v == 0x83)
				l.underline = v == 0x82;
			else if (v == 0x8a)
			{
				look_close(s, &l);
				text_str(&s->text, "\n");
				start = 1;
				spaces = 0;
				/* each teletext line starts anew */
				if (teletext)
					l.colour = -1;
			}
			else if (v >= 0x80 && v < 0xa0)
				;
			else if (v < 0x80)
				put(s, &l, v == 0x24 && !table ? 0xa4 : v, &spaces, &start);
			else if (table)
			{
				const uint32_t u = other_alphabet(table, v);
				if (u)
					put(s, &l, u, &spaces, &start);
			}
			else if (v >= 0xc0 && v < 0xd0)
			{
				const unsigned letter = k + 1 < 128 ? b[k + 1] : 0;
				size_t i;
				if (letter < 0x20 || letter >= 0x80 || !mark[v - 0xc0])
					continue;
				k++;
				for (i = 0; i < sizeof(joined) / sizeof(*joined); i++)
					if (joined[i][0] == letter && joined[i][1] == mark[v - 0xc0])
						break;
				if (i < sizeof(joined) / sizeof(*joined))
					put(s, &l, joined[i][2], &spaces, &start);
				else
				{
					put(s, &l, letter, &spaces, &start);
					if (letter != ' ')
						text_char(&s->text, mark[v - 0xc0]);
				}
			}
			else if (latin[v - 0xa0])
				put(s, &l, latin[v - 0xa0], &spaces, &start);
		}
		/* where: the row of the first line. The usual place, at the bottom, is
		 * left to the browser */
		if (c && b[13] && b[13] <= rows)
		{
			const float row = (float)b[13] / (float)rows;
			if (row < 0.34f)
			{
				c->line = 5 + (float)(b[13] - 1) * 90 / (float)rows;
				c->line_edge = 0;
			}
			else if (row < 0.6f)
			{
				c->line = 50;
				c->line_edge = 1;
			}
		}
		if (b[3] == 0xff)
		{
			look_close(s, &l);
			cue_end(s);
			open = 0;
		}
	}
	if (open)
	{
		look_close(s, &l);
		cue_end(s);
	}
	return SUBS_OK;
}
