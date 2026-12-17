# SPDX-License-Identifier: MIT
param(
    [string]$EngineRoot = $env:UE_ROOT,
    [switch]$WithPython
)

$ErrorActionPreference = 'Stop'
$project = Join-Path $PSScriptRoot '..\..\UOpenGolf.uproject'
if (-not $EngineRoot) {
    $association = (Get-Content -LiteralPath $project -Raw | ConvertFrom-Json).EngineAssociation
    if ($association -match '^\d+\.\d+$') {
        $installDir = "Epic Games\UE_$association"
        foreach ($baseDir in @($env:ProgramFiles, $env:USERPROFILE)) {
            $candidate = Join-Path $baseDir $installDir
            if (Test-Path -LiteralPath (Join-Path $candidate 'Engine\Build\BatchFiles\Build.bat')) {
                $EngineRoot = $candidate
                break
            }
        }
    }
    if (-not $EngineRoot) { throw "Set UE_ROOT or supply -EngineRoot for Unreal Engine $association." }
}
$EngineRoot = (Resolve-Path -LiteralPath $EngineRoot).Path
if (-not $WithPython) { return $EngineRoot }

$pythonRoot = Join-Path $EngineRoot 'Engine\Binaries\ThirdParty\Python3'
foreach ($relative in @('3.13\Win64\python.exe', 'Win64\python.exe')) {
    $python = Join-Path $pythonRoot $relative
    if (Test-Path -LiteralPath $python -PathType Leaf) {
        return [pscustomobject]@{ Root = $EngineRoot; Python = $python }
    }
}
throw "Bundled Python not found under $pythonRoot. Check the Unreal installation and UE_ROOT."
