; Install/upgrade the x64 companion and its in-process TSF provider.
; Never register a user-selected path. Keep the CLSID stable across upgrades.
Unicode true
RequestExecutionLevel admin
!include "LogicLib.nsh"
!include "x64.nsh"
!include "MUI2.nsh"
!ifndef BIN
  !error "Pass the absolute path to the two Windows binaries as BIN"
!endif
!ifndef OUTPUT
  !error "Pass the absolute output installer filename as OUTPUT"
!endif
!ifndef VERSION
  !error "Pass the release version as VERSION"
!endif
!define CLASS "Software\Classes\CLSID\{644370D1-8741-4797-988D-607B9E8FD3B2}\InprocServer32"
!define ARP "Software\Microsoft\Windows\CurrentVersion\Uninstall\SKey"
OutFile "${OUTPUT}"
Name "SKey ${VERSION}"
BrandingText "SKey"
SetCompressor /SOLID lzma
; One window that fills its bar and closes. The updater passes /S and shows none.
ShowInstDetails nevershow
AutoCloseWindow true
!define MUI_ICON "..\platform\shared\SKey.ico"
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Vietnamese"

VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=${LANG_VIETNAMESE} "ProductName" "SKey"
VIAddVersionKey /LANG=${LANG_VIETNAMESE} "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=${LANG_VIETNAMESE} "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=${LANG_VIETNAMESE} "FileDescription" "SKey Windows x64 Installer"
VIAddVersionKey /LANG=${LANG_VIETNAMESE} "OriginalFilename" "SKey-${VERSION}-Windows-x64.exe"
VIAddVersionKey /LANG=${LANG_VIETNAMESE} "LegalCopyright" "Copyright (c) SKey contributors"

Function .onInit
  ${IfNot} ${RunningX64}
    Abort
  ${EndIf}
  StrCpy $INSTDIR "$PROGRAMFILES64\SKey"
  SetRegView 64
  SetShellVarContext all
FunctionEnd

Section "Install"
  ReadRegStr $0 HKLM "${CLASS}" ""
  ${If} $0 != ""
  ${AndIf} $0 != "$INSTDIR\skey_tsf.dll"
    MessageBox MB_ICONSTOP "Đã có bộ gõ tại $0. Hãy gỡ phiên bản cài thủ công trước khi tiếp tục."
    Goto failed
  ${EndIf}
  SetOutPath "$INSTDIR"
  ; Close any running SKey companion so the old binary can be deleted immediately.
  ExecWait '"$SYSDIR\taskkill.exe" /F /IM SKey.exe'
  ; Clean up any old backup files from previous upgrades.
  Delete "$INSTDIR\SKey.prev.*"
  Delete "$INSTDIR\tsf.prev.*"
  ; Stage both files before touching an existing installation.
  File /oname=SKey.next "${BIN}\SKey.exe"
  File /oname=tsf.next "${BIN}\skey_tsf.dll"
  StrCpy $2 0
  nextBackup:
  IntOp $2 $2 + 1
  IfFileExists "$INSTDIR\SKey.prev.$2" nextBackup
  IfFileExists "$INSTDIR\tsf.prev.$2" nextBackup
  ClearErrors
  IfFileExists "$INSTDIR\SKey.exe" 0 +2
    Rename "$INSTDIR\SKey.exe" "$INSTDIR\SKey.prev.$2"
  IfErrors busy
  IfFileExists "$INSTDIR\skey_tsf.dll" 0 +2
    Rename "$INSTDIR\skey_tsf.dll" "$INSTDIR\tsf.prev.$2"
  IfErrors restoreApp
  Rename "$INSTDIR\SKey.next" "$INSTDIR\SKey.exe"
  IfErrors restoreDll
  Rename "$INSTDIR\tsf.next" "$INSTDIR\skey_tsf.dll"
  IfErrors undoApp
  ; Create the uninstaller before switching on the COM server. It works
  ; with either version of the stable CLSID if registration fails.
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  IfErrors undoDll
  ${DisableX64FSRedirection}
  ExecWait '"$SYSDIR\regsvr32.exe" /s "$INSTDIR\skey_tsf.dll"' $1
  ${EnableX64FSRedirection}
  IfErrors undoDll
  IntCmp $1 0 installed undoDll undoDll
  installed:
  Delete /REBOOTOK "$INSTDIR\SKey.prev.$2"
  Delete /REBOOTOK "$INSTDIR\tsf.prev.$2"
  ; Never force a Windows reboot dialog just to clean up an old backup file.
  SetRebootFlag false
  ClearErrors
  CreateShortcut "$SMPROGRAMS\SKey.lnk" "$INSTDIR\SKey.exe"
  WriteRegStr HKLM "${ARP}" "DisplayName" "SKey"
  WriteRegStr HKLM "${ARP}" "DisplayIcon" "$INSTDIR\SKey.exe"
  WriteRegStr HKLM "${ARP}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${ARP}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  IfErrors metadataError launch
  metadataError:
  MessageBox MB_ICONEXCLAMATION "Đã cài bộ gõ nhưng Windows không tạo được đầy đủ lối tắt hoặc thông tin gỡ cài đặt. Có thể chạy trực tiếp $INSTDIR\Uninstall.exe để gỡ."
  SetErrorLevel 2
  Goto launch
  undoDll:
  ${If} $0 == ""
    Delete "$INSTDIR\Uninstall.exe"
  ${EndIf}
  Delete "$INSTDIR\skey_tsf.dll"
  undoApp:
  Delete "$INSTDIR\SKey.exe"
  restoreDll:
  Rename "$INSTDIR\tsf.prev.$2" "$INSTDIR\skey_tsf.dll"
  restoreApp:
  Rename "$INSTDIR\SKey.prev.$2" "$INSTDIR\SKey.exe"
  busy:
  Delete "$INSTDIR\SKey.next"
  Delete "$INSTDIR\tsf.next"
  MessageBox MB_ICONSTOP "Không thể cài bộ gõ. Hãy đóng các ứng dụng đang dùng SKey và thử lại sau khi đăng nhập lại."
  failed:
  SetErrorLevel 2
  ; The version that was running has been closed. Bring it back.
  IfFileExists "$INSTDIR\SKey.exe" launch done
  launch:
  ; Ask the desktop shell to launch SKey outside the elevated installer.
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\SKey.exe"'
  done:
SectionEnd

Section "Uninstall"
  StrCpy $INSTDIR "$PROGRAMFILES64\SKey"
  SetRegView 64
  SetShellVarContext all
  ReadRegStr $0 HKLM "${CLASS}" ""
  ${If} $0 == "$INSTDIR\skey_tsf.dll"
    ${DisableX64FSRedirection}
    ExecWait '"$SYSDIR\regsvr32.exe" /s /u "$INSTDIR\skey_tsf.dll"' $1
    ${EnableX64FSRedirection}
    IfErrors unregisterError
    IntCmp $1 0 clean unregisterError unregisterError
    unregisterError:
    MessageBox MB_ICONSTOP "Không thể hủy đăng ký bộ gõ. Hãy đổi bàn phím, đóng ứng dụng và thử lại."
    Abort
  ${EndIf}
  clean:
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "SKey"
  Delete "$SMPROGRAMS\SKey.lnk"
  DeleteRegKey HKLM "${ARP}"
  Delete /REBOOTOK "$INSTDIR\SKey.exe"
  Delete /REBOOTOK "$INSTDIR\skey_tsf.dll"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
