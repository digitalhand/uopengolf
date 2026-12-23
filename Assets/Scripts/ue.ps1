# SPDX-License-Identifier: MIT
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [ValidateSet('Build', 'Editor', 'Run', 'Smoke', 'Test', 'Package', 'ProjectFiles', 'CompileCommands')]
    [string]$Action = 'Build',
    [string]$EngineRoot = $env:UE_ROOT,
    [ValidateSet('Editor', 'Game')]
    [string]$Target = 'Editor',
    # Build only: DebugGame keeps project modules unoptimized for the debugger.
    [ValidateSet('Development', 'DebugGame')]
    [string]$Configuration = 'Development',
    [ValidateRange(1, 3600)]
    [int]$TimeoutSeconds = 600,
    # Test only: automation test name prefix to run, such as UOpenGolf.LaunchMonitor.
    [ValidatePattern('^[A-Za-z0-9_.]+$')]
    [string]$Filter = 'UOpenGolf',
    [switch]$Rendered,
    # Package only: also record the cook as a release version, which course packs are cooked against.
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]*$')]
    [string]$ReleaseVersion
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$project = Join-Path $projectRoot 'UOpenGolf.uproject'
if ($ReleaseVersion -and $Action -ne 'Package') { throw '-ReleaseVersion only applies to Package.' }
if ($PSBoundParameters.ContainsKey('Configuration') -and $Action -ne 'Build') { throw '-Configuration only applies to Build.' }

try {
    $resolver = Join-Path $PSScriptRoot 'resolve_engine.ps1'
    if ($Action -in @('Package', 'Smoke', 'Test')) {
        $tools = & $resolver -EngineRoot $EngineRoot -WithPython
        $EngineRoot = $tools.Root
        $python = $tools.Python
    } else {
        $EngineRoot = & $resolver -EngineRoot $EngineRoot
    }
    $editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
    $commandEditor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
    $build = Join-Path $EngineRoot 'Engine\Build\BatchFiles\Build.bat'
    foreach ($tool in @($editor, $commandEditor, $build)) {
        if (-not (Test-Path -LiteralPath $tool)) { throw "Unreal tool not found: $tool" }
    }
    $logs = Join-Path $projectRoot 'Saved\Logs'
    New-Item -ItemType Directory -Path $logs -Force | Out-Null

    switch ($Action) {
        'CompileCommands' {
            $output = Join-Path $projectRoot '.vscode'
            New-Item -ItemType Directory -Path $output -Force | Out-Null
            # Use the installed MSVC toolchain; UBT otherwise defaults this mode to Clang.
            # Build first: generated headers are reused rather than executing codegen actions here.
            & $build UOpenGolfEditor Win64 Development "-Project=$project" -Mode=GenerateClangDatabase `
                -Compiler=VisualStudio2022 -NoExecCodeGenActions "-OutputDir=$output" `
                '-OutputFilename=compileCommands_UOpenGolf.json' "-Log=$logs\CompileDatabase.log"
            if ($LASTEXITCODE -ne 0) { throw "Compilation database generation failed (exit $LASTEXITCODE). See $logs\CompileDatabase.log" }
            $entries = Get-Content -LiteralPath (Join-Path $output 'compileCommands_UOpenGolf.json') -Raw | ConvertFrom-Json
            if ($entries.Count -eq 0) { throw 'Unreal generated an empty compilation database.' }
            Write-Host "Generated $($entries.Count) compile commands in $output\compileCommands_UOpenGolf.json"
        }
        'ProjectFiles' {
            & $build -projectfiles "-Project=$project" -game -engine -vscode -automated "-Log=$logs\GenerateVSCode.log"
            if ($LASTEXITCODE -ne 0) { throw "VS Code project generation failed (exit $LASTEXITCODE). See $logs\GenerateVSCode.log" }
        }
        'Build' {
            $buildTarget = if ($Target -eq 'Editor') { 'UOpenGolfEditor' } else { 'UOpenGolf' }
            $logName = if ($Configuration -eq 'Development') { "Build$Target" } else { "Build$Target-$Configuration" }
            & $build $buildTarget Win64 $Configuration "-Project=$project" -WaitMutex -NoHotReloadFromIDE "-Log=$logs\$logName.log"
            if ($LASTEXITCODE -ne 0) { throw "Unreal build failed (exit $LASTEXITCODE)." }
        }
        'Package' {
            # Development package in Packaged\Windows, then a headless start check of the packaged game.
            $runUat = Join-Path $EngineRoot 'Engine\Build\BatchFiles\RunUAT.bat'
            $packaged = Join-Path $projectRoot 'Packaged\Windows'
            # Never start-check a package left over from an earlier run.
            if (Test-Path -LiteralPath $packaged) { Remove-Item -LiteralPath $packaged -Recurse -Force }
            $releaseArgs = @()
            if ($ReleaseVersion) {
                # The release version package_course.py --base-release cooks the course against (Saved is not packaged).
                $releases = Join-Path $projectRoot 'Saved\CoursePackaging\Releases'
                $oldRelease = Join-Path $releases $ReleaseVersion
                if (Test-Path -LiteralPath $oldRelease) { Remove-Item -LiteralPath $oldRelease -Recurse -Force }
                $releaseArgs = @("-createreleaseversion=$ReleaseVersion", "-createreleaseversionroot=$releases")
                Write-Host "Recording release version $ReleaseVersion in $releases"
            }
            Write-Host "Packaging Win64 Development; log: $logs\Package.log"
            # Windows PowerShell 5.1 turns redirected native stderr into a terminating error under 'Stop'.
            $previousPreference = $ErrorActionPreference
            $ErrorActionPreference = 'Continue'
            try {
                # -prereqs stages the engine's Microsoft Visual C++ Runtime installers (Engine\Extras\Redist), which
                # Setup installs and the launcher stub offers when the player's runtime is missing or too old.
                & $runUat BuildCookRun "-project=$project" -platform=Win64 -clientconfig=Development -build -cook -stage `
                    -prereqs -pak -archive "-archivedirectory=$(Join-Path $projectRoot 'Packaged')" -nop4 -utf8output -unattended `
                    @releaseArgs *>&1 |
                    Out-File -LiteralPath "$logs\Package.log" -Encoding utf8
            }
            finally { $ErrorActionPreference = $previousPreference }
            $packageExitCode = $LASTEXITCODE
            if ($packageExitCode -ne 0) {
                Get-Content -LiteralPath "$logs\Package.log" -Tail 200 | ForEach-Object { Write-Host $_ }
                throw "Packaging failed (exit $packageExitCode). See $logs\Package.log"
            }
            $game = Join-Path $packaged 'UOpenGolf.exe'
            if (-not (Test-Path -LiteralPath $game)) { throw "Packaged game not found: $game" }
            $runId = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-package-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
            $report = Join-Path $projectRoot "Saved\Automation\$runId"
            New-Item -ItemType Directory -Path $report -Force | Out-Null
            if ($report.Contains('"')) { throw 'Double quotes are not supported in project paths.' }
            Write-Host "Starting the packaged game headless for 60 s; report: $report"
            $process = Start-Process -FilePath $game -PassThru -WindowStyle Hidden `
                -ArgumentList "-nullrhi -nosound -nosplash -unattended `"-abslog=$report\Game.log`""
            $processHandle = $process.Handle
            if ($process.WaitForExit(60000)) {
                # Exiting on its own within 60 s is only a pass with exit code 0.
                if ($process.ExitCode -ne 0) { throw "Packaged game exited with $($process.ExitCode). See $report" }
            }
            else {
                # Still running after 60 s is a pass; stop it and its child processes.
                & taskkill.exe /PID $process.Id /T /F | Out-Null
                if ($LASTEXITCODE -ne 0 -and -not $process.HasExited) { $process.Kill() }
                $process.WaitForExit()
            }
            $startCheckArgs = @((Join-Path $PSScriptRoot 'check_package_start.py'), (Join-Path $report 'Game.log'))
            if ($env:UOPENGOLF_DLSS_UNREAL_PLUGIN -or (Test-Path -LiteralPath (Join-Path $projectRoot 'Plugins\NVIDIA\DLSS\DLSS.uplugin'))) {
                $startCheckArgs += '--require-dlss'
            }
            & $python @startCheckArgs
            if ($LASTEXITCODE -ne 0) { throw "Package start check failed. See $report" }
        }
        'Editor' { & $editor $project }
        'Run' { & $editor $project -game -windowed -ResX=1280 -ResY=720 }
        { $_ -in 'Smoke', 'Test' } {
            # Smoke runs the startup tests and requires UOpenGolf; Test runs any prefix.
            $tests = if ($Action -eq 'Smoke') { 'UOpenGolf.Smoke' } else { $Filter }
            $runId = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
            $report = Join-Path $projectRoot "Saved\Automation\$runId"
            New-Item -ItemType Directory -Path $report -Force | Out-Null
            $arguments = @(
                $project, '-NoMainMenu', '-unattended', '-nopause', '-nosplash', '-nosound', '-DDC=UOpenGolfSmoke',
                '-stdout', '-FullStdOutLogOutput', "-ExecCmds=Automation RunTests $tests",
                '-TestExit=Automation Test Queue Empty', "-ReportExportPath=$report", "-abslog=$report\Unreal.log"
            )
            if (-not $Rendered) { $arguments += '-nullrhi' }
            # Start-Process joins its argument array; quote each argument for paths with spaces.
            foreach ($argument in $arguments) {
                if ($argument.Contains('"')) { throw 'Double quotes are not supported in engine/project paths.' }
            }
            $argumentLine = ($arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '
            $process = Start-Process -FilePath $commandEditor -ArgumentList $argumentLine -WindowStyle Hidden -PassThru `
                -RedirectStandardOutput "$report\stdout.log" -RedirectStandardError "$report\stderr.log"
            # Retain the handle so ExitCode remains available after a short-lived process exits.
            $processHandle = $process.Handle
            Write-Host "Running $tests automation tests; report: $report"
            if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
                # Terminate Unreal and any worker processes belonging to this run.
                & taskkill.exe /PID $process.Id /T /F | Out-Null
                if ($LASTEXITCODE -ne 0 -and -not $process.HasExited) {
                    # Some restricted environments deny taskkill's process-tree query.
                    $process.Kill()
                }
                throw "Automation run exceeded $TimeoutSeconds seconds. See $report"
            }
            $process.WaitForExit()
            if ($process.ExitCode -ne 0) { throw "Unreal automation process failed (exit $($process.ExitCode)). See $report" }
            $validation = @((Join-Path $PSScriptRoot 'check_automation_report.py'), (Join-Path $report 'index.json'))
            if ($Action -eq 'Test') { $validation += @('--prefix', $Filter) }
            & $python @validation
            if ($LASTEXITCODE -ne 0) { throw "Automation report validation failed. See $report" }
        }
    }
}
catch {
    Write-Error $_ -ErrorAction Continue
    exit 1
}
