#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>

PSP_MODULE_INFO("CourseNitro", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

/* ===== REGLAGES ===== */
#define NB_TOURS 3
#define HW 16.0f
#define SPD_MAX 45.0f
#define SPD_NITRO 115.0f
#define ACC 25.0f
#define ACC_NITRO 55.0f
#define NITRO_USE 20.0f
#define NITRO_RECH 8.0f
#define NB_IA 3
#define IA_NIVEAU 1.0f
/* ==================== */

#define BUF_W 512
#define SCR_W 480
#define SCR_H 272
#define MAXV 14000
#define MAXV2 3000
#define VT (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D)
#define VT2 (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)

#define NP 13
#define SUB 24
#define NS (NP * SUB)
#define WR(i) ((((i) % NS) + NS) % NS)

typedef struct { unsigned int c; float x, y, z; } Vtx;
typedef struct {
    float s, spd, off, vmax, x, z, a;
    int lap;
    unsigned int col;
} Car;

static unsigned int __attribute__((aligned(16))) list[262144];
static Vtx __attribute__((aligned(16))) buf[MAXV];
static Vtx __attribute__((aligned(16))) buf2[MAXV2];
static int nv = 0, nv2 = 0;
static float camx, camy, camz, camyaw, campitch;

static const float CP[NP][2] = {
    {0, 0}, {0, -250}, {60, -450}, {220, -560}, {420, -520},
    {520, -380}, {450, -220}, {300, -130}, {300, 20},
    {400, 150}, {330, 300}, {120, 330}, {-60, 220}
};
static float cx[NS], cz[NS], trx[NS], trz[NS], ttx[NS], ttz[NS], slen[NS];
static Car ia[NB_IA];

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

/* ---------- 3D ---------- */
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

static void drawCar(unsigned int col, float x, float z, float a) {
    float fx = sinf(a), fz = -cosf(a);
    float rx = cosf(a), rz = sinf(a);
    box(col, x, 0.7f, z, a, 1.9f, 0.6f, 4.2f);
    box(rgb(40, 40, 60), x - fx * 0.3f, 1.2f, z - fz * 0.3f, a, 1.5f, 0.5f, 2.0f);
    for (int i = -1; i <= 1; i += 2) {
        for (int j = -1; j <= 1; j += 2) {
            box(rgb(20, 20, 20),
                x + rx * i * 1.0f + fx * j * 1.4f, 0.4f,
                z + rz * i * 1.0f + fz * j * 1.4f,
                a, 0.4f, 0.8f, 0.8f);
        }
    }
}

/* ---------- 2D (affichage tete haute) ---------- */
static void q2(unsigned int c, float ax, float ay, float bx, float by,
               float dx, float dy, float ex, float ey) {
    if (nv2 + 6 > MAXV2) return;
    Vtx *v = &buf2[nv2];
    v[0] = (Vtx){c, ax, ay, 0.0f};
    v[1] = (Vtx){c, bx, by, 0.0f};
    v[2] = (Vtx){c, dx, dy, 0.0f};
    v[3] = (Vtx){c, ax, ay, 0.0f};
    v[4] = (Vtx){c, dx, dy, 0.0f};
    v[5] = (Vtx){c, ex, ey, 0.0f};
    nv2 += 6;
}

static void r2(unsigned int c, float x0, float y0, float x1, float y1) {
    q2(c, x0, y0, x1, y0, x1, y1, x0, y1);
}

static void digit(int d, float x, float y, float w, float h, float t, unsigned int c) {
    static const unsigned char S[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
    unsigned char m = S[d % 10];
    if (m & 1)  r2(c, x, y, x + w, y + t);
    if (m & 2)  r2(c, x + w - t, y, x + w, y + h * 0.5f);
    if (m & 4)  r2(c, x + w - t, y + h * 0.5f, x + w, y + h);
    if (m & 8)  r2(c, x, y + h - t, x + w, y + h);
    if (m & 16) r2(c, x, y + h * 0.5f, x + t, y + h);
    if (m & 32) r2(c, x, y, x + t, y + h * 0.5f);
    if (m & 64) r2(c, x, y + h * 0.5f - t * 0.5f, x + w, y + h * 0.5f + t * 0.5f);
}

static float num(int v, int n, float x, float y, float w, float h, float t, unsigned int c) {
    int div = 1;
    for (int i = 1; i < n; i++) div *= 10;
    if (v < 0) v = 0;
    for (int i = 0; i < n; i++) {
        digit((v / div) % 10, x, y, w, h, t, c);
        div /= 10;
        x += w + t * 1.5f;
    }
    return x;
}

static float timeW(float w, float t) {
    return 6.0f * (w + 1.5f * t) + 2.0f * 3.0f * t;
}

static void drawTime(int cs, float x, float y, float w, float h, float t, unsigned int c) {
    x = num((cs / 6000) % 100, 2, x, y, w, h, t, c);
    r2(c, x, y + h * 0.3f, x + t, y + h * 0.3f + t);
    r2(c, x, y + h * 0.7f, x + t, y + h * 0.7f + t);
    x += 3.0f * t;
    x = num((cs / 100) % 60, 2, x, y, w, h, t, c);
    r2(c, x, y + h - t, x + t, y + h);
    x += 3.0f * t;
    num(cs % 100, 2, x, y, w, h, t, c);
}

static void hud(float cd, int lap, float raceT, int fin, float finT,
                float spd, float nit, int nOn, int nLock, int rank) {
    unsigned int W = rgb(255, 255, 255);
    unsigned int Y = rgb(255, 230, 40);
    nv2 = 0;

    int cur = lap + 1;
    if (cur > NB_TOURS) cur = NB_TOURS;
    num(cur, 1, 14.0f, 8.0f, 12.0f, 22.0f, 4.0f, W);
    q2(W, 40.0f, 8.0f, 45.0f, 8.0f, 37.0f, 30.0f, 32.0f, 30.0f);
    num(NB_TOURS, 1, 52.0f, 8.0f, 12.0f, 22.0f, 4.0f, W);

    num(rank, 1, 14.0f, 36.0f, 12.0f, 22.0f, 4.0f, Y);
    q2(Y, 40.0f, 36.0f, 45.0f, 36.0f, 37.0f, 58.0f, 32.0f, 58.0f);
    num(NB_IA + 1, 1, 52.0f, 36.0f, 12.0f, 22.0f, 4.0f, Y);

    drawTime((int)(raceT * 100.0f), 188.0f, 8.0f, 10.0f, 18.0f, 3.0f, W);

    if (cd > 0.0f) {
        int n = (int)ceilf(cd - 1.0f);
        for (int i = 0; i < 3; i++) {
            unsigned int lc = rgb(50, 50, 50);
            if (cd > 1.0f) {
                if (i < 4 - n) lc = rgb(230, 20, 20);
            } else {
                lc = rgb(20, 220, 40);
            }
            r2(lc, 195.0f + i * 30.0f, 36.0f, 215.0f + i * 30.0f, 56.0f);
        }
        if (cd > 1.0f) num(n, 1, 218.0f, 80.0f, 44.0f, 80.0f, 12.0f, W);
    }

    float bx0 = 150.0f, bx1 = 330.0f, by0 = 222.0f, by1 = 232.0f;
    r2(rgb(20, 20, 20), bx0 - 2.0f, by0 - 2.0f, bx1 + 2.0f, by1 + 2.0f);
    unsigned int nc = nLock ? rgb(255, 90, 30) : (nOn ? rgb(255, 230, 40) : rgb(0, 200, 255));
    r2(nc, bx0, by0, bx0 + (bx1 - bx0) * nit / 100.0f, by1);

    int kmh = (int)(fabsf(spd) * 3.6f);
    if (kmh > 999) kmh = 999;
    num(kmh, 3, 210.0f, 240.0f, 14.0f, 26.0f, 4.0f, W);

    if (fin) {
        for (int i = 0; i < 8; i++) {
            for (int j = 0; j < 3; j++) {
                unsigned int fc = ((i + j) & 1) ? rgb(0, 0, 0) : rgb(255, 255, 255);
                r2(fc, 184.0f + i * 14.0f, 95.0f + j * 14.0f,
                   198.0f + i * 14.0f, 109.0f + j * 14.0f);
            }
        }
        drawTime((int)(finT * 100.0f), 240.0f - timeW(14.0f, 4.0f) * 0.5f,
                 150.0f, 14.0f, 26.0f, 4.0f, Y);
        num(rank, 1, 230.0f, 182.0f, 20.0f, 34.0f, 6.0f, Y);
    }
}

/* ---------- Circuit ---------- */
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
        float ex = cx[b] - cx[k], ez = cz[b] - cz[k];
        slen[k] = sqrtf(ex * ex + ez * ez);
    }
}

/* ---------- IA ---------- */
static void aiPlace(Car *c) {
    float fl = floorf(c->s);
    int k = WR((int)fl), n = WR(k + 1);
    float f = c->s - fl;
    c->x = cx[k] + (cx[n] - cx[k]) * f + trx[k] * c->off;
    c->z = cz[k] + (cz[n] - cz[k]) * f + trz[k] * c->off;
    c->a = atan2f(ttx[k], -ttz[k]);
}

static void aiUpdate(Car *c, int started, float progP, float dt) {
    int k = WR((int)floorf(c->s));
    float target = 0.0f;
    if (started) {
        int m = WR(k + 10);
        float dth = fabsf(ttx[k] * ttz[m] - ttz[k] * ttx[m]);
        float fac = 1.0f - 2.2f * dth;
        if (fac < 0.45f) fac = 0.45f;
        target = c->vmax * fac;
        float dp = c->lap * (float)NS + c->s - progP;
        if (dp > 40.0f) target *= 0.9f;
        else if (dp < -40.0f) target *= 1.08f;
    }
    if (c->spd < target) c->spd += 22.0f * dt;
    else c->spd -= 45.0f * dt;
    if (c->spd < 0.0f) c->spd = 0.0f;
    c->s += c->spd * dt / slen[k];
    if (c->s >= (float)NS) {
        c->s -= (float)NS;
        c->lap++;
    }
    aiPlace(c);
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
    int th = sceKernelCreateThread("cb", callback_thread, 0x11, 0xFA0, 0, 0);
    if (th >= 0) sceKernelStartThread(th, 0, 0);

    buildTrack();
    initGu();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    int st = NS - 16;
    float px = cx[st], pz = cz[st];
    float ang = atan2f(ttx[st], -ttz[st]);
    float camang = ang, spd = 0;
    const float dt = 1.0f / 60.0f;
    float ang0 = atan2f(ttx[0], -ttz[0]);

    static const float AI_V[NB_IA] = {40.0f, 43.0f, 46.0f};
    static const float AI_OFF[NB_IA] = {-7.0f, 7.0f, -7.0f};
    static const int AI_START[NB_IA] = {NS - 4, NS - 8, NS - 12};
    unsigned int AI_COL[NB_IA];
    AI_COL[0] = rgb(30, 80, 220);
    AI_COL[1] = rgb(230, 200, 20);
    AI_COL[2] = rgb(30, 180, 90);
    for (int i = 0; i < NB_IA; i++) {
        ia[i].s = (float)AI_START[i];
        ia[i].spd = 0.0f;
        ia[i].off = AI_OFF[i];
        ia[i].vmax = AI_V[i] * IA_NIVEAU;
        ia[i].lap = -1;
        ia[i].col = AI_COL[i];
        aiPlace(&ia[i]);
    }

    float nit = 100.0f;
    int nitLock = 0;
    float cd = 4.0f, raceT = 0.0f, finT = 0.0f;
    int lap = 0, half = 0, fin = 0, pl = -1, finRank = 0;
    int best = st, prevbest = st;

    while (1) {
        SceCtrlData pad;
        sceCtrlPeekBufferPositive(&pad, 1);

        if (cd > 0.0f) {
            cd -= dt;
            if (cd < 0.0f) cd = 0.0f;
        }
        int started = (cd <= 1.0f);
        int racing = started && !fin;
        unsigned int btn = racing ? pad.Buttons : 0;
        if (racing) raceT += dt;

        float progP = pl * (float)NS + (float)best;
        for (int i = 0; i < NB_IA; i++) aiUpdate(&ia[i], started, progP, dt);

        float steer = racing ? (((int)pad.Lx - 128) / 128.0f) : 0.0f;
        if (fabsf(steer) < 0.15f) steer = 0;
        if (btn & PSP_CTRL_LEFT) steer = -1;
        if (btn & PSP_CTRL_RIGHT) steer = 1;

        if (nit <= 0.0f) nitLock = 1;
        if (nit >= 20.0f) nitLock = 0;
        int nOn = (btn & PSP_CTRL_CIRCLE) && !nitLock && nit > 0.0f;
        if (nOn) {
            nit -= NITRO_USE * dt;
            if (nit < 0.0f) nit = 0.0f;
        } else {
            nit += NITRO_RECH * dt;
            if (nit > 100.0f) nit = 100.0f;
        }
        float maxs = nOn ? SPD_NITRO : SPD_MAX;

        if (btn & PSP_CTRL_CROSS) spd += (nOn ? ACC_NITRO : ACC) * dt;
        else if (spd > 0) spd -= 8.0f * dt;
        else if (spd < 0) spd += 8.0f * dt;
        if (spd > maxs) spd -= 30.0f * dt;
        if (btn & PSP_CTRL_SQUARE) spd -= 60.0f * dt;
        if (fin && spd > 0) spd -= 20.0f * dt;
        if (spd < -10.0f) spd = -10.0f;

        float k = spd / 15.0f;
        if (k > 1) k = 1;
        if (k < -1) k = -1;
        float turn = 2.0f - fabsf(spd) / 70.0f;
        if (turn < 0.8f) turn = 0.8f;
        ang += steer * turn * dt * k;

        px += sinf(ang) * spd * dt;
        pz -= cosf(ang) * spd * dt;

        best = 0;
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

        for (int i = 0; i < NB_IA; i++) {
            float dx = px - ia[i].x, dz = pz - ia[i].z;
            float d2 = dx * dx + dz * dz;
            if (d2 < 10.24f && d2 > 0.0001f) {
                float d = sqrtf(d2);
                float push = (3.2f - d) * 0.5f;
                px += dx / d * push;
                pz += dz / d * push;
                spd *= 0.985f;
            }
        }

        if (best >= NS * 2 / 5 && best <= NS * 3 / 5) half = 1;
        if (prevbest > NS * 3 / 4 && best < NS / 4) {
            pl++;
            if (half && !fin) {
                lap++;
                half = 0;
                if (lap >= NB_TOURS) {
                    fin = 1;
                    finT = raceT;
                }
            }
        } else if (prevbest < NS / 4 && best > NS * 3 / 4) {
            pl--;
        }
        prevbest = best;

        float progNow = pl * (float)NS + (float)best;
        int rank = 1;
        for (int i = 0; i < NB_IA; i++) {
            if (ia[i].lap * (float)NS + ia[i].s > progNow) rank++;
        }
        if (fin) {
            if (!finRank) finRank = rank;
            rank = finRank;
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

        for (int i = 0; i < NB_IA; i++) {
            float dx = ia[i].x - px, dz = ia[i].z - pz;
            if (dx * dx + dz * dz < 62500.0f) drawCar(ia[i].col, ia[i].x, ia[i].z, ia[i].a);
        }
        drawCar(rgb(200, 20, 20), px, pz, ang);

        hud(cd, lap, raceT, fin, finT, spd, nit, nOn, nitLock, rank);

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

        sceGuDisable(GU_DEPTH_TEST);
        sceGuDrawArray(GU_TRIANGLES, VT2, nv2, 0, buf2);
        sceGuEnable(GU_DEPTH_TEST);

        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }
    return 0;
}
