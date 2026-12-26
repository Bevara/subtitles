/*
 *  Subtitle files as WebVTT, that every browser shows over its videos. No GPAC
 *  here: this part can be compiled and tested on its own.
 *
 *  This file is part of the Bevara filters, LGPL-2.1-or-later.
 */
#ifndef SUBS_H
#define SUBS_H

#include <stddef.h>
#include <stdint.h>

/* ---- text that grows; "failed" is set once memory runs out ---- */

typedef struct
{
	char *s;
	size_t n, room;
	int failed;
} Text;

void text_add(Text *t, const char *s, size_t n);
void text_str(Text *t, const char *s);
void text_char(Text *t, uint32_t code);              /* one character, in UTF-8 */
void text_escaped(Text *t, const char *s, size_t n); /* & < > as WebVTT wants them */
void text_print(Text *t, const char *format, ...);
void text_free(Text *t);

/* The whole of a text file in UTF-8, without byte order mark, lines ended by \n
 * and no zero byte inside; UTF-16 is told by its mark, and what is not valid
 * UTF-8 is taken as Windows-1252. */
int text_from_file(Text *t, const unsigned char *data, size_t size);

/* ---- cues ---- */

enum { ALIGN_CENTRE, ALIGN_START, ALIGN_END, ALIGN_LEFT, ALIGN_RIGHT };

typedef struct
{
	int64_t start, end;    /* milliseconds */
	size_t text, length;   /* in Subs.text: WebVTT, already escaped */
	/* where: percentages of the picture, -1 for the usual place */
	float line, position, size;
	uint8_t line_edge;     /* what of the cue is on the line: its top, middle or bottom */
	uint8_t align, vertical;
} Cue;

#define MOST_COLOURS 64

typedef struct
{
	Cue *cue;
	size_t cues, room;
	Text text;
	uint32_t colour[MOST_COLOURS]; /* 0xRRGGBB: each is a class of the style sheet */
	unsigned colours;
	int failed;                    /* out of memory */
	Text header;                   /* the style sheets of a WebVTT track */
	const char *kind;              /* what was read */
	char message[160];
} Subs;

#define SUBS_OK          0
#define SUBS_ERR_MEMORY -1
#define SUBS_ERR_DATA   -2
#define SUBS_ERR_EMPTY  -3

/* an empty cue at the usual place; its text is what is added to s->text from here
 * to cue_end(), which drops it when it is empty or lasts nothing */
Cue *cue_begin(Subs *s, int64_t start, int64_t end);
void cue_end(Subs *s);

/* the class of a colour, or -1 for white, which is the usual one */
int subs_colour(Subs *s, uint32_t rgb);
void style_open(Subs *s, int bold, int italic, int underline, int colour);
void style_close(Subs *s, int bold, int italic, int underline, int colour);

/* "#ff0", "#ffff00", "#ffff0080", "rgb(255,255,0)", "yellow"; -1 if none of these */
int64_t parse_colour(const char *s, size_t n);

typedef enum { SUBS_UNKNOWN, SUBS_VTT, SUBS_SRT, SUBS_ASS, SUBS_SCC, SUBS_EBU, SUBS_TTML, SUBS_DCP } SubsKind;

SubsKind subs_probe(const unsigned char *data, size_t size);
/* reads a whole file, or a TTML document that comes in a sample */
int subs_read(Subs *s, const unsigned char *data, size_t size);
/* one sample of a text track: tx3g, or the boxes of wvtt */
int subs_tx3g(Subs *s, const unsigned char *data, size_t size, int64_t start, int64_t end);
int subs_wvtt(Subs *s, const unsigned char *data, size_t size, int64_t start, int64_t end);
/* a TTML document that a sample holds: only what falls inside the sample counts */
int subs_document(Subs *s, const unsigned char *data, size_t size, int64_t start, int64_t end);
int subs_plain(Subs *s, const unsigned char *data, size_t size, int64_t start, int64_t end);

/* the WebVTT file */
int subs_write(Subs *s, Text *out);
void subs_free(Subs *s);

int read_srt(Subs *s, char *text);
int read_ass(Subs *s, char *text);
int read_scc(Subs *s, char *text);
int read_ebu(Subs *s, const unsigned char *data, size_t size);
int read_ttml(Subs *s, char *text, size_t size);
int read_dcp(Subs *s, char *text, size_t size);

/* ---- XML, enough of it for subtitles ---- */

typedef struct XmlNode
{
	const char *name;      /* without its prefix; NULL for text */
	const char *text;      /* of a text node, with its length: no zero byte ends it */
	size_t length;
	struct XmlAttr { const char *name, *value; } *attr;
	unsigned attrs;
	int parent, first, last, next;
} XmlNode;

typedef struct
{
	XmlNode *node;
	int nodes, room;
	struct XmlAttr *attr;
	unsigned attrs, attr_room;
} Xml;

/* parses the text in place, which must stay; the root is node 0 */
int xml_parse(Xml *x, char *text, size_t size);
void xml_free(Xml *x);
const char *xml_attr(const Xml *x, int node, const char *name); /* NULL if absent */

#endif
