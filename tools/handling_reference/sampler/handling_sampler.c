/* Read-only per-frame handling sampler for the original C4.exe under Wine.
 *
 * Own PE, no engine calls, no writes, no injection. It locates the unique
 * Z:\scratch\app\c4.exe process, resolves WDL/engine variables through the
 * acknex.dll symbol hash table proven in work/reports/ghidra/scheduler-contract.json
 * (cam_ibre_lookup: root RVA 0x201644, mode RVA 0x2246d0 bit 1, gate RVA 0x218ba4,
 * byte table RVA 0x1d7c30, signed first-20 sum, node {next,name,flags,tag,payload},
 * boxed tag 0x1e wrapper {+4 effective tag,+0x10 raw,+0x14 indirection}), and then
 * writes one CSV row per engine frame (frame counter RVA 0x2019e8 changes).
 * Engine timing words fall back to the proven keyword pointer slots.
 *
 * Output: Z:\scratch\handling-samples.csv
 *   "#" lines: resolution evidence; "H" header; "S" rows of raw 32-bit words
 *   (Q10 values stay raw; the decoder divides by 1024).
 */
typedef unsigned int u32;
typedef int i32;
typedef unsigned long long u64;
typedef void *HANDLE;
#define WINAPI __stdcall
#define API __declspec(dllimport)
#define INVALID ((HANDLE)(u32)0xffffffff)
API HANDLE WINAPI CreateToolhelp32Snapshot(u32, u32);
API i32 WINAPI Process32First(HANDLE, void *);
API i32 WINAPI Process32Next(HANDLE, void *);
API i32 WINAPI Module32First(HANDLE, void *);
API i32 WINAPI Module32Next(HANDLE, void *);
API HANDLE WINAPI OpenProcess(u32, i32, u32);
API i32 WINAPI ReadProcessMemory(HANDLE, const void *, void *, u32, u32 *);
API i32 WINAPI CloseHandle(HANDLE);
API u32 WINAPI GetLastError(void);
API HANDLE WINAPI CreateFileA(const char *, u32, u32, void *, u32, u32, HANDLE);
API i32 WINAPI WriteFile(HANDLE, const void *, u32, u32 *, void *);
API void WINAPI Sleep(u32);
API i32 WINAPI QueryPerformanceCounter(u64 *);
API i32 WINAPI QueryPerformanceFrequency(u64 *);
API __declspec(noreturn) void WINAPI ExitProcess(u32);

typedef struct {
    u32 size, usage, pid, heap, module_id, threads, parent;
    i32 priority;
    u32 flags;
    char exe[260];
} Process;
typedef struct {
    u32 size, id, pid, global_usage, process_usage, base, image_size, handle;
    char name[256], path[260];
} Module;
_Static_assert(sizeof(void *) == 4 && sizeof(Process) == 296 && sizeof(Module) == 548, "Toolhelp i386 ABI");

void *__cdecl memcpy(void *destination, const void *source, u32 count)
{
    unsigned char *d = destination; const unsigned char *s = source; u32 i;
    for (i = 0; i < count; ++i) d[i] = s[i];
    return destination;
}
void *__cdecl memset(void *destination, int value, u32 count)
{
    unsigned char *d = destination; u32 i;
    for (i = 0; i < count; ++i) d[i] = (unsigned char)value;
    return destination;
}

/* kind: 0 scalar var (count words), 1 entity pointer var (ENTITY x,y,z,pan,tilt,roll). */
/* keyword_slot: proven keyword pointer slot RVA (fallback when the symbol lookup misses).
 * direct_rva: engine key array 0x10216160 + 4*DIK scancode, registered by 10001f00
 * as "key_"+suffix from the (suffix, DIK) table at 0x101d5008 (cuu 0x48, cud 0x50,
 * cul 0x4b, cur 0x4d, space 0x39, s 0x1f, d 0x20). */
typedef struct { const char *name; u32 count, kind, keyword_slot, direct_rva; } Var;
static const Var vars[] = {
    {"time_step", 1, 0, 0x2164bc}, {"time_frame", 1, 0, 0x215f58}, {"total_ticks", 1, 0, 0x215e24},
    {"fps_min", 1, 0, 0x215fe4}, {"fps_max", 1, 0, 0x2163dc}, {"freeze_mode", 1, 0, 0x21603c},
    {"key_cuu", 1, 0, 0, 0x216280}, {"key_cud", 1, 0, 0, 0x2162a0}, {"key_cul", 1, 0, 0, 0x21628c}, {"key_cur", 1, 0, 0, 0x216294},
    {"key_space", 1, 0, 0, 0x216244}, {"key_s", 1, 0, 0, 0x2161dc}, {"key_d", 1, 0, 0, 0x2161e0},
    {"arac_ivme", 1, 0, 0}, {"arac_speed_kmh", 1, 0, 0}, {"arac_vites_no", 1, 0, 0},
    {"arac_turbo", 1, 0, 0}, {"start_turbo", 1, 0, 0}, {"turbo_ekle_miktar", 1, 0, 0},
    {"c4_leftright_yon", 1, 0, 0}, {"c4_eski_havazaman", 1, 0, 0}, {"c4_guncel_havazaman", 1, 0, 0},
    {"collision_ok", 1, 0, 0}, {"crash_miktar", 1, 0, 0}, {"crash_hedef", 1, 0, 0},
    {"ghost_yaris_start", 1, 0, 0}, {"game_over_ok", 1, 0, 0}, {"oyun_oynanabilir", 1, 0, 0},
    {"model_robot_ok", 1, 0, 0}, {"arac_durum_tip", 1, 0, 0}, {"robot_action_no", 1, 0, 0},
    {"t_oyun_zaman", 1, 0, 0}, {"arac_gidis_pan", 1, 0, 0}, {"arac_max_hiz", 1, 0, 0},
    {"fe_max_donmehiz", 1, 0, 0}, {"fe_hiz_donmeazal", 1, 0, 0}, {"fe_yol_tutusmik", 1, 0, 0},
    {"fe_donmeivme_time", 1, 0, 0}, {"fe_toparlaivme_time", 1, 0, 0}, {"fe_hiz_tutusazal", 1, 0, 0},
    {"fe_hiz_gazbirak", 1, 0, 0}, {"yercekimi_gucu", 1, 0, 0},
    {"arac_pati_aktif", 1, 0, 0}, {"camera_tip_no", 1, 0, 0},
    {"p_aracgovde", 6, 1, 0},
};
#define VAR_COUNT (sizeof(vars) / sizeof(vars[0]))

static const char target_path[] = "Z:\\scratch\\app\\c4.exe";
static const char output_path[] = "Z:\\scratch\\handling-samples.csv";
static HANDLE output, target;
static u32 acknex, resolved[VAR_COUNT], sources[VAR_COUNT];
static char line[8192];
static u32 line_size;
static unsigned char table[256];

static void text(const char *s) { while (*s && line_size < sizeof(line) - 2) line[line_size++] = *s++; }
static void decimal(u32 v)
{
    char digits[10]; u32 n = 0;
    do { digits[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n && line_size < sizeof(line) - 2) line[line_size++] = digits[--n];
}
static void sdecimal(u32 v) { if (v & 0x80000000u) { text("-"); decimal(0u - v); } else decimal(v); }
static void hex32(u32 v)
{
    char s[11]; u32 i; s[0] = '0'; s[1] = 'x'; s[10] = 0;
    for (i = 0; i < 8; ++i) s[9 - i] = "0123456789abcdef"[(v >> (i * 4)) & 15];
    text(s);
}
static void dec64(u64 v)
{
    char digits[20]; u32 n = 0;
    do { digits[n++] = (char)('0' + (u32)(v % 10)); v /= 10; } while (v);
    while (n && line_size < sizeof(line) - 2) line[line_size++] = digits[--n];
}
static void flush(void)
{
    u32 at = 0;
    line[line_size++] = '\n';
    while (at < line_size) {
        u32 n = 0;
        if (!WriteFile(output, line + at, line_size - at, &n, 0) || !n) ExitProcess(3);
        at += n;
    }
    line_size = 0;
}
static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int iequal(const char *a, const char *b)
{
    while (*a && lower(*a) == lower(*b)) { ++a; ++b; }
    return lower(*a) == lower(*b);
}
static int rd(u32 address, void *bytes, u32 count)
{
    u32 got = 0;
    if (!address) return 0;
    return ReadProcessMemory(target, (const void *)address, bytes, count, &got) && got == count;
}
static u32 rd32(u32 address, int *ok)
{
    u32 v = 0;
    if (!rd(address, &v, 4)) *ok = 0;
    return v;
}
static void note(const char *what) { text("# "); text(what); flush(); }

static int find_target(void)
{
    Process process; Module module; HANDLE processes, modules; u32 pid = 0, base = 0;
    processes = CreateToolhelp32Snapshot(2, 0);
    if (processes == INVALID) return 0;
    process.size = sizeof(process);
    if (Process32First(processes, &process)) do {
        if (!iequal(process.exe, "C4.exe")) continue;
        modules = CreateToolhelp32Snapshot(0x18, process.pid);
        if (modules == INVALID) continue;
        module.size = sizeof(module);
        if (Module32First(modules, &module)) {
            int exact = 0; u32 dll = 0;
            do {
                if (iequal(module.name, "C4.exe") && iequal(module.path, target_path)) exact = 1;
                if (iequal(module.name, "acknex.dll")) dll = module.base;
            } while (Module32Next(modules, &module));
            if (exact && dll) { pid = process.pid; base = dll; }
        }
        CloseHandle(modules);
    } while (!pid && Process32Next(processes, &process));
    CloseHandle(processes);
    if (!pid) return 0;
    target = OpenProcess(0x410, 0, pid);
    if (!target) return 0;
    acknex = base;
    text("# target pid="); decimal(pid); text(" acknex="); hex32(base); flush();
    return 1;
}

/* engine lookup route 1000ee00/10012fd0/10012eb0/10002a80 (read-only mirror). */
static u32 lookup(const char *name, u32 *tag_out, u32 *payload_out)
{
    int ok = 1; u32 mode, gate, root, index, node, hops = 0; i32 sum = 0; u32 i;
    mode = rd32(acknex + 0x2246d0, &ok);
    gate = rd32(acknex + 0x218ba4, &ok);
    root = rd32(acknex + 0x201644, &ok);
    if (!ok || !(mode & 1) || !gate || !root) return 0;
    for (i = 0; name[i]; ++i) {
        signed char m = (signed char)table[(unsigned char)name[i]];
        if (!m) return 0;
        if (i < 20) sum += m;
    }
    if (i >= 64) return 0;
    if (sum > 1280) sum -= 1280;
    index = sum < 0 ? 0 : sum > 1279 ? 1279 : (u32)sum;
    node = rd32(root + 4 * index, &ok);
    while (ok && node && hops++ < 512) {
        u32 words[5]; char candidate[65];
        if (!rd(node, words, sizeof(words))) return 0;
        memset(candidate, 0, sizeof(candidate));
        if (words[1] && (rd(words[1], candidate, 64) || rd(words[1], candidate, 32) || rd(words[1], candidate, 16))
            && iequal(candidate, name)) {
            u32 object;
            *tag_out = words[3]; *payload_out = words[4];
            if (words[3] == 0x1e) {
                u32 box[6];
                if (!rd(words[4], box, sizeof(box))) return 0;
                text("# box "); text(name); text(" effective_tag="); hex32(box[1]);
                text(" raw="); hex32(box[4]); text(" indirect="); hex32(box[5]); flush();
                if (box[1] == 3 || box[1] == 9) object = box[4];
                else object = box[5] ? rd32(box[4], &ok) : box[4];
            } else if (words[3] == 9) object = words[4] + 4;
            else if (words[3] == 3) object = words[4] + 0x10;
            else object = words[4];
            return ok ? object : 0;
        }
        node = words[0];
    }
    return 0;
}

static u32 resolve_all(void)
{
    u32 i, count = 0; int ok = 1;
    if (!rd(acknex + 0x1d7c30, table, sizeof(table))) return 0;
    for (i = 0; i < VAR_COUNT; ++i) {
        u32 tag = 0, payload = 0, address;
        if (resolved[i]) { ++count; continue; }
        if (vars[i].direct_rva) { address = acknex + vars[i].direct_rva; sources[i] = 3; }
        else address = lookup(vars[i].name, &tag, &payload);
        if (address && !sources[i]) sources[i] = 1;
        else if (vars[i].keyword_slot) {
            ok = 1;
            address = rd32(acknex + vars[i].keyword_slot, &ok);
            if (!ok) address = 0;
            if (address) sources[i] = 2;
        }
        if (!address) continue;
        resolved[i] = address; ++count;
        {
            u32 first = 0; ok = 1; first = rd32(address, &ok);
            text("# resolved "); text(vars[i].name); text(sources[i] == 1 ? " via=symbol tag=" : sources[i] == 2 ? " via=keyword_slot tag=" : " via=direct_rva tag=");
            hex32(tag); text(" payload="); hex32(payload); text(" address="); hex32(address);
            text(" first="); sdecimal(first); flush();
        }
    }
    return count;
}

void __stdcall samplerStartup(void)
{
    u64 frequency = 0, now = 0, started = 0; u32 i, last_frame = 0xffffffffu, misses = 0, attempts = 0;
    output = CreateFileA(output_path, 0x40000000u, 1, 0, 1, 0x80, 0); /* CREATE_NEW */
    if (output == INVALID) ExitProcess(2);
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&started);
    text("# qpc_frequency="); dec64(frequency); text(" qpc_start="); dec64(started); flush();
    while (!find_target()) {
        if (++attempts > 1200) { note("no target within 600 s"); ExitProcess(4); }
        Sleep(500);
    }
    attempts = 0;
    for (;;) {
        u32 count = resolve_all();
        if (count == VAR_COUNT) break;
        if (++attempts > 600) break; /* keep partial resolution after 300 s */
        Sleep(500);
    }
    for (i = 0; i < VAR_COUNT; ++i) if (!resolved[i]) { text("# unresolved "); text(vars[i].name); flush(); }
    text("H,qpc,frame");
    for (i = 0; i < VAR_COUNT; ++i) {
        if (vars[i].kind == 1) {
            text(",ent_ptr,x,y,z,pan,tilt,roll");
        } else { text(","); text(vars[i].name); }
    }
    flush();
    for (;;) {
        int ok = 1; u32 frame = rd32(acknex + 0x2019e8, &ok);
        if (!ok) { if (++misses > 2000) { note("target unreadable; stop"); ExitProcess(0); } Sleep(1); continue; }
        misses = 0;
        if (frame == last_frame) { Sleep(1); continue; }
        last_frame = frame;
        QueryPerformanceCounter(&now);
        text("S,"); dec64(now - started); text(","); decimal(frame);
        for (i = 0; i < VAR_COUNT; ++i) {
            if (vars[i].kind == 1) {
                u32 entity = 0, words[6] = {0, 0, 0, 0, 0, 0}, j; int eok = 1;
                if (resolved[i]) entity = rd32(resolved[i], &eok);
                if (entity) rd(entity + 0x10, words, sizeof(words));
                text(","); hex32(entity);
                for (j = 0; j < 6; ++j) { text(","); sdecimal(words[j]); }
            } else {
                u32 v = 0; int vok = 1;
                if (resolved[i]) v = rd32(resolved[i], &vok);
                text(","); if (resolved[i] && vok) sdecimal(v); else text("NA");
            }
        }
        flush();
    }
}
