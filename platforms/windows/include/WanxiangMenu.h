#pragma once

// Shared presentation for Wanxiang's own native popup menus. Keep the actual
// HMENU, command IDs, localized strings, and Windows menu input loop intact.
#include <windows.h>
#include <commctrl.h>
#include <shellscalingapi.h>
#include <resource.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <initializer_list>
#include <string>
#include <vector>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace weasel {

struct MenuPoint {
  float x, y;
};
struct MenuStroke {
  MenuPoint a, b;
};

// Original 24-unit outline glyphs, shared by the tray and TSF. Each stroke
// has rounded caps; rasterization is independent of fonts or icon resources.
inline std::vector<MenuStroke> MenuIconStrokes(UINT command) {
  std::vector<MenuStroke> strokes;
  auto path = [&](std::initializer_list<MenuPoint> points) {
    if (points.size() < 2) return;
    auto p = points.begin();
    for (auto q = p + 1; q != points.end(); ++p, ++q)
      strokes.push_back({*p, *q});
  };
  auto circle = [&](float x, float y, float r, float start = 0.f,
                    float end = 6.2831853f) {
    constexpr int n = 24;
    MenuPoint a{x + r * std::cos(start), y + r * std::sin(start)};
    for (int i = 1; i <= n; ++i) {
      const float t = start + (end - start) * i / n;
      MenuPoint b{x + r * std::cos(t), y + r * std::sin(t)};
      strokes.push_back({a, b});
      a = b;
    }
  };
  auto folder = [&] {
    path({{3, 7}, {3, 20}, {21, 20}, {21, 8}, {12, 8}, {9, 5}, {3, 5}, {3, 7}});
  };
  switch (command) {
    case ID_WEASELTRAY_SETTINGS:  // settings: gear
      path({{10, 2}, {14, 2}, {15, 5}, {17, 6}, {20, 5}, {22, 9},
            {20, 11}, {20, 13}, {22, 15}, {20, 19}, {17, 18}, {15, 19},
            {14, 22}, {10, 22}, {9, 19}, {7, 18}, {4, 19}, {2, 15},
            {4, 13}, {4, 11}, {2, 9}, {4, 5}, {7, 6}, {9, 5}, {10, 2}});
      circle(12, 12, 3.2f);
      break;
    case ID_WEASELTRAY_DICT_MANAGEMENT:  // dictionary: open book
      path({{12, 6}, {8, 4}, {3, 4}, {3, 19}, {8, 19}, {12, 21},
            {16, 19}, {21, 19}, {21, 4}, {16, 4}, {12, 6}, {12, 21}});
      path({{6, 8}, {9, 9}}); path({{6, 12}, {9, 13}});
      path({{15, 9}, {18, 8}}); path({{15, 13}, {18, 12}});
      break;
    case ID_WEASELTRAY_SYNC:  // two arrows
      path({{3, 8}, {20, 8}, {16, 4}}); path({{20, 8}, {16, 12}});
      path({{21, 16}, {4, 16}, {8, 12}}); path({{4, 16}, {8, 20}});
      break;
    case ID_WEASELTRAY_USERCONFIG:
      folder(); circle(12, 12, 2.1f);
      path({{8, 18}, {8, 17}, {10, 15}, {14, 15}, {16, 17}, {16, 18}});
      break;
    case ID_WEASELTRAY_INSTALLDIR:
      folder(); path({{8, 12}, {16, 12}, {16, 17}, {8, 17}, {8, 12}});
      path({{12, 12}, {12, 14}});
      break;
    case ID_WEASELTRAY_LOGDIR:
      path({{6, 3}, {14, 3}, {19, 8}, {19, 21}, {6, 21}, {6, 3}});
      path({{14, 3}, {14, 8}, {19, 8}});
      for (float y : {12.f, 15.f, 18.f}) path({{9, y}, {16, y}});
      break;
    case ID_WEASELTRAY_WIKI:
      circle(12, 12, 9);
      path({{9, 9}, {9, 7.5f}, {10.5f, 6}, {13.5f, 6}, {15, 7.5f},
            {15, 9.5f}, {12, 12}, {12, 14}});
      path({{12, 17}, {12, 17.1f}});
      break;
    case ID_WEASELTRAY_FORUM:
      path({{3, 4}, {17, 4}, {17, 14}, {9, 14}, {4, 18}, {4, 14}, {3, 14}, {3, 4}});
      path({{20, 8}, {22, 8}, {22, 18}, {20, 18}, {20, 21}, {16, 18}, {11, 18}});
      path({{6, 8}, {14, 8}}); path({{6, 11}, {11, 11}});
      break;
    case ID_WEASELTRAY_CHECKUPDATE:  // download
      path({{12, 3}, {12, 15}, {7, 10}}); path({{12, 15}, {17, 10}});
      path({{4, 15}, {4, 21}, {20, 21}, {20, 15}});
      break;
    case ID_WEASELTRAY_DEPLOY:  // package and arrow
      path({{3, 7}, {12, 2}, {21, 7}, {21, 17}, {12, 22}, {3, 17}, {3, 7}});
      path({{3, 7}, {12, 12}, {21, 7}}); path({{12, 12}, {12, 22}});
      path({{7.5f, 4.5f}, {16.5f, 9.5f}, {16.5f, 13}});
      break;
    case ID_WEASELTRAY_RERUN_SERVICE:
      circle(12, 12, 8.5f, -0.1f, 5.15f);
      path({{15.6f, 2}, {15.6f, 5.2f}, {19.4f, 5.2f}});
      break;
    case ID_WEASELTRAY_QUIT:
      circle(12, 12.5f, 8.5f, -0.96f, 4.10f);
      path({{12, 2}, {12, 11}});
      break;
    case ID_WEASELTRAY_HOMEPAGE:
      circle(12, 12, 9);
      circle(12, 12, 4.5f);
      path({{3, 12}, {21, 12}});
      break;
    default:
      break;
  }
  return strokes;
}

inline float MenuStrokeDistance(MenuPoint p, const MenuStroke& s) {
  const float vx = s.b.x - s.a.x, vy = s.b.y - s.a.y;
  const float len = vx * vx + vy * vy;
  const float t = len > 0.f ? (std::clamp)(((p.x - s.a.x) * vx +
      (p.y - s.a.y) * vy) / len, 0.f, 1.f) : 0.f;
  const float x = p.x - s.a.x - t * vx;
  const float y = p.y - s.a.y - t * vy;
  return x * x + y * y;
}

// 32-bit top-down premultiplied BGRA, suitable for MIIM_BITMAP and AlphaBlend.
// Optional one-bit AND mask is used by the system-hosted ITfMenu path.
inline HBITMAP CreateMenuIcon(UINT command, int size, COLORREF color,
                              HBITMAP* mask = nullptr) {
  if (mask) *mask = nullptr;
  if (size < 8 || size > 128) return nullptr;
  const auto strokes = MenuIconStrokes(command);
  if (strokes.empty()) return nullptr;
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = size;
  info.bmiHeader.biHeight = -size;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!bitmap || !bits) {
    if (bitmap) DeleteObject(bitmap);
    return nullptr;
  }
  auto* pixels = static_cast<std::uint32_t*>(bits);
  const float scale = static_cast<float>(size) / 24.f;
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      const MenuPoint p{(x + .5f) / scale, (y + .5f) / scale};
      float distance = 1e9f;
      for (const auto& s : strokes)
        distance = (std::min)(distance, MenuStrokeDistance(p, s));
      const float coverage = (std::clamp)(.9f * scale + .5f -
                                         std::sqrt(distance) * scale, 0.f, 1.f);
      const auto a = static_cast<std::uint32_t>(coverage * 255.f + .5f);
      pixels[y * size + x] = (a << 24) |
          ((GetRValue(color) * a + 127) / 255 << 16) |
          ((GetGValue(color) * a + 127) / 255 << 8) |
          ((GetBValue(color) * a + 127) / 255);
    }
  }
  if (mask) {
    struct MonoInfo {
      BITMAPINFOHEADER header;
      RGBQUAD colors[2];
    } mono{};
    mono.header.biSize = sizeof(BITMAPINFOHEADER);
    mono.header.biWidth = size;
    mono.header.biHeight = -size;
    mono.header.biPlanes = 1;
    mono.header.biBitCount = 1;
    mono.header.biCompression = BI_RGB;
    mono.colors[1] = {255, 255, 255, 0};
    void* mask_bits = nullptr;
    *mask = CreateDIBSection(nullptr, reinterpret_cast<BITMAPINFO*>(&mono),
                            DIB_RGB_COLORS, &mask_bits, nullptr, 0);
    if (!*mask || !mask_bits) {
      if (*mask) DeleteObject(*mask);
      *mask = nullptr;
      DeleteObject(bitmap);
      return nullptr;
    }
    const int stride = ((size + 31) / 32) * 4;
    auto* rows = static_cast<BYTE*>(mask_bits);
    // Black mask pixels draw normally; white mask pixels preserve the
    // destination in the legacy AND/XOR icon path.
    for (int y = 0; y < size; ++y) {
      for (int b = 0; b < stride; ++b) rows[y * stride + b] = 0;
      for (int x = 0; x < size; ++x) {
        auto& pixel = pixels[y * size + x];
        if ((pixel >> 24) < 128) {
          rows[y * stride + x / 8] |= static_cast<BYTE>(0x80 >> (x % 8));
          pixel = 0;
        } else {
          pixel = 0xff000000u | (static_cast<std::uint32_t>(GetRValue(color)) << 16) |
                  (static_cast<std::uint32_t>(GetGValue(color)) << 8) | GetBValue(color);
        }
      }
    }
  }
  return bitmap;
}

struct MenuPalette {
  COLORREF background, text, muted, icon, border, selected, separator;
  bool high_contrast;
};

inline MenuPalette NativeMenuPalette(bool dark) {
  HIGHCONTRASTW hc{sizeof(hc)};
  if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) &&
      (hc.dwFlags & HCF_HIGHCONTRASTON)) {
    return {GetSysColor(COLOR_MENU), GetSysColor(COLOR_MENUTEXT),
            GetSysColor(COLOR_GRAYTEXT), GetSysColor(COLOR_MENUTEXT),
            GetSysColor(COLOR_WINDOWTEXT), GetSysColor(COLOR_HIGHLIGHT),
            GetSysColor(COLOR_WINDOWTEXT), true};
  }
  if (dark)
    return {RGB(35, 46, 38), RGB(226, 236, 229), RGB(168, 184, 172),
            RGB(148, 191, 157), RGB(101, 132, 108), RGB(57, 78, 63),
            RGB(65, 83, 70), false};
  return {RGB(250, 252, 249), RGB(38, 47, 40), RGB(104, 116, 107),
          RGB(79, 117, 87), RGB(132, 160, 138), RGB(226, 236, 227),
          RGB(218, 226, 219), false};
}

inline UINT MenuDpi(POINT point) {
  UINT x = 96, y = 96;
  HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
  if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &x, &y)))
    return 96;
  return (std::clamp)(x, 48u, 480u);
}

inline std::wstring ReadMenuLabel(HMENU menu, UINT position) {
  MENUITEMINFOW info{sizeof(info)};
  info.fMask = MIIM_STRING;
  if (!GetMenuItemInfoW(menu, position, TRUE, &info)) return {};
  std::wstring label(static_cast<size_t>(info.cch) + 1, L'\0');
  info.dwTypeData = label.data();
  info.cch = static_cast<UINT>(label.size());
  if (!GetMenuItemInfoW(menu, position, TRUE, &info)) return {};
  label.resize(info.cch);
  return label;
}

inline wchar_t MenuMnemonic(const std::wstring& label) {
  for (size_t i = 0; i + 1 < label.size(); ++i) {
    if (label[i] != L'&') continue;
    if (label[i + 1] == L'&') { ++i; continue; }
    return static_cast<wchar_t>(std::towlower(label[i + 1]));
  }
  return 0;
}

// Scope-owned menu data and GDI objects. Only subclass an owner on this
// thread, and handle only our menu item data. Foreign-thread owners and
// high contrast use native menus with the same icon set instead.
class PopupMenuPresentation {
 public:
  PopupMenuPresentation(HMENU menu, HWND owner, POINT point, bool dark)
      : menu_(menu), owner_(owner), dpi_(MenuDpi(point)),
        palette_(NativeMenuPalette(dark)) {}
  ~PopupMenuPresentation() {
    Restore();
    for (auto& item : items_) {
      if (item.icon) DeleteObject(item.icon);
    }
    if (font_) DeleteObject(font_);
    if (bold_) DeleteObject(bold_);
  }
  PopupMenuPresentation(const PopupMenuPresentation&) = delete;
  PopupMenuPresentation& operator=(const PopupMenuPresentation&) = delete;

  UINT Track(POINT point, UINT flags) {
    if (!Prepare()) return NativeTrack(point, flags | TPM_NONOTIFY);
    if (!palette_.high_contrast && owner_ &&
        GetWindowThreadProcessId(owner_, nullptr) == GetCurrentThreadId() &&
        SetWindowSubclass(owner_, OwnerProc, SubclassId(),
                          reinterpret_cast<DWORD_PTR>(this))) {
      subclassed_ = true;
      if (Install(true)) return NativeTrack(point, flags);
      Restore();
    }
    // Native fallback is still fully keyboard accessible and uses alpha icons.
    if (!Install(false)) Restore();
    return NativeTrack(point, flags | TPM_NONOTIFY);
  }

 private:
  struct Item {
    MENUITEMINFOW original{sizeof(MENUITEMINFOW)};
    std::wstring text;
    HBITMAP icon = nullptr;
    bool separator = false;
    bool changed = false;
  };

  int Px(int n) const { return (std::max)(1, MulDiv(n, dpi_, 96)); }
  UINT_PTR SubclassId() const { return reinterpret_cast<UINT_PTR>(this); }

  UINT NativeTrack(POINT point, UINT flags) const {
    if (!owner_ || !IsWindow(owner_)) return 0;
    return TrackPopupMenuEx(menu_, flags | TPM_RETURNCMD | TPM_RIGHTBUTTON,
                            point.x, point.y, owner_, nullptr);
  }

  bool Prepare() {
    const int count = GetMenuItemCount(menu_);
    if (count <= 0) return false;
    items_.resize(static_cast<size_t>(count));
    const int icon_size = (std::min)(128, Px(20));
    for (UINT i = 0; i < items_.size(); ++i) {
      auto& item = items_[i];
      item.original.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_DATA |
                            MIIM_BITMAP | MIIM_SUBMENU;
      if (!GetMenuItemInfoW(menu_, i, TRUE, &item.original) ||
          item.original.hSubMenu || (item.original.fType & MFT_OWNERDRAW))
        return false;
      item.separator = (item.original.fType & MFT_SEPARATOR) != 0;
      if (item.separator) continue;
      item.text = ReadMenuLabel(menu_, i);
      if (item.text.empty()) return false;
      const bool disabled = (item.original.fState & (MFS_DISABLED | MFS_GRAYED)) != 0;
      item.icon = CreateMenuIcon(item.original.wID, icon_size,
                                 disabled ? palette_.muted : palette_.icon);
    }

    NONCLIENTMETRICSW metrics{sizeof(metrics)};
    using SpiForDpi = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT, UINT);
    auto spi = reinterpret_cast<SpiForDpi>(GetProcAddress(
        GetModuleHandleW(L"user32.dll"), "SystemParametersInfoForDpi"));
    bool got_font = spi && spi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi_);
    if (!got_font && SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)) {
      HDC screen = GetDC(nullptr);
      const int system_dpi = screen ? GetDeviceCaps(screen, LOGPIXELSY) : 96;
      if (screen) ReleaseDC(nullptr, screen);
      if (system_dpi > 0)
        metrics.lfMenuFont.lfHeight = MulDiv(metrics.lfMenuFont.lfHeight, dpi_, system_dpi);
      got_font = true;
    }
    if (got_font) {
      font_ = CreateFontIndirectW(&metrics.lfMenuFont);
      metrics.lfMenuFont.lfWeight = FW_SEMIBOLD;
      bold_ = CreateFontIndirectW(&metrics.lfMenuFont);
    }
    return true;
  }

  bool Install(bool owner_draw) {
    for (UINT i = 0; i < items_.size(); ++i) {
      auto& item = items_[i];
      MENUITEMINFOW info{sizeof(info)};
      if (owner_draw) {
        info.fMask = MIIM_FTYPE | MIIM_DATA;
        info.fType = item.original.fType | MFT_OWNERDRAW;
        info.dwItemData = reinterpret_cast<ULONG_PTR>(&item);
        // Retain the actual menu string for accessibility and restoration.
        if (!item.separator) {
          info.fMask |= MIIM_STRING;
          info.dwTypeData = item.text.data();
          info.cch = static_cast<UINT>(item.text.size());
        }
      } else if (item.icon) {
        info.fMask = MIIM_BITMAP;
        info.hbmpItem = item.icon;
      } else {
        continue;
      }
      if (!SetMenuItemInfoW(menu_, i, TRUE, &info)) return false;
      item.changed = true;
    }
    return true;
  }

  void Restore() {
    if (IsMenu(menu_)) {
      for (UINT i = 0; i < items_.size(); ++i) {
        auto& item = items_[i];
        if (!item.changed) continue;
        MENUITEMINFOW info = item.original;
        info.fMask = MIIM_FTYPE | MIIM_DATA | MIIM_BITMAP;
        if (!item.separator) {
          info.fMask |= MIIM_STRING;
          info.dwTypeData = item.text.data();
          info.cch = static_cast<UINT>(item.text.size());
        }
        SetMenuItemInfoW(menu_, i, TRUE, &info);
        item.changed = false;
      }
    }
    if (subclassed_ && owner_ && IsWindow(owner_))
      RemoveWindowSubclass(owner_, OwnerProc, SubclassId());
    subclassed_ = false;
  }

  Item* Find(ULONG_PTR data) {
    for (auto& item : items_)
      if (reinterpret_cast<ULONG_PTR>(&item) == data) return &item;
    return nullptr;
  }

  HFONT Font(bool is_default = false) const {
    if (is_default && bold_) return bold_;
    return font_ ? font_ : reinterpret_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
  }

  static void Fill(HDC dc, RECT r, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    if (brush) { FillRect(dc, &r, brush); DeleteObject(brush); }
  }

  void Measure(MEASUREITEMSTRUCT& measure, const Item& item) const {
    if (item.separator) {
      measure.itemWidth = Px(12);
      measure.itemHeight = Px(9);
      return;
    }
    HDC dc = GetDC(owner_);
    RECT text{};
    if (dc) {
      auto old = SelectObject(dc, Font((item.original.fState & MFS_DEFAULT) != 0));
      DrawTextW(dc, item.text.c_str(), static_cast<int>(item.text.size()), &text,
                DT_CALCRECT | DT_SINGLELINE);
      SelectObject(dc, old);
      ReleaseDC(owner_, dc);
    }
    measure.itemWidth = (std::max)(Px(154), static_cast<int>(text.right) + Px(58));
    measure.itemHeight = (std::max)(Px(32), static_cast<int>(text.bottom) + Px(12));
  }

  void Draw(const DRAWITEMSTRUCT& draw, const Item& item) const {
    HDC dc = draw.hDC;
    RECT r = draw.rcItem;
    const int saved = SaveDC(dc);
    if (!saved) return;
    IntersectClipRect(dc, r.left, r.top, r.right, r.bottom);
    Fill(dc, r, palette_.background);
    const bool disabled = (draw.itemState & (ODS_DISABLED | ODS_GRAYED)) != 0;
    const bool selected = (draw.itemState & ODS_SELECTED) && !disabled;
    if (item.separator) {
      const LONG y = (r.top + r.bottom) / 2;
      Fill(dc, {r.left + Px(42), y, r.right - Px(12), y + 1}, palette_.separator);
    } else {
      if (selected) {
        RECT highlight{r.left + Px(5), r.top + Px(2), r.right - Px(5), r.bottom - Px(2)};
        HBRUSH brush = CreateSolidBrush(palette_.selected);
        if (brush) {
          auto old_brush = SelectObject(dc, brush);
          auto old_pen = SelectObject(dc, GetStockObject(NULL_PEN));
          RoundRect(dc, highlight.left, highlight.top, highlight.right, highlight.bottom,
                    Px(8), Px(8));
          SelectObject(dc, old_pen);
          SelectObject(dc, old_brush);
          DeleteObject(brush);
        }
      }
      const int size = (std::min)(128, Px(20));
      HBITMAP icon = item.icon;
      if (icon) {
        HDC source = CreateCompatibleDC(dc);
        if (source) {
          auto old = SelectObject(source, icon);
          BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
          AlphaBlend(dc, r.left + Px(13), (r.top + r.bottom - size) / 2, size, size,
                     source, 0, 0, size, size, blend);
          SelectObject(source, old);
          DeleteDC(source);
        }
      }
      RECT text{r.left + Px(43), r.top, r.right - Px(12), r.bottom};
      SelectObject(dc, Font((draw.itemState & ODS_DEFAULT) != 0 ||
                            (item.original.fState & MFS_DEFAULT) != 0));
      SetTextColor(dc, disabled ? palette_.muted : palette_.text);
      SetBkMode(dc, TRANSPARENT);
      DrawTextW(dc, item.text.c_str(), static_cast<int>(item.text.size()), &text,
                DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS |
                ((draw.itemState & ODS_NOACCEL) ? DT_HIDEPREFIX : 0));
    }

    // An inset perimeter, inside the native popup's own frame and shadow.
    // No undocumented hooks into the system menu window are needed.
    const int line = Px(1);
    Fill(dc, {r.left, r.top, r.left + line, r.bottom}, palette_.border);
    Fill(dc, {r.right - line, r.top, r.right, r.bottom}, palette_.border);
    if (&item == &items_.front())
      Fill(dc, {r.left, r.top, r.right, r.top + line}, palette_.border);
    if (&item == &items_.back())
      Fill(dc, {r.left, r.bottom - line, r.right, r.bottom}, palette_.border);
    RestoreDC(dc, saved);
  }

  static LRESULT CALLBACK OwnerProc(HWND hwnd, UINT message, WPARAM w, LPARAM l,
                                    UINT_PTR id, DWORD_PTR data) {
    auto* self = reinterpret_cast<PopupMenuPresentation*>(data);
    if (message == WM_MEASUREITEM && l) {
      auto& measure = *reinterpret_cast<MEASUREITEMSTRUCT*>(l);
      if (measure.CtlType == ODT_MENU)
        if (auto* item = self->Find(measure.itemData)) {
          self->Measure(measure, *item);
          return TRUE;
        }
    } else if (message == WM_DRAWITEM && l) {
      const auto& draw = *reinterpret_cast<DRAWITEMSTRUCT*>(l);
      if (draw.CtlType == ODT_MENU)
        if (auto* item = self->Find(draw.itemData)) {
          self->Draw(draw, *item);
          return TRUE;
        }
    } else if (message == WM_MENUCHAR && reinterpret_cast<HMENU>(l) == self->menu_) {
      const auto key = static_cast<wchar_t>(std::towlower(LOWORD(w)));
      if (!key) return MAKELRESULT(0, MNC_IGNORE);
      for (UINT i = 0; i < self->items_.size(); ++i) {
        const auto& item = self->items_[i];
        if (!item.separator && !(item.original.fState & (MFS_GRAYED | MFS_DISABLED)) &&
            MenuMnemonic(item.text) == key)
          return MAKELRESULT(i, MNC_EXECUTE);
      }
      return MAKELRESULT(0, MNC_IGNORE);
    } else if (message == WM_NCDESTROY) {
      RemoveWindowSubclass(hwnd, OwnerProc, id);
      self->subclassed_ = false;
      self->owner_ = nullptr;
    }
    return DefSubclassProc(hwnd, message, w, l);
  }

  HMENU menu_;
  HWND owner_;
  UINT dpi_;
  MenuPalette palette_;
  HFONT font_ = nullptr, bold_ = nullptr;
  std::vector<Item> items_;
  bool subclassed_ = false;
};

inline UINT TrackWanxiangPopupMenu(HMENU menu, HWND owner, POINT point,
                                   bool dark, UINT flags = 0) {
  if (!menu || !owner) return 0;
  try {
    PopupMenuPresentation presentation(menu, owner, point, dark);
    return presentation.Track(point, flags);
  } catch (...) {
    // Allocation or drawing setup failure must never remove the input menu.
    return TrackPopupMenuEx(menu, flags | TPM_RETURNCMD | TPM_RIGHTBUTTON |
                           TPM_NONOTIFY, point.x, point.y, owner, nullptr);
  }
}

}  // namespace weasel
