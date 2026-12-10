# Local build helper: configures with the MSVC toolchain found by vswhere and builds Release.
param([string]$Config = "Release", [string]$Target = "")
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "MSVC build tools not found" }
# CMake and Ninja: from PATH, or the Android SDK's copy
if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
  $sdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { "D:\Android_SDK" }
  $cm = Get-ChildItem "$sdk\cmake" -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending | Select-Object -First 1
  if ($cm) { $env:PATH = "$($cm.FullName)\bin;$env:PATH" }
}
$env:PATH = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer;$env:PATH"
$t = if ($Target) { "--target $Target" } else { "" }
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=$Config && cmake --build build $t"
cmd /c $cmd
exit $LASTEXITCODE
