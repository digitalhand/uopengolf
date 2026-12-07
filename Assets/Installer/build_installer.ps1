# SPDX-License-Identifier: MIT
# Builds UOpenGolf-<version>-Windows-x64-Setup.exe from a packaged game folder with Inno Setup 6.
# Used by the Package Windows workflow; locally, after `ue.ps1 Package`:
#   powershell -File Assets\Installer\build_installer.ps1 -PackageDir Packaged\Windows -Version 0.0.x -OutputDir Packaged\dist
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$PackageDir,
    [Parameter(Mandatory = $true)][string]$Version,
    [Parameter(Mandatory = $true)][string]$OutputDir,
    # ISCC.exe; found under Program Files or the per-user install (winget install JRSoftware.InnoSetup) when omitted.
    [string]$Iscc
)

$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^(\d+)\.(\d+)\.(\d+)(-[0-9A-Za-z.-]+)?$') { throw "Version $Version is not MAJOR.MINOR.PATCH[-prerelease]." }
$numeric = "$($Matches[1]).$($Matches[2]).$($Matches[3]).0"

if (-not $Iscc) {
    $candidates = @(
        (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
        (Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe'),
        (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe')
    )
    $Iscc = $candidates | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -First 1
    if (-not $Iscc) { $Iscc = (Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source }
}
if (-not $Iscc -or -not (Test-Path -LiteralPath $Iscc)) { throw 'Inno Setup 6 not found. Install it with: winget install JRSoftware.InnoSetup' }

$PackageDir = (Resolve-Path -LiteralPath $PackageDir).Path
if (-not (Test-Path -LiteralPath (Join-Path $PackageDir 'UOpenGolf.exe'))) { throw "No UOpenGolf.exe in $PackageDir." }
# Setup installs the bundled Microsoft Visual C++ Runtime when the player's is older than it; ue.ps1 Package stages it.
$redist = @{}
foreach ($arch in 'x64', 'arm64') {
    $file = Join-Path $PackageDir "Engine\Extras\Redist\en-us\vc_redist.$arch.exe"
    if (-not (Test-Path -LiteralPath $file)) {
        throw "No Engine\Extras\Redist\en-us\vc_redist.$arch.exe in $PackageDir. Package with ue.ps1 Package, which stages it (-prereqs)."
    }
    $info = (Get-Item -LiteralPath $file).VersionInfo
    if ($info.FileMajorPart -lt 14) { throw "Unexpected version $($info.FileVersion) of $file." }
    $redist[$arch] = $info
}
New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null
$OutputDir = (Resolve-Path -LiteralPath $OutputDir).Path
$name = "UOpenGolf-$Version-Windows-x64-Setup"

& $Iscc /Qp "/DAppVersion=$Version" "/DAppNumericVersion=$numeric" "/DSourceDir=$PackageDir" `
    "/DOutputDir=$OutputDir" "/DOutputBaseFilename=$name" `
    "/DVCRedistX64Major=$($redist.x64.FileMajorPart)" "/DVCRedistX64Minor=$($redist.x64.FileMinorPart)" `
    "/DVCRedistArm64Major=$($redist.arm64.FileMajorPart)" "/DVCRedistArm64Minor=$($redist.arm64.FileMinorPart)" `
    (Join-Path $PSScriptRoot 'UOpenGolf.iss')
if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed (exit $LASTEXITCODE)." }
Write-Host "Built $(Join-Path $OutputDir "$name.exe")"
