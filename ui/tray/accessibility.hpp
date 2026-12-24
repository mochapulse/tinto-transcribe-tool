// UI Automation for the drawn panel: the window is a fragment root whose children are the status
// text and the buttons.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

namespace tinto::tray {

struct AccessibleItem {
  int id = 0;  // 0 is the status text; buttons are 1 + their index
  std::wstring name;
  RECT client{};  // in physical pixels of the window
  bool button = false;
  bool enabled = true;
  bool focused = false;
};

// Implemented by the window. Calls arrive on the UI thread.
class IAccessibleHost {
 public:
  virtual std::vector<AccessibleItem> Items() = 0;
  virtual void Invoke(int id) = 0;  // must return before acting

 protected:
  ~IAccessibleHost() = default;
};

LRESULT AccessibleObject(HWND window, WPARAM wParam, LPARAM lParam, IAccessibleHost& host);
void AccessibleFocusChanged(HWND window, IAccessibleHost& host, int id);
void AccessibleDisconnect(HWND window);

}  // namespace tinto::tray
