#include <windows.h>
#include <stdlib.h>
#include <shlwapi.h>
#include <objbase.h>
#include "scintilla.h"
#include "edit.h"
#include "styles.h"
#include "DocTabs.h"
#include "dialogs.h"
#include "resource.h"

extern EDITLEXER lexDefault;
static DOCSTATE initial = { .id = 1, .confidence = 100, .lexer = &lexDefault };
DOCSTATE *boundDoc = &initial;
DOCSTATE *firstDoc = &initial, *activeDoc = &initial;
BOOL docBusy, docFailed;
UINT_PTR docGeneration;
static UINT_PTR nextId = 1;
static DOCSTATE *candidate;
extern HWND hwndEdit, hwndMain;
extern DWORD dwLastIOError;

#define Sci(message, arg, value) SendMessage(hwndEdit, SCI_##message, (WPARAM)(arg), (LPARAM)(value))

BOOL DocDirty(const DOCSTATE *doc)
{
  return doc->modified || doc->converted || doc->encoding != doc->original;
}

BOOL DiskRead(LPCWSTR path,BY_HANDLE_FILE_INFORMATION *info)
{
  *info = (BY_HANDLE_FILE_INFORMATION){0};
  HANDLE file = CreateFileW(path,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                            NULL,OPEN_EXISTING,0,NULL);
  if (file == INVALID_HANDLE_VALUE) {
    DWORD error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
  }
  BOOL ok = GetFileInformationByHandle(file,info);
  CloseHandle(file);
  return ok;
}

static BOOL DiskIdentity(const BY_HANDLE_FILE_INFORMATION *left,const BY_HANDLE_FILE_INFORMATION *right)
{
  return left->dwVolumeSerialNumber == right->dwVolumeSerialNumber &&
    left->nFileIndexHigh == right->nFileIndexHigh && left->nFileIndexLow == right->nFileIndexLow;
}

BOOL DiskEqual(const BY_HANDLE_FILE_INFORMATION *left,const BY_HANDLE_FILE_INFORMATION *right)
{
  return !!left->dwFileAttributes == !!right->dwFileAttributes && DiskIdentity(left,right) &&
    left->nFileSizeHigh == right->nFileSizeHigh && left->nFileSizeLow == right->nFileSizeLow &&
    !CompareFileTime(&left->ftLastWriteTime,&right->ftLastWriteTime);
}

DOCSTATE *DocByPath(LPCWSTR path,const BY_HANDLE_FILE_INFORMATION *info)
{
  for (DOCSTATE *doc = firstDoc; doc; doc = doc->next) {
    if (!doc->path[0]) continue;
    if (!lstrcmpiW(path,doc->path)) return doc;
    BY_HANDLE_FILE_INFORMATION other;
    if (info->dwFileAttributes && DiskRead(doc->path,&other) && DiskIdentity(info,&other)) return doc;
  }
  return NULL;
}

BOOL DocPrepare(DOCWRITE *output,LPCWSTR path,BOOL copy,BOOL *decision)
{
  *decision = FALSE;
  if (docFailed || activeDoc != boundDoc || activeDoc->pointer != Sci(GETDOCPOINTER,0,0)) return FALSE;
  DWORD length = GetFullPathNameW(path,MAX_PATH,output->path,NULL);
  if (!length || length >= MAX_PATH || !DiskRead(output->path,&output->expected)) {
    dwLastIOError = GetLastError();
    return FALSE;
  }
  output->id = activeDoc->id;
  output->revision = activeDoc->revision;
  DOCSTATE *owner = DocByPath(output->path,&output->expected);
  output->current = !copy && !lstrcmpiW(output->path,activeDoc->path);
  if (!output->current && (owner || OtherWindowOwns(output->path))) {
    MsgBox(MBWARN,IDS_TARGET_OPEN,path);
    *decision = TRUE;
    return FALSE;
  }
  if (output->expected.dwFileAttributes & FILE_ATTRIBUTE_READONLY) {
    dwLastIOError = ERROR_ACCESS_DENIED;
    return FALSE;
  }
  if (!output->current && output->expected.dwFileAttributes && MsgBox(MBYESNO,IDS_CONFIRM_REPLACE,output->path) != IDYES) {
    *decision = TRUE;
    return FALSE;
  }
  if (output->current) output->expected = activeDoc->baseline;
  GUID guid;
  WCHAR name[48];
  if (FAILED(CoCreateGuid(&guid))) return FALSE;
  StringFromGUID2(&guid,name,sizeof(name)/sizeof(name[0]));
  lstrcatW(name,L".tmp");
  lstrcpyW(output->temp,output->path);
  PathRemoveFileSpecW(output->temp);
  if (!PathAppendW(output->temp,name)) return FALSE;
  output->file = CreateFileW(output->temp,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
  if (output->file == INVALID_HANDLE_VALUE) dwLastIOError = GetLastError();
  return output->file != INVALID_HANDLE_VALUE;
}

static BOOL CommitFile(DOCWRITE *output,BOOL *decision)
{
  WCHAR key[MAX_PATH], lockName[64];
  lstrcpyW(key,output->path);
  CharUpperBuffW(key,lstrlenW(key));
  DWORD hash = 0;
  for (LPCWSTR current = key; *current; ++current) hash = hash*31 + *current;
  wsprintfW(lockName,L"Local\\notepad2md-save-%08X",hash);
  for (;;) {
    if (!output->current && OtherWindowOwns(output->path)) {
      MsgBox(MBWARN,IDS_TARGET_OPEN,output->path);
      *decision = TRUE;
      return FALSE;
    }
    if (activeDoc->id != output->id || activeDoc->revision != output->revision ||
        activeDoc->pointer != Sci(GETDOCPOINTER,0,0)) return FALSE;
    HANDLE mutex = CreateMutexW(NULL,FALSE,lockName);
    if (!mutex) return FALSE;
    DWORD wait = WaitForSingleObject(mutex,INFINITE);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
      CloseHandle(mutex);
      return FALSE;
    }
    BY_HANDLE_FILE_INFORMATION actual;
    BOOL known = DiskRead(output->path,&actual);
    BOOL conflict = known && !DiskEqual(&actual,&output->expected);
    BOOL moved = FALSE, verified = FALSE;
    if (known && !conflict && !(actual.dwFileAttributes & FILE_ATTRIBUTE_READONLY)) {
      DWORD flags = actual.dwFileAttributes ? MOVEFILE_REPLACE_EXISTING : 0;
      moved = MoveFileExW(output->temp,output->path,flags|MOVEFILE_WRITE_THROUGH);
      if (!moved) dwLastIOError = GetLastError();
      verified = moved && DiskRead(output->path,&actual) && actual.dwFileAttributes;
      if (verified) output->expected = actual;
    }
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    if (moved && !verified) {
      MsgBox(MBWARN,IDS_DISK_UNKNOWN,output->path);
      *decision = TRUE;
    }
    if (!conflict) return verified;
    DOCSTATE *owner = DocByPath(output->path,&actual);
    if (owner && (!output->current || owner != activeDoc)) {
      MsgBox(MBWARN,IDS_TARGET_OPEN,output->path);
      *decision = TRUE;
      return FALSE;
    }
    int answer = MsgBox(MBYESNOCANCEL,IDS_DISK_CONFLICT,output->path);
    if (answer != IDYES) {
      *decision = answer == IDNO ? 3 : TRUE;
      return FALSE;
    }
    output->expected = actual;
  }
}

BOOL DocFinish(DOCWRITE *output,BOOL success,BOOL *decision)
{
  if (success && CommitFile(output,decision)) return TRUE;
  DeleteFileW(output->temp);
  return FALSE;
}

BOOL SaveExport(LPCWSTR path,const char *data,DWORD size,BOOL bom)
{
  WCHAR target[MAX_PATH];
  lstrcpyW(target,path);
  OPENFILENAMEW dialog = { .lStructSize = sizeof(dialog), .hwndOwner = hwndMain,
    .lpstrFile = target, .nMaxFile = MAX_PATH, .lpstrDefExt = bom ? L"txt" : L"html",
    .Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY };
  do {
    DOCWRITE output;
    BOOL decision;
    if (!DocPrepare(&output,target,TRUE,&decision)) {
      if (!decision) MsgBox(MBWARN,IDS_ERR_SAVEFILE,target);
      return FALSE;
    }
    DWORD written;
    BOOL ok = !bom || (WriteFile(output.file,"\xEF\xBB\xBF",3,&written,NULL) && written == 3);
    ok = ok && WriteFile(output.file,data,size,&written,NULL) && written == size && FlushFileBuffers(output.file);
    if (!ok) dwLastIOError = GetLastError();
    ok = CloseHandle(output.file) && ok;
    if (DocFinish(&output,ok,&decision)) return TRUE;
    if (!decision) MsgBox(MBWARN,IDS_ERR_SAVEFILE,target);
    if (decision != 3) return FALSE;
  } while (GetSaveFileNameW(&dialog));
  return FALSE;
}

void DocInit(void)
{
  initial.number = 1;
  initial.pointer = Sci(GETDOCPOINTER,0,0);
  Sci(ADDREFDOCUMENT,0,initial.pointer);
}

DOCSTATE *DocFind(UINT_PTR id)
{
  for (DOCSTATE *doc = firstDoc; doc; doc = doc->next)
    if (doc->id == id) return doc;
  return NULL;
}

static void ReleaseDoc(DOCSTATE *doc)
{
  Sci(RELEASEDOCUMENT,0,doc->pointer);
  free(doc->view.ranges);
  free(doc->view.folds);
  if (doc != &initial) free(doc);
}

void DocMove(UINT_PTR id,UINT_PTR target)
{
  DOCSTATE *doc = DocFind(id);
  DOCSTATE *destination = DocFind(target);
  if (!doc || !destination || doc == destination) return;
  DOCSTATE **slot = &firstDoc;
  BOOL after = TRUE;
  while (*slot != doc) {
    if (*slot == destination) after = FALSE;
    slot = &(*slot)->next;
  }
  *slot = doc->next;
  slot = &firstDoc;
  while (*slot != destination) slot = &(*slot)->next;
  if (after) slot = &destination->next;
  doc->next = *slot;
  *slot = doc;
}

void DocRemove(DOCSTATE *doc)
{
  DOCSTATE **slot = &firstDoc;
  while (*slot != doc) slot = &(*slot)->next;
  *slot = doc->next;
  ReleaseDoc(doc);
}

void DocShutdown(void)
{
  while (firstDoc) DocRemove(firstDoc);
  if (candidate) ReleaseDoc(candidate);
  boundDoc = activeDoc = &initial;
}

static BOOL Capture(void)
{
  DOCVIEW *view = &activeDoc->view;
  int count = Sci(GETSELECTIONS,0,0);
  DOCRANGE *ranges = realloc(view->ranges,count * sizeof(*ranges));
  if (!ranges) return FALSE;
  view->ranges = ranges;
  view->count = count;
  view->main = Sci(GETMAINSELECTION,0,0);
  view->mode = Sci(GETSELECTIONMODE,0,0);
  for (int index = 0; index < count; ++index) {
    ranges[index] = (DOCRANGE){ Sci(GETSELECTIONNCARET,index,0), Sci(GETSELECTIONNANCHOR,index,0),
      Sci(GETSELECTIONNCARETVIRTUALSPACE,index,0), Sci(GETSELECTIONNANCHORVIRTUALSPACE,index,0) };
  }
  view->rectangle = (DOCRANGE){ Sci(GETRECTANGULARSELECTIONCARET,0,0), Sci(GETRECTANGULARSELECTIONANCHOR,0,0),
    Sci(GETRECTANGULARSELECTIONCARETVIRTUALSPACE,0,0), Sci(GETRECTANGULARSELECTIONANCHORVIRTUALSPACE,0,0) };
  int top = Sci(GETFIRSTVISIBLELINE,0,0);
  view->line = Sci(DOCLINEFROMVISIBLE,top,0);
  view->subLine = top - Sci(VISIBLEFROMDOCLINE,view->line,0);
  view->offset = Sci(GETXOFFSET,0,0);
  view->width = Sci(GETSCROLLWIDTH,0,0);
  view->wrapMode = Sci(GETWRAPMODE,0,0);
  view->zoom = Sci(GETZOOM,0,0);
  view->overtype = Sci(GETOVERTYPE,0,0);
  view->foldCount = 0;
  int capacity = 0;
  for (int line = Sci(CONTRACTEDFOLDNEXT,0,0); line >= 0; line = Sci(CONTRACTEDFOLDNEXT,line+1,0)) {
    if (view->foldCount == capacity) {
      capacity = capacity ? capacity * 2 : 16;
      int *folds = realloc(view->folds,capacity * sizeof(int));
      if (!folds) return FALSE;
      view->folds = folds;
    }
    view->folds[view->foldCount++] = line;
  }
  activeDoc->modified = Sci(GETMODIFY,0,0);
  return TRUE;
}

static UINT_PTR wrapGeneration;

void DocPainted(void)
{
  if (!wrapGeneration || wrapGeneration != docGeneration) return;
  wrapGeneration = 0;
  const DOCVIEW *view = &boundDoc->view;
  int top = Sci(GETFIRSTVISIBLELINE,0,0);
  if (Sci(DOCLINEFROMVISIBLE,top,0) != view->line || top != Sci(VISIBLEFROMDOCLINE,view->line,0)) return;
  int height = Sci(WRAPCOUNT,view->line,0);
  Sci(SETFIRSTVISIBLELINE,top+min(height-1,view->subLine),0);
}

static void Restore(void)
{
  const DOCVIEW *view = &boundDoc->view;
  Style_ApplyView(hwndEdit,boundDoc->lexer);
  DocLayout();
  Sci(SETWRAPMODE,view->wrapMode,0);
  Sci(SETZOOM,view->zoom,0);
  Sci(SETOVERTYPE,view->overtype,0);
  Sci(SETTABINDENTS,view->tabIndents,0);
  Sci(SETEDGECOLUMN,view->edge,0);
  Sci(SETSCROLLWIDTH,view->width,0);
  for (int index = view->foldCount; index > 0; --index)
    Sci(TOGGLEFOLD,view->folds[index-1],0);
  Sci(SETSEL,0,0);
  if (view->mode != SC_SEL_STREAM) Sci(SETSELECTIONMODE,view->mode,0);
  if (view->mode == SC_SEL_RECTANGLE || view->mode == SC_SEL_THIN) {
    Sci(SETRECTANGULARSELECTIONANCHOR,view->rectangle.anchor,0);
    Sci(SETRECTANGULARSELECTIONCARET,view->rectangle.caret,0);
    Sci(SETRECTANGULARSELECTIONANCHORVIRTUALSPACE,view->rectangle.anchorSpace,0);
    Sci(SETRECTANGULARSELECTIONCARETVIRTUALSPACE,view->rectangle.caretSpace,0);
  } else {
    for (int index = 0; index < view->count; ++index) {
      DOCRANGE range = view->ranges[index];
      SendMessage(hwndEdit,index ? SCI_ADDSELECTION : SCI_SETSELECTION,range.caret,range.anchor);
      Sci(SETSELECTIONNCARETVIRTUALSPACE,index,range.caretSpace);
      Sci(SETSELECTIONNANCHORVIRTUALSPACE,index,range.anchorSpace);
    }
    Sci(SETMAINSELECTION,view->main,0);
  }
  int last = Sci(GETLINECOUNT,0,0)-1;
  Sci(SETFIRSTVISIBLELINE,Sci(VISIBLEFROMDOCLINE,min(last,view->line),0),0);
  if (view->wrapMode && view->subLine) wrapGeneration = docGeneration;
  Sci(SETXOFFSET,view->offset,0);
  boundDoc->modified = Sci(GETMODIFY,0,0);
}

static BOOL Bind(DOCSTATE *doc)
{
  DocUnbind();
  ++docGeneration;
  Sci(SETSTATUS,SC_STATUS_OK,0);
  Sci(SETDOCPOINTER,0,doc->pointer);
  if (Sci(GETDOCPOINTER,0,0) != doc->pointer) return FALSE;
  boundDoc = doc;
  return Sci(GETSTATUS,0,0) == SC_STATUS_OK;
}

void DocRollback(void)
{
  if (!Bind(activeDoc)) {
    docFailed = TRUE;
    Sci(SETREADONLY,TRUE,0);
    EnableWindow(hwndEdit,FALSE);
    MessageBoxW(hwndMain,L"无法恢复文档。已停止编辑和保存。",L"notepad2md",MB_ICONERROR);
    return;
  }
  Restore();
  if (candidate) ReleaseDoc(candidate);
  candidate = NULL;
  DocRefresh();
}

BOOL DocActivate(UINT_PTR id)
{
  DOCSTATE *target = DocFind(id);
  if (!target || docFailed) return FALSE;
  if (target == activeDoc) return TRUE;
  if (!Capture()) return FALSE;
  if (!Bind(target)) {
    DocRollback();
    return FALSE;
  }
  activeDoc = target;
  Restore();
  DocRefresh();
  return TRUE;
}

BOOL DocCandidate(void)
{
  if (docFailed || !Capture()) return FALSE;
  candidate = calloc(1,sizeof(*candidate));
  if (!candidate) return FALSE;
  candidate->pointer = Sci(CREATEDOCUMENT,0,0);
  if (!candidate->pointer) {
    free(candidate);
    candidate = NULL;
    return FALSE;
  }
  candidate->id = ++nextId;
  candidate->lexer = &lexDefault;
  candidate->confidence = 100;
  candidate->watch = activeDoc->watch;
  if (!Bind(candidate)) {
    DocRollback();
    return FALSE;
  }
  Sci(SETOVERTYPE,0,0);
  Sci(SETZOOM,0,0);
  Sci(SETXOFFSET,0,0);
  Sci(SETSCROLLWIDTH,2000,0);
  return TRUE;
}

static void AlignRange(DOCRANGE *range)
{
  if (range->caret > 0) range->caret = Sci(POSITIONAFTER,range->caret-1,0);
  if (range->anchor > 0) range->anchor = Sci(POSITIONAFTER,range->anchor-1,0);
}

BOOL DocCommit(BOOL replace)
{
  if (Sci(GETSTATUS,0,0) || Sci(GETDOCPOINTER,0,0) != candidate->pointer) {
    DocRollback();
    return FALSE;
  }
  DOCSTATE **slot = &firstDoc;
  while (*slot && (!replace || *slot != activeDoc)) slot = &(*slot)->next;
  if (replace) {
    candidate->id = activeDoc->id;
    candidate->revision = activeDoc->revision + 1;
    candidate->next = activeDoc->next;
    DOCVIEW *view = &activeDoc->view;
    candidate->view.preview = view->preview;
    candidate->view.outline = view->outline;
    candidate->view.ranges = view->ranges;
    view->ranges = NULL;
    candidate->view.count = view->count;
    candidate->view.mode = view->mode;
    candidate->view.main = view->main;
    candidate->view.rectangle = view->rectangle;
    if (view->mode == SC_SEL_RECTANGLE || view->mode == SC_SEL_THIN)
      AlignRange(&candidate->view.rectangle);
    for (int index = 0; index < view->count; ++index)
      AlignRange(&candidate->view.ranges[index]);
    candidate->view.line = view->line;
    candidate->view.subLine = view->subLine;
    candidate->view.offset = view->offset;
    candidate->view.width = view->width;
    candidate->view.zoom = view->zoom;
    candidate->view.overtype = view->overtype;
    candidate->view.wrapMode = Sci(GETWRAPMODE,0,0);
    ReleaseDoc(activeDoc);
  }
  *slot = activeDoc = candidate;
  candidate = NULL;
  if (replace) Restore();
  if (!replace) DocLayout();
  activeDoc->modified = Sci(GETMODIFY,0,0);
  DocRefresh();
  return TRUE;
}
