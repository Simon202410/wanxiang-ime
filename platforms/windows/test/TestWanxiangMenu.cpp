#include <WanxiangMenu.h>
#include <array>
#include <cassert>
#include <cstdint>
#include <set>

int main() {
  const std::array<UINT, 13> commands = {
      ID_WEASELTRAY_SETTINGS, ID_WEASELTRAY_DICT_MANAGEMENT,
      ID_WEASELTRAY_SYNC, ID_WEASELTRAY_USERCONFIG, ID_WEASELTRAY_INSTALLDIR,
      ID_WEASELTRAY_LOGDIR, ID_WEASELTRAY_WIKI, ID_WEASELTRAY_FORUM,
      ID_WEASELTRAY_CHECKUPDATE, ID_WEASELTRAY_DEPLOY,
      ID_WEASELTRAY_RERUN_SERVICE, ID_WEASELTRAY_QUIT, ID_WEASELTRAY_HOMEPAGE};
  const COLORREF green = RGB(79, 117, 87);
  for (int size : {16, 20, 30, 40}) {
    std::set<std::uint64_t> hashes;
    for (UINT command : commands) {
      assert(!weasel::MenuIconStrokes(command).empty());
      HBITMAP icon = weasel::CreateMenuIcon(command, size, green);
      assert(icon);
      DIBSECTION dib{};
      assert(GetObjectW(icon, sizeof(dib), &dib) == sizeof(dib));
      assert(dib.dsBm.bmWidth == size && dib.dsBm.bmHeight == size);
      const auto* pixels = static_cast<const std::uint32_t*>(dib.dsBm.bmBits);
      assert(pixels);
      bool transparent = false, painted = false;
      std::uint64_t hash = 1469598103934665603ULL;
      for (int i = 0; i < size * size; ++i) {
        const auto p = pixels[i];
        const auto a = p >> 24;
        transparent |= a == 0;
        painted |= a > 0;
        assert(((p >> 16) & 255) <= a);
        assert(((p >> 8) & 255) <= a);
        assert((p & 255) <= a);
        hash = (hash ^ p) * 1099511628211ULL;
      }
      assert(transparent && painted);
      assert(hashes.insert(hash).second);
      DeleteObject(icon);
      HBITMAP mask = nullptr;
      icon = weasel::CreateMenuIcon(command, size, green, &mask);
      assert(icon && mask);
      BITMAP bitmap{};
      assert(GetObjectW(mask, sizeof(bitmap), &bitmap) == sizeof(bitmap));
      assert(bitmap.bmBitsPixel == 1 && bitmap.bmWidth == size);
      DeleteObject(mask);
      DeleteObject(icon);
    }
  }
  assert(!weasel::CreateMenuIcon(99999, 20, green));
  assert(!weasel::CreateMenuIcon(ID_WEASELTRAY_SETTINGS, 0, green));
  assert(weasel::MenuMnemonic(L"Settings (&S)") == L's');
  assert(weasel::MenuMnemonic(L"A && B (&J)") == L'j');
  assert(weasel::MenuMnemonic(L"No shortcut") == 0);
  HMENU menu = CreatePopupMenu();
  assert(menu);
  assert(AppendMenuW(menu, MF_STRING, ID_WEASELTRAY_SETTINGS, L"Settings (&S)"));
  assert(weasel::ReadMenuLabel(menu, 0) == L"Settings (&S)");
  DestroyMenu(menu);
  return 0;
}
