#ifndef MDCMD_H
#define MDCMD_H

extern BOOL bMdListContinue;

// Runs one IDM_MD_* command.
void MdCmd_Run(HWND hwndParent,HWND hwndEdit,int iCmd);
// pszCurFile seeds the Export HTML file name and folder (may be NULL).
void MdCmd_RunEx(HWND hwndParent,HWND hwndEdit,int iCmd,LPCWSTR pszCurFile);

// Enter was just typed: continues or ends a Markdown list/quote. Returns TRUE
// when handled, so the caller skips auto-indent.
BOOL MdCmd_OnNewLine(HWND hwndEdit);

// Ctrl+V hooks for Markdown documents. Each returns TRUE when it handled the
// paste; FALSE means "do a normal paste".
BOOL MdCmd_PasteLink(HWND hwndEdit,BOOL bForce);
BOOL MdCmd_CanPasteImage(void);
BOOL MdCmd_PasteImage(HWND hwndParent,HWND hwndEdit,LPCWSTR pszCurFile);

#endif // MDCMD_H
