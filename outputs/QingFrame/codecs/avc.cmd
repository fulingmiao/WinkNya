@echo off
setlocal
call "%~dp0env.cmd" || exit /b 1
set "PYTHONPATH=%CD%\meson-tools"
set "CL=/D_WIN32_WINNT=0x0601 /DWINVER=0x0601 /Gy /Gw"
py -m mesonbuild.mesonmain setup --buildtype release --default-library static -Db_vscrt=mt -Dtests=disabled --wrap-mode=nodownload --prefix="%prefix%" avc openh264-2.7.0 >avc.log 2>&1 || exit /b 1
ninja -C avc -j 4 install >>avc.log 2>&1 || exit /b 2
if exist "%prefix%\lib\libopenh264.a" copy /Y "%prefix%\lib\libopenh264.a" "%prefix%\lib\openh264.lib" >nul || exit /b 3
if not exist "%prefix%\lib\openh264.lib" exit /b 4
if not exist "%prefix%\include\wels\codec_api.h" exit /b 5
exit /b 0
