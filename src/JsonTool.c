#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlwapi.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "Scintilla.h"
#include "SciLexer.h"
#include "Edit.h"
#include "DocTabs.h"
#include "Helpers.h"
#include "Encoding.h"
#include "Format.h"
#include "FormatCmd.h"
#include "JsonTool.h"
#include "resource.h"

#define JSci(window, message, argument, value) SendMessage(window,SCI_##message,(WPARAM)(argument),(LPARAM)(value))
#define J_HISTORY 32

typedef struct { WCHAR *text; int length; } JTEXT;
typedef struct { int node, top, height, valueTop, valueHeight; JTEXT key, value; } JROW;
typedef struct {
  FMTRESULT left, right;
  BOOL leftDirty, rightDirty, changed, valid, compact, code;
  int indent, selected, folds;
  BYTE *collapsed;
  UINT_PTR target;
  ULONGLONG revision;
  int rangeStart, rangeEnd;
  UINT codepage;
} JSNAPSHOT;

static struct {
  HWND window, owner, editor, left, right, grid, cell;
  HFONT font, mono, bold;
  int dpi, indent, selected, scroll, rowCount, height, keyWidth, step, cellNode;
  BOOL updating, selecting, leftDirty, rightDirty, changed, valid, compact, code, codeDirty, cellKey;
  FMTRESULT data;
  FMTJSON tree;
  BYTE *collapsed;
  JROW *rows;
  JSNAPSHOT undo[J_HISTORY], redo[J_HISTORY];
  int undoCount, redoCount;
  DWORD editTick;
  HWND editWindow;
  UINT_PTR target;
  ULONGLONG revision;
  int rangeStart, rangeEnd;
  UINT codepage;
  WCHAR title[128], search[256];
} json;

static void JLayout(void);
static void JRows(void);
static void JStatus(UINT message);
static void JCommand(int command);
static BOOL JCommitCell(void);
static void JSelect(int node, BOOL link);

static int JScale(int pixels) { return MulDiv(pixels,json.dpi,96); }

static const WCHAR *JText(UINT resource)
{
  static WCHAR buffers[8][512];
  static int next;
  WCHAR *text = buffers[next++ % COUNTOF(buffers)];
  LoadStringW(g_hInstance,resource,text,COUNTOF(buffers[0]));
  return text;
}

static void JTell(UINT resource)
{
  MessageBoxW(GetActiveWindow(),JText(resource),json.title,MB_OK | MB_ICONINFORMATION);
}

static BOOL JConfirm(UINT resource)
{
  return MessageBoxW(json.window,JText(resource),json.title,
    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
}

static FMTRESULT JRead(HWND editor)
{
  FMTRESULT text = { .cb = (int)JSci(editor,GETLENGTH,0,0) };
  text.p = malloc((size_t)text.cb + 1);
  if (text.p) JSci(editor,GETTEXT,text.cb+1,text.p);
  return text;
}

static void JSet(HWND editor, const char *text, int length)
{
  const BOOL updating = json.updating;
  json.updating = TRUE;
  JSci(editor,SETTARGETSTART,0,0);
  JSci(editor,SETTARGETEND,JSci(editor,GETLENGTH,0,0),0);
  JSci(editor,REPLACETARGET,length,length ? text : "");
  json.updating = updating;
}

static FMTSTYLE JStyle(void)
{
  return (FMTSTYLE){"\n",json.indent == 2 ? FMT_INDENT_TAB : json.indent == 1 ? 4 : 2};
}

static void JReport(HWND editor, const FMTERR *error)
{
  WCHAR message[768];
  const int position = min(error->iPos,(int)JSci(editor,GETLENGTH,0,0));
  const int line = (int)JSci(editor,LINEFROMPOSITION,position,0);
  const int column = (int)JSci(editor,GETCOLUMN,position,0);
  _snwprintf(message,COUNTOF(message),JText(IDS_JSON_ERROR),JText(FormatErrMsgId(error->iCode)),line+1,column+1);
  SetDlgItemTextW(json.window,IDJ_STATUS,message);
  JSci(editor,SETSEL,position,JSci(editor,POSITIONAFTER,position,0));
  SetFocus(editor);
  if (editor == json.left) json.valid = FALSE;
}

static BOOL JParse(const char *text, int length, BOOL compact, FMTRESULT *output, FMTJSON *tree, FMTERR *error)
{
  const FMTSTYLE style = JStyle();
  const int invalid = Enc_FindInvalidUtf8((const BYTE *)text,(size_t)length,0);
  if (invalid >= 0) {
    *error = (FMTERR){invalid,FMT_E_UNEXPECTED_CHAR};
    *output = (FMTRESULT){0};
    if (tree) *tree = (FMTJSON){0};
    return FALSE;
  }
  return Fmt_JsonStrict(text,length,&style,compact,output,tree,error);
}

static BOOL JValidate(HWND editor)
{
  FMTRESULT input = JRead(editor), output = {0};
  FMTERR error;
  if (!input.p) { JTell(IDS_FMT_ERR_NOMEM); return FALSE; }
  const BOOL ok = JParse(input.p,input.cb,FALSE,&output,NULL,&error);
  free(input.p);
  Fmt_ResultFree(&output);
  if (!ok) { JReport(editor,&error); return FALSE; }
  if (editor == json.left) json.valid = TRUE;
  return TRUE;
}

static JTEXT JWide(const char *text, int length)
{
  JTEXT wide = { .text = malloc(((size_t)length+1)*sizeof(WCHAR)) };
  if (!wide.text) return wide;
  wide.length = MultiByteToWideChar(CP_UTF8,0,text,length,wide.text,length);
  wide.text[wide.length] = 0;
  return wide;
}

static FMTRESULT JUtf8(const WCHAR *text, int length, UINT codepage)
{
  BOOL lost = FALSE;
  const UINT page = codepage ? codepage : GetACP();
  const DWORD flags = page == CP_UTF8 ? WC_ERR_INVALID_CHARS : WC_NO_BEST_FIT_CHARS;
  BOOL *used = page == CP_UTF8 ? NULL : &lost;
  FMTRESULT result = { .cb = length ? WideCharToMultiByte(page,flags,text,length,NULL,0,NULL,used) : 0 };
  if (lost || (length && !result.cb)) return (FMTRESULT){0};
  result.p = malloc((size_t)result.cb+1);
  if (!result.p) return result;
  if (length) WideCharToMultiByte(page,flags,text,length,result.p,result.cb,NULL,used);
  result.p[result.cb] = 0;
  return result;
}

static int JHex(WCHAR character)
{
  if (character >= '0' && character <= '9') return character-'0';
  if (character >= 'a' && character <= 'f') return character-'a'+10;
  return character-'A'+10;
}

static JTEXT JDecode(const char *raw, int length)
{
  JTEXT value = JWide(raw+1,length-2);
  if (!value.text) return value;
  int output = 0;
  for (int index = 0; index < value.length; ++index) {
    if (value.text[index] != '\\') { value.text[output++] = value.text[index]; continue; }
    const WCHAR escape = value.text[++index];
    if (escape == 'u') {
      WCHAR character = 0;
      for (int digit = 0; digit < 4; ++digit) character = (WCHAR)(character*16+JHex(value.text[++index]));
      value.text[output++] = character;
      continue;
    }
    static const WCHAR escapes[] = L"bfnrt";
    const WCHAR *match = wcschr(escapes,escape);
    value.text[output++] = match ? L"\b\f\n\r\t"[match-escapes] : escape;
  }
  value.text[output] = 0;
  value.length = output;
  return value;
}

static FMTRESULT JQuote(const char *text, int length)
{
  FMTRESULT quoted = { .p = malloc((size_t)length*6+3) };
  if (!quoted.p) return quoted;
  quoted.p[quoted.cb++] = '"';
  for (int index = 0; index < length; ++index) {
    const unsigned char character = (unsigned char)text[index];
    if (character == '"' || character == '\\') {
      quoted.p[quoted.cb++] = '\\';
      quoted.p[quoted.cb++] = (char)character;
      continue;
    }
    static const char controls[] = "\b\f\n\r\t";
    const char *control = character ? strchr(controls,character) : NULL;
    if (control) {
      quoted.p[quoted.cb++] = '\\';
      quoted.p[quoted.cb++] = "bfnrt"[control-controls];
      continue;
    }
    if (character < 0x20) {
      quoted.cb += sprintf(quoted.p+quoted.cb,"\\u%04x",character);
      continue;
    }
    quoted.p[quoted.cb++] = (char)character;
  }
  quoted.p[quoted.cb++] = '"';
  quoted.p[quoted.cb] = 0;
  return quoted;
}

static JTEXT JNodeText(int slot, BOOL key)
{
  const FMTJSONNODE *node = &json.tree.nodes[slot];
  if (key && !slot) return JWide("$",1);
  if (key && !node->keyLen) {
    char index[32];
    const int length = snprintf(index,sizeof(index),"[%d]",node->index);
    return JWide(index,length);
  }
  if (key) return JDecode(json.data.p+node->start,node->keyLen);
  if (node->type == JSON_STRING) return JDecode(json.data.p+node->value,node->end-node->value);
  if (node->type < JSON_OBJECT) return JWide(json.data.p+node->value,node->end-node->value);
  char summary[32];
  const int length = snprintf(summary,sizeof(summary),node->type == JSON_OBJECT ? "{%d}" : "[%d]",node->children);
  return JWide(summary,length);
}

static JTEXT JPath(int slot)
{
  int ancestors[FMT_MAX_DEPTH+2], count = 0, length = 1;
  for (int node = slot; node > 0; node = json.tree.nodes[node].parent) {
    ancestors[count++] = node;
    length += json.tree.nodes[node].keyLen+32;
  }
  char *path = malloc((size_t)length+1);
  if (!path) return (JTEXT){0};
  int output = 0;
  path[output++] = '$';
  for (int index = count-1; index >= 0; --index) {
    const FMTJSONNODE *node = &json.tree.nodes[ancestors[index]];
    if (!node->keyLen) { output += sprintf(path+output,"[%d]",node->index); continue; }
    path[output++] = '[';
    memcpy(path+output,json.data.p+node->start,(size_t)node->keyLen);
    output += node->keyLen;
    path[output++] = ']';
  }
  JTEXT wide = JWide(path,output);
  free(path);
  return wide;
}

static void JFreeRows(void)
{
  for (int index = 0; index < json.rowCount; ++index) {
    free(json.rows[index].key.text);
    free(json.rows[index].value.text);
  }
  free(json.rows);
  json.rows = NULL;
  json.rowCount = 0;
}

static void JFreeSnapshot(JSNAPSHOT *snapshot)
{
  free(snapshot->left.p);
  free(snapshot->right.p);
  free(snapshot->collapsed);
  *snapshot = (JSNAPSHOT){0};
}

static BOOL JSnapshot(JSNAPSHOT *snapshot)
{
  *snapshot = (JSNAPSHOT){ .left = JRead(json.left), .right = JRead(json.right),
    .leftDirty = json.leftDirty, .rightDirty = json.rightDirty, .changed = json.changed,
    .valid = json.valid, .compact = json.compact, .code = json.code, .indent = json.indent,
    .selected = json.selected, .folds = json.tree.count, .target = json.target,
    .revision = json.revision, .rangeStart = json.rangeStart, .rangeEnd = json.rangeEnd,
    .codepage = json.codepage };
  snapshot->collapsed = malloc((size_t)max(1,snapshot->folds));
  if (!snapshot->left.p || !snapshot->right.p || !snapshot->collapsed) {
    JFreeSnapshot(snapshot);
    JTell(IDS_FMT_ERR_NOMEM);
    return FALSE;
  }
  if (snapshot->folds) memcpy(snapshot->collapsed,json.collapsed,(size_t)snapshot->folds);
  return TRUE;
}

static void JPush(JSNAPSHOT *stack, int *count, JSNAPSHOT snapshot)
{
  if (*count == J_HISTORY) {
    JFreeSnapshot(&stack[0]);
    memmove(stack,stack+1,(J_HISTORY-1)*sizeof(*stack));
    --*count;
  }
  stack[(*count)++] = snapshot;
}

static BOOL JRemember(void)
{
  JSNAPSHOT snapshot;
  if (!JSnapshot(&snapshot)) return FALSE;
  for (int index = 0; index < json.redoCount; ++index) JFreeSnapshot(&json.redo[index]);
  json.redoCount = 0;
  JPush(json.undo,&json.undoCount,snapshot);
  json.editWindow = NULL;
  return TRUE;
}

static BOOL JInstall(FMTRESULT data, FMTJSON tree, BOOL preserve)
{
  BYTE *collapsed = calloc((size_t)max(1,tree.count),1);
  if (!collapsed) { free(data.p); free(tree.nodes); JTell(IDS_FMT_ERR_NOMEM); return FALSE; }
  if (preserve && json.tree.count) memcpy(collapsed,json.collapsed,(size_t)min(tree.count,json.tree.count));
  free(json.collapsed);
  free(json.data.p);
  free(json.tree.nodes);
  json.collapsed = collapsed;
  json.data = data;
  json.tree = tree;
  json.selected = min(json.selected,tree.count-1);
  if (json.selected < 0 && tree.count) json.selected = 0;
  JSet(json.right,data.p,data.cb);
  json.codeDirty = FALSE;
  JRows();
  return TRUE;
}

static void JHistory(BOOL redo)
{
  if (!JCommitCell()) return;
  int *count = redo ? &json.redoCount : &json.undoCount;
  if (!*count) return;
  JSNAPSHOT current;
  if (!JSnapshot(&current)) return;
  JSNAPSHOT previous = (redo ? json.redo : json.undo)[--*count];
  JPush(redo ? json.undo : json.redo,redo ? &json.undoCount : &json.redoCount,current);
  json.indent = previous.indent;
  json.selected = previous.selected;
  json.compact = previous.compact;
  json.code = previous.code;
  json.leftDirty = previous.leftDirty;
  json.rightDirty = previous.rightDirty;
  json.changed = previous.changed;
  json.valid = previous.valid;
  json.target = previous.target;
  json.revision = previous.revision;
  json.rangeStart = previous.rangeStart;
  json.rangeEnd = previous.rangeEnd;
  json.codepage = previous.codepage;
  JSet(json.left,previous.left.p,previous.left.cb);
  FMTRESULT data;
  FMTJSON tree;
  FMTERR error;
  const FMTRESULT *input = !json.leftDirty && !json.rightDirty ? &previous.left : &previous.right;
  const BOOL parsed = JParse(input->p,input->cb,FALSE,&data,&tree,&error);
  if (parsed) JInstall(data,tree,FALSE);
  if (!parsed) JInstall((FMTRESULT){0},(FMTJSON){0},FALSE);
  JSet(json.right,previous.right.p,previous.right.cb);
  json.codeDirty = json.code;
  if (previous.folds == json.tree.count && previous.folds) memcpy(json.collapsed,previous.collapsed,(size_t)previous.folds);
  JFreeSnapshot(&previous);
  json.editWindow = NULL;
  SendDlgItemMessageW(json.window,IDJ_INDENT,CB_SETCURSEL,json.indent,0);
  JLayout();
  JSelect(json.selected,FALSE);
  JStatus(0);
}

static BOOL JChange(int start, int end, const char *text, int length, int selection, int expected)
{
  const int total = json.data.cb-(end-start)+length;
  char *candidate = malloc((size_t)total+1);
  if (!candidate) { JTell(IDS_FMT_ERR_NOMEM); return FALSE; }
  if (start) memcpy(candidate,json.data.p,(size_t)start);
  memcpy(candidate+start,text,(size_t)length);
  if (json.data.cb > end) memcpy(candidate+start+length,json.data.p+end,(size_t)(json.data.cb-end));
  FMTRESULT data;
  FMTJSON tree;
  FMTERR error;
  const BOOL ok = JParse(candidate,total,FALSE,&data,&tree,&error);
  free(candidate);
  if (!ok) { JTell(error.iCode == FMT_E_TOO_BIG ? IDS_FMT_ERR_TOOBIG : IDS_JSON_INVALID); return FALSE; }
  if (expected >= 0 && tree.nodes[selection].type != expected) {
    free(data.p);
    free(tree.nodes);
    JTell(IDS_JSON_INVALID);
    return FALSE;
  }
  if (!JRemember()) { free(data.p); free(tree.nodes); return FALSE; }
  json.selected = selection;
  if (!JInstall(data,tree,TRUE)) return FALSE;
  json.rightDirty = json.changed = TRUE;
  JSelect(json.selected,FALSE);
  JStatus(0);
  return TRUE;
}

static void JInitEditor(HWND editor, BOOL source)
{
  JSci(editor,SETCODEPAGE,SC_CP_UTF8,0);
  JSci(editor,STYLESETFONT,STYLE_DEFAULT,"Consolas");
  JSci(editor,STYLESETSIZE,STYLE_DEFAULT,11);
  JSci(editor,STYLESETBACK,STYLE_DEFAULT,RGB(255,255,255));
  JSci(editor,STYLESETFORE,STYLE_DEFAULT,RGB(28,42,58));
  JSci(editor,STYLECLEARALL,0,0);
  JSci(editor,SETMARGINWIDTHN,0,source ? JScale(42) : 0);
  JSci(editor,SETMARGINWIDTHN,1,0);
  JSci(editor,SETMARGINWIDTHN,2,0);
  JSci(editor,STYLESETFORE,STYLE_LINENUMBER,RGB(146,74,74));
  JSci(editor,STYLESETBACK,STYLE_LINENUMBER,RGB(246,247,249));
  JSci(editor,STYLESETFORE,STYLE_INDENTGUIDE,RGB(205,215,226));
  JSci(editor,SETINDENTATIONGUIDES,SC_IV_LOOKBOTH,0);
  JSci(editor,SETCARETLINEVISIBLE,TRUE,0);
  JSci(editor,SETCARETLINEBACK,RGB(232,243,255),0);
  JSci(editor,SETSELBACK,TRUE,RGB(188,221,252));
  JSci(editor,SETEXTRAASCENT,JScale(3),0);
  JSci(editor,SETEXTRADESCENT,JScale(3),0);
  JSci(editor,SETMARGINLEFT,0,JScale(7));
  JSci(editor,SETSCROLLWIDTH,1,0);
  JSci(editor,SETSCROLLWIDTHTRACKING,TRUE,0);
  JSci(editor,SETEOLMODE,SC_EOL_LF,0);
  JSci(editor,SETTABWIDTH,2,0);
  JSci(editor,SETINDENT,2,0);
  JSci(editor,SETUSETABS,FALSE,0);
  JSci(editor,SETWRAPMODE,SC_WRAP_CHAR,0);
  JSci(editor,SETUNDOCOLLECTION,!source,0);
  JSci(editor,SETMODEVENTMASK,source ? SC_MOD_BEFOREINSERT | SC_MOD_BEFOREDELETE | SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT : 0,0);
  if (!source) return;
  JSci(editor,SETLEXER,SCLEX_CPP,0);
  JSci(editor,SETKEYWORDS,0,"true false null");
  JSci(editor,STYLESETFORE,SCE_C_STRING,RGB(0,119,70));
  JSci(editor,STYLESETFORE,SCE_C_NUMBER,RGB(173,84,4));
  JSci(editor,STYLESETFORE,SCE_C_WORD,RGB(111,60,170));
  JSci(editor,STYLESETFORE,SCE_C_OPERATOR,RGB(15,80,157));
  JSci(editor,STYLESETFORE,SCE_C_COMMENT,RGB(128,128,128));
  JSci(editor,STYLESETFORE,SCE_C_COMMENTLINE,RGB(128,128,128));
  JSci(editor,STYLESETBACK,SCE_C_STRINGEOL,RGB(255,224,224));
}

static int JWrap(HDC dc, const JTEXT *text, RECT bounds, BOOL paint)
{
  int offset = 0, line = 0;
  const int lineHeight = JScale(21);
  do {
    int end = offset;
    while (end < text->length && text->text[end] != '\r' && text->text[end] != '\n') ++end;
    int fit = end-offset;
    SIZE extent;
    if (fit) GetTextExtentExPointW(dc,text->text+offset,fit,max(1,bounds.right-bounds.left),&fit,NULL,&extent);
    fit = max(fit,end > offset ? 1 : 0);
    if (fit > 1 && offset+fit < end && IS_HIGH_SURROGATE(text->text[offset+fit-1])) --fit;
    if (paint && bounds.top+line*lineHeight < bounds.bottom) {
      RECT row = {bounds.left,bounds.top+line*lineHeight,bounds.right,bounds.top+(line+1)*lineHeight};
      DrawTextW(dc,text->text+offset,fit,&row,DT_SINGLELINE | DT_NOPREFIX | DT_EXPANDTABS);
    }
    offset += fit;
    if (offset < text->length && text->text[offset] == '\r') ++offset;
    if (offset < text->length && text->text[offset] == '\n') ++offset;
    ++line;
  } while (offset < text->length);
  return line*lineHeight;
}

static void JScroll(void)
{
  RECT bounds;
  GetClientRect(json.grid,&bounds);
  SCROLLINFO info = { .cbSize = sizeof(info), .fMask = SIF_RANGE | SIF_PAGE | SIF_POS,
    .nMax = max(0,json.height-1), .nPage = (UINT)max(0,bounds.bottom-JScale(27)), .nPos = json.scroll };
  SetScrollInfo(json.grid,SB_VERT,&info,TRUE);
  json.scroll = GetScrollPos(json.grid,SB_VERT);
  InvalidateRect(json.grid,NULL,FALSE);
}

static void JRows(void)
{
  JFreeRows();
  if (!json.grid) return;
  RECT bounds;
  GetClientRect(json.grid,&bounds);
  int depth = 0;
  for (int index = 0; index < json.tree.count; ++index) depth = max(depth,json.tree.nodes[index].depth);
  json.step = max(JScale(5),min(JScale(18),(bounds.right*2/3-JScale(90))/max(1,depth+1)));
  json.keyWidth = min(bounds.right*2/3,max(bounds.right*42/100,depth*json.step+JScale(92)));
  json.height = 0;
  json.rows = calloc((size_t)max(1,json.tree.count),sizeof(*json.rows));
  if (!json.rows) return;
  HDC dc = GetDC(json.grid);
  HFONT old = SelectObject(dc,json.mono);
  for (int index = 0; index < json.tree.count;) {
    JROW *row = &json.rows[json.rowCount++];
    row->node = index;
    row->top = json.height;
    row->key = JNodeText(index,TRUE);
    row->value = JNodeText(index,FALSE);
    if (!row->key.text || !row->value.text) break;
    SIZE size;
    GetTextExtentPoint32W(dc,row->value.text,row->value.length,&size);
    const BOOL full = size.cx > bounds.right-json.keyWidth-JScale(20) ||
      wmemchr(row->value.text,'\n',row->value.length) || wmemchr(row->value.text,'\r',row->value.length);
    row->valueTop = full ? JScale(29) : JScale(5);
    RECT area = {full ? JScale(8) : json.keyWidth+JScale(8),0,bounds.right-JScale(8),0};
    row->valueHeight = JWrap(dc,&row->value,area,FALSE);
    row->height = max(JScale(31),row->valueTop+row->valueHeight+JScale(5));
    json.height += row->height;
    index = json.collapsed[index] ? json.tree.nodes[index].next : index+1;
  }
  SelectObject(dc,old);
  ReleaseDC(json.grid,dc);
  JScroll();
}

static void JFill(HDC dc, RECT bounds, COLORREF color)
{
  SetDCBrushColor(dc,color);
  FillRect(dc,&bounds,GetStockObject(DC_BRUSH));
}

static void JPaint(HDC dc, const RECT *bounds)
{
  JFill(dc,*bounds,RGB(255,255,255));
  const int header = JScale(27);
  SetBkMode(dc,TRANSPARENT);
  HFONT old = SelectObject(dc,json.mono);
  HPEN pen = CreatePen(PS_SOLID,1,RGB(178,193,210));
  HPEN oldPen = SelectObject(dc,pen);
  for (int index = 0; index < json.rowCount; ++index) {
    const JROW *row = &json.rows[index];
    const FMTJSONNODE *node = &json.tree.nodes[row->node];
    const int top = row->top-json.scroll+header;
    if (top+row->height <= header || top >= bounds->bottom || !row->key.text || !row->value.text) continue;
    RECT area = {0,max(header,top),bounds->right,top+row->height};
    if (row->node == json.selected) JFill(dc,area,RGB(229,242,255));
    SaveDC(dc);
    IntersectClipRect(dc,0,header,bounds->right,bounds->bottom);
    for (int ancestor = row->node; ancestor > 0; ancestor = json.tree.nodes[ancestor].parent) {
      const FMTJSONNODE *branch = &json.tree.nodes[ancestor];
      const int position = JScale(12)+(branch->depth-1)*json.step;
      const BOOL last = branch->index+1 == json.tree.nodes[branch->parent].children;
      if (ancestor != row->node && last) continue;
      MoveToEx(dc,position,top,NULL);
      LineTo(dc,position,last ? top+JScale(16) : top+row->height);
      if (ancestor == row->node) {
        MoveToEx(dc,position,top+JScale(16),NULL);
        LineTo(dc,position+json.step/2,top+JScale(16));
      }
    }
    const int twist = JScale(12)+node->depth*json.step;
    if (node->type >= JSON_OBJECT) {
      SetTextColor(dc,RGB(60,88,121));
      RECT mark = {twist-JScale(6),top+JScale(5),twist+JScale(8),top+JScale(27)};
      DrawTextW(dc,json.collapsed[row->node] ? L"\x25b8" : L"\x25be",1,&mark,DT_SINGLELINE | DT_NOPREFIX);
    }
    RECT key = {twist+JScale(13),top+JScale(5),json.keyWidth-JScale(6),top+JScale(27)};
    SetTextColor(dc,node->type >= JSON_OBJECT ? RGB(22,39,57) : RGB(18,78,147));
    SelectObject(dc,node->type >= JSON_OBJECT ? json.bold : json.mono);
    DrawTextW(dc,row->key.text,row->key.length,&key,DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc,json.mono);
    static const COLORREF colors[] = {RGB(0,116,75),RGB(169,77,0),RGB(110,62,161),RGB(110,62,161),RGB(95,117,144),RGB(95,117,144)};
    SetTextColor(dc,colors[node->type]);
    RECT value = {row->valueTop > JScale(5) ? JScale(8) : json.keyWidth+JScale(8),top+row->valueTop,bounds->right-JScale(8),top+row->height};
    if (row->valueTop > JScale(5)) JFill(dc,value,row->node == json.selected ? RGB(229,242,255) : RGB(255,255,255));
    JWrap(dc,&row->value,value,TRUE);
    MoveToEx(dc,0,top+row->height-1,NULL);
    LineTo(dc,bounds->right,top+row->height-1);
    RestoreDC(dc,-1);
  }
  JFill(dc,(RECT){0,0,bounds->right,header},RGB(244,246,249));
  SelectObject(dc,json.font);
  SetTextColor(dc,RGB(78,94,114));
  RECT key = {JScale(12),0,json.keyWidth,header};
  DrawTextW(dc,JText(IDS_JSON_KEY),-1,&key,DT_SINGLELINE | DT_VCENTER);
  key.left = json.keyWidth+JScale(8);
  key.right = bounds->right;
  DrawTextW(dc,JText(IDS_JSON_VALUE),-1,&key,DT_SINGLELINE | DT_VCENTER);
  MoveToEx(dc,0,header-1,NULL);
  LineTo(dc,bounds->right,header-1);
  SelectObject(dc,oldPen);
  DeleteObject(pen);
  SelectObject(dc,old);
}

static void JSelect(int slot, BOOL link)
{
  if (slot < 0 || slot >= json.tree.count) { json.selected = -1; JStatus(0); return; }
  json.selected = slot;
  BOOL unfold = FALSE;
  for (int parent = json.tree.nodes[slot].parent; parent >= 0; parent = json.tree.nodes[parent].parent) {
    unfold |= json.collapsed[parent];
    json.collapsed[parent] = FALSE;
  }
  if (unfold) JRows();
  RECT bounds;
  GetClientRect(json.grid,&bounds);
  for (int index = 0; index < json.rowCount; ++index) {
    const JROW *row = &json.rows[index];
    if (row->node != slot) continue;
    if (row->top < json.scroll || row->top+min(row->height,JScale(80)) > json.scroll+bounds.bottom-JScale(27)) json.scroll = row->top;
    break;
  }
  JScroll();
  if (link && !json.leftDirty && !json.rightDirty && !json.selecting) {
    json.selecting = TRUE;
    JSci(json.left,SETSEL,json.tree.nodes[slot].source,json.tree.nodes[slot].sourceEnd);
    JSci(json.left,SCROLLCARET,0,0);
    json.selecting = FALSE;
  }
  JStatus(0);
}

static void JBeginCell(BOOL key)
{
  if (!JCommitCell() || json.selected < 0) return;
  const FMTJSONNODE *node = &json.tree.nodes[json.selected];
  if (key && !node->keyLen) return;
  if (!key && node->type != JSON_STRING && node->type != JSON_NUMBER) { JCommand(IDJ_EDIT); return; }
  JSelect(json.selected,TRUE);
  json.cellNode = json.selected;
  json.cellKey = key;
  JTEXT value = JNodeText(json.selected,key);
  if (!value.text) { JTell(IDS_FMT_ERR_NOMEM); return; }
  FMTRESULT text = JUtf8(value.text,value.length,CP_UTF8);
  free(value.text);
  if (!text.p) { JTell(IDS_JSON_ENCODING); return; }
  JSet(json.cell,text.p,text.cb);
  free(text.p);
  RECT bounds;
  GetClientRect(json.grid,&bounds);
  for (int index = 0; index < json.rowCount; ++index) {
    const JROW *row = &json.rows[index];
    if (row->node != json.selected) continue;
    const int left = key ? JScale(22)+node->depth*json.step : JScale(6);
    const int top = row->top-json.scroll+JScale(27)+(key ? 0 : row->valueTop);
    MoveWindow(json.cell,left,top,key ? max(JScale(80),json.keyWidth-left) : bounds.right-left-JScale(5),
      min(max(JScale(32),row->valueHeight+JScale(12)),max(JScale(32),bounds.bottom-top)),TRUE);
  }
  JSci(json.cell,EMPTYUNDOBUFFER,0,0);
  ShowWindow(json.cell,SW_SHOW);
  SetFocus(json.cell);
  JSci(json.cell,SETSEL,0,text.cb);
}

static BOOL JCommitCell(void)
{
  if (!json.cell || !IsWindowVisible(json.cell)) return TRUE;
  const FMTJSONNODE node = json.tree.nodes[json.cellNode];
  FMTRESULT text = JRead(json.cell);
  if (!text.p) { JTell(IDS_FMT_ERR_NOMEM); return FALSE; }
  JTEXT original = JNodeText(json.cellNode,json.cellKey);
  FMTRESULT plain = original.text ? JUtf8(original.text,original.length,CP_UTF8) : (FMTRESULT){0};
  free(original.text);
  const BOOL unchanged = plain.p && plain.cb == text.cb && !memcmp(plain.p,text.p,(size_t)text.cb);
  free(plain.p);
  if (unchanged) { free(text.p); ShowWindow(json.cell,SW_HIDE); return TRUE; }
  FMTRESULT encoded = json.cellKey || node.type == JSON_STRING ? JQuote(text.p,text.cb) : text;
  if (encoded.p != text.p) free(text.p);
  if (!encoded.p) { JTell(IDS_FMT_ERR_NOMEM); return FALSE; }
  const int start = json.cellKey ? node.start : node.value;
  const int end = json.cellKey ? node.start+node.keyLen : node.end;
  const BOOL same = end-start == encoded.cb && !memcmp(json.data.p+start,encoded.p,(size_t)encoded.cb);
  ShowWindow(json.cell,SW_HIDE);
  const BOOL ok = same || JChange(start,end,encoded.p,encoded.cb,json.cellNode,json.cellKey ? -1 : node.type);
  free(encoded.p);
  if (!ok) { ShowWindow(json.cell,SW_SHOW); SetFocus(json.cell); }
  return ok;
}

static LRESULT CALLBACK JGridProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
  switch (message) {
    case WM_PAINT: {
      PAINTSTRUCT paint;
      HDC dc = BeginPaint(window,&paint);
      RECT bounds;
      GetClientRect(window,&bounds);
      HDC memory = CreateCompatibleDC(dc);
      HBITMAP bitmap = CreateCompatibleBitmap(dc,max(1,bounds.right),max(1,bounds.bottom));
      HBITMAP old = SelectObject(memory,bitmap);
      JPaint(memory,&bounds);
      BitBlt(dc,0,0,bounds.right,bounds.bottom,memory,0,0,SRCCOPY);
      SelectObject(memory,old);
      DeleteObject(bitmap);
      DeleteDC(memory);
      EndPaint(window,&paint);
      return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: {
      RECT bounds;
      GetClientRect(window,&bounds);
      JPaint((HDC)wParam,&bounds);
      return 0;
    }
    case WM_SIZE: JRows(); return 0;
    case WM_GETDLGCODE: return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
      if (!JCommitCell()) return 0;
      SetFocus(window);
      const int position = GET_Y_LPARAM(lParam)+json.scroll-JScale(27);
      for (int index = 0; index < json.rowCount; ++index) {
        const JROW *row = &json.rows[index];
        if (position < row->top || position >= row->top+row->height) continue;
        JSelect(row->node,TRUE);
        const FMTJSONNODE *node = &json.tree.nodes[row->node];
        const int twist = JScale(12)+node->depth*json.step;
        if (node->type >= JSON_OBJECT && GET_X_LPARAM(lParam) < twist+JScale(11) && position-row->top < JScale(30)) {
          json.collapsed[row->node] = !json.collapsed[row->node];
          JRows();
          return 0;
        }
        if (message == WM_LBUTTONDBLCLK) JBeginCell(position-row->top < JScale(29) && GET_X_LPARAM(lParam) < json.keyWidth);
        return 0;
      }
      return 0;
    }
    case WM_VSCROLL: {
      if (!JCommitCell()) return 0;
      SCROLLINFO info = { .cbSize = sizeof(info), .fMask = SIF_ALL };
      GetScrollInfo(window,SB_VERT,&info);
      switch (LOWORD(wParam)) {
        case SB_LINEUP: json.scroll -= JScale(32); break;
        case SB_LINEDOWN: json.scroll += JScale(32); break;
        case SB_PAGEUP: json.scroll -= (int)info.nPage; break;
        case SB_PAGEDOWN: json.scroll += (int)info.nPage; break;
        case SB_THUMBTRACK: json.scroll = info.nTrackPos; break;
        case SB_TOP: json.scroll = 0; break;
        case SB_BOTTOM: json.scroll = json.height; break;
      }
      JScroll();
      return 0;
    }
    case WM_MOUSEWHEEL:
      if (JCommitCell()) { json.scroll -= GET_WHEEL_DELTA_WPARAM(wParam)*JScale(80)/WHEEL_DELTA; JScroll(); }
      return 0;
    case WM_KEYDOWN: {
      if (json.selected < 0) return 0;
      if (wParam == VK_LEFT && !json.collapsed[json.selected] && json.tree.nodes[json.selected].children) {
        json.collapsed[json.selected] = TRUE;
        JRows();
        return 0;
      }
      if (wParam == VK_RIGHT && json.collapsed[json.selected]) {
        json.collapsed[json.selected] = FALSE;
        JRows();
        return 0;
      }
      if (wParam == VK_LEFT) { JSelect(json.tree.nodes[json.selected].parent,TRUE); return 0; }
      if (wParam == VK_RIGHT && json.tree.nodes[json.selected].children) { JSelect(json.selected+1,TRUE); return 0; }
      for (int index = 0; index < json.rowCount; ++index) {
        if (json.rows[index].node != json.selected) continue;
        const int target = wParam == VK_HOME ? 0 : wParam == VK_END ? json.rowCount-1 :
          index+(wParam == VK_UP ? -1 : wParam == VK_DOWN ? 1 : 0);
        if (target >= 0 && target < json.rowCount) JSelect(json.rows[target].node,TRUE);
        return 0;
      }
      return 0;
    }
    case WM_CONTEXTMENU: JCommand(IDJ_MORE); return 0;
  }
  return DefWindowProcW(window,message,wParam,lParam);
}

static void JStatus(UINT message)
{
  if (!json.window) return;
  WCHAR status[768], size[128];
  const UINT pending = json.leftDirty ? (json.rightDirty ? IDS_JSON_BOTH : IDS_JSON_LEFT) :
    json.rightDirty ? IDS_JSON_RIGHT : IDS_JSON_SYNC;
  _snwprintf(status,COUNTOF(status),L"%s  |  %s",JText(json.valid ? IDS_JSON_VALID : IDS_JSON_PENDING),JText(message ? message : pending));
  SetDlgItemTextW(json.window,IDJ_STATUS,status);
  _snwprintf(size,COUNTOF(size),JText(IDS_JSON_SIZE),(int)JSci(json.left,GETLINECOUNT,0,0),(int)JSci(json.left,GETLENGTH,0,0));
  SetDlgItemTextW(json.window,IDJ_SIZE,size);
  SetDlgItemTextW(json.window,IDJ_PATH,L"");
  if (json.selected >= 0 && !json.code) {
    JTEXT path = JPath(json.selected);
    if (path.text) {
      const WCHAR *type = JText(IDS_JSON_STRING+json.tree.nodes[json.selected].type);
      const size_t capacity = (size_t)path.length+lstrlenW(type)+8;
      WCHAR *location = malloc(capacity*sizeof(WCHAR));
      if (location) {
        _snwprintf(location,capacity,L"%s  ·  %s",path.text,type);
        SetDlgItemTextW(json.window,IDJ_PATH,location);
        free(location);
      }
      free(path.text);
    }
  }
  EnableWindow(GetDlgItem(json.window,IDJ_DELETE),json.selected > 0 && !json.code);
  EnableWindow(GetDlgItem(json.window,IDJ_ADD),!json.code &&
    (!json.tree.count || json.selected > 0 || json.tree.nodes[0].type >= JSON_OBJECT));
  EnableWindow(GetDlgItem(json.window,IDJ_UNDO),json.undoCount > 0);
  EnableWindow(GetDlgItem(json.window,IDJ_REDO),json.redoCount > 0);
  SendDlgItemMessageW(json.window,IDJ_TREE,BM_SETCHECK,!json.code,0);
  SendDlgItemMessageW(json.window,IDJ_CODE,BM_SETCHECK,json.code,0);
}

static HWND JControl(LPCWSTR type, DWORD style, UINT identifier, LPCWSTR title)
{
  HWND control = CreateWindowExW(0,type,title,WS_CHILD | WS_VISIBLE | style,0,0,0,0,
    json.window,(HMENU)(UINT_PTR)identifier,g_hInstance,NULL);
  SendMessageW(control,WM_SETFONT,(WPARAM)json.font,FALSE);
  return control;
}

static void JPlace(int identifier, int left, int top, int width, int height)
{
  MoveWindow(GetDlgItem(json.window,identifier),left,top,max(0,width),max(0,height),TRUE);
}

static int JButtonWidth(int identifier)
{
  HDC dc = GetDC(json.window);
  HFONT old = SelectObject(dc,json.font);
  WCHAR text[64];
  GetDlgItemTextW(json.window,identifier,text,COUNTOF(text));
  SIZE size;
  GetTextExtentPoint32W(dc,text,lstrlenW(text),&size);
  SelectObject(dc,old);
  ReleaseDC(json.window,dc);
  return size.cx+JScale(20);
}

static void JLayout(void)
{
  RECT bounds;
  GetClientRect(json.window,&bounds);
  const int gap = JScale(4), toolbar = JScale(38), strip = JScale(35), footer = JScale(45), rail = JScale(60);
  int left = gap;
  for (int identifier = IDJ_FORMAT; identifier <= IDJ_REDO; ++identifier) {
    const int width = JButtonWidth(identifier);
    JPlace(identifier,left,JScale(5),width,JScale(28));
    left += width+gap;
  }
  JPlace(IDJ_INDENT,bounds.right-JScale(96),JScale(5),JScale(90),JScale(150));
  JPlace(IDS_JSON_INDENT,bounds.right-JScale(133),JScale(7),JScale(35),JScale(24));
  const int pane = (bounds.right-rail)/2, right = pane+rail;
  const int top = toolbar+strip, height = max(1,bounds.bottom-top-footer);
  JPlace(IDJ_SOURCE,gap,toolbar,pane-JScale(60),strip);
  JPlace(IDJ_COPY,pane-JScale(57),toolbar+gap,JScale(53),strip-gap*2);
  JPlace(IDJ_LEFT,0,top,pane,height);
  int position = right+gap;
  const int identifiers[] = {IDJ_TREE,IDJ_CODE,IDJ_ADD,IDJ_DELETE,IDJ_MORE};
  for (int index = 0; index < (int)COUNTOF(identifiers); ++index) {
    const int width = JButtonWidth(identifiers[index]);
    JPlace(identifiers[index],position,toolbar+gap,width,strip-gap*2);
    position += width;
  }
  JPlace(IDJ_RIGHT,right,top,bounds.right-right,height);
  JPlace(IDJ_GRID,right,top,bounds.right-right,height);
  ShowWindow(json.right,json.code ? SW_SHOW : SW_HIDE);
  ShowWindow(json.grid,json.code ? SW_HIDE : SW_SHOW);
  JPlace(IDJ_PARSE,pane+gap,top+height/2-JScale(49),rail-gap*2,JScale(42));
  JPlace(IDJ_WRITE,pane+gap,top+height/2+JScale(5),rail-gap*2,JScale(42));
  JPlace(IDJ_STATUS,JScale(8),bounds.bottom-footer,bounds.right-JScale(260),JScale(23));
  JPlace(IDJ_SIZE,bounds.right-JScale(250),bounds.bottom-footer,JScale(240),JScale(23));
  JPlace(IDJ_PATH,JScale(8),bounds.bottom-JScale(22),bounds.right-JScale(16),JScale(22));
  const int tab = json.indent == 0 ? 2 : 4;
  JSci(json.left,SETTABWIDTH,tab,0);
  JSci(json.left,SETINDENT,tab,0);
  JSci(json.left,SETUSETABS,json.indent == 2,0);
  JSci(json.right,SETTABWIDTH,tab,0);
  JSci(json.right,SETINDENT,tab,0);
  JSci(json.right,SETUSETABS,json.indent == 2,0);
  JRows();
  RedrawWindow(json.window,NULL,NULL,RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

static void JLoadLeft(FMTRESULT text)
{
  JSet(json.left,text.p,text.cb);
  free(text.p);
  json.leftDirty = json.changed = TRUE;
  json.valid = FALSE;
  JStatus(0);
}

static BOOL JImportDocument(BOOL entire, BOOL initial)
{
  if (docBusy || docFailed) return FALSE;
  const UINT_PTR target = activeDoc->id;
  const ULONGLONG revision = activeDoc->revision;
  HWND editor = json.editor;
  if (!entire && (JSci(editor,GETSELECTIONMODE,0,0) != SC_SEL_STREAM || JSci(editor,GETSELECTIONS,0,0) != 1)) {
    JTell(IDS_JSON_RANGE);
    return FALSE;
  }
  int start = entire ? 0 : (int)JSci(editor,GETSELECTIONSTART,0,0);
  int end = entire ? 0 : (int)JSci(editor,GETSELECTIONEND,0,0);
  if (start == end) { start = 0; end = (int)JSci(editor,GETLENGTH,0,0); }
  const int length = end-start;
  if (length > FMT_MAX_INPUT) { JTell(IDS_FMT_ERR_TOOBIG); return FALSE; }
  char *bytes = malloc((size_t)length+1);
  if (!bytes) { JTell(IDS_FMT_ERR_NOMEM); return FALSE; }
  struct TextRange range = {{start,end},bytes};
  JSci(editor,GETTEXTRANGE,0,&range);
  const UINT codepage = (UINT)JSci(editor,GETCODEPAGE,0,0);
  FMTRESULT text = {bytes,length};
  if (codepage != CP_UTF8) {
    WCHAR *wide = malloc(((size_t)length+1)*sizeof(WCHAR));
    const int count = wide ? MultiByteToWideChar(codepage,MB_ERR_INVALID_CHARS,bytes,length,wide,length) : 0;
    text = wide && (!length || count) ? JUtf8(wide,count,CP_UTF8) : (FMTRESULT){0};
    free(wide);
    free(bytes);
  }
  if (!text.p) { JTell(IDS_JSON_ENCODING); return FALSE; }
  if (!initial && json.changed && !JConfirm(IDS_JSON_REPLACE)) { free(text.p); return FALSE; }
  if (!initial && !JRemember()) { free(text.p); return FALSE; }
  json.target = target;
  json.revision = revision;
  json.rangeStart = start;
  json.rangeEnd = end;
  json.codepage = codepage;
  JLoadLeft(text);
  if (initial) json.changed = FALSE;
  return TRUE;
}

static FMTRESULT JFileText(const BYTE *bytes, int length)
{
  ENC_RESULT detected;
  Enc_Detect(bytes,(size_t)length,&detected);
  if (detected.kind == ENC_KIND_BINARY) return (FMTRESULT){0};
  bytes += detected.bomLen;
  length -= detected.bomLen;
  if (detected.kind != ENC_KIND_UTF16LE && detected.kind != ENC_KIND_UTF16BE &&
      detected.kind != ENC_KIND_UTF32LE && detected.kind != ENC_KIND_UTF32BE) {
    const UINT codepage = detected.kind == ENC_KIND_UTF8 ? CP_UTF8 : detected.codePage;
    const int count = length ? MultiByteToWideChar(codepage,MB_ERR_INVALID_CHARS,(LPCSTR)bytes,length,NULL,0) : 0;
    if (length && !count) return (FMTRESULT){0};
    WCHAR *wide = malloc(((size_t)count+1)*sizeof(WCHAR));
    if (!wide) return (FMTRESULT){0};
    if (count) MultiByteToWideChar(codepage,MB_ERR_INVALID_CHARS,(LPCSTR)bytes,length,wide,count);
    FMTRESULT text = JUtf8(wide,count,CP_UTF8);
    free(wide);
    return text;
  }
  const BOOL utf32 = detected.kind == ENC_KIND_UTF32LE || detected.kind == ENC_KIND_UTF32BE;
  const BOOL big = detected.kind == ENC_KIND_UTF16BE || detected.kind == ENC_KIND_UTF32BE;
  const int unit = utf32 ? 4 : 2;
  if (length % unit) return (FMTRESULT){0};
  WCHAR *wide = malloc(((size_t)length+1)*sizeof(WCHAR));
  if (!wide) return (FMTRESULT){0};
  int count = 0;
  for (int offset = 0; offset < length; offset += unit) {
    DWORD value = 0;
    for (int index = 0; index < unit; ++index) value = value*256+bytes[offset+(big ? index : unit-1-index)];
    if (value > 0x10FFFF || (utf32 && value >= 0xD800 && value <= 0xDFFF)) { free(wide); return (FMTRESULT){0}; }
    if (value <= 0xFFFF) { wide[count++] = (WCHAR)value; continue; }
    wide[count++] = (WCHAR)(0xD800+((value-0x10000)>>10));
    wide[count++] = (WCHAR)(0xDC00+((value-0x10000)&0x3FF));
  }
  FMTRESULT text = JUtf8(wide,count,CP_UTF8);
  free(wide);
  return text;
}

static void JImportFile(void)
{
  WCHAR path[MAX_PATH] = L"";
  OPENFILENAMEW dialog = { .lStructSize = sizeof(dialog), .hwndOwner = json.window,
    .lpstrFilter = L"JSON\0*.json;*.jsonc;*.json5;*.jsonl\0*.*\0*.*\0", .lpstrFile = path,
    .nMaxFile = COUNTOF(path), .Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR };
  if (!GetOpenFileNameW(&dialog)) return;
  HANDLE file = CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
  if (file == INVALID_HANDLE_VALUE) { JTell(IDS_JSON_IO); return; }
  LARGE_INTEGER size;
  const BOOL known = GetFileSizeEx(file,&size);
  if (!known || size.QuadPart > FMT_MAX_INPUT) { CloseHandle(file); JTell(IDS_FMT_ERR_TOOBIG); return; }
  BYTE *bytes = malloc((size_t)size.QuadPart+1);
  DWORD read = 0;
  const BOOL ok = bytes && ReadFile(file,bytes,(DWORD)size.QuadPart,&read,NULL) && read == size.QuadPart;
  CloseHandle(file);
  FMTRESULT text = ok ? JFileText(bytes,(int)read) : (FMTRESULT){0};
  free(bytes);
  if (!text.p) { JTell(IDS_JSON_ENCODING); return; }
  if (json.changed && !JConfirm(IDS_JSON_REPLACE)) { free(text.p); return; }
  if (!JRemember()) { free(text.p); return; }
  json.target = 0;
  JLoadLeft(text);
}

static void JClipboard(const WCHAR *text, int length)
{
  HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE,((size_t)length+1)*sizeof(WCHAR));
  if (!memory) { JTell(IDS_FMT_ERR_NOMEM); return; }
  WCHAR *target = GlobalLock(memory);
  memcpy(target,text,(size_t)length*sizeof(WCHAR));
  target[length] = 0;
  GlobalUnlock(memory);
  if (OpenClipboard(json.window)) {
    EmptyClipboard();
    if (SetClipboardData(CF_UNICODETEXT,memory)) memory = NULL;
    CloseClipboard();
  }
  if (memory) { GlobalFree(memory); return; }
  JStatus(IDS_JSON_COPIED);
}

static void JImportClipboard(void)
{
  if (!OpenClipboard(json.window)) return;
  HANDLE memory = GetClipboardData(CF_UNICODETEXT);
  const WCHAR *wide = memory ? GlobalLock(memory) : NULL;
  FMTRESULT text = wide ? JUtf8(wide,lstrlenW(wide),CP_UTF8) : (FMTRESULT){0};
  if (wide) GlobalUnlock(memory);
  CloseClipboard();
  if (!text.p) { JTell(IDS_JSON_CLIP); return; }
  if (json.changed && !JConfirm(IDS_JSON_REPLACE)) { free(text.p); return; }
  if (!JRemember()) { free(text.p); return; }
  json.target = 0;
  JLoadLeft(text);
}

static void JApply(void)
{
  if (!JValidate(json.left)) return;
  DOCSTATE *document = DocFind(json.target);
  if (docBusy || docFailed || !document || document->revision != json.revision || document->readOnly) { JTell(IDS_JSON_TARGET); return; }
  FMTRESULT input = JRead(json.left);
  if (!input.p) { JTell(IDS_FMT_ERR_NOMEM); return; }
  FMTRESULT output = input;
  if (json.codepage != CP_UTF8) {
    JTEXT wide = JWide(input.p,input.cb);
    output = wide.text ? JUtf8(wide.text,wide.length,json.codepage) : (FMTRESULT){0};
    free(wide.text);
    free(input.p);
  }
  if (!output.p) { JTell(IDS_JSON_ENCODING); return; }
  docBusy = TRUE;
  if (!JConfirm(IDS_JSON_APPLY)) { docBusy = FALSE; free(output.p); return; }
  const BOOL activated = DocActivate(json.target);
  if (!activated || document->revision != json.revision || JSci(json.editor,GETREADONLY,0,0)) {
    docBusy = FALSE;
    free(output.p);
    JTell(IDS_JSON_TARGET);
    return;
  }
  JSci(json.editor,BEGINUNDOACTION,0,0);
  JSci(json.editor,SETTARGETSTART,json.rangeStart,0);
  JSci(json.editor,SETTARGETEND,json.rangeEnd,0);
  JSci(json.editor,REPLACETARGET,output.cb,output.p);
  JSci(json.editor,SETSEL,json.rangeStart,json.rangeStart+output.cb);
  JSci(json.editor,ENDUNDOACTION,0,0);
  json.rangeEnd = json.rangeStart+output.cb;
  json.revision = document->revision;
  docBusy = FALSE;
  DocRefresh();
  json.changed = json.rightDirty;
  free(output.p);
  JStatus(0);
}

static void JExportFile(void)
{
  WCHAR path[MAX_PATH] = L"";
  OPENFILENAMEW dialog = { .lStructSize = sizeof(dialog), .hwndOwner = json.window,
    .lpstrFilter = L"JSON\0*.json\0*.*\0*.*\0", .lpstrFile = path, .lpstrDefExt = L"json",
    .nMaxFile = COUNTOF(path), .Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY };
  if (!GetSaveFileNameW(&dialog)) return;
  FMTRESULT text = JRead(json.left);
  if (!text.p) { JTell(IDS_FMT_ERR_NOMEM); return; }
  const BOOL saved = SaveExport(path,text.p,(DWORD)text.cb,FALSE);
  free(text.p);
  if (!saved) return;
  json.changed = json.rightDirty;
  JStatus(IDS_JSON_SAVED);
}

static BOOL JReadSource(BOOL remember)
{
  FMTRESULT input = JRead(json.left), data;
  FMTJSON tree;
  FMTERR error;
  if (!input.p) { JTell(IDS_FMT_ERR_NOMEM); return FALSE; }
  const BOOL ok = JParse(input.p,input.cb,FALSE,&data,&tree,&error);
  free(input.p);
  if (!ok) { JReport(json.left,&error); return FALSE; }
  if (remember && json.rightDirty && !JConfirm(IDS_JSON_REPARSE)) { free(data.p); free(tree.nodes); return FALSE; }
  if (remember && !JRemember()) { free(data.p); free(tree.nodes); return FALSE; }
  if (!JInstall(data,tree,FALSE)) return FALSE;
  json.leftDirty = json.rightDirty = FALSE;
  json.valid = TRUE;
  JSelect(json.selected,FALSE);
  JStatus(0);
  return TRUE;
}

static BOOL JReadRight(void)
{
  if (!json.codeDirty) return TRUE;
  FMTRESULT input = JRead(json.right), data;
  FMTJSON tree;
  FMTERR error;
  if (!input.p) { JTell(IDS_FMT_ERR_NOMEM); return FALSE; }
  const BOOL ok = JParse(input.p,input.cb,FALSE,&data,&tree,&error);
  free(input.p);
  if (!ok) { JReport(json.right,&error); return FALSE; }
  return JInstall(data,tree,FALSE);
}

static void JFormat(BOOL compact, int indent)
{
  FMTRESULT input = JRead(json.left), output;
  FMTERR error;
  if (!input.p) { JTell(IDS_FMT_ERR_NOMEM); return; }
  const int previousIndent = json.indent;
  json.indent = indent;
  const BOOL ok = JParse(input.p,input.cb,compact,&output,NULL,&error);
  json.indent = previousIndent;
  if (!ok) {
    free(input.p);
    SendDlgItemMessageW(json.window,IDJ_INDENT,CB_SETCURSEL,json.indent,0);
    JReport(json.left,&error);
    return;
  }
  if (!JRemember()) { free(input.p); free(output.p); return; }
  json.indent = indent;
  json.compact = compact;
  if (input.cb != output.cb || memcmp(input.p,output.p,(size_t)input.cb)) {
    JSet(json.left,output.p,output.cb);
    json.leftDirty = json.changed = TRUE;
  }
  free(input.p);
  free(output.p);
  json.valid = TRUE;
  JLayout();
  JStatus(0);
}

static void JWriteSource(void)
{
  if (!JReadRight()) return;
  if (!json.tree.count) { JStatus(IDS_JSON_EMPTY); return; }
  FMTRESULT output;
  FMTERR error;
  if (!JParse(json.data.p,json.data.cb,json.compact,&output,NULL,&error)) { JTell(IDS_JSON_INVALID); return; }
  if (json.leftDirty && !JConfirm(IDS_JSON_OVERWRITE)) { free(output.p); return; }
  if (!JRemember()) { free(output.p); return; }
  JSet(json.left,output.p,output.cb);
  free(output.p);
  json.changed = TRUE;
  JReadSource(FALSE);
}

typedef struct { BOOL edit; int parent, slot; } JNODEEDIT;

static INT_PTR CALLBACK JNodeProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
{
  JNODEEDIT *edit = (JNODEEDIT *)GetWindowLongPtrW(dialog,DWLP_USER);
  if (message == WM_INITDIALOG) {
    edit = (JNODEEDIT *)lParam;
    SetWindowLongPtrW(dialog,DWLP_USER,lParam);
    JInitEditor(GetDlgItem(dialog,IDJ_VALUE),FALSE);
    for (UINT type = IDS_JSON_STRING; type <= IDS_JSON_ARRAY; ++type) SendDlgItemMessageW(dialog,IDJ_TYPE,CB_ADDSTRING,0,(LPARAM)JText(type));
    SendDlgItemMessageW(dialog,IDJ_TYPE,CB_SETCURSEL,0,0);
    EnableWindow(GetDlgItem(dialog,IDJ_KEY),edit->parent >= 0 && json.tree.nodes[edit->parent].type == JSON_OBJECT);
    if (edit->edit) {
      SetWindowTextW(dialog,JText(IDS_JSON_VALUE));
      SetDlgItemTextW(dialog,IDOK,JText(IDJ_WRITE));
      const FMTJSONNODE *node = &json.tree.nodes[edit->slot];
      SendDlgItemMessageW(dialog,IDJ_TYPE,CB_SETCURSEL,node->type,0);
      if (node->keyLen) {
        JTEXT key = JNodeText(edit->slot,TRUE);
        if (key.text) SetDlgItemTextW(dialog,IDJ_KEY,key.text);
        free(key.text);
      }
      FMTRESULT value = {0};
      if (node->type == JSON_STRING) {
        JTEXT decoded = JNodeText(edit->slot,FALSE);
        if (decoded.text) value = JUtf8(decoded.text,decoded.length,CP_UTF8);
        free(decoded.text);
      }
      if (node->type != JSON_STRING) {
        value.cb = node->end-node->value;
        value.p = malloc((size_t)value.cb+1);
        if (value.p) memcpy(value.p,json.data.p+node->value,(size_t)value.cb);
      }
      if (value.p) JSet(GetDlgItem(dialog,IDJ_VALUE),value.p,value.cb);
      free(value.p);
    }
    CenterDlgInParent(dialog);
    return TRUE;
  }
  if (message != WM_COMMAND) return FALSE;
  if (LOWORD(wParam) == IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
  if (LOWORD(wParam) == IDJ_TYPE && HIWORD(wParam) == CBN_SELCHANGE) {
    const int type = (int)SendDlgItemMessageW(dialog,IDJ_TYPE,CB_GETCURSEL,0,0);
    static const char *defaults[] = {"","0","true","null","{}","[]"};
    JSet(GetDlgItem(dialog,IDJ_VALUE),defaults[type],(int)strlen(defaults[type]));
    return TRUE;
  }
  if (LOWORD(wParam) != IDOK) return FALSE;
  const int type = (int)SendDlgItemMessageW(dialog,IDJ_TYPE,CB_GETCURSEL,0,0);
  FMTRESULT value = JRead(GetDlgItem(dialog,IDJ_VALUE));
  if (!value.p) { JTell(IDS_FMT_ERR_NOMEM); return TRUE; }
  if (type == JSON_STRING) {
    FMTRESULT quoted = JQuote(value.p,value.cb);
    if (edit->edit && json.tree.nodes[edit->slot].type == JSON_STRING) {
      const FMTJSONNODE *node = &json.tree.nodes[edit->slot];
      JTEXT original = JNodeText(edit->slot,FALSE);
      FMTRESULT utf8 = original.text ? JUtf8(original.text,original.length,CP_UTF8) : (FMTRESULT){0};
      free(original.text);
      if (utf8.p && utf8.cb == value.cb && !memcmp(utf8.p,value.p,(size_t)value.cb)) {
        free(quoted.p);
        quoted.cb = node->end-node->value;
        quoted.p = malloc((size_t)quoted.cb+1);
        if (quoted.p) memcpy(quoted.p,json.data.p+node->value,(size_t)quoted.cb);
      }
      free(utf8.p);
    }
    free(value.p);
    value = quoted;
  }
  if (!value.p) { JTell(IDS_FMT_ERR_NOMEM); return TRUE; }
  const BOOL object = edit->parent >= 0 && json.tree.nodes[edit->parent].type == JSON_OBJECT;
  const int keyLength = GetWindowTextLengthW(GetDlgItem(dialog,IDJ_KEY));
  WCHAR *wide = malloc(((size_t)keyLength+1)*sizeof(WCHAR));
  FMTRESULT key = {0};
  if (wide) {
    GetDlgItemTextW(dialog,IDJ_KEY,wide,keyLength+1);
    FMTRESULT utf8 = JUtf8(wide,keyLength,CP_UTF8);
    if (utf8.p) { key = JQuote(utf8.p,utf8.cb); free(utf8.p); }
    if (object && edit->edit) {
      JTEXT original = JNodeText(edit->slot,TRUE);
      if (original.text && original.length == keyLength && !memcmp(original.text,wide,(size_t)keyLength*sizeof(WCHAR))) {
        free(key.p);
        const FMTJSONNODE *node = &json.tree.nodes[edit->slot];
        key.cb = node->keyLen;
        key.p = malloc((size_t)key.cb+1);
        if (key.p) memcpy(key.p,json.data.p+node->start,(size_t)key.cb);
      }
      free(original.text);
    }
    free(wide);
  }
  if (!key.p) { free(value.p); JTell(IDS_JSON_ENCODING); return TRUE; }
  const BOOL comma = !edit->edit && edit->parent >= 0 && json.tree.nodes[edit->parent].children;
  const int length = value.cb+(object ? key.cb+1 : 0)+(comma ? 1 : 0);
  char *entry = malloc((size_t)length+1);
  if (!entry) { free(value.p); free(key.p); JTell(IDS_FMT_ERR_NOMEM); return TRUE; }
  int offset = 0;
  if (comma) entry[offset++] = ',';
  if (object) {
    memcpy(entry+offset,key.p,(size_t)key.cb);
    offset += key.cb;
    entry[offset++] = ':';
  }
  memcpy(entry+offset,value.p,(size_t)value.cb);
  free(value.p);
  free(key.p);
  const int start = edit->edit ? json.tree.nodes[edit->slot].start : edit->parent >= 0 ? json.tree.nodes[edit->parent].end-1 : 0;
  const int end = edit->edit ? json.tree.nodes[edit->slot].end : start;
  const BOOL ok = JChange(start,end,entry,length,edit->slot,type);
  free(entry);
  if (ok) EndDialog(dialog,IDOK);
  return TRUE;
}

static void JAddEdit(BOOL editing)
{
  if (editing && json.selected < 0) return;
  int parent = json.selected < 0 ? -1 : json.tree.nodes[json.selected].parent;
  if (!editing && json.selected >= 0 && json.tree.nodes[json.selected].type >= JSON_OBJECT) parent = json.selected;
  if (!editing && json.tree.count && parent < 0) return;
  JNODEEDIT edit = { .edit = editing, .parent = parent,
    .slot = editing ? json.selected : parent >= 0 ? json.tree.nodes[parent].next : 0 };
  ThemedDialogBoxParam(g_hInstance,MAKEINTRESOURCE(IDD_JSON_NODE),json.window,JNodeProc,(LPARAM)&edit);
}

static void JDelete(void)
{
  if (json.selected <= 0) return;
  const FMTJSONNODE node = json.tree.nodes[json.selected];
  const FMTJSONNODE parent = json.tree.nodes[node.parent];
  int start = node.start, end = node.end;
  if (node.index+1 < parent.children) end = json.tree.nodes[node.next].start;
  if (node.index+1 == parent.children && node.index) {
    int previous = node.parent+1;
    while (json.tree.nodes[previous].next != json.selected) previous = json.tree.nodes[previous].next;
    start = json.tree.nodes[previous].end;
  }
  JChange(start,end,"",0,node.parent,-1);
}

static void JDuplicate(void)
{
  if (json.selected <= 0) return;
  const FMTJSONNODE node = json.tree.nodes[json.selected];
  const int length = node.end-node.start;
  char *entry = malloc((size_t)length+1);
  if (!entry) { JTell(IDS_FMT_ERR_NOMEM); return; }
  entry[0] = ',';
  memcpy(entry+1,json.data.p+node.start,(size_t)length);
  JChange(node.end,node.end,entry,length+1,node.next,-1);
  free(entry);
}

static void JMove(BOOL down)
{
  if (json.selected <= 0) return;
  const FMTJSONNODE selected = json.tree.nodes[json.selected];
  int first = json.selected, second = selected.next;
  if (down && selected.index+1 == json.tree.nodes[selected.parent].children) return;
  if (!down) {
    if (!selected.index) return;
    first = selected.parent+1;
    while (json.tree.nodes[first].next != json.selected) first = json.tree.nodes[first].next;
    second = json.selected;
  }
  const FMTJSONNODE before = json.tree.nodes[first], after = json.tree.nodes[second];
  const int prefix = before.end-before.start, suffix = after.end-after.start;
  char *entry = malloc((size_t)prefix+suffix+1);
  if (!entry) { JTell(IDS_FMT_ERR_NOMEM); return; }
  memcpy(entry,json.data.p+after.start,(size_t)suffix);
  entry[suffix] = ',';
  memcpy(entry+suffix+1,json.data.p+before.start,(size_t)prefix);
  JChange(before.start,after.end,entry,prefix+suffix+1,down ? first+after.next-second : first,-1);
  free(entry);
}

static INT_PTR CALLBACK JFindProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
{
  if (message == WM_INITDIALOG) {
    SetDlgItemTextW(dialog,IDJ_VALUE,json.search);
    SendDlgItemMessageW(dialog,IDJ_VALUE,EM_SETLIMITTEXT,COUNTOF(json.search)-1,0);
    CenterDlgInParent(dialog);
    return TRUE;
  }
  if (message != WM_COMMAND) return FALSE;
  if (LOWORD(wParam) == IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
  if (LOWORD(wParam) != IDOK) return FALSE;
  GetDlgItemTextW(dialog,IDJ_VALUE,json.search,COUNTOF(json.search));
  EndDialog(dialog,IDOK);
  return TRUE;
}

static void JFind(BOOL next)
{
  if ((!next || !json.search[0]) && ThemedDialogBoxParam(g_hInstance,MAKEINTRESOURCE(IDD_JSON_FIND),json.window,JFindProc,0) != IDOK) return;
  if (!json.search[0]) return;
  for (int distance = 1; distance <= json.tree.count; ++distance) {
    const int slot = (max(0,json.selected)+distance)%json.tree.count;
    JTEXT key = JNodeText(slot,TRUE), value = JNodeText(slot,FALSE);
    const BOOL match = (key.text && StrStrIW(key.text,json.search)) || (value.text && StrStrIW(value.text,json.search));
    free(key.text);
    free(value.text);
    if (match) { JSelect(slot,TRUE); return; }
  }
  JStatus(IDS_JSON_NOTFOUND);
}

static void JMenu(int menu, int button)
{
  HMENU menus = LoadMenuW(g_hInstance,MAKEINTRESOURCE(IDR_JSON_MENU));
  HMENU popup = GetSubMenu(menus,menu);
  if (menu == 1) EnableMenuItem(popup,IDJ_APPLY,MF_BYCOMMAND | (json.target ? MF_ENABLED : MF_GRAYED));
  if (menu == 2) {
    const int commands[] = {IDJ_EDIT,IDJ_RENAME,IDJ_ADD,IDJ_DELETE,IDJ_DUPLICATE,IDJ_UP,IDJ_DOWN,IDJ_COPY_PATH,IDJ_COPY_NODE,IDJ_COPY_COMPACT};
    for (int index = 0; index < (int)COUNTOF(commands); ++index) {
      const BOOL root = commands[index] == IDJ_EDIT || commands[index] == IDJ_COPY_PATH ||
        commands[index] == IDJ_COPY_NODE || commands[index] == IDJ_COPY_COMPACT;
      const BOOL add = commands[index] == IDJ_ADD && (json.selected < 0 || json.tree.nodes[json.selected].type >= JSON_OBJECT);
      EnableMenuItem(popup,commands[index],MF_BYCOMMAND | (!json.code && (add || (root ? json.selected >= 0 : json.selected > 0)) ? MF_ENABLED : MF_GRAYED));
    }
  }
  RECT bounds;
  GetWindowRect(GetDlgItem(json.window,button),&bounds);
  const int command = TrackPopupMenuEx(popup,TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN,bounds.left,bounds.bottom,json.window,NULL);
  DestroyMenu(menus);
  if (command) JCommand(command);
}

static void JCommand(int command)
{
  if (!JCommitCell()) return;
  switch (command) {
    case IDJ_FORMAT: JFormat(FALSE,json.indent); return;
    case IDJ_PACK: JFormat(TRUE,json.indent); return;
    case IDJ_VALIDATE: if (JValidate(json.left)) JStatus(IDS_JSON_VALID); return;
    case IDJ_IMPORT: JMenu(0,IDJ_IMPORT); return;
    case IDJ_EXPORT: JMenu(1,IDJ_EXPORT); return;
    case IDJ_MORE: JMenu(2,IDJ_MORE); return;
    case IDJ_SELECTION: JImportDocument(FALSE,FALSE); return;
    case IDJ_DOCUMENT: JImportDocument(TRUE,FALSE); return;
    case IDJ_OPEN: JImportFile(); return;
    case IDJ_CLIPBOARD: JImportClipboard(); return;
    case IDJ_APPLY: JApply(); return;
    case IDJ_SAVE: JExportFile(); return;
    case IDJ_COPY: {
      FMTRESULT text = JRead(json.left);
      if (!text.p) { JTell(IDS_FMT_ERR_NOMEM); return; }
      JTEXT wide = JWide(text.p,text.cb);
      free(text.p);
      if (wide.text) JClipboard(wide.text,wide.length);
      free(wide.text);
      return;
    }
    case IDJ_COPY_PATH: {
      if (json.selected < 0) return;
      JTEXT path = JPath(json.selected);
      if (path.text) JClipboard(path.text,path.length);
      free(path.text);
      return;
    }
    case IDJ_COPY_NODE:
    case IDJ_COPY_COMPACT: {
      if (!JReadRight()) return;
      if (json.selected < 0) { JStatus(IDS_JSON_EMPTY); return; }
      const FMTJSONNODE node = json.tree.nodes[json.selected];
      FMTRESULT output;
      FMTERR error;
      if (!JParse(json.data.p+node.value,node.end-node.value,command == IDJ_COPY_COMPACT,&output,NULL,&error)) {
        JTell(IDS_JSON_INVALID);
        return;
      }
      JTEXT wide = JWide(output.p,output.cb);
      free(output.p);
      if (wide.text) JClipboard(wide.text,wide.length);
      free(wide.text);
      return;
    }
    case IDJ_PARSE: JReadSource(TRUE); return;
    case IDJ_WRITE: JWriteSource(); return;
    case IDJ_TREE:
      if (!JReadRight()) return;
      json.code = FALSE;
      JLayout();
      JStatus(0);
      return;
    case IDJ_CODE:
      json.code = TRUE;
      JLayout();
      JStatus(0);
      return;
    case IDJ_CLEAR:
      if (!JConfirm(IDS_JSON_CLEAR) || !JRemember()) return;
      JInstall((FMTRESULT){0},(FMTJSON){0},FALSE);
      JSet(json.left,"",0);
      json.changed = json.leftDirty = TRUE;
      json.rightDirty = json.valid = FALSE;
      JStatus(0);
      return;
    case IDJ_UNDO: JHistory(FALSE); return;
    case IDJ_REDO: JHistory(TRUE); return;
    case IDJ_ADD: JAddEdit(FALSE); return;
    case IDJ_EDIT: JAddEdit(TRUE); return;
    case IDJ_RENAME: JBeginCell(TRUE); return;
    case IDJ_DELETE: JDelete(); return;
    case IDJ_DUPLICATE: JDuplicate(); return;
    case IDJ_UP: JMove(FALSE); return;
    case IDJ_DOWN: JMove(TRUE); return;
    case IDJ_EXPAND:
    case IDJ_COLLAPSE:
      if (json.tree.count) memset(json.collapsed,command == IDJ_COLLAPSE,(size_t)json.tree.count);
      JRows();
      return;
    case IDJ_FIND: JFind(FALSE); return;
    case IDJ_NEXT: JFind(TRUE); return;
  }
}

static INT_PTR CALLBACK JToolProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
  switch (message) {
    case WM_INITDIALOG: {
      json.window = window;
      GetWindowTextW(window,json.title,COUNTOF(json.title));
      HDC dc = GetDC(window);
      json.dpi = GetDeviceCaps(dc,LOGPIXELSX);
      ReleaseDC(window,dc);
      LOGFONTW font;
      GetObjectW((HFONT)SendMessageW(window,WM_GETFONT,0,0),sizeof(font),&font);
      json.font = CreateFontIndirectW(&font);
      lstrcpyW(font.lfFaceName,L"Consolas");
      font.lfHeight = -JScale(14);
      json.mono = CreateFontIndirectW(&font);
      font.lfWeight = FW_BOLD;
      json.bold = CreateFontIndirectW(&font);
      for (UINT identifier = IDJ_FORMAT; identifier <= IDJ_MORE; ++identifier) {
        if (identifier == IDJ_SOURCE) { JControl(L"STATIC",SS_CENTERIMAGE,identifier,JText(identifier)); continue; }
        const BOOL tab = identifier == IDJ_TREE || identifier == IDJ_CODE;
        JControl(L"BUTTON",WS_TABSTOP | (tab ? BS_PUSHLIKE | BS_AUTOCHECKBOX : BS_PUSHBUTTON),identifier,JText(identifier));
      }
      JControl(L"STATIC",SS_CENTERIMAGE,IDS_JSON_INDENT,JText(IDS_JSON_INDENT));
      HWND indent = JControl(L"COMBOBOX",CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,IDJ_INDENT,L"");
      SendMessageW(indent,CB_ADDSTRING,0,(LPARAM)JText(IDS_JSON_TWO));
      SendMessageW(indent,CB_ADDSTRING,0,(LPARAM)JText(IDS_JSON_FOUR));
      SendMessageW(indent,CB_ADDSTRING,0,(LPARAM)L"Tab");
      SendMessageW(indent,CB_SETCURSEL,0,0);
      json.left = JControl(L"Scintilla",WS_TABSTOP | WS_BORDER,IDJ_LEFT,L"");
      json.right = JControl(L"Scintilla",WS_TABSTOP | WS_BORDER,IDJ_RIGHT,L"");
      json.grid = JControl(L"notepad2mdJsonGrid",WS_TABSTOP | WS_BORDER | WS_VSCROLL | WS_CLIPCHILDREN,IDJ_GRID,L"");
      json.cell = CreateWindowExW(WS_EX_CLIENTEDGE,L"Scintilla",L"",WS_CHILD | WS_TABSTOP,0,0,0,0,
        json.grid,(HMENU)(UINT_PTR)IDJ_CELL,g_hInstance,NULL);
      JInitEditor(json.left,TRUE);
      JInitEditor(json.right,TRUE);
      JInitEditor(json.cell,FALSE);
      JControl(L"STATIC",SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS,IDJ_STATUS,L"");
      JControl(L"STATIC",SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS,IDJ_PATH,L"");
      JControl(L"STATIC",SS_RIGHT | SS_CENTERIMAGE,IDJ_SIZE,L"");
      JLayout();
      if (JImportDocument(FALSE,TRUE) && JSci(json.left,GETLENGTH,0,0)) JReadSource(FALSE);
      JStatus(0);
      CenterDlgInParent(window);
      return TRUE;
    }
    case WM_GETMINMAXINFO: {
      MINMAXINFO *limits = (MINMAXINFO *)lParam;
      limits->ptMinTrackSize.x = JScale(760);
      limits->ptMinTrackSize.y = JScale(460);
      return TRUE;
    }
    case WM_SIZE:
      if (!json.left || wParam == SIZE_MINIMIZED) return TRUE;
      if (!JCommitCell()) return TRUE;
      JLayout();
      return TRUE;
    case WM_ERASEBKGND: {
      RECT bounds;
      GetClientRect(window,&bounds);
      FillRect((HDC)wParam,&bounds,GetSysColorBrush(COLOR_BTNFACE));
      return TRUE;
    }
    case WM_COMMAND:
      if (LOWORD(wParam) == IDCANCEL) { SendMessageW(window,WM_CLOSE,0,0); return TRUE; }
      if (LOWORD(wParam) == IDJ_INDENT && HIWORD(wParam) == CBN_SELCHANGE) {
        if (JCommitCell()) JFormat(FALSE,(int)SendDlgItemMessageW(window,IDJ_INDENT,CB_GETCURSEL,0,0));
        return TRUE;
      }
      if (HIWORD(wParam) != BN_CLICKED) return FALSE;
      JCommand(LOWORD(wParam));
      return TRUE;
    case WM_NOTIFY: {
      struct SCNotification *event = (struct SCNotification *)lParam;
      const HWND editor = event->nmhdr.hwndFrom;
      if (json.updating || (editor != json.left && editor != json.right)) return FALSE;
      if (event->nmhdr.code == SCN_MODIFIED) {
        if (event->modificationType & (SC_MOD_BEFOREINSERT | SC_MOD_BEFOREDELETE)) {
          const DWORD tick = GetTickCount();
          if (json.editWindow != editor || tick-json.editTick > 650) JRemember();
          json.editWindow = editor;
          json.editTick = tick;
        }
        if (event->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) {
          json.changed = TRUE;
          if (editor == json.left) { json.leftDirty = TRUE; json.valid = FALSE; }
          if (editor == json.right) { json.rightDirty = TRUE; json.codeDirty = TRUE; }
          JStatus(0);
        }
      }
      if (event->nmhdr.code == SCN_UPDATEUI && editor == json.left && !json.leftDirty && !json.rightDirty &&
          !json.selecting && GetFocus() == editor && (event->updated & SC_UPDATE_SELECTION)) {
        const int position = (int)JSci(editor,GETCURRENTPOS,0,0);
        for (int index = json.tree.count-1; index >= 0; --index) {
          if (position < json.tree.nodes[index].source || position > json.tree.nodes[index].sourceEnd) continue;
          JSelect(index,FALSE);
          break;
        }
      }
      return FALSE;
    }
    case WM_CLOSE:
      if (!JCommitCell() || (json.changed && !JConfirm(IDS_JSON_DISCARD))) return TRUE;
      DestroyWindow(window);
      return TRUE;
    case WM_DESTROY:
      JFreeRows();
      free(json.data.p);
      free(json.tree.nodes);
      free(json.collapsed);
      for (int index = 0; index < json.undoCount; ++index) JFreeSnapshot(&json.undo[index]);
      for (int index = 0; index < json.redoCount; ++index) JFreeSnapshot(&json.redo[index]);
      DeleteObject(json.font);
      DeleteObject(json.mono);
      DeleteObject(json.bold);
      json.window = NULL;
      return TRUE;
  }
  return FALSE;
}

void JsonToolShow(HWND owner, HWND editor)
{
  if (json.window) {
    ShowWindow(json.window,SW_RESTORE);
    SetForegroundWindow(json.window);
    return;
  }
  ZeroMemory(&json,sizeof(json));
  json.owner = owner;
  json.editor = editor;
  json.selected = -1;
  WNDCLASSW type = { .style = CS_DBLCLKS, .lpfnWndProc = JGridProc, .hInstance = g_hInstance,
    .hCursor = LoadCursor(NULL,IDC_ARROW), .lpszClassName = L"notepad2mdJsonGrid" };
  RegisterClassW(&type);
  HWND window = CreateThemedDialogParam(g_hInstance,MAKEINTRESOURCE(IDD_JSON_TOOL),owner,JToolProc,0);
  if (!window) return;
  RECT work;
  SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
  const int width = min(JScale(1056),work.right-work.left), height = min(JScale(710),work.bottom-work.top);
  SetWindowPos(window,NULL,work.left+(work.right-work.left-width)/2,work.top+(work.bottom-work.top-height)/2,width,height,SWP_NOZORDER);
  ShowWindow(window,SW_SHOW);
}

BOOL JsonToolClose(void)
{
  if (!json.window) return TRUE;
  SendMessageW(json.window,WM_CLOSE,0,0);
  return !json.window;
}

BOOL JsonToolMessage(MSG *message)
{
  if (!json.window || (message->hwnd != json.window && !IsChild(json.window,message->hwnd))) return FALSE;
  if (message->message == WM_KEYDOWN || message->message == WM_SYSKEYDOWN) {
    const BOOL control = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    const BOOL cell = message->hwnd == json.cell;
    const BOOL tree = message->hwnd == json.grid;
    const WPARAM key = message->wParam;
    if (cell && key == VK_ESCAPE) { ShowWindow(json.cell,SW_HIDE); SetFocus(json.grid); return TRUE; }
    if (cell && key == VK_RETURN && !shift) { if (JCommitCell()) SetFocus(json.grid); return TRUE; }
    if (control && (key == 'Z' || key == 'Y')) {
      if (cell) { SendMessageW(json.cell,key == 'Y' || shift ? SCI_REDO : SCI_UNDO,0,0); return TRUE; }
      JHistory(key == 'Y' || shift);
      return TRUE;
    }
    if (key == VK_F3) { JFind(TRUE); return TRUE; }
    if (control && key == 'F') { JCommand(IDJ_FIND); return TRUE; }
    if (tree && key == VK_F2) { JBeginCell(TRUE); return TRUE; }
    if (tree && key == VK_RETURN) { JBeginCell(FALSE); return TRUE; }
    if (tree && key == VK_DELETE) { JCommand(IDJ_DELETE); return TRUE; }
    if (tree && key == VK_INSERT) { JCommand(IDJ_ADD); return TRUE; }
    if (tree && GetKeyState(VK_MENU) < 0 && (key == VK_UP || key == VK_DOWN)) { JMove(key == VK_DOWN); return TRUE; }
    if (key == VK_TAB && !cell && !control) {
      SetFocus(GetNextDlgTabItem(json.window,GetFocus(),shift));
      return TRUE;
    }
  }
  if (message->message == WM_LBUTTONDOWN && message->hwnd != json.cell && !JCommitCell()) return TRUE;
  if (message->hwnd == json.left || message->hwnd == json.right || message->hwnd == json.cell || message->hwnd == json.grid) {
    TranslateMessage(message);
    DispatchMessageW(message);
    return TRUE;
  }
  if (!IsDialogMessageW(json.window,message)) { TranslateMessage(message); DispatchMessageW(message); }
  return TRUE;
}
