#include <WanxiangThemeDocument.h>
#include <cassert>
#include <iostream>

int main() {
  namespace theme = weasel::theme;
  auto root = theme::Parse(R"(
patch:
  style/color_scheme: dark
  preset_color_schemes/dark/name: Dark
  preset_color_schemes/darkness/name: Other
  preset_color_schemes/+:
    third:
      name: Third
  app_options/example.exe/full_shape: true
)");
  assert(theme::OwnsTheme(root, "dark"));
  assert(theme::OwnsTheme(root, "third"));
  assert(!theme::OwnsTheme(root, "missing"));
  assert(!theme::OwnsTheme(theme::Parse(""), "missing"));
  YAML::Node draft(YAML::NodeType::Map);
  draft["name"] = "New";
  draft["wanxiang_custom"] = true;
  draft["back_color"] = theme::ColorHex(0x00234567);
  draft["style"]["font_point"] = 18;
  theme::Store(root, "new_theme", draft);
  auto saved = theme::Parse(YAML::Dump(root));
  const auto patch = theme::Member(saved, "patch");
  const auto created = theme::Member(patch, "preset_color_schemes/new_theme");
  assert(created["style"]["font_point"].as<int>() == 18);
  assert(created["back_color"].as<std::string>() == "0x00234567");
  assert(patch["preset_color_schemes/dark/name"].as<std::string>() == "Dark");
  assert(patch["app_options/example.exe/full_shape"].as<bool>());
  assert(theme::OwnsTheme(saved, "new_theme"));
  auto code = theme::Parse(theme::Code("new_theme", draft));
  assert(theme::OwnsTheme(code, "new_theme"));
  assert(!theme::OwnsTheme(code, "dark"));
  theme::RemoveOwnPatch(saved, "new_theme");
  assert(!theme::OwnsTheme(saved, "new_theme"));
  theme::RemoveOwnPatch(saved, "dark");
  assert(theme::OwnsTheme(saved, "darkness"));
  assert(theme::OwnsTheme(saved, "third"));
  theme::RemoveOwnPatch(saved, "third");
  assert(!theme::OwnsTheme(saved, "third"));
  assert(theme::Member(theme::Member(saved, "patch"), "style/color_scheme").as<std::string>() == "dark");
  assert(!theme::ValidId("a/b") && !theme::ValidId("") && !theme::ValidId("a + b"));
  assert(theme::ValidId("a-b_1"));
  bool rejected = false;
  try { theme::Parse("patch: invalid"); } catch (...) { rejected = true; }
  assert(rejected);
  std::cout << "Verified independent theme creation, copy, removal, color alpha and unrelated custom settings\n";
}
