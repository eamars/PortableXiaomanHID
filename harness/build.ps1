# Builds the harness for this computer into harness/build/harness.exe (MSVC, with ESP-IDF's CMake and Ninja).
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$vcvars = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
$tools = 'C:\workspace\esp\tools'
$cmake = (Get-ChildItem "$tools\cmake" -Recurse -Filter cmake.exe | Select-Object -First 1).FullName
$ninja = (Get-ChildItem "$tools\ninja" -Recurse -Filter ninja.exe | Select-Object -First 1).FullName
cmd /c "call `"$vcvars`" >nul && `"$cmake`" -S `"$here`" -B `"$here\build`" -G Ninja -DCMAKE_MAKE_PROGRAM=`"$ninja`" -DCMAKE_BUILD_TYPE=RelWithDebInfo >nul && `"$cmake`" --build `"$here\build`""
exit $LASTEXITCODE
