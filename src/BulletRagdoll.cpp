// BulletRagdoll.asi — bullet impulses for Mafia II (Classic, 2010) ragdolls.
// Works at the PhysX 2.8.3 level: while C_HumanInventory::DoShot runs, every
// scene raycast the game makes is recorded as a bullet ray; after the shot the
// plugin casts its own ray along it and pushes the first dynamic ragdoll body hit.
// It never touches steam_api.dll, saves or stats.

#include <stddef.h>
#include "NxPhysics.h"

// ---------------------------------------------------------------- Win32 (no CRT)
typedef unsigned long DWORD; typedef int BOOL; typedef void* HANDLE; typedef void* HMODULE;
struct SYSTEMTIME { unsigned short wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; };
#define WINAPI __stdcall
#define IMP extern "C" __declspec(dllimport)
IMP HANDLE WINAPI CreateFileA(const char*, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
IMP BOOL   WINAPI WriteFile(HANDLE, const void*, DWORD, DWORD*, void*);
IMP BOOL   WINAPI FlushFileBuffers(HANDLE);
IMP DWORD  WINAPI GetModuleFileNameA(HMODULE, char*, DWORD);
IMP HMODULE WINAPI GetModuleHandleA(const char*);
IMP void*  WINAPI GetProcAddress(HMODULE, const char*);
IMP BOOL   WINAPI VirtualProtect(void*, size_t, DWORD, DWORD*);
IMP BOOL   WINAPI FlushInstructionCache(HANDLE, const void*, size_t);
IMP HANDLE WINAPI GetCurrentProcess(void);
IMP unsigned WINAPI GetPrivateProfileIntA(const char*, const char*, int, const char*);
IMP DWORD  WINAPI GetPrivateProfileStringA(const char*, const char*, const char*, char*, DWORD, const char*);
IMP DWORD  WINAPI GetCurrentThreadId(void);
IMP DWORD  WINAPI GetTickCount(void);
IMP BOOL   WINAPI DisableThreadLibraryCalls(HMODULE);
IMP void   WINAPI GetLocalTime(SYSTEMTIME*);
IMP void*  WINAPI VirtualAlloc(void*, size_t, DWORD, DWORD);
IMP BOOL   WINAPI IsBadReadPtr(const void*, size_t);
IMP int __cdecl wsprintfA(char*, const char*, ...);

extern "C" int _fltused = 0;
extern "C" void* memcpy(void* d, const void* s, size_t n) { char* a = (char*)d; const char* b = (const char*)s; while (n--) *a++ = *b++; return d; }
extern "C" void* memset(void* d, int c, size_t n) { char* a = (char*)d; while (n--) *a++ = (char)c; return d; }
extern "C" int memcmp(const void* x, const void* y, size_t n) { const unsigned char* a = (const unsigned char*)x; const unsigned char* b = (const unsigned char*)y; for (; n; --n, ++a, ++b) if (*a != *b) return *a - *b; return 0; }
extern "C" size_t strlen(const char* s) { size_t n = 0; while (s[n]) ++n; return n; }
void operator delete(void*) noexcept {} void operator delete(void*, unsigned) noexcept {}
extern "C" void __cxa_pure_virtual() {} extern "C" int _purecall() { return 0; }

// ---------------------------------------------------------------- config & log
static char  g_dir[260], g_ini[260];
static HANDLE g_log = 0;
static int   g_enabled = 1, g_logLevel = 1, g_maxPerShot = 8, g_unfreeze = 0, g_onlyCapsules = 1, g_verboseShots = 15, g_upAxis = 2;
static float g_hitVel = 4.0f, g_minMass = 0.3f, g_maxMass = 40.0f, g_massClamp = 20.0f, g_upBias = 0.15f;

static float parseF(const char* s, float def) {
    if (!s || !*s) return def; float sign = 1, v = 0, f = 0.1f; int any = 0;
    while (*s == ' ') ++s; if (*s == '-') { sign = -1; ++s; }
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s++ - '0'); any = 1; }
    if (*s == '.' || *s == ',') { ++s; while (*s >= '0' && *s <= '9') { v += (*s++ - '0') * f; f *= 0.1f; any = 1; } }
    return any ? sign * v : def;
}
static float iniF(const char* k, float def) { char b[64]; GetPrivateProfileStringA("BulletRagdoll", k, "", b, 64, g_ini); return parseF(b, def); }
static int   iniI(const char* k, int def) { return (int)GetPrivateProfileIntA("BulletRagdoll", k, def, g_ini); }

static void fstr(char* out, float v) { // %.3f without CRT
    char* p = out; if (v < 0) { *p++ = '-'; v = -v; } if (v > 1e9f) v = 1e9f;
    unsigned ip = (unsigned)v; unsigned fp = (unsigned)((v - (float)ip) * 1000.0f + 0.5f); if (fp >= 1000) { ip++; fp -= 1000; }
    wsprintfA(p, "%u.%03u", ip, fp);
}
static void logw(const char* s) {
    if (!g_log) return; DWORD w; SYSTEMTIME t; GetLocalTime(&t); char ts[32];
    wsprintfA(ts, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    WriteFile(g_log, ts, (DWORD)strlen(ts), &w, 0); WriteFile(g_log, s, (DWORD)strlen(s), &w, 0); WriteFile(g_log, "\r\n", 2, &w, 0);
    FlushFileBuffers(g_log);
}
#define LOG(lvl, ...) do { if (g_logLevel >= (lvl)) { char _b[512]; wsprintfA(_b, __VA_ARGS__); logw(_b); } } while (0)

// ---------------------------------------------------------------- memory helpers
static bool patchBytes(void* at, const void* src, size_t n) {
    DWORD old; if (!VirtualProtect(at, n, 0x40, &old)) return false;
    memcpy(at, src, n); VirtualProtect(at, n, old, &old); FlushInstructionCache(GetCurrentProcess(), at, n); return true;
}
// ---------------------------------------------------------------- shot state
struct Ray; static void tryImpulseNow(NxScene* sc, const struct Ray& r);
struct Ray { NxVec3 o, d; float maxDist; };
static DWORD g_shotThread = 0; static int g_shotDepth = 0, g_inOwnQuery = 0, g_shotNo = 0;
static Ray g_rays[32]; static int g_nRays = 0;

static int g_windowMs = 300, g_minBulletDist = 20, g_tryWindowRays = 1, g_logRays = 60, g_raysLogged = 0, g_sameThreadOnly = 1;
static DWORD g_lastShotTick = 0; static int g_windowApplied = 0;
// v0.4 filters learned from the v0.3 log:
//  * only rays with the bullet collision mask (122FEE22) are bullets; 0061B202 are AI line-of-sight rays
//  * ragdoll bones are shape group 23; group 27 is Vito's own body (pushing it made him slide)
static unsigned g_bulletMasks[8]; static int g_nBulletMasks = 0;
static unsigned g_ragGroups[8];   static int g_nRagGroups = 0;
static float g_selfSkip = 1.5f;
static int parseList(const char* s, unsigned* out, int max, int hex) {
    int n = 0; while (*s && n < max) {
        while (*s == ' ' || *s == ',' || *s == ';') ++s; if (!*s) break;
        unsigned v = 0; int any = 0;
        if (hex && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
        for (;; ++s) { char c = *s; int d;
            if (c >= '0' && c <= '9') d = c - '0'; else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10; else if (hex && c >= 'A' && c <= 'F') d = c - 'A' + 10; else break;
            v = v * (hex ? 16 : 10) + d; any = 1; }
        if (any) out[n++] = v; else ++s;
    } return n;
}
static bool inList(unsigned v, const unsigned* l, int n) { for (int i = 0; i < n; ++i) if (l[i] == v) return true; return false; }
struct QRay { NxScene* sc; NxVec3 o, d; float maxDist; NxU32 groups; DWORD tid; };
static QRay g_q[64]; static volatile long g_qn = 0, g_qlock = 0; static int g_queuedThisWindow = 0;
static void lockQ() { while (__sync_lock_test_and_set(&g_qlock, 1)) {} }
static void unlockQ() { __sync_lock_release(&g_qlock); }
static void enqueueBullet(NxScene* sc, const NxVec3& o, const NxVec3& d, float maxDist, NxU32 groups) {
    lockQ();
    bool dup = false;
    for (long i = 0; i < g_qn; ++i) if (g_q[i].d.dot(d) > 0.9990f && (g_q[i].o - o).magnitudeSquared() < 1.0f) { dup = true; break; }
    if (!dup && g_qn < 64 && g_queuedThisWindow < g_maxPerShot * 4) {
        QRay& q = g_q[g_qn++]; q.sc = sc; q.o = o; q.d = d; q.maxDist = maxDist > 500.f ? 500.f : maxDist; q.groups = groups; q.tid = GetCurrentThreadId(); ++g_queuedThisWindow;
    }
    unlockQ();
}

// Called from every hooked NxScene query. Logs the call site so the game's bullet trace can be found,
// and (TryWindowRays=1) treats long rays shortly after a shot as bullet candidates.
static void recordRay(NxScene* sc, const NxRay& r, float maxDist, NxU32 groups, const char* who, void* caller) {
    if (g_inOwnQuery) return;
    DWORD now = GetTickCount();
    bool inShot = g_shotDepth > 0 && GetCurrentThreadId() == g_shotThread;
    bool inWindow = g_lastShotTick && (now - g_lastShotTick) <= (DWORD)g_windowMs;
    if (!inShot && !inWindow) return;
    NxVec3 d = r.dir; float len = d.magnitude(); if (len < 1e-4f) return; d /= len;
    if (g_logLevel >= 2 && g_raysLogged < g_logRays) {
        ++g_raysLogged;
        char a[24], b[24], c[24], e[24], f[24], g[24], h[24];
        fstr(a, r.orig.x); fstr(b, r.orig.y); fstr(c, r.orig.z); fstr(e, d.x); fstr(f, d.y); fstr(g, d.z); fstr(h, maxDist);
        LOG(2, "  ray %s caller=%08X tid=%u +%ums %s o=(%s %s %s) d=(%s %s %s) max=%s groups=%08X",
            who, (unsigned)caller, (unsigned)GetCurrentThreadId(), (unsigned)(now - g_lastShotTick), inShot ? "IN-DoShot" : "after", a, b, c, e, f, g, h, (unsigned)groups);
    }
    if (inShot) {
        if (maxDist < 1.0f) return;
        for (int i = 0; i < g_nRays; ++i) if (g_rays[i].d.dot(d) > 0.9995f && (g_rays[i].o - r.orig).magnitudeSquared() < 0.25f) return;
        if (g_nRays < 32) { g_rays[g_nRays].o = r.orig; g_rays[g_nRays].d = d; g_rays[g_nRays].maxDist = maxDist > 500.f ? 500.f : maxDist; ++g_nRays; }
        return;
    }
    // Bullets are traced by PhysX on a worker thread (batched scene queries), so only queue the ray here;
    // it is applied on the next NxScene::simulate() call, when touching actors is safe.
    if (g_tryWindowRays && maxDist >= (float)g_minBulletDist && (g_nBulletMasks == 0 || inList(groups, g_bulletMasks, g_nBulletMasks)))
        enqueueBullet(sc, r.orig, d, maxDist, groups);
}

// ---------------------------------------------------------------- NxScene vtable hooks
typedef NxShape* (__fastcall* RCClosest_t)(NxScene*, void*, const NxRay&, NxShapesType, NxRaycastHit&, NxU32, NxReal, NxU32, const NxGroupsMask*, NxShape**);
typedef NxShape* (__fastcall* RCClosestB_t)(NxScene*, void*, const NxRay&, NxShapesType, NxRaycastHit&, NxU32, NxReal, NxU32, const NxGroupsMask*);
typedef NxU32    (__fastcall* RCAll_t)(NxScene*, void*, const NxRay&, NxUserRaycastReport&, NxShapesType, NxU32, NxReal, NxU32, const NxGroupsMask*);
typedef bool     (__fastcall* RCAny_t)(NxScene*, void*, const NxRay&, NxShapesType, NxU32, NxReal, const NxGroupsMask*, NxShape**);
typedef bool     (__fastcall* RCAnyB_t)(NxScene*, void*, const NxRay&, NxShapesType, NxU32, NxReal, const NxGroupsMask*);
static RCClosest_t oClosest = 0; static RCAll_t oAll = 0, oAllB = 0; static RCAny_t oAny = 0; static RCClosestB_t oClosestB = 0; static RCAnyB_t oAnyB = 0;
// MSVC-ABI slots in PhysX 2.8.3 NxScene (verified by compiling calls against NxScene.h)
static const int iAnyB = 0x1AC / 4, iAny = 0x1B0 / 4, iAllB = 0x1B4 / 4, iAll = 0x1B8 / 4, iClosestB = 0x1BC / 4, iClosest = 0x1C0 / 4;
#define RA __builtin_return_address(0)
static const int iSimulate = 0x230 / 4;   // NxScene::simulate
typedef void (__fastcall* Simulate_t)(NxScene*, void*, NxReal);
static Simulate_t oSimulate = 0;
static void drainQueue();
static void __fastcall hkSimulate(NxScene* s, void* edx, NxReal dt) { if (g_qn) drainQueue(); oSimulate(s, edx, dt); }
static NxShape* __fastcall hkClosest(NxScene* s, void* edx, const NxRay& r, NxShapesType t, NxRaycastHit& h, NxU32 g, NxReal m, NxU32 hf, const NxGroupsMask* gm, NxShape** c) {
    NxShape* res = oClosest(s, edx, r, t, h, g, m, hf, gm, c); recordRay(s, r, m, g, "closestShape", RA); return res; }
static NxShape* __fastcall hkClosestB(NxScene* s, void* edx, const NxRay& r, NxShapesType t, NxRaycastHit& h, NxU32 g, NxReal m, NxU32 hf, const NxGroupsMask* gm) {
    NxShape* res = oClosestB(s, edx, r, t, h, g, m, hf, gm); recordRay(s, r, m, g, "closestBounds", RA); return res; }
static NxU32 __fastcall hkAll(NxScene* s, void* edx, const NxRay& r, NxUserRaycastReport& rep, NxShapesType t, NxU32 g, NxReal m, NxU32 hf, const NxGroupsMask* gm) {
    NxU32 res = oAll(s, edx, r, rep, t, g, m, hf, gm); recordRay(s, r, m, g, "allShapes", RA); return res; }
static NxU32 __fastcall hkAllB(NxScene* s, void* edx, const NxRay& r, NxUserRaycastReport& rep, NxShapesType t, NxU32 g, NxReal m, NxU32 hf, const NxGroupsMask* gm) {
    NxU32 res = oAllB(s, edx, r, rep, t, g, m, hf, gm); recordRay(s, r, m, g, "allBounds", RA); return res; }
static bool __fastcall hkAny(NxScene* s, void* edx, const NxRay& r, NxShapesType t, NxU32 g, NxReal m, const NxGroupsMask* gm, NxShape** c) {
    bool res = oAny(s, edx, r, t, g, m, gm, c); recordRay(s, r, m, g, "anyShape", RA); return res; }
static bool __fastcall hkAnyB(NxScene* s, void* edx, const NxRay& r, NxShapesType t, NxU32 g, NxReal m, const NxGroupsMask* gm) {
    bool res = oAnyB(s, edx, r, t, g, m, gm); recordRay(s, r, m, g, "anyBounds", RA); return res; }

static void** g_hookedVtbl[8]; static int g_nHooked = 0;
static void hookSceneVtbl(NxScene* sc) {
    void** vt = *(void***)sc;
    for (int i = 0; i < g_nHooked; ++i) if (g_hookedVtbl[i] == vt) return;
    void* p;
#define HOOK(idx, orig, type, hk) if (!orig) orig = (type)vt[idx]; p = (void*)&hk; patchBytes(&vt[idx], &p, 4);
    HOOK(iClosest, oClosest, RCClosest_t, hkClosest) HOOK(iClosestB, oClosestB, RCClosestB_t, hkClosestB)
    HOOK(iAll, oAll, RCAll_t, hkAll) HOOK(iAllB, oAllB, RCAll_t, hkAllB)
    HOOK(iAny, oAny, RCAny_t, hkAny) HOOK(iAnyB, oAnyB, RCAnyB_t, hkAnyB)
    HOOK(iSimulate, oSimulate, Simulate_t, hkSimulate)
    if (g_nHooked < 8) g_hookedVtbl[g_nHooked++] = vt;
    LOG(0, "Hooked NxScene vtable %08X (6 raycast slots)", (unsigned)vt);
}

static NxPhysicsSDK* getSDK() {
    static NxPhysicsSDK* (__cdecl* pGet)() = 0;
    if (!pGet) { HMODULE m = GetModuleHandleA("PhysXLoader.dll"); if (!m) return 0; pGet = (NxPhysicsSDK* (__cdecl*)())GetProcAddress(m, "NxGetPhysicsSDK"); if (!pGet) return 0; }
    return pGet();
}
static void ensureSceneHooks() {
    NxPhysicsSDK* sdk = getSDK(); if (!sdk) return;
    NxU32 n = sdk->getNbScenes();
    for (NxU32 i = 0; i < n && i < 8; ++i) if (NxScene* sc = sdk->getScene(i)) hookSceneVtbl(sc);
}

// ---------------------------------------------------------------- impulse
struct Collect : NxUserRaycastReport {
    NxRaycastHit hits[48]; int n = 0;
    virtual bool onHit(const NxRaycastHit& h) { if (n < 48) hits[n++] = h; return true; }
};
static const char* shapeName(NxShapeType t) {
    switch (t) { case NX_SHAPE_CAPSULE: return "capsule"; case NX_SHAPE_BOX: return "box"; case NX_SHAPE_SPHERE: return "sphere";
                 case NX_SHAPE_CONVEX: return "convex"; case NX_SHAPE_MESH: return "mesh"; case NX_SHAPE_PLANE: return "plane"; default: return "other"; }
}
static void safeName(char* out, const char* n) {
    int i = 0; if (n && !IsBadReadPtr(n, 41)) for (; i < 40 && n[i]; ++i) out[i] = (n[i] >= 32 && n[i] < 127) ? n[i] : '?'; out[i] = 0; if (!i) { out[0] = '-'; out[1] = 0; }
}

// A single bone pushed alone is soaked up by the ragdoll's joints, so the hit is spread over the
// bones jointed to it: full impulse on the hit bone, Spread1 on direct neighbours, Spread2 on the next ring.
static float g_spread1 = 0.5f, g_spread2 = 0.25f;
static void pushRagdoll(NxScene* sc, NxActor* hitActor, const NxVec3& dir, const NxVec3& point, float vel) {
    NxActor* ring[3][24]; int rn[3] = { 1, 0, 0 }; ring[0][0] = hitActor;
    NxActor* seen[64]; int ns = 1; seen[0] = hitActor;
    for (int r = 1; r <= 2; ++r) {
        sc->resetJointIterator();
        for (NxJoint* j = sc->getNextJoint(); j; j = sc->getNextJoint()) {
            NxActor *a = 0, *b = 0; j->getActors(&a, &b); if (!a || !b) continue;
            for (int k = 0; k < rn[r - 1]; ++k) {
                NxActor* other = a == ring[r - 1][k] ? b : (b == ring[r - 1][k] ? a : 0);
                if (!other || !other->isDynamic() || other->readBodyFlag(NX_BF_KINEMATIC)) continue;
                bool dup = false; for (int q = 0; q < ns; ++q) if (seen[q] == other) { dup = true; break; }
                if (dup || ns >= 64 || rn[r] >= 24) continue;
                seen[ns++] = other; ring[r][rn[r]++] = other;
            }
        }
    }
    float share[3] = { 1.0f, g_spread1, g_spread2 };
    for (int r = 0; r < 3; ++r) for (int k = 0; k < rn[r]; ++k) {
        NxActor* a = ring[r][k]; float m = a->getMass(); if (m > g_massClamp) m = g_massClamp; if (m <= 0) continue;
        NxVec3 imp = dir * (m * vel * share[r]);
        a->wakeUp();
        if (r == 0) a->addForceAtPos(imp, point, NX_IMPULSE, true); else a->addForce(imp, NX_IMPULSE, true);
    }
    LOG(1, "    spread: hit bone + %d neighbours + %d next ring", rn[1], rn[2]);
}

// v0.5 log: the group-23 6 kg capsules have no joints - they are per-character proxy capsules
// (Vito's group-27 one is the same kind), not ragdoll bones. Real bones are jointed actors with
// varied masses (2-20 kg), so a bullet passes through proxies and pushes the first jointed body.
static NxActor* g_jointed[512]; static int g_nJointed = 0;
static void buildJointed(NxScene* sc) {
    g_nJointed = 0; sc->resetJointIterator();
    for (NxJoint* j = sc->getNextJoint(); j; j = sc->getNextJoint()) {
        NxActor *a = 0, *b = 0; j->getActors(&a, &b);
        NxActor* p2[2] = { a, b };
        for (int k = 0; k < 2; ++k) { NxActor* x = p2[k]; if (!x) continue; bool dup = false;
            for (int q = 0; q < g_nJointed; ++q) if (g_jointed[q] == x) { dup = true; break; }
            if (!dup && g_nJointed < 512) g_jointed[g_nJointed++] = x; }
    }
}
static bool isJointed(NxActor* a) { for (int q = 0; q < g_nJointed; ++q) if (g_jointed[q] == a) return true; return false; }

static void processRay(NxScene* sc, const Ray& ray, int& applied) {
    buildJointed(sc);
    NxRay r(ray.o, ray.d); Collect col;
    g_inOwnQuery = 1; sc->raycastAllShapes(r, col, NX_ALL_SHAPES, 0xffffffff, ray.maxDist, NX_RAYCAST_SHAPE | NX_RAYCAST_IMPACT | NX_RAYCAST_DISTANCE); g_inOwnQuery = 0;
    // sort by distance (insertion sort, tiny n)
    for (int i = 1; i < col.n; ++i) { NxRaycastHit k = col.hits[i]; int j = i - 1; while (j >= 0 && col.hits[j].distance > k.distance) { col.hits[j + 1] = col.hits[j]; --j; } col.hits[j + 1] = k; }
    bool verbose = g_logLevel >= 2 && g_shotNo <= g_verboseShots;
    for (int i = 0; i < col.n && applied < g_maxPerShot; ++i) {
        NxRaycastHit& h = col.hits[i]; NxShape* sh = h.shape; if (!sh) continue;
        if (h.distance < 0.6f) continue;                  // shooter's own capsules/weapon
        if (sh->getFlag(NX_TRIGGER_ON_ENTER) || sh->getFlag(NX_TRIGGER_ON_LEAVE) || sh->getFlag(NX_TRIGGER_ON_STAY)) continue;
        NxActor& a = sh->getActor();
        bool dyn = a.isDynamic(); bool kin = dyn && a.readBodyFlag(NX_BF_KINEMATIC);
        float mass = dyn ? a.getMass() : 0.f; NxShapeType st = sh->getType();
        if (verbose) { char nm[44], ds[24], ms[24]; safeName(nm, a.getName()); fstr(ds, h.distance); fstr(ms, mass);
            LOG(2, "    hit d=%s %s %s%s mass=%s grp=%d actGrp=%d shapes=%d sleep=%d name=%s", ds, shapeName(st), dyn ? "dynamic" : "static", kin ? "/kinematic" : "",
                ms, (int)sh->getGroup(), (int)a.getGroup(), (int)a.getNbShapes(), dyn ? (int)a.isSleeping() : 0, nm); }
        if (!dyn) break;                                  // wall / ground blocks the bullet
        if (kin) {
            if (!g_unfreeze || st != NX_SHAPE_CAPSULE) break;    // living NPC (kinematic capsules) stops the bullet
            a.clearBodyFlag(NX_BF_KINEMATIC); LOG(1, "    unfroze kinematic capsule");
        }
        if (!isJointed(&a)) continue;                     // proxy capsule / loose body: bullet passes on to the bones
        if (g_nRagGroups && !inList(sh->getGroup(), g_ragGroups, g_nRagGroups)) continue;
        if (g_onlyCapsules && st != NX_SHAPE_CAPSULE && st != NX_SHAPE_BOX && st != NX_SHAPE_SPHERE) break; // props: game handles them
        if (mass < g_minMass || mass > g_maxMass) break;
        float m = mass > g_massClamp ? g_massClamp : mass;
        NxVec3 dir = ray.d; (&dir.x)[g_upAxis] += g_upBias; dir.normalize();   // slight lift so hits read better
        NxVec3 imp = dir * (m * g_hitVel);
        (void)imp; pushRagdoll(sc, &a, dir, h.worldImpact, g_hitVel);
        ++applied;
        if (g_logLevel >= 1) { char ds[24], ms[24], is[24], nm[44]; safeName(nm, a.getName()); fstr(ds, h.distance); fstr(ms, mass); fstr(is, m * g_hitVel);
            LOG(1, "  IMPULSE shot#%d %s mass=%s dist=%s impulse=%s grp=%d actGrp=%d", g_shotNo, shapeName(st), ms, ds, is, (int)sh->getGroup(), (int)a.getGroup()); }
        break; // one body per bullet ray
    }
}

static void tryImpulseNow(NxScene* sc, const Ray& r) { processRay(sc, r, g_windowApplied); }
static void drainQueue() {
    QRay local[64]; long n;
    lockQ(); n = g_qn; for (long i = 0; i < n; ++i) local[i] = g_q[i]; g_qn = 0; unlockQ();
    for (long i = 0; i < n; ++i) {
        Ray r; r.o = local[i].o; r.d = local[i].d; r.maxDist = local[i].maxDist;
        if (g_logLevel >= 2) { char a[24], b[24], c[24], m[24]; fstr(a, r.o.x); fstr(b, r.o.y); fstr(c, r.o.z); fstr(m, r.maxDist);
            LOG(2, "  bullet candidate o=(%s %s %s) max=%s groups=%08X from tid=%u", a, b, c, m, (unsigned)local[i].groups, (unsigned)local[i].tid); }
        int applied = 0; processRay(local[i].sc, r, applied);
    }
}

// Snapshot of the physics scenes: do corpses keep dynamic PhysX bodies, are they frozen (kinematic) or asleep?
static void census() {
    NxPhysicsSDK* sdk = getSDK(); if (!sdk) return;
    for (NxU32 si = 0; si < sdk->getNbScenes() && si < 4; ++si) {
        NxScene* sc = sdk->getScene(si); if (!sc) continue;
        NxU32 n = sc->getNbActors(); NxActor** acts = sc->getActors();
        int dyn = 0, kin = 0, sleep = 0, caps = 0, capsDyn = 0, capsKin = 0, capsSleep = 0, joints = (int)sc->getNbJoints();
        for (NxU32 i = 0; i < n; ++i) {
            NxActor* a = acts[i]; if (!a) continue;
            bool d = a->isDynamic(); bool k = d && a->readBodyFlag(NX_BF_KINEMATIC); bool sl = d && !k && a->isSleeping();
            dyn += d; kin += k; sleep += sl;
            if (a->getNbShapes() == 1 && a->getShapes()[0]->getType() == NX_SHAPE_CAPSULE) { ++caps; if (d && !k) ++capsDyn; if (k) ++capsKin; if (sl) ++capsSleep; }
        }
        LOG(2, "  scene%u: actors=%u dynamic=%d kinematic=%d sleeping=%d joints=%d | single-capsule actors=%d (dynamic=%d kinematic=%d sleeping=%d)",
            si, n, dyn, kin, sleep, joints, caps, capsDyn, capsKin, capsSleep);
    }
}

static void afterShot() {
    if (!g_nRays) { if (g_logLevel >= 2 && g_shotNo <= g_verboseShots) LOG(2, "  (no scene raycasts inside DoShot)"); return; }
    NxPhysicsSDK* sdk = getSDK(); if (!sdk || !sdk->getNbScenes()) return;
    NxScene* sc = sdk->getScene(0); int applied = 0;
    for (int i = 0; i < g_nRays && applied < g_maxPerShot; ++i) processRay(sc, g_rays[i], applied);
}

// ---------------------------------------------------------------- DoShot detour
// bool __thiscall C_HumanInventory::DoShot(int slot)  @ 0x009898B0 (Steam Classic)
static const unsigned DOSHOT = 0x009898B0;
static const unsigned char DOSHOT_SIG[] = { 0x83, 0xEC, 0x08, 0x53, 0x56, 0x8B, 0xF1, 0x68, 0x10, 0x6D, 0x96, 0x01 };
typedef bool (__fastcall* DoShot_t)(void*, void*, int);
static DoShot_t oDoShot = 0;

static bool __fastcall hkDoShot(void* self, void* edx, int slot) {
    if (!g_enabled) return oDoShot(self, edx, slot);
    bool outer = g_shotDepth == 0;
    if (outer) { g_shotThread = GetCurrentThreadId(); g_nRays = 0; ++g_shotNo; ensureSceneHooks(); g_lastShotTick = GetTickCount(); g_windowApplied = 0; g_queuedThisWindow = 0;
                 if (g_logLevel >= 2 && g_shotNo <= g_verboseShots) { LOG(2, "DoShot #%d inv=%08X slot=%d tid=%u", g_shotNo, (unsigned)self, slot, (unsigned)g_shotThread); census(); } }
    ++g_shotDepth; bool r = oDoShot(self, edx, slot); --g_shotDepth;
    if (outer) { afterShot(); g_lastShotTick = GetTickCount(); }
    return r;
}

static bool installDoShot() {
    unsigned char* p = (unsigned char*)DOSHOT;
    if (memcmp(p, DOSHOT_SIG, sizeof(DOSHOT_SIG)) != 0) { LOG(0, "ERROR: DoShot signature mismatch at %08X — unsupported mafia2.exe version, plugin disabled", DOSHOT); return false; }
    unsigned char* tr = (unsigned char*)VirtualAlloc(0, 32, 0x3000, 0x40); if (!tr) return false;
    memcpy(tr, p, 5); tr[5] = 0xE9; *(int*)(tr + 6) = (int)(DOSHOT + 5) - (int)(tr + 10);   // 5 stolen bytes: sub esp,8 / push ebx / push esi
    oDoShot = (DoShot_t)tr;
    unsigned char jmp[5] = { 0xE9 }; *(int*)(jmp + 1) = (int)(unsigned)&hkDoShot - (int)(DOSHOT + 5);
    return patchBytes(p, jmp, 5);
}

// ---------------------------------------------------------------- entry
extern "C" BOOL WINAPI DllMain(HMODULE mod, DWORD reason, void*) {
    if (reason != 1) return 1;
    DisableThreadLibraryCalls(mod);
    GetModuleFileNameA(mod, g_dir, 260); { int i = (int)strlen(g_dir); while (i > 0 && g_dir[i - 1] != '\\' && g_dir[i - 1] != '/') --i; g_dir[i] = 0; }
    wsprintfA(g_ini, "%sBulletRagdoll.ini", g_dir);
    g_enabled = iniI("Enabled", 1); g_logLevel = iniI("LogLevel", 1); g_maxPerShot = iniI("MaxBodiesPerShot", 8);
    g_unfreeze = iniI("UnfreezeKinematic", 0); g_onlyCapsules = iniI("OnlyRagdollShapes", 1); g_verboseShots = iniI("VerboseShots", 15);
    g_windowMs = iniI("WindowMs", 300); g_minBulletDist = iniI("MinBulletDist", 20); g_tryWindowRays = iniI("TryWindowRays", 1); g_logRays = iniI("LogRays", 0); g_sameThreadOnly = iniI("SameThreadOnly", 1);
    g_hitVel = iniF("HitVelocity", 20.0f); g_spread1 = iniF("Spread1", 0.5f); g_spread2 = iniF("Spread2", 0.25f); g_selfSkip = iniF("SelfSkipDist", 1.5f);
    { char b[128]; GetPrivateProfileStringA("BulletRagdoll", "BulletRayMasks", "122FEE22", b, 128, g_ini); g_nBulletMasks = parseList(b, g_bulletMasks, 8, 1); }
    { char b[128]; GetPrivateProfileStringA("BulletRagdoll", "RagdollShapeGroups", "", b, 128, g_ini); g_nRagGroups = parseList(b, g_ragGroups, 8, 0); } g_minMass = iniF("MinMass", 0.3f); g_maxMass = iniF("MaxMass", 40.0f); g_massClamp = iniF("MassClamp", 20.0f); g_upBias = iniF("UpBias", 0.15f); g_upAxis = iniI("UpAxis", 2); if (g_upAxis < 0 || g_upAxis > 2) g_upAxis = 2;
    if (g_logLevel > 0) { char lp[280]; wsprintfA(lp, "%sBulletRagdoll.log", g_dir); g_log = CreateFileA(lp, 0x40000000, 1, 0, 2, 0x80, 0); if (g_log == (HANDLE)-1) g_log = 0; }
    LOG(0, "BulletRagdoll v0.6 loaded (Enabled=%d LogLevel=%d)", g_enabled, g_logLevel);
    if (g_enabled) LOG(0, installDoShot() ? "DoShot hook installed" : "DoShot hook FAILED");
    return 1;
}
