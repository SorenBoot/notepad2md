#ifndef LOADGUARD_H
#define LOADGUARD_H

#include <windows.h>

/* There is no product file-size cap. 1 GiB only switches to plain text mode.
   The only hard ceiling is Scintilla's 32-bit document position: a document
   must fit in `int` bytes, with one byte of margin. */
#define LG_PLAINTEXT_THRESHOLD  (1024ULL * 1024 * 1024)   /* > 1 GiB -> plain text */
#define LG_EDITOR_MAX_DOC       ((ULONGLONG)2147483647 - 1) /* INT_MAX - 1 */

/* Technical limit: the converted UTF-8 document cannot be represented by
   Scintilla 2.24, which uses int positions. Not a product file-size limit. */
BOOL LG_DocTooLarge(ULONGLONG cbDoc);

/* > 1 GiB -> the caller asks the user and enters plain text mode. */
BOOL LG_NeedsPlainText(ULONGLONG cbFile);

/* out = a * b + extra, failing instead of wrapping when out would exceed limit. */
BOOL LG_MulAdd(ULONGLONG a, ULONGLONG b, ULONGLONG extra, ULONGLONG limit, ULONGLONG *out);

/* Trailing bytes that do not form a whole UTF-16 (unit 2) or UTF-32 (unit 4) unit. */
int LG_IncompleteTail(ULONGLONG cbBytes, int iUnit);

/* Human readable size for dialogs (KB / MB / GB). */
void LG_FormatSize(ULONGLONG cb, WCHAR *psz, int cch);

#endif
