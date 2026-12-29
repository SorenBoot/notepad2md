/******************************************************************************
*
*
* notepad2md
*
* FormatCmd.h
*   GUI glue for the document formatter.
*
*
******************************************************************************/

#ifndef FORMATCMD_H
#define FORMATCMD_H

/* iCmd: IDM_FORMAT_DOC / IDM_FORMAT_MINIFY / IDM_FORMAT_VALIDATE */
void FormatDoCmd(HWND,int);
UINT FormatErrMsgId(int);

#endif // FORMATCMD_H
