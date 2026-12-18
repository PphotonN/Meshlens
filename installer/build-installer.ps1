# Builds dist\installer\Meshlens-Setup-<version>.exe: one file with everything in it.
#   1. builds Meshlens.exe and MeshlensThumb.dll (Release, static CRT) with CMake
#   2. compiles installer\Setup.cs as Uninstall.exe and packs the program into payload.zip
#   3. compiles installer\Setup.cs again as Setup, embedding payload.zip, the version and the icon
# Needs Visual Studio 2022 with C++ (and CMake, or Python to get it). The C# compiler ships with Windows.
# Temporary files go to obj\installer and are removed.
param([switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$work = Join-Path $root 'obj\installer'
$out = Join-Path $root 'dist\installer'

$cmakeLists = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
if ($cmakeLists -notmatch 'project\(Meshlens VERSION ([0-9]+\.[0-9]+\.[0-9]+)') { throw 'No project(Meshlens VERSION x.y.z) in CMakeLists.txt' }
$version = $Matches[1]

if (-not $SkipBuild) {
    Write-Host "Building Meshlens $version..."
    & (Join-Path $root 'build.ps1')
}
$bin = Join-Path $root 'build\Release'
foreach ($f in 'Meshlens.exe', 'MeshlensThumb.dll') {
    if (-not (Test-Path (Join-Path $bin $f))) { throw "Missing $bin\$f" }
}

if (Test-Path $work) { Remove-Item -Recurse -Force $work }
New-Item -ItemType Directory -Force $work, $out | Out-Null
$app = Join-Path $work 'app'
New-Item -ItemType Directory -Force $app | Out-Null
Copy-Item (Join-Path $bin 'Meshlens.exe'), (Join-Path $bin 'MeshlensThumb.dll') $app
Copy-Item (Join-Path $root 'LICENSE') (Join-Path $app 'LICENSE.txt')
Copy-Item (Join-Path $root 'THIRD-PARTY-NOTICES.txt') $app

$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$fx = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
$icon = Join-Path $root 'src\viewer\app.ico'
$common = @('/nologo', '/target:winexe', '/optimize+', '/platform:anycpu',
    "/win32icon:$icon", "/win32manifest:$(Join-Path $PSScriptRoot 'setup.manifest')",
    "/reference:$fx\System.IO.Compression.dll", "/reference:$fx\System.IO.Compression.FileSystem.dll",
    '/reference:System.Windows.Forms.dll', '/reference:System.Drawing.dll')

Write-Host 'Compiling Uninstall...'
& $csc @common '/define:UNINSTALLER' "/out:$(Join-Path $app 'Uninstall.exe')" (Join-Path $PSScriptRoot 'Setup.cs')
if ($LASTEXITCODE) { throw 'Uninstall did not compile' }

Write-Host 'Packing...'
$payload = Join-Path $work 'payload.zip'
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($app, $payload, [IO.Compression.CompressionLevel]::Optimal, $false)
Set-Content -Path (Join-Path $work 'version.txt') -Value $version -NoNewline -Encoding ascii

Write-Host 'Compiling Setup...'
$setup = Join-Path $out "Meshlens-Setup-$version.exe"
& $csc @common "/out:$setup" "/resource:$payload,payload.zip" "/resource:$(Join-Path $work 'version.txt'),version.txt" (Join-Path $PSScriptRoot 'Setup.cs')
if ($LASTEXITCODE) { throw 'Setup did not compile' }

Remove-Item -Recurse -Force $work
$hash = (Get-FileHash $setup -Algorithm SHA256).Hash.ToLower()
Set-Content -Path "$setup.sha256" -Value "$hash  $(Split-Path -Leaf $setup)" -Encoding ascii
$mb = [math]::Round((Get-Item $setup).Length / 1MB, 1)
Write-Host "Done: $setup ($mb MB)"
Write-Host "SHA-256: $hash"
