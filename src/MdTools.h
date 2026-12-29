/* MdTools: pure-logic Markdown editing helpers (C99, no Win32 dependency).
   All text is UTF-8 with explicit byte length. Functions returning char*
   give a malloc'ed, NUL-terminated buffer (free with Md_Free) or NULL.
   Boolean results are int (binary-compatible with Win32 BOOL). */
#ifndef MDTOOLS_H
#define MDTOOLS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void Md_Free(void *p);

/* East Asian display width: CJK/Hangul/fullwidth/emoji = 2, combining = 0. */
int Md_DisplayWidth(const char *utf8, size_t len);

/* ---- Tables ---- */

/* Aligns one GFM pipe table. Returns NULL if line 2 is not an alignment row.
   EOL style (CRLF/LF) and a trailing EOL are kept; the first line's leading
   whitespace is used as indentation for every line. */
char *Md_AlignTable(const char *s, size_t len, size_t *outLen);

/* Finds the table containing caretPos. *start = start of header line,
   *end = end of last table line (before its EOL). Code-fence context is the
   caller's job. Returns 0 if caretPos is not inside a table. */
int Md_FindTableBlock(const char *text, size_t len, size_t caretPos,
                      size_t *start, size_t *end);

/* CSV/TSV to an aligned table. delim 0 = auto (tab if the first line has a
   tab, else ';' if more ';' than ',', else ','). First row = header. */
char *Md_CsvToTable(const char *s, size_t len, char delim, size_t *outLen);

typedef struct { size_t off, len; } MD_CSV_CELL;
typedef struct {
  char *text;
  MD_CSV_CELL *cells;
  size_t *first, *count;
  size_t rows, columns;
} MD_CSV;

int Md_CsvParse(const char *text, size_t length, char delimiter, MD_CSV *output);
void Md_CsvFree(MD_CSV *data);

/* ---- List continuation ---- */

#define MD_LIST_NONE     0
#define MD_LIST_CONTINUE 1
#define MD_LIST_EXIT     2

/* line = the line Enter was pressed on (trailing CR/LF ignored). On CONTINUE
   outPrefix gets the prefix for the new line. Returns NONE if cap is too
   small. The caller must not call this for lines inside code fences. */
int Md_ListContinuation(const char *line, size_t len, char *outPrefix, size_t cap);

/* Byte length of indent + quote/list marker + following spaces (+ task box);
   0 if the line is not a list/quote line. */
size_t Md_ListMarkerLen(const char *line, size_t len);

/* ---- Headings ---- */

typedef void (*MD_HEADING_CB)(void *ud, int lineIndex, int level,
                              const char *text, size_t textLen);

/* ATX headings only, same rules as Outline.c / PreviewScanHeadings. */
void Md_ScanHeadings(const char *s, size_t len, MD_HEADING_CB cb, void *ud);

/* Strips inline Markdown (emphasis, code spans, links, images, escapes).
   Returns bytes written (excluding NUL); output is truncated to cap-1. */
size_t Md_HeadingPlainText(const char *text, size_t len, char *out, size_t cap);

/* ---- Slugs (github-slugger compatible) ---- */

typedef struct MD_SLUGENTRY MD_SLUGENTRY;
typedef struct {
  MD_SLUGENTRY *items;
  size_t count;
  size_t cap;
} MD_SLUGCTX;

void   Md_SlugInit(MD_SLUGCTX *ctx);
void   Md_SlugFree(MD_SLUGCTX *ctx);
/* Registers the slug in ctx (duplicates get -1, -2, ...). Returns the full
   slug length; out gets at most cap-1 bytes plus NUL. */
size_t Md_Slug(MD_SLUGCTX *ctx, const char *plainText, size_t len,
               char *out, size_t cap);

/* ---- TOC ---- */

/* Builds "<!-- TOC -->" ... "<!-- /TOC -->" (no trailing EOL). Headings
   inside an existing TOC block are not listed. */
char *Md_BuildToc(const char *s, size_t len, size_t *outLen);

/* Locates an existing TOC block outside code fences. *start = start of the
   "<!-- TOC -->" line, *end = end of the "<!-- /TOC -->" line (before EOL). */
int Md_FindTocBlock(const char *s, size_t len, size_t *start, size_t *end);

/* ---- Clipboard ---- */

/* Windows "HTML Format" (CF_HTML) payload with byte offsets. */
char *Md_BuildCfHtml(const char *htmlFragment, size_t len, size_t *outLen);

#ifdef __cplusplus
}
#endif

#endif
