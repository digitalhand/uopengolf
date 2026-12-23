#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

usage() {
    echo "Usage: bash Assets/Scripts/ue.sh {build|editor|run|smoke|test|package|projectfiles|compilecommands} [--engine-root PATH] [--target editor|game] [--config Development|DebugGame] [--timeout SECONDS] [--filter TEST.PREFIX] [--release-version NAME]"
}

action="${1:-build}"
if [[ $# -gt 0 ]]; then shift; fi
engine_root="${UE_ROOT:-}"
target=editor
# build only: DebugGame keeps project modules unoptimized for the debugger.
config=""
timeout_seconds=600
filter=UOpenGolf
# package only: also record the cook as a release version, which course packs are cooked against.
release_version=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --engine-root|--target|--config|--timeout|--filter|--release-version)
            [[ $# -ge 2 ]] || { usage; exit 2; }
            case "$1" in
                --engine-root) engine_root="$2" ;;
                --target) target="$2" ;;
                --config) config="$2" ;;
                --timeout) timeout_seconds="$2" ;;
                --filter) filter="$2" ;;
                --release-version) release_version="$2" ;;
            esac
            shift 2 ;;
        *) usage; exit 2 ;;
    esac
done
case "$action" in build|editor|run|smoke|test|package|projectfiles|compilecommands) ;; *) usage; exit 2 ;; esac
case "$target" in editor|game) ;; *) usage; exit 2 ;; esac
if [[ -n "$config" ]]; then
    [[ "$action" == build ]] || { echo '--config only applies to build.' >&2; exit 2; }
    case "$config" in Development|DebugGame) ;; *) usage; exit 2 ;; esac
fi
config="${config:-Development}"
[[ "$timeout_seconds" =~ ^[1-9][0-9]*$ ]] && (( timeout_seconds <= 3600 )) || { echo 'Timeout must be 1..3600 seconds.' >&2; exit 2; }
[[ "$filter" =~ ^[A-Za-z0-9_.]+$ ]] || { echo 'Filter must be an automation test name prefix.' >&2; exit 2; }
if [[ -n "$release_version" ]]; then
    [[ "$action" == package ]] || { echo '--release-version only applies to package.' >&2; exit 2; }
    [[ "$release_version" =~ ^[A-Za-z0-9][A-Za-z0-9._-]*$ ]] || { echo 'Release version must start with a letter or digit and use letters, digits, ., _ or -.' >&2; exit 2; }
fi
[[ -n "$engine_root" ]] || { echo 'Set UE_ROOT or supply --engine-root pointing to your Unreal Engine installation.' >&2; exit 2; }

script_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
project_root="$(cd -- "$script_root/../.." && pwd)"
project="$project_root/UOpenGolf.uproject"
engine_root="$(cd -- "$engine_root" && pwd)"
editor="$engine_root/Engine/Binaries/Linux/UnrealEditor"
build="$engine_root/Engine/Build/BatchFiles/Linux/Build.sh"
[[ -x "$editor" && -f "$build" ]] || { echo "Unreal Linux tools not found in $engine_root" >&2; exit 2; }
mkdir -p "$project_root/Saved/Logs"

case "$action" in
    compilecommands)
        # Build first so UnrealHeaderTool's generated headers already exist.
        mkdir -p "$project_root/.vscode"
        bash "$build" UOpenGolfEditor Linux Development "-Project=$project" -Mode=GenerateClangDatabase \
            -NoExecCodeGenActions "-OutputDir=$project_root/.vscode" \
            '-OutputFilename=compileCommands_UOpenGolf.json' "-Log=$project_root/Saved/Logs/CompileDatabase.log"
        [[ -s "$project_root/.vscode/compileCommands_UOpenGolf.json" ]] || { echo 'Compilation database was not written.' >&2; exit 1; }
        ;;
    projectfiles)
        bash "$build" -projectfiles "-Project=$project" -game -engine -vscode -automated \
            "-Log=$project_root/Saved/Logs/GenerateVSCode.log"
        ;;
    build)
        build_target=UOpenGolfEditor
        [[ "$target" != game ]] || build_target=UOpenGolf
        log_name="Build-$target"
        [[ "$config" == Development ]] || log_name="$log_name-$config"
        bash "$build" "$build_target" Linux "$config" "-Project=$project" -WaitMutex -NoHotReloadFromIDE \
            "-Log=$project_root/Saved/Logs/$log_name.log"
        ;;
    package)
        # Development package in Packaged/Linux, then a headless start check of the packaged game.
        command -v python3 >/dev/null || { echo 'python3 is required to check the packaged game.' >&2; exit 2; }
        command -v timeout >/dev/null || { echo 'GNU coreutils timeout is required.' >&2; exit 2; }
        packaged="$project_root/Packaged/Linux"
        # Never start-check a package left over from an earlier run.
        rm -rf -- "$packaged"
        release_args=()
        if [[ -n "$release_version" ]]; then
            # The release version package_course.py --base-release cooks the course against (Saved is not packaged).
            releases="$project_root/Saved/CoursePackaging/Releases"
            rm -rf -- "${releases:?}/$release_version"
            release_args=("-createreleaseversion=$release_version" "-createreleaseversionroot=$releases")
            echo "Recording release version $release_version in $releases"
        fi
        echo "Packaging Linux Development; log: $project_root/Saved/Logs/Package.log"
        # Use the local compiler directly. The accelerator failed to read a shared editor header on Linux.
        bash "$engine_root/Engine/Build/BatchFiles/RunUAT.sh" BuildCookRun -ubtargs=-NoUBA "-project=$project" -platform=Linux \
            -clientconfig=Development -build -cook -stage -pak -archive "-archivedirectory=$project_root/Packaged" \
            -nop4 -utf8output -unattended ${release_args[@]+"${release_args[@]}"} 2>&1 | tee "$project_root/Saved/Logs/Package.log"
        [[ -x "$packaged/UOpenGolf.sh" ]] || { echo "Packaged game not found: $packaged/UOpenGolf.sh" >&2; exit 1; }
        mkdir -p "$project_root/Saved/Automation"
        report="$(mktemp -d "$project_root/Saved/Automation/$(date +%Y%m%d-%H%M%S)-package-XXXXXX")"
        echo "Starting the packaged game headless for 60 s; report: $report"
        result=0
        timeout --kill-after=10s 60s "$packaged/UOpenGolf.sh" -nullrhi -nosound -nosplash -unattended \
            "-abslog=$report/Game.log" >"$report/stdout.log" 2>"$report/stderr.log" || result=$?
        # 124 means it was still running when the timeout stopped it, which is a pass.
        if (( result != 0 && result != 124 )); then
            echo "Packaged game exited with $result. See $report" >&2
            exit 1
        fi
        python3 "$script_root/check_package_start.py" "$report/Game.log"
        ;;
    editor) exec "$editor" "$project" ;;
    run) exec "$editor" "$project" -game -windowed -ResX=1280 -ResY=720 ;;
    smoke|test)
        # smoke runs the startup tests and requires UOpenGolf; test runs any prefix.
        tests=UOpenGolf.Smoke
        validation=()
        if [[ "$action" == test ]]; then tests="$filter"; validation=(--prefix "$filter"); fi
        command -v python3 >/dev/null || { echo 'python3 is required to validate smoke reports.' >&2; exit 2; }
        command -v timeout >/dev/null || { echo 'GNU coreutils timeout is required.' >&2; exit 2; }
        mkdir -p "$project_root/Saved/Automation"
        report="$(mktemp -d "$project_root/Saved/Automation/$(date +%Y%m%d-%H%M%S)-XXXXXX")"
        echo "Running $tests automation tests; report: $report"
        # Linux uses UnrealEditor with unattended/NullRHI flags; no separate -Cmd binary is required.
        result=0
        timeout --kill-after=10s "${timeout_seconds}s" "$editor" "$project" \
            -unattended -nopause -nosplash -nosound -nullrhi -NoMainMenu -DDC=UOpenGolfSmoke -stdout -FullStdOutLogOutput \
            "-ExecCmds=Automation RunTests $tests" '-TestExit=Automation Test Queue Empty' \
            "-ReportExportPath=$report" "-abslog=$report/Unreal.log" \
            >"$report/stdout.log" 2>"$report/stderr.log" || result=$?
        # -TestExit forces an exit, which Unreal reports as 1 on Linux even after a clean run
        # (FUnixPlatformMisc::RequestExit), so the report decides pass/fail for 0 and 1.
        if (( result > 1 )) || [[ ! -s "$report/index.json" ]]; then
            echo "Automation process failed or timed out (exit $result). See $report" >&2
            exit $(( result > 1 ? result : 1 ))
        fi
        python3 "$script_root/check_automation_report.py" "$report/index.json" ${validation[@]+"${validation[@]}"}
        ;;
esac
