# Validation of 0.18.0

A clean Linux container build (the image pinned in README.md) reproduced both
of the binaries tested on the author's emuMMC console:

```text
c256793e10183af07b2f9ece05c217a332b3602d7376bc924896446aeab80b86  sd/switch/NXCloud/NXCloud.nro
dbe32f24fbb4bc7fe91a16ade1e1a88df853d23af23f50dea33eb711940bd35c  sd/atmosphere/contents/420000004E584357/exefs.nsp
```

All 20 synthetic host regression suites in test.sh passed. Console validation:
Manager startup, remembered Google sign-in, metadata-only comparison of
three titles, background game-exit detection, changed-save capture, resumable
upload into the structured profile folder, SHA-256 and exact size verification
with zero media download, publication and retention/cleanup. Worker measured
about 7.11 MiB process memory, Manager measured about 30.81 MiB heap after
comparison. This does not establish universal compatibility or replace an
independent backup. Earlier builds tested real restore; 0.18.0 retained that
backend and passed synthetic restore tests, but the final console run was
an upload test, not a fresh destructive restore.

No real game save, account details or console log is included.

## 0.19.0 compatibility candidate

All 21 synthetic host suites passed, including the new minimum firmware and
Atmosphère version policy, rejection of stock/unknown environments and
separate sysMMC/emuMMC state paths. Both Switch targets cross-built
successfully using the pinned image.

```text
df1f161478efaaca8203d346aa40f1eac8c9c6d4937f7d192441bb180745b84c  sd/switch/NXCloud/NXCloud.nro
e0d9b3afa8f5241ebc766e6c211bbced66ec1ef862555c79acad92c94658df99  sd/atmosphere/contents/420000004E584357/exefs.nsp
```

The new acceptance policy is not evidence of physical-console compatibility.
0.19.0 has not been tested on a console yet; test in emuMMC first, then in
Atmosphère sysMMC with automatic uploads initially disabled and independent
save backups. Verify the active NAND, library, manual backup, and isolated
auto-upload preference before enabling background transfers. No sysMMC
restore or firmware newer than 23.0.1 has yet been physically tested.

Atmosphère version/NAND detection follows its
[1.12.3 Exosphere configuration interface](https://github.com/Atmosphere-NX/Atmosphere/blob/1.12.3/exosphere/program/source/smc/secmon_smc_info.cpp).

## 0.19.1 — Full RAM title override

0.19.0 was observed on a real emuMMC console with the Manager launched in
full-RAM Application mode: graphics, automatic sign-in and catalog succeeded,
but the three checksum jobs ended without reading local saves. The PM
application PID was treated as a game by the original guard.

0.19.1 allows the foreground Manager only when the PM application PID
matches the Manager's own nonzero process ID, and its applet mode is
Application. The worker still requires no active application before
transferring. Known Manager override PIDs are suppressed in game-exit
detection until the PID changes or exits. Real/unknown processes and failed
PID lookups remain blocked; restore safeguards remain unchanged.

All 21 synthetic suites pass, including self-PID, unrelated/game PID,
failed PM/self lookup, and Manager-exit suppression cases. Both targets build:

```text
3ac6b5b1c1b153338f791c90965c5c9f907b65dab69adaf7c970e3ad55f30479  sd/switch/NXCloud/NXCloud.nro
06cae300eb8eb263bc7ca8ce0c664e7138696bd318050c99675a112f146175e0  sd/atmosphere/contents/420000004E584357/exefs.nsp
```

Physical-console validation on HOS 23.0.1 / Atmosphère 1.12.3 emuMMC passed:
Manager Full RAM startup, remembered Google login, four local account saves,
three successful metadata-only SHA-256 comparisons (zero archive media
bytes downloaded) and worker autostart. No unwanted pending job, event,
or operation lock was observed after app exit. Manager measured heap
30.81 MiB; worker idle process memory 7.11 MiB. This was a read-only
comparison, not a new upload, restore, sysMMC or alternate-firmware test.

## 0.19.2 — NXSaveRelay rename

The Manager, worker, notifications and build output use the new brand.
Cloud root and ownership tags, profile fingerprint domain, archive formats,
SD configuration paths, worker program ID and OAuth session format are
unchanged. All 21 host suites passed; both Switch targets built successfully.
Homebrew metadata confirms NXSaveRelay 0.19.2. Actual console testing of this
renamed build is still pending.

```text
48662b05d2918323c28db2dca0078621647e76792bba5c36f1a0e390b8c5f841  sd/switch/NXSaveRelay/NXSaveRelay.nro
0f123998406612d8b78f9ca35ace80a43faa3e5116b839c301e7b1c87e5ad384  sd/atmosphere/contents/420000004E584357/exefs.nsp
```

## 0.19.3 — interruption recovery candidate

All 21 host suites passed. Recovery cases include a lost chunk response,
restart with a partially accepted range, completed or expired resumable
session, matching/missing/mismatching Drive metadata, checkpoint identity
and local content mismatch, and sealed URI context/tamper rejection.
Manager and 6 MiB worker cross-build passed. Physical console recovery and
peak memory measurements remain pending; no game save was modified by tests.

```text
bd4f589a1907ae8b983ab4bf7b5eb8c69e61983b1178ad519b45597cf2c201bd  sd/switch/NXSaveRelay/NXSaveRelay.nro
504637635e6141d1dcd5898cd0409ede584a11230f311f4db62bf6639cb854f5  sd/atmosphere/contents/420000004E584357/exefs.nsp
```
