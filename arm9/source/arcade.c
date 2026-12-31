// SPDX-License-Identifier: MIT
//
// Arcade: the game list, tiles, per-game options and starting games.

#include "desktop.h"

static void icache_clear(void);

int arc_view = 0;           // Arcade: 0 list, 1 tiles (ARCVIEW= in the settings file)

// Arcade lists the .nds files on the SD card and launches one with a
// double-click (or the PLAY button). Homebrew goes straight through our own
// launcher. Retail games are handed to nds-bootstrap, the same way TWiLight
// Menu++ does it: we write the game's path into sd:/_nds/nds-bootstrap.ini and
// launch nds-bootstrap itself. QUIT_PATH points back at the desktop, so
// quitting a game returns here.

#define ARC_MAX       300

#define ARC_KIND_UNKNOWN 3

#define ARC_TAB_GBA 1

Game *games = NULL;          // .nds files (DS and DSi tab)
int ngames = 0;
static Game *gbas = NULL;           // .gba files (GBA tab)
static int ngbas = 0;
int arc_tab = ARC_TAB_NDS;
static Game *scan_list;             // where arc_add() puts what it finds
static int *scan_n;
int arc_scanned = 0;
int arc_scroll = 0;
int arc_sel = -1;
static int arc_last_row = -1, arc_last_frame = -1000;
char arc_msg[32] = "";
static int arc_msg_until = 0;
int arcade_go = 0;           // main loop: start the hand-off
char own_path[ARC_PATH_LEN] = "";   // where the desktop's .nds lives

void set_arc_msg(const char *s)
{
    message(arc_msg, sizeof(arc_msg), &arc_msg_until, 180, "ARCADE", s);
}

static int str_ieq_n(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char ca = a[i], cb = b[i];
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb) return 0;
        if (!ca) return 1;
    }
    return 1;
}

int str_icmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        char ca = *a, cb = *b;
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb || !ca) return (unsigned char)ca - (unsigned char)cb;
    }
}

// Files that are part of the system, not something to play.
static int arc_skip_file(const char *path, const char *name)
{
    if (own_path[0] && str_icmp(path, own_path) == 0) return 1;
    if (str_ieq_n(name, "nds-bootstrap", 13)) return 1;
    if (str_ieq_n(name, "boot.nds", 9)) return 1;
    return 0;
}

static void arc_add(const char *dir, const char *name)
{
    if (*scan_n >= ARC_MAX) return;
    Game *g = &scan_list[*scan_n];
    size_t dl = strlen(dir);
    const char *sep = (dl > 0 && dir[dl - 1] == '/') ? "" : "/";
    int n = snprintf(g->path, sizeof(g->path), "%s%s%s", dir, sep, name);
    if (n < 0 || n >= (int)sizeof(g->path)) return;   // path too long to launch
    if (arc_skip_file(g->path, name)) return;
    for (int i = 0; i < *scan_n; i++)
        if (str_icmp(scan_list[i].path, g->path) == 0) return;   // seen already
    size_t nl = strlen(name) - 4;                     // drop ".nds" / ".gba"
    if (nl >= sizeof(g->name)) nl = sizeof(g->name) - 1;
    memcpy(g->name, name, nl);
    g->name[nl] = 0;
    g->kind = (scan_list == gbas) ? ARC_KIND_GBA : 0xFF;   // .nds: not checked yet
    (*scan_n)++;
}

static int is_dsi_file(const char *name)
{
    size_t n = strlen(name);
    return n >= 5 && str_icmp(name + n - 4, ".dsi") == 0;
}

int is_gba(const char *name)
{
    size_t n = strlen(name);
    return n >= 5 && str_icmp(name + n - 4, ".gba") == 0;
}

static void arc_scan_dir(const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && *scan_n < ARC_MAX) {
        music_keepalive();
        const char *nm = e->d_name;
        if (nm[0] == '.') continue;
        if (e->d_type == DT_DIR) {
            // "_nds" holds TWiLight and nds-bootstrap themselves, "saves" holds saves
            if (depth <= 0 || nm[0] == '_' || str_icmp(nm, "saves") == 0) continue;
            char sub[ARC_PATH_LEN];
            size_t dl = strlen(dir);
            const char *sep = (dl > 0 && dir[dl - 1] == '/') ? "" : "/";
            int n = snprintf(sub, sizeof(sub), "%s%s%s", dir, sep, nm);
            if (n > 0 && n < (int)sizeof(sub))
                arc_scan_dir(sub, depth - 1);
        } else if (scan_list == gbas ? is_gba(nm) : (is_nds(nm) || is_dsi_file(nm))) {
            arc_add(dir, nm);
        }
    }
    closedir(d);
}

// alphabetical, ignoring case (insertion sort: small lists, rare runs)
static void arc_sort(Game *list, int n)
{
    for (int i = 1; i < n; i++) {
        Game t = list[i];
        int j = i - 1;
        while (j >= 0 && str_icmp(list[j].name, t.name) > 0) {
            list[j + 1] = list[j];
            j--;
        }
        list[j + 1] = t;
    }
}

void arcade_scan(void)
{
    if (!games) games = calloc(ARC_MAX, sizeof(Game));
    if (!gbas) gbas = calloc(ARC_MAX, sizeof(Game));
    ngames = ngbas = 0;
    arc_scroll = 0;
    arc_sel = -1;
    arc_scanned = 1;
    icache_clear();
    if (!games || !gbas || !sd_ok) return;
    find_card_root();

    // TWiLight's usual folders first, then the root of the card (files only)
    static const char *const dirs[] = { "roms/nds", "roms/dsi", "nds", "games", "homebrew", "roms" };
    static const char *const gdirs[] = { "roms/gba", "gba", "roms" };
    char path[ARC_PATH_LEN];
    scan_list = games;
    scan_n = &ngames;
    for (unsigned i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        snprintf(path, sizeof(path), "%s%s", card_root, dirs[i]);
        arc_scan_dir(path, 2);
    }
    arc_scan_dir(card_root, 0);
    arc_sort(games, ngames);

    scan_list = gbas;
    scan_n = &ngbas;
    for (unsigned i = 0; i < sizeof(gdirs) / sizeof(gdirs[0]); i++) {
        snprintf(path, sizeof(path), "%s%s", card_root, gdirs[i]);
        arc_scan_dir(path, 2);
    }
    arc_scan_dir(card_root, 0);
    arc_sort(gbas, ngbas);
}

// the list the window shows now
Game *arc_list(void) { return arc_tab == ARC_TAB_GBA ? gbas : games; }
int arc_count(void)  { return arc_tab == ARC_TAB_GBA ? ngbas : ngames; }

// Retail games are built with Nintendo's SDK, whose ARM9 startup code begins
// by switching interrupts off: "mov r12, #0x04000000" then
// "str r12, [r12, #0x208]". Homebrew toolchains start differently. DSiWare
// has a title ID with the high word 0x00030004 (or 0x00030005/0x0003000F for
// system titles).
u8 arc_kind_of(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return ARC_KIND_UNKNOWN;
    u8 h[0x240];
    size_t got = fread(h, 1, sizeof(h), f);
    if (got < 0x40) { fclose(f); return ARC_KIND_UNKNOWN; }

    u32 a9_off = rd32(h, 0x20), a9_ent = rd32(h, 0x24), a9_ram = rd32(h, 0x28);
    int sdk = 0;
    if (a9_ent >= a9_ram && a9_ent - a9_ram < 0x100000u) {
        u32 w[2] = { 0, 0 };
        if (fseek(f, (long)(a9_off + (a9_ent - a9_ram)), SEEK_SET) == 0 &&
            fread(w, 4, 2, f) == 2 && w[0] == 0xE3A0C301u && w[1] == 0xE58CC208u)
            sdk = 1;
    }
    // DSi homebrew often carries a DSiWare-style title ID too, so only an
    // SDK-built file counts as DSiWare.
    u8 kind = sdk ? ARC_KIND_GAME : ARC_KIND_APP;
    if (sdk && got >= 0x238 && (h[0x12] & 0x02)) {
        u32 tid_hi = rd32(h, 0x234);
        if (tid_hi == 0x00030004u || tid_hi == 0x00030005u || tid_hi == 0x0003000Fu)
            kind = ARC_KIND_DSIWARE;
    }
    fclose(f);
    return kind;
}

static u8 arc_kind(int i)
{
    Game *g = &arc_list()[i];
    if (g->kind == 0xFF) g->kind = arc_kind_of(g->path);
    return g->kind;
}

// ---- nds-bootstrap hand-off for retail games
// Is anything there by that name, file or folder? (fopen can't open a
// folder, so a folder used to look free and a rename onto it then failed.)
static const char *no_save_file(void)
{
    static char m[32];
    snprintf(m, sizeof(m), "NO SAVE FILE: %s", card_why());
    return m;
}

int file_exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

// Set "KEY = value" lines in sd:/_nds/nds-bootstrap.ini, keeping every other
// line (TWiLight's settings) as it was. Returns 0 on failure.
static int ini_set_keys(const char *ini_path, const char *const *keys,
                        const char *const *vals, int nkeys)
{
    // the whole file, however long, plus room for our own lines
    size_t n = 0, size = 0;
    FILE *f = safe_open_r(ini_path);
    if (f) {
        fseek(f, 0, SEEK_END);
        size = (size_t)ftell(f);
        fseek(f, 0, SEEK_SET);
    }
    size_t room = size + 64;
    for (int k = 0; k < nkeys; k++) room += strlen(keys[k]) + strlen(vals[k]) + 8;
    char *in = malloc(size + 64), *out = malloc(room);
    if (!in || !out) { if (f) fclose(f); free(in); free(out); return 0; }
    if (f) {
        n = fread(in, 1, size, f);
        fclose(f);
        if (n != size) { free(in); free(out); return 0; }       // not all of it: leave it alone
    }
    in[n] = 0;
    if (n == 0) { strcpy(in, "[NDS-BOOTSTRAP]\n"); n = strlen(in); }

    int done[32] = { 0 };
    size_t o = 0;
    const char *p = in;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p + 1) : strlen(p);
        // which key, if any, does this line set?
        const char *q = p;
        while (*q == ' ' || *q == '\t') q++;
        int hit = -1;
        for (int k = 0; k < nkeys; k++) {
            size_t kl = strlen(keys[k]);
            if (strncmp(q, keys[k], kl) == 0) {
                const char *r = q + kl;
                while (*r == ' ' || *r == '\t') r++;
                if (*r == '=') { hit = k; break; }
            }
        }
        if (hit >= 0 && !done[hit]) {
            o += snprintf(out + o, room - o, "%s = %s\n", keys[hit], vals[hit]);
            done[hit] = 1;
        } else if (hit < 0) {
            memcpy(out + o, p, len);
            o += len;
            if (!eol) out[o++] = '\n';
        }
        p += len;
    }
    for (int k = 0; k < nkeys; k++)
        if (!done[k])
            o += snprintf(out + o, room - o, "%s = %s\n", keys[k], vals[k]);

    int ok = 0;
    f = safe_open_w(ini_path);
    if (f) {
        ok = fwrite(out, 1, o, f) == o;
        if (ok) ok = safe_commit(f, ini_path);
        else { fclose(f); safe_drop(ini_path); }
    }
    free(in);
    free(out);
    return ok;
}

// ---- save sizes
// Most DS games keep their progress in 512 KB or less, and a save file that
// is bigger than the game needs works fine, so 512 KB is the default (as in
// TWiLight). These games need more; without enough room they can't save.
// Lists of 4-letter game codes (from the header at 0x0C), demos included.
static const char sav_1mb[] =
    "A2YJAZLEAZLJAZLKAZLPBKIEBKIJBKIPC6PEC6PJC6PPIMWEIMWJIMWPTC4JTFQJTPPJVAAE"
    "VANJVEBJVETPVOSJYBNDYBNEYBNFYBNJYBNP";
static const char sav_8mb[] =
    "A23EA26EA26PA27PA29EA29PA32EA36CA36EA36PA39EA43EA43PA45PA55EA57EA57PA58E"
    "A58PA59EA62PA63EA74PA76EA79PA85EA85PA95EAAREAEBEAIPEAIPPAJ2PALCPANDUATIE"
    "ATIJATIPAXBJAZDEBLXNBLXQBLYNBLYQBT4PBT4XCIOECM7ECPKPCPNPCQFJCQWHTDTEUAMA"
    "UXBPVAAJVAAKVAAVY23EY28EY28PY2FPY2JEY2JPY2MEY2WEY2WPY2YPY36EY49EY49PY4AP"
    "Y4CEY4CPY4GEY4GPY4IEY4REY4RPY4SEY4UEY4UPY4YEY52EY54PY56EY56XY5REY5RPY5RX"
    "Y5SEY5TEY5VEY5XPY5YEY6DEY6PPY6REY6SPY6UPY6XPY6ZFY6ZIY73EY7DEY7GPY7SEY7SP"
    "Y7YEY85ZY8CEY8CPY8FEY8KPY8PEY9HEY9JZYC5EYC5PYDLEYEWJYHUPYK6EYK6PYP3PYPUP";
static const char sav_16mb[] = "UOREUORJUORP";      // WarioWare D.I.Y.
static const char sav_64mb[] = "USKV";

static int code_in(const char *list, const char *code)
{
    for (const char *c = list; c[0]; c += 4)
        if (memcmp(c, code, 4) == 0) return 1;
    return 0;
}

// How big the save for this game should be.
static u32 arc_save_size(const char *rom)
{
    char code[4] = { 0 };
    FILE *f = fopen(rom, "rb");
    if (f) {
        if (fseek(f, 0x0C, SEEK_SET) != 0 || fread(code, 1, 4, f) != 4) memset(code, 0, 4);
        fclose(f);
    }
    if (code_in(sav_64mb, code)) return 64u << 20;
    if (code_in(sav_16mb, code)) return 16u << 20;
    if (code_in(sav_8mb, code))  return 8u << 20;
    if (code_in(sav_1mb, code))  return 1u << 20;
    return 512u << 10;
}

// <rom folder>/saves/<rom name>.sav, the same place TWiLight keeps saves, so
// progress carries over between the two. A missing save is created at the
// size the game needs (see above), filled with zeros. A save that is too
// small for its game (Arcade used to make every save 512 KB) is made longer;
// what is already in it is never changed, and a save is never shortened.
static int arc_prepare_save(const char *rom, char *sav, size_t savsz)
{
    const char *slash = strrchr(rom, '/');
    if (!slash) return 0;
    size_t dl = (size_t)(slash - rom);
    const char *base = slash + 1;
    size_t bl = strlen(base);
    if (bl > 4) bl -= 4;   // drop ".nds"
    char dir[ARC_PATH_LEN];
    if (snprintf(dir, sizeof(dir), "%.*s/saves", (int)dl, rom) >= (int)sizeof(dir)) return 0;
    mkdir(dir, 0777);
    if (snprintf(sav, savsz, "%s/%.*s.sav", dir, (int)bl, base) >= (int)savsz) return 0;

    u32 want = arc_save_size(rom);
    u32 have = 0;
    struct stat st;
    if (stat(sav, &st) == 0) have = (u32)st.st_size;
    if (have >= want) return 1;

    FILE *f = fopen(sav, have ? "r+b" : "wb");
    if (!f) return 0;
    if (have && fseek(f, 0, SEEK_END) != 0) { fclose(f); return 0; }
    static u8 zeros[4096];
    int ok = 1;
    for (u32 at = have; at < want && ok; at += sizeof(zeros)) {
        u32 n = want - at < sizeof(zeros) ? want - at : sizeof(zeros);
        ok = fwrite(zeros, 1, n, f) == n;
        if ((at & 0x3FFFF) == 0) music_keepalive();
    }
    if (fclose(f) != 0) ok = 0;
    return ok;
}

// ---- per-game options (Arcade > INFO), kept in sd:/_nds/dsi-desktop-games.txt
// as "cpu|vram|dsimode|language|path" lines. Games without a line use the
// defaults below, the same ones TWiLight Menu++ starts from.
typedef struct { s8 cpu, vram, dsi, lang; } GameOpts;
static const GameOpts opts_default = { 0, 0, 1, -1 };

static void opts_path(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%s_nds/dsi-desktop-games.txt", card_root);
}

static GameOpts opts_get(const char *game)
{
    GameOpts o = opts_default;
    char p[64], line[ARC_PATH_LEN + 32];
    opts_path(p, sizeof(p));
    FILE *f = safe_open_r(p);
    if (!f) return o;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        int c, v, d, l, at = 0;
        if (sscanf(line, "%d|%d|%d|%d|%n", &c, &v, &d, &l, &at) == 4 && at > 0 &&
            str_icmp(line + at, game) == 0) {
            o.cpu = (s8)(c != 0); o.vram = (s8)(v != 0); o.dsi = (s8)(d != 0);
            o.lang = (s8)(l < -1 || l > 7 ? -1 : l);
            break;
        }
    }
    fclose(f);
    return o;
}

static void opts_set(const char *game, GameOpts o)
{
    char p[64];
    opts_path(p, sizeof(p));
    FILE *in = safe_open_r(p), *out = safe_open_w(p);
    if (!out) { if (in) fclose(in); return; }
    char line[ARC_PATH_LEN + 32];
    if (in) {
        while (fgets(line, sizeof(line), in)) {
            int c, v, d, l, at = 0;
            char t[ARC_PATH_LEN + 32];
            snprintf(t, sizeof(t), "%s", line);
            t[strcspn(t, "\r\n")] = 0;
            if (sscanf(t, "%d|%d|%d|%d|%n", &c, &v, &d, &l, &at) == 4 && at > 0 &&
                str_icmp(t + at, game) == 0)
                continue;                          // replaced below
            fputs(line, out);
        }
        fclose(in);
    }
    fprintf(out, "%d|%d|%d|%d|%s\n", o.cpu, o.vram, o.dsi, o.lang, game);
    safe_commit(out, p);
}

static const char *const lang_names[8] = { "JAPANESE", "ENGLISH", "FRENCH", "GERMAN",
                                           "ITALIAN", "SPANISH", "CHINESE", "KOREAN" };
// ---- DSiWare from the SD card, through nds-bootstrap
// A DSiWare game keeps its data in up to three files next to its saves:
// .pub (public save), .prv (private save) and .bnr (banner save), the same
// names TWiLight uses. Public and private saves are small FAT12 disks, the
// way the DSi formats them. A missing one is made empty; an existing one is
// never touched.

static void wr16(u8 *b, int o, u32 v) { b[o] = (u8)v; b[o + 1] = (u8)(v >> 8); }
static void wr32(u8 *b, int o, u32 v) { wr16(b, o, v); wr16(b, o + 2, v >> 16); }

// An empty FAT12 file system of `size` bytes. The disk geometry is chosen so
// that sectors = sectors_per_track * heads * heads fills as much as fits,
// growing heads and sectors per track in turn.
static int make_fat12_image(const char *path, u32 size)
{
    if (size < 0x200 * 8) return 0;
    u32 maxsec = size / 0x200;
    u32 spt = 1, heads = 1, total = 1;
    for (;;) {
        if ((spt) * (heads + 1) * (heads + 1) <= maxsec) {
            heads++;
            total = spt * heads * heads;
        } else break;
        if ((spt + 1) * heads * heads <= maxsec) {
            spt++;
            total = spt * heads * heads;
        }
    }
    if ((spt + 1) * heads * heads <= maxsec) { spt++; total = spt * heads * heads; }

    u32 spc = total > 8192 ? 8 : total > 1024 ? 4 : 1;
    u32 root_ents = size < 0x8C000 ? 32 : 512;
    u32 clusters = (total + spc - 1) / spc;
    u32 fat_bytes = ((clusters + 2) * 3 + 1) / 2;
    u32 fat_secs = (fat_bytes + 0x1FF) / 0x200;

    static u8 sec[0x200];
    memset(sec, 0, sizeof(sec));
    sec[0] = 0xE9;                              // jump
    memcpy(sec + 3, "MSWIN4.1", 8);
    wr16(sec, 0x0B, 0x200);                     // bytes per sector
    sec[0x0D] = (u8)spc;
    wr16(sec, 0x0E, 1);                         // reserved sectors
    sec[0x10] = 2;                              // FATs
    wr16(sec, 0x11, root_ents);
    wr16(sec, 0x13, total);
    sec[0x15] = 0xF8;                           // media: fixed disk
    wr16(sec, 0x16, fat_secs);
    wr16(sec, 0x18, spt);
    wr16(sec, 0x1A, heads);
    sec[0x24] = 0x05;                           // drive number
    sec[0x26] = 0x29;                           // extended boot signature
    wr32(sec, 0x27, 0x12345678);                // volume id
    memcpy(sec + 0x2B, "VOLUMELABEL", 11);
    memcpy(sec + 0x36, "FAT12   ", 8);
    sec[0x1FE] = 0x55;
    sec[0x1FF] = 0xAA;

    FILE *f = safe_open_w(path);          // never leaves half a save behind
    if (!f) return 0;
    int ok = fwrite(sec, 1, 0x200, f) == 0x200;
    memset(sec, 0, sizeof(sec));
    for (u32 at = 0x200; at < size && ok; at += 0x200) {
        u32 s_no = at / 0x200;
        int fat_start = (s_no == 1 || s_no == 1 + fat_secs);
        if (fat_start) { sec[0] = 0xF8; sec[1] = 0xFF; sec[2] = 0xFF; }
        u32 n = size - at < 0x200 ? size - at : 0x200;
        ok = fwrite(sec, 1, n, f) == n;
        if (fat_start) { sec[0] = sec[1] = sec[2] = 0; }
        if ((at & 0xFFFF) == 0) music_keepalive();
    }
    if (ok) return safe_commit(f, path);
    fclose(f);
    safe_drop(path);
    return 0;
}

// <rom folder>/saves/<name><ext>
static int dsiware_save_path(const char *rom, const char *ext, char *out, size_t n)
{
    const char *slash = strrchr(rom, '/');
    if (!slash) return 0;
    const char *base = slash + 1;
    size_t bl = strlen(base);
    if (bl > 4) bl -= 4;
    char dir[ARC_PATH_LEN];
    if (snprintf(dir, sizeof(dir), "%.*s/saves", (int)(slash - rom), rom) >= (int)sizeof(dir)) return 0;
    mkdir(dir, 0777);
    return snprintf(out, n, "%s/%.*s%s", dir, (int)bl, base, ext) < (int)n;
}

static const char *nbs_path(char *out, size_t n)
{
    find_card_root();
    snprintf(out, n, "%s_nds/nds-bootstrap-release.nds", card_root);
    if (!file_exists(out)) snprintf(out, n, "%s_nds/nds-bootstrap-nightly.nds", card_root);
    return file_exists(out) ? out : NULL;
}

static void guess_own_path(void)
{
    if (own_path[0]) return;
    char guess[ARC_PATH_LEN];
    snprintf(guess, sizeof(guess), "%sdsi-desktop.nds", root_path);
    if (file_exists(guess)) clip_copy(own_path, sizeof(own_path), guess, (int)sizeof(own_path) - 1);
}

static const char *arc_start_dsiware(const Game *g)
{
    char nbs[ARC_PATH_LEN], ini[ARC_PATH_LEN];
    if (!nbs_path(nbs, sizeof(nbs))) return "NO NDS-BOOTSTRAP IN _NDS";
    snprintf(ini, sizeof(ini), "%s_nds/nds-bootstrap.ini", card_root);

    u8 h[0x240];
    FILE *f = fopen(g->path, "rb");
    if (!f) return "CAN'T OPEN GAME";
    size_t got = fread(h, 1, sizeof(h), f);
    fclose(f);
    if (got < sizeof(h)) return "BAD DSIWARE FILE";
    u32 pub = rd32(h, 0x238), prv = rd32(h, 0x23C);
    int bnr_save = (h[0x1BF] & 0x04) != 0;

    char pubp[ARC_PATH_LEN], prvp[ARC_PATH_LEN], bnrp[ARC_PATH_LEN];
    if (!dsiware_save_path(g->path, ".pub", pubp, sizeof(pubp)) ||
        !dsiware_save_path(g->path, ".prv", prvp, sizeof(prvp)) ||
        !dsiware_save_path(g->path, ".bnr", bnrp, sizeof(bnrp)))
        return "PATH TOO LONG";
    if (pub && !file_exists(pubp) && !make_fat12_image(pubp, pub)) return no_save_file();
    if (prv && !file_exists(prvp) && !make_fat12_image(prvp, prv)) return no_save_file();
    if (bnr_save && !file_exists(bnrp)) {
        FILE *b = safe_open_w(bnrp);
        if (!b) return no_save_file();
        static u8 zero[0x400];
        memset(zero, 0, sizeof(zero));
        zero[0] = 0x03; zero[1] = 0x01;          // banner version 0x0103 (DSi)
        int ok = 1;
        for (int i = 0; i < 0x4000 / 0x400 && ok; i++) {
            ok = fwrite(zero, 1, sizeof(zero), b) == sizeof(zero);
            zero[0] = zero[1] = 0;
        }
        if (ok) ok = safe_commit(b, bnrp);
        else { fclose(b); safe_drop(bnrp); }
        if (!ok) return no_save_file();
    }

    guess_own_path();
    GameOpts o = opts_get(g->path);
    char lang[8];
    snprintf(lang, sizeof(lang), "%d", o.lang);
    const char *keys[] = { "NDS_PATH", "APP_PATH", "SAV_PATH", "PRV_PATH", "BNR_PATH",
                           "MANUAL_PATH", "HOMEBREW_ARG", "LANGUAGE", "DSI_MODE", "BOOST_CPU",
                           "BOOST_VRAM", "DONOR_SDK_VER", "PATCH_MPU_REGION", "PATCH_MPU_SIZE",
                           "DSIWARE_SLOT1_MODE", "GAME_SOFT_RESET", "QUIT_PATH" };
    const char *vals[] = { g->path, g->path, pubp, prvp, bnrp,
                           "", "", lang, "1", "1",
                           "1", "5", "0", "0",
                           "0", "1", own_path };
    int nk = own_path[0] ? 17 : 16;
    if (!ini_set_keys(ini, keys, vals, nk)) return not_saved();

    launch_result_t r = launch_stage(nbs);
    if (r != LAUNCH_OK) return launch_result_str(r);
    return NULL;
}

static const char *arc_start_retail(const Game *g)
{
    char nbs[ARC_PATH_LEN], ini[ARC_PATH_LEN], sav[ARC_PATH_LEN];
    find_card_root();
    snprintf(nbs, sizeof(nbs), "%s_nds/nds-bootstrap-release.nds", card_root);
    if (!file_exists(nbs))
        snprintf(nbs, sizeof(nbs), "%s_nds/nds-bootstrap-nightly.nds", card_root);
    if (!file_exists(nbs)) return "NO NDS-BOOTSTRAP IN _NDS";
    snprintf(ini, sizeof(ini), "%s_nds/nds-bootstrap.ini", card_root);

    if (!arc_prepare_save(g->path, sav, sizeof(sav))) return no_save_file();

    // Per-game settings TWiLight may have left from the last game go back to
    // their automatic values. QUIT_PATH is only set when we know our path.
    // Where "Quit Game" in nds-bootstrap's in-game menu goes. If the loader
    // didn't tell us our own path, guess the usual file name in our folder.
    if (!own_path[0]) {
        char guess[ARC_PATH_LEN];
        snprintf(guess, sizeof(guess), "%sdsi-desktop.nds", root_path);
        if (file_exists(guess)) clip_copy(own_path, sizeof(own_path), guess, (int)sizeof(own_path) - 1);
    }

    GameOpts o = opts_get(g->path);
    char lang[8];
    snprintf(lang, sizeof(lang), "%d", o.lang);
    const char *keys[] = { "NDS_PATH", "SAV_PATH", "DONOR_SDK_VER",
                           "PATCH_MPU_REGION", "PATCH_MPU_SIZE", "MANUAL_PATH",
                           "HOMEBREW_ARG", "LANGUAGE", "DSI_MODE", "BOOST_CPU",
                           "BOOST_VRAM", "QUIT_PATH" };
    const char *vals[] = { g->path, sav, "0", "0", "0", "", "", lang,
                           o.dsi ? "1" : "0", o.cpu ? "1" : "0", o.vram ? "1" : "0", own_path };
    int nk = own_path[0] ? 12 : 11;
    if (!ini_set_keys(ini, keys, vals, nk)) return not_saved();

    launch_result_t r = launch_stage(nbs);
    if (r != LAUNCH_OK) return launch_result_str(r);
    return NULL;
}

// ---- GBA games
// A DSi has no GBA slot, so GBA games run in an emulator, found where
// TWiLight Menu++ keeps it:
//  - GBARunner3, if it is installed, started with the game as argv[1];
//  - otherwise GBARunner2 for the DSi, started through nds-bootstrap-hb with
//    the game as HOMEBREW_ARG (TWiLight's own way). GBARunner2 needs the GBA
//    BIOS as bios.bin at the top of the card, in gba/ or in _gba/.
static const char *arc_find(char *out, size_t n, const char *const *names, int count)
{
    for (int i = 0; i < count; i++) {
        snprintf(out, n, "%s%s", card_root, names[i]);
        if (file_exists(out)) return out;
    }
    return NULL;
}

// GBARunner2 only opens bios.bin at the top of the card, in gba/ or in _gba/.
// A BIOS dump is often named something else (gba_bios.bin, GBA BIOS.bin, or
// bios.bin.bin when Windows hides extensions), so look for any 16 KB .bin
// file with "bios" in its name in those folders (and roms/gba) and copy it
// to sd:/bios.bin.
#define GBA_BIOS_SIZE 16384
static long file_size(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 ? (long)st.st_size : -1;
}

static int str_icontains(const char *s, const char *w)
{
    size_t n = strlen(w);
    for (; *s; s++)
        if (str_ieq_n(s, w, n)) return 1;
    return 0;
}

static int copy_file(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    if (!in) return 0;
    FILE *out = fopen(to, "wb");
    if (!out) { fclose(in); return 0; }
    char buf[2048];
    size_t n;
    int ok = 1;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
        if (fwrite(buf, 1, n, out) != n) { ok = 0; break; }
    fclose(in);
    if (fclose(out) != 0) ok = 0;
    return ok;
}

static const char *arc_find_bios(char *out, size_t n)
{
    static const char *const dirs[] = { "", "gba/", "_gba/", "roms/gba/" };
    int wrong_size = 0;
    for (int i = 0; i < 3; i++) {     // where GBARunner2 itself looks
        snprintf(out, n, "%s%sbios.bin", card_root, dirs[i]);
        long sz = file_size(out);
        if (sz == GBA_BIOS_SIZE) return NULL;
        if (sz >= 0) wrong_size = 1;
    }
    for (int i = 0; i < 4; i++) {
        char dir[ARC_PATH_LEN];
        snprintf(dir, sizeof(dir), "%s%s", card_root, dirs[i]);
        DIR *d = opendir(dir);
        if (!d) continue;
        struct dirent *e;
        while ((e = readdir(d)) != NULL) {
            const char *nm = e->d_name;
            size_t l = strlen(nm);
            if (e->d_type == DT_DIR || l < 5 || !str_icontains(nm, "bios")) continue;
            if (str_icmp(nm + l - 4, ".bin") != 0 && str_icmp(nm + l - 4, ".gba") != 0) continue;
            char src[ARC_PATH_LEN];
            if (snprintf(src, sizeof(src), "%s%s", dir, nm) >= (int)sizeof(src)) continue;
            if (file_size(src) != GBA_BIOS_SIZE) { wrong_size = 1; continue; }
            closedir(d);
            snprintf(out, n, "%sbios.bin", card_root);
            if (file_size(out) >= 0) return "BIOS.BIN IS NOT 16 KB";   // don't overwrite
            return copy_file(src, out) ? NULL : "COULDN'T COPY THE BIOS";
        }
        closedir(d);
    }
    return wrong_size ? "BIOS FILE IS NOT 16 KB" : "NEEDS GBA BIOS.BIN";
}

static const char *arc_start_gba(const Game *g)
{
    char emu[ARC_PATH_LEN], nbs[ARC_PATH_LEN], ini[ARC_PATH_LEN], bios[ARC_PATH_LEN];
    find_card_root();

    static const char *const gbar3[] = { "_nds/TWiLightMenu/emulators/GBARunner3.nds" };
    if (arc_find(emu, sizeof(emu), gbar3, 1)) {
        launch_result_t r = launch_stage_arg(emu, g->path);
        return r == LAUNCH_OK ? NULL : launch_result_str(r);
    }

    static const char *const gbar2[] = { "_nds/GBARunner2_arm7dldi_dsi.nds",
                                         "_nds/GBARunner2_arm7dldi_nodsp_dsi.nds" };
    if (!arc_find(emu, sizeof(emu), gbar2, 2)) return "NO GBARUNNER IN _NDS";
    const char *berr = arc_find_bios(bios, sizeof(bios));
    if (berr) return berr;
    static const char *const hb[] = { "_nds/nds-bootstrap-hb-release.nds",
                                      "_nds/nds-bootstrap-hb-nightly.nds" };
    if (!arc_find(nbs, sizeof(nbs), hb, 2)) return "NO NDS-BOOTSTRAP-HB";

    snprintf(ini, sizeof(ini), "%s_nds/nds-bootstrap.ini", card_root);
    const char *keys[] = { "NDS_PATH", "HOMEBREW_ARG", "RAM_DRIVE_PATH",
                           "DSI_MODE", "BOOST_CPU", "BOOST_VRAM" };
    const char *vals[] = { emu, g->path, "", "0", "1", "0" };
    if (!ini_set_keys(ini, keys, vals, 6)) return not_saved();

    launch_result_t r = launch_stage_arg(nbs, g->path);
    return r == LAUNCH_OK ? NULL : launch_result_str(r);
}

// Stage a game or app and ask the main loop to hand off to it. Returns NULL
// when it's on its way, or a short reason it can't start.
const char *arc_play_game(Game *g, u8 k)
{
    const char *err = NULL;
    nds_staged = 0;
    if (k == ARC_KIND_GBA) {
        err = arc_start_gba(g);
    } else if (k == ARC_KIND_DSIWARE) {
        err = arc_start_dsiware(g);
    } else if (k == ARC_KIND_GAME) {
        err = arc_start_retail(g);
    } else {
        launch_result_t r = launch_stage(g->path);
        if (r != LAUNCH_OK) err = launch_result_str(r);
    }
    if (err) return err;
    nds_staged = 1;
    spaces_note_game(g->name, g->path);
    prof_add("play.count", 1);
    arcade_go = 1;
    return NULL;
}

// The second press of a double click came up again without moving.
void arcade_double(int i)
{
    arc_last_row = -1;
    arcade_play(i);
}

// Stage entry i of the list shown and ask the main loop to hand off to it.
void arcade_play(int i)
{
    if (i < 0 || i >= arc_count()) return;
    const char *err = arc_play_game(&arc_list()[i], arc_kind(i));
    if (err) { set_arc_msg(err); sound_beep(); return; }
    set_arc_msg("STARTING...");
}

// Start a DS game by its path, whatever the window is showing. PopPol asks
// for one by name, and the list may be on GBA or re-read by then.
int arcade_play_path(const char *path)
{
    for (int i = 0; i < ngames; i++) {
        if (strcmp(games[i].path, path) != 0) continue;
        arc_tab = ARC_TAB_NDS;
        arc_info = 0;
        arc_sel = i;
        arcade_play(i);
        return arcade_go;
    }
    set_arc_msg("CAN'T FIND THAT GAME");
    sound_beep();
    return 0;
}

// ---- Arcade window
#define AB_PLAY_W 30
#define ARC_TAB_W 40
#define ARC_TAB_X(t) (4 + (t) * (ARC_TAB_W - 1))
static int arc_list_y(const Window *wn) { return wn->y + TITLE_H + 12; }
static int arc_rows(const Window *wn)   { return (wn->h - TITLE_H - 12 - 16) / ROW_H; }

void arc_clamp_scroll(const Window *wn)
{
    int max = arc_count() - arc_rows(wn);
    if (max < 0) max = 0;
    if (arc_scroll > max) arc_scroll = max;
    if (arc_scroll < 0) arc_scroll = 0;
}

static void draw_small_cart_icon(int x, int y, int game, u8 fg, u8 bg)
{
    if (game == 2) {     // a GBA cartridge: wide, with a ridge on top
        rect(x, y + 1, 8, 5, fg);
        rect(x + 1, y + 2, 6, 3, bg);
        rect(x + 1, y, 6, 1, fg);
        rect(x + 2, y + 3, 4, 1, fg);
    } else if (game) {   // a game card with a notch          // a game card with a notch
        rect(x, y, 7, 6, fg);
        rect(x + 1, y + 1, 5, 4, bg);
        rect(x + 5, y, 2, 1, bg);
        rect(x + 2, y + 2, 3, 1, fg);
    } else {             // an app: a small window
        rect(x, y, 7, 6, fg);
        rect(x + 1, y + 2, 5, 3, bg);
    }
}

// ---- INFO: the selected game's icon, title and options
#define ICON_PAL 16                  // top-screen palette entries 16..31
int arc_info = 0;             // the INFO view is showing
static int info_idx = -1;            // which game it was read for
static u8 info_icon[32 * 32];        // palette indexes 0..15
static int info_has_icon = 0;
static char info_title[3][40];
static char info_code[5];
static GameOpts info_opts;

static void info_load(int i)
{
    Game *g = &arc_list()[i];
    info_idx = i;
    info_has_icon = 0;
    memset(info_title, 0, sizeof(info_title));
    clip_copy(info_title[0], sizeof(info_title[0]), g->name, 36);
    info_code[0] = 0;
    info_opts = opts_get(g->path);
    FILE *f = fopen(g->path, "rb");
    if (!f) return;
    u8 h[0x70];
    if (fread(h, 1, sizeof(h), f) == sizeof(h)) {
        memcpy(info_code, h + 0x0C, 4);
        info_code[4] = 0;
        for (int c = 0; c < 4; c++) if (info_code[c] < 32 || info_code[c] > 126) info_code[c] = '?';
        u32 bo = rd32(h, 0x68);
        static u8 b[0x440];
        if (bo && fseek(f, (long)bo, SEEK_SET) == 0 && fread(b, 1, sizeof(b), f) == sizeof(b)) {
            // 32x32 icon: 4x4 tiles of 8x8, 4 bits a pixel, then 16 colours
            for (int ty = 0; ty < 4; ty++)
                for (int tx = 0; tx < 4; tx++)
                    for (int py = 0; py < 8; py++)
                        for (int px = 0; px < 8; px++) {
                            u8 v = b[0x20 + (ty * 4 + tx) * 32 + py * 4 + px / 2];
                            info_icon[(ty * 8 + py) * 32 + tx * 8 + px] = (px & 1) ? v >> 4 : v & 15;
                        }
            for (int c = 0; c < 16; c++)
                BG_PALETTE[ICON_PAL + c] = b[0x220 + c * 2] | (b[0x221 + c * 2] << 8);
            info_has_icon = 1;
            // English title (up to three lines)
            int line = 0, o = 0;
            for (int c = 0; c < 128 && line < 3; c++) {
                u16 ch = b[0x340 + c * 2] | (b[0x341 + c * 2] << 8);
                if (!ch) break;
                if (ch == '\n') { info_title[line][o] = 0; line++; o = 0; continue; }
                if (o < 36) {
                    if (ch >= 'a' && ch <= 'z') ch -= 32;
                    info_title[line][o++] = (ch >= 32 && ch < 127) ? (char)ch : '?';
                }
            }
            if (line < 3) info_title[line][o] = 0;
        }
    }
    fclose(f);
}

#define AI_ROW(i) (TITLE_H + 50 + (i) * 12)
#define AI_BTN_X 90
#define AI_BTN_W 70

static void draw_arcade_info(const Window *wn)
{
    int x = wn->x, y = wn->y;
    char buf[48];
    if (info_has_icon) {
        for (int py = 0; py < 32; py++)
            for (int px = 0; px < 32; px++) {
                u8 v = info_icon[py * 32 + px];
                rect(x + 6 + px, y + TITLE_H + 6 + py, 1, 1, v ? ICON_PAL + v : WHITE);
            }
    } else {
        frame_rect(x + 6, y + TITLE_H + 6, 32, 32, BLACK);
    }
    for (int l = 0; l < 3; l++) text(x + 44, y + TITLE_H + 6 + l * 8, info_title[l], BLACK);
    u8 k = arc_kind(info_idx);
    snprintf(buf, sizeof(buf), "%s  %s", info_code[0] ? info_code : "",
             k == ARC_KIND_DSIWARE ? "DSIWARE" : k == ARC_KIND_GAME ? "DS GAME" : "HOMEBREW");
    text(x + 44, y + TITLE_H + 32, buf, BLACK);
    rect(x, y + TITLE_H + 42, wn->w, 1, BLACK);

    if (k == ARC_KIND_GAME) {
        text(x + 8, y + AI_ROW(0) + 2, "CPU SPEED", BLACK);
        draw_button(x + AI_BTN_X, y + AI_ROW(0), AI_BTN_W, info_opts.cpu ? "FAST (133 MHZ)" : "NORMAL");
        text(x + 8, y + AI_ROW(1) + 2, "VRAM BOOST", BLACK);
        draw_button(x + AI_BTN_X, y + AI_ROW(1), AI_BTN_W, info_opts.vram ? "ON" : "OFF");
        text(x + 8, y + AI_ROW(2) + 2, "DSI MODE", BLACK);
        draw_button(x + AI_BTN_X, y + AI_ROW(2), AI_BTN_W, info_opts.dsi ? "ON" : "OFF (DS ONLY)");
    } else if (k == ARC_KIND_DSIWARE) {
        text(x + 8, y + AI_ROW(0) + 2, "DSIWARE ALWAYS RUNS FAST, IN DSI MODE.", BLACK);
        text(x + 8, y + AI_ROW(1) + 2, "SAVES: .PUB/.PRV IN THE SAVES FOLDER.", BLACK);
    } else {
        text(x + 8, y + AI_ROW(0) + 2, "HOMEBREW STARTS DIRECTLY:", BLACK);
        text(x + 8, y + AI_ROW(1) + 2, "NO OPTIONS NEEDED.", BLACK);
    }
    if (k == ARC_KIND_GAME || k == ARC_KIND_DSIWARE) {
        text(x + 8, y + AI_ROW(3) + 2, "LANGUAGE", BLACK);
        draw_button(x + AI_BTN_X, y + AI_ROW(3), AI_BTN_W,
                    info_opts.lang < 0 ? "SAME AS DSI" : lang_names[info_opts.lang & 7]);
    }
    int by = wn->y + wn->h - NB_Y_FROM_BOTTOM;
    rect(x, by - 3, wn->w, 1, BLACK);
    draw_button(x + 6, by, AB_PLAY_W, "PLAY");
    draw_button(x + 6 + AB_PLAY_W + 4, by, 30, "BACK");
}

static void click_arcade_info(Window *wn, int cx, int cy)
{
    int x = wn->x, y = wn->y;
    int by = wn->y + wn->h - NB_Y_FROM_BOTTOM;
    if (in_rect(cx, cy, x + 6, by, AB_PLAY_W, NB_H)) { arc_info = 0; arcade_play(info_idx); return; }
    if (in_rect(cx, cy, x + 6 + AB_PLAY_W + 4, by, 30, NB_H)) { arc_info = 0; return; }
    u8 k = arc_kind(info_idx);
    GameOpts o = info_opts;
    if (k == ARC_KIND_GAME && in_rect(cx, cy, x + AI_BTN_X, y + AI_ROW(0), AI_BTN_W, NB_H)) o.cpu = !o.cpu;
    else if (k == ARC_KIND_GAME && in_rect(cx, cy, x + AI_BTN_X, y + AI_ROW(1), AI_BTN_W, NB_H)) o.vram = !o.vram;
    else if (k == ARC_KIND_GAME && in_rect(cx, cy, x + AI_BTN_X, y + AI_ROW(2), AI_BTN_W, NB_H)) o.dsi = !o.dsi;
    else if ((k == ARC_KIND_GAME || k == ARC_KIND_DSIWARE) &&
             in_rect(cx, cy, x + AI_BTN_X, y + AI_ROW(3), AI_BTN_W, NB_H))
        o.lang = (s8)(o.lang >= 5 ? -1 : o.lang + 1);      // console, then JP..ES
    else return;
    info_opts = o;
    opts_set(arc_list()[info_idx].path, o);
    sound_tick();
}

#define IC_N 16
typedef struct {
    int tab, idx;                    // which game (-1 = empty slot)
    u8 has;                          // 1 = it has an icon
    u8 px[32 * 32];                  // 0..15, 0 = see-through
    u32 rgb[16];
    char title[40];                  // first line of the banner title, or ""
    char code[5];
} IconCache;
static IconCache *icache = NULL;
static int ic_next = 0;

static void icache_clear(void)
{
    if (!icache) return;
    for (int i = 0; i < IC_N; i++) icache[i].idx = -1;
}

// A banner's 32x32 icon (4x4 tiles of 8x8, 4 bits a pixel) and its 16 colours.
static void banner_unpack(const u8 *b, u8 *out, u32 *rgb)
{
    for (int ty = 0; ty < 4; ty++)
        for (int tx = 0; tx < 4; tx++)
            for (int py = 0; py < 8; py++)
                for (int px = 0; px < 8; px++) {
                    u8 v = b[0x20 + (ty * 4 + tx) * 32 + py * 4 + px / 2];
                    out[(ty * 8 + py) * 32 + tx * 8 + px] = (px & 1) ? v >> 4 : v & 15;
                }
    for (int k = 0; k < 16; k++) {
        u16 v = b[0x220 + k * 2] | (b[0x221 + k * 2] << 8);
        int r = (v & 31) * 255 / 31, gg = ((v >> 5) & 31) * 255 / 31, bl = ((v >> 10) & 31) * 255 / 31;
        rgb[k] = (u32)(r << 16 | gg << 8 | bl);
    }
}

// A .nds file's own icon at half size, for the desktop: 16x16 colours, with
// NO_DOT where it is see-through. NULL when it has none.
u32 *game_pic(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    u32 *pic = NULL;
    u8 h[0x70], *b = malloc(0x240 + 1024);
    if (b && fread(h, 1, sizeof(h), f) == sizeof(h)) {
        u32 bo = rd32(h, 0x68), rgb[16];
        u8 *p = b + 0x240;
        if (bo && fseek(f, (long)bo, SEEK_SET) == 0 && fread(b, 1, 0x240, f) == 0x240 &&
            (pic = malloc(16 * 16 * sizeof(u32)))) {
            banner_unpack(b, p, rgb);
            for (int y = 0; y < 16; y++)
                for (int x = 0; x < 16; x++) {
                    int n = 0, r = 0, g = 0, bl = 0;
                    for (int k = 0; k < 4; k++) {
                        u8 v = p[(y * 2 + (k >> 1)) * 32 + x * 2 + (k & 1)];
                        if (!v) continue;
                        n++;
                        r += (rgb[v] >> 16) & 255; g += (rgb[v] >> 8) & 255; bl += rgb[v] & 255;
                    }
                    pic[y * 16 + x] = n < 2 ? NO_DOT : (u32)((r / n) << 16 | (g / n) << 8 | (bl / n));
                }
        }
    }
    free(b);
    fclose(f);
    return pic;
}

static IconCache *icon_get(int i)
{
    if (!icache) {
        icache = malloc(IC_N * sizeof(IconCache));
        if (!icache) return NULL;
        icache_clear();
    }
    for (int k = 0; k < IC_N; k++)
        if (icache[k].idx == i && icache[k].tab == arc_tab) return &icache[k];
    IconCache *c = &icache[ic_next];
    ic_next = (ic_next + 1) % IC_N;
    c->tab = arc_tab;
    c->idx = i;
    c->has = 0;
    c->title[0] = 0;
    c->code[0] = 0;
    Game *g = &arc_list()[i];
    FILE *f = fopen(g->path, "rb");
    if (!f) return c;
    static u8 h[0xB0];
    if (fread(h, 1, sizeof(h), f) == sizeof(h)) {
        if (arc_tab == ARC_TAB_GBA) {
            memcpy(c->code, h + 0xAC, 4);
        } else {
            memcpy(c->code, h + 0x0C, 4);
            u32 bo = rd32(h, 0x68);
            static u8 b[0x440];
            if (bo && fseek(f, (long)bo, SEEK_SET) == 0 && fread(b, 1, sizeof(b), f) == sizeof(b)) {
                banner_unpack(b, c->px, c->rgb);
                c->has = 1;
                int o = 0;
                for (int k = 0; k < 128 && o < 38; k++) {
                    u16 ch = b[0x340 + k * 2] | (b[0x341 + k * 2] << 8);
                    if (!ch || ch == '\n') break;
                    if (ch >= 'a' && ch <= 'z') ch -= 32;
                    c->title[o++] = (ch >= 32 && ch < 127) ? (char)ch : '?';
                }
                c->title[o] = 0;
            }
        }
        for (int k = 0; k < 4; k++) if (c->code[k] < 32 || c->code[k] > 126) c->code[k] = 0;
        c->code[4] = 0;
    }
    fclose(f);
    return c;
}

u8 icon_colour(u32 rgb, int x, int y)
{
    if (!colour_ui()) return photo_px(rgb, x, y);
    int r = (int)((rgb >> 16) & 255), g = (int)((rgb >> 8) & 255), b = (int)(rgb & 255);
    return (u8)(CUBE0 + ((r * 5 + 127) / 255) * 36 + ((g * 5 + 127) / 255) * 6 + (b * 5 + 127) / 255);
}

// The icon at 2x (64 x 64).
static void draw_game_icon(const IconCache *c, int x, int y, u8 bg)
{
    u8 map[16];
    if (colour_ui()) for (int k = 0; k < 16; k++) map[k] = icon_colour(c->rgb[k], 0, 0);
    for (int iy = 0; iy < 32; iy++)
        for (int ix = 0; ix < 32; ix++) {
            u8 v = c->px[iy * 32 + ix];
            if (!v) { rect(x + ix * 2, y + iy * 2, 2, 2, bg); continue; }
            if (colour_ui()) rect(x + ix * 2, y + iy * 2, 2, 2, map[v]);
            else
                for (int k = 0; k < 4; k++)
                    px(x + ix * 2 + (k & 1), y + iy * 2 + (k >> 1),
                       icon_colour(c->rgb[v], ix * 2 + (k & 1), iy * 2 + (k >> 1)));
        }
}

// No icon: a big drawn cartridge (GBA) or card/window (others) with initials.
static void draw_plain_tile(const Game *g, u8 kind, int x, int y)
{
    static const u8 fills[5] = { GOLD, CORAL, MINT, HI, SILVER };
    u32 hsh = 5381;
    for (const char *s = g->name; *s; s++) hsh = hsh * 33 + (u8)*s;
    u8 fill = colour_ui() ? fills[hsh % 5] : WHITE;
    if (kind == ARC_KIND_GBA) {
        rect(x + 4, y + 14, 56, 40, BLACK);
        rect(x + 6, y + 16, 52, 36, fill);
        rect(x + 10, y + 10, 44, 6, BLACK);
        rect(x + 12, y + 20, 40, 18, WHITE);
        frame_rect(x + 12, y + 20, 40, 18, BLACK);
    } else {
        rect(x + 10, y + 6, 44, 52, BLACK);
        rect(x + 12, y + 8, 40, 48, fill);
        rect(x + 44, y + 6, 10, 4, WHITE);
        rect(x + 16, y + 20, 32, 18, WHITE);
        frame_rect(x + 16, y + 20, 32, 18, BLACK);
    }
    char ini[3] = { 0, 0, 0 };
    int n = 0;
    for (const char *s = g->name; *s && n < 2; s++)
        if (isalnum((unsigned char)*s) && (s == g->name || s[-1] == ' ' || s[-1] == '_' || s[-1] == '-'))
            ini[n++] = (char)toupper((unsigned char)*s);
    if (n == 0) ini[0] = '?';
    text_s(x + 32 - text_w_s(ini, 2) / 2, kind == ARC_KIND_GBA ? y + 23 : y + 23, ini, BLACK, 2);
}

#define AT_SIZE 64
#define AT_STEP 76
#define AT_Y(wn) ((wn)->y + TITLE_H + 20)
static int at_visible(const Window *wn) { return (wn->w - 12) / AT_STEP; }
static int at_x0(const Window *wn)
{
    int v = at_visible(wn);
    return wn->x + (wn->w - (v * AT_STEP - (AT_STEP - AT_SIZE))) / 2;
}

void at_keep_visible(const Window *wn)
{
    int v = at_visible(wn), n = arc_count();
    if (arc_sel < 0 && n > 0) arc_sel = 0;
    if (arc_sel >= n) arc_sel = n - 1;
    if (arc_sel < arc_scroll) arc_scroll = arc_sel;
    if (arc_sel >= arc_scroll + v) arc_scroll = arc_sel - v + 1;
    if (arc_scroll > n - v) arc_scroll = n - v;
    if (arc_scroll < 0) arc_scroll = 0;
}

static void arc_set_view(Window *wn, int v)
{
    arc_view = v;
    if (v) { wn->x = 0; wn->y = MENU_H; wn->w = W; wn->h = H - MENU_H; at_keep_visible(wn); }
    else { wn->x = 34; wn->y = 30; wn->w = 190; wn->h = 140; arc_clamp_scroll(wn); }
    settings_save();
}

#define AT_BTN_Y(wn) ((wn)->y + (wn)->h - NB_Y_FROM_BOTTOM)
static const struct { int dx, w; const char *label; } at_btns[5] = {
    { 6, 30, "PLAY" }, { 40, 26, "INFO" }, { 70, 40, "REFRESH" }, { 114, 30, "LIST" },
};

static void draw_arcade_tiles(const Window *wn, int ngot)
{
    int x = wn->x, w = wn->w;
    at_keep_visible(wn);
    int ty = AT_Y(wn), x0 = at_x0(wn), v = at_visible(wn);
    Game *list = arc_list();
    // edge hints: more games either side
    if (arc_scroll > 0) text(x + 3, ty + AT_SIZE / 2 - 3, "<", BLACK);
    if (arc_scroll + v < ngot) text(x + w - 7, ty + AT_SIZE / 2 - 3, ">", BLACK);
    for (int i = 0; i < v && arc_scroll + i < ngot; i++) {
        int idx = arc_scroll + i, tx = x0 + i * AT_STEP;
        int sel = idx == arc_sel;
        if (sel) {                             // a thick outline, like a console's cursor
            u8 c = colour_ui() ? HI : BLACK;
            rect(tx - 5, ty - 5, AT_SIZE + 10, AT_SIZE + 10, c);
            rect(tx - 2, ty - 2, AT_SIZE + 4, AT_SIZE + 4, WHITE);
        }
        rect(tx - 1, ty - 1, AT_SIZE + 2, AT_SIZE + 2, BLACK);
        rect(tx, ty, AT_SIZE, AT_SIZE, WHITE);
        IconCache *c = icon_get(idx);
        u8 k = arc_kind(idx);
        if (c && c->has) draw_game_icon(c, tx, ty, WHITE);
        else draw_plain_tile(&list[idx], k, tx, ty);
    }
    // the chosen game's name, big, then what it is
    if (arc_sel >= 0 && arc_sel < ngot) {
        IconCache *c = icon_get(arc_sel);
        char nm[48];
        const char *src = (c && c->title[0]) ? c->title : list[arc_sel].name;
        clip_copy(nm, sizeof(nm), src, (w - 12) / 8);
        for (char *p = nm; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
        int ny = ty + AT_SIZE + 12;
        text_s(x + (w - text_w_s(nm, 2)) / 2, ny, nm, BLACK, 2);
        u8 k = arc_kind(arc_sel);
        char sub[64];
        snprintf(sub, sizeof(sub), "%s%s%s   %d OF %d",
                 k == ARC_KIND_GBA ? "GBA GAME" : k == ARC_KIND_GAME ? "DS GAME" :
                 k == ARC_KIND_DSIWARE ? "DSIWARE" : "HOMEBREW",
                 c && c->code[0] ? "  " : "", c ? c->code : "", arc_sel + 1, ngot);
        text(x + (w - text_w(sub)) / 2, ny + 20, sub, BLACK);
    }
    int by = AT_BTN_Y(wn);
    rect(x, by - 3, w, 1, BLACK);
    for (int b = 0; b < 4; b++) {
        if (b == 1 && arc_tab != ARC_TAB_NDS) continue;
        draw_button(x + at_btns[b].dx, by, at_btns[b].w, at_btns[b].label);
    }
    text(x + w - 6 - text_w("Y/B: MOVE  TAP TWICE: PLAY"), by + 2, "Y/B: MOVE  TAP TWICE: PLAY", BLACK);
}

static void click_arcade_tiles(Window *wn, int cx, int cy)
{
    int by = AT_BTN_Y(wn);
    for (int b = 0; b < 4; b++)
        if (in_rect(cx, cy, wn->x + at_btns[b].dx, by, at_btns[b].w, NB_H)) {
            if (b == 0) { if (arc_sel >= 0) arcade_play(arc_sel); else set_arc_msg("PICK ONE FIRST"); }
            else if (b == 1 && arc_tab == ARC_TAB_NDS) {
                if (arc_sel >= 0 && arc_sel < arc_count()) { info_load(arc_sel); arc_info = 1; }
            } else if (b == 2) { arcade_scan(); icache_clear(); set_arc_msg("REFRESHED"); }
            else if (b == 3) arc_set_view(wn, 0);
            return;
        }
    int ty = AT_Y(wn), x0 = at_x0(wn), v = at_visible(wn);
    if (cy >= ty - 5 && cy < ty + AT_SIZE + 5) {
        if (cx < x0 - 4 && arc_scroll > 0) { arc_sel = arc_scroll - 1; sound_tick(); return; }
        if (cx >= x0 + v * AT_STEP - 8 && arc_scroll + v < arc_count()) { arc_sel = arc_scroll + v; sound_tick(); return; }
        for (int i = 0; i < v; i++) {
            int idx = arc_scroll + i;
            if (idx >= arc_count()) break;
            if (in_rect(cx, cy, x0 + i * AT_STEP - 4, ty - 4, AT_SIZE + 8, AT_SIZE + 8)) {
                int twice = idx == arc_sel && idx == arc_last_row && frame - arc_last_frame < 25;
                gdrag_start(&arc_list()[idx], idx, twice, cx, cy);
                arc_sel = idx;
                arc_last_row = idx;
                arc_last_frame = frame;
                sound_tick();
                return;
            }
        }
    }
}

void draw_arcade_body(const Window *wn)
{
    int x = wn->x, y = wn->y, w = wn->w;
    if (!sd_ok) {
        text(x + 8, y + TITLE_H + 8, "NO SD CARD", BLACK);
        return;
    }
    if (arc_info && info_idx >= 0 && info_idx < arc_count()) {
        draw_arcade_info(wn);
        return;
    }
    arc_info = 0;
    if (!arc_scanned) arcade_scan();

    // tabs: DS AND DSI / GBA, then the count or the latest message
    for (int t = 0; t < 2; t++) {
        int tx = x + ARC_TAB_X(t), on = (t == arc_tab);
        rect(tx, y + TITLE_H + 1, ARC_TAB_W, 9, on ? HI : WHITE);
        frame_rect(tx, y + TITLE_H + 1, ARC_TAB_W, 9, BLACK);
        const char *lb = t ? "GBA" : "DS + DSI";
        text(tx + (ARC_TAB_W - text_w(lb)) / 2, y + TITLE_H + 3, lb, on ? WHITE : BLACK);
    }
    char line[48];
    int msg_x = x + ARC_TAB_X(2) + 2;
    int ngot = arc_count();
    if (frame < arc_msg_until)
        clip_copy(line, sizeof(line), arc_msg, (x + w - 4 - msg_x) / 4);
    else
        snprintf(line, sizeof(line), "%d %s", ngot, ngot == 1 ? "FILE" : "FILES");
    text(x + w - 4 - text_w(line) < msg_x ? msg_x : x + w - 4 - text_w(line), y + TITLE_H + 3, line, BLACK);
    rect(x, y + TITLE_H + 10, w, 1, BLACK);
    if (arc_view && ngot > 0) { draw_arcade_tiles(wn, ngot); return; }

    int ly = arc_list_y(wn);
    int rows = arc_rows(wn);
    int name_chars = (w - 16 - 15 - 18) / 4;
    Game *list = arc_list();
    for (int i = 0; i < rows; i++) {
        int idx = arc_scroll + i;
        if (idx >= ngot) break;
        int ry = ly + i * ROW_H;
        int sel = (idx == arc_sel);
        u8 fg = sel ? WHITE : BLACK, bg = sel ? HI : WHITE;
        rect(x + 2, ry, w - 16, ROW_H, bg);
        u8 k = arc_kind(idx);
        draw_small_cart_icon(x + 5, ry + 1, k == ARC_KIND_GBA ? 2 : k == ARC_KIND_GAME, fg, bg);
        char buf[48];
        clip_copy(buf, sizeof(buf), list[idx].name, name_chars);
        text(x + 15, ry + 1, buf, fg);
        const char *tag = (k == ARC_KIND_GBA) ? "GBA" : (k == ARC_KIND_GAME) ? "GAME" :
                          (k == ARC_KIND_DSIWARE) ? "DSIW" : "APP";
        text(x + w - 16 - text_w(tag), ry + 1, tag, fg);
    }
    if (ngot == 0 && arc_tab == ARC_TAB_GBA) {
        text(x + 8, ly + 2, "NO .GBA FILES FOUND", BLACK);
        text(x + 8, ly + 10, "PUT THEM IN ROMS/GBA", BLACK);
        text(x + 8, ly + 18, "THEN PRESS REFRESH", BLACK);
    } else if (ngot == 0) {
        text(x + 8, ly + 2, "NO .NDS FILES FOUND", BLACK);
        text(x + 8, ly + 10, "LOOKED IN ROMS/DSI, ROMS/NDS,", BLACK);
        text(x + 8, ly + 18, "NDS, GAMES AND THE TOP", BLACK);
    }
    draw_arrow_box(x + w - 12, ly, 1);
    draw_arrow_box(x + w - 12, ly + rows * ROW_H - 10, 0);

    int by = wn->y + wn->h - NB_Y_FROM_BOTTOM;
    rect(x, by - 3, w, 1, BLACK);
    draw_button(x + 6, by, AB_PLAY_W, "PLAY");
    draw_button(x + 6 + AB_PLAY_W + 4, by, 40, "REFRESH");
    if (arc_tab == ARC_TAB_NDS) draw_button(x + 6 + AB_PLAY_W + 48, by, 26, "INFO");
    draw_button(x + 6 + AB_PLAY_W + 78, by, 30, "TILES");
}

void click_arcade(Window *wn, int cx, int cy)
{
    if (!sd_ok) return;
    if (arc_info) { click_arcade_info(wn, cx, cy); return; }
    int ly = arc_list_y(wn);
    int rows = arc_rows(wn);
    int by = wn->y + wn->h - NB_Y_FROM_BOTTOM;

    for (int t = 0; t < 2; t++)
        if (in_rect(cx, cy, wn->x + ARC_TAB_X(t), wn->y + TITLE_H + 1, ARC_TAB_W, 9)) {
            if (arc_tab != t) {
                arc_tab = t;
                arc_scroll = 0;
                arc_sel = -1;
                arc_last_row = -1;
                arc_msg_until = 0;
                sound_tick();
            }
            return;
        }
    if (arc_view && arc_count() > 0) { click_arcade_tiles(wn, cx, cy); return; }
    if (in_rect(cx, cy, wn->x + 6 + AB_PLAY_W + 78, by, 30, NB_H)) { arc_set_view(wn, 1); sound_tick(); return; }
    if (in_rect(cx, cy, wn->x + 6, by, AB_PLAY_W, NB_H)) {
        if (arc_sel >= 0) arcade_play(arc_sel);
        else set_arc_msg("PICK ONE FIRST");
    } else if (in_rect(cx, cy, wn->x + 6 + AB_PLAY_W + 4, by, 40, NB_H)) {
        arcade_scan();
        set_arc_msg("REFRESHED");
    } else if (arc_tab == ARC_TAB_NDS && in_rect(cx, cy, wn->x + 6 + AB_PLAY_W + 48, by, 26, NB_H)) {
        if (arc_sel >= 0 && arc_sel < arc_count()) { info_load(arc_sel); arc_info = 1; }
        else set_arc_msg("PICK ONE FIRST");
    } else if (in_rect(cx, cy, wn->x + wn->w - 12, ly, 10, 10)) {
        arc_scroll--;
        arc_clamp_scroll(wn);
    } else if (in_rect(cx, cy, wn->x + wn->w - 12, ly + rows * ROW_H - 10, 10, 10)) {
        arc_scroll++;
        arc_clamp_scroll(wn);
    } else if (in_rect(cx, cy, wn->x + 2, ly, wn->w - 16, rows * ROW_H)) {
        int idx = arc_scroll + (cy - ly) / ROW_H;
        if (idx >= arc_count()) return;
        int twice = idx == arc_last_row && frame - arc_last_frame < 25;
        gdrag_start(&arc_list()[idx], idx, twice, cx, cy);
        arc_sel = idx;
        arc_last_row = idx;
        arc_last_frame = frame;
    }
}

// ---- the app
static void menu_refresh(void) { arcade_scan(); set_arc_msg("REFRESHED"); }
static void arcade_opened(Window *wn)
{
    if (!arc_view) return;
    wn->x = 0;                          // the big tiles fill the screen
    wn->y = MENU_H;
    wn->w = W;
    wn->h = H - MENU_H;
}
static int arcade_scroll(Window *wn, int dir)
{
    if (arc_view && !arc_info) { arc_sel += dir; at_keep_visible(wn); }
    else { arc_scroll += dir; arc_clamp_scroll(wn); }
    return 1;
}

const App app_arcade = {
    .title = "ARCADE", .icon = icon_arcade, .w = 190, .h = 140, .space = 3,
    .file = { { "REFRESH GAMES", menu_refresh }, { "CLOSE WINDOW", close_front } },
    .opened = arcade_opened, .draw = draw_arcade_body, .click = click_arcade, .scroll = arcade_scroll,
};
