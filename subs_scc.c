/*
 *  Scenarist SCC (.scc): the closed captions of American television, CEA-608,
 *  as the bytes of line 21 written in hexadecimal. The first channel (CC1) is
 *  read: pop-on, roll-up and paint-on captions.
 *
 *  This file is part of the Bevara filters, LGPL-2.1-or-later.
 */
#include "subs.h"

#include <stdlib.h>
#include <string.h>

#define ROWS 15
#define COLUMNS 32

typedef struct
{
	uint16_t c;            /* 0: nothing there */
	uint8_t colour, italic, underline;
} Cell;

/* What is painted or rolled up on screen appears letter by letter: a cue is cut
 * when a line is done, not at each letter. */
typedef struct { Cell at[ROWS][COLUMNS]; } Page;

typedef struct
{
	Page page[2];
	int shown;             /* which one is on screen */
	int row, column;
	int mode;              /* 0 nothing yet, 1 pop-on, 2 paint-on, 3 roll-up, 4 text */
	int roll;              /* how many rows roll up */
	uint8_t colour, italic, underline;
	int64_t since;         /* when what is on screen came, in frames */
	int other;             /* the last code was for the second channel */
	Subs *s;
} Screen;

static const uint32_t colours[7] = {0xffffff, 0x00ff00, 0x0000ff, 0x00ffff, 0xff0000, 0xffff00, 0xff00ff};

static const uint16_t special[16] = {0xae, 0xb0, 0xbd, 0xbf, 0x2122, 0xa2, 0xa3, 0x266a, 0xe0, 0x20, 0xe8, 0xe2, 0xea, 0xee, 0xf4, 0xfb};
static const uint16_t extended[2][32] = {
	{0xc1, 0xc9, 0xd3, 0xda, 0xdc, 0xfc, 0x2018, 0xa1, 0x2a, 0x2019, 0x2014, 0xa9, 0x2120, 0x2022, 0x201c, 0x201d,
	 0xc0, 0xc2, 0xc7, 0xc8, 0xca, 0xcb, 0xeb, 0xce, 0xcf, 0xef, 0xd4, 0xd9, 0xf9, 0xdb, 0xab, 0xbb},
	{0xc3, 0xe3, 0xcd, 0xcc, 0xec, 0xd2, 0xf2, 0xd5, 0xf5, 0x7b, 0x7d, 0x5c, 0x5e, 0x5f, 0x7c, 0x7e,
	 0xc4, 0xe4, 0xd6, 0xf6, 0xdf, 0xa5, 0xa4, 0x2502, 0xc5, 0xe5, 0xd8, 0xf8, 0x250c, 0x2510, 0x2514, 0x2518}};

static uint16_t basic(unsigned c)
{
	switch (c)
	{
	case 0x2a: return 0xe1;
	case 0x5c: return 0xe9;
	case 0x5e: return 0xed;
	case 0x5f: return 0xf3;
	case 0x60: return 0xfa;
	case 0x7b: return 0xe7;
	case 0x7c: return 0xf7;
	case 0x7d: return 0xd1;
	case 0x7e: return 0xf1;
	case 0x7f: return 0x2588;
	default: return (uint16_t)c;
	}
}

/* the first and last columns that hold something other than spaces */
static int extent(const Page *p, int row, int *from, int *to)
{
	int i;
	*from = -1;
	for (i = 0; i < COLUMNS; i++)
		if (p->at[row][i].c && p->at[row][i].c != ' ')
		{
			if (*from < 0)
				*from = i;
			*to = i;
		}
	return *from >= 0;
}

static int64_t ms_of(int64_t frames) { return (frames * 1001 + 15) / 30; }

/* what is on screen goes: it becomes cues, one for each group of rows */
static void taken(Screen *z, int64_t now)
{
	const Page *p = &z->page[z->shown];
	int row = 0;
	while (row < ROWS)
	{
		int first, last, from, to, left = COLUMNS, centred = 1, i, k;
		Cue *c;
		if (!extent(p, row, &from, &to))
		{
			row++;
			continue;
		}
		for (first = last = row; last < ROWS && extent(p, last, &from, &to); last++)
		{
			if (from < left)
				left = from;
			if (abs(from + to - (COLUMNS - 1)) > 4)
				centred = 0;
		}
		row = last--;
		c = cue_begin(z->s, ms_of(z->since), ms_of(now));
		if (last >= 8)
		{
			c->line = 10 + (float)(last + 1) * 80 / ROWS;
			c->line_edge = 2;
		}
		else
			c->line = 10 + (float)first * 80 / ROWS;
		if (!centred)
		{
			c->align = ALIGN_LEFT;
			c->position = 10 + (float)left * 80 / COLUMNS;
		}
		for (i = first; i <= last; i++)
		{
			const Cell *on = NULL;
			int colour = -1;
			extent(p, i, &from, &to);
			if (i > first)
				text_str(&z->s->text, "\n");
			for (k = from; k <= to; k++)
			{
				const Cell *q = &p->at[i][k];
				const uint16_t v = q->c ? q->c : ' ';
				if (v != ' ' && (!on || q->colour != on->colour || q->italic != on->italic || q->underline != on->underline))
				{
					if (on)
						style_close(z->s, 0, on->italic, on->underline, colour);
					on = q;
					colour = subs_colour(z->s, colours[q->colour]);
					style_open(z->s, 0, on->italic, on->underline, colour);
				}
				if (v < 0x80)
				{
					const char b = (char)v;
					text_escaped(&z->s->text, &b, 1);
				}
				else
					text_char(&z->s->text, v);
			}
			if (on)
				style_close(z->s, 0, on->italic, on->underline, colour);
		}
		cue_end(z->s);
	}
	z->since = now;
}

static Page *written(Screen *z) { return &z->page[z->mode == 1 ? !z->shown : z->shown]; }

static void put(Screen *z, uint16_t c)
{
	Cell *q;
	if (!z->mode || z->mode == 4)
		return;
	q = &written(z)->at[z->row][z->column];
	q->c = c;
	q->colour = z->colour;
	q->italic = z->italic;
	q->underline = z->underline;
	if (z->column < COLUMNS - 1)
		z->column++;
}

static void attributes(Screen *z, unsigned v)
{
	z->underline = v & 1;
	v = v >> 1 & 7;
	if (v == 7)
		z->italic = 1;
	else
	{
		z->colour = (uint8_t)v;
		z->italic = 0;
	}
}

static void code(Screen *z, unsigned a, unsigned b, int64_t now)
{
	static const int8_t rows[8][2] = {{10, 10}, {0, 1}, {2, 3}, {11, 12}, {13, 14}, {4, 5}, {6, 7}, {8, 9}};
	int i, k;
	z->other = (a & 8) != 0;
	if (z->other)
		return;
	if (b >= 0x40)
	{
		/* where the next letters go, and how they look */
		const int row = rows[a & 7][b >> 5 & 1];
		if (z->mode == 3 && row != z->row)
		{
			/* the rows that roll move with their base */
			Page *p = &z->page[z->shown], old = *p;
			taken(z, now);
			memset(p, 0, sizeof(*p));
			for (i = 0; i < z->roll; i++)
				if (row - i >= 0 && z->row - i >= 0)
					memcpy(p->at[row - i], old.at[z->row - i], sizeof(old.at[0]));
		}
		else if (z->mode == 2)
			taken(z, now);
		z->row = row;
		z->column = 0;
		b &= 0x1f;
		if (b >= 0x10)
		{
			z->column = (int)(b >> 1 & 7) * 4;
			z->colour = z->italic = 0;
			z->underline = b & 1;
		}
		else
		{
			z->italic = 0;
			z->colour = 0;
			attributes(z, b);
		}
		return;
	}
	if (a == 0x11 && b >= 0x20 && b < 0x30)
	{
		/* a change of look inside a row takes the place of a space */
		put(z, ' ');
		attributes(z, b & 15);
	}
	else if (a == 0x11 && b >= 0x30)
		put(z, special[b & 15]);
	else if ((a == 0x12 || a == 0x13) && b >= 0x20)
	{
		/* these come after a plain letter, for the sets that do not have them */
		if (z->column)
			z->column--;
		put(z, extended[a - 0x12][b - 0x20]);
	}
	else if (a == 0x17 && b >= 0x21 && b <= 0x23)
	{
		z->column += (int)(b - 0x20);
		if (z->column >= COLUMNS)
			z->column = COLUMNS - 1;
	}
	else if (a == 0x14 && b >= 0x20 && b < 0x30)
		switch (b)
		{
		case 0x20:
			z->mode = 1;
			break;
		case 0x21:
			if (z->column && z->mode && z->mode < 4)
			{
				z->column--;
				written(z)->at[z->row][z->column].c = 0;
			}
			break;
		case 0x24:
			if (z->mode && z->mode < 4)
				for (k = z->column; k < COLUMNS; k++)
					written(z)->at[z->row][k].c = 0;
			break;
		case 0x25:
		case 0x26:
		case 0x27:
			if (z->mode != 3)
			{
				taken(z, now);
				memset(z->page, 0, sizeof(z->page));
				z->row = ROWS - 1;
				z->column = 0;
			}
			z->mode = 3;
			z->roll = (int)b - 0x23;
			break;
		case 0x29:
			if (z->mode != 2)
				taken(z, now);
			z->mode = 2;
			break;
		case 0x2a:
		case 0x2b:
			z->mode = 4;
			break;
		case 0x2c:
			taken(z, now);
			memset(&z->page[z->shown], 0, sizeof(Page));
			break;
		case 0x2d:
			if (z->mode == 3)
			{
				Page *p = &z->page[z->shown], old = *p;
				taken(z, now);
				memset(p, 0, sizeof(*p));
				for (i = 1; i < z->roll; i++)
					if (z->row - i >= 0)
						memcpy(p->at[z->row - i], old.at[z->row - i + 1], sizeof(old.at[0]));
				z->column = 0;
				z->colour = z->italic = z->underline = 0;
			}
			break;
		case 0x2e:
			memset(&z->page[!z->shown], 0, sizeof(Page));
			break;
		case 0x2f:
			taken(z, now);
			z->shown = !z->shown;
			z->mode = 1;
			break;
		default:
			break;
		}
}

static int hex(const char *p)
{
	int v = 0, i;
	for (i = 0; i < 4; i++)
	{
		const char c = p[i] | 32;
		const int d = p[i] >= '0' && p[i] <= '9' ? p[i] - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
		if (d < 0)
			return -1;
		v = v << 4 | d;
	}
	return v;
}

int read_scc(Subs *s, char *text)
{
	Screen *z = calloc(1, sizeof(*z));
	const char *p;
	int64_t now = 0;
	unsigned before = 0;
	if (!z)
		return SUBS_ERR_MEMORY;
	z->s = s;
	z->row = ROWS - 1;
	for (p = text; *p && !s->failed && !s->text.failed;)
	{
		const char *e = strchr(p, '\n');
		long v[4];
		int k;
		char *q = (char *)p, sign = 0;
		if (!e)
			e = p + strlen(p);
		for (k = 0; k < 4; k++)
		{
			if (*q < '0' || *q > '9')
				break;
			v[k] = strtol(q, &q, 10);
			if (v[k] > 99)
				break;
			if (k < 3)
			{
				if (*q != ':' && *q != ';' && *q != '.' && *q != ',')
					break;
				sign = *q++;
			}
		}
		if (k == 4)
		{
			const int64_t minutes = v[0] * 60 + v[1];
			int64_t at = (minutes * 60 + v[2]) * 30 + v[3];
			/* drop frame: two numbers are skipped each minute, but for the tenth */
			if (sign != ':')
				at -= 2 * (minutes - minutes / 10);
			/* a line that starts before the last one is done waits for it */
			if (at > now)
			{
				now = at;
				before = 0;
			}
			while (q < e)
			{
				int w;
				unsigned a, b;
				while (q < e && (*q == ' ' || *q == '\t'))
					q++;
				if (e - q < 4 || (w = hex(q)) < 0)
					break;
				q += 4;
				a = (unsigned)w >> 8 & 0x7f;
				b = (unsigned)w & 0x7f;
				if (a >= 0x10 && a < 0x20)
				{
					/* codes are sent twice, and count once */
					if (before != (unsigned)w)
					{
						code(z, a, b, now);
						before = (unsigned)w;
					}
					else
						before = 0;
				}
				else
				{
					before = 0;
					if (!z->other && a >= 0x20)
					{
						put(z, basic(a));
						if (b >= 0x20)
							put(z, basic(b));
					}
				}
				now++;
			}
		}
		p = *e ? e + 1 : e;
	}
	/* what is left on screen stays a few seconds */
	taken(z, now + 150);
	free(z);
	return SUBS_OK;
}
