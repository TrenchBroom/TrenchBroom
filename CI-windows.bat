REM Check versions
qmake -v
cmake --version
ninja --version
pandoc --version
IF %ERRORLEVEL% NEQ 0 GOTO ERROR


IF EXIST cmakebuild rmdir /s /q cmakebuild
mkdir cmakebuild
cd cmakebuild

REM Treat warnings as errors
REM Don't pass -DCMAKE_CXX_FLAGS="/WX" on the cmake command line; doing so wipes out necessary cmake-provided defaults such as "/EHsc"
set CXXFLAGS="/WX"

REM Run the UI tests with real windows. They run offscreen by default.
set QT_QPA_PLATFORM=windows

call "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat" x64
if not defined TB_ENABLE_LTO set TB_ENABLE_LTO=0
if not defined TB_ENABLE_STDLIB_HARDENING set TB_ENABLE_STDLIB_HARDENING=0
cmake .. -GNinja -DCMAKE_PREFIX_PATH="%QT_ROOT_DIR%" -DCMAKE_BUILD_TYPE=Release -DTB_ENABLE_PCH=0 -DTB_ENABLE_CCACHE=1 -DTB_ENABLE_LTO=%TB_ENABLE_LTO% -DTB_ENABLE_STDLIB_HARDENING=%TB_ENABLE_STDLIB_HARDENING% -DTB_SERIALIZE_UI_TESTS=1

IF %ERRORLEVEL% NEQ 0 GOTO ERROR

cmake --build . --config Release --parallel

IF %ERRORLEVEL% NEQ 0 GOTO ERROR

set BUILD_DIR="%cd%"
ctest --test-dir "%BUILD_DIR%" --output-on-failure -j
IF %ERRORLEVEL% NEQ 0 GOTO ERROR

"C:\Program Files\CMake\bin\cpack.exe"

IF %ERRORLEVEL% NEQ 0 GOTO ERROR

call generate_checksum.bat

GOTO END

:ERROR

echo "Building TrenchBroom failed"
exit /b 1

:END
