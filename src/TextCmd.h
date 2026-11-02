/******************************************************************************
*
* notepad2md
*
* TextCmd.h
*   Edit-menu glue for TextTools (TT_*) and CodecTools (CT_*).
*
******************************************************************************/
#ifndef TEXTCMD_H
#define TEXTCMD_H

#include <windows.h>

// Runs one of the text/codec commands (IDM_EDIT_* from resource.h, including
// IDM_EDIT_URLENCODE/URLDECODE and IDM_EDIT_ESCAPECCHARS/UNESCAPECCHARS).
// hwndParent owns the dialogs. Unknown IDs are ignored.
void TextCmd_Run(HWND hwndParent,HWND hwndEdit,int iCmd);

#endif // TEXTCMD_H
