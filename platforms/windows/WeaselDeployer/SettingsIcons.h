#pragma once

#include <windows.h>
#include <algorithm>
#include <cstddef>
#include <initializer_list>

// One outline icon language for the native settings center. All coordinates
// share a 24-unit grid; colors and sizes are supplied by the current theme/DPI.
namespace settings_icons {
enum class Glyph {
  None, Palette, Keyboard, Book, PackagePlus, Database, Download, Folder,
  Info, Refresh, Package, ArrowLeft, ArrowRight, Check, Close, Sun, Moon,
  Edit, Star, File, Copy, Archive, History, FileIn, FileOut, Link, Unlink,
  Trash, Globe, Layers, Rewrite, Sliders, Plus, ChevronDown, ChevronRight,
  FolderOpen, ChevronUp, External
};

inline void Draw(HDC dc, Glyph icon, int x, int y, int size, COLORREF color) {
  if (!dc || icon == Glyph::None || size <= 0) return;
  LOGBRUSH brush{BS_SOLID, color, 0};
  HPEN pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
                          (std::max)(1, MulDiv(size, 2, 24)), &brush, 0, nullptr);
  if (!pen) pen = CreatePen(PS_SOLID, 1, color);
  if (!pen) return;
  auto old_pen = SelectObject(dc, pen);
  auto old_brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
  auto sx = [&](int a) { return x + MulDiv(a, size, 24); };
  auto sy = [&](int b) { return y + MulDiv(b, size, 24); };
  auto path = [&](std::initializer_list<POINT> points) {
    if (points.size() < 2 || points.size() > 24) return;
    POINT scaled[24]{};
    std::size_t i = 0;
    for (const auto& p : points) scaled[i++] = {sx(p.x), sy(p.y)};
    Polyline(dc, scaled, static_cast<int>(i));
  };
  auto box = [&](int a, int b, int c, int d, int radius = 3) {
    const int r = (std::max)(1, MulDiv(radius, size, 24));
    RoundRect(dc, sx(a), sy(b), sx(c), sy(d), r, r);
  };
  auto ellipse = [&](int a, int b, int c, int d) {
    Ellipse(dc, sx(a), sy(b), sx(c), sy(d));
  };
  auto arc = [&](int a,int b,int c,int d,int p,int q,int r,int s) {
    Arc(dc,sx(a),sy(b),sx(c),sy(d),sx(p),sy(q),sx(r),sy(s));
  };
  auto down = [&] { path({{12,3},{12,16}}); path({{7,11},{12,16},{17,11}}); };
  auto file = [&] { path({{6,3},{14,3},{19,8},{19,21},{6,21},{6,3}});
                   path({{14,3},{14,8},{19,8}}); };
  auto package = [&] { path({{3,7},{12,2},{21,7},{21,17},{12,22},{3,17},{3,7},
                             {12,12},{21,7}});
                       path({{12,12},{12,22}}); path({{7,5},{16,10}}); };
  switch (icon) {
    case Glyph::None: break;
    case Glyph::Palette:
      path({{12,3},{7,4},{4,7},{3,12},{5,17},{9,20},{13,21},{16,19},
            {15,16},{17,14},{20,14},{21,11},{19,7},{16,4},{12,3}});
      ellipse(6,8,9,11); ellipse(10,5,13,8); ellipse(15,7,18,10);
      ellipse(6,13,9,16); break;
    case Glyph::Keyboard:
      box(2,5,22,19,4);
      for (int i=5;i<=17;i+=4) {
        path({{i,9},{i+1,9}}); path({{i,12},{i+1,12}});
      }
      path({{7,16},{17,16}}); break;
    case Glyph::Book:
      path({{12,6},{8,4},{3,4},{3,19},{8,19},{12,21},{16,19},
            {21,19},{21,4},{16,4},{12,6},{12,21}});
      path({{6,8},{9,9}}); path({{15,9},{18,8}}); break;
    case Glyph::PackagePlus:
      path({{3,7},{11,3},{19,7},{19,12},{11,16},{3,12},{3,7},{11,11},{19,7}});
      path({{11,11},{11,16}}); path({{3,12},{3,18},{11,22},{13,21}});
      path({{18,14},{18,22}}); path({{14,18},{22,18}}); break;
    case Glyph::Database:
      ellipse(3,3,21,10);
      path({{3,6},{3,18}}); path({{21,6},{21,18}});
      arc(3,14,21,22,3,18,21,18);
      arc(3,9,21,17,3,13,21,13); break;
    case Glyph::Download:
      down(); path({{3,16},{3,21},{21,21},{21,16}}); break;
    case Glyph::Folder:
      path({{3,5},{9,5},{12,8},{21,8},{21,20},{3,20},{3,5}}); break;
    case Glyph::FolderOpen:
      path({{3,19},{3,5},{9,5},{12,8},{21,8},{21,11}});
      path({{3,19},{7,11},{22,11},{18,19},{3,19}}); break;
    case Glyph::Info:
      ellipse(3,3,21,21); ellipse(11,6,13,8); path({{12,11},{12,17}}); break;
    case Glyph::Refresh:
      arc(3,3,21,21,20,7,4,7); path({{15,7},{20,7},{20,2}});
      arc(3,3,21,21,4,17,20,17); path({{9,17},{4,17},{4,22}}); break;
    case Glyph::Package: package(); break;
    case Glyph::ArrowLeft:
      path({{20,12},{4,12},{10,6}}); path({{4,12},{10,18}}); break;
    case Glyph::ArrowRight:
      path({{4,12},{20,12},{14,6}}); path({{20,12},{14,18}}); break;
    case Glyph::Check: path({{4,12},{9,17},{20,6}}); break;
    case Glyph::Close: path({{6,6},{18,18}}); path({{18,6},{6,18}}); break;
    case Glyph::Sun:
      ellipse(7,7,17,17);
      path({{12,1},{12,4}}); path({{12,20},{12,23}});
      path({{1,12},{4,12}}); path({{20,12},{23,12}});
      path({{4,4},{6,6}}); path({{18,18},{20,20}});
      path({{4,20},{6,18}}); path({{18,6},{20,4}}); break;
    case Glyph::Moon:
      path({{13,3},{8,4},{4,8},{3,13},{5,18},{9,21},{14,21},
            {18,18},{21,13},{16,14},{12,11},{11,7},{13,3}}); break;
    case Glyph::Edit:
      path({{4,15},{4,20},{9,20},{21,8},{16,3},{4,15}});
      path({{13,6},{18,11}}); path({{4,20},{21,20}}); break;
    case Glyph::Star:
      path({{12,2},{15,8},{22,9},{17,14},{18,21},{12,18},{6,21},
            {7,14},{2,9},{9,8},{12,2}}); break;
    case Glyph::File:
      file(); path({{9,12},{16,12}}); path({{9,16},{16,16}}); break;
    case Glyph::Copy:
      box(8,8,21,21); path({{4,16},{3,16},{3,3},{16,3},{16,6}}); break;
    case Glyph::Archive:
      box(3,3,21,8); path({{5,8},{5,21},{19,21},{19,8}});
      path({{9,12},{15,12}}); break;
    case Glyph::History:
      arc(3,3,21,21,4,8,9,3);
      path({{3,3},{3,9},{9,9}}); path({{12,7},{12,12},{16,14}}); break;
    case Glyph::FileIn:
      file(); path({{2,13},{13,13},{9,9}}); path({{13,13},{9,17}}); break;
    case Glyph::FileOut:
      file(); path({{9,13},{22,13},{18,9}}); path({{22,13},{18,17}}); break;
    case Glyph::Link:
      path({{10,8},{14,4},{18,4},{21,7},{21,11},{17,15}});
      path({{14,16},{10,20},{6,20},{3,17},{3,13},{7,9}});
      path({{8,16},{16,8}}); break;
    case Glyph::Unlink:
      path({{12,6},{15,3},{19,3},{22,6},{22,10},{19,13}});
      path({{12,18},{9,21},{5,21},{2,18},{2,14},{5,11}});
      path({{5,3},{7,6}}); path({{2,8},{5,8}});
      path({{17,18},{19,21}}); path({{19,16},{22,16}}); break;
    case Glyph::Trash:
      path({{3,6},{21,6}}); path({{9,6},{9,3},{15,3},{15,6}});
      path({{5,6},{6,21},{18,21},{19,6}}); path({{10,10},{10,17}});
      path({{14,10},{14,17}}); break;
    case Glyph::Globe:
      ellipse(3,3,21,21); ellipse(8,3,16,21); path({{3,12},{21,12}}); break;
    case Glyph::Layers:
      path({{12,3},{22,8},{12,13},{2,8},{12,3}});
      path({{2,12},{12,17},{22,12}}); path({{2,16},{12,21},{22,16}}); break;
    case Glyph::Rewrite:
      path({{3,7},{21,7},{17,3}}); path({{21,7},{17,11}});
      path({{21,17},{3,17},{7,13}}); path({{3,17},{7,21}}); break;
    case Glyph::Sliders:
      path({{3,5},{7,5}}); path({{11,5},{21,5}}); ellipse(7,3,11,7);
      path({{3,12},{15,12}}); path({{19,12},{21,12}}); ellipse(15,10,19,14);
      path({{3,19},{9,19}}); path({{13,19},{21,19}}); ellipse(9,17,13,21); break;
    case Glyph::Plus: path({{12,4},{12,20}}); path({{4,12},{20,12}}); break;
    case Glyph::ChevronDown: path({{6,9},{12,15},{18,9}}); break;
    case Glyph::ChevronRight: path({{9,6},{15,12},{9,18}}); break;
    case Glyph::ChevronUp: path({{6,15},{12,9},{18,15}}); break;
    case Glyph::External:
      path({{13,3},{21,3},{21,11}}); path({{21,3},{11,13}});
      path({{10,5},{4,5},{4,20},{19,20},{19,14}}); break;
  }
  SelectObject(dc, old_brush);
  SelectObject(dc, old_pen);
  DeleteObject(pen);
}
}  // namespace settings_icons
