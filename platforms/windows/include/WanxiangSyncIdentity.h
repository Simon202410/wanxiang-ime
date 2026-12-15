#pragma once

#include <windows.h>
#include <filesystem>
#include <string>

namespace weasel {

// installation_id is a single child directory name, not a path.
// Reject names that Windows aliases or treats as device files.
inline bool ValidSyncId(const std::wstring& id) {
  if (id.empty() || id.size() > 255 || id.front() == L' ' ||
      id.back() == L' ' || id.back() == L'.' ||
      id.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos)
    return false;
  for (wchar_t c : id)
    if (c < 32) return false;
  auto base = id.substr(0, id.find(L'.'));
  while (!base.empty() && base.back() == L' ') base.pop_back();
  const auto equal = [&](const wchar_t* name) {
    return CompareStringOrdinal(base.c_str(), -1, name, -1, TRUE) == CSTR_EQUAL;
  };
  if (equal(L"CON") || equal(L"PRN") || equal(L"AUX") || equal(L"NUL") ||
      equal(L"CONIN$") || equal(L"CONOUT$")) return false;
  if (base.size() == 4 &&
      (CompareStringOrdinal(base.c_str(), 3, L"COM", 3, TRUE) == CSTR_EQUAL ||
       CompareStringOrdinal(base.c_str(), 3, L"LPT", 3, TRUE) == CSTR_EQUAL) &&
      ((base[3] >= L'1' && base[3] <= L'9') ||
       base[3] == L'\u00b9' || base[3] == L'\u00b2' || base[3] == L'\u00b3'))
    return false;
  return true;
}

enum class SyncDirectoryRename { Moved, Missing, Conflict, CaseOnly, Unsafe, Failed };

inline bool MissingSyncPath(DWORD error) {
  return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

// Rename in place, without merging, copying, replacing, or following a
// device-directory junction. The caller owns the Rime maintenance lock.
inline SyncDirectoryRename RenameSyncDeviceDirectory(
    const std::filesystem::path& source, const std::filesystem::path& destination) {
  if (!source.is_absolute() || !destination.is_absolute() ||
      source.parent_path() != destination.parent_path() ||
      !ValidSyncId(source.filename().wstring()) ||
      !ValidSyncId(destination.filename().wstring()))
    return SyncDirectoryRename::Unsafe;
  if (CompareStringOrdinal(source.filename().c_str(), -1,
                           destination.filename().c_str(), -1, TRUE) == CSTR_EQUAL)
    return SyncDirectoryRename::CaseOnly;

  const DWORD target = GetFileAttributesW(destination.c_str());
  if (target != INVALID_FILE_ATTRIBUTES) return SyncDirectoryRename::Conflict;
  if (!MissingSyncPath(GetLastError())) return SyncDirectoryRename::Failed;

  const DWORD current = GetFileAttributesW(source.c_str());
  if (current == INVALID_FILE_ATTRIBUTES)
    return MissingSyncPath(GetLastError()) ? SyncDirectoryRename::Missing :
                                           SyncDirectoryRename::Failed;
  if (!(current & FILE_ATTRIBUTE_DIRECTORY) || (current & FILE_ATTRIBUTE_REPARSE_POINT))
    return SyncDirectoryRename::Unsafe;

  // No MOVEFILE_REPLACE_EXISTING: even if another device creates the
  // destination after the check, the existing data must not be overwritten.
  if (MoveFileExW(source.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH))
    return SyncDirectoryRename::Moved;
  const DWORD error = GetLastError();
  return error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS
      ? SyncDirectoryRename::Conflict : SyncDirectoryRename::Failed;
}

}  // namespace weasel
