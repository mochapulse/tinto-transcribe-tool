// UI Automation for the drawn panel: the window is a fragment root whose children are the status
// text and the controls.
#pragma once

#include <windows.h>

#include <optional>
#include <string>
#include <vector>

#include "panel/model.hpp"

namespace tinto::tray {

struct AccessibleItem {
  int id = 0;  // 0 is the status text; else Control::id
  std::wstring name;
  RECT client{};  // in physical pixels of the window
  std::optional<Role> role;  // none for the status text
  bool enabled = true;
  bool focused = false;
};

// Implemented by the window. Calls arrive on the UI thread.
class IAccessibleHost {
 public:
  virtual std::wstring Title() = 0;
  virtual std::vector<AccessibleItem> Items() = 0;
  virtual void Invoke(int id) = 0;  // must return before acting
  virtual void Focus(int id) = 0;   // moves the keyboard focus to a control

 protected:
  ~IAccessibleHost() = default;
};

LRESULT AccessibleObject(HWND window, WPARAM wParam, LPARAM lParam, IAccessibleHost& host);
void AccessibleFocusChanged(HWND window, IAccessibleHost& host, int id);
void AccessibleStructureChanged(HWND window, IAccessibleHost& host);
void AccessibleDisconnect(HWND window);

}  // namespace tinto::tray
