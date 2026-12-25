# NXSaveRelay

**Cloud save backup and restore for Nintendo Switch homebrew.**

NXSaveRelay 0.19.3 (formerly NXCloud) is a standalone save manager for Atmosphère **sysMMC and emuMMC**,
with a Borealis/Deko3D interface and a lightweight background sysmodule.
It stores portable save archives in your own Google Drive. No hosted
NXSaveRelay server, Nintendo Switch Online subscription or OpenPak account
is required. It does not patch the native Horizon Cloud Save interface.

> **Minimum requirements:** Horizon OS **23.0.0 or newer** and compatible
> Atmosphère **1.12.3 or newer**. Both Atmosphère sysMMC and emuMMC are
> accepted; stock firmware is not supported. This is beta software.
> Version 0.18.0 was tested on HOS 23.0.1 / Atmosphère 1.12.3 in emuMMC;
> 0.19.1 also passed the Full RAM metadata comparison on that emuMMC configuration. The 0.19.x branch broadens the version and NAND checks. Other combinations and
> sysMMC have not yet been tested on physical hardware. Back up important
> saves independently. Running CFW on sysMMC may carry console/account
> risks; NXSaveRelay does not prevent Nintendo enforcement.

![NXSaveRelay Manager split-view screenshot](docs/screenshot.png)

*The save library and selected save details (0.18.0 UI, before the rename).*

## Features

- Google OAuth device-code sign-in; remembers the account across restarts.
- Two-column controller-friendly library with game artwork, profile,
  cloud status, archive size and timestamps; Japanese titles supported.
- One library-wide asynchronous comparison when opening the app; manual
  refresh with X. Matching saves disable redundant upload/download.
- Manual backup, download to SD, restore into an existing or new supported
  account save area, and import into another account/profile.
- Per-game **and profile**, per-NAND opt-in automatic upload after a game actually
  closes (HOME or sleep alone does not count).
- Optional background worker autostart, gated to compatible Atmosphère and HOME readiness;
  optional system-wide transfer notifications through Ultrahand.
- Bounded streaming and resumable upload, SHA-256 and exact-size verification
  against Drive metadata before replacing the published archive; normally no
  download of the just-uploaded file. Missing checksum can trigger bounded
  readback verification; mismatch fails closed.
- Restore verifies the archive, keeps a rollback of existing save data,
  checks the destination, and requires physical confirmation.
- One current backup plus up to three previous versions per title/profile.
  Older eligible verified history is moved to Drive Trash, not permanently
  deleted by NXSaveRelay. Drive's own Trash retention rules apply.
- Opt-in diagnostic logging, disabled by default.

### Interrupted uploads and recovery

- An opted-in game session is recorded on SD as soon as the background
  worker observes it, before the game closes. After two idle samples, or
  after a reboot with the worker running, the pending job checks the latest
  committed local save. A manual upload also records a durable intent first;
  the worker retries it, or the Manager retries on next open / X refresh.
- A checkpoint stores the exact title/profile, Drive file and parent IDs,
  prior verified slot, archive size and SHA-256 before transfer. The resumable
  URI is sealed with the existing account key and bound to that checkpoint.
  Recovery queries Drive for the accepted range; an expired/missing session
  restarts safely. A completed staging file is verified without re-uploading.
- A lost publication response is reconciled against the verified catalog.
  The prior backup is not removed until the new object has been verified.
  If the local save changes, recapture; if the remote current slot changes,
  stop and require explicit upload confirmation. Restore and sign-out
  invalidate the associated pending jobs and checkpoints.
- Retry uses bounded timeouts and backoff; sleep/airplane mode do not count
  as game closure. There is no unsaved-RAM recovery or guarantee against SD
  corruption, an unobserved game session, revoked OAuth or a disabled worker.
  The sealed resumable URI and account key are sensitive; do not share them.

### Drive organization

```text
NXCloud/
  <16-character Title ID>/
    <profile fingerprint>/
      Latest.bin
      History/
        <previous verified archives>
```

The `NXCloud` Drive root, `nxcloud*` ownership properties, profile fingerprints,
SD configuration directories and worker program ID remain unchanged for
compatibility with existing NXCloud backups and remembered Google sessions.
The rename does not move, duplicate or delete existing saves.

New uploads stage directly inside the appropriate profile folder. Older
verified flat-layout archives can migrate one way into this structure.
Archive files are not encrypted by NXSaveRelay; this enables portable recovery
with an explicitly selected compatible profile. They contain personal game
save data: keep them private. OAuth session data is separate, stored on SD,
and protected with a local key; someone who obtains both the vault and the
key may access the remembered session. Do not share either.

### Using both NAND environments

When both NANDs share an SD card, the Google session, diagnostics and
worker start/stop/autostart settings are shared, but auto-upload preferences,
queued jobs, close events, operation locks and restore fences are kept
separately. Existing emuMMC preferences remain in their original location;
sysMMC uses a separate state directory and auto-upload is initially off for
every game/profile there. A queued job from one NAND is never consumed on
the other. Sign-out clears pending jobs from both NANDs before relinking
another Google account.

Cloud archives are still keyed by title and profile, not NAND. If the same
profile UID was cloned between sysMMC and emuMMC, both intentionally share
one Latest.bin and its History. Before playing on the other NAND, restore
the newest backup if needed. Enabling automatic uploads on both without
syncing first can replace Latest.bin with progress from the other NAND;
prior verified versions remain available according to the retention limit.
The Manager displays the active NAND in Settings and the restore confirmation.

### Architecture and limits

The Manager is a foreground NRO; the worker is a separate background
sysmodule (6 MiB reserved heap; about 7.1 MiB process memory in the tested
build). The measured Manager heap after a library scan was about 31 MiB;
this is not its total graphics/process memory. The worker does not render
the GUI. Local capture is read-only; live restore requires a closed game.
Current archive limit: 128 MiB and 4,096 entries; ordinary account saves
only. Not every game's save format or save allocation is supported.
Keep an independent backup; don't treat auto-upload as a replacement for it.

## Build from source

### Requirements

- Git and its submodule support.
- A Linux build host (or a Linux VM/container).
- Recommended: Podman or Docker, with the devkitPro devkitA64 image.
- Native equivalent: devkitPro/devkitA64, libnx, Switch tools (nacptool,
  elf2nro, elf2nso, npdmtool, build_pfs0), CMake, Ninja, uam shader compiler,
  Switch curl, zlib, mbed TLS and Borealis Switch dependencies (including
  deko3d and FreeType). Use the official [devkitPro toolchain](https://devkitpro.org/wiki/Getting_Started).

Clone the repository **with submodules**:

```sh
git clone --recurse-submodules https://github.com/payaya-kfc/NXSaveRelay.git
cd NXSaveRelay
```

If already cloned without submodules:

```sh
git submodule update --init --recursive
```

Borealis is pinned to the exact revision listed in BOREALIS-REVISION.txt.
Do not update it independently when reproducing this build.

### Recommended: container build

On an x86-64 Linux host with Podman:

```sh
podman run --rm --network=none --userns=keep-id --security-opt label=disable \
  -v "$PWD:/work:rw" -w /work \
  docker.io/devkitpro/devkita64@sha256:82575ea78651b530b2e232bb3799cfd1fe331514e053d5f724bb4b28191fb79d \
  sh -c './build.sh && ./build-worker.sh'
```

This is the tested toolchain image digest; if the registry no longer serves
it, use a compatible devkitA64 image and rebuild/test before installing.
Docker users can use the same image/command with `docker run --rm
--network=none -v "$PWD:/work:rw" -w /work` (omit Podman-specific flags).
The build itself does not require Google credentials or network access
once dependencies have been fetched.

Tested toolchain: devkitA64 r29.2, libnx 4.12.0, switch-tools 1.13.1,
CMake 3.31.6, Ninja 1.11.1, curl 7.69.1, mbed TLS 2.28.10 and zlib 1.3.1.

### Native build

With the above dependencies installed and DEVKITPRO exported:

```sh
./build.sh
./build-worker.sh
```

Generated files:

| File | Purpose |
|---|---|
| `sd/switch/NXSaveRelay/NXSaveRelay.nro` | Manager |
| `sd/atmosphere/contents/420000004E584357/exefs.nsp` | Background worker |

### Host regression tests

Run on a Linux host with a C/C++ compiler and mbed TLS **2.x** development
headers/libraries (e.g. Debian 12: `build-essential libmbedtls-dev`).

```sh
./test.sh
```

The 21 suites use synthetic data, not a Google account or real saves.
They cover streaming, resume/retry, restore rollback, validation, exact-slot
organization and retention, SHA-256 proof, profile isolation, UTF-8 and
worker policy and firmware/NAND eligibility. The 0.18.0 build has also passed actual console startup,
metadata comparison and a real changed-save automatic upload.

## Mandatory: create your own Google Cloud project

**Every builder must use their own Google Cloud project and OAuth client.**
This repository includes no registered client, secret, token, developer
account or personal save. Do not use the maintainer's Google Cloud project
or credentials. A Google account by itself is not enough: you must configure
OAuth for a limited-input device.

1. Go to [Google Cloud Console](https://console.cloud.google.com/) and create
   a new project under your own account.
2. With that project selected, go to **APIs & Services → Library** and enable
   the **Google Drive API**.
3. Open **Google Auth Platform → Branding** (or OAuth consent screen).
   Configure your own app name, support email and developer contact.
   Use your own branding and policy links if required by Google.
4. Under **Audience**, configure your own eligible audience (External for a
   normal personal Google account). While testing, add your Google account
   to **Test users**. Under **Data Access**, add only
   `https://www.googleapis.com/auth/drive.file`. Do not request full Drive
   access.
5. Under **Clients → Create client**, select **TVs and Limited Input devices**,
   not Desktop, Web or a service account. Save the OAuth client ID and secret.
6. Copy `examples/google-client.example.json` to a **private** file called
   `google-client.json` and replace the placeholders with your own values.
   The app also accepts Google's downloaded JSON if it uses an
   `installed` object with these fields. Do not commit the resulting file.
7. Copy that private file to the root of your Switch SD card at
   `/config/NXCloudDrive/google-client.json`. This legacy directory name is
   intentional; the Manager and worker both use it.

External projects in **Testing** normally issue refresh tokens which expire
after seven days for this scope. If you want persistent sign-in, follow
Google's policy and publish your own project to Production when eligible;
complete branding/verification requirements where applicable, then sign out
and link again to obtain a new token. Production is not a guarantee of
permanent login: revocation, inactivity, policies or security changes can
still require reauthorization. See Google's
[device-code flow documentation](https://developers.google.com/identity/protocols/oauth2/limited-input-device)
and [refresh-token expiration rules](https://developers.google.com/identity/protocols/oauth2#expiration).

The `drive.file` scope is deliberately limited to files accessible to the
OAuth app. A different Cloud project may not have permission to access
archives created by the previous OAuth app, even for the same Google user.
Keep portable copies of important saves before switching projects. Do not
grant broader access as a workaround.

## Install and use

1. Back up the SD and critical saves. Boot compatible Atmosphère in sysMMC or emuMMC (not stock firmware).
2. Copy the generated `sd/` contents to the SD root, and install your own
   private OAuth JSON at the path above. No autostart flag is prepackaged.
3. Close all games, enter Homebrew Menu through Album or hold R while starting a title for full-RAM Application mode, and launch NXSaveRelay.
   Select L (Google account), open the offered URL on your own phone or PC,
   enter the displayed code and approve the requested Drive scope.
4. Wait for the first library scan. Select a game/profile and press A for
   actions. Start with a manual upload; confirm a verified current archive
   exists on Drive before testing restore.
5. Open Settings with B; verify the current NAND, select worker start (Minus), then enable per-slot Auto Upload from Save Options if desired. Enable Start with system
   (ZR, confirm) only after manual worker testing passes. The worker waits
   for HOME readiness on reboot. Close a game completely to trigger upload.
6. For system-wide popups install a compatible
   [Ultrahand Overlay](https://github.com/ppkantorski/Ultrahand-Overlay)
   separately, with its notification feature configured. NXSaveRelay still
   works without Ultrahand; system-wide popups then are not guaranteed.

### Controls

| Input | Action |
|---|---|
| D-pad / left stick Up/Down | Select game/profile or menu entry |
| A | Save Options / select or confirm |
| B | Back, cancel, or Settings |
| R | Upload selected save |
| Y | Download/restore selected save |
| ZL | Select alternative restore profile / export to SD |
| L | Link or sign out of Google |
| Minus | Start/stop worker |
| ZR | Toggle worker autostart (confirm) |
| Right stick click | Toggle diagnostics |
| Right (Settings) | Repair cloud organization (confirm) |
| X | Refresh library |
| + | Exit Manager |

Live restore requires holding **ZL + ZR and pressing A** at the confirmation.
Check the title, destination profile and rollback warning before doing so.
SD-only exports are under `/config/NXCloudManager/downloads/`.

### Upgrading or recovering

Close games and the Manager; use the Manager's stop-worker action (Minus)
first, then exit. Verify worker.ready and operation.lock are absent; avoid
replacing the worker while an upload is pending. Disable its autostart if
necessary. Back up the previous binaries before copying new ones. When upgrading from
NXCloud, remove the old `/switch/NXCloud/NXCloud.nro` after installing the
new `/switch/NXSaveRelay/NXSaveRelay.nro` to avoid duplicate menu entries.
Keep `/config/NXCloudDrive/` and `/config/NXCloudManager/` intact. Reboot
after changing the worker. If there is a boot issue, power off, use a safe
SD access method such as Hekate USB Tool, and remove **only**
`atmosphere/contents/420000004E584357/flags/boot2.flag`; this prevents
NXSaveRelay from starting at boot. Preserve save archives, account state and
recovery files. To remove the app, stop the worker and remove only its
specific NRO and program-ID directory; don't delete actual save data.

Optional logs are under `/config/NXCloudManager/`. Enable for troubleshooting
and turn off afterward. Redact profile/game identifiers, paths and any
account-related material before sharing diagnostic logs. Never share the
OAuth client JSON, session files, SD backups or raw save archives.

## Project status and credits

0.19.3 adds interruption recovery; 0.19.2 renamed the project to NXSaveRelay without changing the save or
account formats. 0.19.1 was a beta compatibility and full-RAM update. On emuMMC, 0.19.0 passed startup, sign-in and the library catalog; its full-RAM checksum guard needed a correction. 0.19.1 permits the foreground Manager’s own verified application PID and continues to block unrelated running applications and failed PM queries. The worker suppresses known Manager PID exits. The 0.19.1 Full RAM console comparison passed: all three cloud-backed local saves synchronized without downloading archives, and the background worker started without creating spurious queued jobs. Support for
other cloud providers is a possible future direction, not an implemented
feature.

NXSaveRelay's original source is released under the [MIT License](LICENSE).
You may use, modify, redistribute, and build entirely new applications from
it, including commercial derivatives, provided the copyright and license
notice are preserved in copies or substantial portions of the code.
Third-party code and assets retain their original licenses. See
[third-party notices](docs/THIRD-PARTY.md) and licenses/.

NXSaveRelay is an independent homebrew project, not affiliated with Nintendo
or Google.

## A note from Payaya

I won't be going on a promotional tour of Reddit, GBATemp, or any other
platform for this project. NXSaveRelay was built entirely through vibe coding.
My contributions? Setting the direction, testing builds on actual hardware,
and serving as Chief Electricity & Token Bill Officer.

If you've somehow stumbled upon this repository in the wild, congratulations!
Feel free to clone the source, improve it, take it in a completely different
direction, or turn it into an entirely new app. That's what the MIT license
is for. Have fun, and may your saves be safe.

**Payaya**
