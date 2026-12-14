#pragma once
#include <windows.h>

class Configurator;

// Shared by the interactive entry points and the existing window.
inline constexpr wchar_t kWanxiangSettingsWindowClass[] = L"WanxiangSettingsCenter";
inline constexpr UINT kActivateWanxiangSettings = WM_APP + 54;

// The first-run wizard and ordinary settings share the same window.
int RunSettingsCenter(Configurator& configurator, bool installing,
                      bool dictionary_page = false, bool deploy_now = false);
