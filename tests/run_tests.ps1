# RUN TESTS: BUILD, VERIFY GUARDS, DELETE LOCKED AND EXECUTABLE FILES
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

& (Join-Path $root 'build.ps1')

$executable = Join-Path $root 'kshred.exe'
$coreTests = Join-Path $root 'tests\test_core.exe'
$locker = Join-Path $root 'tests\locker.exe'
$integration = Join-Path $root 'build\integration'
$testFlags = @('--elevated', '--no-wait')

if (Test-Path $integration) {
    Remove-Item -Recurse -Force $integration
}
New-Item -ItemType Directory -Force -Path $integration | Out-Null

$sample = Join-Path $integration 'sample.txt'
Set-Content -Path $sample -Value 'sample'
& $coreTests $sample
if ($LASTEXITCODE -ne 0) { throw 'core tests failed' }

$names = @('report.docx', 'component.jsx', 'page.tsx', 'index.html', 'main.cpp')
foreach ($name in $names) {
    Set-Content -Path (Join-Path $integration $name) -Value $name
}

$runningExe = Join-Path $integration 'app.exe'
Copy-Item -Path $locker -Destination $runningExe

$lockedFile = Join-Path $integration 'report.docx'
$lockProcess = Start-Process -FilePath $locker -ArgumentList "`"$lockedFile`"" -PassThru -WindowStyle Hidden
$exeProcess = Start-Process -FilePath $runningExe -PassThru -WindowStyle Hidden
Start-Sleep -Milliseconds 700

'y' | & $executable @testFlags $integration | Out-Host
$deleteCode = $LASTEXITCODE
if ($deleteCode -ne 0) { throw "integration delete failed with code $deleteCode" }
if (Test-Path $integration) { throw 'integration folder still exists after deletion' }

if (-not $lockProcess.HasExited) {
    Stop-Process -Id $lockProcess.Id -ErrorAction SilentlyContinue
}
if (-not $exeProcess.HasExited) {
    Stop-Process -Id $exeProcess.Id -ErrorAction SilentlyContinue
}

New-Item -ItemType Directory -Force -Path $integration | Out-Null
$cancelFile = Join-Path $integration 'cancel.txt'
Set-Content -Path $cancelFile -Value 'keep me'
'n' | & $executable @testFlags $cancelFile | Out-Host
$cancelCode = $LASTEXITCODE
if ($cancelCode -ne 4) { throw "cancel returned $cancelCode instead of 4" }
if (-not (Test-Path $cancelFile)) { throw 'cancelled deletion removed the file' }

'y' | & $executable @testFlags 'C:\Windows' | Out-Host
$guardCode = $LASTEXITCODE
if ($guardCode -ne 3) { throw "protected path returned $guardCode instead of 3" }

$folderRoot = Join-Path $integration 'deep-folder'
$nested = Join-Path $folderRoot 'nested\level2'
New-Item -ItemType Directory -Force -Path $nested | Out-Null
Set-Content -Path (Join-Path $folderRoot 'root.doc') -Value 'root'
Set-Content -Path (Join-Path $folderRoot 'nested\child.tsx') -Value 'child'
$readOnlyFile = Join-Path $nested 'leaf.html'
Set-Content -Path $readOnlyFile -Value 'leaf'
Set-ItemProperty -Path $readOnlyFile -Name IsReadOnly -Value $true

'y' | & $executable @testFlags $folderRoot | Out-Host
$folderCode = $LASTEXITCODE
if ($folderCode -ne 0) { throw "folder deletion failed with code $folderCode" }
if (Test-Path $folderRoot) { throw 'nested folder still exists after deletion' }

Remove-Item -Recurse -Force $integration
Write-Host 'all tests: OK'
