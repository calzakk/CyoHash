@echo off
setlocal
if "%~1"=="" (
    echo Usage: %~nx0 path-to-new-test-directory
    exit /b 2
)
set "testdir=%~f1"
if exist "%testdir%" (
    echo Test directory must be new.
    exit /b 2
)
set "src=%~dp0..\source"
mkdir "%testdir%\tree" || exit /b 1
mklink /J "%testdir%\tree\loop" "%testdir%\tree"
if errorlevel 1 echo Could not create the local junction. The tests will try an existing Windows junction.
pushd "%testdir%" || exit /b 1
cl /nologo /EHsc /std:c++14 /DUNICODE /D_UNICODE /I"%src%" "%~dp0FolderScanTests.cpp" "%src%\FolderScan.cpp" "%src%\Hasher.cpp" "%src%\PdfReport.cpp" "%src%\cyoencode\CyoEncode.c" /Fe:FolderScanTests.exe /link advapi32.lib shlwapi.lib user32.lib || exit /b 1
FolderScanTests.exe "%testdir%"
set "test_status=%errorlevel%"
popd
exit /b %test_status%
