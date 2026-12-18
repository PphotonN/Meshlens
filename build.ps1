# Builds Meshlens (Release) into build\Release: Meshlens.exe, MeshlensThumb.dll, MeshlensThumbTest.exe.
# Needs Visual Studio 2022 or newer with "Desktop development with C++". CMake is taken from PATH, from
# Visual Studio, or (last resort) installed with pip into .venv. Libraries are downloaded on the first run.
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$cmake = (Get-Command cmake.exe -ErrorAction SilentlyContinue | Where-Object { $_.Source -notmatch 'msys|devkitPro' } | Select-Object -First 1).Source
if (-not $cmake) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        $c = Join-Path "$vs" 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
        if ($vs -and (Test-Path $c)) { $cmake = $c }
    }
}
if (-not $cmake) {
    $venv = Join-Path $PSScriptRoot '.venv'
    if (-not (Test-Path "$venv\Scripts\cmake.exe")) {
        python -m venv $venv
        & "$venv\Scripts\python.exe" -m pip install -q cmake
    }
    $cmake = "$venv\Scripts\cmake.exe"
}
# no -G: CMake takes the newest Visual Studio it finds (2022, 2026, ...); an existing build keeps its own
& $cmake -S . -B build -A x64
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }
& $cmake --build build --config Release --target Meshlens MeshlensThumb MeshlensThumbTest -- /m /v:minimal /nologo
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
Write-Host 'Built: build\Release' -ForegroundColor Green
