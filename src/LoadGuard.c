#include <windows.h>
#include "LoadGuard.h"

BOOL LG_DocTooLarge(ULONGLONG cbDoc)
{
  return cbDoc > LG_EDITOR_MAX_DOC;
}

BOOL LG_NeedsPlainText(ULONGLONG cbFile)
{
  return cbFile > LG_PLAINTEXT_THRESHOLD;
}

BOOL LG_MulAdd(ULONGLONG a, ULONGLONG b, ULONGLONG extra, ULONGLONG limit, ULONGLONG *out)
{
  ULONGLONG room;

  if (out == NULL)
    return FALSE;
  *out = 0;

  if (limit < extra)
    return FALSE;
  room = limit - extra;

  if (a != 0 && b > room / a)
    return FALSE;

  *out = a * b + extra;
  return TRUE;
}

int LG_IncompleteTail(ULONGLONG cbBytes, int iUnit)
{
  if (iUnit <= 0)
    return 0;
  return (int)(cbBytes % (ULONGLONG)iUnit);
}

void LG_FormatSize(ULONGLONG cb, WCHAR *psz, int cch)
{
  ULONGLONG kb, mb;

  if (!psz || cch <= 0)
    return;

  kb = cb / 1024;
  if (kb < 1024) {
    wsprintfW(psz, L"%u KB", (unsigned)kb);
    return;
  }

  mb = kb / 1024;
  if (mb < 1024) {
    wsprintfW(psz, L"%u.%u MB", (unsigned)mb, (unsigned)((kb % 1024) * 10 / 1024));
    return;
  }

  wsprintfW(psz, L"%u.%u GB", (unsigned)(mb / 1024), (unsigned)((mb % 1024) * 10 / 1024));
}
