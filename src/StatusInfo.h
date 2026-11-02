/******************************************************************************
*
* notepad2md
*
* StatusInfo.h
*   Status bar counters, caret character info, invisible characters and
*   invalid UTF-8 navigation for the Scintilla edit control.
*
******************************************************************************/
#ifndef STATUSINFO_H
#define STATUSINFO_H

#include <windows.h>
#include "TextTools.h"

// Container indicators (>= INDIC_CONTAINER), so they never collide with the
// lexer's style-bit indicators 0..2.
#define SI_FIND_INDICATOR       8
#define SI_INVISIBLE_INDICATOR  9

// Word/char counting is skipped above this many bytes of text.
#define SI_COUNT_LIMIT  (16 * 1024 * 1024)

// Zero-width and bidi format characters: U+00AD, U+061C, U+180E,
// U+200B..U+200F, U+202A..U+202E, U+2060..U+2064, U+2066..U+206F, U+FEFF.
BOOL SI_IsInvisible(UINT cp);

// Sums TT_CountText over all non-empty selection ranges (rectangular
// selections included), or over the whole document when nothing is selected.
// Returns FALSE without counting when the text exceeds SI_COUNT_LIMIT.
BOOL SI_CountText(HWND hwnd, BOOL *pbSel, TT_COUNTS *pc);

// Numbers in a single (non-rectangular) selection. FALSE when not applicable.
#define SI_NUMSTATS_LIMIT  (4 * 1024 * 1024)
BOOL SI_NumberStats(HWND hwnd, TT_NUMSTATS *pn);
void SI_FormatNumber(double v, WCHAR *out, int cch);

void SI_CountEol(HWND hwnd, size_t *crlf, size_t *lf, size_t *cr);

// Describes the character at iPos (see CT_CharInfo). Empty at end of text.
void SI_CharInfo(HWND hwnd, int iPos, UINT legacyCP, WCHAR out[128]);

// Repaints SI_INVISIBLE_INDICATOR. Only UTF-8 documents are scanned.
void SI_MarkInvisible(HWND hwnd, BOOL bOn);

// Removes invisible characters from the selection, or from the whole document
// when nothing is selected. Returns the number removed, or -1 for a
// rectangular selection.
int SI_RemoveInvisible(HWND hwnd);

// Replaces U+00A0 and U+3000 with ASCII spaces; same scope and return as above.
int SI_NbspToSpace(HWND hwnd);

BOOL SI_CopyToClipboard(HWND hwnd, LPCWSTR text);

// Selects the next invalid UTF-8 byte after the selection, wrapping around.
// Returns 1 if found, 0 if none, -1 if the document is not UTF-8.
int SI_NextInvalidUtf8(HWND hwnd);

#endif // STATUSINFO_H
