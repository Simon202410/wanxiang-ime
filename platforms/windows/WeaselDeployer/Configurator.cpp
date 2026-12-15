#include "stdafx.h"
#include "WeaselDeployer.h"
#include "Configurator.h"
#include "ResourceImports.h"
#include "SettingsCenter.h"
#include <WeaselConstants.h>
#include <WeaselIPC.h>
#include <WanxiangRefresh.h>
#include <WeaselIPCData.h>
#include <WeaselUtility.h>
#pragma warning(disable : 4005)
#include <rime_api.h>
#include <rime_levers_api.h>
#pragma warning(default : 4005)
#include <atomic>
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
  char dir[MAX_PATH] = {0};
  rime->get_user_data_sync_dir(dir, _countof(dir));
  return std::filesystem::path(u8tow(dir));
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

int Configurator::RunDeploymentPanel() {
  return RunSettingsCenter(*this, false, false, true);
}

int Configurator::WithMaintenance(const std::function<int()>& work,
                                  bool report_errors) {
  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"WanxiangDeployerMutex");
  if (!mutex)
    return 1;
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    CloseHandle(mutex);
    if (report_errors) {
      MSG_BY_IDS(IDS_STR_DEPLOYING_WAIT, IDS_STR_WEASEL,
                 MB_OK | MB_ICONINFORMATION);
    }
    return 1;
  }
  weasel::Client client;
  const bool connected = client.Connect();
  if ((connected && !client.StartMaintenance()) ||
      (!connected && FindWindowW(WEASEL_IPC_WINDOW, nullptr))) {
    // A reachable server must acknowledge that its user data is closed.
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    if (connected)
      client.EndMaintenance();
    return 1;
  }
  int result = 1;
  try {
    result = work();
  } catch (const std::exception& e) {
    LOG(ERROR) << "Settings operation failed: " << e.what();
  } catch (...) {
    LOG(ERROR) << "Settings operation failed.";
  }
  ReleaseMutex(mutex);
  CloseHandle(mutex);
  // Always release the deployment guard before allowing service initialization.
  if (connected || client.Connect())
    client.EndMaintenance();
  // The server has resumed. Existing TSF windows and the tray must refresh
  // even when the icon's pathname did not change.
  if (result == 0) weasel::NotifyFrontendAppearance(WEASEL_IPC_WINDOW);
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
  return WithMaintenance([&] {
    if (!resource_imports::RecoverPending(*this)) return 1;
    if (progress)
      progress(DeploymentStage::Preparing);
    if (prepare && !prepare())
      return 1;
    return DeployWorkspaceInMaintenance(progress);
  }, report_errors);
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

int Configurator::SyncUserData() {
  return WithMaintenance([] {
    RimeApi* rime = rime_get_api();
    MaintenanceNotifications state;
    ScopedNotifications notifications(rime, &state);
    if (!rime->sync_user_data())
      return 1;
    rime->join_maintenance_thread();
    return state.result == 1 ? 0 : 1;
  });
}
