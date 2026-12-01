param(
    [Parameter(Mandatory = $true)]
    [string]$Thumbprint,
    [string]$TimestampUrl = "http://timestamp.digicert.com",
    [switch]$Machine
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

$signtool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Filter signtool.exe -Recurse |
    Where-Object { $_.FullName -like '*\x64\signtool.exe' } |
    Sort-Object FullName -Descending |
    Select-Object -First 1
if (-not $signtool) { throw "signtool.exe not found under Windows Kits\10\bin." }

$iscc = Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe"
if (-not (Test-Path $iscc)) {
    $iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
}
if (-not (Test-Path $iscc)) { throw "ISCC.exe not found." }

$exe = Join-Path $root "build\Release\DesktopSecretary.exe"
if (-not (Test-Path $exe)) { throw "Build the Release app first: $exe" }

$storeArgs = @()
if ($Machine) { $storeArgs += "/sm" }

& $signtool.FullName sign /sha1 $Thumbprint @storeArgs /fd SHA256 /tr $TimestampUrl /td SHA256 $exe
if ($LASTEXITCODE -ne 0) { throw "Signing the app failed." }

& $iscc (Join-Path $root "installer\DesktopSecretary.iss")
if ($LASTEXITCODE -ne 0) { throw "Installer build failed." }

$setup = Get-ChildItem (Join-Path $root "dist") -Filter "DesktopSecretary-Setup-*.exe" |
    Sort-Object LastWriteTime -Descending |
    Select-Object -First 1
if (-not $setup) { throw "Setup executable not found in dist." }

& $signtool.FullName sign /sha1 $Thumbprint @storeArgs /fd SHA256 /tr $TimestampUrl /td SHA256 $setup.FullName
if ($LASTEXITCODE -ne 0) { throw "Signing the installer failed." }

& $signtool.FullName verify /pa /v $exe
& $signtool.FullName verify /pa /v $setup.FullName
"signed $exe"
"signed $($setup.FullName)"
