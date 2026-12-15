#include "stdafx.h"
#include "WeaselDeployer.h"
#include "Configurator.h"
#include "ResourceImports.h"
#include "SettingsCenter.h"
#include <WeaselConstants.h>
#include <WeaselIPC.h>
#include <WanxiangRefresh.h>
#include <WanxiangSyncResult.h>
#include <WanxiangSyncIdentity.h>
#include <WanxiangServiceControl.h>
#include <WeaselIPCData.h>
#include <WeaselUtility.h>
#pragma warning(disable : 4005)
#include <rime_api.h>
#include <rime_levers_api.h>
#pragma warning(default : 4005)
#include <algorithm>
#include <atomic>
#include <optional>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include "WeaselDeployer.h"

namespace {

constexpr int kDictCliUsageError = 2;

bool IsDictCommand(const std::wstring& value, const wchar_t* command) {
  return _wcsicmp(value.c_str(), command) == 0;
}

RimeLeversApi* GetLeversApi() {
  RimeModule* levers = rime_get_api()->find_module("levers");
  if (!levers)
    return nullptr;
  return (RimeLeversApi*)levers->get_api();
}

void PrintDictCliUsage() {
  std::wcerr << L"Usage: WanxiangDeployer.exe /dict <command> [arguments]\n"
             << L"Commands:\n"
             << L"  list\n"
             << L"  backup <dict-name>\n"
             << L"  restore <snapshot-file>\n"
             << L"  export <dict-name> <text-file>\n"
             << L"  import <dict-name> <text-file>\n";
}

std::filesystem::path UserDataSyncDir(RimeApi* rime) {
  // The EVO API returns the actual device directory (sync_dir/user_id).
  std::vector<char> dir(32768 * 4 + 1, '\0');
  rime->get_user_data_sync_dir(dir.data(), dir.size());
  if (dir.front() == '\0' || std::find(dir.begin(), dir.end(), '\0') == dir.end())
    return {};
  std::error_code ec;
  auto path = std::filesystem::absolute(std::filesystem::path(u8tow(dir.data())), ec);
  return ec ? std::filesystem::path{} : path;
}

std::optional<std::wstring> ReadInstallationString(const char* key) {
  auto* api = rime_get_api();
  RimeConfig config{};
  if (!api->user_config_open("installation", &config)) return std::nullopt;
  std::optional<std::wstring> result;
  if (const char* value = api->config_get_cstring(&config, key); value && *value)
    result = u8tow(value);
  api->config_close(&config);
  return result;
}

std::optional<std::filesystem::path> ReadConfiguredSyncDirectory() {
  const auto value = ReadInstallationString("sync_dir");
  if (!value) return std::nullopt;
  return std::filesystem::path(*value);
}

bool WriteInstallationId(const std::wstring& expected, const std::wstring& value) {
  auto* api = rime_get_api();
  RimeConfig config{};
  if (!api->user_config_open("installation", &config)) return false;
  const char* id = api->config_get_cstring(&config, "installation_id");
  const bool matches = id && u8tow(id) == expected;
  const auto utf8 = wtou8(value);
  const bool written = matches &&
      api->config_set_string(&config, "installation_id", utf8.c_str());
  const bool closed = api->config_close(&config);
  return written && closed;
}

}  // namespace

static void CreateFileIfNotExist(std::string filename) {
  std::filesystem::path file_path = WeaselUserDataPath() / u8tow(filename);
  DWORD dwAttrib = GetFileAttributes(file_path.c_str());
  if (!(INVALID_FILE_ATTRIBUTES != dwAttrib &&
        0 == (dwAttrib & FILE_ATTRIBUTE_DIRECTORY))) {
    std::wofstream o(file_path.c_str(), std::ios::app);
    o.close();
  }
}
Configurator::Configurator() {
  CreateFileIfNotExist("default.custom.yaml");
  CreateFileIfNotExist("weasel.custom.yaml");
}

void Configurator::Initialize() {
  RIME_STRUCT(RimeTraits, weasel_traits);
  std::string shared_dir = wtou8(WeaselSharedDataPath().wstring());
  std::string user_dir = wtou8(WeaselUserDataPath().wstring());
  weasel_traits.shared_data_dir = shared_dir.c_str();
  weasel_traits.user_data_dir = user_dir.c_str();
  weasel_traits.prebuilt_data_dir = weasel_traits.shared_data_dir;
  std::string distribution_name = wtou8(get_weasel_ime_name());
  weasel_traits.distribution_name = distribution_name.c_str();
  weasel_traits.distribution_code_name = WEASEL_CODE_NAME;
  weasel_traits.distribution_version = WEASEL_PRODUCT_VERSION;
  weasel_traits.app_name = "rime.wanxiang-ime";
  std::string log_dir = WeaselLogPath().u8string();
  weasel_traits.log_dir = log_dir.c_str();
  RimeApi* rime_api = rime_get_api();
  assert(rime_api);
  rime_api->setup(&weasel_traits);
  LOG(INFO) << "WeaselDeployer reporting.";
  rime_api->deployer_initialize(NULL);
}

int Configurator::Run(bool installing) {
  return RunSettingsCenter(*this, installing);
}

int Configurator::WithMaintenance(const std::function<int()>& work,
                                  bool report_errors, weasel::MaintenanceKind kind) {
  using namespace weasel;
  // This gate is not the Rime ownership mutex: it remains held through
  // EndMaintenance, so another deploy/sync cannot start during activation.
  MaintenanceMutex operation(kMaintenanceOperationMutex);
  if (!operation) {
    RecordMaintenanceEvent("Maintenance admission failed: another operation owns the gate.");
    return weasel::kStartupDeploymentDeferred;
  }
  MaintenanceMutex rime_gate(kRimeMaintenanceMutex);
  if (!rime_gate) {
    RecordMaintenanceEvent("Maintenance admission failed: Rime workspace is owned.");
    if (report_errors) {
      MSG_BY_IDS(IDS_STR_DEPLOYING_WAIT, IDS_STR_WEASEL,
                 MB_OK | MB_ICONINFORMATION);
    }
    return weasel::kStartupDeploymentDeferred;
  }
  struct Lifecycle {
    MaintenanceKind kind;
    bool finished = false;
    explicit Lifecycle(MaintenanceKind value) : kind(value) {
      PostMaintenanceNotice(kind, MaintenancePhase::Preparing);
    }
    ~Lifecycle() {
      if (!finished) PostMaintenanceNotice(kind, MaintenancePhase::Failure);
    }
    void Finish(bool ok) {
      finished = true;
      PostMaintenanceNotice(kind, ok ? MaintenancePhase::Success : MaintenancePhase::Failure);
    }
  } lifecycle(kind);

  weasel::Client client;
  bool connected = false;
  bool server_expected = FindWindowW(WEASEL_IPC_WINDOW, nullptr) != nullptr;
  int result = 1;
  try {
    connected = client.Connect();
    // A just-created IPC window can precede the named-pipe listener.
    // Retry the startup race on the worker, never on the settings/UI thread.
    for (int i = 0; !connected && i < 30 &&
         FindWindowW(WEASEL_IPC_WINDOW, nullptr); ++i) {
      Sleep(100);
      connected = client.Connect();
    }
    server_expected = server_expected || connected;
    // The server must acknowledge that the user's databases are closed.
    if ((!connected && FindWindowW(WEASEL_IPC_WINDOW, nullptr)) ||
        (connected && !client.StartMaintenance())) {
      RecordMaintenanceEvent("Cannot enter input service maintenance.");
    } else {
      result = work();
      if (result != 0)
        RecordMaintenanceEvent("Maintenance work failed: kind=" +
            std::to_string(static_cast<unsigned>(kind)) + ", result=" + std::to_string(result));
    }
  } catch (const std::exception& e) {
    RecordMaintenanceEvent(std::string("Settings operation failed: ") + e.what());
  } catch (...) {
    RecordMaintenanceEvent("Settings operation failed: unknown exception.");
  }
  RecordMaintenanceEvent("Maintenance work finished: kind=" +
      std::to_string(static_cast<unsigned>(kind)) + ", result=" + std::to_string(result));
  PostMaintenanceNotice(kind, MaintenancePhase::Resuming);
  rime_gate.Release();
  try {
    // Rime's existing gate is gone, but the operation gate is still owned.
    // Do not announce success until the service acknowledges activation.
    if (connected || client.Connect()) {
      if (!client.EndMaintenance()) {
        RecordMaintenanceEvent("Input service did not resume after maintenance.");
        result = 1;
      }
    } else if (server_expected || FindWindowW(WEASEL_IPC_WINDOW, nullptr)) {
      RecordMaintenanceEvent("Input service disconnected during maintenance.");
      result = 1;
    }
  } catch (...) {
    RecordMaintenanceEvent("Cannot resume input service.");
    result = 1;
  }
  if (result == 0) NotifyFrontendAppearance(WEASEL_IPC_WINDOW);
  lifecycle.Finish(result == 0);
  RecordMaintenanceEvent("Maintenance lifecycle finished: kind=" +
      std::to_string(static_cast<unsigned>(kind)) + ", result=" + std::to_string(result));
  return result;
}

namespace {
struct MaintenanceNotifications {
  const DeploymentProgress* progress = nullptr;
  std::atomic<int> result{0};

  static void Notify(void* object, RimeSessionId, const char* type,
                     const char* value) {
    auto& state = *static_cast<MaintenanceNotifications*>(object);
    if (!type || !value || std::strcmp(type, "deploy"))
      return;
    if (!std::strcmp(value, "start")) {
      state.result = 0;
      if (state.progress && *state.progress)
        (*state.progress)(DeploymentStage::Compiling);
    } else if (!std::strcmp(value, "success")) {
      state.result = 1;
    } else if (!std::strcmp(value, "failure")) {
      state.result = -1;
    }
  }
};

class ScopedNotifications {
 public:
  ScopedNotifications(RimeApi* api, MaintenanceNotifications* state)
      : api_(api) {
    api_->set_notification_handler(&MaintenanceNotifications::Notify, state);
  }
  ~ScopedNotifications() { api_->set_notification_handler(nullptr, nullptr); }
 private:
  RimeApi* api_;
};
}  // namespace

int Configurator::UpdateWorkspace(bool report_errors,
                                  const DeploymentProgress& progress,
                                  const std::function<bool()>& prepare) {
  const DeploymentProgress lifecycle_progress = [&](DeploymentStage stage) {
    using namespace weasel;
    if (stage == DeploymentStage::Compiling)
      PostMaintenanceNotice(MaintenanceKind::Deploy, MaintenancePhase::Working);
    else if (stage == DeploymentStage::Frontend)
      PostMaintenanceNotice(MaintenanceKind::Deploy, MaintenancePhase::Frontend);
    // WithMaintenance owns the authoritative Preparing/Resuming/terminal edges.
    if (progress) progress(stage);
  };
  const int result = WithMaintenance([&] {
    if (progress) progress(DeploymentStage::Preparing);
    if (!resource_imports::RecoverPending(*this)) return 1;
    if (prepare && !prepare()) return 1;
    return DeployWorkspaceInMaintenance(lifecycle_progress);
  }, report_errors, weasel::MaintenanceKind::Deploy);
  // A deployment launched without a server (CLI or wizard) must also bring
  // up the service. The engine and operation locks have both been released.
  if (result == 0 && !FindWindowW(WEASEL_IPC_WINDOW, nullptr) &&
      !weasel::LaunchInstalledCommand(WeaselSharedDataPath().parent_path().wstring(),
                                      L"WanxiangServer.exe", L"/start")) {
    RecordMaintenanceEvent("Deployment completed but could not launch input service.");
    return 1;
  }
  return result;
}

// Caller holds the server maintenance guard. Resource transactions need
// both deployment and rollback before the input service resumes.
int Configurator::DeployWorkspaceInMaintenance(const DeploymentProgress& progress) {
    RimeApi* rime = rime_get_api();
    bool deployed = false;
    if (RIME_API_AVAILABLE(rime, get_deployment_result) &&
        RIME_API_AVAILABLE(rime, free_deployment_result)) {
      MaintenanceNotifications state;
      state.progress = &progress;
      {
        ScopedNotifications notifications(rime, &state);
        const bool started = rime->start_maintenance(True);
        if (started)
          rime->join_maintenance_thread();
        RimeDeploymentResult result = {};
        if (started && rime->get_deployment_result(&result)) {
          deployed = result.success && state.result == 1;
          rime->free_deployment_result(&result);
        }
        if (RIME_API_AVAILABLE(rime, deployment_has_other_failure) &&
            rime->deployment_has_other_failure())
          deployed = false;
      }
    } else {
      if (progress)
        progress(DeploymentStage::Compiling);
      deployed = rime->deploy();
    }
    if (deployed) {
      if (progress)
        progress(DeploymentStage::Frontend);
      deployed = rime->deploy_config_file("weasel.yaml", "config_version");
    }
    if (deployed) {
      const auto stamp = WeaselUserDataPath() / L"build" / L".wanxiang-deployed";
      std::ofstream done(stamp, std::ios::binary | std::ios::trunc);
      done << WEASEL_PRODUCT_VERSION << '\n';
      done.close();
      if (!done) {
        LOG(ERROR) << "Cannot record successful installation deployment.";
        deployed = false;
      }
    }
    if (progress)
      progress(DeploymentStage::Resuming);
    return deployed ? 0 : 1;
}

int Configurator::DictManagement() {
  return RunSettingsCenter(*this, false, true);
}

int Configurator::DictManagement(const std::vector<std::wstring>& args) {
  if (args.empty()) {
    return DictManagement();
  }

  const std::wstring& command = args.front();
  if (IsDictCommand(command, L"help")) {
    PrintDictCliUsage();
    return args.size() == 1 ? 0 : kDictCliUsageError;
  }

  const bool list = IsDictCommand(command, L"list");
  const bool backup = IsDictCommand(command, L"backup");
  const bool restore = IsDictCommand(command, L"restore");
  const bool export_dict = IsDictCommand(command, L"export");
  const bool import_dict = IsDictCommand(command, L"import");

  const size_t expected_args =
      list ? 1 : (backup || restore ? 2 : (export_dict || import_dict ? 3 : 0));
  if (!expected_args || args.size() != expected_args) {
    PrintDictCliUsage();
    return kDictCliUsageError;
  }

  return WithMaintenance([&] {
    RimeApi* rime = rime_get_api();
    RimeLeversApi* api = GetLeversApi();
    int result = 0;

    if (!api) {
      LOG(ERROR) << "Rime levers module is unavailable.";
      result = 1;
    } else if (RIME_API_AVAILABLE(rime, run_task)) {
      rime->run_task("installation_update");
    }

    if (!result && list) {
      RimeUserDictIterator iter = {0};
      if (!api->user_dict_iterator_init(&iter)) {
        LOG(ERROR) << "Failed to enumerate user dictionaries.";
        result = 1;
      } else {
        while (const char* dict = api->next_user_dict(&iter)) {
          std::wcout << u8tow(dict) << std::endl;
        }
        api->user_dict_iterator_destroy(&iter);
      }
    } else if (!result && backup) {
      const std::string dict_name = wtou8(args[1]);
      if (!api->backup_user_dict(dict_name.c_str())) {
        LOG(ERROR) << "Failed to backup user dictionary: " << dict_name;
        result = 1;
      } else {
        const std::filesystem::path snapshot =
            UserDataSyncDir(rime) / (args[1] + L".userdb.txt");
        std::wcout << snapshot.wstring() << std::endl;
      }
    } else if (!result && restore) {
      const std::string snapshot = wtou8(args[1]);
      if (!api->restore_user_dict(snapshot.c_str())) {
        LOG(ERROR) << "Failed to restore user dictionary: " << snapshot;
        result = 1;
      }
    } else if (!result && export_dict) {
      const std::string dict_name = wtou8(args[1]);
      const std::string text_file = wtou8(args[2]);
      const int count =
          api->export_user_dict(dict_name.c_str(), text_file.c_str());
      if (count < 0) {
        LOG(ERROR) << "Failed to export user dictionary: " << dict_name;
        result = 1;
      } else {
        std::wcout << count << std::endl;
      }
    } else if (!result && import_dict) {
      const std::string dict_name = wtou8(args[1]);
      const std::string text_file = wtou8(args[2]);
      const int count =
          api->import_user_dict(dict_name.c_str(), text_file.c_str());
      if (count < 0) {
        LOG(ERROR) << "Failed to import user dictionary: " << dict_name;
        result = 1;
      } else {
        std::wcout << count << std::endl;
      }
    }

    return result;
  });
}

std::filesystem::path Configurator::SyncDirectory() const {
  auto configured = ReadConfiguredSyncDirectory();
  return configured ? *configured : WeaselUserDataPath() / L"sync";
}

int Configurator::SetSyncDirectory(const std::filesystem::path& directory) {
  std::error_code ec;
  if (!directory.is_absolute() || !std::filesystem::is_directory(directory, ec) || ec)
    return 1;
  // Use the native user-config API, not a text replacement of installation.yaml.
  // Serialize against sync/deploy; keep the installation ID and all other fields.
  return WithMaintenance([&] {
    auto* api = rime_get_api();
    RimeConfig config{};
    if (!api->user_config_open("installation", &config)) return 1;
    const char* id = api->config_get_cstring(&config, "installation_id");
    const auto utf8 = wtou8(directory.wstring());
    const bool written = id && *id &&
        api->config_set_string(&config, "sync_dir", utf8.c_str());
    const bool closed = api->config_close(&config);
    // The user_config component saves on close; check the persisted value.
    const auto saved = ReadConfiguredSyncDirectory();
    return written && closed && saved && *saved == directory ? 0 : 1;
  });
}

std::wstring Configurator::SyncId() const {
  return ReadInstallationString("installation_id").value_or(L"");
}

int Configurator::RenameSyncId(const std::wstring& expected_id,
                               const std::wstring& new_id, SyncIdChange* outcome) {
  if (outcome) *outcome = {};
  auto fail = [&](const wchar_t* message) {
    if (outcome) outcome->error = message;
    RecordMaintenanceEvent("Sync ID rename failed: " + wtou8(std::wstring(message)));
    return 1;
  };
  if (!weasel::ValidSyncId(new_id))
    return fail(L"同步 ID 不是合法的文件夹名称");
  if (expected_id == new_id) return 0;
  return WithMaintenance([&] {
    const auto old_id = SyncId();
    if (old_id != expected_id || !weasel::ValidSyncId(old_id))
      return fail(L"原同步 ID 无效或已变更，请刷新后重试");
    // Use the same device identity and root as EVO, never move any sibling
    // device's data or alter sync_dir as part of an identity change.
    if (!rime_get_api()->run_task("installation_update"))
      return fail(L"无法读取当前同步配置");
    const auto source = UserDataSyncDir(rime_get_api());
    if (source.empty() || source.filename() != std::filesystem::path(old_id))
      return fail(L"无法确认当前设备同步目录");
    const auto destination = source.parent_path() / new_id;

    const auto renamed = weasel::RenameSyncDeviceDirectory(source, destination);
    switch (renamed) {
      case weasel::SyncDirectoryRename::Conflict:
        return fail(L"新同步 ID 已存在，请使用其他名称");
      case weasel::SyncDirectoryRename::CaseOnly:
        return fail(L"仅改变大小写时，请先改为其他名称");
      case weasel::SyncDirectoryRename::Unsafe:
        return fail(L"原同步目录不是普通文件夹，拒绝重命名");
      case weasel::SyncDirectoryRename::Failed:
        return fail(L"无法重命名同步文件夹，请检查权限和文件占用");
      default: break;
    }
    // Missing source is normal before the first sync. Do not create an
    // empty device directory merely to change its ID.
    WriteInstallationId(old_id, new_id);
    // user_config saves on close; the persisted field is authoritative.
    const auto saved = SyncId();
    if (saved != new_id) {
      if (saved != old_id)
        return fail(L"无法确认配置保存结果，请检查 installation.yaml 和同步目录");
      if (renamed == weasel::SyncDirectoryRename::Moved &&
          weasel::RenameSyncDeviceDirectory(destination, source) !=
              weasel::SyncDirectoryRename::Moved)
        return fail(L"配置未保存且目录回滚失败，请检查同步目录");
      return fail(L"无法保存同步 ID，原目录已保留");
    }

    if (outcome) outcome->changed = true;
    // Refresh the deployer's cached user_id; the resident service rereads
    // installation.yaml during EndMaintenance. The next sync uses the new ID.
    if (!rime_get_api()->run_task("installation_update") ||
        UserDataSyncDir(rime_get_api()) != destination)
      return fail(L"同步 ID 已修改，但引擎配置刷新失败");
    RecordMaintenanceEvent("Sync ID and device directory renamed successfully.");
    return 0;
  });
}

int Configurator::SyncUserData(SyncOutcome* outcome) {
  if (outcome) *outcome = {};
  // A sync cannot repair incompatible/missing compiled resources. Say why
  // before touching any user dictionaries, and allow the startup deploy to run.
  if (WanxiangDeploymentPending()) {
    RecordMaintenanceEvent("Sync refused: workspace deployment is pending.");
    weasel::PostMaintenanceNotice(weasel::MaintenanceKind::Sync,
                                  weasel::MaintenancePhase::Rejected);
    return 1;
  }
  const int result = WithMaintenance([&] {
    RimeApi* rime = rime_get_api();
    // EVO uses the deploy notification channel for synchronization too.
    // Its start/terminal events are not a deployment of schemes.
    const DeploymentProgress progress = [](DeploymentStage stage) {
      if (stage == DeploymentStage::Compiling)
        weasel::PostMaintenanceNotice(weasel::MaintenanceKind::Sync,
                                      weasel::MaintenancePhase::Working);
    };
    MaintenanceNotifications state;
    state.progress = &progress;
    ScopedNotifications notifications(rime, &state);
    if (!rime->sync_user_data()) {
      RecordMaintenanceEvent("Rime rejected the user-data sync request.");
      return 1;
    }
    rime->join_maintenance_thread();
    if (state.result != 1) {
      RecordMaintenanceEvent("Rime user-data sync did not report success: " +
                             std::to_string(state.result.load()));
      return 1;
    }
    if (outcome) {
      outcome->data_synced = true;
      outcome->directory = UserDataSyncDir(rime);
    }
    return 0;
  }, false, weasel::MaintenanceKind::Sync);
  // Only report a completed sync after the service has acknowledged resumption.
  if (result == 0 && outcome)
    outcome->notice_delivered = weasel::SendSyncCompletion(outcome->directory);
  return result;
}
