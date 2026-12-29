#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void ToolsShow(HWND owner, HWND editor, int command);
BOOL ToolsMessage(MSG *message);
BOOL ToolsClose(void);

#ifdef __cplusplus
}
#endif
