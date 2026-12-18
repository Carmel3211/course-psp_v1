#include <pspkernel.h>
#include <pspdebug.h>

PSP_MODULE_INFO("CourseNitro", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);

int exit_callback(int a, int b, void *c) {
    sceKernelExitGame();
    return 0;
}

int callback_thread(SceSize args, void *argp) {
    int id = sceKernelCreateCallback("Exit", exit_callback, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}

int main(void) {
    int t = sceKernelCreateThread("cb", callback_thread, 0x11, 0xFA0, 0, 0);
    if (t >= 0) sceKernelStartThread(t, 0, 0);
    pspDebugScreenInit();
    pspDebugScreenPrintf("COURSE NITRO PSP\n\nEtape 1 OK\n");
    sceKernelSleepThread();
    return 0;
}
