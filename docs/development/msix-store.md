<!--
 ********************************************************************************
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2026 LibreCAD.org
 Copyright (C) 2026 Dongxu Li (github.com/dxli)

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301,
 USA.
 ********************************************************************************
-->

# Microsoft Store MSIX (2.2.1)

The `2.2.1` branch builds and submits **LibreCAD** (stable) to the Microsoft
Store. `master` handles **LibreCAD-beta**. Their separate Store identities
let Windows install both products side by side.

## What CI builds

`build-all.yml` packages an MSIX in its x64 Windows job (`BuildWindows64`)
after the NSIS installer has been built and uploaded:

1. It copies the Visual C++ runtime DLLs into `windows\`, the folder the
   installer was built from (`scripts/copy-vc-runtime.ps1`). The installer has
   been made by then, so it stays as it was built.
2. `scripts/build-msix.ps1` packages that folder and uploads the package as
   the `win64Msix` artifact (2 days).

The `PackageWindowsMsix` job then:

1. bundles it into a `.msixbundle`, wrapped in a `.msixupload` archive
   (`scripts/build-msix-bundle.ps1`); the `winMsixBundle` artifact (30 days)
   holds the `.msixupload`;
2. checks the package as described under Certification testing below.

The bundle holds the x64 package only: 2.2.1 has no arm64 build, and the
32-bit build is not packaged. It is a bundle all the same, because a Store
product that has shipped a bundle must keep shipping one, which leaves room
for more architectures later.

These artifacts are unsigned. **An unsigned MSIX cannot be installed**, so they
are for Store submission and validation only, never direct-download
installers, and they are not attached to any release. Microsoft signs a
package after it passes Store certification.

Every package is built with the package name `LibreCAD`, the identity in the
repository variable `MICROSOFT_STORE_IDENTITY_NAME` and the publisher in
`MICROSOFT_STORE_PUBLISHER` and `MICROSOFT_STORE_PUBLISHER_DISPLAY_NAME`. The
publisher is the same as for LibreCAD-beta: it belongs to the Partner Center
account. Without these variables a build uses the placeholder identity
`LibreCAD.Development` and publisher `CN=LibreCAD Development`, so CI still
exercises the packaging; Partner Center refuses such a package.

See [Submitting a release](#submitting-a-release) for automatic updates,
manual retries and inspection.

## One-time setup

### Partner Center product

Use the LibreCAD Microsoft Partner Center developer account. The stable
product is separate from LibreCAD-beta:
- **Type:** an **MSIX or PWA app**.
- **Reserved name:** **`LibreCAD`**, spelled exactly so. `build-msix.ps1`
  sets `DisplayName` to the package name, and a package whose `DisplayName`
  is not a reserved name of the product is rejected at upload.
- **Expiry:** a reserved name lapses three months after it was reserved
  unless a submission uses it.

The identity values come from **Product management > Product identity** of
the product; copy them verbatim. Package/Identity/Publisher and
Package/Properties/PublisherDisplayName belong to the account, so they are the
same as LibreCAD-beta's.

### Repository variables

These are non-secret **repository variables**, repository-scoped because the
build job needs them before any protected job starts.

| Variable | Used by | Value |
| --- | --- | --- |
| `MICROSOFT_STORE_IDENTITY_NAME` | `build-all.yml`, `msix-store-submit.yml` | Package/Identity/Name of the stable product |
| `MICROSOFT_STORE_PRODUCT_ID` | `msix-store-submit.yml` | Store ID of the stable product: 12 letters and digits |
| `MICROSOFT_STORE_PUBLISHER` | `build-all.yml`, `msix-store-submit.yml` | Package/Identity/Publisher, `CN=<GUID>`; already set for LibreCAD-beta |
| `MICROSOFT_STORE_PUBLISHER_DISPLAY_NAME` | `build-all.yml` | Package/Properties/PublisherDisplayName; already set for LibreCAD-beta |

Use the 12-character Store ID from Partner Center for `MICROSOFT_STORE_PRODUCT_ID`.

### The `microsoft-store-stable` environment

In **Settings > Environments > microsoft-store-stable**, configure the
release gate before adding secrets.

1. Configure **Required reviewers** for maintainers who approve releases.
2. Under **Deployment branches and tags**, allow only the `2.2.1` branch.
   When migrating, retire the stable router on `master` first, then remove
   the `master` permission here. Merging a workflow does not change this rule.
3. Set `AZURE_AD_TENANT_ID`, `AZURE_AD_APPLICATION_CLIENT_ID` and
   `AZURE_AD_APPLICATION_SECRET` for the Entra application with the Manager
   role in Partner Center. Rotate the client secret before it expires.

The stable workflow uses the Store submission API directly. It needs
neither the Store CLI nor `SELLER_ID`.

## First submission

Make it in Partner Center by hand, as master's `docs/development/msix-store.md`
describes for LibreCAD-beta (steps 2 to 9), with these differences:

- **Package.** Take the `winMsixBundle` artifact of a green push or tag run
  of `2.2.1` that started after the repository variables were set, and upload
  the `.msixupload` it holds.
- **Description.** Leave out master's last paragraph, which describes the beta
  channel.
- **Notes for certification.** Replace the sentence about Check for New
  Version with: "The Store build makes no network request of its own and
  shows no link to other downloads; the Store updates it."
- **Audience.** Choose **Private audience** first, and check the Store install
  before going public:
  - it starts, and opens a `.dxf` and a `.dwg` by double-click;
  - its plugins work, and Options lists the translations;
  - Help > License lists the GPLv3 and the Noto OFL;
  - Help > Online has no Release Information.

The privacy policy is master's `PRIVACY.md`, as for LibreCAD-beta.

## Submitting a release

On a push to `2.2.1`, **Continuous build** calls the branch's
[`msix-store-submit.yml`](../../.github/workflows/msix-store-submit.yml)
after `PackageWindowsMsix` and `UpdateAssets` succeed. It checks the current
branch head, package identity, publisher and checksum. It skips versions
already published or older. If a submission is pending it reports that ID
and leaves it intact. Automatic runs never delete submissions.

New drafts copy the last publication, replace the package and retain free
pricing and immediate publication after certification. The stable branch
has no scheduled retry. For manual operations open **Actions > Submit MSIX
to Microsoft Store > Run workflow**, select **2.2.1** and request approval
from a `microsoft-store-stable` reviewer.

- **Release a tag.** Choose `submit` and give the `run_id` of the completed
  `v2.2.1.N` push build. The tag must still point to the built commit.
- **Retry the current branch build.** Choose `submit`, give its `run_id`
  and enable `allow_branch_build`. A completed build is eligible even if
  only `SubmitStable / submit` failed and packaging and asset updates passed.
- **Manual `submit` only.** `no_commit` uploads a draft without committing it.
  `ignore_wack` overrides a required Windows App Certification Kit (WACK)
  failure. Leave both off for normal submissions.

### Inspect and recover a failed commit

1. Choose `inspect` with only the exact `submission_id`. This is read-only
   and needs no build or artifact. A pending failure may belong to an older
   build. Compare the failed submission's package names and error codes
   with the last published ID and version in the summary. Follow the
   Partner Center link for details. `CommitFailed` makes the job fail even
   when the read-only replacement checks pass.
2. Review the failure before replacing anything. Only the current pending
   `CommitFailed` submission is eligible. Choose a newer package than the
   published version from the current `2.2.1` push build. It must have a
   complete matching WACK report with no required failures.
3. Start a fresh `replace_failed` dispatch with the inspected `submission_id`,
   build `run_id` and `upload_sha256`. Hash the `.msixupload` file inside
   `winMsixBundle` and compare it with the enclosed `.msixupload.sha256`.
   The workflow rechecks the pending ID and `CommitFailed` status immediately
   before deleting that ID. Deletion and creation are separate writes.
   If either fails, check Partner Center before retrying.
4. Inspect the new submission ID until the summary shows `Published` for
   that ID and lists the expected package version under **Published versions**.
   If the commit is unconfirmed after 45 minutes, inspect the same ID
   before retrying. It can still fail after polling ends.

**Reviewed recovery exception.** Merging this workflow advances `2.2.1`.
Only `replace_failed` may still use the reviewed `2.2.4249.0` package after
that merge. All four values below must match. Every other branch build
must still match the current head.

| Field | Pinned value |
| --- | --- |
| Failed `submission_id` | `1152921505702705672` |
| Build `run_id` | `49664899364` |
| Built commit | `f019515ed98e28f5f9b1439c2495cdb946eb8a9c` |
| `upload_sha256` | `d866ac2e867a9805dc028282cedb3b35bd639bb7ab57324ef6054875839f1e4f` |

## What the package contains

`scripts/build-msix.ps1` is master's script adapted to the 2.2.1 build; each
change is marked `2.2.1:` in it. It packages the staged folder with these
changes:

- **The program.** The packaged `LibreCAD.exe` is a Windows GUI program (PE
  subsystem 2); a console build gets its copy in the package marked as a GUI
  program. It is the only program in the package.
- **Left out:** linker files (`.lib`, `.exp`, `.ilk`), debug symbols, the
  app-local Universal CRT, `vc_redist.x64.exe`, the software OpenGL renderer
  (`opengl32sw.dll`), Qt 5's ANGLE (`libEGL.dll`, `libGLESv2.dll`) and the
  Direct3D shader compiler (`d3dcompiler_47.dll`). LibreCAD paints with
  QPainter, and Qt loads these only for an OpenGL context, which 2.2.1 never
  creates.
- **Plugins.** LibreCAD's plugins are already in `windows\resources\plugins`,
  where their `.pro` files build them; the package must contain at least one.
- **Resources.** Fonts, hatch patterns and the block library come from
  `librecad/support` and go under `resources\`, as the installer puts them.
- **Translations.** `scripts\build-windows.bat` runs `lrelease`, which writes
  LibreCAD's and its plugins' `.qm` next to the `.ts` files (`librecad\ts`,
  `plugins\ts`). They go under `resources\qm`, with Qt's own from
  `windows\translations`.
- **Licences.** `LICENSE` and the files of `licenses/` go under `licenses\`:
  - the GPLv2, the GPLv3 of WenQuanYi Micro Hei and the licences of the other
    bundled fonts;
  - `qt-third-party.txt`, the copyright and licence text of each third-party
    component inside the Qt 5.15 DLLs and plugins.
- **`qt-third-party.txt` is for one Qt release.** When `build-all.yml`
  installs another, `build-msix.ps1` warns, and
  `python3 scripts/msix/update-qt-third-party.py --tag v<version>` regenerates
  the file from Qt's attribution data.
- **`licenses\SOURCE.txt`** names what the package was built from:
  - the commit;
  - the Qt version, read from `Qt5Core.dll`;
  - the Boost version compiled into `LibreCAD.exe`, read from
    `..\boost\boost\version.hpp`, the folder the qmake build uses.

  It links to the source of all three and carries the project's written
  offer of that source for three years, as GPLv2 section 3(b) asks.
- **Tiles and icons** are scaled from `scripts/msix/librecad-logo.png`, as on
  master.

## CI behavior

- **Pushes and tags of `2.2.1` package and bundle the MSIX.** A packaging
  failure there does not stop the installers from being published: the MSIX
  steps continue on error, nothing is uploaded, and `PackageWindowsMsix` fails
  instead.
- **The packaging and upload steps stop after 10 minutes**, so a hang counts as
  an MSIX failure. MakeAppx writes its file list to `msix-output\makeappx-*.log`,
  which the job prints when packaging fails or times out.
- **Every pull request into `2.2.1` starts `build-all.yml`**, so the required
  `PackageWindowsMsix` status is present even when its job is skipped. For
  changes to `build-all.yml`, `scripts/build-msix*.ps1`, `scripts/msix/`,
  `scripts/copy-vc-runtime.ps1`, `scripts/build-windows.bat`,
  `scripts/postprocess-windows/nsis-msvc.nsi`, `licenses/` or `LICENSE`, it
  builds the Windows jobs and `PackageWindowsMsix` bundle/smoke test. A
  packaging failure fails the pull request.
  - Unrelated changes skip the Windows package jobs.
  - The pull request does not publish assets or upload Store bundle or
    certification-report artifacts;
    `UpdateAssets` and `ReleaseAssets` run on pushes only.

## Package version

The package version is `2.2.<GitHub run number>.0`, with 2.2 read from
`LC_VERSION` in `librecad/src/src.pro`. About still shows `2.2.1.N`; Windows'
list of installed apps shows the package version.

The Microsoft Store reserves the fourth component and rejects any package whose
revision is not 0, so the increasing build counter goes in the third
component, as on master. The run number counts the runs of `build-all.yml` on
every branch, master's included, so it keeps increasing across 2.2.1 pushes
and tags as well. Both the workflow and `build-msix.ps1` enforce the revision
rule.

## Certification testing

`PackageWindowsMsix` runs the checks master's does:

- **Registration.** It registers the unpacked x64 layout with
  `Add-AppxPackage -Register`, which exercises the manifest, identity and entry
  point.
- **A packaged run.** It runs the packaged `LibreCAD.exe` once, converting
  `resources\library\misc\screw.dxf` to PNG with `QT_FORCE_STDERR_LOGGING`
  set. It fails unless that exits with 0, writes the PNG and leaves Qt's
  messages in the redirected stderr. This catches a missing Qt DLL.
- **App Certification Kit.** It runs the kit against the bundle when the
  runner has it, warns for each failed test, and uploads the report as
  `winMsixWackReport`.

`build-msix.ps1` also unpacks the package it made and checks the manifest
and the required files again; `build-msix-bundle.ps1` unbundles the bundle and
checks that it holds the package given.

## Registry, settings and the NSIS installer

As on master:
- **File associations** are declared in `AppxManifest.xml`, with the installer's
  ProgIDs `LibreCAD.DXF` and `LibreCAD.DWG` as migration sources.
- **Settings:** a packaged app's writes to `HKCU\Software` and new files under
  `AppData` go to a private per-package store that Windows deletes when the
  package is uninstalled. Reads see the settings of an existing NSIS
  installation.

## Local package creation

On a Windows machine with the Windows SDK:
1. Build LibreCAD as `build-all.yml` does, with `scripts\build-windows.bat`,
   which also runs `lrelease` and `windeployqt`.
2. Copy the Visual C++ runtime into the output folder with
   `scripts\copy-vc-runtime.ps1 -Architecture AMD64 -Destination windows`.
3. Run `scripts\build-msix.ps1` from a Git checkout:
   - `-InputDirectory windows`;
   - `-BoostDirectory` the Boost folder the build used;
   - an output folder, a version such as `2.2.1000.0`, an identity, a
     publisher, and `-PackageName LibreCAD`.

The package must be signed with a locally trusted development certificate
before it can be installed outside the Store.
