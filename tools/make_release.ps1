# Baut alles fuer einen Release in den Ordner dist\ – laedt NICHTS hoch.
#
#   dist\ChessEngine-<Version>-win64.zip    (Windows; baut GitHub beim Tag auch selbst)
#   dist\ChessEngine-<Version>-android.apk  (Android; immer hier bauen, siehe docs/UPDATES.md)
#
# Aufruf aus dem Projektordner:  powershell -ExecutionPolicy Bypass -File tools\make_release.ps1

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$version = (Get-Content VERSION -First 1).Trim()
Write-Host "Version $version"
New-Item -ItemType Directory -Force dist | Out-Null

cmake -S . -B build -A x64 | Out-Null
cmake --build build --config Release --parallel
& build\Release\chess_tests.exe
if ($LASTEXITCODE -ne 0) { throw 'Kern-Tests fehlgeschlagen' }
& build\Release\chess_ui_tests.exe
if ($LASTEXITCODE -ne 0) { throw 'Oberflaechen-Tests fehlgeschlagen' }
cmake --build build --config Release --target package
Copy-Item "build\ChessEngine-$version-win64.zip" "dist\ChessEngine-$version-win64.zip" -Force

Push-Location android
.\gradlew.bat assembleDebug
Pop-Location
Copy-Item android\app\build\outputs\apk\debug\app-debug.apk "dist\ChessEngine-$version-android.apk" -Force

Write-Host ""
Write-Host "Fertig in dist\:"
Get-ChildItem dist\*$version* | ForEach-Object { Write-Host ("  " + $_.Name + "  " + [math]::Round($_.Length / 1MB, 1) + " MB") }
