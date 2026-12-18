#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>

PSP_MODULE_INFO("CourseNitro", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

#define BUF_W 512
#define SCR_W 480
#define SCR_H 272
#define MAXV 12000
#define VT (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D)

typedef struct { unsigned int c; float x, y, z; } Vtx;

static unsigned int __attribute__((aligned(16))) list[262144];
static Vtx __attribute__((aligned(16))) buf[MAXV];
static int nv = 0;
static float camx, camy, camz, camyaw, campitch;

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

static unsigned int rgb(int r, int g, int b) {
    return 0xFF000000u | (b << 16) | (g << 8) | r;
}

static unsigned int shade(unsigned int c, float k) {
    int r = (int)((c & 255) * k);
    int g = (int)(((c >> 8) & 255) * k);
    int b = (int)(((c >> 16) & 255) * k);
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return rgb(r, g, b);
}

static void vert(unsigned int c, float wx, float wy, float wz) {
    float rx = wx - camx, ry = wy - camy, rz = wz - camz;
    float cy = cosf(camyaw), sy = sinf(camyaw);
    float x = rx * cy + rz * sy;
    float z = -rx * sy + rz * cy;
    float cp = cosf(campitch), sp = sinf(campitch);
    float y2 = ry * cp - z * sp;
    float z2 = ry * sp + z * cp;
    buf[nv].c = c;
    buf[nv].x = x;
    buf[nv].y = y2;
    buf[nv].z = z2;
    nv++;
}

static void quad(unsigned int c, float *a, float *b, float *d, float *e) {
    if (nv + 6 > MAXV) return;
    vert(c, a[0], a[1], a[2]);
    vert(c, b[0], b[1], b[2]);
    vert(c, d[0], d[1], d[2]);
    vert(c, a[0], a[1], a[2]);
    vert(c, d[0], d[1], d[2]);
    vert(c, e[0], e[1], e[2]);
}

static void flat(unsigned int c, float x0, float z0, float x1, float z1, float y) {
    float a[3] = {x0, y, z0};
    float b[3] = {x1, y, z0};
    float d[3] = {x1, y, z1};
    float e[3] = {x0, y, z1};
    quad(c, a, b, d, e);
}

static void box(unsigned int c, float cx, float cy, float cz, float ang,
                float w, float h, float l) {
    float rx = cosf(ang), rz = sinf(ang);
    float fx = sinf(ang), fz = -cosf(ang);
    float p[8][3];
    for (int i = 0; i < 8; i++) {
        float sx = (i & 1) ? 0.5f : -0.5f;
        float sy = (i & 2) ? 0.5f : -0.5f;
        float sz = (i & 4) ? 0.5f : -0.5f;
        p[i][0] = cx + rx * sx * w + fx * sz * l;
        p[i][1] = cy + sy * h;
        p[i][2] = cz + rz * sx * w + fz * sz * l;
    }
    quad(shade(c, 1.2f), p[2], p[3], p[7], p[6]);
    quad(shade(c, 0.9f), p[4], p[5], p[7], p[6]);
    quad(shade(c, 0.7f), p[0], p[1], p[3], p[2]);
    quad(shade(c, 0.8f), p[0], p[2], p[6], p[4]);
    quad(shade(c, 0.8f), p[1], p[3], p[7], p[5]);
}

static void initGu(void) {
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_W);
    sceGuDispBuffer(SCR_W, SCR_H, (void *)0x88000, BUF_W);
    sceGuDepthBuffer((void *)0x110000, BUF_W);
    sceGuOffset(2048 - (SCR_W / 2), 2048 - (SCR_H / 2));
    sceGuViewport(2048, 2048, SCR_W, SCR_H);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuShadeModel(GU_SMOOTH);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

int main(void) {
    int t = sceKernelCreateThread("cb", callback_thread, 0x11, 0xFA0, 0, 0);
    if (t >= 0) sceKernelStartThread(t, 0, 0);

    initGu();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    float px = 0, pz = 0, ang = 0, spd = 0, camang = 0;
    const float dt = 1.0f / 60.0f;

    while (1) {
        SceCtrlData pad;
        sceCtrlPeekBufferPositive(&pad, 1);

        float steer = ((int)pad.Lx - 128) / 128.0f;
        if (fabsf(steer) < 0.15f) steer = 0;
        if (pad.Buttons & PSP_CTRL_LEFT) steer = -1;
        if (pad.Buttons & PSP_CTRL_RIGHT) steer = 1;
        int nitro = (pad.Buttons & PSP_CTRL_CIRCLE) != 0;
        float maxs = nitro ? 70.0f : 45.0f;

        if (pad.Buttons & PSP_CTRL_CROSS) spd += (nitro ? 40.0f : 25.0f) * dt;
        else if (spd > 0) spd -= 8.0f * dt;
        else if (spd < 0) spd += 8.0f * dt;
        if (pad.Buttons & PSP_CTRL_SQUARE) spd -= 50.0f * dt;
        if (fabsf(px) > 10.0f && spd > 15.0f) spd -= 30.0f * dt;
        if (spd > maxs) spd = maxs;
        if (spd < -10.0f) spd = -10.0f;

        float k = spd / 15.0f;
        if (k > 1) k = 1;
        if (k < -1) k = -1;
        ang += steer * 1.8f * dt * k;

        px += sinf(ang) * spd * dt;
        pz -= cosf(ang) * spd * dt;
        if (pz < -3000.0f) pz = -3000.0f;
        if (pz > 50.0f) pz = 50.0f;

        camang += (ang - camang) * 0.1f;
        camx = px - sinf(camang) * 9.0f;
        camz = pz + cosf(camang) * 9.0f;
        camy = 3.5f;
        camyaw = camang;
        campitch = 0.18f;

        nv = 0;

        int gx = (int)floorf(px / 100.0f);
        int gz = (int)floorf(pz / 100.0f);
        for (int i = -5; i <= 5; i++) {
            for (int j = -5; j <= 5; j++) {
                int tx = gx + i, tz = gz + j;
                unsigned int c = ((tx + tz) & 1) ? rgb(60, 140, 60) : rgb(72, 158, 72);
                flat(c, tx * 100.0f, tz * 100.0f, (tx + 1) * 100.0f, (tz + 1) * 100.0f, 0.0f);
            }
        }

        int s0 = (int)floorf((pz - 200.0f) / 5.0f);
        int s1 = (int)floorf((pz + 60.0f) / 5.0f);
        if (s0 < -600) s0 = -600;
        if (s1 > 11) s1 = 11;
        for (int s = s0; s <= s1; s++) {
            float z0 = s * 5.0f;
            unsigned int cc = (s & 1) ? rgb(220, 30, 30) : rgb(240, 240, 240);
            flat(rgb(70, 70, 75), -10.0f, z0, 10.0f, z0 + 5.0f, 0.02f);
            flat(cc, -11.0f, z0, -10.0f, z0 + 5.0f, 0.03f);
            flat(cc, 10.0f, z0, 11.0f, z0 + 5.0f, 0.03f);
            if (!(s & 1)) flat(rgb(255, 255, 255), -0.2f, z0, 0.2f, z0 + 2.5f, 0.03f);
        }

        int n1 = nv;

        for (int s = s0; s <= s1; s++) {
            if ((s & 3) == 0) {
                float z0 = s * 5.0f;
                for (int side = -1; side <= 1; side += 2) {
                    float x = side * 16.0f;
                    box(rgb(100, 60, 30), x, 1.5f, z0, 0, 0.8f, 3.0f, 0.8f);
                    box(rgb(30, 110, 40), x, 4.5f, z0, 0, 3.5f, 3.5f, 3.5f);
                }
            }
        }

        float fx = sinf(ang), fz = -cosf(ang);
        box(rgb(200, 20, 20), px, 0.7f, pz, ang, 1.9f, 0.6f, 4.2f);
        box(rgb(40, 40, 60), px - fx * 0.3f, 1.2f, pz - fz * 0.3f, ang, 1.5f, 0.5f, 2.0f);
        float rx = cosf(ang), rz = sinf(ang);
        for (int a = -1; a <= 1; a += 2) {
            for (int b = -1; b <= 1; b += 2) {
                box(rgb(20, 20, 20),
                    px + rx * a * 1.0f + fx * b * 1.4f, 0.4f,
                    pz + rz * a * 1.0f + fz * b * 1.4f,
                    ang, 0.4f, 0.8f, 0.8f);
            }
        }

        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xFFEBCE87);
        sceGuClearDepth(0);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

        sceGumMatrixMode(GU_PROJECTION);
        sceGumLoadIdentity();
        sceGumPerspective(75.0f, 16.0f / 9.0f, 1.0f, 1000.0f);
        sceGumMatrixMode(GU_VIEW);
        sceGumLoadIdentity();
        sceGumMatrixMode(GU_MODEL);
        sceGumLoadIdentity();

        sceKernelDcacheWritebackAll();
        sceGuDisable(GU_DEPTH_TEST);
        sceGumDrawArray(GU_TRIANGLES, VT, n1, 0, buf);
        sceGuEnable(GU_DEPTH_TEST);
        sceGumDrawArray(GU_TRIANGLES, VT, nv - n1, 0, buf + n1);

        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }
    return 0;
}
