#ifndef MDPREVIEW_ENCODING_H
#define MDPREVIEW_ENCODING_H

#include <windows.h>
#include <stddef.h>

typedef enum {
    ENC_KIND_CODEPAGE,
    ENC_KIND_UTF8,
    ENC_KIND_UTF16LE,
    ENC_KIND_UTF16BE,
    ENC_KIND_UTF32LE,
    ENC_KIND_UTF32BE,
    ENC_KIND_BINARY
} ENC_KIND;

typedef struct {
    ENC_KIND kind;
    UINT codePage;
    BOOL hasBom;
    int bomLen;
    int confidence;
    BOOL pureAscii;
} ENC_RESULT;

void    Enc_Detect(const BYTE *data, size_t len, ENC_RESULT *r);
/* Returns offset of the first invalid UTF-8 byte at or after start, or -1. */
int     Enc_FindInvalidUtf8(const BYTE *data, size_t len, size_t start);
void    Enc_CountEol(const BYTE *data, size_t len, size_t *crlf, size_t *lf, size_t *cr);
/* TRUE for file types whose in-file charset declarations (meta/coding tags) should be honored. */
BOOL    Enc_ExtensionHonorsTags(LPCWSTR ext);
LPCWSTR Enc_KindName(const ENC_RESULT *r);

#endif
