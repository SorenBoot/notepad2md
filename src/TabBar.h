#pragma once

#define WM_TAB_ACTIVATE (WM_APP+40)
#define WM_TAB_CLOSE (WM_APP+41)
#define WM_TAB_MOVE (WM_APP+42)

HWND TabBarCreate(HWND parent,HINSTANCE instance);
int TabBarHeight(void);
void TabBarRefresh(void);
void TabBarMenu(void);
