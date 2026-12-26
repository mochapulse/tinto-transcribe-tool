#include "accessibility.hpp"

#include <ole2.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <wrl/implements.h>

using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;

namespace tinto::tray {

namespace {

void SetText(VARIANT* out, const wchar_t* text) {
  out->vt = VT_BSTR;
  out->bstrVal = SysAllocString(text);
}
void SetBool(VARIANT* out, bool value) {
  out->vt = VT_BOOL;
  out->boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
}

bool Find(IAccessibleHost& host, int id, AccessibleItem& out) {
  for (const auto& item : host.Items()) {
    if (item.id == id) {
      out = item;
      return true;
    }
  }
  return false;
}

UiaRect ScreenBox(HWND window, RECT box) {
  MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&box), 2);
  return {static_cast<double>(box.left), static_cast<double>(box.top),
          static_cast<double>(box.right - box.left), static_cast<double>(box.bottom - box.top)};
}

class Root;

class Item : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IRawElementProviderSimple,
                                 IRawElementProviderFragment, IInvokeProvider> {
 public:
  Item(HWND window, IAccessibleHost& host, int id) : window_(window), host_(host), id_(id) {}

  IFACEMETHODIMP get_ProviderOptions(ProviderOptions* out) override {
    *out = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider |
                                        ProviderOptions_UseComThreading);
    return S_OK;
  }
  IFACEMETHODIMP GetPatternProvider(PATTERNID pattern, IUnknown** out) override {
    *out = nullptr;
    AccessibleItem item;
    if (pattern == UIA_InvokePatternId && Find(host_, id_, item) && item.role) {
      *out = static_cast<IInvokeProvider*>(this);
      AddRef();
    }
    return S_OK;
  }
  IFACEMETHODIMP GetPropertyValue(PROPERTYID property, VARIANT* out) override {
    VariantInit(out);
    AccessibleItem item;
    if (!Find(host_, id_, item)) return UIA_E_ELEMENTNOTAVAILABLE;
    switch (property) {
      case UIA_NamePropertyId: SetText(out, item.name.c_str()); break;
      case UIA_AutomationIdPropertyId:
        SetText(out, (L"tinto-" + std::to_wstring(id_)).c_str());
        break;
      case UIA_ControlTypePropertyId:
        out->vt = VT_I4;
        out->lVal = !item.role                   ? UIA_TextControlTypeId
                    : *item.role == Role::kTab      ? UIA_TabItemControlTypeId
                    : *item.role == Role::kMenuItem ? UIA_MenuItemControlTypeId
                                                    : UIA_ButtonControlTypeId;
        break;
      case UIA_IsEnabledPropertyId: SetBool(out, item.enabled); break;
      case UIA_IsKeyboardFocusablePropertyId: SetBool(out, item.role && item.enabled); break;
      case UIA_HasKeyboardFocusPropertyId: SetBool(out, item.focused); break;
      case UIA_IsControlElementPropertyId:
      case UIA_IsContentElementPropertyId: SetBool(out, true); break;
      default: break;
    }
    return S_OK;
  }
  IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** out) override {
    *out = nullptr;
    return S_OK;
  }
  IFACEMETHODIMP Navigate(NavigateDirection direction,
                          IRawElementProviderFragment** out) override;
  IFACEMETHODIMP GetRuntimeId(SAFEARRAY** out) override {
    const int parts[] = {UiaAppendRuntimeId, id_};
    *out = SafeArrayCreateVector(VT_I4, 0, 2);
    if (!*out) return E_OUTOFMEMORY;
    for (LONG i = 0; i < 2; ++i) SafeArrayPutElement(*out, &i, const_cast<int*>(&parts[i]));
    return S_OK;
  }
  IFACEMETHODIMP get_BoundingRectangle(UiaRect* out) override {
    AccessibleItem item;
    if (!Find(host_, id_, item)) return UIA_E_ELEMENTNOTAVAILABLE;
    *out = ScreenBox(window_, item.client);
    return S_OK;
  }
  IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** out) override {
    *out = nullptr;
    return S_OK;
  }
  IFACEMETHODIMP SetFocus() override {
    AccessibleItem item;
    if (!Find(host_, id_, item)) return UIA_E_ELEMENTNOTAVAILABLE;
    if (item.role && item.enabled) host_.Focus(id_);
    return S_OK;
  }
  IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** out) override;
  IFACEMETHODIMP Invoke() override {
    AccessibleItem item;
    if (!Find(host_, id_, item)) return UIA_E_ELEMENTNOTAVAILABLE;
    if (!item.enabled) return UIA_E_ELEMENTNOTENABLED;
    host_.Invoke(id_);
    return S_OK;
  }

 private:
  HWND window_;
  IAccessibleHost& host_;
  int id_;
};

class Root : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IRawElementProviderSimple,
                                 IRawElementProviderFragment, IRawElementProviderFragmentRoot> {
 public:
  Root(HWND window, IAccessibleHost& host) : window_(window), host_(host) {}

  IFACEMETHODIMP get_ProviderOptions(ProviderOptions* out) override {
    *out = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider |
                                        ProviderOptions_UseComThreading);
    return S_OK;
  }
  IFACEMETHODIMP GetPatternProvider(PATTERNID, IUnknown** out) override {
    *out = nullptr;
    return S_OK;
  }
  IFACEMETHODIMP GetPropertyValue(PROPERTYID property, VARIANT* out) override {
    VariantInit(out);
    if (property == UIA_NamePropertyId) SetText(out, host_.Title().c_str());
    if (property == UIA_ControlTypePropertyId) {
      out->vt = VT_I4;
      out->lVal = UIA_PaneControlTypeId;
    }
    return S_OK;
  }
  IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** out) override {
    return UiaHostProviderFromHwnd(window_, out);
  }
  IFACEMETHODIMP Navigate(NavigateDirection direction,
                          IRawElementProviderFragment** out) override {
    *out = nullptr;
    const auto items = host_.Items();
    if (items.empty()) return S_OK;
    if (direction == NavigateDirection_FirstChild) *out = Child(items.front().id).Detach();
    if (direction == NavigateDirection_LastChild) *out = Child(items.back().id).Detach();
    return S_OK;
  }
  IFACEMETHODIMP GetRuntimeId(SAFEARRAY** out) override {
    *out = nullptr;
    return S_OK;
  }
  IFACEMETHODIMP get_BoundingRectangle(UiaRect* out) override {
    *out = {};
    return S_OK;
  }
  IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** out) override {
    *out = nullptr;
    return S_OK;
  }
  IFACEMETHODIMP SetFocus() override { return S_OK; }
  IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** out) override {
    *out = this;
    AddRef();
    return S_OK;
  }
  IFACEMETHODIMP ElementProviderFromPoint(double x, double y,
                                          IRawElementProviderFragment** out) override {
    *out = nullptr;
    POINT point = {static_cast<LONG>(x), static_cast<LONG>(y)};
    ScreenToClient(window_, &point);
    for (const auto& item : host_.Items()) {
      if (PtInRect(&item.client, point)) *out = Child(item.id).Detach();
    }
    return S_OK;
  }
  IFACEMETHODIMP GetFocus(IRawElementProviderFragment** out) override {
    *out = nullptr;
    for (const auto& item : host_.Items()) {
      if (item.focused) *out = Child(item.id).Detach();
    }
    return S_OK;
  }

  ComPtr<IRawElementProviderFragment> Child(int id) {
    ComPtr<IRawElementProviderFragment> fragment;
    Make<Item>(window_, host_, id).As(&fragment);
    return fragment;
  }

 private:
  HWND window_;
  IAccessibleHost& host_;
};

IFACEMETHODIMP Item::Navigate(NavigateDirection direction, IRawElementProviderFragment** out) {
  *out = nullptr;
  auto root = Make<Root>(window_, host_);
  if (direction == NavigateDirection_Parent) {
    *out = root.Detach();
    return S_OK;
  }
  const int step = direction == NavigateDirection_NextSibling       ? 1
                   : direction == NavigateDirection_PreviousSibling ? -1
                                                                    : 0;
  const auto items = host_.Items();
  for (int i = 0; step != 0 && i < static_cast<int>(items.size()); ++i) {
    const int next = i + step;
    if (items[i].id == id_ && next >= 0 && next < static_cast<int>(items.size())) {
      *out = root->Child(items[next].id).Detach();
    }
  }
  return S_OK;
}

IFACEMETHODIMP Item::get_FragmentRoot(IRawElementProviderFragmentRoot** out) {
  *out = Make<Root>(window_, host_).Detach();
  return S_OK;
}

}  // namespace

LRESULT AccessibleObject(HWND window, WPARAM wParam, LPARAM lParam, IAccessibleHost& host) {
  if (static_cast<long>(lParam) != static_cast<long>(UiaRootObjectId)) {
    return DefWindowProcW(window, WM_GETOBJECT, wParam, lParam);
  }
  return UiaReturnRawElementProvider(window, wParam, lParam, Make<Root>(window, host).Get());
}

void AccessibleFocusChanged(HWND window, IAccessibleHost& host, int id) {
  if (!UiaClientsAreListening()) return;
  ComPtr<IRawElementProviderSimple> item;
  if (SUCCEEDED(Make<Item>(window, host, id).As(&item))) {
    UiaRaiseAutomationEvent(item.Get(), UIA_AutomationFocusChangedEventId);
  }
}

void AccessibleStructureChanged(HWND window, IAccessibleHost& host) {
  if (!UiaClientsAreListening()) return;
  auto root = Make<Root>(window, host);
  UiaRaiseStructureChangedEvent(root.Get(), StructureChangeType_ChildrenInvalidated, nullptr, 0);
}

void AccessibleDisconnect(HWND window) {
  UiaReturnRawElementProvider(window, 0, 0, nullptr);
}

}  // namespace tinto::tray
