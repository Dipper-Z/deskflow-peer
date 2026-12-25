; Peer-only installer. It never starts a Peer session during installation.
; Inputs are the explicit bundle produced by scripts/build-windows.sh.
;
; Set absolute DESKFLOW_DIST and DESKFLOW_REPO paths before running makensis.
; Optional DESKFLOW_OUTFILE overrides the default
;   <repo>/dist-peer/DeskflowPeer-win64-setup.exe
; The legacy root DeskflowPeer-setup.exe is not overwritten.

!define APPNAME "Deskflow Peer"
!define APP_ID "DeskflowPeer"
!define COMPANYNAME "Deskflow Peer Contributors"
!define DESCRIPTION "Keyboard and mouse sharing with a lightweight browser control panel"
!ifndef PEER_VERSION
  !define PEER_VERSION "1.27.0.9999"
!endif

!define DIST "$%DESKFLOW_DIST%"
!define REPO "$%DESKFLOW_REPO%"
!if "${DIST}" == ""
  !error "Set DESKFLOW_DIST to the absolute peer bundle directory."
!endif
!if "${REPO}" == ""
  !error "Set DESKFLOW_REPO to the absolute source repository directory."
!endif
!if /FileExists "${DIST}/deskflow-peer.exe"
!else
  !error "DESKFLOW_DIST must contain deskflow-peer.exe (not deskflow-core.exe)."
!endif
!if /FileExists "${DIST}/deskflow-peer-ui.exe"
!else
  !error "DESKFLOW_DIST must contain deskflow-peer-ui.exe."
!endif
!if /FileExists "${REPO}/LICENSE"
!else
  !error "DESKFLOW_REPO must contain LICENSE."
!endif
; All required File inputs below are fatal if missing, including the imported
; -x64 OpenSSL DLL names, Qt plugins, and application translations.
!define OUTPUT "$%DESKFLOW_OUTFILE%"
!if "${OUTPUT}" == ""
  !undef OUTPUT
  !define OUTPUT "${REPO}/dist-peer/DeskflowPeer-win64-setup.exe"
!endif

RequestExecutionLevel admin
InstallDir "$PROGRAMFILES64\${APP_ID}"
Name "${APPNAME} ${PEER_VERSION}"
BrandingText "${APPNAME}"
OutFile "${OUTPUT}"

!include "MUI2.nsh"

!define MUI_ABORTWARNING
!define MUI_ICON "${NSISDIR}\Contrib\Graphics\Icons\modern-install.ico"
!define MUI_UNICON "${NSISDIR}\Contrib\Graphics\Icons\modern-uninstall.ico"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_BITMAP "${NSISDIR}\Contrib\Graphics\Header\orange.bmp"
!define MUI_WELCOMEFINISHPAGE_BITMAP "${NSISDIR}\Contrib\Graphics\Wizard\orange.bmp"
!define MUI_FINISHPAGE_TEXT "Deskflow Peer has been installed but is not running.$\r$\n$\r$\nLaunch Deskflow Peer Control from the Start menu to open the lightweight local web interface. It starts a Peer session only when you choose to connect.$\r$\n$\r$\nNo service, PATH change or autostart entry was installed. See PEER_MODE.md for CLI options."

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${REPO}/LICENSE"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "Deskflow Peer (required)"
  SectionIn RO
  SetRegView 64

  ; Do not copy shared runtime files over an existing regular Deskflow install,
  ; even if a different installation directory was selected manually or /S.
  IfFileExists "$INSTDIR\deskflow.exe" regular_deskflow_directory
  IfFileExists "$INSTDIR\deskflow-core.exe" regular_deskflow_directory
  IfFileExists "$INSTDIR\deskflow-daemon.exe" regular_deskflow_directory
  Goto install_peer
regular_deskflow_directory:
  MessageBox MB_OK|MB_ICONSTOP "Choose a separate DeskflowPeer directory, not an existing Deskflow installation."
  Abort
install_peer:
  SetOutPath "$INSTDIR"
  File "${DIST}/deskflow-peer.exe"
  File "${DIST}/deskflow-peer-ui.exe"
  File "${DIST}/Qt6Core.dll"
  File "${DIST}/Qt6Network.dll"
  File "${DIST}/Qt6Gui.dll"
  File "${DIST}/Qt6Widgets.dll"
  File "${DIST}/libssl-3-x64.dll"
  File "${DIST}/libcrypto-3-x64.dll"
  File "${DIST}/libgcc_s_seh-1.dll"
  File "${DIST}/libstdc++-6.dll"
  File "${DIST}/libwinpthread-1.dll"
  File /nonfatal "${DIST}/libssl-3.dll"
  File /nonfatal "${DIST}/libcrypto-3.dll"
  File "${DIST}/qt.conf"
  File "${DIST}/LICENSE"
  File "${DIST}/LICENSE_EXCEPTION"
  File "${DIST}/PEER_MODE.md"
  File "${DIST}/ACKNOWLEDGEMENTS.md"
  SetOutPath "$INSTDIR\LICENSES"
  File "${REPO}/LICENSES/*.txt"
  SetOutPath "$INSTDIR"

  CreateDirectory "$SMPROGRAMS\Deskflow Peer"
  CreateShortCut "$SMPROGRAMS\Deskflow Peer\Deskflow Peer Control.lnk" "$INSTDIR\deskflow-peer-ui.exe"

  SetOutPath "$INSTDIR\platforms"
  File "${DIST}/platforms/qwindows.dll"
  SetOutPath "$INSTDIR\tls"
  File "${DIST}/tls/qopensslbackend.dll"
  File "${DIST}/tls/qcertonlybackend.dll"
  SetOutPath "$INSTDIR\translations"
  File "${DIST}/translations/*.qm"
  SetOutPath "$INSTDIR"

  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_ID}" "DisplayName" "${APPNAME}"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_ID}" "UninstallString" "$\"$INSTDIR\uninstall.exe$\""
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_ID}" "QuietUninstallString" "$\"$INSTDIR\uninstall.exe$\" /S"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_ID}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_ID}" "Publisher" "${COMPANYNAME}"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_ID}" "DisplayVersion" "${PEER_VERSION}"
  WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_ID}" "NoModify" 1
  WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_ID}" "NoRepair" 1

  ; Installer-time actions only, restricted to this application and peer port.
  ; Never create or remove a legacy Deskflow rule, service, PATH or startup item.
  ExecWait '"$SYSDIR\netsh.exe" advfirewall firewall delete rule name="${APP_ID} TCP 24801" program="$INSTDIR\deskflow-peer.exe" protocol=TCP localport=24801'
  ExecWait '"$SYSDIR\netsh.exe" advfirewall firewall add rule name="${APP_ID} TCP 24801" dir=in action=allow protocol=TCP localport=24801 program="$INSTDIR\deskflow-peer.exe" enable=yes'
  WriteUninstaller "$INSTDIR\uninstall.exe"
SectionEnd

Section "Uninstall"
  SetRegView 64
  ExecWait '"$SYSDIR\netsh.exe" advfirewall firewall delete rule name="${APP_ID} TCP 24801" program="$INSTDIR\deskflow-peer.exe" protocol=TCP localport=24801'

  Delete "$INSTDIR\deskflow-peer.exe"
  Delete "$INSTDIR\deskflow-peer-ui.exe"
  Delete "$SMPROGRAMS\Deskflow Peer\Deskflow Peer Control.lnk"
  RMDir "$SMPROGRAMS\Deskflow Peer"
  Delete "$INSTDIR\Qt6Core.dll"
  Delete "$INSTDIR\Qt6Network.dll"
  Delete "$INSTDIR\Qt6Gui.dll"
  Delete "$INSTDIR\Qt6Widgets.dll"
  Delete "$INSTDIR\Qt6DBus.dll"
  Delete "$INSTDIR\libssl-3-x64.dll"
  Delete "$INSTDIR\libcrypto-3-x64.dll"
  Delete "$INSTDIR\libssl-3.dll"
  Delete "$INSTDIR\libcrypto-3.dll"
  Delete "$INSTDIR\libgcc_s_seh-1.dll"
  Delete "$INSTDIR\libstdc++-6.dll"
  Delete "$INSTDIR\libwinpthread-1.dll"
  Delete "$INSTDIR\d3dcompiler_47.dll"
  Delete "$INSTDIR\opengl32sw.dll"
  Delete "$INSTDIR\qt.conf"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\LICENSE_EXCEPTION"
  Delete "$INSTDIR\PEER_MODE.md"
  Delete "$INSTDIR\ACKNOWLEDGEMENTS.md"
  Delete "$INSTDIR\LICENSES\GPL-2.0-only.txt"
  Delete "$INSTDIR\LICENSES\LGPL-2.1-only.txt"
  Delete "$INSTDIR\LICENSES\LicenseRef-OpenSSL-Exception.txt"
  Delete "$INSTDIR\LICENSES\MIT.txt"
  Delete "$INSTDIR\LICENSES\Apache-2.0.txt"
  Delete "$INSTDIR\LICENSES\GPL-3.0-only.txt"
  Delete "$INSTDIR\LICENSES\LGPL-3.0-only.txt"
  Delete "$INSTDIR\LICENSES\GCC-exception-3.1.txt"
  Delete "$INSTDIR\LICENSES\LicenseRef-MinGW-notices.txt"
  RMDir "$INSTDIR\LICENSES"
  Delete "$INSTDIR\platforms\qwindows.dll"
  RMDir "$INSTDIR\platforms"
  Delete "$INSTDIR\tls\qopensslbackend.dll"
  Delete "$INSTDIR\tls\qcertonlybackend.dll"
  RMDir "$INSTDIR\tls"
  Delete "$INSTDIR\translations\*.qm"
  RMDir "$INSTDIR\translations"
  Delete "$INSTDIR\uninstall.exe"
  ; Nonrecursive removal preserves any user-created profiles or certificates.
  RMDir "$INSTDIR"
  DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_ID}"
SectionEnd
