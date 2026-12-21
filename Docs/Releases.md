# Builds and releases

GitHub Actions packages the game for Windows and Linux on your own machines
(self-hosted runners) and attaches tagged versions to a GitHub Release. Nothing starts
automatically. Linux and Windows have separate actions, so you can build whichever
platform has a runner online. No paid hosted build runners are required.

### How the pipeline works

In the Actions tab, choose [**Package Linux**](../.github/workflows/package-linux.yml) or
[**Package Windows**](../.github/workflows/package-windows.yml), then **Run workflow**.
Choose the tag or branch under **Use workflow from**. To build both platforms, run
each action on the same ref; a dual-boot machine can do this at different times.

| Job | Runs on | What it does |
| --- | --- | --- |
| Version | GitHub-hosted Ubuntu | Runs the release-script unit tests and works out the version from the ref; an invalid tag fails here |
| Linux package | Self-hosted, labels `self-hosted, Linux, X64, ue-5.9` | Stamps the version, runs `Assets/Scripts/ue.sh package` (build, cook, stage, 60 s start check), builds the `.deb` and `.rpm` with `Assets/Installer/build_deb.py` and `build_rpm.py` and archives the result |
| Windows package | Self-hosted, labels `self-hosted, Windows, X64, ue-5.9` | The same with `Assets/Scripts/ue.ps1 Package`, plus the installer from `Assets/Installer/build_installer.ps1` |
| Stage release (Linux, Windows) | GitHub-hosted Ubuntu | Tags only, one per platform, as soon as that platform's package succeeds: creates the tag's unpublished release if needed and uploads that platform's archives with `Assets/Scripts/stage_release.sh` |
| Publish course pack (Linux, Windows) | GitHub-hosted Ubuntu, environment `course-publish` | Tags only: uploads the platform's [course pack](#course-packs) to the course host through GitHub OIDC and checks it through CloudFront |
| Install course from the live host (Linux, Windows) | The platform's self-hosted runner | Tags only, after publishing: installs and plays the course with the packaged game, from the live host |

The package jobs also cook the Hunter Ranch course pack against the shipped cook and check that it installs. Club
Campestre San José's pack is published on its own with **Publish course**; see
[Course packs](#course-packs).

Each platform allows one package job at a time, without cancelling an active build.
Both workflows use the same release lock for a tag, so their uploads cannot race, and the same course-publish lock,
so they never write the course catalog at the same time.

Each platform job makes a clean checkout in the runner's own work folder. It doesn't
touch your working copy or its `Intermediate/`. The checkout downloads the Git LFS assets
(about 2.6 GB at 2026-12-21), which counts against the account's GitHub LFS bandwidth. Archives are kept as workflow artifacts
for 14 days. Only the Stage release jobs can write to the repository, and only the Publish course pack jobs can write
to the course host.

### Runner setup

Register one runner per OS on this repository: Settings → Actions → Runners → **New
self-hosted runner**. Follow GitHub's download and `config` steps, then:

1. When `config` asks for extra labels, enter `ue-5.9`. GitHub adds `self-hosted`, the OS
   and `X64` itself. Use a current runner release: the workflow's actions need Node 24.
2. Create a `.env` file in the runner folder with the engine location, for example
   `UE_ROOT=/path/to/UE_5.9` on Linux. On Windows, `UE_ROOT` is optional when the
   engine is installed under `Epic Games\UE_5.9` in Program Files or the runner account's profile.
3. Keep the runner installation and its work folder separate from your development
   checkout. Checkout cleans this folder, including ignored files. Never point it at
   your working copy or copy local-only plugins or local config into it.
4. Start the runner with `./run.sh` (Linux) or `run.cmd` (Windows) when you want to
   package, and stop it with Ctrl+C afterwards. Installing it as a service is optional.
5. After an engine patch update, point each runner's `UE_ROOT` at the new installation
   and update `ENGINE_VERSION` in `Assets/Scripts/check_package_runner.py`.

| | Linux | Windows |
| --- | --- | --- |
| Engine | Unreal Engine 5.9.0, installed or source build | Unreal Engine 5.9.0 |
| Tools | Engine's Clang 20.1.8 toolchain, Git with Git LFS, Bash, Python 3.10 or later, GNU tar, GNU coreutils, `dpkg-deb` (Ubuntu's `dpkg` package) and `rpmbuild` (`sudo apt install rpm`) | Git for Windows (includes Git LFS), Windows PowerShell 5.1, Visual Studio 2022 with the SDKs under [Prerequisites](Development.md#windows), and Inno Setup 6 (`winget install JRSoftware.InnoSetup`) |
| Work folder | Default | Short, for example `--work C:\gh` during `config`; Unreal paths can exceed Windows path limits |

Before packaging, `Assets/Scripts/check_package_runner.py` checks the engine version, build
tools (including Inno Setup on Windows), Git LFS assets and absence of local `Config/User*.ini` files.
It also checks for Development, DebugGame and command-line Unreal editors anywhere on
the machine. Close the editor before starting a build and leave it closed until the
job finishes. A running editor stops the job; the workflow never closes it for you.
Packaging and the startup check do not measure rendered FPS.

The optional ModelContextProtocol, AllToolsets and Terminal editor plugins are not
required on runners. They remain enabled for editor use when installed locally.

Release runners package DLSS Quality and DLAA for supported NVIDIA RTX hardware. Keep
NVIDIA's downloads outside the checkout and set the corresponding variable in the runner's `.env`.

- Windows uses `UOPENGOLF_DLSS_UNREAL_PLUGIN` with NVIDIA's pinned DLSS plugin
  archive version 8.9.0. For a local build, run
  `python -B Assets/Scripts/install_windows_dlss.py <archive>` before building. With the variable set, or
  `Plugins/NVIDIA/DLSS` present, the package start check also fails unless the game mounts the DLSS plugin (see
  [Package](Development.md#package-windows-and-linux)).
- Linux uses `UOPENGOLF_DLSS_SDK` with the extracted NVIDIA DLSS SDK 310.9.16
  directory containing `include`, `lib` and `LICENSE.txt`. Set this variable before
  building locally to include the native Vulkan backend.
- Branch builds and local builds can use TSR without these dependencies. Check both
  packages on RTX hardware before publishing a release with DLSS.

### Public repository safety

This repository is public, so anyone can open a pull request. A self-hosted runner runs
whatever its workflow asks, so:

- Both package workflows start only from **Run workflow**, which needs write access. Never
  add `pull_request` or `pull_request_target` triggers to it, or to any workflow that uses
  the `ue-5.9` runners: a fork could change the workflow in its pull request and run code
  on your machine.
- In both the organization and the repository settings, go to Settings → Actions →
  General. In the fork pull request approval setting, choose the option that requires
  approval for **all** outside (external) contributors, not just first-time ones. A fork's
  pull request can add its own workflow aimed at these runners, and approval stops it
  from running until you've read it.
- Anyone with write access can run the workflow from any branch, and the workflow file on
  that branch is what runs on your machine. If you add collaborators, consider putting the
  package jobs behind an Environment with required reviewers.
- The package jobs get a read-only token, and checkout doesn't leave credentials in the
  work folder. Third-party actions are pinned to full commit SHAs.
- Keep runners stopped when you aren't packaging. Running a runner under a separate,
  non-admin OS account limits what a job can reach. This is optional; that account needs
  read access to the engine.

### Versioning

The HUD version (`ProjectVersion` in `Config/DefaultGame.ini`) comes from the ref you
build:

| Ref | Version | Result |
| --- | --- | --- |
| Tag `v1.2.3` | `1.2.3` | Workflow artifacts and an unpublished release |
| Tag `v1.2.3-rc.1` | `1.2.3-rc.1` | The same, marked as a prerelease |
| Branch, such as `main` at commit `cd5c3b8` | Committed version plus `-dev.` and the short commit, such as `0.0.1-dev.cd5c3b8` | Workflow artifacts only |

The job writes the version into its own checkout; nothing is committed. Release tags are
`v` followed by `MAJOR.MINOR.PATCH`, with an optional `-prerelease`. Build metadata
(`+...`) is rejected. `Assets/Scripts/project_version.py` does the checking and stamping. To see
what a ref would produce:

```bash
python3 Assets/Scripts/project_version.py for-ref tag v1.2.3 "$(git rev-parse HEAD)"
```

### Making a release

1. Make sure the release commit contains both workflows. **Run workflow** only appears
   once the workflows are on `main`.
2. Tag the commit and push the tag:

   ```bash
   git tag -a v0.1.0 -m "v0.1.0"
   git push origin v0.1.0
   ```

3. Start the runner on the OS you're using, then go to Actions → **Package Linux** or
   **Package Windows** → **Run workflow**. Under *Use workflow from*, choose
   **Tags → v0.1.0** and run it.
4. When you're on the other OS, start its runner and run the other action on the same
   tag. Its archives join the same release. While the release is unpublished,
   running a platform again replaces its archives. Once it's published, a run can still
   add a missing platform but never replaces existing files.
5. Each run also publishes that platform's course pack for the tag's version and installs it from the live host
   ([Course packs](#course-packs)). Packs for a version no player has yet are harmless, so this happens before the
   release is published. A run whose platform is already listed skips the course steps.
6. Open the unpublished release under **Releases**, check both platforms' assets and the generated
   notes, then **Publish release**.

A build always uses the tagged commit. To ship a fix, tag a new version (for example the
next `-rc`); don't move a tag that has already been published.

### Test builds

To check packaging without making a release, run the workflow on a branch such as
`main`. The archives appear under the run's **Artifacts** for 14 days, with a version
like `0.0.1-dev.cd5c3b8`. This repository is public, so any signed-in GitHub user can
download those artifacts too.

### Release assets

| File | Contents |
| --- | --- |
| `UOpenGolf-<version>-Linux-amd64.deb` | Ubuntu installer: application-menu entry, package-manager upgrades and removal; administrator authorization required to install |
| `UOpenGolf-<version>-Linux-x86_64.rpm` | The same for Fedora and openSUSE: [Fedora and openSUSE installer](#fedora-and-opensuse-installer) |
| `UOpenGolf-<version>-Linux-x64.tar.gz` | The Linux package in a folder of the same name, for any distribution; run `UOpenGolf.sh` |
| `UOpenGolf-<version>-Linux-x64-symbols.tar.gz` | `.debug` files for gdb, in the same folder layout |
| `UOpenGolf-<version>-Windows-x64-Setup.exe` | The Windows installer: installs, upgrades an existing install, and is what the game downloads for an [in-game update](#in-game-updates) |
| `UOpenGolf-<version>-Windows-x64.zip` | The same Windows package as a portable folder of the same name; run `UOpenGolf.exe` |
| `UOpenGolf-<version>-Windows-x64-symbols.zip` | `.pdb` files, in the same folder layout |
| `*.sha256` | The SHA-256 of each archive and installer; check with `sha256sum -c FILE.sha256`. In-game updates need these |
| `SHA256SUMS`, `SHA256SUMS.asc` | Every file's SHA-256, signed by hand with the release key ([signing](../Assets/Installer/CodeSigning.md)). In-game `.deb` and `.rpm` updates need both |

- **Build type:** packages are **Development** builds, with the console and logs, like the
  local `Package` action.
- **Symbols:** to debug, extract a symbols archive over its package. Linux `.sym` files stay
  in the main archive, because the engine uses them to print readable crash call stacks.
- **Licenses:** each package includes `LICENSE` and `THIRD_PARTY_NOTICES.md`, as well as the
  engine's `NOTICES.txt`.
- **Content:** builds reject local config files before cooking. Use a clean runner checkout.
- **Icons and splash:** these must be committed; the runner only has what is in Git.
  - `Build/Windows/Application.ico` is compiled into both Windows executables and is also the Setup icon.
  - `Content/Splash/Splash.bmp` is the game splash on both platforms. It must be a BMP: packaging stages only
    `Splash.bmp`, and packaged Linux builds can't read PNG. If the editor's **Game Splash** setting is given a PNG,
    it replaces the BMP with `Splash.png`, and packages then show no splash.
  - `Content/Splash/Icon.bmp` (64×64, 32-bit) is the Linux window icon.
  - The `.deb` application-menu icon comes from `Assets/Images/Icons/png/UOpenGolf_<size>.png`.
  - `Build/Linux/Application.png` only appears in the editor's settings; packaging doesn't use it.

### Ubuntu installer

The `.deb` targets Ubuntu 24.04 amd64. Open it with a graphical package installer;
the available handler depends on your Ubuntu desktop installation. It asks for administrator
authorization, without requiring `chmod`. Alternatively, from the download folder:

```bash
sudo apt install ./UOpenGolf-0.1.0-Linux-amd64.deb
```

Launch **UOpenGolf** from the application menu, or run `uopengolf`. Install a newer `.deb`
the same way to upgrade. Close the game first. Remove it through your package manager or
`sudo apt remove uopengolf`. The package owns `/opt/uopengolf`, `/usr/bin/uopengolf`, the
application-menu entry, its icons in `/usr/share/icons/hicolor` and the AppStream metadata
in `/usr/share/metainfo`. Settings and logs use `~/.config/Epic/UOpenGolf/Saved`;
recordings keep their configured location. Removal and purge preserve those user files.
Portable installations are not migrated automatically. The Vulkan/GPU requirements in
[Development](Development.md) still apply; the package does not install graphics drivers.

Build the installer without root, after `bash Assets/Scripts/ue.sh package`:

```bash
python3 -B Assets/Installer/build_deb.py --package-dir Packaged/Linux --version 0.1.0 --output-dir Packaged/dist
```

Use the version stamped into the cooked build. The builder does not cook or update game
content. It includes project and third-party notices, keeps runtime `.sym` files, excludes
`.debug` files and `Saved` folders, and writes a `.sha256` beside the `.deb`. Debian metadata
maps prereleases such as `0.1.0-rc.1` to `0.1.0~rc.1`, so the final release sorts after them.
The workflow produces this installer alongside the portable archive and symbols archive.

The package also installs `/usr/lib/uopengolf/install-update`, a polkit action for it in
`/usr/share/polkit-1/actions`, the release key's public half in
`/usr/share/uopengolf/release-signing-key.gpg`, and `/opt/uopengolf/.package-format`. They let
the game install its own updates; see [In-game updates](#in-game-updates). The package depends
on `pkexec` for that prompt and on `gpgv` to check the release's signature.

Software centres take the installed game's name, summary, developer, licence, icon and
screenshots from `Assets/Installer/uopengolf.metainfo.xml`. The builder fills in the release
version and date. Its screenshots are `main`-branch URLs of files in `Assets/Images`, so keep
those files, or update the URLs. Its `<pkgname>` must stay equal to the package name: KDE
Discover ignores AppStream data that names no package. Opening a downloaded `.deb` in Discover
still shows the file name up to its first dot, a generic icon and an unknown licence. That
view reads the file name and PackageKit's details, never the package's metadata, and PackageKit
reports every Ubuntu package's licence as unknown.

### Fedora and openSUSE installer

The `.rpm` targets x86_64 Fedora and openSUSE. It installs the same files as the `.deb`:
`/opt/uopengolf`, `uopengolf` on the path, the application-menu entry, icons, AppStream
metadata and the in-game update helper. Install or upgrade it from the download folder:

```bash
sudo dnf install ./UOpenGolf-0.3.0-Linux-x86_64.rpm      # Fedora
sudo zypper install --allow-unsigned-rpm ./UOpenGolf-0.3.0-Linux-x86_64.rpm   # openSUSE
```

Remove it with `sudo dnf remove uopengolf` or `sudo zypper remove uopengolf`. Settings and
recordings stay in `~/.config/Epic/UOpenGolf/Saved`. The package declares its libraries by name
(`libvulkan.so.1` and so on), not by package name, so each distribution's package manager
resolves them from its own repositories. It isn't signed with an RPM key; check the download
against its `.sha256` (or the signed `SHA256SUMS`). Prereleases map to versions such as
`0.1.0~rc.1`, as in the `.deb`.

Ubuntu's `rpm` package builds it on the Linux runner after `ue.sh package`:

```bash
python3 -B Assets/Installer/build_rpm.py --package-dir Packaged/Linux --version 0.1.0 --output-dir Packaged/dist
```

`build_deb.py` and `build_rpm.py` share their staging in `Assets/Installer/linux_payload.py`.
To check an install, upgrade and removal, and the update helper's signature checks, in disposable
containers (each signs its fixture packages with a throwaway key):

```bash
docker run --rm -v "$PWD":/src:ro ubuntu:24.04 bash /src/Assets/Scripts/check_deb_install.sh
docker run --rm -v "$PWD":/src:ro fedora:latest bash /src/Assets/Scripts/check_rpm_install.sh
docker run --rm -v "$PWD":/src:ro opensuse/leap:15.6 bash /src/Assets/Scripts/check_rpm_install.sh
```

Add a real package (`-v "$PWD/Packaged/dist":/packages:ro` and its path as the argument) to
also resolve every shipped library and start the game.

### In-game updates

Packaged games check this repository's latest **published** release once per run, through the
[OpenGameUpdate](../Plugins/OpenGameUpdate/README.md) plugin. Unpublished releases and prereleases
are never offered. When the release's version is newer than the game's `ProjectVersion`, the menu shows
**Update to v…**. On Windows the game then downloads the release's Setup, checks it against its
`.sha256`, starts it silently on the game's own folder and quits; Setup waits for the game to
close, replaces its files, keeps `Saved\` (settings, sign-in, logs) and starts the new version.

On Linux the game picks the download that matches how it was installed, then starts the
plugin's update helper and quits:

| Installed from | Downloads | Then |
| --- | --- | --- |
| `.deb` (Ubuntu, Debian) | `SHA256SUMS`, `SHA256SUMS.asc`, then `UOpenGolf-<version>-Linux-amd64.deb` | The desktop asks for an administrator password ("Authentication is required to update UOpenGolf"), then `install-update` checks the signature and installs it with apt |
| `.rpm` (Fedora, openSUSE) | `SHA256SUMS`, `SHA256SUMS.asc`, then `UOpenGolf-<version>-Linux-x86_64.rpm` | The same prompt, then `install-update` checks the signature and installs it with dnf or zypper |
| `.tar.gz` (any distribution) | `UOpenGolf-<version>-Linux-x64.tar.gz` | No prompt. The archive is unpacked beside the game's folder, `Saved/` is moved across, and the folders are swapped |

The game starts again either way. If the password prompt is cancelled or the install fails, the
old version starts and its update screen says why. `install-update` copies the files to a
root-only folder before checking them. It installs only a package whose SHA-256 and file name are
in a `SHA256SUMS` signed with the release key it shipped with, named `uopengolf`, and newer than the
installed one. Without the signature, any program running as the player could raise the same
password prompt for a package of its own. A release published without `SHA256SUMS.asc` therefore
shows `.deb` and `.rpm` players the release page instead; sign before you publish. The download stays
in `~/.cache/UOpenGolfUpdate`, which only the player can open, until the next start.
A portable folder that the player can't write to, or whose parent folder they can't write to, gets
the release page instead.

The installer (`Assets/Installer/UOpenGolf.iss`, Inno Setup 6) installs per user, without an
administrator prompt, to `%LOCALAPPDATA%\Programs\UOpenGolf`, with a Start menu entry and an
uninstaller in **Apps**. Its `AppId` must never change: it is how a newer Setup finds an
existing install.

`ue.ps1 Package` passes `-prereqs`, so every Windows package carries the engine's Microsoft Visual
C++ Runtime installers in `Engine\Extras\Redist\en-us`. The top-level `UOpenGolf.exe` is the
engine's launcher stub: it won't start the game when the runtime is missing or older than the
engine needs, and offers to run those installers. Setup makes the same check, against the bundled
installer's version, which `build_installer.ps1` reads. When the runtime is needed, Setup lists it
on the Ready page and runs the installer after copying the files. That step alone asks for
administrator approval, including during an in-game update. If it is declined or fails, Setup
still finishes, and the launcher stub offers the install again.

To build an installer locally after `ue.ps1 Package`:

```powershell
powershell -File Assets\Installer\build_installer.ps1 -PackageDir Packaged\Windows -Version 0.1.0 -OutputDir Packaged\dist
```

The updater relies on these release details, so keep them stable:

- The asset name `UOpenGolf-<version>-Windows-x64-Setup.exe`, set in `[OpenGameUpdate]` in
  `Config/DefaultGame.ini`, and its `.sha256` in `sha256sum` format.
- The Linux asset names `UOpenGolf-<version>-Linux-amd64.deb`, `-Linux-x86_64.rpm` and
  `-Linux-x64.tar.gz`, set in `Config/Linux/LinuxGame.ini`, each with its `.sha256`.
- The package name `uopengolf`, `/usr/lib/uopengolf/install-update` and the `.package-format` marker.
- `SHA256SUMS` and `SHA256SUMS.asc`, signed with the release key that installed copies carry. Ship a
  renewed or replaced key in a release before the old one stops working; see
  [CodeSigning.md](../Assets/Installer/CodeSigning.md#in-game-updates-check-the-signature).
- The tag `v<version>`, matching the stamped `ProjectVersion`.
- Silent install flags in the same config. Setup must accept `/DIR=` for the game's folder.

A zip install updates the same way: Setup installs over the zip's folder and from then on it is
a normal installed copy. A folder the game can't write to, such as one under Program Files,
gets the release page instead.

Releases from before this feature can't update themselves; players install the first release
that has a Setup by hand. Releases up to and including v0.1.0 can't either: their config lost the
braces in `{version}`, so they look for an asset named `UOpenGolf-version-Windows-x64-Setup.exe`
and fall back to the release page. The value is now quoted, and `OpenGameUpdate.Config` checks that
it keeps its placeholder. On Linux, releases up to and including v0.2.0 only offer the release page:
install the first release with Linux updates by hand once, and later releases update from the game.

### Course packs

Downloadable courses ship as platform-specific content packs. Compatible game releases share the same pack. Each platform's release includes a checksummed course-build archive alongside the game. Keep these files available for the lifetime of the release. To publish a course from main using these records, follow the [Course Designer publishing guide](CourseDesign/course_designer.md#7-package-and-publish).

**Package job**

1. Record the shipped cook as release version `Courses-<version>` with `ue.sh package --release-version` or
   `ue.ps1 Package -ReleaseVersion`.
2. On release builds, check the live catalog with `publish_course.py label`. Reuse a compatible published pack
   unless the workflow requests a new revision. Branch builds use the local label `1`.
3. When a cook is needed, cook Hunter Ranch (the scripts' default `--course`) with `package_course.py --base-release` and include the layout from
   `Assets/Data/CourseDesign/HunterRanch/`.
4. Check the new pack with `check_course_install.py` against a local copy of the host and upload that folder as the
   `course-pack-<platform>` artifact.

**Version tags** then check the live pack on each platform. Publishing runs when the job produced a new pack.

- **Publish course pack** (GitHub-hosted Ubuntu) assumes the `uopengolf-course-publisher` role through GitHub OIDC; no
  AWS keys are stored. `publish_course.py upload --verify-download`:
  1. checks the local files against their sizes and hashes and the game's catalog rules;
  2. uploads the pack, then the layout (once per label);
  3. adds the entry to the live `catalog.json` with a conditional write, so the other platform's entry is never lost;
  4. waits until CloudFront serves the entry, then checks every file's size and SHA-256.
- **Install course from the live host** (self-hosted) extracts the platform's package artifact and runs
  `check_course_install.py <game> <BaseUrl>`. The game keeps its packaged `BaseUrl` for absent and install, then plays
  offline. A second offline launch overrides the game version to exercise a compatible update. The test also
  reinstalls the course in-session, uninstalls it and checks it is absent on the following launch.

**What a pack may use.** A pack holds only its course plugin's content; everything else it refers to must already be in
the base game it is cooked against.
- **The cook checks it.** `package_course.py` cooks the course without `-DLCIncludeEngineContent`, so UAT keeps the
  engine's `-errorOnEngineContentUse` check. A reference to anything neither the pack nor the base release has fails
  the cook with `Uncooked Engine or Game content <file> is being referenced by DLC!`.
- **The fix.** Add the content's folder to `DirectoriesToAlwaysCook` in `Config/DefaultGame.ini` and release the game
  again, or keep that content inside the course plugin.
- **The course kit ships.** `/OpenGolfCourse` is always cooked. `build_course.py` takes the presets of surfaces without
  a recipe `turf` entry and the lake material from it.
- **In the packaged game.** The `play` step of `check_course_install.py` also fails when a terrain preset, its material,
  or a material slot of a generated ground or lake mesh does not load.

Hunter Ranch 0.2.4 shipped before this check. Its bunkers and lake used kit materials the base game did not have, and
drew without them.

**Host.** The game reads `[CourseDownloads] BaseUrl` from `Config/DefaultGame.ini`:
`https://<distribution>.cloudfront.net/courses`. The scripts read the same value. The S3 bucket
`digitalhand-uopengolf-courses` is private; CloudFront serves only its `courses/` folder, with GET and HEAD. Both are
defined in the `digitalhand_platform` repository (`training_data_delivery` and `course_publishers` in
`vars/prod.tfvars`). The role can list, read and write `courses/*`, and cannot delete.

```
courses/catalog.json                                         Cache-Control: public, max-age=300
courses/<id>/<label>/<Linux|Windows>/Course.{pak,utoc,ucas}  Cache-Control: public, max-age=31536000, immutable
courses/<id>/<label>/layout/                                 the OpenStreetMap-derived layout (Open Database License)
```

**Labels** are whole numbers, because the game accepts only letters, digits, `_` and `-` in a version.

- Each new course revision takes the next available number for that course. Compatible releases reuse the published
  pack and run the live install and offline play checks against the new game build.
- For a course change, or for any course other than Hunter Ranch, run
  [**Publish course**](../.github/workflows/publish-course.yml) from `main` with the course's ID (`HunterRanch` or
  `CampestreSanJose`) and select a published game release with `CourseBuild-<version>-<platform>.zip` and its checksum for both platforms. The
  packaging workflows attach these records to tagged releases. The course workflow uses the records to cook
  against the shipped game, runs the install checks with that game, then publishes the two packs together.

**Course compatibility.** Each new catalog entry records its cook's `game_version` and the
`[CourseDownloads] CompatibilityVersion` as `course_compatibility`. Keep the compatibility version stable for game
updates that can open the same cooked assets. Bump it when a change to the engine, serialization, or shared base
content requires recooking the courses. This triggers a new Hunter Ranch pack for each platform on the next release run;
publish the other courses again with **Publish course** after that release.

It went from 2 to 3 on 2026-12-21, when unused `OpenGolfSavanna` turf, grass and tree assets left the base game. Packs cooked
before then may refer to them.

For course packs published before this field existed, the client accepts its exact game version and previously
verified versions in the comma-separated `LegacyGameVersions` setting. A platform-specific verification belongs
in that platform's Game.ini override. Check the shipped pack with the new packaged game on that platform before
adding its release. Clear or revalidate the list when bumping compatibility. Within the matching platform and course
the client prefers tagged entries, then the highest numeric revision.

**One-time setup:**

1. Apply `digitalhand_platform` (bucket, distribution and OIDC role). Its outputs `training_data_delivery_download_base_urls`
   and `course_publisher_role_arns` give the address and the role.
2. Set `BaseUrl` in `Config/DefaultGame.ini`; `UOpenGolf.Course.CatalogAddress` checks it.
3. Settings → Environments → **New environment** `course-publish`. Under **Deployment branches and tags**, choose
   **Selected branches and tags** and add the tag rule `v*` and the branch rule `main` for the manual course publisher.
4. Settings → Secrets and variables → Actions → **Variables**: add `COURSE_PUBLISH_ROLE_ARN` with the role ARN.

To check a pack by hand, cook it into a local folder and run the same checks the workflow runs:

```bash
python3 Assets/Scripts/package_course.py --engine <engine> --platform Linux --version 1 --host <host folder>
python3 Assets/Scripts/check_course_install.py <packaged game>/UOpenGolf.sh <host folder> Saved/Automation/CourseInstall
python3 Assets/Scripts/check_course_install.py <packaged game>/UOpenGolf.sh "$(python3 Assets/Scripts/course_catalog.py)" Saved/Automation/CourseLive
```

`package_course.py` cooks a Development base for the version in `Config/DefaultGame.ini` (or uses `--base-release`),
then the course from its content plugin. It writes `<id>/<label>/<platform>/Course.{pak,utoc,ucas}` with their sizes
and SHA-256 hashes into the host folder's `catalog.json`, and the course's layout, author corrections and licence note
to `<id>/<label>/layout/`. `check_course_install.py` with a folder serves it locally and runs the packaged game
through absent, install (and play at once), and offline play. It then serves two updates that pass their checksums but
do not open: a file that is not a pak, and the installed files with a missing course definition. After each one it
checks that the next offline start still plays the installed version, deleted the update and recorded it as
rejected. Then it runs uninstall and absent again. Pass `--game-version` for a stamped package. With an `https://`
address it runs the live steps above instead.

On 2026-12-21 the live catalog held Hunter Ranch for both platforms, up to game 0.2.4-rc.4 with course compatibility 1.
Nothing is published yet for Club Campestre San José or for compatibility 3. See
[Phase status](PhasesStatus.md) and [Course Designer](CourseDesign/course_designer.md).

### Limitations and troubleshooting

- If a platform's runner is offline, its job waits in the queue, and GitHub cancels it
  after 24 hours. Start the runner, or cancel that platform's run. The other platform's
  action runs independently.
- If packaging fails, the run uploads a `package-logs-<platform>` artifact with
  `Saved/Logs/` (including `Package.log`), the start-check report and the course install reports, kept for 7 days.
  A failed live course check uploads `course-live-logs-<platform>`. Like other artifacts they are public, and they
  contain the runner's local paths and machine name.
- If a course publishing job cannot assume the publisher role, check the `COURSE_PUBLISH_ROLE_ARN` variable and the
  `course-publish` environment rules. Game release workflows use a `v*` tag and **Publish course** runs from `main`.
  This repository issues immutable OIDC subjects, and the role trusts
  only `repo:digitalhand@5245988/uopengolf@1429154840:environment:course-publish`. If the repository's subject
  setting changes (`GET /repos/digitalhand/uopengolf/actions/oidc/customization/sub`), update `course_publishers` in
  `digitalhand_platform` to match.
- The start check writes a `Saved/` folder inside the package. The workflow deletes it
  before archiving, so releases don't carry the runner's log or settings.
- Shipping builds and code signing are not set up. Windows archives and the installer are
  unsigned, so SmartScreen may warn when one is downloaded in a browser. In-game updates
  are not affected.
- The installer's install, locked-game upgrade and uninstall were checked with a stand-in
  package (2026-11-12). A full in-game update between two published releases has not been recorded.
- Linux in-game updates (2026-11-24): the helper's archive swap, rollback and pkexec handling
  are unit-tested. `install-update` was checked as root in Ubuntu 24.04, Fedora 45 and openSUSE
  Leap 15.6 and Tumbleweed containers with signed fixture packages. It refused links, FIFOs,
  tampered or unlisted packages, other packages, other keys, an edited list and older versions. It
  accepted an expired but genuine signing key. Not yet verified: a real polkit prompt, the `.rpm` of a
  real build, the helper staged in a packaged game, and a full update from one signed, published
  release to the next.
