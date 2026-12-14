#include "stdafx.h"
#include "SettingsCenter.h"
#include "Configurator.h"
#include "UIStyleSettings.h"
#include "UIStyleSettingsDialog.h"
#include <WeaselConstants.h>
#include <WeaselIPC.h>
#include <WeaselUtility.h>
#include <rime_api.h>
#include <rime_levers_api.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <winhttp.h>
#include <algorithm>
#include <array>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <thread>
#include <utility>
#include <vector>
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "winhttp.lib")

namespace {
namespace fs = std::filesystem;

constexpr COLORREF kGreen = RGB(73, 129, 77);
constexpr COLORREF kMint = RGB(226, 236, 227);
constexpr COLORREF kSidebar = RGB(246, 249, 246);
constexpr COLORREF kWhite = RGB(255, 255, 255);
constexpr COLORREF kInk = RGB(38, 47, 40);
constexpr COLORREF kMuted = RGB(104, 116, 107);
constexpr COLORREF kBorder = RGB(218, 226, 219);
constexpr UINT kJobDone = WM_APP + 51;
constexpr UINT kDeployStage = WM_APP + 52;
constexpr UINT kStartUpgrade = WM_APP + 53;
constexpr wchar_t kWindowClass[] = L"WanxiangSettingsCenter";
constexpr wchar_t kPageClass[] = L"WanxiangSettingsPage";

enum class Page { Prepare, Deploy, Theme, Schemas, Dictionaries, WanxiangUpdate, Data, About };
enum class ButtonKind { Normal, Primary, Navigation, ThemeCard, Preview };

struct SchemaChoice {
  std::string id;
  std::wstring name;
};
struct ThemeChoice {
  ColorSchemeInfo info;
  weasel::UIStyle style;
};
struct RuntimeValue {
  std::string value;
  std::wstring label;
  bool selected;
  bool original;
};
struct RuntimeGroup {
  std::string id;
  std::wstring label;
  RimeSettingMode mode = kRimeSettingSingle;
  bool fixed = false;
  std::vector<RuntimeValue> values;
  bool Dirty() const {
    return std::any_of(values.begin(), values.end(),
                       [](const RuntimeValue& v) { return v.selected != v.original; });
  }
};
struct RuntimePage {
  bool loaded = false;
  std::vector<RuntimeGroup> groups;
};

RimeApi* Rime() { return rime_get_api(); }

RimeLeversApi* Levers() {
  auto* module = Rime()->find_module("levers");
  return module ? reinterpret_cast<RimeLeversApi*>(module->get_api()) : nullptr;
}

class SwitcherOwner {
 public:
  explicit SwitcherOwner(RimeLeversApi* api)
      : api_(api), ptr(api->switcher_settings_init()) {}
  ~SwitcherOwner() {
    if (ptr)
      api_->custom_settings_destroy(reinterpret_cast<RimeCustomSettings*>(ptr));
  }
  RimeCustomSettings* Custom() const {
    return reinterpret_cast<RimeCustomSettings*>(ptr);
  }
  RimeSwitcherSettings* ptr;
 private:
  RimeLeversApi* api_;
};

bool Contains(const std::vector<std::string>& values, const std::string& value) {
  return std::find(values.begin(), values.end(), value) != values.end();
}

std::vector<SchemaChoice> CompiledSchemas() {
  std::vector<SchemaChoice> schemas;
  RimeSchemaList list = {};
  if (Rime()->get_schema_list(&list)) {
    for (size_t i = 0; i < list.size; ++i) {
      const auto& item = list.list[i];
      if (item.schema_id && *item.schema_id)
        schemas.push_back({item.schema_id, u8tow(item.name ? item.name : item.schema_id)});
    }
  }
  Rime()->free_schema_list(&list);
  return schemas;
}

bool WorkspaceReady() {
  std::error_code ec;
  const auto build = WeaselUserDataPath() / L"build";
  if (!fs::is_regular_file(build / L"default.yaml", ec) ||
      !fs::is_regular_file(build / L"weasel.yaml", ec))
    return false;
  const auto schemas = CompiledSchemas();
  if (schemas.empty())
    return false;
  for (const auto& schema : schemas) {
    if (!fs::is_regular_file(build / (u8tow(schema.id) + L".schema.yaml"), ec))
      return false;
    RimeConfig config = {};
    if (!Rime()->schema_open(schema.id.c_str(), &config))
      return false;
    char id[512] = {};
    const bool valid = Rime()->config_get_string(&config, "schema/schema_id",
                                                id, sizeof(id)) &&
                       schema.id == id;
    Rime()->config_close(&config);
    if (!valid)
      return false;
  }
  return true;
}

bool SaveSchemaSelection(const std::vector<std::string>& selection) {
  if (selection.empty())
    return false;
  auto* api = Levers();
  if (!api)
    return false;
  SwitcherOwner settings(api);
  if (!settings.ptr || !api->load_settings(settings.Custom()))
    return false;
  std::vector<const char*> ids;
  for (const auto& id : selection)
    ids.push_back(id.c_str());
  return api->select_schemas(settings.ptr, ids.data(), static_cast<int>(ids.size())) &&
         api->save_settings(settings.Custom());
}

std::wstring PickPath(HWND owner, bool folder, bool save = false,
                      const std::wstring& name = L"") {
  CComPtr<IFileDialog> dialog;
  HRESULT hr = save
      ? dialog.CoCreateInstance(CLSID_FileSaveDialog)
      : dialog.CoCreateInstance(CLSID_FileOpenDialog);
  if (FAILED(hr))
    return {};
  DWORD flags = 0;
  dialog->GetOptions(&flags);
  flags |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
  if (folder)
    flags |= FOS_PICKFOLDERS;
  else if (!save)
    flags |= FOS_FILEMUSTEXIST;
  dialog->SetOptions(flags);
  if (folder) {
    dialog->SetTitle(L"选择包含输入方案及配套资源的文件夹");
  } else {
    const COMDLG_FILTERSPEC filters[] = {{L"文本文件", L"*.txt"}, {L"所有文件", L"*.*"}};
    dialog->SetFileTypes(_countof(filters), filters);
    dialog->SetDefaultExtension(L"txt");
    if (!name.empty())
      dialog->SetFileName(name.c_str());
  }
  if (FAILED(dialog->Show(owner)))
    return {};
  CComPtr<IShellItem> result;
  if (FAILED(dialog->GetResult(&result)))
    return {};
  PWSTR path = nullptr;
  if (FAILED(result->GetDisplayName(SIGDN_FILESYSPATH, &path)))
    return {};
  std::wstring selected(path);
  CoTaskMemFree(path);
  return selected;
}

bool IsReparse(const fs::path& path) {
  DWORD attributes = GetFileAttributesW(path.c_str());
  return attributes != INVALID_FILE_ATTRIBUTES &&
         (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
}

// The same EVO model asset and header contract used by Android's WanxiangPackages
// and WanxiangPayload.evoModel. Never accept the legacy .gram file.
constexpr wchar_t kEvoModelName[] = L"wanxiang-lts-zh-hans.dlm";
constexpr char kEvoModelMagic[] = "Rime::EvoGrammar/2";
constexpr std::uint64_t kMaxModelBytes = 2ULL * 1024 * 1024 * 1024;

struct HttpHandle {
  HINTERNET handle = nullptr;
  explicit HttpHandle(HINTERNET value) : handle(value) {}
  ~HttpHandle() { if (handle) WinHttpCloseHandle(handle); }
  HttpHandle(const HttpHandle&) = delete;
  HttpHandle& operator=(const HttpHandle&) = delete;
  explicit operator bool() const { return handle != nullptr; }
};

class ModelStage {
 public:
  explicit ModelStage(const fs::path& directory) {
    wchar_t name[MAX_PATH] = {};
    if (GetTempFileNameW(directory.c_str(), L"wxd", 0, name))
      path = name;
  }
  ~ModelStage() {
    if (!path.empty()) {
      std::error_code ec;
      fs::remove(path, ec);
    }
  }
  ModelStage(const ModelStage&) = delete;
  ModelStage& operator=(const ModelStage&) = delete;
  fs::path path;
};

bool DownloadEvoModel(const fs::path& output) {
  HttpHandle session(WinHttpOpen(L"WanxiangIME/Windows", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  if (!session || !WinHttpSetTimeouts(session.handle, 15000, 15000, 30000, 60000))
    return false;
  HttpHandle connection(WinHttpConnect(session.handle, L"github.com",
                                       INTERNET_DEFAULT_HTTPS_PORT, 0));
  if (!connection) return false;
  HttpHandle request(WinHttpOpenRequest(connection.handle, L"GET",
      L"/amzxyz/rime-wanxiang-data/releases/download/LTS/wanxiang-lts-zh-hans.dlm",
      nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
  if (!request) return false;
  DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
  if (!WinHttpSetOption(request.handle, WINHTTP_OPTION_REDIRECT_POLICY,
                        &redirect_policy, sizeof(redirect_policy)) ||
      !WinHttpSendRequest(request.handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                          WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(request.handle, nullptr))
    return false;
  DWORD status = 0, length = sizeof(status);
  if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                           WINHTTP_HEADER_NAME_BY_INDEX, &status, &length, WINHTTP_NO_HEADER_INDEX) ||
      status != 200)
    return false;
  DWORD expected = 0;
  length = sizeof(expected);
  // Release downloads must advertise a complete asset size. A truncated or
  // over-limit response is never allowed to reach the input service.
  if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                           WINHTTP_HEADER_NAME_BY_INDEX, &expected, &length, WINHTTP_NO_HEADER_INDEX) ||
      expected < 88 || expected > kMaxModelBytes)
    return false;
  std::error_code ec;
  const auto space = fs::space(output.parent_path(), ec);
  if (ec || space.available < static_cast<std::uint64_t>(expected) + 32ULL * 1024 * 1024)
    return false;
  std::ofstream stream(output, std::ios::binary | std::ios::trunc);
  if (!stream) return false;
  std::array<char, 64 * 1024> buffer{};
  std::uint64_t written = 0;
  for (;;) {
    DWORD received = 0;
    if (!WinHttpReadData(request.handle, buffer.data(),
                         static_cast<DWORD>(buffer.size()), &received))
      return false;
    if (!received) break;
    written += received;
    if (written > expected) return false;
    stream.write(buffer.data(), received);
    if (!stream) return false;
  }
  stream.close();
  if (!stream || written != expected || fs::file_size(output, ec) != expected || ec)
    return false;
  std::ifstream file(output, std::ios::binary);
  char magic[sizeof(kEvoModelMagic)] = {};
  return static_cast<bool>(file.read(magic, sizeof(magic))) &&
         std::memcmp(magic, kEvoModelMagic, sizeof(magic)) == 0;
}

bool IsWithin(const fs::path& parent, const fs::path& child) {
  auto a = parent.begin(), b = child.begin();
  for (; a != parent.end(); ++a, ++b) {
    if (b == child.end() || _wcsicmp(a->c_str(), b->c_str()))
      return false;
  }
  return true;
}

// Import source resources only. Never replace user data or follow junctions.
bool ImportSchemeFolder(const fs::path& source_dir, const fs::path& user_dir) {
  const auto source = fs::canonical(source_dir);
  const auto target = fs::weakly_canonical(user_dir);
  if (source == target)
    return true;
  if (IsWithin(source, target) || IsWithin(target, source))
    return false;
  bool has_schema = false;
  for (const auto& file : fs::directory_iterator(source)) {
    auto name = file.path().filename().wstring();
    if (file.is_regular_file() && !IsReparse(file.path()) &&
        name.size() >= 12 && name.substr(name.size() - 12) == L".schema.yaml")
      has_schema = true;
  }
  if (!has_schema)
    return false;

  const std::set<std::wstring> extensions = {
      L".yaml", L".txt", L".lua", L".json", L".bin", L".dlm", L".gram",
      L".ico", L".png", L".jpg", L".jpeg", L".svg"};
  std::vector<std::pair<fs::path, fs::path>> files;
  for (fs::recursive_directory_iterator it(source), end; it != end; ++it) {
    const auto path = it->path();
    auto name = path.filename().wstring();
    std::transform(name.begin(), name.end(), name.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    if (it->is_directory()) {
      if (IsReparse(path) || name == L".git" || name == L"build" ||
          name == L"sync" || (name.size() >= 7 && name.substr(name.size() - 7) == L".userdb"))
        it.disable_recursion_pending();
      continue;
    }
    if (!it->is_regular_file() || IsReparse(path) ||
        name == L"user.yaml" || name == L"installation.yaml")
      continue;
    auto extension = path.extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    if (!extensions.count(extension))
      continue;
    auto relative = path.lexically_relative(source);
    auto destination = target;
    for (const auto& part : relative) {
      destination /= part;
      if (IsReparse(destination))
        return false;
    }
    if (fs::exists(destination)) {
      // Existing resources are deliberately retained, including user patches.
      if (!fs::is_regular_file(destination))
        return false;
      continue;
    }
    files.emplace_back(path, destination);
  }
  for (const auto& file : files) {
    fs::create_directories(file.second.parent_path());
    fs::copy_file(file.first, file.second, fs::copy_options::skip_existing);
  }
  return true;
}

COLORREF Blend(int abgr, COLORREF background) {
  const auto c = static_cast<unsigned int>(abgr);
  const unsigned a = c >> 24;
  return RGB((GetRValue(c) * a + GetRValue(background) * (255 - a)) / 255,
             (GetGValue(c) * a + GetGValue(background) * (255 - a)) / 255,
             (GetBValue(c) * a + GetBValue(background) * (255 - a)) / 255);
}

void Fill(HDC dc, const RECT& rect, COLORREF color) {
  HBRUSH brush = CreateSolidBrush(color);
  FillRect(dc, &rect, brush);
  DeleteObject(brush);
}

void Rounded(HDC dc, RECT rect, COLORREF fill, COLORREF border, int radius) {
  HBRUSH brush = CreateSolidBrush(fill);
  HPEN pen = CreatePen(PS_SOLID, 1, border);
  auto old_brush = SelectObject(dc, brush);
  auto old_pen = SelectObject(dc, pen);
  RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
  SelectObject(dc, old_pen);
  SelectObject(dc, old_brush);
  DeleteObject(brush);
  DeleteObject(pen);
}

void Text(HDC dc, RECT rect, const std::wstring& text, HFONT font,
          COLORREF color, UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS) {
  auto old = SelectObject(dc, font);
  SetTextColor(dc, color);
  SetBkMode(dc, TRANSPARENT);
  DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rect, flags | DT_NOPREFIX);
  SelectObject(dc, old);
}

struct ChildLayout {
  HWND window;
  int x, y, w, h;
};

struct ButtonInfo {
  ButtonKind kind;
  Page page = Page::Theme;
  size_t theme = 0;
};

class SettingsCenter {
 public:
  SettingsCenter(Configurator& configurator, bool installing, bool dictionary_page,
                 bool deploy_now)
      : configurator_(configurator), installing_(installing),
        dictionary_page_(dictionary_page), dark_theme_(IsUserDarkMode() != FALSE),
        deploy_now_(deploy_now) {}
  ~SettingsCenter() {
    if (worker_.joinable())
      worker_.join();
    if (font_) DeleteObject(font_);
    if (small_) DeleteObject(small_);
    if (title_) DeleteObject(title_);
    if (white_) DeleteObject(white_);
  }

  int Run() {
    if (!Levers())
      return 1;
    ready_ = WorkspaceReady();
    wizard_ = !ready_;
    upgrade_ = ready_ && (installing_ || WanxiangDeploymentPending());
    LoadSchemas();
    if (ready_) {
      LoadThemes();
      RefreshRuntime();
    }
    page_ = !ready_ ? Page::Prepare : dictionary_page_ ? Page::Dictionaries : Page::Theme;
    if (page_ == Page::Dictionaries)
      LoadDictionaries();
    status_ = ready_ ? L"部署完成" : L"请选择输入方案";
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);

    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW window = {};
    window.lpfnWndProc = WindowProc;
    window.hInstance = instance;
    window.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(131));
    window.lpszClassName = kWindowClass;
    RegisterClassW(&window);
    WNDCLASSW child = {};
    child.lpfnWndProc = PageProc;
    child.hInstance = instance;
    child.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    child.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    child.lpszClassName = kPageClass;
    RegisterClassW(&child);

    HDC screen = GetDC(nullptr);
    dpi_ = screen ? GetDeviceCaps(screen, LOGPIXELSX) : 96;
    if (screen) ReleaseDC(nullptr, screen);
    RECT work = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int width = (std::min)(Px(936), static_cast<int>(work.right - work.left));
    const int height = (std::min)(Px(680), static_cast<int>(work.bottom - work.top));
    hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, kWindowClass, L"万象拼音 · 设置",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        work.left + (work.right - work.left - width) / 2,
        work.top + (work.bottom - work.top - height) / 2,
        width, height, nullptr, nullptr, instance, this);
    if (!hwnd_)
      return 1;
    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    if (upgrade_ || (deploy_now_ && ready_))
      PostMessageW(hwnd_, kStartUpgrade, 0, 0);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
      if (!IsDialogMessageW(hwnd_, &message)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
      }
    }
    return result_;
  }

 private:
  static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    auto* self = reinterpret_cast<SettingsCenter*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
      self = static_cast<SettingsCenter*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
      self->hwnd_ = hwnd;
    }
    return self ? self->Handle(message, w, l) : DefWindowProcW(hwnd, message, w, l);
  }

  static LRESULT CALLBACK PageProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    auto* self = reinterpret_cast<SettingsCenter*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
      self = static_cast<SettingsCenter*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) {
      switch (message) {
        case WM_COMMAND:
        case WM_DRAWITEM:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_VSCROLL:
        case WM_MOUSEWHEEL:
          return SendMessageW(self->hwnd_, message, w, l);
      }
    }
    return DefWindowProcW(hwnd, message, w, l);
  }

  int Px(int logical) const { return MulDiv(logical, dpi_, 96); }
  int Logical(int pixels) const { return MulDiv(pixels, 96, dpi_); }
  static constexpr int kNav = 166, kHeader = 58, kFooter = 66, kMargin = 24;
  const std::array<Page, 6> nav_pages_ = {
      Page::Theme, Page::Schemas, Page::Dictionaries, Page::WanxiangUpdate, Page::Data, Page::About};
  const std::array<const wchar_t*, 6> nav_titles_ = {
      L"主题", L"输入方案", L"词库管理", L"万象更新", L"数据管理", L"关于"};

  void Fonts() {
    if (font_) DeleteObject(font_);
    if (small_) DeleteObject(small_);
    if (title_) DeleteObject(title_);
    auto create = [&](int size, int weight) {
      return CreateFontW(-Px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE,
          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
          CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
    };
    font_ = create(15, FW_NORMAL);
    small_ = create(13, FW_NORMAL);
    title_ = create(23, FW_SEMIBOLD);
    for (HWND child : nav_)
      if (child) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    for (HWND child : {sync_, deploy_, primary_})
      if (child) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
  }

  HWND Control(HWND parent, const wchar_t* cls, const std::wstring& text,
               DWORD style, DWORD ex = 0, HFONT font = nullptr) {
    HWND child = CreateWindowExW(ex, cls, text.c_str(), WS_CHILD | WS_VISIBLE | style,
        0, 0, 1, 1, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(++next_id_)),
        GetModuleHandleW(nullptr), nullptr);
    if (child)
      SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font ? font : font_), FALSE);
    return child;
  }
  HWND Button(HWND parent, const std::wstring& text, ButtonKind kind,
              std::function<void()> action, Page page = Page::Theme, size_t theme = 0) {
    HWND child = Control(parent, L"BUTTON", text, WS_TABSTOP | BS_OWNERDRAW);
    buttons_[child] = {kind, page, theme};
    actions_[child] = [action = std::move(action)](WORD code, HWND) {
      if (code == BN_CLICKED) action();
    };
    return child;
  }
  void Place(HWND child, int x, int y, int w, int h) {
    SetWindowPos(child, nullptr, Px(x), Px(y), Px((std::max)(1, w)), Px(h),
                 SWP_NOZORDER | SWP_NOACTIVATE);
  }
  void Add(HWND child, int x, int y, int w, int h) {
    if (child) children_.push_back({child, x, y, w, h});
  }
  void Label(const std::wstring& text, int x, int y, int width, int height,
             bool title = false, bool use_small_font = false) {
    Add(Control(page_hwnd_, L"STATIC", text, SS_LEFT | SS_NOPREFIX,
                0, title ? title_ : use_small_font ? small_ : font_), x, y, width, height);
  }
  HWND PageButton(const std::wstring& text, int x, int y, int w, int h,
                  std::function<void()> action, ButtonKind kind = ButtonKind::Normal) {
    HWND child = Button(page_hwnd_, text, kind, std::move(action));
    Add(child, x, y, w, h);
    return child;
  }
  void Checkbox(const std::wstring& title, int x, int y, int w, bool selected,
                bool enabled, std::function<void(bool)> change) {
    HWND child = Control(page_hwnd_, L"BUTTON", title,
                         WS_TABSTOP | BS_AUTOCHECKBOX);
    SendMessageW(child, BM_SETCHECK, selected ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(child, enabled);
    actions_[child] = [change = std::move(change)](WORD code, HWND ctl) {
      if (code == BN_CLICKED)
        change(SendMessageW(ctl, BM_GETCHECK, 0, 0) == BST_CHECKED);
    };
    Add(child, x, y, w, 30);
  }
  void Combo(const std::vector<std::wstring>& options, int selected,
             int x, int y, int w, bool enabled, std::function<void(int)> change) {
    HWND child = Control(page_hwnd_, L"COMBOBOX", L"",
        WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_HASSTRINGS);
    for (const auto& option : options)
      SendMessageW(child, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(option.c_str()));
    SendMessageW(child, CB_SETCURSEL, selected, 0);
    EnableWindow(child, enabled);
    actions_[child] = [change = std::move(change)](WORD code, HWND ctl) {
      if (code == CBN_SELCHANGE)
        change(static_cast<int>(SendMessageW(ctl, CB_GETCURSEL, 0, 0)));
    };
    Add(child, x, y, w, 240);  // Native combo height includes the popup.
  }

  void CreateControls() {
    white_ = CreateSolidBrush(kWhite);
    Fonts();
    page_hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, kPageClass, L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN,
        0, 0, 1, 1, hwnd_, nullptr, GetModuleHandleW(nullptr), this);
    for (size_t i = 0; i < nav_.size(); ++i) {
      Page target = nav_pages_[i];
      nav_[i] = Button(hwnd_, nav_titles_[i], ButtonKind::Navigation,
                       [this, target] { Navigate(target); }, target);
    }
    sync_ = Button(hwnd_, L"同步", ButtonKind::Normal, [this] { Sync(); });
    deploy_ = Button(hwnd_, L"部署", ButtonKind::Primary, [this] {
      if (page_ == Page::Schemas)
        SaveRuntime([this] { StartDeploy(Page::Schemas, SchemaDirty()); });
      else if (DiscardChanges())
        StartDeploy(page_, false);
    });
    primary_ = Button(hwnd_, L"应用", ButtonKind::Primary, [this] { Primary(); });
    Layout();
  }

  void Layout() {
    if (!page_hwnd_) return;
    RECT area;
    GetClientRect(hwnd_, &area);
    const int w = Logical(area.right), h = Logical(area.bottom);
    for (size_t i = 0; i < nav_.size(); ++i)
      Place(nav_[i], 12, kHeader + 18 + static_cast<int>(i) * 48, kNav - 24, 40);
    Place(page_hwnd_, kNav, kHeader, w - kNav, (std::max)(1, h - kHeader - kFooter));
    Place(primary_, w - 126, h - 49, 108, 34);
    Place(deploy_, w - 216, h - 49, 82, 34);
    Place(sync_, w - 306, h - 49, 82, 34);
    // Never re-enter core reads on the UI thread during an asynchronous write.
    if (busy_ && page_ != Page::Deploy) {
      ScrollTo(scroll_);
      UpdateChrome();
    } else {
      BuildPage();
    }
    InvalidateRect(hwnd_, nullptr, TRUE);
  }

  void ClearPage() {
    for (const auto& child : children_) {
      actions_.erase(child.window);
      buttons_.erase(child.window);
      DestroyWindow(child.window);
    }
    children_.clear();
    progress_ = nullptr;
    stage_label_ = nullptr;
  }

  void ScrollTo(int position) {
    RECT r;
    GetClientRect(page_hwnd_, &r);
    int view = Logical(r.bottom);
    scroll_ = (std::max)(0, (std::min)(position, (std::max)(0, content_height_ - view)));
    SCROLLINFO si = {sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS};
    si.nMin = 0;
    si.nMax = (std::max)(0, content_height_ - 1);
    si.nPage = static_cast<UINT>((std::max)(1, view));
    si.nPos = scroll_;
    SetScrollInfo(page_hwnd_, SB_VERT, &si, TRUE);
    for (const auto& child : children_)
      Place(child.window, child.x, child.y - scroll_, child.w, child.h);
    InvalidateRect(page_hwnd_, nullptr, TRUE);
  }

  void BuildPage() {
    if (!page_hwnd_) return;
    const int old_scroll = scroll_;
    ClearPage();
    RECT rect;
    GetClientRect(page_hwnd_, &rect);
    int width = (std::max)(300, Logical(rect.right) - 2 * kMargin - 8);
    int y = 24;
    switch (page_) {
      case Page::Prepare:
      case Page::Schemas: BuildSchemas(width, y); break;
      case Page::Deploy: BuildDeploy(width, y); break;
      case Page::Theme: BuildThemes(width, y); break;
      case Page::Dictionaries: BuildDictionaries(width, y); break;
      case Page::WanxiangUpdate: BuildWanxiangUpdate(width, y); break;
      case Page::Data: BuildData(width, y); break;
      case Page::About: BuildAbout(width, y); break;
    }
    content_height_ = y + 24;
    ScrollTo(old_scroll);
    EnableWindow(page_hwnd_, !busy_ || page_ == Page::Deploy);
    UpdateChrome();
  }

  void Heading(const std::wstring& heading, const std::wstring& subtitle, int width, int& y) {
    Label(heading, kMargin, y, width, 32, true);
    y += 38;
    if (!subtitle.empty()) {
      Label(subtitle, kMargin, y, width, 36, false, true);
      y += 44;
    }
  }

  void UpdateChrome() {
    static constexpr std::array<Page, 4> steps = {
        Page::Prepare, Page::Deploy, Page::Theme, Page::Schemas};
    static constexpr std::array<const wchar_t*, 4> step_names = {
        L"1  准备方案", L"2  部署", L"3  主题", L"4  输入方案"};
    for (size_t i = 0; i < nav_.size(); ++i) {
      const bool show = !wizard_ || i < steps.size();
      if (show) {
        SetWindowTextW(nav_[i], wizard_ ? step_names[i] : nav_titles_[i]);
        buttons_[nav_[i]].page = wizard_ ? steps[i] : nav_pages_[i];
      }
      ShowWindow(nav_[i], show ? SW_SHOW : SW_HIDE);
      EnableWindow(nav_[i], !busy_ && ready_ && !wizard_);
      InvalidateRect(nav_[i], nullptr, TRUE);
    }
    const bool normal = ready_ && !wizard_ && page_ != Page::Deploy;
    ShowWindow(sync_, normal ? SW_SHOW : SW_HIDE);
    ShowWindow(deploy_, normal ? SW_SHOW : SW_HIDE);
    EnableWindow(sync_, normal && !busy_);
    EnableWindow(deploy_, normal && !busy_ &&
                             (page_ != Page::Schemas || !selected_.empty()));
    std::wstring primary = L"应用";
    bool enabled = !busy_;
    if (page_ == Page::Prepare) {
      primary = L"开始部署";
      enabled = enabled && !selected_.empty();
    } else if (page_ == Page::Deploy) {
      primary = busy_ ? L"部署中…" : L"重试部署";
    } else if (wizard_) {
      primary = page_ == Page::Schemas ? (SchemaDirty() ? L"部署" : L"完成") : L"下一步";
      if (page_ == Page::Schemas) enabled = enabled && !selected_.empty();
    } else {
      enabled = enabled && CurrentDirty() &&
                (page_ != Page::Schemas || !selected_.empty());
    }
    SetWindowTextW(primary_, primary.c_str());
    const bool show_primary = wizard_ || page_ == Page::Prepare ||
                              page_ == Page::Deploy || CurrentDirty();
    ShowWindow(primary_, show_primary ? SW_SHOW : SW_HIDE);
    EnableWindow(primary_, enabled);
    if (normal) {
      RECT area;
      GetClientRect(hwnd_, &area);
      int w = Logical(area.right), h = Logical(area.bottom);
      Place(deploy_, w - (show_primary ? 216 : 100), h - 49, 82, 34);
      Place(sync_, w - (show_primary ? 306 : 190), h - 49, 82, 34);
      buttons_[deploy_].kind = show_primary ? ButtonKind::Normal : ButtonKind::Primary;
      InvalidateRect(deploy_, nullptr, TRUE);
    }
    InvalidateRect(primary_, nullptr, TRUE);
    InvalidateRect(hwnd_, nullptr, TRUE);
  }

  void ChangePage(Page page) {
    page_ = page;
    scroll_ = 0;
    if (page == Page::Dictionaries)
      LoadDictionaries();
    BuildPage();
  }

  void Navigate(Page page) {
    if (busy_ || !ready_ || wizard_ || page == page_)
      return;
    if (DiscardChanges())
      ChangePage(page);
  }

  bool ThemeDirty() const { return themes_selected_ != themes_original_; }
  bool SchemaDirty() const { return selected_ != original_selection_; }
  bool RuntimeDirty() const {
    for (const auto& schema : runtime_)
      for (const auto& group : schema.second.groups)
        if (group.Dirty()) return true;
    return false;
  }
  bool CurrentDirty() const {
    if (page_ == Page::Theme) return ThemeDirty();
    if (page_ == Page::Schemas) return SchemaDirty() || RuntimeDirty();
    if (page_ == Page::Prepare) return SchemaDirty();
    return false;
  }
  bool DiscardChanges() {
    if (!CurrentDirty())
      return true;
    if (MessageBoxW(hwnd_, L"此页有未应用的设置，是否放弃这些修改？",
                    L"万象拼音", MB_YESNO | MB_ICONQUESTION) != IDYES)
      return false;
    if (page_ == Page::Theme) themes_selected_ = themes_original_;
    if (page_ == Page::Schemas || page_ == Page::Prepare) selected_ = original_selection_;
    if (page_ == Page::Schemas)
      for (auto& schema : runtime_)
        for (auto& group : schema.second.groups)
          for (auto& value : group.values) value.selected = value.original;
    return true;
  }

  void LoadSchemas() {
    schemas_.clear();
    selected_.clear();
    auto* api = Levers();
    if (!api) return;
    SwitcherOwner settings(api);
    if (!settings.ptr) return;
    // The source list is available even before the first compilation.
    api->load_settings(settings.Custom());
    RimeSchemaList available = {}, selected = {};
    api->get_available_schema_list(settings.ptr, &available);
    api->get_selected_schema_list(settings.ptr, &selected);
    for (size_t i = 0; i < available.size; ++i) {
      const auto& item = available.list[i];
      if (item.schema_id && item.name)
        schemas_.push_back({item.schema_id, u8tow(item.name)});
    }
    for (size_t i = 0; i < selected.size; ++i) {
      const auto& item = selected.list[i];
      if (item.schema_id && std::any_of(schemas_.begin(), schemas_.end(),
          [&](const auto& schema) { return schema.id == item.schema_id; }))
        selected_.emplace_back(item.schema_id);
    }
    api->schema_list_destroy(&available);
    api->schema_list_destroy(&selected);
    original_selection_ = selected_;
    if (selected_.empty() && !ready_) {
      auto builtin = std::find_if(schemas_.begin(), schemas_.end(),
                                  [](const auto& s) { return s.id == "wanxiang"; });
      if (builtin != schemas_.end()) selected_.push_back(builtin->id);
    }
    compiled_ = ready_ ? CompiledSchemas() : std::vector<SchemaChoice>{};
    if (ready_ && selected_.empty()) {
      for (const auto& schema : compiled_)
        selected_.push_back(schema.id);
      original_selection_ = selected_;
    }
    for (auto it = expanded_schemas_.begin(); it != expanded_schemas_.end();) {
      if (std::none_of(compiled_.begin(), compiled_.end(), [&](const auto& schema) {
            return schema.id == *it;
          }))
        it = expanded_schemas_.erase(it);
      else
        ++it;
    }
  }

  void BuildSchemas(int width, int& y) {
    Heading(page_ == Page::Prepare ? L"准备输入方案" : L"输入方案",
        page_ == Page::Prepare
            ? L"使用内置万象，或导入自己的方案。部署成功后即可设置主题与输入方式。"
            : L"勾选启用的方案，展开各方案设置输入类型、辅助码等。仅方案列表变更需要部署。",
        width, y);
    int x = kMargin;
    const bool builtin = std::any_of(schemas_.begin(), schemas_.end(),
                                     [](const auto& s) { return s.id == "wanxiang"; });
    auto default_button = PageButton(L"使用内置万象", x, y, 142, 34, [this] {
      selected_ = {"wanxiang"};
      BuildPage();
    });
    EnableWindow(default_button, builtin);
    PageButton(L"导入方案文件夹", x + 152, y, 148, 34, [this] { Import(); });
    PageButton(L"刷新列表", x + 310, y, 94, 34, [this] {
      auto previous = selected_;
      LoadSchemas();
      selected_.clear();
      for (const auto& id : previous)
        if (std::any_of(schemas_.begin(), schemas_.end(),
            [&](const auto& schema) { return schema.id == id; }))
          selected_.push_back(id);
      BuildPage();
    });
    y += 50;
    if (schemas_.empty()) {
      Label(L"未检测到可用方案，请导入包含 .schema.yaml 的文件夹。",
            x, y, width, 48);
      y += 58;
      return;
    }
    auto ordered = schemas_;
    std::stable_sort(ordered.begin(), ordered.end(), [&](const auto& a, const auto& b) {
      auto ai = std::find(selected_.begin(), selected_.end(), a.id);
      auto bi = std::find(selected_.begin(), selected_.end(), b.id);
      return ai < bi;
    });
    for (const auto& schema : ordered) {
      const bool checked = Contains(selected_, schema.id);
      Checkbox(schema.name, x, y, width - 112, checked, true,
          [this, id = schema.id](bool value) {
            auto found = std::find(selected_.begin(), selected_.end(), id);
            if (value && found == selected_.end()) selected_.push_back(id);
            else if (!value && found != selected_.end()) selected_.erase(found);
            BuildPage();
          });
      if (checked && !selected_.empty() && selected_.front() == schema.id) {
        Label(L"首选方案", x + width - 100, y + 7, 96, 24, false, true);
      } else if (checked) {
        PageButton(L"设为首选", x + width - 102, y, 98, 28, [this, id = schema.id] {
          selected_.erase(std::remove(selected_.begin(), selected_.end(), id), selected_.end());
          selected_.insert(selected_.begin(), id);
          BuildPage();
        });
      }
      const bool deployed = std::any_of(compiled_.begin(), compiled_.end(),
          [&](const auto& item) { return item.id == schema.id; });
      Label(u8tow(schema.id), x + 24, y + 30, width - 32, 22, false, true);
      y += 58;
      if (page_ != Page::Schemas || !checked) continue;
      if (!deployed) {
        Label(L"部署后可设置此方案的运行时选项。", x + 24, y, width - 24, 28, false, true);
        y += 36;
        continue;
      }
      const bool expanded = expanded_schemas_.count(schema.id) != 0;
      PageButton(expanded ? L"收起方案设置" : L"展开方案设置", x + 24, y, 142, 30,
          [this, id = schema.id] {
            if (!expanded_schemas_.erase(id)) expanded_schemas_.insert(id);
            BuildPage();
          });
      y += 40;
      if (expanded) BuildRuntime(schema.id, x + 24, width - 24, y);
    }
  }

  void Import() {
    const auto folder = PickPath(hwnd_, true);
    if (folder.empty()) return;
    std::set<std::string> before;
    for (const auto& s : schemas_) before.insert(s.id);
    auto previous = selected_;
    RunJob(L"正在导入方案资源…", [this, folder] {
      return configurator_.WithMaintenance([&] {
        return ImportSchemeFolder(fs::path(folder), WeaselUserDataPath()) ? 0 : 1;
      });
    }, [this, before, previous](bool ok) {
      LoadSchemas();
      std::vector<std::string> added;
      for (const auto& s : schemas_)
        if (!before.count(s.id)) added.push_back(s.id);
      if (ok && wizard_ && !added.empty())
        selected_ = added.size() == 1 ? added : std::vector<std::string>{};
      else {
        selected_.clear();
        for (const auto& id : previous)
          if (std::any_of(schemas_.begin(), schemas_.end(),
              [&](const auto& s) { return s.id == id; }))
            selected_.push_back(id);
      }
      status_ = ok ? L"导入完成；同名资源未覆盖，请勾选所需方案"
                   : L"导入未完成，请核对源文件夹与用户目录";
      BuildPage();
    });
  }

  static const wchar_t* StageLabel(DeploymentStage stage) {
    switch (stage) {
      case DeploymentStage::Preparing: return L"正在准备部署环境…";
      case DeploymentStage::Compiling: return L"正在编译方案、词库和资源…";
      case DeploymentStage::Frontend: return L"正在部署前端配置…";
      case DeploymentStage::Resuming: return L"正在恢复输入服务…";
    }
    return L"正在部署…";
  }

  void BuildDeploy(int width, int& y) {
    Heading(busy_ ? L"正在准备输入环境" : L"部署未完成",
            busy_ ? L"部署成功后，自动进入下一阶段。"
                  : L"请检查日志或返回方案选择，修正问题后重试。", width, y);
    y += 48;
    stage_label_ = Control(page_hwnd_, L"STATIC",
        busy_ ? StageLabel(stage_) : L"未能成功完成方案与前端配置部署。",
        SS_CENTER | SS_NOPREFIX, 0, font_);
    Add(stage_label_, kMargin, y, width, 30);
    y += 40;
    if (busy_) {
      progress_ = Control(page_hwnd_, PROGRESS_CLASSW, L"", PBS_MARQUEE);
      Add(progress_, kMargin + 12, y, width - 24, 10);
      SendMessageW(progress_, PBM_SETMARQUEE, TRUE, 32);
      y += 48;
      Label(L"请勿关闭设置窗口，正在等待真实部署结果。", kMargin, y, width, 36, false, true);
      y += 46;
    } else {
      RimeDeploymentResult result = {};
      if (RIME_API_AVAILABLE(Rime(), get_deployment_result) &&
          RIME_API_AVAILABLE(Rime(), free_deployment_result) &&
          Rime()->get_deployment_result(&result)) {
        for (size_t i = 0; i < result.failed_schemas.size; ++i) {
          Label(L"未成功部署：" + u8tow(result.failed_schemas.list[i]),
                kMargin, y, width, 28);
          y += 32;
        }
        Rime()->free_deployment_result(&result);
      }
      PageButton(L"返回方案选择", kMargin, y, 138, 34, [this] {
        upgrade_ = false;
        ChangePage(ready_ ? Page::Schemas : Page::Prepare);
      });
      PageButton(L"查看日志", kMargin + 148, y, 100, 34, [] {
        ShellExecuteW(nullptr, L"open", WeaselLogPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      });
      y += 50;
    }
  }

  void StartDeploy(Page target, bool save_selection) {
    if (busy_ || (save_selection && selected_.empty()))
      return;
    deploy_target_ = target;
    deploy_save_selection_ = save_selection;
    const auto selection = selected_;
    const HWND hwnd = hwnd_;
    stage_ = DeploymentStage::Preparing;
    page_ = Page::Deploy;
    scroll_ = 0;
    RunJob(L"正在部署…", [this, hwnd, selection, save_selection] {
      return configurator_.UpdateWorkspace(false,
          [hwnd](DeploymentStage stage) {
            PostMessageW(hwnd, kDeployStage, static_cast<WPARAM>(stage), 0);
          }, [selection, save_selection] {
            return !save_selection || SaveSchemaSelection(selection);
          });
    }, [this, target](bool ok) {
      ready_ = ok && WorkspaceReady();
      if (!ready_) {
        wizard_ = true;
        status_ = L"部署失败，请修正后重试";
        BuildPage();
        return;
      }
      // Refresh compiled declarations only after successful deployment.
      LoadSchemas();
      RefreshRuntime();
      LoadThemes();
      status_ = L"部署完成";
      upgrade_ = false;
      ChangePage(target);
    });
    BuildPage();
  }

  void LoadThemes() {
    themes_.clear();
    themes_selected_ = {};
    themes_original_ = {};
    auto* api = Levers();
    if (!api) return;
    UIStyleSettings settings;
    if (!api->load_settings(settings.settings())) return;
    settings.InitFontSettings();
    themes_selected_[0] = settings.GetActiveColorScheme();
    themes_selected_[1] = settings.GetDarkColorScheme();
    if (themes_selected_[1].empty())
      themes_selected_[1] = themes_selected_[0];
    themes_original_ = themes_selected_;
    std::vector<ColorSchemeInfo> presets;
    if (!settings.GetPresetColorSchemes(&presets)) return;
    for (auto& info : presets) {
      weasel::UIStyle style;
      settings.SelectColorScheme(info.color_scheme_id);
      if (settings.LoadPreviewStyle(&style))
        themes_.push_back({std::move(info), std::move(style)});
    }
  }
  size_t SelectedTheme() const {
    const auto& selected = themes_selected_[dark_theme_ ? 1 : 0];
    for (size_t i = 0; i < themes_.size(); ++i)
      if (themes_[i].info.color_scheme_id == selected) return i;
    return themes_.size();
  }

  void BuildThemes(int width, int& y) {
    Heading(L"主题", L"直接选择配色，预览候选窗口。需要更细的调整时进入编辑模式。", width, y);
    auto light = PageButton(dark_theme_ ? L"浅色主题" : L"✓ 浅色主题",
        kMargin, y, 116, 34, [this] { dark_theme_ = false; BuildPage(); },
        dark_theme_ ? ButtonKind::Normal : ButtonKind::Primary);
    auto dark = PageButton(dark_theme_ ? L"✓ 深色主题" : L"深色主题",
        kMargin + 126, y, 116, 34, [this] { dark_theme_ = true; BuildPage(); },
        dark_theme_ ? ButtonKind::Primary : ButtonKind::Normal);
    (void)light; (void)dark;
    PageButton(L"编辑主题…", kMargin + width - 118, y, 118, 34,
               [this] { SaveThemes([this] { OpenThemeEditor(); }); });
    y += 48;
    if (themes_.empty()) {
      Label(L"当前前端配置没有预设主题。可以在编辑模式中调整样式。", kMargin, y, width, 42);
      y += 50;
      return;
    }
    Label(L"候选窗口预览", kMargin, y, width, 24, false, true);
    y += 28;
    size_t active = SelectedTheme();
    if (active < themes_.size()) {
      HWND preview = Button(page_hwnd_, L"", ButtonKind::Preview, [] {}, Page::Theme, active);
      SetWindowLongPtrW(preview, GWL_STYLE, GetWindowLongPtrW(preview, GWL_STYLE) & ~WS_TABSTOP);
      Add(preview, kMargin, y, width, 104);
      y += 118;
    }
    const int cols = width >= 570 ? 3 : 2;
    const int card_width = (width - (cols - 1) * 12) / cols;
    for (size_t i = 0; i < themes_.size(); ++i) {
      auto choose = [this, i] {
        themes_selected_[dark_theme_ ? 1 : 0] = themes_[i].info.color_scheme_id;
        BuildPage();
      };
      HWND card = Button(page_hwnd_, u8tow(themes_[i].info.name),
                         ButtonKind::ThemeCard, choose, Page::Theme, i);
      Add(card, kMargin + static_cast<int>(i % cols) * (card_width + 12),
          y + static_cast<int>(i / cols) * 106, card_width, 94);
    }
    y += static_cast<int>((themes_.size() + cols - 1) / cols) * 106;
  }

  void SaveThemes(std::function<void()> then) {
    if (!ThemeDirty()) {
      then();
      return;
    }
    const auto selected = themes_selected_;
    const auto original = themes_original_;
    RunJob(L"正在应用主题…", [this, selected, original] {
      return configurator_.WithMaintenance([&] {
        auto* api = Levers();
        if (!api) return 1;
        UIStyleSettings settings;
        if (!api->load_settings(settings.settings())) return 1;
        for (size_t i = 0; i < 2; ++i) {
          if (selected[i] == original[i]) continue;
          if (!api->customize_string(settings.settings(),
                  i ? "style/color_scheme_dark" : "style/color_scheme",
                  selected[i].c_str())) return 1;
        }
        if (!api->save_settings(settings.settings())) return 1;
        return Rime()->deploy_config_file("weasel.yaml", "config_version") ? 0 : 1;
      });
    }, [this, then = std::move(then)](bool ok) {
      if (ok) {
        LoadThemes();
        status_ = L"主题已应用";
        BuildPage();
        then();
      } else {
        status_ = L"主题应用失败，请查看日志后重试";
        BuildPage();
      }
    });
  }

  void OpenThemeEditor() {
    auto* api = Levers();
    if (!api) return;
    auto settings = std::make_shared<UIStyleSettings>();
    if (!api->load_settings(settings->settings())) {
      status_ = L"读取主题配置失败";
      UpdateChrome();
      return;
    }
    settings->InitFontSettings();
    UIStyleSettingsDialog editor(settings.get(), dark_theme_);
    if (editor.DoModal(hwnd_) != IDOK || !api->settings_is_modified(settings->settings()))
      return;
    RunJob(L"正在保存主题编辑…", [this, settings] {
      return configurator_.WithMaintenance([&] {
        auto* api = Levers();
        return api && api->save_settings(settings->settings()) &&
               Rime()->deploy_config_file("weasel.yaml", "config_version") ? 0 : 1;
      });
    }, [this](bool ok) {
      if (ok) LoadThemes();
      status_ = ok ? L"主题已更新" : L"主题保存失败";
      BuildPage();
    });
  }

  RuntimePage& Runtime(const std::string& schema) {
    auto found = runtime_.find(schema);
    if (found != runtime_.end()) return found->second;
    RuntimePage entry;
    auto* api = Rime();
    if (!RIME_API_AVAILABLE(api, get_settings) ||
        !RIME_API_AVAILABLE(api, get_setting_info) ||
        !RIME_API_AVAILABLE(api, get_setting) ||
        !RIME_API_AVAILABLE(api, select_setting) ||
        !RIME_API_AVAILABLE(api, free_string_list) ||
        !RIME_API_AVAILABLE(api, free_setting_values))
      return runtime_.emplace(schema, std::move(entry)).first->second;
    // Pin ConfigData during the entire batch, just as the Android bridge does.
    // EVO's component otherwise keeps only weak references to parsed configs.
    struct ConfigPin {
      RimeApi* api;
      RimeConfig config = {};
      ~ConfigPin() { if (config.ptr) api->config_close(&config); }
    };
    ConfigPin schema_config{api};
    ConfigPin user_config{api};
    if (RIME_API_AVAILABLE(api, schema_open))
      api->schema_open(schema.c_str(), &schema_config.config);
    if (RIME_API_AVAILABLE(api, user_config_open))
      api->user_config_open("user", &user_config.config);
    RimeStringList groups = {};
    if (!api->get_settings(schema.c_str(), &groups))
      return runtime_.emplace(schema, std::move(entry)).first->second;
    entry.loaded = true;
    for (size_t i = 0; i < groups.size; ++i) {
      RuntimeGroup group;
      group.id = groups.list[i];
      char label[2048] = {};
      Bool fixed = False;
      if (!api->get_setting_info(schema.c_str(), group.id.c_str(), label, sizeof(label), &fixed)) {
        entry.loaded = false;
        break;
      }
      group.label = u8tow(*label ? label : group.id.c_str());
      group.fixed = fixed != False;
      RimeSettingValue* values = nullptr;
      size_t count = 0;
      if (!api->get_setting(0, schema.c_str(), group.id.c_str(), &group.mode, &values, &count)) {
        entry.loaded = false;
        break;
      }
      for (size_t j = 0; j < count; ++j) {
        auto& value = values[j];
        group.values.push_back({value.value, u8tow(value.label ? value.label : value.value),
                                value.selected != False, value.selected != False});
      }
      api->free_setting_values(values, count);
      entry.groups.push_back(std::move(group));
    }
    api->free_string_list(&groups);
    if (!entry.loaded) entry.groups.clear();
    // Prefer input method controls at the top; all names/values still come from the engine.
    const auto rank = [](const std::string& id) {
      if (id == "input_types") return 0;
      if (id == "aux_types") return 1;
      if (id == "fuzzy_types") return 2;
      return 3;
    };
    std::stable_sort(entry.groups.begin(), entry.groups.end(), [&](const auto& a, const auto& b) {
      return rank(a.id) < rank(b.id);
    });
    return runtime_.emplace(schema, std::move(entry)).first->second;
  }

  void RefreshRuntime() {
    runtime_.clear();
    for (const auto& schema : compiled_)
      Runtime(schema.id);
  }

  void BuildRuntime(const std::string& schema, int x, int width, int& y) {
    auto& data = Runtime(schema);
    if (!data.loaded) {
      Label(L"无法读取方案运行时设置。请重新部署或重试。", x, y, width, 36);
      y += 42;
      PageButton(L"重试读取", x, y, 110, 34, [this, schema] {
        runtime_.erase(schema);
        BuildPage();
      });
      y += 48;
      return;
    }
    if (data.groups.empty()) {
      Label(L"此方案未声明运行时设置。", x, y, width, 36);
      y += 48;
    }
    for (size_t i = 0; i < data.groups.size(); ++i) {
      auto& group = data.groups[i];
      Label(group.label + (group.fixed ? L"（方案固定）" : L""),
            x, y, width, 26);
      y += 30;
      if (group.mode == kRimeSettingMultiple) {
        const int cols = width >= 480 ? 2 : 1;
        const int cell_width = width / cols;
        for (size_t j = 0; j < group.values.size(); ++j) {
          Checkbox(group.values[j].label, x + static_cast<int>(j % cols) * cell_width,
              y + static_cast<int>(j / cols) * 30, cell_width - 6,
              group.values[j].selected, !group.fixed,
              [this, schema, i, j](bool checked) {
                runtime_.at(schema).groups[i].values[j].selected = checked;
                SaveRuntime([] {});
              });
        }
        y += static_cast<int>((group.values.size() + cols - 1) / cols) * 30 + 12;
      } else if (group.mode == kRimeSettingBoolean) {
        auto on = std::find_if(group.values.begin(), group.values.end(),
                               [](const auto& v) { return v.value == "true"; });
        if (on != group.values.end()) {
          Checkbox(on->label, x, y, width, on->selected, !group.fixed,
              [this, schema, i](bool checked) {
                for (auto& v : runtime_.at(schema).groups[i].values)
                  v.selected = v.value == (checked ? "true" : "false");
                SaveRuntime([] {});
              });
          y += 42;
        }
      } else {
        std::vector<std::wstring> labels;
        int index = -1;
        for (size_t j = 0; j < group.values.size(); ++j) {
          labels.push_back(group.values[j].label);
          if (group.values[j].selected) index = static_cast<int>(j);
        }
        Combo(labels, index, x, y, (std::min)(width, 390), !group.fixed,
              [this, schema, i](int selected) {
                if (selected < 0) return;
                auto& values = runtime_.at(schema).groups[i].values;
                for (size_t j = 0; j < values.size(); ++j)
                  values[j].selected = j == static_cast<size_t>(selected);
                SaveRuntime([] {});
              });
        y += 42;
      }
    }
  }

  void SaveRuntime(std::function<void()> then) {
    if (!RuntimeDirty()) {
      then();
      return;
    }
    struct Change {
      std::string schema, group;
      std::vector<std::string> values;
    };
    std::vector<Change> changes;
    for (const auto& schema : runtime_)
      for (const auto& group : schema.second.groups)
        if (!group.fixed && group.Dirty()) {
          Change change{schema.first, group.id, {}};
          for (const auto& value : group.values)
            if (value.selected) change.values.push_back(value.value);
          changes.push_back(std::move(change));
        }
    RunJob(L"正在应用输入设置…", [this, changes] {
      // The running input service owns user.yaml and the live sessions.
      // Do not restart the service or redeploy merely to change a setting.
      weasel::Client client;
      if (client.Connect()) {
        for (const auto& change : changes)
          if (!client.SelectRuntimeSetting(change.schema, change.group, change.values))
            return 1;
        return 0;
      }
      // A stopped service has no live sessions. Use the same core API
      // under the maintenance guard; never write YAML directly.
      return configurator_.WithMaintenance([&] {
        auto* api = Rime();
        for (const auto& change : changes) {
          std::vector<const char*> values;
          for (const auto& v : change.values) values.push_back(v.c_str());
          if (!api->select_setting(0, change.schema.c_str(), change.group.c_str(),
                                   values.data(), values.size()))
            return 1;
        }
        return 0;
      });
    }, [this, then = std::move(then)](bool ok) {
      // Read back the effective values, including partial success on failure.
      if (ok) {
        for (auto& schema : runtime_)
          for (auto& group : schema.second.groups)
            for (auto& value : group.values) value.original = value.selected;
      } else {
        RefreshRuntime();
      }
      status_ = ok ? L"输入设置已应用" : L"部分输入设置未能保存，请核对后重试";
      BuildPage();
      if (ok) then();
    });
  }

  void LoadDictionaries() {
    dictionaries_.clear();
    auto* api = Levers();
    RimeUserDictIterator iterator = {};
    if (api && api->user_dict_iterator_init(&iterator)) {
      while (const char* name = api->next_user_dict(&iterator))
        dictionaries_.push_back(u8tow(name));
      api->user_dict_iterator_destroy(&iterator);
    }
    if (std::find(dictionaries_.begin(), dictionaries_.end(), dictionary_) == dictionaries_.end())
      dictionary_ = dictionaries_.empty() ? L"" : dictionaries_.front();
  }

  void BuildDictionaries(int width, int& y) {
    Heading(L"词库管理", L"管理用户词典的备份、恢复、导出和导入。", width, y);
    Label(L"用户词管理", kMargin, y, width, 28);
    y += 36;
    if (dictionaries_.empty()) {
      Label(L"暂无用户词典。可以先恢复已有的词典快照。", kMargin, y, width, 38);
      y += 46;
    } else {
      int selected = static_cast<int>(std::find(dictionaries_.begin(),
          dictionaries_.end(), dictionary_) - dictionaries_.begin());
      Combo(dictionaries_, selected, kMargin, y, (std::min)(width, 390),
            true, [this](int i) {
              if (i >= 0 && static_cast<size_t>(i) < dictionaries_.size())
                dictionary_ = dictionaries_[i];
            });
      y += 52;
    }
    int x = kMargin;
    for (const auto& entry : std::array<std::pair<const wchar_t*, const wchar_t*>, 4>{{
         {L"备份", L"backup"}, {L"恢复", L"restore"}, {L"导出", L"export"}, {L"导入", L"import"}}}) {
      auto button = PageButton(entry.first, x, y, 88, 34,
                               [this, op = std::wstring(entry.second)] { DictOperation(op); });
      EnableWindow(button, !dictionary_.empty() || std::wstring(entry.second) == L"restore");
      x += 98;
    }
    y += 48;
    PageButton(L"打开用户文件夹", kMargin, y, 150, 34, [] {
      ShellExecuteW(nullptr, L"open", WeaselUserDataPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    });
    y += 48;
  }

  void DictOperation(const std::wstring& op) {
    std::vector<std::wstring> args{op};
    if (op != L"restore") {
      if (dictionary_.empty()) return;
      args.push_back(dictionary_);
    }
    if (op != L"backup") {
      const auto file = PickPath(hwnd_, false, op == L"export", dictionary_ + L".txt");
      if (file.empty()) return;
      args.push_back(file);
    }
    if ((op == L"restore" || op == L"import") &&
        MessageBoxW(hwnd_, L"此操作会修改用户词典，确定继续？", L"万象拼音",
                    MB_YESNO | MB_ICONQUESTION) != IDYES)
      return;
    RunJob(L"正在处理用户词典…", [this, args] { return configurator_.DictManagement(args); },
           [this](bool ok) {
             LoadDictionaries();
             status_ = ok ? L"词典操作完成" : L"词典操作失败，请查看日志";
             BuildPage();
           });
  }

  void BuildWanxiangUpdate(int width, int& y) {
    Heading(L"万象更新", L"从万象官方 EVO 资源源更新语言模型。", width, y);
    const auto model = WeaselUserDataPath() / kEvoModelName;
    Label(L"语言模型（DLM）", kMargin, y, width, 28);
    y += 34;
    Label(model.wstring(), kMargin, y, width, 42, false, true);
    y += 48;
    std::error_code ec;
    const auto size = fs::is_regular_file(model, ec) && !IsReparse(model)
        ? fs::file_size(model, ec) : 0;
    Label(!ec && size ? L"当前用户模型：" + std::to_wstring(size / (1024 * 1024)) + L" MiB"
                       : L"尚未安装用户模型（可能使用内置模型）",
          kMargin, y, width, 32, false, true);
    y += 40;
    PageButton(L"更新语言模型", kMargin, y, 144, 34, [this] { UpdateEvoModel(); },
               ButtonKind::Primary);
    PageButton(L"查看发布页", kMargin + 154, y, 118, 34, [] {
      ShellExecuteW(nullptr, L"open", L"https://github.com/amzxyz/rime-wanxiang-data/releases/tag/LTS",
                    nullptr, nullptr, SW_SHOWNORMAL);
    });
    y += 50;
    Label(L"先完整下载并检查 EVO 文件头与长度，再暂停输入服务原子替换模型；不会修改用户词典或方案配置。",
          kMargin, y, width, 64, false, true);
    y += 72;
  }

  void UpdateEvoModel() {
    if (busy_) return;
    if (MessageBoxW(hwnd_, L"下载官方 DLM 模型并替换当前用户模型？下载期间可继续使用输入法。",
                    L"万象更新", MB_YESNO | MB_ICONQUESTION) != IDYES)
      return;
    const auto user = WeaselUserDataPath();
    RunJob(L"正在下载并校验 EVO 语言模型…", [this, user] {
      std::error_code ec;
      const auto root = fs::canonical(user, ec);
      if (ec || !fs::is_directory(root, ec) || ec) return 1;
      const auto target = root / kEvoModelName;
      ModelStage stage(root);
      if (stage.path.empty() || IsReparse(stage.path) || !DownloadEvoModel(stage.path))
        return 1;
      // The engine service owns the mapped model. Stop it only after the
      // complete download has been validated; keep the replacement on the
      // same volume and publish it with one atomic rename.
      return configurator_.WithMaintenance([&] {
        if (IsReparse(target) || IsReparse(stage.path)) return 1;
        DWORD attributes = GetFileAttributesW(target.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES &&
            (attributes & FILE_ATTRIBUTE_DIRECTORY)) return 1;
        if (!MoveFileExW(stage.path.c_str(), target.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
          return 1;
        stage.path.clear();
        return 0;
      });
    }, [this](bool ok) {
      status_ = ok ? L"DLM 模型文件已更新" : L"模型下载或安装失败，请检查网络、空间及用户目录";
      BuildPage();
    });
  }

  void BuildData(int width, int& y) {
    Heading(L"数据管理", L"管理方案、语言模型与用户数据。", width, y);
    Label(L"用户数据目录", kMargin, y, width, 26);
    y += 32;
    Label(WeaselUserDataPath().wstring(), kMargin, y, width, 44, false, true);
    y += 48;
    PageButton(L"打开文件夹", kMargin, y, 118, 34, [] {
      ShellExecuteW(nullptr, L"open", WeaselUserDataPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    });
    PageButton(L"查看部署日志", kMargin + 128, y, 130, 34, [] {
      ShellExecuteW(nullptr, L"open", WeaselLogPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    });
    y += 62;
    Label(L"用户数据同步", kMargin, y, width, 26);
    y += 32;
    PageButton(L"立即同步", kMargin, y, 118, 34, [this] { Sync(); });
    y += 50;
  }

  void BuildAbout(int width, int& y) {
    Heading(L"万象拼音", L"基于 Rime 的开放输入法平台", width, y);
    Label(L"Windows · " + u8tow(WEASEL_PRODUCT_VERSION), kMargin, y, width, 28);
    y += 38;
    Label(L"librime-evo / Lua / Octagram", kMargin, y, width, 28);
    y += 44;
    PageButton(L"项目主页", kMargin, y, 116, 34, [] {
      ShellExecuteW(nullptr, L"open", L"https://github.com/amzxyz/wanxiang-ime",
                    nullptr, nullptr, SW_SHOWNORMAL);
    });
    PageButton(L"检查版本", kMargin + 126, y, 116, 34, [] {
      ShellExecuteW(nullptr, L"open", L"https://github.com/amzxyz/wanxiang-ime/releases",
                    nullptr, nullptr, SW_SHOWNORMAL);
    });
    y += 50;
  }

  void Sync() {
    if (busy_ || !DiscardChanges()) return;
    RunJob(L"正在同步用户数据…", [this] { return configurator_.SyncUserData(); },
           [this](bool ok) {
             status_ = ok ? L"同步完成" : L"同步失败，请查看日志";
             if (page_ == Page::Dictionaries) LoadDictionaries();
             BuildPage();
           });
  }

  void Primary() {
    if (busy_) return;
    switch (page_) {
      case Page::Prepare: StartDeploy(Page::Theme, true); break;
      case Page::Deploy: StartDeploy(deploy_target_, deploy_save_selection_); break;
      case Page::Theme:
        SaveThemes([this] { if (wizard_) ChangePage(Page::Schemas); }); break;
      case Page::Schemas:
        SaveRuntime([this] {
          if (SchemaDirty()) {
            StartDeploy(Page::Schemas, true);
            return;
          }
          if (wizard_) {
            wizard_ = false;
            status_ = L"首次设置完成";
            // An installer waiting for this result must be allowed to finish.
            // A normal first launch stays in the same settings center.
            if (installing_) {
              result_ = 0;
              DestroyWindow(hwnd_);
            } else {
              BuildPage();
            }
          }
        });
        break;
      default: break;
    }
  }

  void RunJob(const std::wstring& status, std::function<int()> work,
              std::function<void(bool)> completion) {
    if (busy_) return;
    busy_ = true;
    status_ = status;
    completion_ = std::move(completion);
    EnableWindow(page_hwnd_, FALSE);
    UpdateChrome();
    HWND hwnd = hwnd_;
    try {
      worker_ = std::thread([hwnd, work = std::move(work)] {
        int result = 1;
        try {
          result = work();
        } catch (...) {
          result = 1;
        }
        PostMessageW(hwnd, kJobDone, result, 0);
      });
    } catch (...) {
      busy_ = false;
      auto callback = std::move(completion_);
      callback(false);
    }
  }

  void DrawTheme(HDC dc, RECT rect, size_t index, bool preview, bool focus) {
    if (index >= themes_.size()) return;
    const auto& theme = themes_[index];
    const bool selected = index == SelectedTheme();
    const auto& style = theme.style;
    const COLORREF bg = Blend(style.back_color, kWhite);
    const COLORREF text = Blend(style.candidate_text_color, bg);
    const COLORREF hi = Blend(style.hilited_candidate_back_color, bg);
    const COLORREF hi_text = Blend(style.hilited_candidate_text_color, hi);
    Fill(dc, rect, kWhite);
    Rounded(dc, rect, kWhite, selected || focus ? kGreen : kBorder, Px(12));
    RECT sample = rect;
    InflateRect(&sample, -Px(8), -Px(8));
    if (!preview) sample.bottom -= Px(25);
    Rounded(dc, sample, bg, bg, Px(8));
    RECT line = sample;
    line.left += Px(9);
    line.right -= Px(9);
    line.top += Px(4);
    line.bottom = line.top + Px(22);
    Text(dc, line, L"wan xiang pin yin", small_, Blend(style.text_color, bg));
    const int first_width = preview ? Px(142) : (std::min)(Px(84), static_cast<int>((line.right - line.left) * 0.55));
    line.top += Px(23); line.bottom = line.top + Px(26);
    RECT first = line;
    first.right = first.left + first_width;
    Rounded(dc, first, hi, hi, Px(6));
    first.left += Px(5);
    Text(dc, first, preview ? L"1 万象拼音" : L"1 万象", font_, hi_text);
    line.left += first_width + Px(7);
    Text(dc, line, preview ? L"2 万象    3 拼音" : L"2 拼音", small_, text);
    if (!preview) {
      RECT caption = rect;
      caption.left += Px(10); caption.right -= Px(10);
      caption.top = rect.bottom - Px(30); caption.bottom -= Px(3);
      Text(dc, caption, (selected ? L"✓ " : L"") + u8tow(theme.info.name),
           small_, selected ? kGreen : kInk);
    }
    if (focus) {
      RECT focus_rect = rect;
      InflateRect(&focus_rect, -2, -2);
      DrawFocusRect(dc, &focus_rect);
    }
  }

  LRESULT DrawItem(const DRAWITEMSTRUCT& item) {
    auto found = buttons_.find(item.hwndItem);
    if (found == buttons_.end()) return FALSE;
    const auto& info = found->second;
    RECT rect = item.rcItem;
    HDC dc = item.hDC;
    if (info.kind == ButtonKind::ThemeCard || info.kind == ButtonKind::Preview) {
      DrawTheme(dc, rect, info.theme, info.kind == ButtonKind::Preview, (item.itemState & ODS_FOCUS) != 0);
      return TRUE;
    }
    bool disabled = (item.itemState & ODS_DISABLED) != 0;
    bool selected = info.kind == ButtonKind::Navigation && info.page == page_;
    bool primary = info.kind == ButtonKind::Primary;
    COLORREF surrounding = info.kind == ButtonKind::Navigation ? kSidebar : kWhite;
    COLORREF background = selected ? kMint : primary ? kGreen : surrounding;
    if (disabled && primary) background = kBorder;
    if (!disabled && (item.itemState & ODS_SELECTED))
      background = primary ? RGB(55, 103, 59) : kMint;
    Fill(dc, rect, surrounding);
    Rounded(dc, rect, background,
            selected || primary || info.kind == ButtonKind::Navigation ? background : kBorder, Px(9));
    wchar_t buffer[256] = {};
    GetWindowTextW(item.hwndItem, buffer, _countof(buffer));
    COLORREF color = disabled ? kMuted : primary ? kWhite : selected ? kGreen : kInk;
    UINT align = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    if (info.kind == ButtonKind::Navigation) {
      rect.left += Px(18);
      align = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    }
    Text(dc, rect, buffer, font_, color, align);
    if ((item.itemState & ODS_FOCUS) && !disabled) {
      RECT focus = item.rcItem;
      InflateRect(&focus, -3, -3);
      DrawFocusRect(dc, &focus);
    }
    return TRUE;
  }

  LRESULT Handle(UINT message, WPARAM w, LPARAM l) {
    switch (message) {
      case WM_CREATE: CreateControls(); return 0;
      case WM_SIZE:
        if (w != SIZE_MINIMIZED) Layout();
        return 0;
      case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(l);
        MONITORINFO monitor = {sizeof(monitor)};
        const bool has_monitor = GetMonitorInfoW(
            MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &monitor) != FALSE;
        info->ptMinTrackSize.x = has_monitor
            ? (std::min)(static_cast<LONG>(Px(760)), monitor.rcWork.right - monitor.rcWork.left)
            : Px(760);
        info->ptMinTrackSize.y = has_monitor
            ? (std::min)(static_cast<LONG>(Px(520)), monitor.rcWork.bottom - monitor.rcWork.top)
            : Px(520);
        return 0;
      }
      case WM_DPICHANGED: {
        dpi_ = HIWORD(w);
        Fonts();
        const auto& r = *reinterpret_cast<RECT*>(l);
        SetWindowPos(hwnd_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        Layout();
        return 0;
      }
      case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd_, &paint);
        RECT client;
        GetClientRect(hwnd_, &client);
        Fill(dc, client, kWhite);
        RECT header{0, 0, client.right, Px(kHeader)};
        RECT sidebar{0, Px(kHeader), Px(kNav), client.bottom - Px(kFooter)};
        Fill(dc, header, kMint);
        Fill(dc, sidebar, kSidebar);
        RECT logo{Px(18), Px(12), Px(50), Px(44)};
        Rounded(dc, logo, kMint, kGreen, Px(8));
        Text(dc, logo, L"中", title_, kGreen, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        RECT brand{Px(62), 0, client.right - Px(150), Px(kHeader)};
        Text(dc, brand, L"万象拼音 · 设置", title_, kGreen);
        RECT right{client.right - Px(145), 0, client.right - Px(18), Px(kHeader)};
        Text(dc, right, wizard_ ? L"首次配置" : L"设置中心", small_, kGreen,
             DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        RECT footer_line{0, client.bottom - Px(kFooter), client.right,
                         client.bottom - Px(kFooter) + 1};
        Fill(dc, footer_line, kBorder);
        RECT status{Px(20), client.bottom - Px(kFooter) + 1,
                    client.right - Px(320), client.bottom};
        const bool error = status_.find(L"失败") != std::wstring::npos ||
                           status_.find(L"未完成") != std::wstring::npos;
        Text(dc, status, status_, small_,
             error ? RGB(169, 78, 48) : busy_ ? kMuted : kGreen);
        EndPaint(hwnd_, &paint);
        return 0;
      }
      case WM_ERASEBKGND: return 1;
      case WM_CTLCOLORSTATIC:
      case WM_CTLCOLORBTN:
        SetBkMode(reinterpret_cast<HDC>(w), TRANSPARENT);
        SetTextColor(reinterpret_cast<HDC>(w), kInk);
        return reinterpret_cast<LRESULT>(white_);
      case WM_DRAWITEM:
        if (l) return DrawItem(*reinterpret_cast<DRAWITEMSTRUCT*>(l));
        return FALSE;
      case WM_COMMAND: {
        if (busy_) return 0;
        auto found = actions_.find(reinterpret_cast<HWND>(l));
        if (found != actions_.end()) {
          auto action = found->second;  // The callback may rebuild its controls.
          action(HIWORD(w), reinterpret_cast<HWND>(l));
        }
        return 0;
      }
      case WM_MOUSEWHEEL:
        ScrollTo(scroll_ - GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA * 68);
        return 0;
      case WM_VSCROLL: {
        SCROLLINFO info = {sizeof(info), SIF_ALL};
        GetScrollInfo(page_hwnd_, SB_VERT, &info);
        int position = scroll_;
        switch (LOWORD(w)) {
          case SB_LINEUP: position -= 32; break;
          case SB_LINEDOWN: position += 32; break;
          case SB_PAGEUP: position -= static_cast<int>(info.nPage); break;
          case SB_PAGEDOWN: position += static_cast<int>(info.nPage); break;
          case SB_THUMBTRACK: position = info.nTrackPos; break;
          case SB_TOP: position = 0; break;
          case SB_BOTTOM: position = content_height_; break;
        }
        ScrollTo(position);
        return 0;
      }
      case kDeployStage:
        stage_ = static_cast<DeploymentStage>(w);
        if (stage_label_) SetWindowTextW(stage_label_, StageLabel(stage_));
        return 0;
      case kStartUpgrade:
        if (!busy_ && ready_) StartDeploy(Page::Theme, false);
        return 0;
      case kJobDone: {
        if (worker_.joinable()) worker_.join();
        busy_ = false;
        EnableWindow(page_hwnd_, TRUE);
        auto callback = std::move(completion_);
        if (callback) callback(w == 0);
        return 0;
      }
      case WM_CLOSE:
        if (busy_) return 0;
        if (!DiscardChanges()) return 0;
        result_ = ready_ ? 0 : 1;
        DestroyWindow(hwnd_);
        return 0;
      case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd_, message, w, l);
  }

  Configurator& configurator_;
  bool installing_, dictionary_page_, dark_theme_, deploy_now_;
  bool ready_ = false, wizard_ = false, upgrade_ = false, busy_ = false;
  bool deploy_save_selection_ = false;
  int result_ = 1, dpi_ = 96, next_id_ = 3000, scroll_ = 0, content_height_ = 0;
  Page page_ = Page::Prepare, deploy_target_ = Page::Theme;
  DeploymentStage stage_ = DeploymentStage::Preparing;
  std::wstring status_;
  HWND hwnd_ = nullptr, page_hwnd_ = nullptr, sync_ = nullptr, deploy_ = nullptr,
       primary_ = nullptr, progress_ = nullptr, stage_label_ = nullptr;
  std::array<HWND, 6> nav_{};
  HFONT font_ = nullptr, small_ = nullptr, title_ = nullptr;
  HBRUSH white_ = nullptr;
  std::vector<ChildLayout> children_;
  std::map<HWND, ButtonInfo> buttons_;
  std::map<HWND, std::function<void(WORD, HWND)>> actions_;
  std::vector<SchemaChoice> schemas_, compiled_;
  std::vector<std::string> selected_, original_selection_;
  std::vector<ThemeChoice> themes_;
  std::array<std::string, 2> themes_selected_, themes_original_;
  std::map<std::string, RuntimePage> runtime_;
  std::set<std::string> expanded_schemas_;
  std::vector<std::wstring> dictionaries_;
  std::wstring dictionary_;
  std::thread worker_;
  std::function<void(bool)> completion_;
};
}  // namespace

int RunSettingsCenter(Configurator& configurator, bool installing, bool dictionary_page,
                      bool deploy_now) {
  SettingsCenter center(configurator, installing, dictionary_page, deploy_now);
  return center.Run();
}
