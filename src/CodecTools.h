//=============================================================================
//
//  CodecTools.h — text encode/decode helpers (URL, Base64, escapes, entities,
//  hex bytes, char info, mojibake repair, normalization, digests).
//
//  Pure logic: no Scintilla, no UI. Only kernel32/advapi32.
//
//  Common conventions:
//    - Text is UTF-16 (WCHAR) with an explicit length in WCHARs; len < 0 means
//      the input is NUL-terminated.
//    - Surrogate pairs are handled as one code point everywhere. Lone
//      surrogates never abort a function; how each one treats them is noted.
//    - Text results are malloc'ed and NUL-terminated; *outLen (optional, may
//      be NULL) receives the length without the NUL. Free with CT_Free().
//    - NULL means failure. Functions with an `err` parameter report why
//      (CT_ERR_*); err may be NULL. Functions without one fail only on
//      out-of-memory or an unusable code page.
//    - Code page 0 means the system ANSI code page (GetACP()). Besides
//      Windows code pages, 1200 (UTF-16LE), 1201 (UTF-16BE), 12000 (UTF-32LE)
//      and 12001 (UTF-32BE) are accepted wherever a code page is taken.
//
//=============================================================================

#ifndef CODECTOOLS_H
#define CODECTOOLS_H

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
  CT_OK = 0,
  CT_ERR_NOMEM,        // out of memory, or result would exceed INT_MAX
  CT_ERR_ARG,          // bad argument (NULL input with len > 0, unknown form/alg)
  CT_ERR_CODEPAGE,     // code page not installed / not usable
  CT_ERR_BAD_BASE64,   // character outside both Base64 alphabets, or bad length/padding
  CT_ERR_BINARY,       // decoded bytes look like binary data, not text
  CT_ERR_BAD_HEX,      // character that is not a hex digit or accepted separator/prefix
  CT_ERR_ODD_HEX,      // odd number of hex digits
  CT_ERR_UNMAPPABLE,   // text cannot be encoded losslessly in the given code page
  CT_ERR_INVALID_SEQ,  // bytes are not valid in the given code page (strict decode),
                       // or the text has lone surrogates where they are not allowed
  CT_ERR_UNSUPPORTED   // OS feature missing (NormalizeString, CryptoAPI provider)
};

// Frees any buffer returned by this module. NULL is allowed.
void CT_Free(void *p);

//-----------------------------------------------------------------------------
// URL percent-encoding
//-----------------------------------------------------------------------------

// Encodes text as UTF-8 and percent-escapes it with uppercase hex.
//   component = TRUE : keep only A-Z a-z 0-9 - _ . ~   (encodeURIComponent)
//   component = FALSE: also keep :/?#[]@!$&'()*+,;= and existing %XX triplets,
//                      so a full URL stays usable (encodeURI-like).
// Lone surrogates are encoded as U+FFFD (%EF%BF%BD).
WCHAR *CT_UrlEncode(const WCHAR *s, int len, BOOL component, int *outLen);

// Decodes %XX sequences. Each run of consecutive %XX is collected into bytes:
// a run that is valid UTF-8 is decoded as UTF-8, otherwise with fallbackCP
// (e.g. 936). Invalid % sequences (not followed by two hex digits) are kept
// literally. plusAsSpace turns '+' into ' ' (form encoding).
WCHAR *CT_UrlDecode(const WCHAR *s, int len, BOOL plusAsSpace, UINT fallbackCP,
                    int *outLen);

//-----------------------------------------------------------------------------
// Base64
//-----------------------------------------------------------------------------

// Converts text to bytes in code page cp and Base64-encodes them.
//   urlSafe : use '-' '_' instead of '+' '/' and omit '=' padding (RFC 4648 §5).
//   wrapCols: 0 = one line; > 0 = insert CRLF after every wrapCols characters.
// Characters not representable in cp become that code page's default char
// (usually '?'), as WideCharToMultiByte does.
WCHAR *CT_Base64Encode(const WCHAR *s, int len, UINT cp, BOOL urlSafe,
                       int wrapCols, int *outLen);

// Decodes Base64 and converts the bytes to text. Whitespace is ignored; both
// alphabets ('+/' and '-_') are accepted, padding is optional.
// Byte -> text order:
//   1. UTF-8 BOM, UTF-16LE BOM or UTF-16BE BOM is honored (and stripped);
//   2. if preferCP is 1200/1201 and the bytes form clean UTF-16, use that;
//   3. bytes containing NUL or more than 10% control chars -> CT_ERR_BINARY;
//   4. valid UTF-8 -> UTF-8; otherwise preferCP (lenient).
// Errors: CT_ERR_BAD_BASE64, CT_ERR_BINARY, CT_ERR_CODEPAGE, CT_ERR_NOMEM.
WCHAR *CT_Base64Decode(const WCHAR *s, int len, UINT preferCP, int *outLen,
                       int *err);

//-----------------------------------------------------------------------------
// Unicode escapes
//-----------------------------------------------------------------------------

enum {
  CT_UESC_JS = 0,   // \u4E2D, \uD83D\uDE00 (pairs as two escapes)
  CT_UESC_ES6,      // \u{4E2D}, \u{1F600}
  CT_UESC_PY,       // \u4E2D, \U0001F600
  CT_UESC_HTMLHEX,  // &#x4E2D;, &#x1F600;
  CT_UESC_HTMLDEC   // &#20013;, &#128512;
};

// Escapes every non-ASCII code point (>= U+0080) in the given style; ASCII is
// copied unchanged. Hex digits are uppercase. Lone surrogates are escaped by
// their own value (e.g. \uD800).
WCHAR *CT_UnicodeEscape(const WCHAR *s, int len, int style, int *outLen);

// Decodes \uXXXX (high+low surrogate escapes are paired), \u{1..6 hex},
// \UXXXXXXXX, &#xHEX; and &#DEC; in any mix. Sequences that are malformed,
// out of range, U+0000 or a lone surrogate are left as they are. An escaped
// backslash "\\" is copied through and does not start an escape.
WCHAR *CT_UnicodeUnescape(const WCHAR *s, int len, int *outLen);

//-----------------------------------------------------------------------------
// HTML entities
//-----------------------------------------------------------------------------

// & < > " ' become &amp; &lt; &gt; &quot; &#39;. With nonAsciiToo, every
// code point >= U+0080 also becomes &#xHEX;.
WCHAR *CT_HtmlEncode(const WCHAR *s, int len, BOOL nonAsciiToo, int *outLen);

// Decodes numeric entities (&#DEC; &#xHEX;, terminated by ';') and the 252
// named HTML 4 entities plus &apos;. As in HTML5, &#128;..&#159; map to the
// windows-1252 characters. Unknown or malformed entities stay as they are.
WCHAR *CT_HtmlDecode(const WCHAR *s, int len, int *outLen);

//-----------------------------------------------------------------------------
// C string escapes
//-----------------------------------------------------------------------------

// Escapes \ " ' and \n \r \t \0 \a \b \f \v; other C0 controls and DEL become
// \xNN. Non-ASCII is kept. When a hex digit follows, a control is written as
// 3-digit octal instead (C's \x would swallow that digit); likewise \0 becomes
// \000 before an octal digit.
WCHAR *CT_CEscape(const WCHAR *s, int len, int *outLen);

// Inverse of CT_CEscape, plus \? \e (ESC), \xN / \xNN (1-2 hex digits),
// octal \N..\NNN, \uNNNN (surrogate escapes are paired) and \UNNNNNNNN.
// \xNN produces code point U+00NN (not a raw byte). Unknown or malformed
// escapes are kept as they are.
WCHAR *CT_CUnescape(const WCHAR *s, int len, int *outLen);

//-----------------------------------------------------------------------------
// Hex bytes
//-----------------------------------------------------------------------------

// Text -> bytes in cp -> uppercase hex, "E4 B8 AD" when spaced, else "E4B8AD".
// Unrepresentable characters become the code page's default char.
WCHAR *CT_TextToHex(const WCHAR *s, int len, UINT cp, BOOL spaced, int *outLen);

// Hex -> bytes -> text in cp (lenient decode). Accepts whitespace, ',' and ';'
// as separators and "0x"/"0X"/"\x" prefixes at the start of a token.
// Errors: CT_ERR_BAD_HEX, CT_ERR_ODD_HEX, CT_ERR_CODEPAGE, CT_ERR_NOMEM.
WCHAR *CT_HexToText(const WCHAR *s, int len, UINT cp, int *outLen, int *err);

//-----------------------------------------------------------------------------
// Character info
//-----------------------------------------------------------------------------

// Writes a one-line description of a code point into out (always
// NUL-terminated) and returns its length, e.g.
//   "U+4E2D  中  UTF-8: E4 B8 AD  GBK: D6 D0"
//   "U+0009  TAB  UTF-8: 09  GBK: 09"
// Controls and invisible chars show a name instead of the glyph (TAB, NBSP,
// ZWSP, BOM/ZWNBSP, ...). The legacy part is omitted when the char is not
// representable in legacyCP, or when legacyCP is UTF-8/UTF-16/UTF-32.
// Legacy names: 936 GBK, 950 Big5, 932 Shift-JIS, 949 EUC-KR, 54936 GB18030,
// otherwise "CPnnn".
int CT_CharInfo(UINT32 codepoint, UINT legacyCP, WCHAR out[128]);

//-----------------------------------------------------------------------------
// Mojibake repair
//-----------------------------------------------------------------------------

// Re-encodes the text with wrongCP (must round-trip losslessly) and decodes
// the bytes strictly with rightCP.
// Errors: CT_ERR_UNMAPPABLE (text is not exactly wrongCP output),
//         CT_ERR_INVALID_SEQ (bytes are not valid rightCP), CT_ERR_CODEPAGE,
//         CT_ERR_NOMEM.
WCHAR *CT_RepairMojibake(const WCHAR *s, int len, UINT wrongCP, UINT rightCP,
                         int *outLen, int *err);

// Tries the pairs 936->65001, 65001->936, 1252->65001, 1252->936,
// 950->65001, 932->65001, 936->950, 1252->1251, 437->65001 and picks the one
// whose result scores clearly more plausible than the input (common CJK and
// letters up; PUA, controls, U+FFFD, rare symbols and script mixing down).
// Returns FALSE when no candidate is convincingly better. Long texts are
// judged on a prefix of about 8K chars.
BOOL CT_SuggestMojibakeRepair(const WCHAR *s, int len, UINT *wrongCP,
                              UINT *rightCP);

//-----------------------------------------------------------------------------
// Unicode normalization
//-----------------------------------------------------------------------------

enum {
  CT_NFC  = 1,   // values equal the Win32 NORM_FORM constants
  CT_NFD  = 2,
  CT_NFKC = 5,
  CT_NFKD = 6
};

// NormalizeString, loaded at run time from kernel32 or (Windows 7)
// %SystemRoot%\System32\Normaliz.dll.
// Errors: CT_ERR_UNSUPPORTED (API not available), CT_ERR_INVALID_SEQ (lone
//         surrogates or other invalid UTF-16), CT_ERR_ARG, CT_ERR_NOMEM.
WCHAR *CT_Normalize(const WCHAR *s, int len, int form, int *outLen, int *err);

//-----------------------------------------------------------------------------
// Digests
//-----------------------------------------------------------------------------

enum {
  CT_MD5 = 0,
  CT_SHA1,
  CT_SHA256
};

// Hashes data with CryptoAPI (PROV_RSA_AES, CRYPT_VERIFYCONTEXT) and writes
// lowercase hex into hexOut (32/40/64 chars + NUL). Returns FALSE on failure,
// leaving hexOut empty.
BOOL CT_Digest(const BYTE *data, size_t len, int alg, char hexOut[65]);

// Converts text to bytes in cp (no BOM), then CT_Digest.
BOOL CT_DigestText(const WCHAR *s, int len, UINT cp, int alg, char hexOut[65]);

#ifdef __cplusplus
}
#endif

#endif // CODECTOOLS_H
