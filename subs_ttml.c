/*
 *  TTML (.ttml, .dfxp, .itt: IMSC, EBU-TT-D, SMPTE-TT), and the subtitles of
 *  digital cinema packages (Interop and SMPTE ST 428-7). Of IMSC, the profile
 *  whose subtitles are text: the other one, of pictures, is refused.
 *
 *  This file is part of the Bevara filters, LGPL-2.1-or-later.
 */
#include "subs.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LATER ((int64_t)1 << 50)

typedef struct
{
	Xml x;
	double frame_rate, tick_rate, sub_rate;
	int pictures;
	int *named;                 /* the styles, then the regions */
	int styles, regions;
	int budget;                 /* how many more styles an element may look up */
} Ttml;

typedef struct
{
	int64_t colour;             /* -1: not said */
	int bold, italic, underline;
	int align;                  /* -1: not said */
	int hidden, preserve;
	int region;                 /* the node, or -1 */
	int ruby;                   /* 1 container, 2 base, 3 text, 4 delimiter */
} Look;

static int is(const XmlNode *n, const char *name) { return n->name && !strcmp(n->name, name); }

static double fraction(const char *s, double none)
{
	char *e;
	double a, b;
	if (!s)
		return none;
	a = strtod(s, &e);
	while (*e == ' ' || *e == ':' || *e == '/')
		e++;
	b = *e ? strtod(e, NULL) : 1;
	return a > 0 && b > 0 ? a / b : none;
}

/* a time expression, in milliseconds; -1 if it is none */
static int64_t ttml_time(const Ttml *t, const char *s)
{
	char *e;
	double v[3] = {0}, more;
	int k;
	if (!s)
		return -1;
	while (*s == ' ')
		s++;
	if (*s < '0' || *s > '9')
		return -1;
	v[0] = strtod(s, &e);
	if (*e != ':')
	{
		const double unit = !strcmp(e, "h") ? 3600 : !strcmp(e, "m") ? 60 : !strcmp(e, "s") || !*e ? 1 : !strcmp(e, "ms") ? 1e-3 : !strcmp(e, "f") ? 1 / t->frame_rate : !strcmp(e, "t") ? 1 / t->tick_rate : 0;
		if (!unit)
			return -1;
		more = v[0] * unit;
	}
	else
	{
		double frames = 0;
		for (k = 1; k < 3 && *e == ':'; k++)
			v[k] = strtod(e + 1, &e);
		if (*e == ':' || *e == ';')
		{
			frames = strtod(e + 1, &e);
			/* "12.1": the second number counts parts of a frame */
			if (t->sub_rate > 1)
				frames = floor(frames) + (frames - floor(frames)) * 10 / t->sub_rate;
		}
		more = (v[0] * 60 + v[1]) * 60 + v[2] + frames / t->frame_rate;
	}
	return more >= 0 && more < 1e9 ? (int64_t)floor(more * 1000 + 0.5) : -1;
}

static int by_id(Ttml *t, const char *id, size_t n, int region)
{
	int i = region ? t->styles : 0;
	const int end = region ? t->styles + t->regions : t->styles;
	/* styles may name each other in circles, and by many ways */
	if (--t->budget < 0)
		return -1;
	for (; i < end; i++)
	{
		const char *a = xml_attr(&t->x, t->named[i], "id");
		if (a && strlen(a) == n && !strncmp(a, id, n))
			return t->named[i];
	}
	return -1;
}

static void look_at( Ttml *t, int node, Look *l, int depth);

static void named_styles( Ttml *t, const char *s, Look *l, int depth)
{
	while (s && *s)
	{
		const size_t n = strcspn(s, " \n\t");
		const int style = n && depth < 16 ? by_id(t, s, n, 0) : -1;
		if (style >= 0)
			look_at(t, style, l, depth + 1);
		s += n;
		while (*s == ' ' || *s == '\n' || *s == '\t')
			s++;
	}
}

/* what an element says of its look, over what it has inherited */
static void look_at( Ttml *t, int node, Look *l, int depth)
{
	const Xml *x = &t->x;
	const char *a;
	if (!depth)
		t->budget = 200;
	named_styles(t, xml_attr(x, node, "style"), l, depth);
	if ((a = xml_attr(x, node, "color")))
	{
		const int64_t c = parse_colour(a, strlen(a));
		if (c >= 0)
			l->colour = c;
	}
	if ((a = xml_attr(x, node, "fontWeight")))
		l->bold = !strcmp(a, "bold");
	if ((a = xml_attr(x, node, "fontStyle")))
		l->italic = !strcmp(a, "italic") || !strcmp(a, "oblique");
	if ((a = xml_attr(x, node, "textDecoration")))
		l->underline = strstr(a, "nderline") ? !strstr(a, "noUnderline") : !strcmp(a, "none") ? 0 : l->underline;
	if ((a = xml_attr(x, node, "textAlign")))
		l->align = !strcmp(a, "left") ? ALIGN_LEFT : !strcmp(a, "right") ? ALIGN_RIGHT : !strcmp(a, "start") ? ALIGN_START : !strcmp(a, "end") ? ALIGN_END : ALIGN_CENTRE;
	if ((a = xml_attr(x, node, "display")) && !strcmp(a, "none"))
		l->hidden = 1;
	if ((a = xml_attr(x, node, "visibility")))
		l->hidden = !strcmp(a, "hidden");
	if ((a = xml_attr(x, node, "opacity")) && a[0] == '0' && !strtod(a, NULL))
		l->hidden = 1;
	if ((a = xml_attr(x, node, "space")))
		l->preserve = !strcmp(a, "preserve");
	if ((a = xml_attr(x, node, "ruby")))
		l->ruby = !strcmp(a, "container") ? 1 : !strcmp(a, "base") ? 2 : !strcmp(a, "text") ? 3 : !strcmp(a, "delimiter") ? 4 : 0;
	if ((a = xml_attr(x, node, "region")))
		l->region = by_id(t, a, strlen(a), 1);
}

/* a region says it on itself, on the styles it names, or on those inside it */
static const char *of_region( Ttml *t, int node, const char *name, int depth)
{
	const Xml *x = &t->x;
	const char *a = xml_attr(x, node, name), *s;
	int i;
	if (!depth)
		t->budget = 200;
	if (a || depth > 16)
		return a;
	for (i = x->node[node].first; i >= 0 && !a; i = x->node[i].next)
		if (is(&x->node[i], "style"))
			a = xml_attr(x, i, name);
	for (s = xml_attr(x, node, "style"); s && *s && !a;)
	{
		const size_t n = strcspn(s, " \n\t");
		const int style = by_id(t, s, n, 0);
		if (style >= 0)
			a = of_region(t, style, name, depth + 1);
		s += n;
		while (*s == ' ' || *s == '\n' || *s == '\t')
			s++;
	}
	return a;
}

/* "10% 80%", in percents of the picture; pixels need its size */
static int pair(const char *s, const char *extent, double *a, double *b)
{
	double v[2], whole[2] = {0, 0};
	int k;
	char *e;
	if (extent && strstr(extent, "px"))
	{
		whole[0] = strtod(extent, &e);
		whole[1] = strtod(e + strcspn(e, " \n\t"), NULL);
	}
	for (k = 0; k < 2; k++)
	{
		if (!s)
			return 0;
		v[k] = strtod(s, &e);
		if (e == s)
			return 0;
		if (!strncmp(e, "px", 2))
		{
			if (whole[k] <= 0)
				return 0;
			v[k] = v[k] * 100 / whole[k];
		}
		else if (!strncmp(e, "vw", 2) || !strncmp(e, "vh", 2) || !strncmp(e, "rw", 2) || !strncmp(e, "rh", 2) || *e == '%')
			;
		else
			return 0;
		s = e + strcspn(e, " \n\t");
	}
	*a = v[0];
	*b = v[1];
	return isfinite(v[0]) && isfinite(v[1]);
}

static void place( Ttml *t, Cue *c, const Look *l)
{
	const char *whole = xml_attr(&t->x, 0, "extent"), *a;
	double x = 0, y = 0, w = 100, h = 100;
	int align = l->align;
	if (l->region >= 0)
	{
		const int r = l->region;
		const char *mode = of_region(t, r, "writingMode", 0);
		const int have = pair(of_region(t, r, "origin", 0), whole, &x, &y);
		const int size = pair(of_region(t, r, "extent", 0), whole, &w, &h);
		if (align < 0)
		{
			a = of_region(t, r, "textAlign", 0);
			align = !a || !strcmp(a, "start") ? ALIGN_START : !strcmp(a, "left") ? ALIGN_LEFT : !strcmp(a, "right") ? ALIGN_RIGHT : !strcmp(a, "end") ? ALIGN_END : ALIGN_CENTRE;
		}
		c->vertical = mode && !strncmp(mode, "tb", 2) ? (!strcmp(mode, "tblr") ? 2 : 1) : 0;
		if (have || size)
		{
			a = of_region(t, r, "displayAlign", 0);
			if (!c->vertical)
			{
				c->line_edge = a && !strcmp(a, "after") ? 2 : a && !strcmp(a, "center") ? 1 : 0;
				c->line = (float)(y + h * c->line_edge / 2);
				c->size = (float)w;
				c->position = (float)(align == ALIGN_CENTRE ? x + w / 2 : align == ALIGN_END || align == ALIGN_RIGHT ? x + w : x);
			}
			else
			{
				/* the lines go from one side to the other, the text from the top */
				c->line = (float)(c->vertical == 1 ? 100 - (x + w) : x);
				c->size = (float)h;
				c->position = (float)(align == ALIGN_CENTRE ? y + h / 2 : align == ALIGN_END || align == ALIGN_RIGHT ? y + h : y);
			}
		}
	}
	c->align = (uint8_t)(align < 0 ? ALIGN_START : align);
}

/* the times of an element inside those of its parent */
static void span_of(const Ttml *t, int node, int64_t from, int64_t to, int64_t *start, int64_t *end)
{
	const int64_t b = ttml_time(t, xml_attr(&t->x, node, "begin")), e = ttml_time(t, xml_attr(&t->x, node, "end")), d = ttml_time(t, xml_attr(&t->x, node, "dur"));
	*start = from + (b > 0 ? b : 0);
	*end = to;
	if (e >= 0 && from + e < *end)
		*end = from + e;
	if (d >= 0 && *start + d < *end)
		*end = *start + d;
}

/* spaces as XML has them: one where there are many, none at the ends of lines */
typedef struct { int line_start, pending; } Spaces;

static void put_text(Subs *s, const char *p, size_t n, int preserve, Spaces *sp)
{
	size_t i;
	for (i = 0; i < n && !s->text.failed; i++)
	{
		if (!preserve && (p[i] == ' ' || p[i] == '\n' || p[i] == '\t'))
		{
			sp->pending = !sp->line_start;
			continue;
		}
		if (sp->pending)
			text_str(&s->text, " ");
		sp->pending = 0;
		sp->line_start = preserve && p[i] == '\n';
		text_escaped(&s->text, p + i, 1);
	}
}

/* what is inside a paragraph, at one moment */
static void content( Ttml *t, Subs *s, int node, const Look *up, int64_t from, int64_t to, int64_t now, Spaces *sp, int depth)
{
	const Xml *x = &t->x;
	int i;
	for (i = x->node[node].first; i >= 0 && depth < 64; i = x->node[i].next)
	{
		const XmlNode *n = &x->node[i];
		if (!n->name)
			put_text(s, n->text, n->length, up->preserve, sp);
		else if (is(n, "br"))
		{
			text_str(&s->text, "\n");
			sp->line_start = 1;
			sp->pending = 0;
		}
		else if (is(n, "span"))
		{
			Look l = *up;
			int64_t a, b;
			int bold, italic, underline, colour, ruby;
			span_of(t, i, from, to, &a, &b);
			if (now < a || now >= b)
				continue;
			l.ruby = 0;
			look_at(t, i, &l, 0);
			if (l.hidden || l.ruby == 4)
				continue;
			bold = l.bold && !up->bold;
			italic = l.italic && !up->italic;
			underline = l.underline && !up->underline;
			colour = l.colour >= 0 && l.colour != up->colour ? subs_colour(s, (uint32_t)l.colour) : -1;
			/* (white, inside another colour) */
			if (l.colour == 0xffffff && up->colour >= 0 && up->colour != 0xffffff)
				text_str(&s->text, "<c.xffffff>");
			if (sp->pending && (bold || italic || underline || colour >= 0 || l.ruby))
			{
				text_str(&s->text, " ");
				sp->pending = 0;
				sp->line_start = 1;
			}
			ruby = l.ruby;
			text_str(&s->text, ruby == 1 ? "<ruby>" : ruby == 3 ? "<rt>" : "");
			style_open(s, bold, italic, underline, colour);
			content(t, s, i, &l, a, b, now, sp, depth + 1);
			style_close(s, bold, italic, underline, colour);
			text_str(&s->text, ruby == 1 ? "</ruby>" : ruby == 3 ? "</rt>" : "");
			if (l.colour == 0xffffff && up->colour >= 0 && up->colour != 0xffffff)
				text_str(&s->text, "</c>");
		}
	}
}

/* the moments when something inside a paragraph appears or goes */
static void moments(const Ttml *t, int node, int64_t from, int64_t to, int64_t *list, int *n, int most, int depth)
{
	int i;
	for (i = t->x.node[node].first; i >= 0 && depth < 64; i = t->x.node[i].next)
		if (is(&t->x.node[i], "span"))
		{
			int64_t a, b;
			span_of(t, i, from, to, &a, &b);
			if (a > from && a < to && *n < most)
				list[(*n)++] = a;
			if (b > from && b < to && *n < most)
				list[(*n)++] = b;
			moments(t, i, a, b, list, n, most, depth + 1);
		}
}

static int by_time(const void *a, const void *b)
{
	const int64_t p = *(const int64_t *)a, q = *(const int64_t *)b;
	return (p > q) - (p < q);
}

#define MOST_MOMENTS 512

static void paragraph( Ttml *t, Subs *s, int node, const Look *l, int64_t from, int64_t to)
{
	int64_t list[MOST_MOMENTS + 2];
	int n = 0, i;
	list[n++] = from;
	moments(t, node, from, to, list, &n, MOST_MOMENTS, 0);
	list[n++] = to;
	qsort(list, (size_t)n, sizeof(*list), by_time);
	for (i = 0; i + 1 < n; i++)
	{
		Spaces sp = {1, 0};
		Cue *c;
		int colour;
		if (list[i] == list[i + 1])
			continue;
		colour = l->colour >= 0 ? subs_colour(s, (uint32_t)l->colour) : -1;
		c = cue_begin(s, list[i], list[i + 1]);
		place(t, c, l);
		style_open(s, l->bold, l->italic, l->underline, colour);
		content(t, s, node, l, from, to, list[i], &sp, 0);
		style_close(s, l->bold, l->italic, l->underline, colour);
		cue_end(s);
	}
}

static void walk(Ttml *t, Subs *s, int node, const Look *up, int64_t from, int64_t to, int depth)
{
	Look l = *up;
	int64_t a, b;
	int i;
	if (depth > 64 || s->failed || s->text.failed)
		return;
	span_of(t, node, from, to, &a, &b);
	look_at(t, node, &l, 0);
	if (l.hidden || b <= a)
		return;
	if (xml_attr(&t->x, node, "backgroundImage"))
		t->pictures = 1;
	if (is(&t->x.node[node], "p"))
	{
		paragraph(t, s, node, &l, a, b);
		return;
	}
	for (i = t->x.node[node].first; i >= 0; i = t->x.node[i].next)
	{
		const XmlNode *n = &t->x.node[i];
		if (is(n, "div") || is(n, "p"))
			walk(t, s, i, &l, a, b, depth + 1);
		else if (is(n, "image") || is(n, "img"))
			t->pictures = 1;
	}
}

/* a paragraph without end lasts until the next one, or ten seconds */
static int endless(Subs *s, size_t first)
{
	const size_t n = s->cues - first;
	int64_t *start = NULL;
	size_t i, k;
	for (i = first; i < s->cues && s->cue[i].end != LATER; i++)
		;
	if (i == s->cues)
		return 0;
	start = malloc(n * sizeof(*start));
	if (!start)
		return 1;
	for (k = 0; k < n; k++)
		start[k] = s->cue[first + k].start;
	qsort(start, n, sizeof(*start), by_time);
	for (; i < s->cues; i++)
		if (s->cue[i].end == LATER)
		{
			size_t low = 0, high = n;
			while (low < high)
			{
				const size_t mid = (low + high) / 2;
				if (start[mid] > s->cue[i].start)
					high = mid;
				else
					low = mid + 1;
			}
			s->cue[i].end = low < n ? start[low] : s->cue[i].start + 10000;
		}
	free(start);
	return 0;
}

int read_ttml(Subs *s, char *text, size_t size)
{
	Ttml t;
	Look l;
	const size_t first = s->cues;
	int i, k, err;
	const char *a;
	memset(&t, 0, sizeof(t));
	err = xml_parse(&t.x, text, size);
	if (err)
	{
		if (err == SUBS_ERR_DATA)
			snprintf(s->message, sizeof(s->message), "The XML of this file is damaged");
		xml_free(&t.x);
		return err;
	}
	t.named = malloc((size_t)t.x.nodes * sizeof(*t.named));
	if (!t.named)
	{
		xml_free(&t.x);
		return SUBS_ERR_MEMORY;
	}
	for (i = 0; i < t.x.nodes; i++)
		if (is(&t.x.node[i], "style") && xml_attr(&t.x, i, "id"))
			t.named[t.styles++] = i;
	for (i = 0, k = t.styles; i < t.x.nodes; i++)
		if (is(&t.x.node[i], "region") && xml_attr(&t.x, i, "id"))
			t.named[k + t.regions++] = i;
	a = xml_attr(&t.x, 0, "frameRate");
	t.frame_rate = fraction(a, 30) * fraction(xml_attr(&t.x, 0, "frameRateMultiplier"), 1);
	t.sub_rate = fraction(xml_attr(&t.x, 0, "subFrameRate"), 1);
	t.tick_rate = fraction(xml_attr(&t.x, 0, "tickRate"), a ? t.frame_rate * t.sub_rate : 1);
	memset(&l, 0, sizeof(l));
	l.colour = l.align = l.region = -1;
	a = xml_attr(&t.x, 0, "space");
	l.preserve = a && !strcmp(a, "preserve");
	for (i = 0; i < t.x.nodes; i++)
		if (is(&t.x.node[i], "initial"))
			look_at(&t, i, &l, 0);
	for (i = t.x.node[0].first; i >= 0; i = t.x.node[i].next)
		if (is(&t.x.node[i], "body"))
			walk(&t, s, i, &l, 0, LATER, 0);
	if (s->failed || endless(s, first))
	{
		free(t.named);
		xml_free(&t.x);
		return SUBS_ERR_MEMORY;
	}
	if (t.pictures && !s->cues)
	{
		snprintf(s->message, sizeof(s->message), "The subtitles of this file are pictures: only text is read");
		err = SUBS_ERR_DATA;
	}
	free(t.named);
	xml_free(&t.x);
	return err;
}

/* ---- digital cinema ---- */

typedef struct
{
	const Xml *x;
	double rate;           /* of what follows the seconds */
} Dcp;

static int64_t dcp_time(const Dcp *d, const char *s)
{
	double v[4] = {0};
	int k = 0;
	char *e;
	if (!s)
		return -1;
	for (k = 0; k < 4; k++)
	{
		v[k] = strtod(s, &e);
		if (e == s)
			return -1;
		s = e;
		if (*s != ':')
			break;
		s++;
	}
	/* 01:02:03:045 counts parts of a second, 01:02:03.045 is one */
	v[0] = ((v[0] * 60 + v[1]) * 60 + v[2] + v[3] / d->rate) * 1000;
	return v[0] >= 0 && v[0] < 1e12 ? (int64_t)floor(v[0] + 0.5) : -1;
}

static void dcp_font(const Dcp *d, int node, Look *l)
{
	const char *a;
	if ((a = xml_attr(d->x, node, "Italic")))
		l->italic = !strcmp(a, "yes");
	if ((a = xml_attr(d->x, node, "Weight")))
		l->bold = !strcmp(a, "bold");
	if ((a = xml_attr(d->x, node, "Underlined")) || (a = xml_attr(d->x, node, "Underline")))
		l->underline = !strcmp(a, "yes");
	if ((a = xml_attr(d->x, node, "Color")) && strlen(a) == 8)
		l->colour = strtoul(a + 2, NULL, 16);
}

static void dcp_text(const Dcp *d, Subs *s, int node, const Look *up, int depth)
{
	int i;
	for (i = d->x->node[node].first; i >= 0 && depth < 32; i = d->x->node[i].next)
	{
		const XmlNode *n = &d->x->node[i];
		if (!n->name)
		{
			size_t k;
			for (k = 0; k < n->length; k++)
				if (n->text[k] != '\n' && n->text[k] != '\t')
					text_escaped(&s->text, n->text + k, 1);
		}
		else if (is(n, "Font"))
		{
			Look l = *up;
			int bold, italic, underline, colour;
			dcp_font(d, i, &l);
			bold = l.bold && !up->bold;
			italic = l.italic && !up->italic;
			underline = l.underline && !up->underline;
			colour = l.colour >= 0 && l.colour != up->colour ? subs_colour(s, (uint32_t)l.colour) : -1;
			style_open(s, bold, italic, underline, colour);
			dcp_text(d, s, i, &l, depth + 1);
			style_close(s, bold, italic, underline, colour);
		}
		else if (is(n, "Ruby"))
		{
			int k;
			text_str(&s->text, "<ruby>");
			for (k = n->first; k >= 0; k = d->x->node[k].next)
				if (is(&d->x->node[k], "Rb"))
					dcp_text(d, s, k, up, depth + 1);
				else if (is(&d->x->node[k], "Rt"))
				{
					text_str(&s->text, "<rt>");
					dcp_text(d, s, k, up, depth + 1);
					text_str(&s->text, "</rt>");
				}
			text_str(&s->text, "</ruby>");
		}
		else if (is(n, "Space"))
			text_str(&s->text, " ");
		else if (is(n, "Rotate") || is(n, "HGroup"))
			dcp_text(d, s, i, up, depth + 1);
	}
}

static const char *either(const Xml *x, int node, const char *a, const char *b)
{
	const char *v = xml_attr(x, node, a);
	return v ? v : xml_attr(x, node, b);
}

/* the lines of a subtitle, each with its own place: the ones that follow each
 * other from the bottom make one cue */
static void dcp_lines(const Dcp *d, Subs *s, int node, const Look *up, int64_t start, int64_t end, int *cue, int depth)
{
	int i;
	for (i = d->x->node[node].first; i >= 0 && depth < 32; i = d->x->node[i].next)
	{
		const XmlNode *n = &d->x->node[i];
		if (is(n, "Font"))
		{
			Look l = *up;
			dcp_font(d, i, &l);
			dcp_lines(d, s, i, &l, start, end, cue, depth + 1);
		}
		else if (is(n, "Text"))
		{
			const char *v = either(d->x, i, "VAlign", "Valign"), *h = either(d->x, i, "HAlign", "Halign");
			const char *vp = either(d->x, i, "VPosition", "Vposition"), *hp = either(d->x, i, "HPosition", "Hposition");
			const char *way = xml_attr(d->x, i, "Direction");
			const double y = vp ? strtod(vp, NULL) : 0, x = hp ? strtod(hp, NULL) : 0;
			const int top = v && !strcmp(v, "top"), middle = v && !strcmp(v, "center");
			const int colour = up->colour >= 0 ? subs_colour(s, (uint32_t)up->colour) : -1;
			const float line = (float)(top ? y : middle ? 50 + y : 100 - y);
			const uint8_t edge = top ? 0 : middle ? 1 : 2;
			const uint8_t align = h && !strcmp(h, "left") ? ALIGN_LEFT : h && !strcmp(h, "right") ? ALIGN_RIGHT : ALIGN_CENTRE;
			Cue *c = *cue >= 0 && !s->failed ? &s->cue[*cue] : NULL;
			/* a line under the last one, less than a tenth of the picture away */
			if (c && c->align == align && c->line_edge == edge && !c->vertical && line > c->line && line - c->line < 10)
			{
				text_str(&s->text, "\n");
				if (edge == 2)
					c->line = line;
			}
			else
			{
				if (*cue >= 0)
					cue_end(s);
				c = cue_begin(s, start, end);
				*cue = (int)s->cues - 1;
				c->line = line;
				c->line_edge = edge;
				c->align = align;
				c->position = (float)(align == ALIGN_LEFT ? x : align == ALIGN_RIGHT ? 100 - x : 50 + x);
				if (way && !strcmp(way, "ttb"))
				{
					c->vertical = 1;
					c->line = (float)(100 - c->position);
					c->position = -1;
					c->line_edge = 1;
				}
			}
			style_open(s, up->bold, up->italic, up->underline, colour);
			dcp_text(d, s, i, up, 0);
			style_close(s, up->bold, up->italic, up->underline, colour);
		}
		else if (is(n, "Image"))
			s->kind = "";
	}
}

static void dcp_walk(const Dcp *d, Subs *s, int node, const Look *up, int64_t delay, int depth)
{
	int i;
	for (i = d->x->node[node].first; i >= 0 && depth < 32; i = d->x->node[i].next)
	{
		const XmlNode *n = &d->x->node[i];
		if (is(n, "Font"))
		{
			Look l = *up;
			dcp_font(d, i, &l);
			dcp_walk(d, s, i, &l, delay, depth + 1);
		}
		else if (is(n, "SubtitleList"))
			dcp_walk(d, s, i, up, delay, depth + 1);
		else if (is(n, "Subtitle"))
		{
			const int64_t a = dcp_time(d, xml_attr(d->x, i, "TimeIn")), b = dcp_time(d, xml_attr(d->x, i, "TimeOut"));
			int cue = -1;
			if (a < 0 || b < 0)
				continue;
			dcp_lines(d, s, i, up, a - delay, b - delay, &cue, depth + 1);
			if (cue >= 0)
				cue_end(s);
		}
	}
}

/* the text of the first element of this name */
static double dcp_number(const Xml *x, const char *name, double none)
{
	int i;
	for (i = 0; i < x->nodes; i++)
		if (is(&x->node[i], name) && x->node[i].first >= 0 && x->node[x->node[i].first].text)
		{
			const XmlNode *t = &x->node[x->node[i].first];
			char b[32];
			const size_t n = t->length < sizeof(b) - 1 ? t->length : sizeof(b) - 1;
			double v;
			memcpy(b, t->text, n);
			b[n] = 0;
			v = strtod(b, NULL);
			return v > 0 ? v : none;
		}
	return none;
}

int read_dcp(Subs *s, char *text, size_t size)
{
	Xml x;
	Dcp d;
	Look l;
	const char *const kind = s->kind;
	int err = xml_parse(&x, text, size);
	if (err)
	{
		if (err == SUBS_ERR_DATA)
			snprintf(s->message, sizeof(s->message), "The XML of this file is damaged");
		xml_free(&x);
		return err;
	}
	d.x = &x;
	/* Interop counts ticks of 4 ms; SMPTE, frames */
	d.rate = is(&x.node[0], "DCSubtitle") ? 250 : dcp_number(&x, "TimeCodeRate", 24);
	memset(&l, 0, sizeof(l));
	l.colour = l.align = l.region = -1;
	dcp_walk(&d, s, 0, &l, 0, 0);
	if (!s->cues && s->kind != kind)
	{
		snprintf(s->message, sizeof(s->message), "The subtitles of this file are pictures: only text is read");
		err = SUBS_ERR_DATA;
	}
	s->kind = kind;
	xml_free(&x);
	return err;
}
