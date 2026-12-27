; Instalador de Payback 3 UP para Windows, por usuario: no pide permisos de administrador. Lo arma scripts/windows/paquete.sh.
Unicode true
ManifestDPIAware true
!include "MUI2.nsh"
!include "x64.nsh"
Name "Payback 3 UP"
OutFile "${SALIDA}"
InstallDir "$LOCALAPPDATA\Programs\Payback 3 UP"
InstallDirRegKey HKCU "Software\Payback 3 UP" "Carpeta"
RequestExecutionLevel user
SetCompressor /SOLID lzma
BrandingText "Payback 3 UP ${VERSION}"
!define DESINSTALAR "Software\Microsoft\Windows\CurrentVersion\Uninstall\Payback3UP"
!define MUI_ICON "${ICONO}"
!define MUI_UNICON "${ICONO}"
!define MUI_WELCOMEPAGE_TEXT "$(Bienvenida)"
!define MUI_FINISHPAGE_RUN "$INSTDIR\Payback 3 UP.exe"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Spanish"
LangString Bienvenida ${LANG_ENGLISH} "Unofficial fan project, not affiliated with Apex Designs. The game is not included: you need the APK files from your own Google Play copy of Payback 3.$\r$\n$\r$\nThe first time, your PC recompiles the game. It takes several minutes and about 3 GB of disk space."
LangString Bienvenida ${LANG_SPANISH} "Proyecto de fans no oficial, sin relación con Apex Designs. No incluye el juego: necesitas los APK de tu propia copia de Payback 3 de Google Play.$\r$\n$\r$\nLa primera vez, tu PC recompila el juego. Tarda varios minutos y usa unos 3 GB de disco."
LangString Solo64 ${LANG_ENGLISH} "Payback 3 UP needs 64-bit Windows 10 or 11."
LangString Solo64 ${LANG_SPANISH} "Payback 3 UP necesita Windows 10 u 11 de 64 bits."
LangString Datos ${LANG_ENGLISH} "Also delete the prepared game, the caches and your SAVED GAMES?"
LangString Datos ${LANG_SPANISH} "¿Borrar también el juego preparado, las cachés y tus PARTIDAS?"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "$(Solo64)"
    Abort
  ${EndIf}
FunctionEnd

Section
  SetOutPath "$INSTDIR"
  ; Restos de la versión anterior: solo las carpetas que pone este instalador.
  RMDir /r "$INSTDIR\motor"
  RMDir /r "$INSTDIR\python"
  RMDir /r "$INSTDIR\licencias"
  File /r "${ORIGEN}\*.*"
  WriteUninstaller "$INSTDIR\Desinstalar.exe"
  WriteRegStr HKCU "Software\Payback 3 UP" "Carpeta" "$INSTDIR"
  WriteRegStr HKCU "${DESINSTALAR}" "DisplayName" "Payback 3 UP"
  WriteRegStr HKCU "${DESINSTALAR}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${DESINSTALAR}" "DisplayIcon" "$INSTDIR\Payback 3 UP.exe"
  WriteRegStr HKCU "${DESINSTALAR}" "UninstallString" '"$INSTDIR\Desinstalar.exe"'
  WriteRegDWORD HKCU "${DESINSTALAR}" "NoModify" 1
  WriteRegDWORD HKCU "${DESINSTALAR}" "NoRepair" 1
  CreateShortcut "$SMPROGRAMS\Payback 3 UP.lnk" "$INSTDIR\Payback 3 UP.exe"
  CreateShortcut "$DESKTOP\Payback 3 UP.lnk" "$INSTDIR\Payback 3 UP.exe"
SectionEnd

Section "Uninstall"
  Delete "$SMPROGRAMS\Payback 3 UP.lnk"
  Delete "$DESKTOP\Payback 3 UP.lnk"
  RMDir /r "$INSTDIR\motor"
  RMDir /r "$INSTDIR\python"
  RMDir /r "$INSTDIR\licencias"
  Delete "$INSTDIR\platforms\qwindows.dll"
  RMDir "$INSTDIR\platforms"
  ; Uno a uno: la carpeta la elige el usuario y puede tener cosas suyas.
  Delete "$INSTDIR\Qt6Core.dll"
  Delete "$INSTDIR\Qt6Gui.dll"
  Delete "$INSTDIR\Qt6Widgets.dll"
  Delete "$INSTDIR\libc++.dll"
  Delete "$INSTDIR\libunwind.dll"
  Delete "$INSTDIR\README.md"
  Delete "$INSTDIR\LEGAL.md"
  Delete "$INSTDIR\Payback 3 UP.exe"
  Delete "$INSTDIR\Desinstalar.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${DESINSTALAR}"
  DeleteRegKey HKCU "Software\Payback 3 UP"
  MessageBox MB_YESNO|MB_DEFBUTTON2|MB_ICONEXCLAMATION "$(Datos)" /SD IDNO IDNO +2
    RMDir /r "$LOCALAPPDATA\payback3-up"
SectionEnd
