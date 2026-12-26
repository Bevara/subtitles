/*
 *  XML, enough of it for subtitles: elements, attributes, text, the five
 *  entities and numbered characters. Names lose their prefix. Nothing is
 *  fetched, and no entity is defined.
 *
 *  This file is part of the Bevara filters, LGPL-2.1-or-later.
 */
#include "subs.h"

#include <stdlib.h>
#include <string.h>

#define DEEPEST 256

static int space(char c) { return c == ' ' || c == '\n' || c == '\t'; }

/* the entities, in place: what is read is never shorter than what is written */
static char *unescape(char *s, char *end)
{
	char *to = s;
	while (s < end)
	{
		char *e;
		uint32_t c = 0;
		if (*s != '&' || !(e = memchr(s, ';', (size_t)(end - s < 12 ? end - s : 12))))
		{
			*to++ = *s++;
			continue;
		}
		if (s[1] == '#')
			c = (uint32_t)strtoul(s + 2 + (s[2] == 'x'), NULL, s[2] == 'x' ? 16 : 10);
		else if (!strncmp(s, "&lt;", 4))
			c = '<';
		else if (!strncmp(s, "&gt;", 4))
			c = '>';
		else if (!strncmp(s, "&amp;", 5))
			c = '&';
		else if (!strncmp(s, "&quot;", 6))
			c = '"';
		else if (!strncmp(s, "&apos;", 6))
			c = '\'';
		if (!c || c >= 0x110000)
		{
			*to++ = *s++;
			continue;
		}
		{
			Text t = {0};
			text_char(&t, c);
			if (t.n <= (size_t)(e + 1 - s))
			{
				memcpy(to, t.s, t.n);
				to += t.n;
			}
			text_free(&t);
		}
		s = e + 1;
	}
	return to;
}

static int add_node(Xml *x, int parent)
{
	XmlNode *n;
	if (x->nodes == x->room)
	{
		const int room = x->room ? x->room * 2 : 256;
		n = realloc(x->node, (size_t)room * sizeof(*n));
		if (!n)
			return -1;
		x->node = n;
		x->room = room;
	}
	n = &x->node[x->nodes];
	memset(n, 0, sizeof(*n));
	n->parent = parent;
	n->first = n->last = n->next = -1;
	if (parent >= 0)
	{
		XmlNode *p = &x->node[parent];
		if (p->last >= 0)
			x->node[p->last].next = x->nodes;
		else
			p->first = x->nodes;
		p->last = x->nodes;
	}
	return x->nodes++;
}

int xml_parse(Xml *x, char *s, size_t size)
{
	char *end = s + size;
	int now = -1, depth = 0;
	unsigned i;
	memset(x, 0, sizeof(*x));
	while (s < end)
	{
		char *e;
		if (*s != '<')
		{
			int n;
			e = memchr(s, '<', (size_t)(end - s));
			if (!e)
				e = end;
			if (now >= 0)
			{
				if ((n = add_node(x, now)) < 0)
					return SUBS_ERR_MEMORY;
				x->node[n].text = s;
				x->node[n].length = (size_t)(unescape(s, e) - s);
			}
			s = e;
			continue;
		}
		if (end - s >= 4 && !memcmp(s, "<!--", 4))
		{
			for (e = s + 4; e + 2 < end && memcmp(e, "-->", 3); e++)
				;
			if (e + 2 >= end)
				break;
			s = e + 3;
			continue;
		}
		if (end - s >= 9 && !memcmp(s, "<![CDATA[", 9))
		{
			for (e = s + 9; e + 2 < end && memcmp(e, "]]>", 3); e++)
				;
			if (e + 2 >= end)
				break;
			if (now >= 0)
			{
				const int n = add_node(x, now);
				if (n < 0)
					return SUBS_ERR_MEMORY;
				x->node[n].text = s + 9;
				x->node[n].length = (size_t)(e - s - 9);
			}
			s = e + 3;
			continue;
		}
		if (s + 1 < end && (s[1] == '?' || s[1] == '!'))
		{
			e = memchr(s, '>', (size_t)(end - s));
			if (!e)
				break;
			s = e + 1;
			continue;
		}
		if (s + 1 < end && s[1] == '/')
		{
			e = memchr(s, '>', (size_t)(end - s));
			if (!e)
				break;
			if (now >= 0)
			{
				now = x->node[now].parent;
				depth--;
			}
			*e = 0;
			s = e + 1;
			if (now < 0)
				break;
			continue;
		}
		/* an element */
		{
			char *name = s + 1, *p = name;
			const int n = add_node(x, now);
			int closed = 0;
			if (n < 0)
				return SUBS_ERR_MEMORY;
			while (p < end && !space(*p) && *p != '>' && *p != '/')
			{
				if (*p == ':')
					name = p + 1;
				p++;
			}
			x->node[n].name = name;
			x->node[n].attr = (void *)(size_t)x->attrs; /* an index, until the table is whole */
			while (p < end)
			{
				char *key, *value, q;
				if (space(*p) || *p == '/')
				{
					closed = *p == '/';
					*p++ = 0;
					continue;
				}
				if (*p == '>')
					break;
				key = p;
				while (p < end && *p != '=' && *p != '>' && !space(*p))
				{
					if (*p == ':')
						key = p + 1;
					p++;
				}
				if (p < end && *p == '>')
					break;
				while (p < end && space(*p))
					*p++ = 0;
				if (p >= end || *p != '=')
					continue;
				*p++ = 0;
				while (p < end && space(*p))
					p++;
				if (p >= end || (*p != '"' && *p != '\''))
					return SUBS_ERR_DATA;
				q = *p++;
				value = p;
				p = memchr(p, q, (size_t)(end - p));
				if (!p)
					return SUBS_ERR_DATA;
				*unescape(value, p) = 0;
				*p++ = 0;
				closed = 0;
				if (x->attrs == x->attr_room)
				{
					const unsigned room = x->attr_room ? x->attr_room * 2 : 512;
					struct XmlAttr *a = realloc(x->attr, room * sizeof(*a));
					if (!a)
						return SUBS_ERR_MEMORY;
					x->attr = a;
					x->attr_room = room;
				}
				x->attr[x->attrs].name = key;
				x->attr[x->attrs++].value = value;
				x->node[n].attrs++;
			}
			if (p >= end)
				break;
			*p = 0;
			s = p + 1;
			if (!closed)
			{
				now = n;
				if (++depth > DEEPEST)
					return SUBS_ERR_DATA;
			}
			else if (now < 0)
				break;
		}
	}
	for (i = 0; i < (unsigned)x->nodes; i++)
		x->node[i].attr = x->attr ? x->attr + (size_t)x->node[i].attr : NULL;
	return x->nodes ? SUBS_OK : SUBS_ERR_DATA;
}

void xml_free(Xml *x)
{
	free(x->node);
	free(x->attr);
	memset(x, 0, sizeof(*x));
}

const char *xml_attr(const Xml *x, int node, const char *name)
{
	const XmlNode *n = &x->node[node];
	unsigned i;
	for (i = 0; i < n->attrs; i++)
		if (!strcmp(n->attr[i].name, name))
			return n->attr[i].value;
	return NULL;
}
