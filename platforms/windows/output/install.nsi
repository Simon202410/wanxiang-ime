; Wanxiang Pinyin installer. Derived frontend retains the original GPL license.
!include "LogicLib.nsh"
!include "MUI2.nsh"
!include "x64.nsh"
!include "WinVer.nsh"
Unicode true
RequestExecutionLevel admin
SetCompressor /SOLID lzma

!ifndef WEASEL_VERSION
!error "Build through build.bat using the repository version.txt"
!endif
!ifndef WEASEL_BUILD
!define WEASEL_BUILD "0"
!endif
!ifndef PRODUCT_VERSION
!define PRODUCT_VERSION "${WEASEL_VERSION}"
!endif
!define PRODUCT_KEY "Software\Wanxiang\IME"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\WanxiangIME"
!define RUN_KEY "Software\Microsoft\Windows\CurrentVersion\Run"
!define PRODUCT_TITLE "万象拼音"
!define START_MENU "万象拼音"
!define MARKER "wanxiang-install.marker"

Name "${PRODUCT_TITLE} ${WEASEL_VERSION}"
OutFile "archives\wanxiang-ime-windows-${PRODUCT_VERSION}-installer.exe"
InstallDir "$PROGRAMFILES\wanxiang-ime"
VIProductVersion "${WEASEL_VERSION}.${WEASEL_BUILD}"
VIAddVersionKey /LANG=2052 "ProductName" "万象拼音"
VIAddVersionKey /LANG=2052 "CompanyName" "Wanxiang IME"
VIAddVersionKey /LANG=2052 "FileDescription" "万象拼音 Windows 安装程序"
VIAddVersionKey /LANG=2052 "FileVersion" "${PRODUCT_VERSION}"
VIAddVersionKey /LANG=2052 "LegalCopyright" "Based on GPL-3.0 Weasel, RIME Developers"
!define MUI_ICON "..\resource\wanxiang.ico"
!define MUI_UNICON "..\resource\wanxiang.ico"
!insertmacro MUI_PAGE_LICENSE "LICENSE.txt"
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "English"

Function .onInit
  ; Native ARM64 requires its own TSF binaries and is not part of this package.
  ${If} ${IsNativeARM64}
    IfSilent +2
    MessageBox MB_OK|MB_ICONSTOP "This build supports Windows x86/x64 only."
    SetErrorLevel 1
    Abort
  ${EndIf}
  ${IfNot} ${AtLeastWin10}
    IfSilent +2
    MessageBox MB_OK|MB_ICONSTOP "Windows 10 or later is required."
    SetErrorLevel 1
    Abort
  ${EndIf}
  ; A fixed, private directory avoids overwriting an unrelated installation.
  ${If} ${RunningX64}
    StrCpy $INSTDIR "$PROGRAMFILES64\wanxiang-ime"
    StrCpy $3 "$PROGRAMFILES64\Wanxiang"
  ${Else}
    StrCpy $INSTDIR "$PROGRAMFILES\wanxiang-ime"
    StrCpy $3 "$PROGRAMFILES\Wanxiang"
  ${EndIf}
  SetRegView 32
  ReadRegStr $0 HKLM "${PRODUCT_KEY}" "InstallDir"
  ; Previous test installs keep their verified location, never move/delete it.
  ${If} $0 == $3
    IfFileExists "$0\${MARKER}" 0 invalid_root
    StrCpy $INSTDIR $0
  ${ElseIf} $0 != ""
  ${AndIf} $0 != $INSTDIR
    Goto invalid_root
  ${EndIf}
  IfFileExists "$INSTDIR\*.*" 0 ready
  IfFileExists "$INSTDIR\${MARKER}" ready
  IfSilent +2
  MessageBox MB_OK|MB_ICONSTOP "The destination is not an existing Wanxiang installation."
  SetErrorLevel 1
  Abort
ready:
  Return
invalid_root:
  SetErrorLevel 1
  Abort
FunctionEnd

Section "Wanxiang Pinyin"
  SetRegView 32
  SetShellVarContext all
  SetOutPath "$INSTDIR"
  ClearErrors
  ; Never stop another input method's service.
  IfFileExists "$INSTDIR\WanxiangServer.exe" 0 service_stopped
  ExecWait '"$INSTDIR\WanxiangServer.exe" /q' $0
  IfErrors install_failed
  StrCmp $0 "0" 0 install_failed
  Sleep 800
service_stopped:
  FileOpen $1 "$INSTDIR\${MARKER}" w
  IfErrors install_failed
  FileWrite $1 "WanxiangIME$\r$\n"
  FileClose $1

  SetOverwrite on
  ClearErrors
  File "LICENSE.txt"
  File "README.txt"
  File "wanxiang-scheme-manifest.json"
  File "evo-sdk-receipt.json"
  File "evo-version-info.txt"
  File "start_service.bat"
  File "stop_service.bat"
  File "WanxiangSetup.exe"
  File "WanxiangLanguageProfile.ps1"
  File "wanxiang.dll"
  ${If} ${RunningX64}
    File "wanxiangx64.dll"
    File "WanxiangServer.exe"
    File "WanxiangDeployer.exe"
    File "rime.dll"
  ${Else}
    File "Win32\WanxiangServer.exe"
    File "Win32\WanxiangDeployer.exe"
    File "Win32\rime.dll"
  ${EndIf}
  IfErrors install_failed
  SetOutPath "$INSTDIR\licenses"
  File /r "licenses\*.*"
  IfErrors install_failed

  ; Stage the entire validated scheme, including nested Lua, dicts and Rewrite inputs.
  ; Only these owned installation directories are replaced; AppData is never removed.
  SetOutPath "$INSTDIR"
  IfFileExists "$INSTDIR\data.previous\*.*" 0 no_previous
  IfFileExists "$INSTDIR\data\*.*" 0 restore_previous
  RMDir /r "$INSTDIR\data.previous"
  Goto no_previous
restore_previous:
  Rename "$INSTDIR\data.previous" "$INSTDIR\data"
  IfErrors install_failed
no_previous:
  RMDir /r "$INSTDIR\data.next"
  ClearErrors
  SetOutPath "$INSTDIR\data.next"
  File /r "data\*.*"
  IfErrors install_failed
  SetOutPath "$INSTDIR"
  IfFileExists "$INSTDIR\data\*.*" 0 swap_data
  ClearErrors
  Rename "$INSTDIR\data" "$INSTDIR\data.previous"
  IfErrors install_failed
swap_data:
  ClearErrors
  Rename "$INSTDIR\data.next" "$INSTDIR\data"
  IfErrors restore_data
  RMDir /r "$INSTDIR\data.previous"
  Goto data_ready
restore_data:
  Rename "$INSTDIR\data.previous" "$INSTDIR\data"
  Goto install_failed
data_ready:
  ClearErrors
  ; Leave a usable uninstaller even if registration or deployment fails.
  WriteRegStr HKLM "${PRODUCT_KEY}" "InstallDir" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "${PRODUCT_TITLE}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayVersion" "${PRODUCT_VERSION}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "Publisher" "Wanxiang IME"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\WanxiangServer.exe"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "${UNINSTALL_KEY}" "URLInfoAbout" "https://github.com/amzxyz/wanxiang-ime"
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoRepair" 1
  WriteUninstaller "$INSTDIR\uninstall.exe"
  IfErrors install_failed

  ClearErrors
  ReadRegStr $1 HKCU "${PRODUCT_KEY}" "Profile"
  StrCpy $2 "/s"
  ${If} $1 == "hant"
    StrCpy $2 "/t"
  ${ElseIf} $1 == "hongkong"
    StrCpy $2 "/hk"
  ${ElseIf} $1 == "macau"
    StrCpy $2 "/mc"
  ${ElseIf} $1 == "singapore"
    StrCpy $2 "/sg"
  ${EndIf}
  ClearErrors
  ExecWait '"$INSTDIR\WanxiangSetup.exe" $2' $0
  IfErrors install_failed
  StrCmp $0 "0" 0 install_failed
  ; Silent installs must remain non-interactive. Interactive first installs
  ; use the same settings center as subsequent configuration.
  IfSilent deploy_silent
  ExecWait '"$INSTDIR\WanxiangDeployer.exe" /install' $0
  Goto deploy_checked
deploy_silent:
  ExecWait '"$INSTDIR\WanxiangDeployer.exe" /deploy' $0
deploy_checked:
  IfErrors install_failed
  StrCmp $0 "0" 0 install_failed

  ; The Win32 setup and both TSF architectures use the 32-bit product key.
  ; Autostart uses the native machine registry view.
  ${If} ${RunningX64}
    SetRegView 64
  ${EndIf}
  WriteRegStr HKLM "${RUN_KEY}" "WanxiangServer" '"$INSTDIR\WanxiangServer.exe"'
  SetRegView 32
  CreateDirectory "$SMPROGRAMS\${START_MENU}"
  CreateShortCut "$SMPROGRAMS\${START_MENU}\万象拼音.lnk" "$INSTDIR\WanxiangServer.exe"
  CreateShortCut "$SMPROGRAMS\${START_MENU}\输入法设置.lnk" "$INSTDIR\WanxiangDeployer.exe"
  CreateShortCut "$SMPROGRAMS\${START_MENU}\重新部署.lnk" "$INSTDIR\WanxiangDeployer.exe" "/deploy-ui"
  CreateShortCut "$SMPROGRAMS\${START_MENU}\用户词典管理.lnk" "$INSTDIR\WanxiangDeployer.exe" "/dict"
  CreateShortCut "$SMPROGRAMS\${START_MENU}\同步用户数据.lnk" "$INSTDIR\WanxiangDeployer.exe" "/sync"
  CreateShortCut "$SMPROGRAMS\${START_MENU}\用户文件夹.lnk" "$INSTDIR\WanxiangServer.exe" "/userdir"
  CreateShortCut "$SMPROGRAMS\${START_MENU}\检查新版本.lnk" "$INSTDIR\WanxiangServer.exe" "/update"
  CreateShortCut "$SMPROGRAMS\${START_MENU}\卸载万象拼音.lnk" "$INSTDIR\uninstall.exe"
  ; Start automatically at the next logon, or from the Start menu. Avoid running
  ; the persistent input service from the elevated installer.
  Goto install_done
install_failed:
  SetErrorLevel 1
  IfSilent +2
  MessageBox MB_OK|MB_ICONSTOP "Wanxiang installation or deployment failed. See the log and retry."
  Abort
install_done:
SectionEnd

Function un.onInit
  ${If} ${RunningX64}
    StrCpy $0 "$PROGRAMFILES64\wanxiang-ime"
    StrCpy $1 "$PROGRAMFILES64\Wanxiang"
  ${Else}
    StrCpy $0 "$PROGRAMFILES\wanxiang-ime"
    StrCpy $1 "$PROGRAMFILES\Wanxiang"
  ${EndIf}
  StrCmp $INSTDIR $0 check_marker
  StrCmp $INSTDIR $1 0 reject
check_marker:
  IfFileExists "$INSTDIR\${MARKER}" accepted reject
reject:
  SetErrorLevel 1
  Abort
accepted:
  SetRegView 32
FunctionEnd

Section "Uninstall"
  SetShellVarContext all
  ClearErrors
  ExecWait '"$INSTDIR\WanxiangServer.exe" /q' $0
  IfErrors uninstall_failed
  StrCmp $0 "0" 0 uninstall_failed
  Sleep 800
  ExecWait '"$INSTDIR\WanxiangSetup.exe" /u' $0
  IfErrors uninstall_failed
  StrCmp $0 "0" 0 uninstall_failed
  DeleteRegKey HKLM "${PRODUCT_KEY}"
  DeleteRegKey HKLM "${UNINSTALL_KEY}"
  ${If} ${RunningX64}
    SetRegView 64
  ${EndIf}
  DeleteRegValue HKLM "${RUN_KEY}" "WanxiangServer"
  SetRegView 32
  SetOutPath "$TEMP"
  Delete /REBOOTOK "$INSTDIR\WanxiangServer.exe"
  Delete /REBOOTOK "$INSTDIR\WanxiangDeployer.exe"
  Delete /REBOOTOK "$INSTDIR\WanxiangSetup.exe"
  Delete /REBOOTOK "$INSTDIR\wanxiang.dll"
  Delete /REBOOTOK "$INSTDIR\wanxiangx64.dll"
  Delete /REBOOTOK "$INSTDIR\rime.dll"
  Delete "$INSTDIR\WanxiangLanguageProfile.ps1"
  Delete "$INSTDIR\start_service.bat"
  Delete "$INSTDIR\stop_service.bat"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\README.txt"
  Delete "$INSTDIR\wanxiang-scheme-manifest.json"
  Delete "$INSTDIR\evo-sdk-receipt.json"
  Delete "$INSTDIR\evo-version-info.txt"
  RMDir /r "$INSTDIR\data"
  RMDir /r "$INSTDIR\data.next"
  RMDir /r "$INSTDIR\data.previous"
  RMDir /r "$INSTDIR\licenses"
  Delete "$INSTDIR\${MARKER}"
  Delete /REBOOTOK "$INSTDIR\uninstall.exe"
  RMDir /REBOOTOK "$INSTDIR"
  RMDir /r "$SMPROGRAMS\${START_MENU}"
  ; Retain HKCU settings and the entire user data directory.
  Goto uninstall_done
uninstall_failed:
  SetErrorLevel 1
  IfSilent +2
  MessageBox MB_OK|MB_ICONSTOP "Could not unregister Wanxiang. No user data has been deleted; retry uninstall."
  Abort
uninstall_done:
SectionEnd
