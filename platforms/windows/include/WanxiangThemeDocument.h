#pragma once

#include <yaml-cpp/yaml.h>
#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

namespace weasel::theme {

inline bool ValidId(const std::string& id) {
  return !id.empty() && id.size() <= 64 &&
      std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '-';
      });
}

inline YAML::Node Member(const YAML::Node& node, const std::string& key) {
  // Missing const keys can yield yaml-cpp's invalid/zombie node. Never
  // query its type or propagate it to the caller.
  if (!node.IsMap()) return YAML::Node(YAML::NodeType::Undefined);
  const auto value = node[key];
  return value.IsDefined() ? value : YAML::Node(YAML::NodeType::Undefined);
}

inline YAML::Node Parse(const std::string& bytes) {
  if (bytes.empty()) return YAML::Node(YAML::NodeType::Map);
  const auto documents = YAML::LoadAll(bytes);
  if (documents.size() != 1 || !documents.front().IsMap())
    throw std::runtime_error("Invalid theme customization");
  const auto root = documents.front();
  const auto patch = Member(root, "patch");
  if (patch.IsDefined() && !patch.IsNull() && !patch.IsMap())
    throw std::runtime_error("Invalid customization patch");
  return root;
}

inline std::string ColorHex(unsigned int argb) {
  static constexpr char digits[] = "0123456789ABCDEF";
  std::string result = "0x00000000";
  for (int i = 0; i < 8; ++i)
    result[static_cast<size_t>(9 - i)] = digits[(argb >> (i * 4)) & 15];
  return result;
}

inline std::string Path(const std::string& id) {
  if (!ValidId(id)) throw std::runtime_error("Invalid theme id");
  return "preset_color_schemes/" + id;
}

inline void RemoveOwnPatch(YAML::Node root, const std::string& id) {
  const auto key = Path(id);
  auto patch = root["patch"];
  if (!patch.IsMap()) return;
  std::vector<std::string> remove;
  for (const auto& entry : patch) {
    if (!entry.first.IsScalar()) continue;
    const auto path = entry.first.Scalar();
    if (path == key || path.rfind(key + "/", 0) == 0) remove.push_back(path);
  }
  for (const auto& path : remove) patch.remove(path);
  for (const char* group : {"preset_color_schemes", "preset_color_schemes/+"}) {
    if (Member(patch, group).IsMap()) patch[group].remove(id);
  }
}

inline bool OwnsTheme(const YAML::Node& root, const std::string& id) {
  if (!ValidId(id)) return false;
  const auto patch = Member(root, "patch");
  if (!patch.IsMap()) return false;
  const auto key = Path(id);
  const auto item = Member(patch, key);
  if (item.IsMap() || Member(patch, key + "/name").IsScalar()) return true;
  for (const char* group : {"preset_color_schemes", "preset_color_schemes/+"}) {
    const auto map = Member(patch, group);
    if (Member(map, id).IsMap()) return true;
  }
  return false;
}

inline void Store(YAML::Node root, const std::string& id, const YAML::Node& theme) {
  if (!theme.IsMap()) throw std::runtime_error("Invalid theme data");
  RemoveOwnPatch(root, id);
  if (!root["patch"].IsMap()) root["patch"] = YAML::Node(YAML::NodeType::Map);
  root["patch"][Path(id)] = YAML::Clone(theme);
}

inline std::string Code(const std::string& id, const YAML::Node& theme) {
  YAML::Node custom(YAML::NodeType::Map);
  Store(custom, id, theme);
  return YAML::Dump(custom) + "\n";
}

}  // namespace weasel::theme
