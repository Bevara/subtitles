/*
 *  Text, cues and the WebVTT file.
 *
 *  This file is part of the Bevara filters, LGPL-2.1-or-later.
 */
#include "subs.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* more than any subtitles: a small file can ask for an enormous one */
#define MOST_TEXT ((size_t)64 << 20)

void text_add(Text *t, const char *s, size_t n)
{
	if (t->failed)
		return;
	if (n > MOST_TEXT || t->n > MOST_TEXT - n)
	{
		t->failed = 1;
		return;
	}
	if (n >= t->room - t->n)
	{
		size_t room = t->room ? t->room : 256;
		char *to;
		while (room - t->n <= n)
			room *= 2;
		to = realloc(t->s, room);
		if (!to)
		{
			t->failed = 1;
			return;
		}
		t->s = to;
		t->room = room;
	}
	memcpy(t->s + t->n, s, n);
	t->n += n;
	t->s[t->n] = 0;
}

void text_str(Text *t, const char *s) { text_add(t, s, strlen(s)); }

void text_char(Text *t, uint32_t c)
{
	char b[4];
	if (c < 0x80)
	{
		b[0] = (char)c;
		text_add(t, b, 1);
	}
	else if (c < 0x800)
	{
		b[0] = (char)(0xc0 | c >> 6);
		b[1] = (char)(0x80 | (c & 63));
		text_add(t, b, 2);
	}
	else if (c < 0x10000)
	{
		if (c >= 0xd800 && c < 0xe000)
			c = 0xfffd;
		b[0] = (char)(0xe0 | c >> 12);
		b[1] = (char)(0x80 | (c >> 6 & 63));
		b[2] = (char)(0x80 | (c & 63));
		text_add(t, b, 3);
	}
	else if (c < 0x110000)
	{
		b[0] = (char)(0xf0 | c >> 18);
		b[1] = (char)(0x80 | (c >> 12 & 63));
		b[2] = (char)(0x80 | (c >> 6 & 63));
		b[3] = (char)(0x80 | (c & 63));
		text_add(t, b, 4);
	}
}

void text_escaped(Text *t, const char *s, size_t n)
{
	size_t i, from = 0;
	for (i = 0; i < n; i++)
	{
		const char *e = s[i] == '&' ? "&amp;" : s[i] == '<' ? "&lt;" : s[i] == '>' ? "&gt;" : NULL;
		if (!e)
			continue;
		text_add(t, s + from, i - from);
		text_str(t, e);
		from = i + 1;
	}
	text_add(t, s + from, n - from);
}

void text_print(Text *t, const char *format, ...)
{
	char b[256];
	va_list a;
	va_start(a, format);
	vsnprintf(b, sizeof(b), format, a);
	va_end(a);
	text_str(t, b);
}

void text_free(Text *t)
{
	free(t->s);
	memset(t, 0, sizeof(*t));
}

static int is_utf8(const unsigned char *p, size_t n)
{
	size_t i = 0;
	while (i < n)
	{
		const unsigned c = p[i];
		const size_t k = c < 0x80 ? 0 : c >= 0xc2 && c < 0xe0 ? 1 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : 9;
		size_t j;
		if (k == 9 || k >= n - i)
			return 0;
		for (j = 1; j <= k; j++)
			if ((p[i + j] & 0xc0) != 0x80)
				return 0;
		i += k + 1;
	}
	return 1;
}

/* 0x80 to 0x9f of Windows-1252; the rest is as in Unicode */
static const uint16_t win1252[32] = {
	0x20ac, 0xfffd, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0xfffd, 0x017d, 0xfffd,
	0xfffd, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0xfffd, 0x017e, 0x0178};

static void put_file_char(Text *t, uint32_t c, int *cr)
{
	if (c == '\n' && *cr)
	{
		*cr = 0;
		return;
	}
	*cr = c == '\r';
	if (c)
		text_char(t, c == '\r' ? '\n' : c);
}

int text_from_file(Text *t, const unsigned char *p, size_t n)
{
	size_t i;
	int cr = 0;
	text_add(t, "", 0);
	if (n >= 2 && ((p[0] == 0xff && p[1] == 0xfe) || (p[0] == 0xfe && p[1] == 0xff)))
	{
		const int big = p[0] == 0xfe;
		for (i = 2; i + 1 < n && !t->failed; i += 2)
		{
			uint32_t c = big ? p[i] << 8 | p[i + 1] : p[i + 1] << 8 | p[i];
			if (c >= 0xd800 && c < 0xdc00 && i + 3 < n)
			{
				const uint32_t d = big ? p[i + 2] << 8 | p[i + 3] : p[i + 3] << 8 | p[i + 2];
				if (d >= 0xdc00 && d < 0xe000)
				{
					c = 0x10000 + ((c - 0xd800) << 10) + (d - 0xdc00);
					i += 2;
				}
			}
			put_file_char(t, c, &cr);
		}
	}
	else if (is_utf8(p, n))
	{
		size_t from;
		i = n >= 3 && p[0] == 0xef && p[1] == 0xbb && p[2] == 0xbf ? 3 : 0;
		for (from = i; i < n; i++)
			if (p[i] == '\r' || !p[i])
			{
				text_add(t, (const char *)p + from, i - from);
				if (p[i] == '\r' && !(i + 1 < n && p[i + 1] == '\n'))
					text_add(t, "\n", 1);
				from = i + 1;
			}
		if (n > from)
			text_add(t, (const char *)p + from, n - from);
	}
	else
		for (i = 0; i < n && !t->failed; i++)
			put_file_char(t, p[i] >= 0x80 && p[i] < 0xa0 ? win1252[p[i] - 0x80] : p[i], &cr);
	return t->failed ? SUBS_ERR_MEMORY : SUBS_OK;
}

/* ---- cues ---- */

Cue *cue_begin(Subs *s, int64_t start, int64_t end)
{
	static Cue spare;
	Cue *c = &spare;
	if (s->cues == s->room && !s->failed)
	{
		const size_t room = s->room ? s->room * 2 : 64;
		Cue *to = realloc(s->cue, room * sizeof(*to));
		if (to)
		{
			s->cue = to;
			s->room = room;
		}
		else
			s->failed = 1;
	}
	if (!s->failed)
		c = &s->cue[s->cues++];
	memset(c, 0, sizeof(*c));
	c->start = start < 0 ? 0 : start;
	c->end = end;
	c->text = s->text.n;
	c->line = c->position = c->size = -1;
	return c;
}

/* is there anything to see, tags apart? */
static int shows(const char *s, size_t n)
{
	size_t i;
	int tag = 0;
	for (i = 0; i < n; i++)
	{
		if (s[i] == '<')
			tag = 1;
		else if (s[i] == '>')
			tag = 0;
		else if (!tag && s[i] != ' ' && s[i] != '\n' && s[i] != '\t')
			return 1;
	}
	return 0;
}

void cue_end(Subs *s)
{
	Cue *c;
	size_t from, to, i;
	char *t;
	if (s->failed || s->text.failed || !s->cues)
		return;
	c = &s->cue[s->cues - 1];
	from = c->text;
	to = s->text.n;
	t = s->text.s;
	if (to <= from || c->end <= c->start || !shows(t + from, to - from))
	{
		s->text.n = from;
		s->cues--;
		return;
	}
	/* no empty line inside: it would end the cue */
	while (from < to && (t[to - 1] == '\n' || t[to - 1] == ' '))
		to--;
	{
		size_t w = from;
		int start = 1;
		for (i = from; i < to; i++)
		{
			if (t[i] == '\n' && start)
				continue;
			start = t[i] == '\n';
			t[w++] = t[i];
		}
		to = w;
	}
	s->text.n = to;
	c->length = to - from;
}

int subs_colour(Subs *s, uint32_t rgb)
{
	unsigned i;
	if ((rgb & 0xffffff) == 0xffffff)
		return -1;
	for (i = 0; i < s->colours; i++)
		if (s->colour[i] == rgb)
			return (int)i;
	if (i == MOST_COLOURS)
		return -1;
	s->colour[s->colours++] = rgb;
	return (int)i;
}

void style_open(Subs *s, int bold, int italic, int underline, int colour)
{
	if (colour >= 0)
		text_print(&s->text, "<c.x%06x>", (unsigned)s->colour[colour]);
	if (bold)
		text_str(&s->text, "<b>");
	if (italic)
		text_str(&s->text, "<i>");
	if (underline)
		text_str(&s->text, "<u>");
}

void style_close(Subs *s, int bold, int italic, int underline, int colour)
{
	if (underline)
		text_str(&s->text, "</u>");
	if (italic)
		text_str(&s->text, "</i>");
	if (bold)
		text_str(&s->text, "</b>");
	if (colour >= 0)
		text_str(&s->text, "</c>");
}

int64_t parse_colour(const char *s, size_t n)
{
	static const struct { const char *name; uint32_t rgb; } names[] = {
		{"white", 0xffffff}, {"yellow", 0xffff00}, {"cyan", 0x00ffff}, {"aqua", 0x00ffff}, {"lime", 0x00ff00}, {"green", 0x008000}, {"magenta", 0xff00ff},
		{"fuchsia", 0xff00ff}, {"red", 0xff0000}, {"blue", 0x0000ff}, {"black", 0x000000}, {"silver", 0xc0c0c0}, {"gray", 0x808080}, {"grey", 0x808080},
		{"maroon", 0x800000}, {"purple", 0x800080}, {"olive", 0x808000}, {"navy", 0x000080}, {"teal", 0x008080}, {"orange", 0xffa500},
		{"brown", 0xa52a2a}, {"pink", 0xffc0cb}, {"gold", 0xffd700}, {"violet", 0xee82ee}};
	size_t i;
	while (n && (*s == ' ' || *s == '"' || *s == '\''))
		s++, n--;
	while (n && (s[n - 1] == ' ' || s[n - 1] == '"' || s[n - 1] == '\''))
		n--;
	/* (some SubRip files leave the # out) */
	if (n && (*s == '#' || (n == 6 && strspn(s, "0123456789abcdefABCDEF") >= 6)))
	{
		uint32_t v = 0;
		if (*s == '#')
			s++, n--;
		if (n != 3 && n != 4 && n != 6 && n != 8)
			return -1;
		for (i = 0; i < n; i++)
		{
			const int c = s[i] | 32, d = s[i] >= '0' && s[i] <= '9' ? s[i] - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
			if (d < 0)
				return -1;
			v = v << 4 | (uint32_t)d;
		}
		if (n == 4)
			v >>= 4;
		if (n < 6)
			v = (v >> 8 & 15) * 0x110000 + (v >> 4 & 15) * 0x1100 + (v & 15) * 0x11;
		return n == 8 ? v >> 8 : v;
	}
	if (n > 4 && !strncmp(s, "rgb", 3))
	{
		unsigned v[3] = {0}, k = 0;
		int in = 0;
		for (i = 3; i < n && k < 3; i++)
		{
			if (s[i] >= '0' && s[i] <= '9')
			{
				v[k] = v[k] * 10 + (unsigned)(s[i] - '0');
				if (v[k] > 255)
					v[k] = 255;
				in = 1;
			}
			else if (in)
			{
				k++;
				in = 0;
			}
		}
		return k + in < 3 ? -1 : (int64_t)(v[0] << 16 | v[1] << 8 | v[2]);
	}
	for (i = 0; i < sizeof(names) / sizeof(*names); i++)
		if (strlen(names[i].name) == n)
		{
			size_t k = 0;
			while (k < n && (s[k] | 32) == names[i].name[k])
				k++;
			if (k == n)
				return names[i].rgb;
		}
	return -1;
}

/* ---- the file ---- */

static int by_start(const void *a, const void *b)
{
	const Cue *p = a, *q = b;
	if (p->start != q->start)
		return p->start < q->start ? -1 : 1;
	if (p->text != q->text)
		return p->text < q->text ? -1 : 1;
	return 0;
}

static void put_time(Text *t, int64_t ms)
{
	if (ms > 359999999)
		ms = 359999999;
	text_print(t, "%02d:%02d:%02d.%03d", (int)(ms / 3600000), (int)(ms / 60000 % 60), (int)(ms / 1000 % 60), (int)(ms % 1000));
}

static void put_percent(Text *t, const char *name, float v)
{
	v = v < 0 ? 0 : v > 100 ? 100 : v;
	text_print(t, " %s:%g%%", name, floorf(v * 100 + 0.5f) / 100);
}

int subs_write(Subs *s, Text *out)
{
	static const char *const align[] = {"", " align:start", " align:end", " align:left", " align:right"};
	static const char *const vertical[] = {"", " vertical:rl", " vertical:lr"};
	static const char *const edge[] = {"", ",center", ",end"};
	size_t i, k;
	if (s->failed || s->text.failed)
		return SUBS_ERR_MEMORY;
	if (s->kind && !strcmp(s->kind, "WebVTT"))
	{
		text_add(out, s->text.s, s->text.n);
		return out->failed ? SUBS_ERR_MEMORY : SUBS_OK;
	}
	if (!s->cues)
		return SUBS_ERR_EMPTY;
	qsort(s->cue, s->cues, sizeof(*s->cue), by_start);
	/* a sample of a track may be cut in several: one cue */
	for (i = k = 1; i < s->cues; i++)
	{
		Cue *a = &s->cue[k - 1], *b = &s->cue[i];
		if (a->end == b->start && a->length == b->length && a->line == b->line && a->position == b->position && a->align == b->align && !memcmp(s->text.s + a->text, s->text.s + b->text, a->length))
			a->end = b->end;
		else
			s->cue[k++] = *b;
	}
	s->cues = k;
	text_str(out, "WEBVTT\n");
	if (s->header.n)
		text_add(out, s->header.s, s->header.n);
	if (s->colours)
	{
		text_str(out, "\nSTYLE\n");
		for (i = 0; i < s->colours; i++)
			text_print(out, "::cue(.x%06x) { color: #%06x; }\n", (unsigned)s->colour[i], (unsigned)s->colour[i]);
	}
	for (i = 0; i < s->cues; i++)
	{
		const Cue *c = &s->cue[i];
		text_str(out, "\n");
		put_time(out, c->start);
		text_str(out, " --> ");
		put_time(out, c->end);
		text_str(out, vertical[c->vertical]);
		if (c->line >= 0)
		{
			put_percent(out, "line", c->line);
			text_str(out, edge[c->line_edge]);
		}
		if (c->position >= 0)
			put_percent(out, "position", c->position);
		if (c->size >= 0)
			put_percent(out, "size", c->size);
		text_str(out, align[c->align]);
		text_str(out, "\n");
		text_add(out, s->text.s + c->text, c->length);
		text_str(out, "\n");
	}
	return out->failed ? SUBS_ERR_MEMORY : SUBS_OK;
}

void subs_free(Subs *s)
{
	free(s->cue);
	text_free(&s->text);
	text_free(&s->header);
	memset(s, 0, sizeof(*s));
}

/* ---- which file is it? ---- */

static int starts(const char *s, const char *with)
{
	while (*with)
		if (*s++ != *with++)
			return 0;
	return 1;
}

static int has_arrow(const char *s)
{
	/* a line that starts by a digit and has an arrow, among the first ones */
	int lines = 0;
	while (*s && lines++ < 40)
	{
		const char *e = strchr(s, '\n'), *a = strstr(s, "-->");
		if (!e)
			e = s + strlen(s);
		while (s < e && (*s == ' ' || *s == '\t'))
			s++;
		if (a && a < e && *s >= '0' && *s <= '9')
			return 1;
		s = *e ? e + 1 : e;
	}
	return 0;
}

SubsKind subs_probe(const unsigned char *data, size_t size)
{
	Text t = {0};
	SubsKind kind = SUBS_UNKNOWN;
	const char *s;
	if (size >= 1024 && !memcmp(data + 3, "STL", 3) && data[8] == '.' && data[9] == '0')
		return SUBS_EBU;
	if (text_from_file(&t, data, size > 4096 ? 4096 : size))
	{
		text_free(&t);
		return kind;
	}
	s = t.s;
	while (*s == ' ' || *s == '\n' || *s == '\t')
		s++;
	if (starts(s, "WEBVTT"))
		kind = SUBS_VTT;
	else if (starts(s, "Scenarist_SCC"))
		kind = SUBS_SCC;
	else if (*s == '<')
	{
		const char *r = s;
		/* the first element: past the declaration and the comments */
		while (*r == '<' && (r[1] == '?' || r[1] == '!'))
		{
			const char *e = starts(r, "<!--") ? strstr(r, "-->") : strchr(r, '>');
			if (!e)
				break;
			r = strchr(e, '>') + 1;
			while (*r == ' ' || *r == '\n' || *r == '\t')
				r++;
		}
		if (*r == '<')
		{
			const char *e = r + strcspn(r, " \n\t/>"), *c = memchr(r, ':', (size_t)(e - r));
			const char *name = c ? c + 1 : r + 1;
			if (e - name == 2 && starts(name, "tt"))
				kind = SUBS_TTML;
			else if ((e - name == 10 && starts(name, "DCSubtitle")) || (e - name == 12 && starts(name, "SubtitleReel")))
				kind = SUBS_DCP;
		}
	}
	else if (strstr(s, "[Script Info]") || strstr(s, "[Events]"))
		kind = SUBS_ASS;
	else if (has_arrow(s))
		kind = SUBS_SRT;
	text_free(&t);
	return kind;
}

int subs_document(Subs *s, const unsigned char *data, size_t size, int64_t start, int64_t end)
{
	const size_t first = s->cues;
	size_t i, k;
	int err;
	if (!size)
		return SUBS_OK;
	if (subs_probe(data, size) != SUBS_TTML)
		return SUBS_ERR_DATA;
	err = subs_read(s, data, size);
	for (i = k = first; i < s->cues; i++)
	{
		Cue c = s->cue[i];
		if (c.start < start)
			c.start = start;
		if (c.end > end)
			c.end = end;
		if (c.end > c.start)
			s->cue[k++] = c;
	}
	s->cues = k;
	return err;
}

/* a WebVTT file is given back as it is */
static int read_vtt(Subs *s, const Text *t)
{
	const char *p = t->s;
	while (*p == ' ' || *p == '\n' || *p == '\t')
		p++;
	text_str(&s->text, p);
	return s->text.failed ? SUBS_ERR_MEMORY : SUBS_OK;
}

int subs_read(Subs *s, const unsigned char *data, size_t size)
{
	Text t = {0};
	int err;
	const SubsKind kind = subs_probe(data, size);
	if (kind == SUBS_UNKNOWN)
	{
		snprintf(s->message, sizeof(s->message), "These are no subtitles that this filter reads");
		return SUBS_ERR_DATA;
	}
	if (kind == SUBS_EBU)
	{
		s->kind = "EBU STL";
		err = read_ebu(s, data, size);
	}
	else
	{
		err = text_from_file(&t, data, size);
		if (err == SUBS_OK)
			switch (kind)
			{
			case SUBS_VTT:
				s->kind = "WebVTT";
				err = read_vtt(s, &t);
				break;
			case SUBS_SRT:
				s->kind = "SubRip";
				err = read_srt(s, t.s);
				break;
			case SUBS_ASS:
				s->kind = "SubStation Alpha";
				err = read_ass(s, t.s);
				break;
			case SUBS_SCC:
				s->kind = "Scenarist SCC";
				err = read_scc(s, t.s);
				break;
			case SUBS_TTML:
				s->kind = "TTML";
				err = read_ttml(s, t.s, t.n);
				break;
			default:
				s->kind = "digital cinema subtitles";
				err = read_dcp(s, t.s, t.n);
			}
	}
	text_free(&t);
	return s->failed || s->text.failed ? SUBS_ERR_MEMORY : err;
}
