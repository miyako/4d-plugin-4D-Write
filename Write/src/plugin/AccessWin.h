// UI Automation for the area that has the keyboard (ACC-1 to ACC-3). HostWin.cpp owns the window procedure and
// says which area is typing; everything a screen reader asks is answered from TextInputClient.
#pragma once
#include "Adapter.h"
#if defined(_WIN32)
#include <windows.h>

namespace wr::plugin {

// All on the thread of the window, and never with an area lock.
void accessBegin(TextInputClient&, HWND, const Rect& areaInWindow);   // also moves an area that is known
void accessEnd();                                                     // the client may be gone after this
bool accessAnswer(HWND, WPARAM, LPARAM, LRESULT&);                    // WM_GETOBJECT. False: not for us
void accessChanged();                                                 // tells listeners what is new; cheap without any

}  // namespace wr::plugin
#endif
