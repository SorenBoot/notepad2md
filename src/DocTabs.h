#pragma once
#include "Edit.h"

typedef struct {
  int caret, anchor, caretSpace, anchorSpace;
} DOCRANGE;

typedef struct {
  int tabWidth, indentWidth, edge, wrapColumn;
  BOOL spaces, tabIndents, wrap;
  BOOL preview, outline;
  int zoom, wrapMode, overtype, width, offset, line, subLine;
  int mode, main, count, foldCount;
  DOCRANGE rectangle, *ranges;
  int *folds;
} DOCVIEW;

typedef struct DOCSTATE {
  struct DOCSTATE *next;
  BY_HANDLE_FILE_INFORMATION baseline, observed;
  BOOL deleted, pending;
  DWORD changeTick;
  struct WATCHDIR *directory;
  UINT number;
  UINT_PTR id;
  sptr_t pointer;
  ULONGLONG revision;
  WCHAR path[MAX_PATH+40], excerpt[128];
  FILEVARS vars;
  BOOL modified, readOnly, plain, converted;
  int encoding, original, confidence, eol, watch;
  size_t crlf, lf, cr;
  ULONGLONG eolRevision, countRevision;
  BOOL counted, marked, invisible;
  WCHAR counts[128];
  struct _editlexer *lexer;
  DOCVIEW view;
} DOCSTATE;

extern DOCSTATE *boundDoc;
extern DOCSTATE *activeDoc, *firstDoc;
extern BOOL docBusy, docFailed;
extern UINT_PTR docGeneration;
void DocInit(void);
void DocShutdown(void);
DOCSTATE *DocFind(UINT_PTR id);
BOOL DocActivate(UINT_PTR id);
BOOL DocCandidate(void);
BOOL DocCommit(BOOL replace);
void DocRollback(void);
void DocRemove(DOCSTATE *doc);
void DocMove(UINT_PTR id,UINT_PTR target);
BOOL DocClose(UINT_PTR id);
void DocRefresh(void);
void DocPainted(void);
void DocLayout(void);
void DocUnbind(void);
BOOL DocDirty(const DOCSTATE *doc);
BOOL DiskRead(LPCWSTR path,BY_HANDLE_FILE_INFORMATION *info);
BOOL DiskEqual(const BY_HANDLE_FILE_INFORMATION *left,const BY_HANDLE_FILE_INFORMATION *right);
DOCSTATE *DocByPath(LPCWSTR path,const BY_HANDLE_FILE_INFORMATION *info);
BOOL OtherWindowOwns(LPCWSTR path);
typedef struct {
  WCHAR path[MAX_PATH], temp[MAX_PATH];
  BY_HANDLE_FILE_INFORMATION expected;
  HANDLE file;
  BOOL current;
  UINT_PTR id;
  ULONGLONG revision;
} DOCWRITE;
BOOL DocPrepare(DOCWRITE *write,LPCWSTR path,BOOL copy,BOOL *decision);
BOOL DocFinish(DOCWRITE *write,BOOL success,BOOL *decision);
BOOL SaveExport(LPCWSTR path,const char *data,DWORD size,BOOL bom);

#define fvCurFile (boundDoc->vars)
#define bPlainTextMode (boundDoc->plain)
#define iEncDetectConfidence (boundDoc->confidence)
#define pLexCurrent (boundDoc->lexer)
