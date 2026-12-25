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
