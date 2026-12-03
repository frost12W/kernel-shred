# RUN TESTS: BUILD, VERIFY GUARDS, DELETE LOCKED AND EXECUTABLE FOLDERS
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

& (Join-Path $root 'build.ps1')

$executable = Join-Path $root 'kshred.exe'
$coreTests = Join-Path $root 'tests\test_core.exe'
$locker = Join-Path $root 'tests\locker.exe'
$integration = Join-Path $root 'build\integration folder'
$testFlags = @('--elevated', '--no-wait')

if (Test-Path $integration) {
    Remove-Item -Recurse -Force $integration
}
New-Item -ItemType Directory -Force -Path $integration | Out-Null

$sampleFolder = Join-Path $integration 'sample folder'
New-Item -ItemType Directory -Force -Path $sampleFolder | Out-Null
$spaceFile = Join-Path $sampleFolder 'file with space.txt'
Set-Content -Path $spaceFile -Value 'sample'

$plainFolder = Join-Path $integration 'plain_folder'
New-Item -ItemType Directory -Force -Path $plainFolder | Out-Null
$plainFile = Join-Path $integration 'plainfile.txt'
Set-Content -Path $plainFile -Value 'plain'

& $coreTests $sampleFolder $spaceFile $plainFolder $plainFile
if ($LASTEXITCODE -ne 0) { throw 'core tests failed' }

'y' | & $executable @testFlags $plainFile | Out-Null
if ($LASTEXITCODE -ne 0) { throw "single file deletion failed with code $LASTEXITCODE" }
if (Test-Path $plainFile) { throw 'single file still exists' }

$markedFile = Join-Path $integration 'file-name_file+1.txt'
Set-Content -Path $markedFile -Value 'marked'
'y' | & $executable @testFlags $markedFile | Out-Null
if ($LASTEXITCODE -ne 0) { throw "marked file deletion failed with code $LASTEXITCODE" }
if (Test-Path $markedFile) { throw 'marked file still exists' }

'y' | & $executable @testFlags $plainFolder | Out-Null
if ($LASTEXITCODE -ne 0) { throw "plain folder deletion failed with code $LASTEXITCODE" }
if (Test-Path $plainFolder) { throw 'plain folder still exists' }

'y' | & $executable @testFlags $spaceFile | Out-Null
if ($LASTEXITCODE -ne 0) { throw "spaced file deletion failed with code $LASTEXITCODE" }
if (Test-Path $spaceFile) { throw 'spaced file still exists' }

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
$cancelFolder = Join-Path $integration 'cancel folder'
New-Item -ItemType Directory -Force -Path $cancelFolder | Out-Null
Set-Content -Path (Join-Path $cancelFolder 'keep.txt') -Value 'keep me'
'n' | & $executable @testFlags $cancelFolder | Out-Host
$cancelCode = $LASTEXITCODE
if ($cancelCode -ne 4) { throw "cancel returned $cancelCode instead of 4" }
if (-not (Test-Path $cancelFolder)) { throw 'cancelled deletion removed the folder' }

'y' | & $executable @testFlags 'C:\Windows' | Out-Host
$guardCode = $LASTEXITCODE
if ($guardCode -ne 3) { throw "protected path returned $guardCode instead of 3" }

$folderRoot = Join-Path $integration 'deep-folder_2'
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

$protectedFile = Join-Path $integration 'acl-protected.txt'
Set-Content -Path $protectedFile -Value 'protected'
& "$env:SystemRoot\System32\icacls.exe" $protectedFile /inheritance:r /grant:r '*S-1-5-32-545:(RX)' /c | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'failed to restrict test file ACL' }

'y' | & $executable @testFlags $protectedFile | Out-Null
if ($LASTEXITCODE -ne 1) { throw "ACL test without ownership returned $LASTEXITCODE instead of 1" }
if (-not (Test-Path $protectedFile)) { throw 'ACL test file was deleted without --take-ownership' }

'y' | & $executable @testFlags '--take-ownership' $protectedFile | Out-Host
if ($LASTEXITCODE -ne 0) { throw "ACL deletion with --take-ownership failed with code $LASTEXITCODE" }
if (Test-Path $protectedFile) { throw 'ACL test file still exists after --take-ownership' }

Remove-Item -Recurse -Force $integration
Write-Host 'all tests: OK'
