# build.ps1
$env:Path = "D:\QT5.15.2\Tools\mingw810_64\bin;D:\QT5.15.2\5.15.2\mingw81_64\bin;" + $env:Path
if (!(Test-Path "build")) { New-Item -ItemType Directory -Path "build" }
cd build
qmake ..\ECUTestTool.pro
mingw32-make -j4
Write-Host "Build Finished! Check the build/release folder." -ForegroundColor Cyan