/*
 *  SubRip (.srt) and SubStation Alpha (.ass, .ssa), and the samples of text
 *  tracks: tx3g (3GPP timed text, what QuickTime and MP4 files have) and wvtt.
 *
 *  This file is part of the Bevara filters, LGPL-2.1-or-later.
 */
#include "subs.h"

#include <stdlib.h>
#include <string.h>

/* The tags that are open, innermost last. WebVTT wants them closed in order. */
typedef struct
{
	struct { char what; int colour; } open[32];
	int n;
} Tags;

static void tag_open(Subs *s, Tags *t, char what, int colour)
{
	if (t->n == 32)
		return;
	t->open[t->n].what = what;
	t->open[t->n++].colour = colour;
	style_open(s, what == 'b', what == 'i', what == 'u', what == 'c' ? colour : -1);
}

static void tag_close(Subs *s, Tags *t, char what)
{
	int i, k;
	for (i = t->n - 1; i >= 0 && t->open[i].what != what; i--)
		;
	if (i < 0)
		return;
	for (k = t->n - 1; k >= i; k--)
	{
		const char w = t->open[k].what;
		style_close(s, w == 'b', w == 'i', w == 'u', w == 'c' ? t->open[k].colour : -1);
	}
	for (k = i + 1; k < t->n; k++)
	{
		const char w = t->open[k].what;
		style_open(s, w == 'b', w == 'i', w == 'u', w == 'c' ? t->open[k].colour : -1);
		t->open[k - 1] = t->open[k];
	}
	t->n--;
}

static void tags_end(Subs *s, Tags *t)
{
	while (t->n)
		tag_close(s, t, t->open[t->n - 1].what);
}

/* the nine places of the numeric keypad */
static void place(Cue *c, int an)
{
	if (an < 1 || an > 9)
		return;
	if (an >= 7)
		c->line = 5;
	else if (an >= 4)
	{
		c->line = 50;
		c->line_edge = 1;
	}
	if (an % 3 == 1)
	{
		c->align = ALIGN_LEFT;
		c->position = 5;
	}
	else if (!(an % 3))
	{
		c->align = ALIGN_RIGHT;
		c->position = 95;
	}
}

/* {\i1\b0\an8\c&H00FFFF&...}: s is after the brace; what SubRip files borrow too */
static void overrides(Subs *s, Tags *t, Cue *c, const char *p, const char *end)
{
	while (p < end)
	{
		if (*p++ != '\\')
			continue;
		if ((*p == 'i' || *p == 'b' || *p == 'u') && p + 1 < end && (p[1] == '0' || p[1] == '1' || p[1] == '7'))
		{
			tag_close(s, t, *p);
			if (p[1] != '0')
				tag_open(s, t, *p, 0);
		}
		else if (end - p > 2 && p[0] == 'a' && p[1] == 'n' && c)
			place(c, p[2] - '0');
		else if (end - p > 1 && ((p[0] == 'c' && (p[1] == '&' || p[1] == '\\')) || (end - p > 3 && p[0] == '1' && p[1] == 'c' && p[2] == '&')))
		{
			const char *h = p + (*p == '1') + 1;
			uint32_t v = 0;
			tag_close(s, t, 'c');
			if (end - h > 1 && *h == '&' && (h[1] | 32) == 'h')
			{
				int k;
				for (h += 2; h < end; h++)
				{
					const char x = *h | 32;
					k = *h >= '0' && *h <= '9' ? *h - '0' : x >= 'a' && x <= 'f' ? x - 'a' + 10 : -1;
					if (k < 0)
						break;
					v = v << 4 | (uint32_t)k;
				}
				k = subs_colour(s, (v & 255) << 16 | (v & 0xff00) | (v >> 16 & 255));
				if (k >= 0)
					tag_open(s, t, 'c', k);
			}
		}
		else if (*p == 'r')
			tags_end(s, t);
	}
}

/* 1:02:03,456 with any of . , : before the fraction, hours optional */
static const char *read_time(const char *p, int64_t *ms)
{
	int64_t v[3] = {0};
	int k = 0, digits = 0;
	while (*p == ' ' || *p == '\t')
		p++;
	for (;; p++)
	{
		if (*p >= '0' && *p <= '9')
		{
			v[k] = v[k] < 1000000 ? v[k] * 10 + *p - '0' : v[k];
			digits++;
		}
		else if (*p == ':' && k < 2 && digits)
		{
			k++;
			digits = 0;
		}
		else
			break;
	}
	if (!k || !digits)
		return NULL;
	*ms = (k == 2 ? (v[0] * 60 + v[1]) * 60 + v[2] : v[0] * 60 + v[1]) * 1000;
	if (*p == ',' || *p == '.' || *p == ':')
	{
		int unit = 100;
		for (p++; *p >= '0' && *p <= '9'; p++, unit /= 10)
			*ms += (*p - '0') * unit;
	}
	return p;
}

/* is this line "time --> time"? */
static const char *timing(const char *p, int64_t *start, int64_t *end)
{
	p = read_time(p, start);
	if (!p)
		return NULL;
	while (*p == ' ' || *p == '\t')
		p++;
	if (strncmp(p, "-->", 3))
		return NULL;
	return read_time(p + 3, end);
}

static int only_digits(const char *p, const char *e)
{
	const char *from;
	while (p < e && (*p == ' ' || *p == '\t'))
		p++;
	for (from = p; p < e && *p >= '0' && *p <= '9'; p++)
		;
	if (p == from)
		return 0;
	while (p < e && (*p == ' ' || *p == '\t'))
		p++;
	return p == e;
}

static const char *line_end(const char *p)
{
	const char *e = strchr(p, '\n');
	return e ? e : p + strlen(p);
}

static int is_tag(const char *p, const char *name)
{
	size_t i;
	for (i = 0; name[i]; i++)
		if ((p[i] | 32) != name[i])
			return 0;
	return p[i] == '>' || p[i] == ' ' || p[i] == '/';
}

static void srt_line(Subs *s, Tags *t, Cue *c, const char *p, const char *e)
{
	const char *from = p;
	for (; p < e; p++)
	{
		if (*p == '<')
		{
			const char *close = memchr(p, '>', (size_t)(e - p)), *in = p + 1;
			const int off = *in == '/';
			char what;
			if (!close)
				continue;
			in += off;
			what = is_tag(in, "i") || is_tag(in, "em") ? 'i' : is_tag(in, "b") || is_tag(in, "strong") ? 'b' : is_tag(in, "u") ? 'u' : is_tag(in, "font") ? 'c' : is_tag(in, "s") ? '-' : 0;
			if (!what)
				continue;
			text_escaped(&s->text, from, (size_t)(p - from));
			if (what != '-')
			{
				if (off)
					tag_close(s, t, what);
				else if (what != 'c')
					tag_open(s, t, what, 0);
				else
				{
					const char *a = in;
					int64_t rgb = -1;
					while (a < close && strncmp(a, "color", 5))
						a++;
					if (a < close)
						a = memchr(a, '=', (size_t)(close - a));
					if (a && a < close)
					{
						const char *q = ++a;
						if (q < close && (*q == '"' || *q == '\''))
							for (q++; q < close && *q != *a; q++)
								;
						else
							while (q < close && *q != ' ')
								q++;
						rgb = parse_colour(a, (size_t)(q - a) + (q < close && (*q == '"' || *q == '\'')));
					}
					/* one is opened in any case, for its end to have a start */
					tag_open(s, t, 'c', rgb < 0 ? -1 : subs_colour(s, (uint32_t)rgb));
				}
			}
			p = close;
			from = p + 1;
		}
		else if (*p == '{' && p + 1 < e && p[1] == '\\')
		{
			const char *close = memchr(p, '}', (size_t)(e - p));
			if (!close)
				continue;
			text_escaped(&s->text, from, (size_t)(p - from));
			overrides(s, t, c, p + 1, close);
			p = close;
			from = p + 1;
		}
	}
	text_escaped(&s->text, from, (size_t)(e - from));
}

int read_srt(Subs *s, char *text)
{
	const char *p = text;
	while (*p && !s->failed && !s->text.failed)
	{
		int64_t start, end;
		const char *e = line_end(p);
		if (timing(p, &start, &end))
		{
			Cue *c = cue_begin(s, start, end);
			Tags tags;
			tags.n = 0;
			for (p = *e ? e + 1 : e; *p; p = *e ? e + 1 : e)
			{
				int64_t a, b;
				e = line_end(p);
				if (timing(p, &a, &b))
					break;
				/* the number of the next cue */
				if (only_digits(p, e) && *e && timing(e + 1, &a, &b))
					break;
				if (p == e)
					continue;
				srt_line(s, &tags, c, p, e);
				text_str(&s->text, "\n");
			}
			tags_end(s, &tags);
			cue_end(s);
			continue;
		}
		p = *e ? e + 1 : e;
	}
	return SUBS_OK;
}

/* ---- SubStation Alpha ---- */

typedef struct
{
	char name[64];
	int an, bold, italic, underline;
	uint32_t rgb;
} AssStyle;

/* the n-th field of a line, whose last one keeps its commas */
static const char *field(const char *p, const char *e, int n, int last, size_t *length)
{
	const char *q;
	while (n--)
	{
		p = p < e ? memchr(p, ',', (size_t)(e - p)) : NULL;
		if (!p)
			return NULL;
		p++;
	}
	q = last ? e : memchr(p, ',', (size_t)(e - p));
	if (!q)
		q = e;
	while (p < q && *p == ' ')
		p++;
	while (!last && q > p && q[-1] == ' ')
		q--;
	*length = (size_t)(q - p);
	return p;
}

static int column(const char *p, const char *e, const char *name)
{
	int i;
	for (i = 0; i < 64; i++)
	{
		size_t n;
		const char *f = field(p, e, i, 0, &n);
		if (!f)
			return -1;
		if (n == strlen(name) && !strncmp(f, name, n))
			return i;
	}
	return -1;
}

static long number(const char *p, const char *e, int col, long none)
{
	size_t n;
	const char *f = col < 0 ? NULL : field(p, e, col, 0, &n);
	char b[24];
	if (!f || !n || n >= sizeof(b))
		return none;
	memcpy(b, f, n);
	b[n] = 0;
	if (b[0] == '&')
		return (long)strtoul(b + 2, NULL, 16);
	return strtol(b, NULL, 10);
}

int read_ass(Subs *s, char *text)
{
	const char *p = text, *e;
	const char *form = NULL, *form_end = NULL;
	AssStyle *style = NULL;
	size_t styles = 0, room = 0;
	int part = 0, old = 0;
	for (; *p && !s->failed && !s->text.failed; p = *e ? e + 1 : e)
	{
		e = line_end(p);
		if (*p == '[')
		{
			old = !strncmp(p, "[V4 Styles]", 11);
			part = !strncmp(p, "[V4", 3) ? 1 : !strncmp(p, "[Events]", 8) ? 2 : 0;
			form = NULL;
		}
		else if (!strncmp(p, "Format:", 7))
		{
			form = p + 7;
			form_end = e;
		}
		else if (part == 1 && !strncmp(p, "Style:", 6) && form)
		{
			size_t n = 0;
			const char *f = field(p + 6, e, column(form, form_end, "Name"), 0, &n);
			AssStyle *a;
			long v;
			if (!f || n >= sizeof(a->name))
				continue;
			if (styles == room)
			{
				a = realloc(style, (room = room ? room * 2 : 16) * sizeof(*a));
				if (!a)
				{
					s->failed = 1;
					break;
				}
				style = a;
			}
			a = &style[styles++];
			memset(a, 0, sizeof(*a));
			memcpy(a->name, f, n);
			v = number(p + 6, e, column(form, form_end, "PrimaryColour"), 0xffffff);
			a->rgb = (uint32_t)((v & 255) << 16 | (v & 0xff00) | (v >> 16 & 255));
			a->bold = number(p + 6, e, column(form, form_end, "Bold"), 0) != 0;
			a->italic = number(p + 6, e, column(form, form_end, "Italic"), 0) != 0;
			a->underline = number(p + 6, e, column(form, form_end, "Underline"), 0) != 0;
			v = number(p + 6, e, column(form, form_end, "Alignment"), 2);
			/* the first version counts 1 to 3, plus 4 at the top and 8 in the middle */
			a->an = (int)(!old ? v : (v & 3) + (v & 4 ? 6 : v & 8 ? 3 : 0));
		}
		else if (part == 2 && !strncmp(p, "Dialogue:", 9) && form)
		{
			const int c_text = column(form, form_end, "Text");
			size_t n = 0, k;
			const char *f, *q, *from;
			int64_t start, end;
			const AssStyle *a = NULL;
			Tags tags;
			Cue *c;
			int drawing = 0;
			p += 9;
			f = field(p, e, column(form, form_end, "Start"), 0, &n);
			if (!f || !read_time(f, &start))
				continue;
			f = field(p, e, column(form, form_end, "End"), 0, &n);
			if (!f || !read_time(f, &end) || c_text < 0)
				continue;
			f = field(p, e, column(form, form_end, "Style"), 0, &n);
			if (f && n && *f == '*')
				f++, n--;
			for (k = 0; f && k < styles; k++)
				if (strlen(style[k].name) == n && !strncmp(style[k].name, f, n))
					a = &style[k];
			f = field(p, e, c_text, 1, &n);
			if (!f)
				continue;
			c = cue_begin(s, start, end);
			tags.n = 0;
			if (a)
			{
				const int rgb = subs_colour(s, a->rgb);
				place(c, a->an);
				if (rgb >= 0)
					tag_open(s, &tags, 'c', rgb);
				if (a->bold)
					tag_open(s, &tags, 'b', 0);
				if (a->italic)
					tag_open(s, &tags, 'i', 0);
				if (a->underline)
					tag_open(s, &tags, 'u', 0);
			}
			for (q = from = f; q < f + n; q++)
			{
				if (*q == '{')
				{
					const char *close = memchr(q, '}', (size_t)(f + n - q));
					if (!close)
						continue;
					if (!drawing)
						text_escaped(&s->text, from, (size_t)(q - from));
					overrides(s, &tags, c, q + 1, close);
					/* what follows "\p1" is a drawing, not a text */
					for (from = q; from + 2 < close; from++)
						if (from[0] == '\\' && from[1] == 'p' && from[2] >= '0' && from[2] <= '9')
							drawing = from[2] != '0';
					q = close;
					from = q + 1;
				}
				else if (!drawing && *q == '\\' && q + 1 < f + n && (q[1] == 'N' || q[1] == 'n' || q[1] == 'h'))
				{
					text_escaped(&s->text, from, (size_t)(q - from));
					text_str(&s->text, q[1] == 'N' ? "\n" : q[1] == 'n' ? " " : "\302\240");
					q++;
					from = q + 1;
				}
			}
			if (!drawing)
				text_escaped(&s->text, from, (size_t)(f + n - from));
			tags_end(s, &tags);
			cue_end(s);
		}
	}
	free(style);
	return SUBS_OK;
}

/* ---- samples of tracks ---- */

static unsigned rd16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static uint32_t rd32(const unsigned char *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

int subs_plain(Subs *s, const unsigned char *data, size_t size, int64_t start, int64_t end)
{
	Text t = {0};
	Tags tags;
	const char *p, *e;
	Cue *c;
	if (text_from_file(&t, data, size))
	{
		text_free(&t);
		return SUBS_ERR_MEMORY;
	}
	c = cue_begin(s, start, end);
	tags.n = 0;
	for (p = t.s; *p; p = *e ? e + 1 : e)
	{
		e = line_end(p);
		srt_line(s, &tags, c, p, e);
		text_str(&s->text, "\n");
	}
	tags_end(s, &tags);
	cue_end(s);
	text_free(&t);
	return s->failed || s->text.failed ? SUBS_ERR_MEMORY : SUBS_OK;
}

int subs_tx3g(Subs *s, const unsigned char *data, size_t size, int64_t start, int64_t end)
{
	const unsigned char *styl = NULL, *t;
	unsigned length, styles = 0, i;
	size_t at, k;
	Text u = {0};
	const char *p;
	int now = -1;
	if (size < 2)
		return SUBS_OK;
	length = rd16(data);
	if (length > size - 2)
		length = (unsigned)(size - 2);
	t = data + 2;
	for (at = 2 + (size_t)length; size - at >= 8;)
	{
		const uint32_t n = rd32(data + at);
		if (n < 8 || n > size - at)
			break;
		if (!memcmp(data + at + 4, "styl", 4) && n >= 10)
		{
			styl = data + at + 10;
			styles = rd16(data + at + 8);
			if (styles > (n - 10) / 12)
				styles = (n - 10) / 12;
		}
		at += n;
	}
	if (text_from_file(&u, t, length))
	{
		text_free(&u);
		return SUBS_ERR_MEMORY;
	}
	cue_begin(s, start, end);
	/* the styles count characters */
	for (p = u.s, k = 0; *p; k++)
	{
		size_t n = 1;
		int want = -1;
		while ((p[n] & 0xc0) == 0x80)
			n++;
		for (i = 0; i < styles; i++)
			if (k >= rd16(styl + i * 12) && k < rd16(styl + i * 12 + 2))
				want = (int)i;
		if (want != now)
		{
			if (now >= 0)
			{
				const unsigned char *a = styl + now * 12;
				style_close(s, a[6] & 1, a[6] & 2, a[6] & 4, subs_colour(s, rd32(a + 8) >> 8));
			}
			now = want;
			if (now >= 0)
			{
				const unsigned char *a = styl + now * 12;
				style_open(s, a[6] & 1, a[6] & 2, a[6] & 4, subs_colour(s, rd32(a + 8) >> 8));
			}
		}
		text_escaped(&s->text, p, n);
		p += n;
	}
	if (now >= 0)
	{
		const unsigned char *a = styl + now * 12;
		style_close(s, a[6] & 1, a[6] & 2, a[6] & 4, subs_colour(s, rd32(a + 8) >> 8));
	}
	cue_end(s);
	text_free(&u);
	return s->failed || s->text.failed ? SUBS_ERR_MEMORY : SUBS_OK;
}

/* the settings of a cue, as they are written after its times */
static void settings(Cue *c, const char *p, size_t n)
{
	const char *e = p + n;
	while (p < e)
	{
		const char *q = p, *v;
		while (q < e && *q != ' ')
			q++;
		v = memchr(p, ':', (size_t)(q - p));
		if (v)
		{
			char b[16];
			const size_t k = (size_t)(q - v - 1) < sizeof(b) - 1 ? (size_t)(q - v - 1) : sizeof(b) - 1;
			memcpy(b, v + 1, k);
			b[k] = 0;
			if (!strncmp(p, "line:", 5) && strchr(b, '%'))
				c->line = (float)atof(b);
			else if (!strncmp(p, "position:", 9))
				c->position = (float)atof(b);
			else if (!strncmp(p, "size:", 5))
				c->size = (float)atof(b);
			else if (!strncmp(p, "align:", 6))
				c->align = !strcmp(b, "start") ? ALIGN_START : !strcmp(b, "end") ? ALIGN_END : !strcmp(b, "left") ? ALIGN_LEFT : !strcmp(b, "right") ? ALIGN_RIGHT : ALIGN_CENTRE;
			else if (!strncmp(p, "vertical:", 9))
				c->vertical = !strcmp(b, "rl") ? 1 : !strcmp(b, "lr") ? 2 : 0;
		}
		p = q + 1;
	}
}

int subs_wvtt(Subs *s, const unsigned char *data, size_t size, int64_t start, int64_t end)
{
	size_t at = 0;
	if (size < 8 || (memcmp(data + 4, "vttc", 4) && memcmp(data + 4, "vtte", 4) && memcmp(data + 4, "vtta", 4)))
	{
		/* the text of a cue, without its boxes */
		if (!size)
			return SUBS_OK;
		cue_begin(s, start, end);
		text_add(&s->text, (const char *)data, strnlen((const char *)data, size));
		cue_end(s);
		return s->failed || s->text.failed ? SUBS_ERR_MEMORY : SUBS_OK;
	}
	while (size - at >= 8)
	{
		const uint32_t n = rd32(data + at);
		if (n < 8 || n > size - at)
			break;
		if (!memcmp(data + at + 4, "vttc", 4))
		{
			size_t in = at + 8;
			Cue *c = cue_begin(s, start, end);
			while (at + n - in >= 8)
			{
				const uint32_t k = rd32(data + in);
				const char *what = (const char *)data + in + 4;
				if (k < 8 || k > at + n - in)
					break;
				if (!memcmp(what, "payl", 4))
					text_add(&s->text, what + 4, strnlen(what + 4, k - 8));
				else if (!memcmp(what, "sttg", 4))
					settings(c, what + 4, strnlen(what + 4, k - 8));
				in += k;
			}
			cue_end(s);
		}
		at += n;
	}
	return s->failed || s->text.failed ? SUBS_ERR_MEMORY : SUBS_OK;
}
