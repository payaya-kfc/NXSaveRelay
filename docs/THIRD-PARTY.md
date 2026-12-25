# Third-party software

NXSaveRelay uses [Borealis](https://github.com/XITRIX/borealis), pinned by the Git
submodule and BOREALIS-REVISION.txt. Borealis and its embedded dependencies
retain their upstream licenses and notices. The submodule is not a copy of
its Git history in this repository.

The cJSON implementation in src/cJSON.c and src/cJSON.h is MIT-licensed.
The build uses devkitPro/devkitA64, libnx, curl, zlib, mbed TLS and the
libraries and assets brought in by Borealis. See licenses/ and the
dependency distributions for their respective terms. No copyright in
those third-party components is claimed by NXSaveRelay.

Ultrahand is an optional separately installed application; NXSaveRelay
writes notification messages to its documented/configured notification
directory rather than bundling Ultrahand.
