#pragma once

class Configurator;

// The first-run wizard and ordinary settings share the same window.
int RunSettingsCenter(Configurator& configurator, bool installing,
                      bool dictionary_page = false, bool deploy_now = false);
