#include "rimeengine.h"
#include "rimeservice.h"
#include "rimestate.h"

#include <fcitx-utils/misc.h>
#include <string>
#include <unordered_set>
#include <vector>

namespace fcitx::rime {
namespace {

using Settings = RimeService::RuntimeSetting;
using Values = std::vector<std::string>;

void requireSettingsApi(rime_api_t *api) {
    if (api->is_maintenance_mode()) {
        throw dbus::MethodCallError("org.fcitx.Fcitx.WanxiangIme1.Busy",
                                    "Wanxiang is deploying schemas");
    }
    if (!RIME_API_AVAILABLE(api, get_settings) ||
        !RIME_API_AVAILABLE(api, get_setting_info) ||
        !RIME_API_AVAILABLE(api, get_setting) ||
        !RIME_API_AVAILABLE(api, free_setting_values) ||
        !RIME_API_AVAILABLE(api, select_setting) ||
        !RIME_API_AVAILABLE(api, free_string_list)) {
        throw dbus::MethodCallError("org.fcitx.Fcitx.WanxiangIme1.Unavailable",
                                    "Runtime settings are unavailable");
    }
}

void requireSchema(const RimeEngine &engine, const std::string &schema) {
    if (!engine.schemas().contains(schema)) {
        throw dbus::MethodCallError("org.freedesktop.DBus.Error.InvalidArgs",
                                    "Unknown or unavailable Wanxiang schema");
    }
}

Settings readSetting(rime_api_t *api, RimeSessionId session,
                     const std::string &schema, const std::string &group) {
    char label[2048] = {};
    Bool fixed = False;
    RimeSettingMode mode = {};
    RimeSettingValue *values = nullptr;
    size_t count = 0;
    if (!api->get_setting_info(schema.c_str(), group.c_str(), label,
                               sizeof(label), &fixed) ||
        !api->get_setting(session, schema.c_str(), group.c_str(), &mode, &values,
                          &count)) {
        throw dbus::MethodCallError("org.fcitx.Fcitx.WanxiangIme1.ReadFailed",
                                    "Failed to read a runtime setting");
    }
    ScopeExit release([&] { api->free_setting_values(values, count); });
    std::vector<RimeService::SettingValue> choices;
    choices.reserve(count);
    for (size_t index = 0; index < count; ++index) {
        const auto &value = values[index];
        choices.emplace_back(value.value, value.label ? value.label : value.value,
                             value.selected != False);
    }
    return {group, *label ? label : group, static_cast<int32_t>(mode),
            fixed != False, std::move(choices)};
}

Values selectedValues(const Settings &setting) {
    Values values;
    for (const auto &choice : std::get<4>(setting.data())) {
        const auto &[value, label, selected] = choice.data();
        if (selected) {
            values.push_back(value);
        }
    }
    return values;
}

bool applySetting(rime_api_t *api, RimeSessionId session,
                  const std::string &schema, const std::string &group,
                  const Values &values) {
    std::vector<const char *> selected;
    selected.reserve(values.size());
    for (const auto &value : values) {
        selected.push_back(value.c_str());
    }
    return api->select_setting(session, schema.c_str(), group.c_str(),
                               selected.data(), selected.size()) != False;
}

} // namespace

std::vector<RimeService::SettingsSchema> RimeService::listSettingsSchemas() {
    auto *api = engine_->api();
    requireSettingsApi(api);
    std::vector<SettingsSchema> schemas;
    RimeSchemaList list{};
    if (!api->get_schema_list(&list)) {
        return schemas;
    }
    ScopeExit release([&] { api->free_schema_list(&list); });

    char initial[512] = {};
    if (RIME_API_AVAILABLE(api, get_initial_schema)) {
        api->get_initial_schema(initial, sizeof(initial));
    }
    schemas.reserve(list.size);
    for (size_t index = 0; index < list.size; ++index) {
        const auto &entry = list.list[index];
        if (!entry.schema_id) {
            continue;
        }
        const std::string id(entry.schema_id);
        schemas.emplace_back(id, entry.name ? entry.name : id, id == initial);
    }
    return schemas;
}

std::vector<uintptr_t> RimeService::settingSessions(const std::string &schema) {
    auto *api = engine_->api();
    std::vector<RimeSessionId> sessions;
    std::unordered_set<RimeSessionId> seen;
    auto collect = [&](InputContext *ic) {
        if (auto *state = ic ? engine_->state(ic) : nullptr) {
            const auto session = state->session(false);
            char current[512] = {};
            if (session && seen.insert(session).second &&
                api->get_current_schema(session, current, sizeof(current)) &&
                schema == current) {
                sessions.push_back(session);
            }
        }
        return true;
    };
    auto *instance = engine_->instance();
    collect(instance->mostRecentInputContext());
    instance->inputContextManager().foreach(collect);
    if (sessions.empty()) {
        sessions.push_back(0);
    }
    return sessions;
}

std::vector<RimeService::RuntimeSetting>
RimeService::getRuntimeSettings(const std::string &schema) {
    auto *api = engine_->api();
    requireSettingsApi(api);
    requireSchema(*engine_, schema);
    RimeStringList groups{};
    if (!api->get_settings(schema.c_str(), &groups)) {
        throw dbus::MethodCallError("org.fcitx.Fcitx.WanxiangIme1.ReadFailed",
                                    "Failed to list runtime settings");
    }
    ScopeExit release([&] { api->free_string_list(&groups); });
    const auto sessions = settingSessions(schema);
    std::vector<RuntimeSetting> settings;
    settings.reserve(groups.size);
    for (size_t index = 0; index < groups.size; ++index) {
        settings.push_back(
            readSetting(api, sessions.front(), schema, groups.list[index]));
    }
    return settings;
}

RimeService::RuntimeSetting
RimeService::setRuntimeSetting(const std::string &schema, const std::string &group,
                               const std::vector<std::string> &values) {
    auto *api = engine_->api();
    requireSettingsApi(api);
    requireSchema(*engine_, schema);
    const auto sessions = settingSessions(schema);

    Values persisted;
    std::vector<Values> previous;
    if (sessions.size() > 1) {
        persisted = selectedValues(readSetting(api, 0, schema, group));
        previous.reserve(sessions.size());
        for (const auto session : sessions) {
            previous.push_back(
                selectedValues(readSetting(api, session, schema, group)));
        }
    }

    for (size_t index = 0; index < sessions.size(); ++index) {
        if (applySetting(api, sessions[index], schema, group, values)) {
            continue;
        }
        if (index > 0) {
            // A session may fail to reload; restore any sessions already updated
            // and save the previous per-schema preference last.
            bool restored = true;
            for (size_t changed = 0; changed < index; ++changed) {
                restored = applySetting(api, sessions[changed], schema, group,
                                        previous[changed]) && restored;
            }
            restored = applySetting(api, 0, schema, group, persisted) && restored;
            if (!restored) {
                throw dbus::MethodCallError(
                    "org.fcitx.Fcitx.WanxiangIme1.PartialUpdate",
                    "Some sessions could not restore the previous setting");
            }
        }
        throw dbus::MethodCallError("org.fcitx.Fcitx.WanxiangIme1.Rejected",
                                    "The engine did not apply the setting");
    }

    if (!sessions.front()) {
        settingsChanged();
    }
    return readSetting(api, sessions.front(), schema, group);
}

} // namespace fcitx::rime
