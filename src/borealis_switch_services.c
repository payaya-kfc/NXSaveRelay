// Borealis's Switch platform needs system UI services and ROMFS.
// Deliberately leave BSD/socket and curl initialization to the existing NXSaveRelay backend.
#include <switch.h>
void userAppInit(void) {
    appletLockExit();
    romfsInit();
    hidsysInitialize();
    inssInitialize();
    plInitialize(PlServiceType_User);
    setsysInitialize();
    setInitialize();
    psmInitialize();
    nifmInitialize(NifmServiceType_User);
    lblInitialize();
}
void userAppExit(void) {
    lblExit();
    nifmExit();
    psmExit();
    setExit();
    setsysExit();
    plExit();
    inssExit();
    hidsysExit();
    romfsExit();
    appletUnlockExit();
}
