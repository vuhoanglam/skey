; Install/upgrade the x64 companion and its in-process TSF provider.
; Only register a verified, administrator-controlled directory.
Unicode true
RequestExecutionLevel admin
!include "LogicLib.nsh"
!include "x64.nsh"
!include "MUI2.nsh"
!ifndef BIN
  !error "Pass the absolute path to the Windows binaries as BIN"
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
SilentInstall normal
!define MUI_ICON "..\platform\shared\SKey.ico"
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

; The hidden window is a one-install mailbox. The helper reads the stage
; and optional error text, and publishes its PID after painting its first
; frame. Wait for it to exit before NSIS removes the temporary executable.
Var host
Var splash
Var problem
Var channel
Var view
Var choose
Var batch
Var existing

; The uninstaller may start anywhere. Never use its working directory,
; HKCU, or a command line override to locate an existing installation.
!macro ReadLocation
  SetRegView 64
  SetShellVarContext all
  ReadRegStr $existing HKLM "${ARP}" "InstallLocation"
  ${If} $existing == ""
    ReadRegStr $0 HKLM "${ARP}" "UninstallString"
    ${If} $0 != ""
      StrCpy $existing "$PROGRAMFILES64\SKey"
    ${EndIf}
  ${EndIf}
!macroend

; '?' previews, '+' creates with a protected DACL, '=' revalidates.
; Never use a destination if the checker failed to start.
; Windows itself guards Program Files. Files left there by an earlier SKey,
; or permissions a PC owner changed, must not block an install or update.
!macro CheckLocation mode
  StrCpy $1 0
  ${If} $INSTDIR != "$PROGRAMFILES64\SKey"
    StrCpy $1 4
    ClearErrors
    ExecWait '"$PLUGINSDIR\skey_path.exe" ${mode} "$INSTDIR"' $1
    IfErrors 0 +2
      StrCpy $1 4
  ${EndIf}
!macroend

; Ask the desktop shell to launch SKey outside the elevated installer.
!macro OpenSKey
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\SKey.exe"'
!macroend

; The version that was running has closed for the update. Bring it back.
!macro ReopenSKey
  IfFileExists "$INSTDIR\SKey.exe" 0 +2
    !insertmacro OpenSKey
!macroend

; No pathname from a window message. Only the elevated UI can duplicate
; this unnamed mapping. Copy each request once and validate that copy.
Function chooseFolder
  next:
  System::Call 'kernel32::WaitForSingleObject(p $splash,i 32)i.r0'
  StrCmp $0 258 read
  SetErrorLevel 1
  Quit
  read:
  System::Call 'user32::GetPropW(p $host,w "SKey.Stage")p.r2'
  StrCmp $2 5 readChoice
  StrCmp $2 6 readChoice next
  readChoice:
  System::Call '*$view(&w260 .r0)'
  StrCpy $INSTDIR $0
  StrCmp $2 6 create
  !insertmacro CheckLocation ?
  StrCmp $1 0 accepted suggest
  create:
  !insertmacro CheckLocation +
  StrCmp $1 0 confirmed
  suggest:
  IntCmpU $1 4 +2 +2
    StrCpy $1 4
  IntOp $2 $1 + 6
  StrCpy $0 $INSTDIR 3
  StrCpy $INSTDIR "$0SKey"
  !insertmacro CheckLocation ?
  StrCmp $1 0 reply
  StrCpy $INSTDIR "$PROGRAMFILES64\SKey"
  Goto reply
  accepted:
  StrCpy $2 4
  reply:
  StrCpy $0 $INSTDIR
  System::Call '*$view(&w260 r0)'
  System::Call 'user32::SetPropW(p $host,w "SKey.Stage",p r2)'
  Goto next
  confirmed:
  System::Call 'user32::SetPropW(p $host,w "SKey.Stage",p 1)'
  System::Call 'kernel32::UnmapViewOfFile(p $view)'
  System::Call 'kernel32::CloseHandle(p $channel)'
FunctionEnd

Function .onInit
  ${IfNot} ${RunningX64}
    Abort
  ${EndIf}
  IfSilent 0 +2
    StrCpy $batch 1
  SetSilent silent
  !insertmacro ReadLocation
  InitPluginsDir
  SetOutPath "$PLUGINSDIR"
  File "${BIN}\skey_path.exe"
  ${If} $existing != ""
    StrCpy $INSTDIR $existing
    !insertmacro CheckLocation =
    StrCmp $1 0 splash
    ; A /S update from SKey still has a waiting user. Report a failed
    ; recheck in the same window, without touching the installed files.
    StrCpy $problem "Không thể xác minh thư mục cài đặt SKey. Hãy kiểm tra quyền truy cập."
    Goto splash
  ${EndIf}
  ; /D accepts the parent or the complete ...\SKey directory.
  StrCmp $INSTDIR "" default
  StrCpy $0 $INSTDIR 5 -5
  StrCmp $0 "\SKey" fresh
  StrCpy $0 $INSTDIR 1 -1
  StrCmp $0 "\" 0 +2
    StrCpy $INSTDIR $INSTDIR -1
  StrCpy $INSTDIR "$INSTDIR\SKey"
  Goto fresh
  default:
  StrCpy $INSTDIR "$PROGRAMFILES64\SKey"
  fresh:
  StrCmp $batch 1 automatic
  StrCpy $choose 1
  System::Call 'kernel32::CreateFileMappingW(p -1,p0,i4,i0,i520,p0)p.r0'
  StrCpy $channel $0
  StrCmp $channel 0 badPath
  System::Call 'kernel32::MapViewOfFile(p $channel,i2,i0,i0,i520)p.r0'
  StrCpy $view $0
  StrCmp $view 0 badPath
  StrCpy $0 $INSTDIR
  System::Call '*$view(&w260 r0)'
  Goto splash
  automatic:
  !insertmacro CheckLocation +
  StrCmp $1 0 splash
  badPath:
  StrCpy $problem "Không thể cài tại đây. Chọn thư mục được bảo vệ trên ổ NTFS cố định."
  Goto stop
  splash:
  File /oname=SetupUI.exe "${BIN}\SKey.exe"
  System::Call 'user32::CreateWindowExW(i0,w "STATIC",w "",i 0x80000000,i0,i0,i0,i0,p0,p0,p0,p0)p.r0'
  IntFmt $host "%u" $0
  StrCmp $host 0 skip
  ${If} $problem == ""
    System::Call 'user32::SetPropW(p $host,w "SKey.Stage",p 1)'
  ${Else}
    ; Refused before touching anything: the running SKey does not close.
    SendMessage $host ${WM_SETTEXT} 0 "STR:$problem"
    System::Call 'user32::SetPropW(p $host,w "SKey.Stage",p 3)'
  ${EndIf}
  ${If} $batch == 1
    System::Call 'user32::SetPropW(p $host,w "SKey.Batch",p 1)'
  ${EndIf}
  ${If} $choose == 1
    System::Call 'user32::SetPropW(p $host,w "SKey.Channel",p $channel)'
    System::Call 'user32::SetPropW(p $host,w "SKey.Stage",p 4)'
  ${EndIf}
  ClearErrors
  Exec '"$PLUGINSDIR\SetupUI.exe" --install=$host'
  IfErrors skip
  StrCpy $1 200
  ready:
  System::Call 'user32::GetPropW(p $host,w "SKey.Ready")p.r0'
  StrCmp $0 0 pending
  ; SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION
  System::Call 'kernel32::OpenProcess(i 0x101000,i0,i r0)p.r0'
  StrCpy $splash $0
  Goto skip
  pending:
  Sleep 15
  IntOp $1 $1 - 1
  IntCmp $1 0 skip skip ready
  skip:
  ${If} $problem != ""
    Call finishSplash
    SetErrorLevel 2
    Quit
  ${EndIf}
  ${If} $choose == 1
    StrCpy $problem "Không thể mở cửa sổ cài đặt SKey."
    StrCmp $splash "" stop
    StrCmp $splash 0 stop
    Call chooseFolder
    StrCpy $problem ""
  ${EndIf}
  Return
  stop:
  StrCmp $batch 1 +2
    MessageBox MB_ICONSTOP "$problem"
  SetErrorLevel 2
  Quit
FunctionEnd

Function finishSplash
  StrCmp $splash "" fallback
  StrCmp $splash 0 fallback
  SendMessage $host ${WM_SETTEXT} 0 "STR:$problem"
  System::Call 'user32::SetPropW(p $host,w "SKey.Stage",p 3)i.r1'
  StrCpy $0 1
  StrCmp $1 0 release
  ; Only an error waits for a click. A crashed helper cannot swallow it.
  StrCpy $1 3000
  StrCmp $problem "" +2
    StrCpy $1 -1
  System::Call 'kernel32::WaitForSingleObject(p $splash,i r1)'
  System::Call 'kernel32::GetExitCodeProcess(p $splash,*i.r0)'
  release:
  System::Call 'kernel32::CloseHandle(p $splash)'
  StrCmp $0 0 close
  fallback:
  StrCmp $problem "" close
  StrCmp $batch 1 close
  MessageBox MB_ICONSTOP "$problem"
  close:
  System::Call 'user32::DestroyWindow(p $host)'
FunctionEnd

Function .onInstFailed
  StrCpy $problem "Không thể ghi tệp cài đặt. Hãy kiểm tra dung lượng ổ đĩa và thử lại."
  Delete "$INSTDIR\SKey.next"
  Delete "$INSTDIR\tsf.next"
  Call finishSplash
  !insertmacro ReopenSKey
FunctionEnd

Section "Install"
  ReadRegStr $0 HKLM "${CLASS}" ""
  ${If} $0 != ""
  ${AndIf} $0 != "$INSTDIR\skey_tsf.dll"
    StrCpy $problem "Đã có bộ gõ ở thư mục khác. Hãy gỡ phiên bản cài thủ công trước khi tiếp tục."
    SetErrorLevel 2
    Goto reopen
  ${EndIf}
  ${DisableX64FSRedirection}
  SetOutPath "$INSTDIR"
  ; Clean up any old backup files from previous upgrades.
  Delete "$INSTDIR\SKey.prev.*"
  Delete "$INSTDIR\tsf.prev.*"
  ; Stage both files before touching an existing installation.
  File /oname=SKey.next "${BIN}\SKey.exe"
  File /oname=tsf.next "${BIN}\skey_tsf.dll"
  ; Close any running SKey companion so the old binary can be deleted immediately.
  nsExec::Exec '"$SYSDIR\taskkill.exe" /F /IM SKey.exe'
  Pop $1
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
  System::Call 'user32::SetPropW(p $host,w "SKey.Stage",p 2)'
  ; Create the uninstaller before switching on the COM server. It works
  ; with either version of the stable CLSID if registration fails.
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  IfErrors undoDll
  ExecWait '"$SYSDIR\regsvr32.exe" /s "$INSTDIR\skey_tsf.dll"' $1
  IfErrors undoDll
  IntCmp $1 0 installed undoDll undoDll
  installed:
  Delete /REBOOTOK "$INSTDIR\SKey.prev.$2"
  Delete /REBOOTOK "$INSTDIR\tsf.prev.$2"
  ; Never force a Windows reboot dialog just to clean up an old backup file.
  SetRebootFlag false
  ClearErrors
  WriteRegStr HKLM "${ARP}" "InstallLocation" "$INSTDIR"
  CreateShortcut "$SMPROGRAMS\SKey.lnk" "$INSTDIR\SKey.exe"
  WriteRegStr HKLM "${ARP}" "DisplayName" "SKey"
  WriteRegStr HKLM "${ARP}" "DisplayIcon" "$INSTDIR\SKey.exe"
  WriteRegStr HKLM "${ARP}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${ARP}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  IfErrors metadataError launch
  metadataError:
  StrCpy $problem "Đã cài SKey nhưng thiếu lối tắt hoặc thông tin gỡ cài đặt. Để gỡ, mở Uninstall.exe trong thư mục SKey."
  SetErrorLevel 2
  Goto launch
  undoDll:
  ${If} $existing == ""
    Delete "$INSTDIR\Uninstall.exe"
  ${EndIf}
  ; An app may have loaded it already: it can be moved, not deleted.
  Rename "$INSTDIR\skey_tsf.dll" "$INSTDIR\tsf.next"
  undoApp:
  Delete "$INSTDIR\SKey.exe"
  restoreDll:
  Rename "$INSTDIR\tsf.prev.$2" "$INSTDIR\skey_tsf.dll"
  restoreApp:
  Rename "$INSTDIR\SKey.prev.$2" "$INSTDIR\SKey.exe"
  busy:
  Delete "$INSTDIR\SKey.next"
  Delete /REBOOTOK "$INSTDIR\tsf.next"
  SetRebootFlag false
  StrCpy $problem "Không thể cài bộ gõ. Hãy đóng các ứng dụng đang dùng SKey và thử lại sau khi đăng nhập lại."
  SetErrorLevel 2
  reopen:
  IfFileExists "$INSTDIR\SKey.exe" launch done
  launch:
  !insertmacro OpenSKey
  done:
  ${EnableX64FSRedirection}
  Call finishSplash
SectionEnd

Section "Uninstall"
  !insertmacro ReadLocation
  StrCpy $INSTDIR $existing
  InitPluginsDir
  SetOutPath "$PLUGINSDIR"
  File "${BIN}\skey_path.exe"
  !insertmacro CheckLocation =
  ${If} $1 != 0
    MessageBox MB_ICONSTOP "Không thể xác minh thư mục cài đặt SKey." /SD IDOK
    Abort
  ${EndIf}
  ${DisableX64FSRedirection}
  ReadRegStr $0 HKLM "${CLASS}" ""
  ${If} $0 == "$INSTDIR\skey_tsf.dll"
    ExecWait '"$SYSDIR\regsvr32.exe" /s /u "$INSTDIR\skey_tsf.dll"' $1
    IfErrors unregisterError
    IntCmp $1 0 clean unregisterError unregisterError
    unregisterError:
    MessageBox MB_ICONSTOP "Không thể hủy đăng ký bộ gõ. Hãy đổi bàn phím, đóng ứng dụng và thử lại." /SD IDOK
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
  ${EnableX64FSRedirection}
SectionEnd
