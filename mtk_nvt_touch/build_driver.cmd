@echo off
setlocal enabledelayedexpansion

set "WDK_VER=10.0.26100.0"
set "KIT=C:\Program Files (x86)\Windows Kits\10"
set "VC_VER="
for /f "delims=" %%V in ('dir /b /ad "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC" 2^>nul') do set "VC_VER=%%V"
set "MSVC=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\%VC_VER%"

if not exist "%KIT%\Include\%WDK_VER%\shared\vhf.h" (
  echo [ERROR] WDK %WDK_VER% not found ^(missing shared\vhf.h^).
  echo Install Windows Driver Kit %WDK_VER% first.
  exit /b 1
)
if not exist "%MSVC%\bin\Hostx64\arm64\cl.exe" (
  echo [ERROR] MSVC ARM64 cross-compiler not found.
  echo In Visual Studio Installer, add: "MSVC v14x ARM64/ARM64EC build tools".
  exit /b 1
)

set "OUT=%~dp0out"
if not exist "%OUT%" mkdir "%OUT%"
copy /y "%~dp0mtk_nvt_touch.inf" "%OUT%\" >nul
copy /y "%~dp0..\tp_fw\nvt_hlt.bin" "%OUT%\" >nul

echo ==^> Compiling mtk_nvt_touch.c ^(ARM64 kernel mode^)...
"%MSVC%\bin\Hostx64\arm64\cl.exe" /nologo /c /O2 /W3 /WX- /Zi /kernel /GS- /D_ARM64_ /DARM64 /D_WIN64 ^
  /DNDIS_WDM=0 /DKMDF_VERSION_MAJOR=1 /DKMDF_VERSION_MINOR=15 ^
  /I"%KIT%\Include\%WDK_VER%\km" ^
  /I"%KIT%\Include\%WDK_VER%\km\crt" ^
  /I"%KIT%\Include\%WDK_VER%\shared" ^
  /I"%KIT%\Include\wdf\kmdf\1.15" ^
  /Fo"%OUT%\mtk_nvt_touch.obj" ^
  "%~dp0mtk_nvt_touch.c" || exit /b 1

echo ==^> Linking mtk_nvt_touch.sys ^(ARM64^)...
"%MSVC%\bin\Hostx64\arm64\link.exe" /nologo /DRIVER /SUBSYSTEM:NATIVE,10.00 /MACHINE:ARM64 ^
  /ENTRY:FxDriverEntry /NODEFAULTLIB /INTEGRITYCHECK ^
  /OUT:"%OUT%\mtk_nvt_touch.sys" ^
  "%OUT%\mtk_nvt_touch.obj" ^
  "%KIT%\Lib\%WDK_VER%\km\arm64\ntoskrnl.lib" ^
  "%KIT%\Lib\%WDK_VER%\km\arm64\hal.lib" ^
  "%KIT%\Lib\%WDK_VER%\km\arm64\wmilib.lib" ^
  "%KIT%\Lib\%WDK_VER%\km\arm64\vhfkm.lib" ^
  "%KIT%\Lib\wdf\kmdf\arm64\1.15\WdfDriverEntry.lib" ^
  "%KIT%\Lib\wdf\kmdf\arm64\1.15\WdfLdr.lib" || exit /b 1

echo ==^> Generating catalog mtk_nvt_touch.cat...
"%KIT%\bin\%WDK_VER%\x86\Inf2Cat.exe" /driver:"%OUT%" /os:10_GE_ARM64 || exit /b 1

echo ==^> Signing with local test certificate ^(if present or auto-created^)...
powershell -NoProfile -Command ^
  "$c = Get-ChildItem Cert:\CurrentUser\My -CodeSigningCert | Where-Object { $_.Subject -eq 'CN=OppoA31WoATest' } | Select-Object -First 1; " ^
  "if (-not $c) { $c = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=OppoA31WoATest' -CertStoreLocation Cert:\CurrentUser\My }; " ^
  "& '%KIT%\bin\%WDK_VER%\x64\signtool.exe' sign /fd sha256 /s My /n OppoA31WoATest '%OUT%\mtk_nvt_touch.sys' '%OUT%\mtk_nvt_touch.cat'" || exit /b 1

echo ==^> SUCCESS! Output in %OUT%\
dir "%OUT%"
