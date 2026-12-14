#include "stdafx.h"
#include <resource.h>
#include <InputModeIcon.h>
#include <WanxiangMenu.h>
#include <thread>
#include <shellapi.h>
#include "WeaselTSF.h"
#include "LanguageBar.h"
#include "CandidateList.h"
#include <WeaselUtility.h>

static const DWORD LANGBARITEMSINK_COOKIE = 0x42424242;

static HMENU LoadLanguageBarMenu() {
  const LANGID langid = get_language_id();
  const UINT resource = langid == TEXTSERVICE_LANGID_HANS ? IDR_MENU_POPUP_HANS :
                        langid == TEXTSERVICE_LANGID_HANT ? IDR_MENU_POPUP_HANT :
                        IDR_MENU_POPUP;
  return LoadMenuW(g_hInst, MAKEINTRESOURCEW(resource));
}

// The shell can also ask TSF to build an ITfMenu. It owns that menu's
// presentation and outer frame; supply the same glyphs using its bitmap API.
static void HMENU2ITfMenu(HMENU menu, ITfMenu* target,
                          std::vector<HBITMAP>& retained_icons) {
  const auto palette = weasel::NativeMenuPalette(IsSystemDarkMode());
  POINT point{};
  GetCursorPos(&point);
  const int size = (std::min)(128, MulDiv(16, weasel::MenuDpi(point), 96));
  const int count = GetMenuItemCount(menu);
  for (int i = 0; i < count; ++i) {
    MENUITEMINFOW info{sizeof(info)};
    info.fMask = MIIM_FTYPE | MIIM_ID | MIIM_STATE;
    if (!GetMenuItemInfoW(menu, i, TRUE, &info)) continue;
    if (info.fType & MFT_SEPARATOR) {
      target->AddMenuItem(info.wID, TF_LBMENUF_SEPARATOR, nullptr, nullptr,
                          nullptr, 0, nullptr);
      continue;
    }
    auto label = weasel::ReadMenuLabel(menu, i);
    DWORD flags = 0;
    if (info.fState & (MFS_DISABLED | MFS_GRAYED)) flags |= TF_LBMENUF_GRAYED;
    if (info.fState & MFS_CHECKED) flags |= TF_LBMENUF_CHECKED;
    HBITMAP mask = nullptr;
    HBITMAP icon = weasel::CreateMenuIcon(info.wID, size,
        flags & TF_LBMENUF_GRAYED ? palette.muted : palette.icon, &mask);
    const HRESULT result = target->AddMenuItem(info.wID, flags, icon, mask,
        label.c_str(), static_cast<ULONG>(label.size()), nullptr);
    // Keep input bitmaps alive for the system-owned menu, including an
    // in-process ITfMenu. Free the previous batch on the next InitMenu.
    if (SUCCEEDED(result) && icon) {
      retained_icons.push_back(icon);
      if (mask) retained_icons.push_back(mask);
    } else {
      if (icon) DeleteObject(icon);
      if (mask) DeleteObject(mask);
      if (FAILED(result))
        target->AddMenuItem(info.wID, flags, nullptr, nullptr, label.c_str(),
                            static_cast<ULONG>(label.size()), nullptr);
    }
  }
}

// Setup is a Win32 application; both TSF architectures read that registry view.
static LONG ReadWanxiangRoot(std::wstring& dir) {
  return RegGetStringValue(HKEY_LOCAL_MACHINE, WEASEL_REG_KEY, L"WanxiangRoot",
                           dir, KEY_WOW64_32KEY);
}

static bool open(const std::wstring& path) {
  return (uintptr_t)ShellExecuteW(NULL, L"open", path.c_str(), NULL, NULL,
                                  SW_SHOWNORMAL) > 32;
}

CLangBarItemButton::CLangBarItemButton(com_ptr<WeaselTSF> pTextService,
                                       REFGUID guid,
                                       weasel::UIStyle& style)
    : _status(0),
      _style(style),
      _current_schema_zhung_icon(),
      _current_schema_ascii_icon() {
  DllAddRef();

  _pLangBarItemSink = NULL;
  _cRef = 1;
  _pTextService = pTextService;
  _guid = guid;
  ascii_mode = false;
  caps_lock = (::GetKeyState(VK_CAPITAL) & 1) != 0;
  _dark_taskbar = IsSystemDarkMode();
  StartThemeWatch();
}

CLangBarItemButton::~CLangBarItemButton() {
  StopThemeWatch();
  for (auto bitmap : _menu_icons) DeleteObject(bitmap);
  DllRelease();
}

namespace {
constexpr UINT WM_WANXIANG_THEME_REFRESH = WM_APP + 1;
}

void CLangBarItemButton::StartThemeWatch() {
  // A hidden top-level window receives WM_SETTINGCHANGE broadcasts even
  // when no candidate window is open. Message-only windows do not.
  _theme_window_class = L"WanxiangLangBarTheme_" +
      std::to_wstring(reinterpret_cast<ULONG_PTR>(this));
  WNDCLASSW wc = {};
  wc.lpfnWndProc = ThemeWindowProc;
  wc.hInstance = g_hInst;
  wc.lpszClassName = _theme_window_class.c_str();
  if (!RegisterClassW(&wc)) {
    _theme_window_class.clear();
    return;
  }
  _theme_window = CreateWindowExW(
      WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, _theme_window_class.c_str(), L"",
      WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, g_hInst, this);
  if (!_theme_window)
    StopThemeWatch();
}

void CLangBarItemButton::StopThemeWatch() {
  if (_theme_window) {
    DestroyWindow(_theme_window);
    _theme_window = nullptr;
  }
  if (!_theme_window_class.empty()) {
    UnregisterClassW(_theme_window_class.c_str(), g_hInst);
    _theme_window_class.clear();
  }
}

LRESULT CALLBACK CLangBarItemButton::ThemeWindowProc(
    HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  if (msg == WM_NCCREATE) {
    const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lparam);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                      reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
  }
  auto* self = reinterpret_cast<CLangBarItemButton*>(
      GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
      // Notify TSF asynchronously; never call its sink during a shell broadcast.
      PostMessageW(hwnd, WM_WANXIANG_THEME_REFRESH, 0, 0);
      return 0;
    case WM_WANXIANG_THEME_REFRESH:
      if (self) {
        self->AddRef();
        self->RefreshIconTheme();
        self->Release();
      }
      return 0;
    case WM_NCDESTROY:
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void CLangBarItemButton::RefreshIconTheme() {
  const bool dark = IsSystemDarkMode();
  if (dark == _dark_taskbar)
    return;
  _dark_taskbar = dark;
  if (_pLangBarItemSink)
    _pLangBarItemSink->OnUpdate(TF_LBI_ICON);
}

STDMETHODIMP CLangBarItemButton::QueryInterface(REFIID riid, void** ppvObject) {
  if (ppvObject == NULL)
    return E_INVALIDARG;

  *ppvObject = NULL;
  if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfLangBarItem) ||
      IsEqualIID(riid, IID_ITfLangBarItemButton))
    *ppvObject = (ITfLangBarItemButton*)this;
  else if (IsEqualIID(riid, IID_ITfSource))
    *ppvObject = (ITfSource*)this;

  if (*ppvObject) {
    AddRef();
    return S_OK;
  }
  return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CLangBarItemButton::AddRef() {
  return ++_cRef;
}

STDMETHODIMP_(ULONG) CLangBarItemButton::Release() {
  LONG cr = --_cRef;
  assert(_cRef >= 0);
  if (_cRef == 0)
    delete this;
  return cr;
}

STDMETHODIMP CLangBarItemButton::GetInfo(TF_LANGBARITEMINFO* pInfo) {
  pInfo->clsidService = c_clsidTextService;
  pInfo->guidItem = _guid;
  pInfo->dwStyle = TF_LBI_STYLE_BTN_BUTTON | TF_LBI_STYLE_BTN_MENU |
                   TF_LBI_STYLE_SHOWNINTRAY;
  pInfo->ulSort = 1;
  lstrcpyW(pInfo->szDescription, L"Wanxiang Pinyin");
  return S_OK;
}

STDMETHODIMP CLangBarItemButton::GetStatus(DWORD* pdwStatus) {
  *pdwStatus = _status;
  return S_OK;
}

STDMETHODIMP CLangBarItemButton::Show(BOOL fShow) {
  if (fShow)
    RefreshIconTheme();
  SetLangbarStatus(TF_LBI_STATUS_HIDDEN, fShow ? FALSE : TRUE);
  return S_OK;
}

static LANGID GetActiveProfileLangId() {
  CComPtr<ITfInputProcessorProfileMgr> pInputProcessorProfileMgr;
  HRESULT hr = pInputProcessorProfileMgr.CoCreateInstance(
      CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_ALL);
  if (FAILED(hr))
    return MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);

  TF_INPUTPROCESSORPROFILE profile;
  hr = pInputProcessorProfileMgr->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD,
                                                   &profile);
  if (FAILED(hr))
    return MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
  return profile.langid;
}

STDMETHODIMP CLangBarItemButton::GetTooltipString(BSTR* pbstrToolTip) {
  LANGID langid = get_language_id();
  if (langid == TEXTSERVICE_LANGID_HANS) {
    *pbstrToolTip = SysAllocString(L"左键切换模式，右键打开菜单");
  } else if (langid == TEXTSERVICE_LANGID_HANT) {
    *pbstrToolTip = SysAllocString(L"左鍵切換模式，右鍵打開菜單");
  } else {
    *pbstrToolTip = SysAllocString(
        L"Left-click to switch modes\n\nRight-click for more options");
  }

  return (*pbstrToolTip == NULL) ? E_OUTOFMEMORY : S_OK;
}

STDMETHODIMP CLangBarItemButton::OnClick(TfLBIClick click,
                                         POINT pt,
                                         const RECT* prcArea) {
  if (click == TF_LBI_CLK_LEFT) {
    _pTextService->_HandleLangBarMenuSelect(
        ascii_mode ? ID_WEASELTRAY_DISABLE_ASCII : ID_WEASELTRAY_ENABLE_ASCII);
    ascii_mode = !ascii_mode;
    if (_pLangBarItemSink) {
      _pLangBarItemSink->OnUpdate(TF_LBI_STATUS | TF_LBI_ICON);
    }
  } else if (click == TF_LBI_CLK_RIGHT) {
    /* Open menu */
    HWND hwnd = _pTextService->_GetFocusedContextWindow();
    if (hwnd != NULL) {
      HMENU menu = LoadLanguageBarMenu();
      if (!menu) return S_OK;
      HMENU popupMenu = GetSubMenu(menu, 0);
      const UINT wID = weasel::TrackWanxiangPopupMenu(
          popupMenu, hwnd, pt, IsSystemDarkMode(), TPM_HORPOSANIMATION | TPM_NONOTIFY);
      DestroyMenu(menu);
      if (wID) _pTextService->_HandleLangBarMenuSelect(wID);
    }
  }
  return S_OK;
}

STDMETHODIMP CLangBarItemButton::InitMenu(ITfMenu* pMenu) {
  if (!pMenu) return E_INVALIDARG;
  HMENU menu = LoadLanguageBarMenu();
  if (!menu) return E_FAIL;
  for (auto bitmap : _menu_icons) DeleteObject(bitmap);
  _menu_icons.clear();
  HMENU popupMenu = GetSubMenu(menu, 0);
  if (!popupMenu) {
    DestroyMenu(menu);
    return E_FAIL;
  }
  try {
    _menu_icons.reserve(static_cast<size_t>((std::max)(0, GetMenuItemCount(popupMenu))) * 2);
    HMENU2ITfMenu(popupMenu, pMenu, _menu_icons);
  } catch (...) {
    DestroyMenu(menu);
    return E_OUTOFMEMORY;
  }
  DestroyMenu(menu);
  return S_OK;
}

STDMETHODIMP CLangBarItemButton::OnMenuSelect(UINT wID) {
  _pTextService->_HandleLangBarMenuSelect(wID);
  return S_OK;
}

STDMETHODIMP CLangBarItemButton::GetIcon(HICON* phIcon) {
  if (!phIcon)
    return E_INVALIDARG;
  *phIcon = NULL;
  if (!_theme_window)
    _dark_taskbar = IsSystemDarkMode();
  const auto mode = weasel::SelectInputMode(ascii_mode, caps_lock);
  // Preserve explicit schema icons for Chinese/lowercase. Uppercase has its
  // own built-in icon so a custom ASCII icon cannot hide the lock state.
  const auto& custom = mode == weasel::InputMode::Chinese
                           ? _style.current_zhung_icon
                           : _style.current_ascii_icon;
  const int width = GetSystemMetrics(SM_CXSMICON);
  const int height = GetSystemMetrics(SM_CYSMICON);
  if (mode != weasel::InputMode::Uppercase && !custom.empty())
    *phIcon = (HICON)LoadImageW(NULL, custom.c_str(), IMAGE_ICON, width, height,
                               LR_LOADFROMFILE);
  if (!*phIcon)
    *phIcon = (HICON)LoadImageW(
        g_hInst,
        MAKEINTRESOURCEW(weasel::InputModeIconId(mode, _dark_taskbar)),
        IMAGE_ICON, width, height, LR_SHARED);
  return (*phIcon == NULL) ? E_FAIL : S_OK;
}

STDMETHODIMP CLangBarItemButton::GetText(BSTR* pbstrText) {
  *pbstrText = SysAllocString(L"Wanxiang Pinyin");
  return (*pbstrText == NULL) ? E_OUTOFMEMORY : S_OK;
}

STDMETHODIMP CLangBarItemButton::AdviseSink(REFIID riid,
                                            IUnknown* punk,
                                            DWORD* pdwCookie) {
  if (!IsEqualIID(riid, IID_ITfLangBarItemSink))
    return CONNECT_E_CANNOTCONNECT;
  if (_pLangBarItemSink != NULL)
    return CONNECT_E_ADVISELIMIT;

  if (punk->QueryInterface(IID_ITfLangBarItemSink,
                           (LPVOID*)&_pLangBarItemSink) != S_OK) {
    _pLangBarItemSink = NULL;
    return E_NOINTERFACE;
  }
  *pdwCookie = LANGBARITEMSINK_COOKIE;
  return S_OK;
}

STDMETHODIMP CLangBarItemButton::UnadviseSink(DWORD dwCookie) {
  if (dwCookie != LANGBARITEMSINK_COOKIE || _pLangBarItemSink == NULL)
    return CONNECT_E_NOCONNECTION;
  _pLangBarItemSink = NULL;
  return S_OK;
}

void CLangBarItemButton::RefreshCapsLock() {
  const bool locked = (::GetKeyState(VK_CAPITAL) & 1) != 0;
  const bool dark = IsSystemDarkMode();
  const bool changed = (ascii_mode && locked != caps_lock) ||
                       dark != _dark_taskbar;
  caps_lock = locked;
  _dark_taskbar = dark;
  if (changed && _pLangBarItemSink)
    _pLangBarItemSink->OnUpdate(TF_LBI_ICON);
}

void CLangBarItemButton::UpdateWeaselStatus(weasel::Status stat) {
  // Read the TSF client's own keyboard queue, not the server's queue.
  caps_lock = (::GetKeyState(VK_CAPITAL) & 1) != 0;
  if (stat.ascii_mode != ascii_mode) {
    ascii_mode = stat.ascii_mode;
  }
  if (_current_schema_zhung_icon != _style.current_zhung_icon) {
    _current_schema_zhung_icon = _style.current_zhung_icon;
  }
  if (_current_schema_ascii_icon != _style.current_ascii_icon) {
    _current_schema_ascii_icon = _style.current_ascii_icon;
  }
  if (_pLangBarItemSink) {
    _pLangBarItemSink->OnUpdate(TF_LBI_STATUS | TF_LBI_ICON);
  }
}

void CLangBarItemButton::SetLangbarStatus(DWORD dwStatus, BOOL fSet) {
  BOOL isChange = FALSE;

  if (fSet) {
    if (!(_status & dwStatus)) {
      _status |= dwStatus;
      isChange = TRUE;
    }
  } else {
    if (_status & dwStatus) {
      _status &= ~dwStatus;
      isChange = TRUE;
    }
  }

  if (isChange && _pLangBarItemSink) {
    _pLangBarItemSink->OnUpdate(TF_LBI_STATUS | TF_LBI_ICON);
  }

  return;
}

std::wstring WeaselTSF::_GetRootDir() {
  std::wstring dir{};
  ReadWanxiangRoot(dir);
  return dir;
}

void WeaselTSF::_HandleLangBarMenuSelect(UINT wID) {
  std::wstring dir{};
  switch (wID) {
    case ID_WEASELTRAY_RERUN_SERVICE:
    case ID_WEASELTRAY_INSTALLDIR:
      if (ReadWanxiangRoot(dir) == ERROR_SUCCESS) {
        if (wID == ID_WEASELTRAY_RERUN_SERVICE) {
          std::thread th([dir]() {
            ShellExecuteW(NULL, L"open", (dir + L"\\start_service.bat").c_str(),
                          NULL, dir.c_str(), SW_HIDE);
          });
          th.detach();
        } else
          open(dir);
      }
      break;
    case ID_WEASELTRAY_USERCONFIG:
      if (FAILED(RegGetStringValue(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME",
                                   L"UserDataDir", dir)) ||
          dir.empty()) {
        dir = WanxiangDefaultUserDataPath().wstring();
      }
      if (!dir.empty() && fs::exists(dir))
        open(dir);
      else
        MessageBoxW(NULL, (L"Not found: " + dir).c_str(), L"UserDataDir",
                    MB_ICONERROR | MB_OK);
      break;
    case ID_WEASELTRAY_LOGDIR:
      open(WeaselLogPath().wstring());
      break;
    case ID_WEASELTRAY_WIKI:
      open(L"https://github.com/amzxyz/wanxiang-ime");
      break;
    case ID_WEASELTRAY_FORUM:
      open(L"https://github.com/amzxyz/wanxiang-ime/discussions");
      break;
    default:
      m_client.TrayCommand(wID);
      break;
  }
}

HWND WeaselTSF::_GetFocusedContextWindow() {
  HWND hwnd = NULL;
  ITfDocumentMgr* pDocMgr;
  if (_pThreadMgr->GetFocus(&pDocMgr) == S_OK && pDocMgr != NULL) {
    ITfContext* pContext;
    if (pDocMgr->GetTop(&pContext) == S_OK && pContext != NULL) {
      ITfContextView* pContextView;
      if (pContext->GetActiveView(&pContextView) == S_OK &&
          pContextView != NULL) {
        pContextView->GetWnd(&hwnd);
        pContextView->Release();
      }
      pContext->Release();
    }
    pDocMgr->Release();
  }

  if (hwnd == NULL) {
    HWND hwndForeground = GetForegroundWindow();
    if (GetWindowThreadProcessId(hwndForeground, NULL) == GetCurrentThreadId())
      hwnd = hwndForeground;
  }

  return hwnd;
}

BOOL WeaselTSF::_InitLanguageBar() {
  com_ptr<ITfLangBarItemMgr> pLangBarItemMgr;
  BOOL fRet = FALSE;

  if (_pThreadMgr->QueryInterface(&pLangBarItemMgr) != S_OK)
    return FALSE;

  if ((_pLangBarButton = new CLangBarItemButton(this, GUID_LBI_INPUTMODE,
                                                _cand->style())) == NULL)
    return FALSE;

  if (pLangBarItemMgr->AddItem(_pLangBarButton) != S_OK) {
    _pLangBarButton = NULL;
    return FALSE;
  }

  _pLangBarButton->Show(TRUE);
  fRet = TRUE;

  return fRet;
}

void WeaselTSF::_UninitLanguageBar() {
  com_ptr<ITfLangBarItemMgr> pLangBarItemMgr;

  if (_pLangBarButton == NULL)
    return;

  if (_pThreadMgr->QueryInterface(&pLangBarItemMgr) == S_OK) {
    pLangBarItemMgr->RemoveItem(_pLangBarButton);
  }

  _pLangBarButton = NULL;
}

void WeaselTSF::_UpdateLanguageBar(weasel::Status stat) {
  if (!_pLangBarButton)
    return;
  DWORD flags;
  _GetCompartmentDWORD(flags, GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION);
  if (stat.ascii_mode)
    flags &= (~TF_CONVERSIONMODE_NATIVE);
  else
    flags |= TF_CONVERSIONMODE_NATIVE;
  if (stat.full_shape)
    flags |= TF_CONVERSIONMODE_FULLSHAPE;
  else
    flags &= (~TF_CONVERSIONMODE_FULLSHAPE);
  _SetCompartmentDWORD(flags, GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION);

  _pLangBarButton->UpdateWeaselStatus(stat);
}

void WeaselTSF::_ShowLanguageBar(BOOL show) {
  if (!_pLangBarButton)
    return;
  _pLangBarButton->Show(show);
}

void WeaselTSF::_EnableLanguageBar(BOOL enable) {
  if (!_pLangBarButton)
    return;
  _pLangBarButton->SetLangbarStatus(TF_LBI_STATUS_DISABLED, !enable);
}
