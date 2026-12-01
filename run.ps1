# RUN: LAUNCH THE LOCALLY BUILT KSHRED BINARY WITHOUT DOWNLOADING ANYTHING
param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$TargetArgs
)

$ErrorActionPreference = 'Stop'

$executable = Join-Path $PSScriptRoot 'kshred.exe'
if (-not (Test-Path $executable)) {
    & (Join-Path $PSScriptRoot 'build.ps1')
}

& $executable @TargetArgs
exit $LASTEXITCODE
