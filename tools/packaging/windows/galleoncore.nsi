; SPDX-FileCopyrightText: 2026 Paul Woisard
; SPDX-License-Identifier: GPL-3.0-or-later
Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"
!include "WinVer.nsh"

!ifndef VERSION
!error "VERSION must be supplied"
!endif
!ifndef STAGING_DIR
!error "STAGING_DIR must be supplied"
!endif
!ifndef OUTPUT_FILE
!error "OUTPUT_FILE must be supplied"
!endif
!ifndef UNINSTALL_MANIFEST
!error "UNINSTALL_MANIFEST must be supplied"
!endif

!ifndef PAYLOAD_MANIFEST
!error "PAYLOAD_MANIFEST must be supplied"
!endif

Name "GalleonCore ${VERSION}"
OutFile "${OUTPUT_FILE}"
InstallDir "$LOCALAPPDATA\Programs\GalleonCore"
InstallDirRegKey HKCU "Software\GalleonCore\Installer" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma
SetFont "Segoe UI" 9
BrandingText "GalleonCore - Galleon Bosun"
VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=1033 "ProductName" "GalleonCore"
VIAddVersionKey /LANG=1033 "FileDescription" "GalleonCore Setup"
VIAddVersionKey /LANG=1033 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "2026 Paul Woisard"

!define MUI_ICON "${__FILEDIR__}\assets\galleon-bosun.ico"
!define MUI_UNICON "${__FILEDIR__}\assets\galleon-bosun.ico"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "${__FILEDIR__}\assets\header.bmp"
!define MUI_WELCOMEFINISHPAGE_BITMAP "${__FILEDIR__}\assets\welcome.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "${__FILEDIR__}\assets\welcome.bmp"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\galleon-bosun.exe"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${__FILEDIR__}\..\..\..\LICENSE"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_UNPAGE_FINISH
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "French"
LangString CoreLabel ${LANG_ENGLISH} "GalleonCore (required)"
LangString CoreLabel ${LANG_FRENCH} "GalleonCore (obligatoire)"
LangString DesktopLabel ${LANG_ENGLISH} "Desktop shortcut"
LangString DesktopLabel ${LANG_FRENCH} "Raccourci sur le bureau"
LangString StartupLabel ${LANG_ENGLISH} "Start galleond and Bosun when signing in"
LangString StartupLabel ${LANG_FRENCH} "Démarrer galleond et Bosun à l'ouverture de session"
LangString ThemeLabel ${LANG_ENGLISH} "GalleonCore theme"
LangString ThemeLabel ${LANG_FRENCH} "Thème GalleonCore"
LangString KeysFxLabel ${LANG_ENGLISH} "GalleonCore keyboard effect"
LangString KeysFxLabel ${LANG_FRENCH} "Effet de clavier GalleonCore"
LangString OpenLabel ${LANG_ENGLISH} "Open with Galleon Bosun"
LangString OpenLabel ${LANG_FRENCH} "Ouvrir avec Galleon Bosun"
LangString StopError ${LANG_ENGLISH} "GalleonCore could not stop cleanly. Close Bosun and galleond, then retry."
LangString StopError ${LANG_FRENCH} "GalleonCore n'a pas pu s'arrêter proprement. Fermez Bosun et galleond, puis réessayez."


Function .onInit
    ${IfNot} ${RunningX64}
        MessageBox MB_ICONSTOP "GalleonCore requires Windows x64."
        Abort
    ${EndIf}
    ${IfNot} ${AtLeastWin10}
        MessageBox MB_ICONSTOP "GalleonCore requires Windows 10 or later."
        Abort
    ${EndIf}
    SetShellVarContext current
FunctionEnd
Function un.onInit
    SetShellVarContext current
FunctionEnd

!macro StopApplications PREFIX MODE
Function ${PREFIX}StopApplications
    InitPluginsDir
    File /oname=$PLUGINSDIR\stop-galleon.ps1 "${__FILEDIR__}\stop-galleon.ps1"
    ClearErrors
    ExecWait '"$WINDIR\Sysnative\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$PLUGINSDIR\stop-galleon.ps1" -InstallDir "$INSTDIR" -Mode ${MODE}' $0
    IfErrors shutdown_failed
    ${If} $0 == 0
        Return
    ${EndIf}
shutdown_failed:
    IfSilent +2
    MessageBox MB_ICONSTOP "$(StopError)"
    SetErrorLevel 1
    Abort
FunctionEnd
!macroend
!insertmacro StopApplications "" "Prepare"
!insertmacro StopApplications "un." "Stop"

Section "$(CoreLabel)" Core
    SectionIn RO
    Call StopApplications
    SetOutPath "$INSTDIR"
    File /r "${STAGING_DIR}\*"
    File /oname=install-payload.txt "${PAYLOAD_MANIFEST}"
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    Delete "$SMSTARTUP\GalleonCore.lnk"
    Delete "$SMSTARTUP\Galleon Bosun.lnk"
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "GalleonCore"
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "GalleonBosun"
    CreateDirectory "$SMPROGRAMS\GalleonCore"
    CreateShortCut "$SMPROGRAMS\GalleonCore\Galleon Bosun.lnk" "$INSTDIR\bin\galleon-bosun.exe"
    CreateShortCut "$SMPROGRAMS\GalleonCore\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
    WriteRegStr HKCU "Software\GalleonCore\Installer" "InstallDir" "$INSTDIR"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\GalleonCore" "DisplayName" "GalleonCore"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\GalleonCore" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\GalleonCore" "Publisher" "Paul Woisard"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\GalleonCore" "DisplayIcon" "$INSTDIR\bin\galleon-bosun.exe"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\GalleonCore" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\GalleonCore" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\GalleonCore" "NoModify" 1
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\GalleonCore" "NoRepair" 1
    ; File type of .gctheme theme files, for the current user only (HKCU\Software\Classes). It gives the files
    ; a name and an icon, and an open verb: a double click starts Bosun with the file (or hands it to the Bosun that
    ; is already open), and Bosun asks before installing it. The icon is shipped with the software, not in
    ; the theme files. A repeated install or an upgrade rewrites the same values.
    File "/oname=$INSTDIR\gctheme.ico" "${__FILEDIR__}\..\..\..\bosun\icons\theme-file\gctheme.ico"
    WriteRegStr HKCU "Software\Classes\.gctheme" "" "GalleonCore.Theme"
    WriteRegStr HKCU "Software\Classes\.gctheme" "Content Type" "application/x-galleoncore-theme"
    WriteRegStr HKCU "Software\Classes\GalleonCore.Theme" "" "$(ThemeLabel)"
    WriteRegStr HKCU "Software\Classes\GalleonCore.Theme\DefaultIcon" "" "$INSTDIR\gctheme.ico"
    WriteRegStr HKCU "Software\Classes\GalleonCore.Theme\shell" "" "open"
    WriteRegStr HKCU "Software\Classes\GalleonCore.Theme\shell\open" "" "$(OpenLabel)"
    WriteRegStr HKCU "Software\Classes\GalleonCore.Theme\shell\open\command" "" '$\"$INSTDIR\bin\galleon-bosun.exe$\" $\"%1$\"'
    ; File type of .keys-fx keyboard effects, for the current user only. Unlike the theme files it has an open verb: a double click starts Bosun with the file
    ; (or hands it to the Bosun that is already open), and Bosun asks before importing it. The command line is the quoted path of Bosun and the quoted file.
    File "/oname=$INSTDIR\keys-fx.ico" "${__FILEDIR__}\..\..\..\bosun\icons\key-fx\keys-fx.ico"
    WriteRegStr HKCU "Software\Classes\.keys-fx" "" "GalleonCore.KeysFx"
    WriteRegStr HKCU "Software\Classes\.keys-fx" "Content Type" "application/x-galleoncore-keys-fx"
    WriteRegStr HKCU "Software\Classes\GalleonCore.KeysFx" "" "$(KeysFxLabel)"
    WriteRegStr HKCU "Software\Classes\GalleonCore.KeysFx\DefaultIcon" "" "$INSTDIR\keys-fx.ico"
    WriteRegStr HKCU "Software\Classes\GalleonCore.KeysFx\shell" "" "open"
    WriteRegStr HKCU "Software\Classes\GalleonCore.KeysFx\shell\open" "" "$(OpenLabel)"
    WriteRegStr HKCU "Software\Classes\GalleonCore.KeysFx\shell\open\command" "" '$\"$INSTDIR\bin\galleon-bosun.exe$\" $\"%1$\"'
    ; SHCNE_ASSOCCHANGED (0x08000000): Explorer reloads file types and icons.
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd
Section /o "$(DesktopLabel)" Desktop
    CreateShortCut "$DESKTOP\Galleon Bosun.lnk" "$INSTDIR\bin\galleon-bosun.exe"
SectionEnd
Section "$(StartupLabel)" Startup
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "GalleonCore" '$\"$INSTDIR\bin\galleond.exe$\"'
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "GalleonBosun" '$\"$INSTDIR\bin\galleon-bosun.exe$\" --minimized'
SectionEnd
Section "Uninstall"
    Call un.StopApplications
    !include "${UNINSTALL_MANIFEST}"
    Delete "$SMPROGRAMS\GalleonCore\Galleon Bosun.lnk"
    Delete "$SMPROGRAMS\GalleonCore\Uninstall.lnk"
    RMDir "$SMPROGRAMS\GalleonCore"
    Delete "$DESKTOP\Galleon Bosun.lnk"
    Delete "$SMSTARTUP\GalleonCore.lnk"
    Delete "$SMSTARTUP\Galleon Bosun.lnk"
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "GalleonCore"
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "GalleonBosun"
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\GalleonCore"
    DeleteRegKey HKCU "Software\GalleonCore\Installer"
    ; Remove only the keys written above; .gctheme is left alone if another program has taken it over since.
    ReadRegStr $0 HKCU "Software\Classes\.gctheme" ""
    ${If} $0 == "GalleonCore.Theme"
        DeleteRegKey HKCU "Software\Classes\.gctheme"
    ${EndIf}
    DeleteRegKey HKCU "Software\Classes\GalleonCore.Theme"
    Delete "$INSTDIR\gctheme.ico"
    ReadRegStr $0 HKCU "Software\Classes\.keys-fx" ""
    ${If} $0 == "GalleonCore.KeysFx"
        DeleteRegKey HKCU "Software\Classes\.keys-fx"
    ${EndIf}
    DeleteRegKey HKCU "Software\Classes\GalleonCore.KeysFx"
    Delete "$INSTDIR\keys-fx.ico"
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
    Delete "$INSTDIR\install-payload.txt"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
SectionEnd
