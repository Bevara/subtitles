/*
 *  Functions of the C library that a solver does not export to its modules.
 *  Built without builtins, for none of them to become a call to itself.
 *
 *  This file is part of the Bevara filters, LGPL-2.1-or-later.
 */
#ifdef __EMSCRIPTEN__
#include <limits.h>
#include <stddef.h>
#include <string.h>

size_t strnlen(const char *s, size_t most)
{
	size_t n = 0;
	while (n < most && s[n])
		n++;
	return n;
}

size_t strspn(const char *s, const char *set)
{
	size_t n = 0;
	while (s[n] && strchr(set, s[n]))
		n++;
	return n;
}

unsigned long strtoul(const char *s, char **end, int base)
{
	unsigned long v = 0;
	const char *from = s;
	int any = 0;
	while (*s == ' ' || *s == '\t' || *s == '\n')
		s++;
	if (base == 16 && s[0] == '0' && (s[1] | 32) == 'x')
		s += 2;
	for (;; s++)
	{
		const int c = *s | 32, d = *s >= '0' && *s <= '9' ? *s - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : 99;
		if (d >= base)
			break;
		any = 1;
		v = v > (ULONG_MAX - (unsigned long)d) / (unsigned long)base ? ULONG_MAX : v * (unsigned long)base + (unsigned long)d;
	}
	if (end)
		*end = (char *)(any ? s : from);
	return v;
}
#endif
