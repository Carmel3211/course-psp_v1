#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>

PSP_MODULE_INFO("CourseNitro", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

/* ===== REGLAGES ===== */
#define HW 16.0f          /* demi-largeur de la piste */
#define SPD_MAX 45.0f     /* vitesse max normale */
#define SPD_NITRO 115.0f  /* vitesse max avec nitro */
#define ACC 25.0f         /* acceleration normale */
#define ACC_NITRO 55.0f   /* acceleration nitro */
/* ==================== */

#define BUF_W 512
#define SCR_W 480
#define SCR_H 272
#define MAXV 12000
#define VT (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D)

#define NP 13
#define SUB 24
#define NS (NP * SUB)
#define WR(i) ((((i) % NS) + NS) % NS)

typedef struct { unsigned int c; float x, y, z; } Vtx;

static unsigned int __attribute__((aligned(16))) list[262144];
static Vtx __attribute__((aligned(16))) buf[MAXV];
static int nv = 0;
static float camx, camy, camz, camyaw, campitch;

static const float CP[NP][2] = {
    {0, 0}, {0, -250}, {60, -450}, {220, -560}, {420, -520},
    {520, -380}, {450, -220}, {300, -130}, {300, 20},
    {400, 150}, {330, 300}, {120, 330}, {-60, 220}
};
static float cx[NS], cz[NS], trx[NS], trz[NS], ttx[NS], ttz[NS];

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

static void quadxz(unsigned int c, float y,
                   float x0, float z0, float x1, float z1,
                   float x2, float z2, float x3, float z3) {
    float a[3] = {x0, y, z0};
    float b[3] = {x1, y, z1};
    float d[3] = {x2, y, z2};
    float e[3] = {x3, y, z3};
    quad(c, a, b, d, e);
}

static void flat(unsigned int c, float x0, float z0, float x1, float z1, float y) {
    quadxz(c, y, x0, z0, x1, z0, x1, z1, x0, z1);
}

static void box(unsigned int c, float bx, float by, float bz, float ang,
                float w, float h, float l) {
    float rx = cosf(ang), rz = sinf(ang);
    float fx = sinf(ang), fz = -cosf(ang);
    float p[8][3];
    for (int i = 0; i < 8; i++) {
        float sx = (i & 1) ? 0.5f : -0.5f;
        float sy = (i & 2) ? 0.5f : -0.5f;
        float sz = (i & 4) ? 0.5f : -0.5f;
        p[i][0] = bx + rx * sx * w + fx * sz * l;
        p[i][1] = by + sy * h;
        p[i][2] = bz + rz * sx * w + fz * sz * l;
    }
    quad(shade(c, 1.2f), p[2], p[3], p[7], p[6]);
    quad(shade(c, 0.9f), p[4], p[5], p[7], p[6]);
    quad(shade(c, 0.7f), p[0], p[1], p[3], p[2]);
    quad(shade(c, 0.8f), p[0], p[2], p[6], p[4]);
    quad(shade(c, 0.8f), p[1], p[3], p[7], p[5]);
}

static void buildTrack(void) {
    for (int i = 0; i < NP; i++) {
        const float *p0 = CP[(i + NP - 1) % NP];
        const float *p1 = CP[i];
        const float *p2 = CP[(i + 1) % NP];
        const float *p3 = CP[(i + 2) % NP];
        for (int s = 0; s < SUB; s++) {
            float t = s / (float)SUB, t2 = t * t, t3 = t2 * t;
            int k = i * SUB + s;
            cx[k] = 0.5f * ((2 * p1[0]) + (-p0[0] + p2[0]) * t +
                    (2 * p0[0] - 5 * p1[0] + 4 * p2[0] - p3[0]) * t2 +
                    (-p0[0] + 3 * p1[0] - 3 * p2[0] + p3[0]) * t3);
            cz[k] = 0.5f * ((2 * p1[1]) + (-p0[1] + p2[1]) * t +
                    (2 * p0[1] - 5 * p1[1] + 4 * p2[1] - p3[1]) * t2 +
                    (-p0[1] + 3 * p1[1] - 3 * p2[1] + p3[1]) * t3);
        }
    }
    for (int k = 0; k < NS; k++) {
        int a = WR(k - 1), b = WR(k + 1);
        float dx = cx[b] - cx[a], dz = cz[b] - cz[a];
        float l = sqrtf(dx * dx + dz * dz);
        ttx[k] = dx / l;
        ttz[k] = dz / l;
        trx[k] = -ttz[k];
        trz[k] = ttx[k];
    }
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

    buildTrack();
    initGu();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    int st = NS - 4;
    float px = cx[st], pz = cz[st];
    float ang = atan2f(ttx[st], -ttz[st]);
    float camang = ang, spd = 0;
    const float dt = 1.0f / 60.0f;
    float ang0 = atan2f(ttx[0], -ttz[0]);

    while (1) {
        SceCtrlData pad;
        sceCtrlPeekBufferPositive(&pad, 1);

        float steer = ((int)pad.Lx - 128) / 128.0f;
        if (fabsf(steer) < 0.15f) steer = 0;
        if (pad.Buttons & PSP_CTRL_LEFT) steer = -1;
        if (pad.Buttons & PSP_CTRL_RIGHT) steer = 1;
        int nitro = (pad.Buttons & PSP_CTRL_CIRCLE) != 0;
        float maxs = nitro ? SPD_NITRO : SPD_MAX;

        if (pad.Buttons & PSP_CTRL_CROSS) spd += (nitro ? ACC_NITRO : ACC) * dt;
        else if (spd > 0) spd -= 8.0f * dt;
        else if (spd < 0) spd += 8.0f * dt;
        if (spd > maxs) spd -= 30.0f * dt;
        if (pad.Buttons & PSP_CTRL_SQUARE) spd -= 60.0f * dt;
        if (spd < -10.0f) spd = -10.0f;

        float k = spd / 15.0f;
        if (k > 1) k = 1;
        if (k < -1) k = -1;
        float turn = 2.0f - fabsf(spd) / 70.0f;
        if (turn < 0.8f) turn = 0.8f;
        ang += steer * turn * dt * k;

        px += sinf(ang) * spd * dt;
        pz -= cosf(ang) * spd * dt;

        int best = 0;
        float bd = 1e18f;
        for (int i = 0; i < NS; i++) {
            float dx = px - cx[i], dz = pz - cz[i];
            float d = dx * dx + dz * dz;
            if (d < bd) { bd = d; best = i; }
        }
        float lat = (px - cx[best]) * trx[best] + (pz - cz[best]) * trz[best];
        float al = fabsf(lat);
        if (al > HW && spd > 15.0f) spd -= 40.0f * dt;
        if (al > HW + 8.0f) {
            float side = (lat > 0) ? 1.0f : -1.0f;
            float ex = al - (HW + 8.0f);
            px -= trx[best] * side * ex;
            pz -= trz[best] * side * ex;
            spd *= 0.97f;
        }

        camang += (ang - camang) * 0.1f;
        camx = px - sinf(camang) * 10.0f;
        camz = pz + cosf(camang) * 10.0f;
        camy = 4.0f;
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

        for (int o = -8; o <= 60; o++) {
            int j = WR(best + o), n = WR(best + o + 1);
            float lx0 = cx[j] - trx[j] * HW, lz0 = cz[j] - trz[j] * HW;
            float rx0 = cx[j] + trx[j] * HW, rz0 = cz[j] + trz[j] * HW;
            float lx1 = cx[n] - trx[n] * HW, lz1 = cz[n] - trz[n] * HW;
            float rx1 = cx[n] + trx[n] * HW, rz1 = cz[n] + trz[n] * HW;

            unsigned int rc = rgb(70, 70, 75);
            if ((j / 4) & 1) rc = rgb(78, 78, 84);
            if (j == 0) rc = rgb(245, 245, 245);
            quadxz(rc, 0.02f, lx0, lz0, rx0, rz0, rx1, rz1, lx1, lz1);

            unsigned int cc = (j & 1) ? rgb(220, 30, 30) : rgb(240, 240, 240);
            quadxz(cc, 0.03f,
                   lx0 - trx[j] * 2.0f, lz0 - trz[j] * 2.0f, lx0, lz0,
                   lx1, lz1, lx1 - trx[n] * 2.0f, lz1 - trz[n] * 2.0f);
            quadxz(cc, 0.03f,
                   rx0, rz0, rx0 + trx[j] * 2.0f, rz0 + trz[j] * 2.0f,
                   rx1 + trx[n] * 2.0f, rz1 + trz[n] * 2.0f, rx1, rz1);

            if (!(j & 1) && j != 0) {
                quadxz(rgb(255, 255, 255), 0.03f,
                       cx[j] - trx[j] * 0.3f, cz[j] - trz[j] * 0.3f,
                       cx[j] + trx[j] * 0.3f, cz[j] + trz[j] * 0.3f,
                       cx[n] + trx[n] * 0.3f, cz[n] + trz[n] * 0.3f,
                       cx[n] - trx[n] * 0.3f, cz[n] - trz[n] * 0.3f);
            }
        }

        int n1 = nv;

        for (int o = -8; o <= 60; o++) {
            int j = WR(best + o);
            if ((j % 3) == 0) {
                for (int side = -1; side <= 1; side += 2) {
                    float tx = cx[j] + trx[j] * side * (HW + 7.0f);
                    float tz = cz[j] + trz[j] * side * (HW + 7.0f);
                    box(rgb(100, 60, 30), tx, 1.5f, tz, 0, 0.8f, 3.0f, 0.8f);
                    box(rgb(30, 110, 40), tx, 4.5f, tz, 0, 3.5f, 3.5f, 3.5f);
                }
            }
        }

        {
            float dx = px - cx[0], dz = pz - cz[0];
            if (dx * dx + dz * dz < 90000.0f) {
                for (int side = -1; side <= 1; side += 2) {
                    box(rgb(120, 120, 130), cx[0] + trx[0] * side * (HW + 2.5f), 4.5f,
                        cz[0] + trz[0] * side * (HW + 2.5f), ang0, 1.2f, 9.0f, 1.2f);
                }
                box(rgb(200, 30, 30), cx[0], 9.5f, cz[0], ang0, 2.0f * (HW + 2.5f) + 1.2f, 1.6f, 1.0f);
            }
        }

        float fx = sinf(ang), fz = -cosf(ang);
        float rx = cosf(ang), rz = sinf(ang);
        box(rgb(200, 20, 20), px, 0.7f, pz, ang, 1.9f, 0.6f, 4.2f);
        box(rgb(40, 40, 60), px - fx * 0.3f, 1.2f, pz - fz * 0.3f, ang, 1.5f, 0.5f, 2.0f);
        for (int a = -1; a <= 1; a += 2) {
            for (int b = -1; b <= 1; b += 2) {
                box(rgb(20, 20, 20),
                    px + rx * a * 1.0f + fx * b * 1.4f, 0.4f,
                    pz + rz * a * 1.0f + fz * b * 1.4f,
                    ang, 0.4f, 0.8f, 0.8f);
            }
        }

        float fov = 75.0f;
        if (spd > SPD_MAX) fov += (spd - SPD_MAX) * 0.25f;

        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xFFEBCE87);
        sceGuClearDepth(0);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

        sceGumMatrixMode(GU_PROJECTION);
        sceGumLoadIdentity();
        sceGumPerspective(fov, 16.0f / 9.0f, 1.0f, 1000.0f);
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
