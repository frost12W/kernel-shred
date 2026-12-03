# BUILD: COMPILE KSHRED AND TESTS WITH WORKSPACE-LOCAL TEMPORARY FILES
$ErrorActionPreference = 'Stop'

Set-Location $PSScriptRoot

$tmp = Join-Path $PSScriptRoot '.build-tmp'
New-Item -ItemType Directory -Force -Path $tmp | Out-Null
$env:TMP = $tmp
$env:TEMP = $tmp

$compiler = 'clang++'
$flags = @('-std=c++20', '-O2', '-Wall', '-Wextra')

& $compiler @flags main.cpp path_guard.cpp process_killer.cpp file_remover.cpp elevation.cpp ownership.cpp -o kshred.exe -lrstrtmgr -lshell32 -ladvapi32 -lole32
if ($LASTEXITCODE -ne 0) { throw 'Failed to build kshred.exe' }

& $compiler @flags tests/test_core.cpp path_guard.cpp process_killer.cpp elevation.cpp -o tests/test_core.exe -lrstrtmgr -lshell32 -ladvapi32 -lole32
if ($LASTEXITCODE -ne 0) { throw 'Failed to build tests/test_core.exe' }

& $compiler @flags tests/locker.cpp -o tests/locker.exe
if ($LASTEXITCODE -ne 0) { throw 'Failed to build tests/locker.exe' }

Write-Host 'Build complete: kshred.exe, tests/test_core.exe, tests/locker.exe'
