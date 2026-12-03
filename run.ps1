# RUN: REMOTE LAUNCHER (ORIGINAL ONE-LINE CAPABILITY) WITH OPTIONAL LOCAL MODE
# Remote by default: download the published executable to %TEMP%, run it, remove the temp file.
# -Local: build/use kshred.exe from this repository instead.
#
# Usage:
#   irm https://raw.githubusercontent.com/frost12W/kernel-shred/main/run.ps1 | iex
#   .\run.ps1 "D:\path\to\file-or-folder"
#   .\run.ps1 -Local "D:\path\to\file-or-folder"

$ErrorActionPreference = 'Stop'

$useLocal = $args -contains '-Local'
$targetArgs = @($args | Where-Object { $_ -ne '-Local' })

if ($useLocal) {
    $executable = Join-Path $PSScriptRoot 'kshred.exe'
    if (-not (Test-Path $executable)) {
        & (Join-Path $PSScriptRoot 'build.ps1')
    }
    & $executable @targetArgs
}
else {
    # Current remote download URL.
    $url = 'https://raw.githubusercontent.com/frost12W/kernel-shred/main/64del.exe'
    $tmp = Join-Path $env:TEMP '64del.exe'

    Invoke-WebRequest $url -OutFile $tmp
    try {
        & $tmp @targetArgs
        $code = $LASTEXITCODE
    }
    finally {
        Remove-Item $tmp -ErrorAction SilentlyContinue
    }
}
