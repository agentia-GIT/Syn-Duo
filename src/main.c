/* =====================================================================
   SyncDuo - Synchronisation bidirectionnelle manuelle de deux sources
   Programme natif Windows (Win32 / C), aucune dependance a installer.
   ===================================================================== */
#define UNICODE
#define _UNICODE
#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <uxtheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wincrypt.h>
#include <urlmon.h>

#define APP_VERSION L"1.3.0"
#define APP_TITLE L"SyncDuo " APP_VERSION L" - Synchronisation bidirectionnelle"
#define WM_APP_REFRESH (WM_APP + 1)
#define WM_APP_RENAME  (WM_APP + 2)
#define WM_APP_UPDCHK  (WM_APP + 3)

/* ---------- identifiants ---------- */
enum {
    ID_EDIT_A = 101, ID_EDIT_B, ID_BTN_A, ID_BTN_B, ID_TREE_A, ID_TREE_B,
    ID_LIST_A, ID_LIST_B, ID_ALL_A, ID_ALL_B, ID_TITLE_A, ID_TITLE_B,
    ID_HDR_A, ID_HDR_B, ID_ANALYZE, ID_STATUS, ID_SUMMARY, ID_EXPORT,
    ID_SYNC, ID_PROGRESS, ID_NONE_A, ID_NONE_B, ID_RENAME, ID_UPDATE
};
enum { CMD_ACT_BASE = 1000, CMD_CHECK = 1100, CMD_UNCHECK = 1101, CMD_RENAME = 1102 };

enum { ACT_AB = 0, ACT_BA = 1, ACT_IGN = 2 };
enum { ST_ABSENT_B, ST_ABSENT_A, ST_NEWER, ST_OLDER, ST_SAME };
enum { TONE_NONE, TONE_NEWER, TONE_OLDER };
enum { BUSY_NONE = 0, BUSY_ANALYZE = 1, BUSY_SYNC = 2 };

/* ---------- donnees ---------- */
typedef struct { wchar_t *rel; FILETIME ct, wt; ULONGLONG size; } Entry;
typedef struct { Entry *v; size_t n, cap; } EntryVec;

typedef struct Row {
    int side;
    Entry *e;
    int state, tone, action, icon;
    unsigned opts;
    BOOL checked;
    ULONGLONG lenA, lenB;
    struct Row *twin;
} Row;
typedef struct { Row **v; size_t n, cap; } RowVec;

typedef struct { const wchar_t *rel; int dir; ULONGLONG size; } Op;
typedef struct { Op *v; size_t n, cap; } OpVec;
typedef struct { int count, conflicts; ULONGLONG size; } OpSum;
typedef struct { int missB, missA, diff, same; } Stats;

typedef struct { wchar_t *path; BOOL loaded; } NodeData;

typedef struct {
    HINSTANCE hInst;
    HWND hwnd;
    int dpi;
    HFONT fNormal, fBold, fTitle, fGear;
    HWND edit[2], btn[2], tree[2], list[2], all[2], none[2], title[2], hdr[2];
    HWND btnAnalyze, btnRename, btnUpdate, lblStatus, lblSummary, btnExport, btnSync, progress;
    RECT panel[2], stripe[2], hdrRect[2];
    HBRUSH brBg[2], brFace;
    HIMAGELIST sysImg;
    int iconFolder, iconFolderOpen;
    RowVec rows[2];
    EntryVec ent[2];
    wchar_t *root[2];
    wchar_t *treeRoot[2];
    int busy;
    BOOL cancel, closeReq, lvBusy, analyzed, noConfirm, summaryRed;
    int sortCol[2];
    BOOL sortAsc[2];
    int argc;
    wchar_t **argv;
} App;
static App g;

static const COLORREF BG[2]     = { RGB(0xE6, 0xF1, 0xFB), RGB(0xE1, 0xF5, 0xEE) };
static const COLORREF BG2[2]    = { RGB(0xF3, 0xF8, 0xFD), RGB(0xF1, 0xFA, 0xF6) };
static const COLORREF STROKE[2] = { RGB(0x18, 0x5F, 0xA5), RGB(0x0F, 0x6E, 0x56) };
static const COLORREF TEXTC[2]  = { RGB(0x0C, 0x44, 0x7C), RGB(0x08, 0x50, 0x41) };

#define S(x) MulDiv((x), g.dpi, 96)

static const wchar_t *STATE_TXT[] = {
    L"Absent B", L"Absent A",
    L"Différent - Plus récent", L"Différent - Plus ancien",
    L"Différent - même date (choisir le sens)"
};
static const wchar_t *ACT_TXT[] = { L"A \u2192 B", L"B \u2192 A", L"Ignorer" };

/* ---------- utilitaires ---------- */
static void *xmalloc(size_t n) { void *p = malloc(n ? n : 1); if (!p) ExitProcess(3); return p; }
static void *xrealloc(void *q, size_t n) { void *p = realloc(q, n ? n : 1); if (!p) ExitProcess(3); return p; }
static wchar_t *wdup(const wchar_t *s) { size_t n = wcslen(s) + 1; wchar_t *p = xmalloc(n * sizeof(wchar_t)); memcpy(p, s, n * sizeof(wchar_t)); return p; }

static wchar_t *JoinPath(const wchar_t *a, const wchar_t *b) {
    size_t la = wcslen(a), lb = wcslen(b);
    wchar_t *p = xmalloc((la + lb + 2) * sizeof(wchar_t));
    wcscpy(p, a);
    if (la > 0 && a[la - 1] != L'\\' && lb > 0) wcscat(p, L"\\");
    wcscat(p, b);
    return p;
}

/* chemin au format \\?\ pour depasser 260 caracteres */
static wchar_t *LongPath(const wchar_t *p) {
    size_t len = wcslen(p);
    wchar_t *o = xmalloc((len + 16) * sizeof(wchar_t));
    if (wcsncmp(p, L"\\\\?\\", 4) == 0) wcscpy(o, p);
    else if (p[0] == L'\\' && p[1] == L'\\') { wcscpy(o, L"\\\\?\\UNC\\"); wcscat(o, p + 2); }
    else { wcscpy(o, L"\\\\?\\"); wcscat(o, p); }
    return o;
}

static wchar_t *NormalizePath(const wchar_t *in) {
    DWORD n = GetFullPathNameW(in, 0, NULL, NULL);
    if (!n) return wdup(in);
    wchar_t *buf = xmalloc((n + 2) * sizeof(wchar_t));
    GetFullPathNameW(in, n + 1, buf, NULL);
    size_t len = wcslen(buf);
    while (len > 3 && buf[len - 1] == L'\\') buf[--len] = 0;
    return buf;
}

static BOOL IsDirectory(const wchar_t *p) {
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static void Pump(void) {
    MSG m;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); g.cancel = TRUE; break; }
        if (!IsDialogMessageW(g.hwnd, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
}

static void SetStatus(const wchar_t *t) { SetWindowTextW(g.lblStatus, t); }

/* ---------- reglages : %APPDATA%\SyncDuo\SyncDuo.ini (UTF-16, accents conserves) ---------- */
static wchar_t g_dataDir[MAX_PATH], g_ini[MAX_PATH];

static const wchar_t *DataDir(void) {
    if (!g_dataDir[0]) {
        wchar_t base[MAX_PATH];
        if (FAILED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, base))) wcscpy(base, L".");
        _snwprintf(g_dataDir, MAX_PATH, L"%s\\SyncDuo", base);
        g_dataDir[MAX_PATH - 1] = 0;
        CreateDirectoryW(g_dataDir, NULL);
    }
    return g_dataDir;
}

static const wchar_t *IniPath(void) {
    if (!g_ini[0]) {
        _snwprintf(g_ini, MAX_PATH, L"%s\\SyncDuo.ini", DataDir());
        g_ini[MAX_PATH - 1] = 0;
        if (GetFileAttributesW(g_ini) == INVALID_FILE_ATTRIBUTES) {   /* BOM UTF-16 : l'API INI gere alors Unicode */
            HANDLE h = CreateFileW(g_ini, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            if (h != INVALID_HANDLE_VALUE) { const unsigned char bom[2] = { 0xFF, 0xFE }; DWORD w; WriteFile(h, bom, 2, &w, NULL); CloseHandle(h); }
        }
    }
    return g_ini;
}

static void IniSet(const wchar_t *k, const wchar_t *v) { WritePrivateProfileStringW(L"SyncDuo", k, v, IniPath()); }
static void IniGet(const wchar_t *k, wchar_t *out, DWORD n) { GetPrivateProfileStringW(L"SyncDuo", k, L"", out, n, IniPath()); }
static int  IniInt(const wchar_t *k, int def) { return (int)GetPrivateProfileIntW(L"SyncDuo", k, def, IniPath()); }
static void IniSetInt(const wchar_t *k, int v) { wchar_t b[16]; _snwprintf(b, 16, L"%d", v); b[15] = 0; IniSet(k, b); }

static void FormatSize(ULONGLONG b, wchar_t *out, size_t n) {
    if (b >= (1ULL << 30)) _snwprintf(out, n, L"%.1f Go", (double)b / 1073741824.0);
    else if (b >= (1ULL << 20)) _snwprintf(out, n, L"%.1f Mo", (double)b / 1048576.0);
    else if (b >= 1024) _snwprintf(out, n, L"%.0f Ko", (double)b / 1024.0);
    else _snwprintf(out, n, L"%llu o", b);
    out[n - 1] = 0;
    for (wchar_t *p = out; *p; p++) if (*p == L'.') *p = L',';
}

static void FormatDate(const FILETIME *ft, wchar_t *out, size_t n) {
    FILETIME lf; SYSTEMTIME st;
    if (!FileTimeToLocalFileTime(ft, &lf) || !FileTimeToSystemTime(&lf, &st)) { out[0] = 0; return; }
    _snwprintf(out, n, L"%02d/%02d/%04d %02d:%02d", st.wDay, st.wMonth, st.wYear, st.wHour, st.wMinute);
    out[n - 1] = 0;
}

static LONGLONG FtToLL(const FILETIME *f) { return ((LONGLONG)f->dwHighDateTime << 32) | f->dwLowDateTime; }

/* position de l'extension dans le nom de fichier (NULL si aucune) */
static const wchar_t *ExtOf(const wchar_t *rel) {
    const wchar_t *name = wcsrchr(rel, L'\\');
    name = name ? name + 1 : rel;
    const wchar_t *dot = wcsrchr(name, L'.');
    if (!dot || dot == name) return NULL;
    return dot;
}

/* ---------- icones systeme ---------- */
typedef struct { wchar_t ext[16]; int idx; } IconCache;
static IconCache g_icons[512];
static int g_iconsN = 0;

static int IconForRel(const wchar_t *rel) {
    const wchar_t *ext = ExtOf(rel);
    wchar_t fake[64];
    if (ext && wcslen(ext) < 15) {
        for (int i = 0; i < g_iconsN; i++) if (_wcsicmp(g_icons[i].ext, ext) == 0) return g_icons[i].idx;
    }
    _snwprintf(fake, 64, L"fichier%s", (ext && wcslen(ext) < 40) ? ext : L"");
    fake[63] = 0;
    SHFILEINFOW sfi; ZeroMemory(&sfi, sizeof sfi);
    SHGetFileInfoW(fake, FILE_ATTRIBUTE_NORMAL, &sfi, sizeof sfi, SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
    if (ext && wcslen(ext) < 15 && g_iconsN < 512) {
        wcscpy(g_icons[g_iconsN].ext, ext);
        g_icons[g_iconsN].idx = sfi.iIcon;
        g_iconsN++;
    }
    return sfi.iIcon;
}

/* ---------- vecteurs ---------- */
static void EntryPush(EntryVec *v, const WIN32_FIND_DATAW *fd, const wchar_t *rel) {
    if (v->n == v->cap) { v->cap = v->cap ? v->cap * 2 : 1024; v->v = xrealloc(v->v, v->cap * sizeof(Entry)); }
    Entry *e = &v->v[v->n++];
    e->rel = wdup(rel);
    e->ct = fd->ftCreationTime;
    e->wt = fd->ftLastWriteTime;
    e->size = ((ULONGLONG)fd->nFileSizeHigh << 32) | fd->nFileSizeLow;
}

static void RowPush(RowVec *v, Row *r) {
    if (v->n == v->cap) { v->cap = v->cap ? v->cap * 2 : 256; v->v = xrealloc(v->v, v->cap * sizeof(Row *)); }
    v->v[v->n++] = r;
}

static void FreeAnalysis(void) {
    for (int s = 0; s < 2; s++) {
        for (size_t i = 0; i < g.rows[s].n; i++) free(g.rows[s].v[i]);
        free(g.rows[s].v); g.rows[s].v = NULL; g.rows[s].n = g.rows[s].cap = 0;
        for (size_t i = 0; i < g.ent[s].n; i++) free(g.ent[s].v[i].rel);
        free(g.ent[s].v); g.ent[s].v = NULL; g.ent[s].n = g.ent[s].cap = 0;
        free(g.root[s]); g.root[s] = NULL;
    }
    g.analyzed = FALSE;
}

/* ---------- analyse ---------- */
typedef struct { int count; BOOL cancel; } ScanCtx;

static void ScanDir(const wchar_t *dir, const wchar_t *rel, EntryVec *ev, ScanCtx *sc, wchar_t label) {
    wchar_t *ld = LongPath(dir);
    size_t ll = wcslen(ld);
    wchar_t *pat = xmalloc((ll + 4) * sizeof(wchar_t));
    wcscpy(pat, ld);
    if (ll > 0 && pat[ll - 1] != L'\\') wcscat(pat, L"\\");
    wcscat(pat, L"*");
    free(ld);

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(pat, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    free(pat);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (sc->cancel || g.cancel) break;
        const wchar_t *nm = fd.cFileName;
        if (nm[0] == L'.' && (nm[1] == 0 || (nm[1] == L'.' && nm[2] == 0))) continue;
        wchar_t *childRel = rel[0] ? JoinPath(rel, nm) : wdup(nm);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { free(childRel); continue; }
            if (rel[0] == 0 && (_wcsicmp(nm, L"$RECYCLE.BIN") == 0 || _wcsicmp(nm, L"System Volume Information") == 0)) { free(childRel); continue; }
            wchar_t *childDir = JoinPath(dir, nm);
            ScanDir(childDir, childRel, ev, sc, label);
            free(childDir);
        } else {
            EntryPush(ev, &fd, childRel);
            sc->count++;
            if ((sc->count % 250) == 0) {
                wchar_t msg[96];
                _snwprintf(msg, 96, L"Analyse de la Source %c : %d fichiers...", label, sc->count);
                msg[95] = 0;
                SetStatus(msg);
                Pump();
                if (g.cancel) sc->cancel = TRUE;
            }
        }
        free(childRel);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static int __cdecl CmpEntry(const void *a, const void *b) {
    return _wcsicmp(((const Entry *)a)->rel, ((const Entry *)b)->rel);
}

static Row *NewRow(int side, Entry *e, int state, int tone, unsigned opts, int action, BOOL checked, ULONGLONG lenA, ULONGLONG lenB) {
    Row *r = xmalloc(sizeof(Row));
    ZeroMemory(r, sizeof(Row));
    r->side = side; r->e = e; r->state = state; r->tone = tone; r->opts = opts;
    r->action = action; r->checked = checked; r->lenA = lenA; r->lenB = lenB;
    r->icon = IconForRel(e->rel);
    RowPush(&g.rows[side], r);
    return r;
}

#define OPT_AB 1u
#define OPT_BA 2u
#define OPT_IGN 4u

static void CompareSources(Stats *st) {
    EntryVec *A = &g.ent[0], *B = &g.ent[1];
    if (A->n > 1) qsort(A->v, A->n, sizeof(Entry), CmpEntry);
    if (B->n > 1) qsort(B->v, B->n, sizeof(Entry), CmpEntry);
    size_t i = 0, j = 0;
    const LONGLONG TOL = 20000000LL; /* 2 secondes */
    while (i < A->n || j < B->n) {
        int c;
        if (i >= A->n) c = 1; else if (j >= B->n) c = -1; else c = _wcsicmp(A->v[i].rel, B->v[j].rel);
        if (c < 0) {
            st->missB++;
            NewRow(0, &A->v[i], ST_ABSENT_B, TONE_NONE, OPT_AB | OPT_IGN, ACT_AB, TRUE, A->v[i].size, 0);
            i++;
        } else if (c > 0) {
            st->missA++;
            NewRow(1, &B->v[j], ST_ABSENT_A, TONE_NONE, OPT_BA | OPT_IGN, ACT_BA, TRUE, 0, B->v[j].size);
            j++;
        } else {
            Entry *a = &A->v[i], *b = &B->v[j];
            LONGLONG d = FtToLL(&a->wt) - FtToLL(&b->wt);
            LONGLONG ad = d < 0 ? -d : d;
            if (a->size == b->size && ad <= TOL) { st->same++; }
            else {
                st->diff++;
                unsigned all = OPT_AB | OPT_BA | OPT_IGN;
                Row *ra, *rb;
                if (d > TOL) {
                    ra = NewRow(0, a, ST_NEWER, TONE_NEWER, all, ACT_AB, FALSE, a->size, b->size);
                    rb = NewRow(1, b, ST_OLDER, TONE_OLDER, all, ACT_AB, FALSE, a->size, b->size);
                } else if (d < -TOL) {
                    ra = NewRow(0, a, ST_OLDER, TONE_OLDER, all, ACT_BA, FALSE, a->size, b->size);
                    rb = NewRow(1, b, ST_NEWER, TONE_NEWER, all, ACT_BA, FALSE, a->size, b->size);
                } else {
                    ra = NewRow(0, a, ST_SAME, TONE_NONE, all, ACT_IGN, FALSE, a->size, b->size);
                    rb = NewRow(1, b, ST_SAME, TONE_NONE, all, ACT_IGN, FALSE, a->size, b->size);
                }
                ra->twin = rb; rb->twin = ra;
            }
            i++; j++;
        }
    }
}

/* ---------- operations a executer ---------- */
static BOOL RowActive(const Row *r) { return r->checked && r->action != ACT_IGN; }

static void OpAdd(OpSum *s, OpVec *ov, const Row *r) {
    int dir = r->action;
    ULONGLONG size = (dir == ACT_AB) ? r->lenA : r->lenB;
    s->count++; s->size += size;
    if (ov) {
        if (ov->n == ov->cap) { ov->cap = ov->cap ? ov->cap * 2 : 256; ov->v = xrealloc(ov->v, ov->cap * sizeof(Op)); }
        ov->v[ov->n].rel = r->e->rel; ov->v[ov->n].dir = dir; ov->v[ov->n].size = size; ov->n++;
    }
}

static void ComputeOps(OpSum *s, OpVec *ov) {
    s->count = 0; s->conflicts = 0; s->size = 0;
    if (!g.analyzed) return;
    for (size_t i = 0; i < g.rows[0].n; i++) {
        Row *r = g.rows[0].v[i];
        if (RowActive(r)) {
            OpAdd(s, ov, r);
            if (r->twin && RowActive(r->twin) && r->twin->action != r->action) s->conflicts++;
        }
    }
    for (size_t i = 0; i < g.rows[1].n; i++) {
        Row *r = g.rows[1].v[i];
        if (r->twin && RowActive(r->twin)) continue; /* deja compte cote A */
        if (RowActive(r)) OpAdd(s, ov, r);
    }
}

static void UpdateSummary(void) {
    if (g.busy == BUSY_ANALYZE) return;
    OpSum s; wchar_t sz[40], txt[256];
    ComputeOps(&s, NULL);
    FormatSize(s.size, sz, 40);
    if (s.conflicts > 0) {
        _snwprintf(txt, 256, L"%d opération(s) sélectionnée(s) - %s à copier - ATTENTION : %d conflit(s), sens opposés sur un même fichier", s.count, sz, s.conflicts);
        g.summaryRed = TRUE;
    } else {
        _snwprintf(txt, 256, L"%d opération(s) sélectionnée(s) - %s à copier", s.count, sz);
        g.summaryRed = FALSE;
    }
    txt[255] = 0;
    SetWindowTextW(g.lblSummary, txt);
}

/* ---------- liste : texte, tri, remplissage ---------- */
static void RowText(const Row *r, int col, wchar_t *out, int n) {
    out[0] = 0;
    const wchar_t *rel = r->e->rel;
    const wchar_t *ext = ExtOf(rel);
    switch (col) {
    case 0: {
        size_t len = ext ? (size_t)(ext - rel) : wcslen(rel);
        if ((int)len >= n) len = n - 1;
        wcsncpy(out, rel, len); out[len] = 0;
        break;
    }
    case 1: if (ext) { wcsncpy(out, ext, n - 1); out[n - 1] = 0; } break;
    case 2: FormatDate(&r->e->ct, out, n); break;
    case 3: FormatSize(r->e->size, out, n); break;
    case 4: wcsncpy(out, STATE_TXT[r->state], n - 1); out[n - 1] = 0; break;
    case 5: wcsncpy(out, ACT_TXT[r->action], n - 1); out[n - 1] = 0; break;
    }
}

static int CALLBACK LvCompare(LPARAM a, LPARAM b, LPARAM sort) {
    const Row *ra = (const Row *)a, *rb = (const Row *)b;
    int col = (int)(sort & 0xFF);
    BOOL asc = !(sort & 0x100);
    int c = 0;
    switch (col) {
    case 0: c = StrCmpLogicalW(ra->e->rel, rb->e->rel); break;
    case 1: { const wchar_t *ea = ExtOf(ra->e->rel), *eb = ExtOf(rb->e->rel); c = _wcsicmp(ea ? ea : L"", eb ? eb : L""); break; }
    case 2: { LONGLONG x = FtToLL(&ra->e->ct), y = FtToLL(&rb->e->ct); c = x < y ? -1 : (x > y ? 1 : 0); break; }
    case 3: c = ra->e->size < rb->e->size ? -1 : (ra->e->size > rb->e->size ? 1 : 0); break;
    case 4: c = ra->state - rb->state; break;
    case 5: c = ra->action - rb->action; break;
    }
    if (c == 0) c = StrCmpLogicalW(ra->e->rel, rb->e->rel);
    return asc ? c : -c;
}

static void SetCheckState(HWND lv, int idx, BOOL on) {
    LVITEMW it; ZeroMemory(&it, sizeof it);
    it.stateMask = LVIS_STATEIMAGEMASK;
    it.state = INDEXTOSTATEIMAGEMASK(on ? 2 : 1);
    SendMessageW(lv, LVM_SETITEMSTATE, (WPARAM)idx, (LPARAM)&it);
}

static Row *RowAt(int side, int idx) {
    LVITEMW it; ZeroMemory(&it, sizeof it);
    it.mask = LVIF_PARAM; it.iItem = idx;
    if (!SendMessageW(g.list[side], LVM_GETITEMW, 0, (LPARAM)&it)) return NULL;
    return (Row *)it.lParam;
}

static void AdjustColumns(int side) {
    HWND lv = g.list[side];
    RECT rc; GetClientRect(lv, &rc);
    int total = rc.right - GetSystemMetrics(SM_CXVSCROLL) - S(2);
    int w1 = S(64), w2 = S(108), w3 = S(66), w4 = S(172), w5 = S(70);
    int w0 = total - (w1 + w2 + w3 + w4 + w5);
    if (w0 < S(110)) w0 = S(110);
    int w[6] = { w0, w1, w2, w3, w4, w5 };
    for (int i = 0; i < 6; i++) SendMessageW(lv, LVM_SETCOLUMNWIDTH, (WPARAM)i, MAKELPARAM(w[i], 0));
}

/* l'etat reel des cases affichees fait foi : on recopie dans les lignes */
static void SyncCheckedFromLists(void) {
    for (int s = 0; s < 2; s++) {
        int n = (int)SendMessageW(g.list[s], LVM_GETITEMCOUNT, 0, 0);
        for (int i = 0; i < n; i++) {
            Row *r = RowAt(s, i);
            if (!r) continue;
            UINT st = (UINT)SendMessageW(g.list[s], LVM_GETITEMSTATE, (WPARAM)i, LVIS_STATEIMAGEMASK);
            r->checked = (((st & LVIS_STATEIMAGEMASK) >> 12) == 2);
        }
    }
}

static void FillList(int side) {
    HWND lv = g.list[side];
    g.lvBusy = TRUE;
    SendMessageW(lv, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(lv);
    for (size_t i = 0; i < g.rows[side].n; i++) {
        Row *r = g.rows[side].v[i];
        LVITEMW it; ZeroMemory(&it, sizeof it);
        it.mask = LVIF_TEXT | LVIF_PARAM | LVIF_IMAGE | LVIF_STATE;
        it.iItem = (int)i;
        it.pszText = LPSTR_TEXTCALLBACK;
        it.lParam = (LPARAM)r;
        it.iImage = r->icon;
        it.stateMask = LVIS_STATEIMAGEMASK;
        it.state = INDEXTOSTATEIMAGEMASK(r->checked ? 2 : 1);
        SendMessageW(lv, LVM_INSERTITEMW, 0, (LPARAM)&it);
        /* Windows ignore l'etat coche a l'insertion : on le fixe explicitement */
        SetCheckState(lv, (int)i, r->checked);
    }
    g.sortCol[side] = -1;
    SendMessageW(lv, WM_SETREDRAW, TRUE, 0);
    g.lvBusy = FALSE;
    AdjustColumns(side);
    InvalidateRect(lv, NULL, TRUE);

    wchar_t t[80];
    _snwprintf(t, 80, L"Différences Source %c (%d)", side ? L'B' : L'A', (int)g.rows[side].n);
    t[79] = 0;
    SetWindowTextW(g.hdr[side], t);
}

/* ---------- activation / desactivation de l'interface ---------- */
static void SetBusy(int mode) {
    g.busy = mode;
    BOOL en = (mode == BUSY_NONE);
    for (int s = 0; s < 2; s++) {
        EnableWindow(g.edit[s], en); EnableWindow(g.btn[s], en);
        EnableWindow(g.tree[s], en); EnableWindow(g.list[s], en);
        EnableWindow(g.all[s], en); EnableWindow(g.none[s], en);
    }
    EnableWindow(g.btnAnalyze, en);
    EnableWindow(g.btnRename, en);
    EnableWindow(g.btnUpdate, en);
    EnableWindow(g.btnExport, en);
    EnableWindow(g.btnSync, mode != BUSY_ANALYZE);
    SetWindowTextW(g.btnSync, mode == BUSY_SYNC ? L"Annuler" : L"Synchroniser la sélection");
    ShowWindow(g.progress, mode == BUSY_SYNC ? SW_SHOW : SW_HIDE);
}

/* ---------- arborescence type Explorateur ---------- */
static HTREEITEM TreeInsert(HWND tv, HTREEITEM parent, const wchar_t *text, const wchar_t *path, int img, int imgSel) {
    NodeData *nd = xmalloc(sizeof(NodeData));
    nd->path = wdup(path); nd->loaded = FALSE;
    TVINSERTSTRUCTW tvi; ZeroMemory(&tvi, sizeof tvi);
    tvi.hParent = parent; tvi.hInsertAfter = TVI_LAST;
    tvi.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM | TVIF_CHILDREN;
    tvi.item.pszText = (LPWSTR)text;
    tvi.item.iImage = img; tvi.item.iSelectedImage = imgSel;
    tvi.item.lParam = (LPARAM)nd;
    tvi.item.cChildren = 1;
    return (HTREEITEM)SendMessageW(tv, TVM_INSERTITEMW, 0, (LPARAM)&tvi);
}

static int __cdecl CmpNames(const void *a, const void *b) {
    return StrCmpLogicalW(*(wchar_t *const *)a, *(wchar_t *const *)b);
}

static void TreePopulate(HWND tv, HTREEITEM node, NodeData *nd) {
    nd->loaded = TRUE;
    wchar_t *ld = LongPath(nd->path);
    size_t ll = wcslen(ld);
    wchar_t *pat = xmalloc((ll + 4) * sizeof(wchar_t));
    wcscpy(pat, ld);
    if (ll > 0 && pat[ll - 1] != L'\\') wcscat(pat, L"\\");
    wcscat(pat, L"*");
    free(ld);

    wchar_t **names = NULL; size_t n = 0, cap = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(pat, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    free(pat);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;
            if (fd.cFileName[0] == L'.' && (fd.cFileName[1] == 0 || (fd.cFileName[1] == L'.' && fd.cFileName[2] == 0))) continue;
            if (n == cap) { cap = cap ? cap * 2 : 64; names = xrealloc(names, cap * sizeof(wchar_t *)); }
            names[n++] = wdup(fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (n > 1) qsort(names, n, sizeof(wchar_t *), CmpNames);
    for (size_t i = 0; i < n; i++) {
        wchar_t *p = JoinPath(nd->path, names[i]);
        TreeInsert(tv, node, names[i], p, g.iconFolder, g.iconFolderOpen);
        free(p); free(names[i]);
    }
    free(names);
    if (n == 0) {
        TVITEMW it; ZeroMemory(&it, sizeof it);
        it.mask = TVIF_CHILDREN; it.hItem = node; it.cChildren = 0;
        SendMessageW(tv, TVM_SETITEMW, 0, (LPARAM)&it);
    }
}

static void FixDrive(wchar_t *p) {
    size_t n = wcslen(p);
    if (n == 2 && p[1] == L':') { p[2] = L'\\'; p[3] = 0; }
    else while (n > 3 && p[n - 1] == L'\\') p[--n] = 0;
}

static void TreeSetRoot(int side, const wchar_t *path) {
    HWND tv = g.tree[side];
    SendMessageW(tv, WM_SETREDRAW, FALSE, 0);
    TreeView_DeleteAllItems(tv);
    SHFILEINFOW sfi; ZeroMemory(&sfi, sizeof sfi);
    SHGetFileInfoW(path, 0, &sfi, sizeof sfi, SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_DISPLAYNAME);
    int img = sfi.iIcon;
    int imgSel = img;
    SHFILEINFOW sfo; ZeroMemory(&sfo, sizeof sfo);
    if (SHGetFileInfoW(path, 0, &sfo, sizeof sfo, SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_OPENICON)) imgSel = sfo.iIcon;
    const wchar_t *label = PathFindFileNameW(path);
    if (!label || !label[0]) label = path;
    if (wcslen(path) <= 3 && sfi.szDisplayName[0]) label = sfi.szDisplayName;
    HTREEITEM root = TreeInsert(tv, TVI_ROOT, label, path, img, imgSel);
    free(g.treeRoot[side]);
    g.treeRoot[side] = wdup(path);
    SendMessageW(tv, WM_SETREDRAW, TRUE, 0);
    if (root) SendMessageW(tv, TVM_EXPAND, TVE_EXPAND, (LPARAM)root);
}

static void RefreshTreeFromEdit(int side) {
    wchar_t buf[4096];
    GetWindowTextW(g.edit[side], buf, 4096);
    wchar_t *t = buf;
    while (*t == L' ' || *t == L'"') t++;
    size_t len = wcslen(t);
    while (len > 0 && (t[len - 1] == L' ' || t[len - 1] == L'"')) t[--len] = 0;
    if (len == 0) return;
    if (len + 3 < 4096) FixDrive(t);
    if (!IsDirectory(t)) return;
    if (g.treeRoot[side] && _wcsicmp(g.treeRoot[side], t) == 0) return;
    TreeSetRoot(side, t);
}

/* ---------- selection d'un dossier (boite Explorateur Windows) ---------- */
static BOOL PickFolder(HWND owner, wchar_t *out, size_t cch) {
    BOOL ok = FALSE;
    IFileOpenDialog *pfd = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&pfd);
    if (SUCCEEDED(hr) && pfd) {
        DWORD opts = 0;
        pfd->lpVtbl->GetOptions(pfd, &opts);
        pfd->lpVtbl->SetOptions(pfd, opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        pfd->lpVtbl->SetTitle(pfd, L"Choisir un dossier ou un lecteur");
        hr = pfd->lpVtbl->Show(pfd, owner);
        if (SUCCEEDED(hr)) {
            IShellItem *psi = NULL;
            if (SUCCEEDED(pfd->lpVtbl->GetResult(pfd, &psi)) && psi) {
                PWSTR p = NULL;
                if (SUCCEEDED(psi->lpVtbl->GetDisplayName(psi, SIGDN_FILESYSPATH, &p)) && p) {
                    wcsncpy(out, p, cch - 1); out[cch - 1] = 0; ok = TRUE;
                    CoTaskMemFree(p);
                }
                psi->lpVtbl->Release(psi);
            }
        }
        pfd->lpVtbl->Release(pfd);
        return ok;
    }
    BROWSEINFOW bi; ZeroMemory(&bi, sizeof bi);
    wchar_t disp[MAX_PATH];
    bi.hwndOwner = owner; bi.pszDisplayName = disp;
    bi.lpszTitle = L"Choisir un dossier ou un lecteur";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        if (SHGetPathFromIDListW(pidl, out)) ok = TRUE;
        CoTaskMemFree(pidl);
    }
    return ok;
}

/* ---------- analyse complete ---------- */
static void DoAnalyze(void) {
    wchar_t ta[4096], tb[4096];
    GetWindowTextW(g.edit[0], ta, 4096);
    GetWindowTextW(g.edit[1], tb, 4096);
    wchar_t *pa = ta, *pb = tb;
    while (*pa == L' ' || *pa == L'"') pa++;
    while (*pb == L' ' || *pb == L'"') pb++;
    size_t la = wcslen(pa), lb = wcslen(pb);
    while (la > 0 && (pa[la - 1] == L' ' || pa[la - 1] == L'"')) pa[--la] = 0;
    while (lb > 0 && (pb[lb - 1] == L' ' || pb[lb - 1] == L'"')) pb[--lb] = 0;
    if (la && la + 3 < 4096) FixDrive(pa);
    if (lb && lb + 3 < 4096) FixDrive(pb);

    if (!la || !lb) { MessageBoxW(g.hwnd, L"Choisissez la Source A et la Source B avant de lancer l'analyse.", L"SyncDuo", MB_ICONWARNING); return; }
    if (!IsDirectory(pa)) { MessageBoxW(g.hwnd, L"La Source A est introuvable.", L"SyncDuo", MB_ICONERROR); return; }
    if (!IsDirectory(pb)) { MessageBoxW(g.hwnd, L"La Source B est introuvable.", L"SyncDuo", MB_ICONERROR); return; }

    wchar_t *na = NormalizePath(pa), *nb = NormalizePath(pb);
    {
        wchar_t *xa = JoinPath(na, L""), *xb = JoinPath(nb, L"");
        size_t lxa = wcslen(xa), lxb = wcslen(xb);
        wchar_t *sa = xmalloc((lxa + 2) * sizeof(wchar_t)), *sb = xmalloc((lxb + 2) * sizeof(wchar_t));
        wcscpy(sa, xa); if (sa[lxa - 1] != L'\\') wcscat(sa, L"\\");
        wcscpy(sb, xb); if (sb[lxb - 1] != L'\\') wcscat(sb, L"\\");
        BOOL same = (_wcsicmp(sa, sb) == 0);
        BOOL nested = !same && (_wcsnicmp(sa, sb, wcslen(sb)) == 0 || _wcsnicmp(sb, sa, wcslen(sa)) == 0);
        free(xa); free(xb); free(sa); free(sb);
        if (same) { MessageBoxW(g.hwnd, L"Les deux sources sont identiques.", L"SyncDuo", MB_ICONWARNING); free(na); free(nb); return; }
        if (nested) { MessageBoxW(g.hwnd, L"Une source ne peut pas être contenue dans l'autre.", L"SyncDuo", MB_ICONWARNING); free(na); free(nb); return; }
    }

    SetBusy(BUSY_ANALYZE);
    g.cancel = FALSE;
    SetCursor(LoadCursorW(NULL, IDC_WAIT));
    FreeAnalysis();
    for (int s = 0; s < 2; s++) { ListView_DeleteAllItems(g.list[s]); }
    g.root[0] = na; g.root[1] = nb;

    ScanCtx sc = { 0, FALSE };
    ScanDir(na, L"", &g.ent[0], &sc, L'A');
    sc.count = 0;
    if (!sc.cancel) ScanDir(nb, L"", &g.ent[1], &sc, L'B');

    if (sc.cancel || g.cancel) {
        FreeAnalysis();
        SetStatus(L"Analyse interrompue.");
        SetBusy(BUSY_NONE);
        UpdateSummary();
        return;
    }
    SetStatus(L"Comparaison en cours...");
    Stats st = { 0, 0, 0, 0 };
    CompareSources(&st);
    g.analyzed = TRUE;
    FillList(0);
    FillList(1);
    SyncCheckedFromLists();
    wchar_t msg[256];
    _snwprintf(msg, 256, L"Analyse terminée : %d manquant(s) en B - %d manquant(s) en A - %d différent(s) - %d identique(s)", st.missB, st.missA, st.diff, st.same);
    msg[255] = 0;
    SetStatus(msg);
    SetBusy(BUSY_NONE);
    UpdateSummary();
    if (g.closeReq) DestroyWindow(g.hwnd);
}

/* ---------- actions sur les lignes ---------- */
static void ApplyAction(int side, int idx, int act) {
    Row *r = RowAt(side, idx);
    if (!r) return;
    if (!(r->opts & (1u << act))) return;
    r->action = act;
    r->checked = (act != ACT_IGN);
    SetCheckState(g.list[side], idx, r->checked);
    SendMessageW(g.list[side], LVM_REDRAWITEMS, (WPARAM)idx, (LPARAM)idx);
}

static void SetAllChecked(int side, BOOL on) {
    int n = (int)SendMessageW(g.list[side], LVM_GETITEMCOUNT, 0, 0);
    g.lvBusy = TRUE;
    SendMessageW(g.list[side], WM_SETREDRAW, FALSE, 0);
    for (int i = 0; i < n; i++) {
        Row *r = RowAt(side, i);
        if (!r) continue;
        r->checked = on;
        SetCheckState(g.list[side], i, on);
    }
    SendMessageW(g.list[side], WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g.list[side], NULL, TRUE);
    g.lvBusy = FALSE;
    UpdateSummary();
}

static void ShowRowMenu(int side) {
    HWND lv = g.list[side];
    POINT pt; GetCursorPos(&pt);
    POINT cp = pt; ScreenToClient(lv, &cp);
    LVHITTESTINFO ht; ZeroMemory(&ht, sizeof ht); ht.pt = cp;
    int hit = (int)SendMessageW(lv, LVM_HITTEST, 0, (LPARAM)&ht);
    if (hit >= 0 && !(SendMessageW(lv, LVM_GETITEMSTATE, (WPARAM)hit, LVIS_SELECTED) & LVIS_SELECTED)) {
        LVITEMW clr; ZeroMemory(&clr, sizeof clr);
        clr.stateMask = LVIS_SELECTED;
        SendMessageW(lv, LVM_SETITEMSTATE, (WPARAM)-1, (LPARAM)&clr);
        LVITEMW sel; ZeroMemory(&sel, sizeof sel);
        sel.stateMask = LVIS_SELECTED | LVIS_FOCUSED; sel.state = LVIS_SELECTED | LVIS_FOCUSED;
        SendMessageW(lv, LVM_SETITEMSTATE, (WPARAM)hit, (LPARAM)&sel);
    }
    int count = (int)SendMessageW(lv, LVM_GETSELECTEDCOUNT, 0, 0);
    if (count <= 0) return;

    unsigned common = 7u; int allSame[3] = { 1, 1, 1 }; int firstAct = -1;
    int idx = -1;
    while ((idx = (int)SendMessageW(lv, LVM_GETNEXTITEM, (WPARAM)idx, LVNI_SELECTED)) >= 0) {
        Row *r = RowAt(side, idx);
        if (!r) continue;
        common &= r->opts;
        if (firstAct < 0) firstAct = r->action;
        for (int a = 0; a < 3; a++) if (r->action != a) allSame[a] = 0;
    }
    HMENU m = CreatePopupMenu();
    for (int a = 0; a < 3; a++) {
        if (common & (1u << a)) {
            wchar_t t[64]; _snwprintf(t, 64, L"Action : %s", ACT_TXT[a]); t[63] = 0;
            AppendMenuW(m, MF_STRING | (allSame[a] ? MF_CHECKED : 0), CMD_ACT_BASE + a, t);
        }
    }
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, CMD_CHECK, L"Cocher la sélection");
    AppendMenuW(m, MF_STRING, CMD_UNCHECK, L"Décocher la sélection");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, CMD_RENAME, L"Renommer la sélection...\tF2");
    int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g.hwnd, NULL);
    DestroyMenu(m);
    if (!cmd) return;
    if (cmd == CMD_RENAME) { PostMessageW(g.hwnd, WM_APP_RENAME, 1, 0); return; }

    g.lvBusy = TRUE;
    idx = -1;
    while ((idx = (int)SendMessageW(lv, LVM_GETNEXTITEM, (WPARAM)idx, LVNI_SELECTED)) >= 0) {
        if (cmd >= CMD_ACT_BASE && cmd < CMD_ACT_BASE + 3) ApplyAction(side, idx, cmd - CMD_ACT_BASE);
        else if (cmd == CMD_CHECK || cmd == CMD_UNCHECK) {
            Row *r = RowAt(side, idx);
            if (r) { r->checked = (cmd == CMD_CHECK); SetCheckState(lv, idx, r->checked); }
        }
    }
    g.lvBusy = FALSE;
    UpdateSummary();
}

static void CycleAction(int side, int idx) {
    Row *r = RowAt(side, idx);
    if (!r) return;
    int a = r->action;
    for (int k = 0; k < 3; k++) {
        a = (a + 1) % 3;
        if (r->opts & (1u << a)) break;
    }
    g.lvBusy = TRUE;
    ApplyAction(side, idx, a);
    g.lvBusy = FALSE;
    UpdateSummary();
}

/* ---------- export CSV ---------- */
static void CsvField(HANDLE h, const wchar_t *s) {
    size_t n = wcslen(s);
    wchar_t *q = xmalloc((n * 2 + 4) * sizeof(wchar_t));
    size_t k = 0;
    q[k++] = L'"';
    for (size_t i = 0; i < n; i++) { if (s[i] == L'"') q[k++] = L'"'; q[k++] = s[i]; }
    q[k++] = L'"'; q[k] = 0;
    int bl = WideCharToMultiByte(CP_UTF8, 0, q, (int)k, NULL, 0, NULL, NULL);
    char *b = xmalloc(bl + 1);
    WideCharToMultiByte(CP_UTF8, 0, q, (int)k, b, bl, NULL, NULL);
    DWORD w; WriteFile(h, b, bl, &w, NULL);
    free(b); free(q);
}

static BOOL WriteReport(const wchar_t *file) {
    wchar_t *lp = LongPath(file);
    HANDLE h = CreateFileW(lp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    free(lp);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    DWORD w;
    const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
    WriteFile(h, bom, 3, &w, NULL);
    const wchar_t *heads[] = { L"Source", L"Nom", L"Format", L"Créé le", L"Poids (octets)", L"État", L"Action", L"Coché" };
    for (int i = 0; i < 8; i++) { if (i) WriteFile(h, ";", 1, &w, NULL); CsvField(h, heads[i]); }
    WriteFile(h, "\r\n", 2, &w, NULL);
    for (int s = 0; s < 2; s++) {
        for (size_t i = 0; i < g.rows[s].n; i++) {
            const Row *r = g.rows[s].v[i];
            wchar_t t[512];
            CsvField(h, s ? L"B" : L"A"); WriteFile(h, ";", 1, &w, NULL);
            RowText(r, 0, t, 512); CsvField(h, t); WriteFile(h, ";", 1, &w, NULL);
            RowText(r, 1, t, 512); CsvField(h, t); WriteFile(h, ";", 1, &w, NULL);
            RowText(r, 2, t, 512); CsvField(h, t); WriteFile(h, ";", 1, &w, NULL);
            _snwprintf(t, 512, L"%llu", r->e->size); CsvField(h, t); WriteFile(h, ";", 1, &w, NULL);
            RowText(r, 4, t, 512); CsvField(h, t); WriteFile(h, ";", 1, &w, NULL);
            RowText(r, 5, t, 512); CsvField(h, t); WriteFile(h, ";", 1, &w, NULL);
            CsvField(h, r->checked ? L"oui" : L"non");
            WriteFile(h, "\r\n", 2, &w, NULL);
        }
    }
    CloseHandle(h);
    return TRUE;
}

static void ExportReport(void) {
    if (!g.analyzed) { MessageBoxW(g.hwnd, L"Lancez d'abord l'analyse.", L"SyncDuo", MB_ICONWARNING); return; }
    wchar_t file[MAX_PATH] = L"rapport_synchro.csv";
    OPENFILENAMEW ofn; ZeroMemory(&ofn, sizeof ofn);
    ofn.lStructSize = sizeof ofn; ofn.hwndOwner = g.hwnd;
    ofn.lpstrFilter = L"Fichier CSV (*.csv)\0*.csv\0\0";
    ofn.lpstrFile = file; ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"csv";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) return;
    if (WriteReport(file)) MessageBoxW(g.hwnd, L"Rapport enregistré.", L"SyncDuo", MB_ICONINFORMATION);
    else MessageBoxW(g.hwnd, L"Impossible d'écrire le fichier.", L"SyncDuo", MB_ICONERROR);
}

/* =====================================================================
   RENOMMAGE EN LOT
   Remplace (ou supprime) un motif dans le nom de plusieurs fichiers a la
   fois, avec apercu en direct. Exemple : retirer "-768" de
   monfichier01-768.txt, monfichier02-768.txt, ... en une seule operation.
   ===================================================================== */
enum { RID_HINT = 2000, RID_LBL_SCOPE, RID_RAD_A, RID_RAD_B, RID_RAD_AB, RID_CHK_SUB, RID_CHK_SEL,
       RID_LBL_FIND, RID_ED_FIND, RID_LBL_REPL, RID_ED_REPL, RID_CHK_CASE, RID_CHK_EXT,
       RID_COUNT, RID_LIST, RID_BTN_GO, RID_BTN_CLOSE, RID_BTN_UNDO };
enum { RS_NONE, RS_OK, RS_EXISTS, RS_DUP, RS_INVALID, RS_EMPTY, RS_DONE, RS_ERROR };
static const wchar_t *RS_TXT[] = {
    L"", L"Prêt", L"Conflit : ce nom existe déjà", L"Conflit : même nom pour plusieurs fichiers",
    L"Nom invalide", L"Nom vide", L"Renommé", L"Erreur"
};

typedef struct { int side; wchar_t *rel; wchar_t *newRel; int status; } RenItem;
typedef struct {
    HWND hwnd, owner;
    HWND edFind, edRepl, lblCount, list, btnGo, btnUndo;
    RenItem *items; size_t n, cap;
    wchar_t *root[2];
    int selCount, missing;
    BOOL done, changed, building;
} RenCtx;
static RenCtx *gr = NULL;

/* BEGIN RENAME-PURE (logique sans dependance Windows, testee a part) */

/* remplace toutes les occurrences de find par repl ; NULL si aucune */
static wchar_t *ReplaceAll(const wchar_t *s, const wchar_t *find, const wchar_t *repl, BOOL cs, int *cnt) {
    size_t lf = wcslen(find), lr = wcslen(repl), ls = wcslen(s);
    const wchar_t *p, *q;
    *cnt = 0;
    if (lf == 0) return NULL;
    p = s;
    while ((q = cs ? wcsstr(p, find) : StrStrIW(p, find)) != NULL) { (*cnt)++; p = q + lf; }
    if (*cnt == 0) return NULL;
    wchar_t *out = xmalloc((ls + (size_t)(*cnt) * lr + 1) * sizeof(wchar_t));
    wchar_t *o = out;
    p = s;
    while ((q = cs ? wcsstr(p, find) : StrStrIW(p, find)) != NULL) {
        memcpy(o, p, (size_t)(q - p) * sizeof(wchar_t)); o += q - p;
        memcpy(o, repl, lr * sizeof(wchar_t)); o += lr;
        p = q + lf;
    }
    wcscpy(o, p);
    return out;
}

/* nom de fichier valide sous Windows (hors noms reserves) */
static BOOL ValidFileName(const wchar_t *n) {
    size_t l = wcslen(n);
    if (l == 0 || l > 255) return FALSE;
    if (n[l - 1] == L'.' || n[l - 1] == L' ') return FALSE;
    for (; *n; n++) if (*n < 32 || wcschr(L"\\/:*?\"<>|", *n)) return FALSE;
    return TRUE;
}

/* calcule le nouveau chemin relatif ; NULL si le nom ne change pas.
   *empty = TRUE si le nouveau nom serait vide. */
static wchar_t *BuildNewRel(const wchar_t *rel, const wchar_t *find, const wchar_t *repl, BOOL cs, BOOL keepExt, BOOL *empty) {
    *empty = FALSE;
    const wchar_t *name = wcsrchr(rel, L'\\');
    name = name ? name + 1 : rel;
    const wchar_t *ext = keepExt ? ExtOf(rel) : NULL;
    size_t dirLen = (size_t)(name - rel);
    size_t tgtLen = ext ? (size_t)(ext - name) : wcslen(name);
    wchar_t *tgt = xmalloc((tgtLen + 1) * sizeof(wchar_t));
    memcpy(tgt, name, tgtLen * sizeof(wchar_t)); tgt[tgtLen] = 0;
    int cnt = 0;
    wchar_t *r = ReplaceAll(tgt, find, repl, cs, &cnt);
    free(tgt);
    if (!r) return NULL;
    wchar_t *a = r;
    while (*a == L' ') a++;
    size_t l = wcslen(a);
    while (l > 0 && a[l - 1] == L' ') l--;
    if (l == 0) *empty = TRUE;
    size_t tailLen = ext ? wcslen(ext) : 0;
    wchar_t *out = xmalloc((dirLen + l + tailLen + 1) * sizeof(wchar_t));
    memcpy(out, rel, dirLen * sizeof(wchar_t));
    memcpy(out + dirLen, a, l * sizeof(wchar_t));
    if (ext) memcpy(out + dirLen + l, ext, tailLen * sizeof(wchar_t));
    out[dirLen + l + tailLen] = 0;
    free(r);
    if (wcscmp(out, rel) == 0) { free(out); return NULL; }
    return out;
}
/* END RENAME-PURE */

static int __cdecl CmpRenPtr(const void *a, const void *b) {
    const RenItem *x = *(RenItem *const *)a, *y = *(RenItem *const *)b;
    if (x->side != y->side) return x->side - y->side;
    return _wcsicmp(x->newRel, y->newRel);
}

/* dossier source tel que saisi (valide et existant) ; NULL sinon */
static wchar_t *GetSourcePath(int side) {
    wchar_t buf[4096];
    GetWindowTextW(g.edit[side], buf, 4096);
    wchar_t *t = buf;
    while (*t == L' ' || *t == L'"') t++;
    size_t len = wcslen(t);
    while (len > 0 && (t[len - 1] == L' ' || t[len - 1] == L'"')) t[--len] = 0;
    if (!len) return NULL;
    if (len + 3 < 4096) FixDrive(t);
    if (!IsDirectory(t)) return NULL;
    return NormalizePath(t);
}

static void RenPush(int side, const wchar_t *rel) {
    if (gr->n == gr->cap) { gr->cap = gr->cap ? gr->cap * 2 : 512; gr->items = xrealloc(gr->items, gr->cap * sizeof(RenItem)); }
    RenItem *it = &gr->items[gr->n++];
    it->side = side; it->rel = wdup(rel); it->newRel = NULL; it->status = RS_NONE;
}

static void RenClear(void) {
    for (size_t i = 0; i < gr->n; i++) { free(gr->items[i].rel); free(gr->items[i].newRel); }
    gr->n = 0;
}

static void RenScanDir(int side, const wchar_t *dir, const wchar_t *rel, BOOL recurse) {
    wchar_t *ld = LongPath(dir);
    size_t ll = wcslen(ld);
    wchar_t *pat = xmalloc((ll + 4) * sizeof(wchar_t));
    wcscpy(pat, ld);
    if (ll > 0 && pat[ll - 1] != L'\\') wcscat(pat, L"\\");
    wcscat(pat, L"*");
    free(ld);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(pat, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    free(pat);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        const wchar_t *nm = fd.cFileName;
        if (nm[0] == L'.' && (nm[1] == 0 || (nm[1] == L'.' && nm[2] == 0))) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!recurse || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            if (rel[0] == 0 && (_wcsicmp(nm, L"$RECYCLE.BIN") == 0 || _wcsicmp(nm, L"System Volume Information") == 0)) continue;
            wchar_t *childRel = rel[0] ? JoinPath(rel, nm) : wdup(nm);
            wchar_t *childDir = JoinPath(dir, nm);
            RenScanDir(side, childDir, childRel, recurse);
            free(childDir); free(childRel);
        } else {
            wchar_t *childRel = rel[0] ? JoinPath(rel, nm) : wdup(nm);
            RenPush(side, childRel);
            free(childRel);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static BOOL RenChecked(int id) { return IsDlgButtonChecked(gr->hwnd, id) == BST_CHECKED; }

/* (re)constitue la liste des fichiers candidats selon la portee choisie */
static void RenScanAll(void) {
    if (gr->list) ListView_DeleteAllItems(gr->list);   /* l'apercu pointe vers items[] : on le vide avant de le reconstruire */
    RenClear();
    free(gr->root[0]); free(gr->root[1]);
    gr->root[0] = gr->root[1] = NULL;
    gr->missing = 0;
    HCURSOR old = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    if (RenChecked(RID_CHK_SEL) && g.analyzed) {
        for (int s = 0; s < 2; s++) {
            if (g.root[s]) gr->root[s] = wdup(g.root[s]);
            int idx = -1;
            while ((idx = (int)SendMessageW(g.list[s], LVM_GETNEXTITEM, (WPARAM)idx, LVNI_SELECTED)) >= 0) {
                Row *r = RowAt(s, idx);
                if (r && gr->root[s]) RenPush(s, r->e->rel);
            }
        }
    } else {
        BOOL onlyA = RenChecked(RID_RAD_A), onlyB = RenChecked(RID_RAD_B);
        BOOL sub = RenChecked(RID_CHK_SUB);
        for (int s = 0; s < 2; s++) {
            if ((s == 0 && onlyB) || (s == 1 && onlyA)) continue;
            gr->root[s] = GetSourcePath(s);
            if (!gr->root[s]) { gr->missing |= 1 << s; continue; }
            RenScanDir(s, gr->root[s], L"", sub);
        }
    }
    SetCursor(old);
}

static void RenPart(const wchar_t *rel, BOOL dirPart, wchar_t *out, int n) {
    const wchar_t *name = wcsrchr(rel, L'\\');
    if (dirPart) {
        size_t len = name ? (size_t)(name - rel) : 0;
        if ((int)len >= n) len = (size_t)n - 1;
        wcsncpy(out, rel, len); out[len] = 0;
    } else {
        wcsncpy(out, name ? name + 1 : rel, (size_t)n - 1); out[n - 1] = 0;
    }
}

/* recalcule les nouveaux noms, detecte les conflits, remplit l'apercu */
static void RenRecompute(void) {
    if (!gr || !gr->list) return;
    wchar_t find[512], repl[512];
    GetWindowTextW(gr->edFind, find, 512);
    GetWindowTextW(gr->edRepl, repl, 512);
    BOOL cs = RenChecked(RID_CHK_CASE), keepExt = RenChecked(RID_CHK_EXT);

    size_t nm = 0;
    RenItem **m = xmalloc((gr->n + 1) * sizeof(RenItem *));
    for (size_t i = 0; i < gr->n; i++) {
        RenItem *it = &gr->items[i];
        free(it->newRel); it->newRel = NULL; it->status = RS_NONE;
        BOOL empty = FALSE;
        wchar_t *nr = BuildNewRel(it->rel, find, repl, cs, keepExt, &empty);
        if (!nr) continue;
        it->newRel = nr;
        const wchar_t *nn = wcsrchr(nr, L'\\');
        nn = nn ? nn + 1 : nr;
        it->status = empty ? RS_EMPTY : (ValidFileName(nn) ? RS_OK : RS_INVALID);
        m[nm++] = it;
    }
    /* deux fichiers du meme dossier ne peuvent pas recevoir le meme nom */
    if (nm > 1) {
        qsort(m, nm, sizeof(RenItem *), CmpRenPtr);
        for (size_t i = 1; i < nm; i++) {
            if (m[i]->side == m[i - 1]->side && _wcsicmp(m[i]->newRel, m[i - 1]->newRel) == 0) {
                if (m[i]->status == RS_OK) m[i]->status = RS_DUP;
                if (m[i - 1]->status == RS_OK) m[i - 1]->status = RS_DUP;
            }
        }
    }
    /* le nouveau nom ne doit pas deja exister sur le disque */
    for (size_t i = 0; i < nm; i++) {
        RenItem *it = m[i];
        if (it->status != RS_OK || !gr->root[it->side]) continue;
        if (_wcsicmp(it->newRel, it->rel) == 0) continue; /* simple changement de casse */
        wchar_t *p = JoinPath(gr->root[it->side], it->newRel);
        wchar_t *lp = LongPath(p);
        if (GetFileAttributesW(lp) != INVALID_FILE_ATTRIBUTES) it->status = RS_EXISTS;
        free(lp); free(p);
    }
    free(m);

    SendMessageW(gr->list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(gr->list);
    int ready = 0, bad = 0, row = 0;
    for (size_t i = 0; i < gr->n; i++) {
        RenItem *it = &gr->items[i];
        if (!it->newRel) continue;
        if (it->status == RS_OK) ready++; else bad++;
        LVITEMW lv; ZeroMemory(&lv, sizeof lv);
        lv.mask = LVIF_TEXT | LVIF_PARAM;
        lv.iItem = row++;
        lv.pszText = LPSTR_TEXTCALLBACK;
        lv.lParam = (LPARAM)it;
        SendMessageW(gr->list, LVM_INSERTITEMW, 0, (LPARAM)&lv);
    }
    SendMessageW(gr->list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(gr->list, NULL, TRUE);

    wchar_t t[400];
    if (gr->missing && gr->n == 0 && !RenChecked(RID_CHK_SEL))
        _snwprintf(t, 400, L"Dossier source introuvable : choisissez d'abord la Source A et/ou B dans la fenêtre principale.");
    else if (!find[0])
        _snwprintf(t, 400, L"%d fichier(s) examiné(s). Saisissez le texte à rechercher.", (int)gr->n);
    else if (bad)
        _snwprintf(t, 400, L"%d fichier(s) examiné(s) - %d à renommer - %d ignoré(s) (conflit ou nom invalide, voir la colonne État)", (int)gr->n, ready, bad);
    else
        _snwprintf(t, 400, L"%d fichier(s) examiné(s) - %d à renommer", (int)gr->n, ready);
    t[399] = 0;
    if (gr->missing && !RenChecked(RID_CHK_SEL) && gr->n > 0) {
        wcsncat(t, L" - une source est introuvable et a été ignorée", 399 - wcslen(t));
    }
    SetWindowTextW(gr->lblCount, t);
    EnableWindow(gr->btnGo, ready > 0);
}

static void RenUpdateScopeUi(void) {
    BOOL sel = RenChecked(RID_CHK_SEL);
    EnableWindow(GetDlgItem(gr->hwnd, RID_RAD_A), !sel);
    EnableWindow(GetDlgItem(gr->hwnd, RID_RAD_B), !sel);
    EnableWindow(GetDlgItem(gr->hwnd, RID_RAD_AB), !sel);
    EnableWindow(GetDlgItem(gr->hwnd, RID_CHK_SUB), !sel);
}

/* ---- journal du dernier renommage (%APPDATA%\SyncDuo\last_rename.txt, UTF-8) : permet l'annulation ---- */
static const wchar_t *JournalPath(void) {
    static wchar_t p[MAX_PATH];
    _snwprintf(p, MAX_PATH, L"%s\\last_rename.txt", DataDir()); p[MAX_PATH - 1] = 0;
    return p;
}

static void JournalWrite(wchar_t **from, wchar_t **to, size_t n) {
    HANDLE h = CreateFileW(JournalPath(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    for (size_t i = 0; i < n; i++) {
        wchar_t *line = xmalloc((wcslen(from[i]) + wcslen(to[i]) + 3) * sizeof(wchar_t));
        wcscpy(line, from[i]); wcscat(line, L"\t"); wcscat(line, to[i]); wcscat(line, L"\n");
        int bl = WideCharToMultiByte(CP_UTF8, 0, line, -1, NULL, 0, NULL, NULL);
        char *b = xmalloc((size_t)bl);
        WideCharToMultiByte(CP_UTF8, 0, line, -1, b, bl, NULL, NULL);
        DWORD w; WriteFile(h, b, (DWORD)(bl - 1), &w, NULL);
        free(b); free(line);
    }
    CloseHandle(h);
}

/* renvoie le nombre de paires (ancien chemin, nouveau chemin) du dernier lot */
static size_t JournalRead(wchar_t ***from, wchar_t ***to) {
    *from = NULL; *to = NULL;
    HANDLE h = CreateFileW(JournalPath(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    DWORD sz = GetFileSize(h, NULL), r = 0;
    if (sz == 0 || sz == INVALID_FILE_SIZE) { CloseHandle(h); return 0; }
    char *b = xmalloc((size_t)sz + 1);
    ReadFile(h, b, sz, &r, NULL); CloseHandle(h);
    int wl = MultiByteToWideChar(CP_UTF8, 0, b, (int)r, NULL, 0);
    wchar_t *w = xmalloc(((size_t)wl + 1) * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, b, (int)r, w, wl); w[wl] = 0;
    free(b);
    size_t n = 0, cap = 0;
    wchar_t *p = w;
    while (*p) {
        wchar_t *e = wcschr(p, L'\n');
        if (e) *e = 0;
        size_t l = wcslen(p);
        if (l && p[l - 1] == L'\r') p[l - 1] = 0;
        wchar_t *tab = wcschr(p, L'\t');
        if (tab) {
            *tab = 0;
            if (n == cap) { cap = cap ? cap * 2 : 64; *from = xrealloc(*from, cap * sizeof(wchar_t *)); *to = xrealloc(*to, cap * sizeof(wchar_t *)); }
            (*from)[n] = wdup(p); (*to)[n] = wdup(tab + 1); n++;
        }
        if (!e) break;
        p = e + 1;
    }
    free(w);
    return n;
}

static void JournalFree(wchar_t **from, wchar_t **to, size_t n) {
    for (size_t i = 0; i < n; i++) { free(from[i]); free(to[i]); }
    free(from); free(to);
}

static void RenUpdateUndo(void) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    BOOL en = GetFileAttributesExW(JournalPath(), GetFileExInfoStandard, &d) && (d.nFileSizeLow > 0 || d.nFileSizeHigh > 0);
    EnableWindow(gr->btnUndo, en);
}

/* apres un changement sur disque : relit (mode dossier) ou ferme pour relancer l'analyse (mode selection) */
static void RenAfterChange(void) {
    if (RenChecked(RID_CHK_SEL)) { PostMessageW(gr->hwnd, WM_CLOSE, 0, 0); return; }
    RenScanAll();
    RenRecompute();
}

/* annule le dernier lot : chaque fichier retrouve son nom d'avant (sans jamais ecraser) */
static void RenUndo(void) {
    wchar_t **jf, **jt;
    size_t n = JournalRead(&jf, &jt);
    if (n == 0) { MessageBoxW(gr->hwnd, L"Aucun renommage à annuler.", L"SyncDuo", MB_ICONINFORMATION); RenUpdateUndo(); return; }
    wchar_t msg[500];
    _snwprintf(msg, 500, L"Annuler le dernier renommage (%d fichier(s)) ?\n\nChaque fichier retrouvera son nom précédent.", (int)n); msg[499] = 0;
    if (MessageBoxW(gr->hwnd, msg, L"Annuler le dernier renommage", MB_YESNO | MB_ICONQUESTION) != IDYES) { JournalFree(jf, jt, n); return; }
    HCURSOR cur = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    int ok = 0, skip = 0, nerr = 0;
    for (size_t k = n; k-- > 0; ) {
        wchar_t *lt = LongPath(jt[k]), *lf = LongPath(jf[k]);
        if (GetFileAttributesW(lt) == INVALID_FILE_ATTRIBUTES) skip++;                                  /* le fichier renomme n'est plus la */
        else if (GetFileAttributesW(lf) != INVALID_FILE_ATTRIBUTES && _wcsicmp(jf[k], jt[k]) != 0) skip++; /* l'ancien nom est deja pris */
        else if (MoveFileExW(lt, lf, 0)) ok++;
        else nerr++;
        free(lt); free(lf);
    }
    SetCursor(cur);
    JournalFree(jf, jt, n);
    if (ok > 0) { DeleteFileW(JournalPath()); gr->changed = TRUE; }
    wchar_t res[500];
    _snwprintf(res, 500, L"%d fichier(s) restauré(s).%s", ok, (skip || nerr) ? L"\n" : L"");
    res[499] = 0;
    if (skip) { wchar_t t[160]; _snwprintf(t, 160, L"\n%d ignoré(s) : fichier introuvable ou ancien nom déjà utilisé.", skip); t[159] = 0; wcsncat(res, t, 499 - wcslen(res)); }
    if (nerr) { wchar_t t[80]; _snwprintf(t, 80, L"\n%d erreur(s).", nerr); t[79] = 0; wcsncat(res, t, 499 - wcslen(res)); }
    MessageBoxW(gr->hwnd, res, L"Annulation du renommage", (skip || nerr) ? MB_ICONWARNING : MB_ICONINFORMATION);
    RenUpdateUndo();
    if (ok > 0) RenAfterChange();
}

static void RenSaveOptions(void) {
    IniSetInt(L"RenSub", RenChecked(RID_CHK_SUB) ? 1 : 0);
    IniSetInt(L"RenExt", RenChecked(RID_CHK_EXT) ? 1 : 0);
    IniSetInt(L"RenCase", RenChecked(RID_CHK_CASE) ? 1 : 0);
}

/* execute les renommages "Pret" */
static void RenApply(void) {
    int ready = 0;
    const RenItem *first = NULL;
    for (size_t i = 0; i < gr->n; i++)
        if (gr->items[i].status == RS_OK) { if (!first) first = &gr->items[i]; ready++; }
    if (!ready || !first) return;

    wchar_t a[300], b[300], msg[1200];
    RenPart(first->rel, FALSE, a, 300);
    RenPart(first->newRel, FALSE, b, 300);
    _snwprintf(msg, 1200, L"Renommer %d fichier(s) ?\n\nExemple :\n%s\n→ %s\n\nLes fichiers seront modifiés directement sur le disque.", ready, a, b);
    msg[1199] = 0;
    if (MessageBoxW(gr->hwnd, msg, L"Confirmer le renommage", MB_YESNO | MB_ICONQUESTION) != IDYES) return;

    HCURSOR old = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    int ok = 0, nerr = 0, shown = 0;
    wchar_t *errs[6];
    wchar_t **jf = xmalloc((size_t)ready * sizeof(wchar_t *)), **jt = xmalloc((size_t)ready * sizeof(wchar_t *));
    size_t nj = 0;
    for (size_t i = 0; i < gr->n; i++) {
        RenItem *it = &gr->items[i];
        if (it->status != RS_OK || !gr->root[it->side]) continue;
        wchar_t *po = JoinPath(gr->root[it->side], it->rel);
        wchar_t *pn = JoinPath(gr->root[it->side], it->newRel);
        wchar_t *lo = LongPath(po), *ln = LongPath(pn);
        /* pas de MOVEFILE_REPLACE_EXISTING : on n'ecrase jamais un fichier */
        if (MoveFileExW(lo, ln, 0)) {
            it->status = RS_DONE; ok++;
            if (nj < (size_t)ready) { jf[nj] = wdup(po); jt[nj] = wdup(pn); nj++; }
        }
        else {
            DWORD err = GetLastError();
            it->status = RS_ERROR; nerr++;
            if (shown < 6) {
                wchar_t sys[200] = L"";
                FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, err, 0, sys, 200, NULL);
                size_t sl = wcslen(sys);
                while (sl > 0 && (sys[sl - 1] == L'\r' || sys[sl - 1] == L'\n' || sys[sl - 1] == L' ')) sys[--sl] = 0;
                wchar_t *e = xmalloc(700 * sizeof(wchar_t));
                _snwprintf(e, 700, L"%.250s : %s (code %lu)", it->rel, sys, err); e[699] = 0;
                errs[shown++] = e;
            }
        }
        free(po); free(pn); free(lo); free(ln);
    }
    SetCursor(old);
    if (ok > 0) gr->changed = TRUE;
    if (nj > 0) JournalWrite(jf, jt, nj);      /* garde ce lot pour "Annuler le dernier renommage" */
    JournalFree(jf, jt, nj);
    RenUpdateUndo();

    wchar_t *res = xmalloc(6000 * sizeof(wchar_t));
    _snwprintf(res, 6000, L"%d fichier(s) renommé(s).", ok);
    res[5999] = 0;
    if (nerr > 0) {
        wchar_t head[60]; _snwprintf(head, 60, L"\n\n%d erreur(s) :", nerr); head[59] = 0;
        wcscat(res, head);
        for (int i = 0; i < shown; i++) { wcscat(res, L"\n"); wcscat(res, errs[i]); free(errs[i]); }
    }
    MessageBoxW(gr->hwnd, res, nerr ? L"Renommage terminé avec erreurs" : L"Renommage terminé", nerr ? MB_ICONWARNING : MB_ICONINFORMATION);
    free(res);

    /* mode "lignes selectionnees" : les listes de la fenetre principale sont perimees, on ferme
       pour que SyncDuo relance l'analyse ; mode dossier : on relit le disque */
    if (ok > 0) RenAfterChange();
    else { RenScanAll(); RenRecompute(); }
}

static RenItem *RenItemAt(int idx) {
    LVITEMW it; ZeroMemory(&it, sizeof it);
    it.mask = LVIF_PARAM; it.iItem = idx;
    if (!SendMessageW(gr->list, LVM_GETITEMW, 0, (LPARAM)&it)) return NULL;
    return (RenItem *)it.lParam;
}

static LRESULT CALLBACK RenWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (!gr) return DefWindowProcW(h, msg, wp, lp);
    switch (msg) {
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if ((id == RID_ED_FIND || id == RID_ED_REPL) && code == EN_CHANGE) {
            if (!gr->building) RenRecompute();
        } else if ((id == RID_CHK_CASE || id == RID_CHK_EXT) && code == BN_CLICKED) {
            RenRecompute();
        } else if ((id == RID_RAD_A || id == RID_RAD_B || id == RID_RAD_AB || id == RID_CHK_SUB || id == RID_CHK_SEL) && code == BN_CLICKED) {
            RenUpdateScopeUi(); RenScanAll(); RenRecompute();
        } else if (id == RID_BTN_GO && code == BN_CLICKED) {
            RenApply();
        } else if (id == RID_BTN_UNDO && code == BN_CLICKED) {
            RenUndo();
        } else if (id == RID_BTN_CLOSE || id == IDCANCEL) {
            SendMessageW(h, WM_CLOSE, 0, 0);
        }
        /* IDOK (touche Entree) ignore volontairement : jamais de renommage involontaire */
        return 0;
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom != RID_LIST) break;
        if (nm->code == LVN_GETDISPINFOW) {
            NMLVDISPINFOW *di = (NMLVDISPINFOW *)nm;
            if (di->item.mask & LVIF_TEXT) {
                RenItem *it = (RenItem *)di->item.lParam;
                if (!it) it = RenItemAt(di->item.iItem);
                wchar_t *o = di->item.pszText; int n = di->item.cchTextMax;
                o[0] = 0;
                if (it) switch (di->item.iSubItem) {
                case 0: wcsncpy(o, it->side ? L"B" : L"A", (size_t)n - 1); o[n - 1] = 0; break;
                case 1: RenPart(it->rel, TRUE, o, n); break;
                case 2: RenPart(it->rel, FALSE, o, n); break;
                case 3: RenPart(it->newRel, FALSE, o, n); break;
                case 4: wcsncpy(o, RS_TXT[it->status], (size_t)n - 1); o[n - 1] = 0; break;
                }
            }
            return 0;
        }
        if (nm->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW *cd = (NMLVCUSTOMDRAW *)nm;
            if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                RenItem *it = (RenItem *)cd->nmcd.lItemlParam;
                if (it && it->status >= RS_EXISTS && it->status <= RS_EMPTY) { cd->clrText = RGB(0xB2, 0x22, 0x22); return CDRF_NEWFONT; }
                if (it && it->status == RS_ERROR) { cd->clrText = RGB(0xB2, 0x22, 0x22); return CDRF_NEWFONT; }
                if (it && it->status == RS_DONE) { cd->clrText = RGB(0x1B, 0x6B, 0x2F); return CDRF_NEWFONT; }
            }
            return CDRF_DODEFAULT;
        }
        break;
    }
    case WM_CLOSE:
        RenSaveOptions();
        EnableWindow(gr->owner, TRUE);
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        gr->done = TRUE;
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static HWND RMk(HWND parent, const wchar_t *cls, const wchar_t *txt, DWORD style, DWORD ex, int id) {
    HWND c = CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, g.hInst, NULL);
    if (c) SendMessageW(c, WM_SETFONT, (WPARAM)g.fNormal, TRUE);
    return c;
}

/* renvoie TRUE si au moins un fichier a ete renomme */
static BOOL RenameDialog(HWND owner, BOOL selDefault) {
    static BOOL reg = FALSE;
    if (!reg) {
        WNDCLASSEXW wc; ZeroMemory(&wc, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = RenWndProc;
        wc.hInstance = g.hInst;
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hIcon = LoadIconW(g.hInst, MAKEINTRESOURCEW(1));
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"SyncDuoRenameWnd";
        RegisterClassExW(&wc);
        reg = TRUE;
    }
    RenCtx ctx; ZeroMemory(&ctx, sizeof ctx);
    gr = &ctx;
    ctx.owner = owner;
    ctx.building = TRUE;
    if (g.analyzed)
        for (int s = 0; s < 2; s++) ctx.selCount += (int)SendMessageW(g.list[s], LVM_GETSELECTEDCOUNT, 0, 0);

    int W = S(900), H = S(660);
    RECT orc; GetWindowRect(owner, &orc);
    int x = orc.left + ((orc.right - orc.left) - W) / 2, y = orc.top + ((orc.bottom - orc.top) - H) / 2;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    HWND d = CreateWindowExW(WS_EX_DLGMODALFRAME, L"SyncDuoRenameWnd", L"Renommer des fichiers en lot",
                             WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, x, y, W, H, owner, NULL, g.hInst, NULL);
    if (!d) { gr = NULL; return FALSE; }
    ctx.hwnd = d;

    RECT cr; GetClientRect(d, &cr);
    int cw = cr.right, ch = cr.bottom, mg = S(12);

    HWND hint = RMk(d, L"STATIC",
        L"Remplace le texte « Rechercher » par « Remplacer par » dans le nom des fichiers. Laissez « Remplacer par » vide pour "
        L"supprimer le texte : par exemple, rechercher -768 retire -768 de monfichier01-768.txt, monfichier02-768.txt, etc. "
        L"L'aperçu ci-dessous se met à jour en direct ; rien n'est modifié avant de cliquer sur « Renommer ».",
        SS_LEFT, 0, RID_HINT);
    MoveWindow(hint, mg, S(10), cw - 2 * mg, S(52), TRUE);

    int y1 = S(70);
    HWND lblScope = RMk(d, L"STATIC", L"Portée :", SS_LEFT | SS_CENTERIMAGE, 0, RID_LBL_SCOPE);
    MoveWindow(lblScope, mg, y1, S(60), S(22), TRUE);
    HWND radA  = RMk(d, L"BUTTON", L"Source A", WS_GROUP | WS_TABSTOP | BS_AUTORADIOBUTTON, 0, RID_RAD_A);
    HWND radB  = RMk(d, L"BUTTON", L"Source B", BS_AUTORADIOBUTTON, 0, RID_RAD_B);
    HWND radAB = RMk(d, L"BUTTON", L"Sources A et B", BS_AUTORADIOBUTTON, 0, RID_RAD_AB);
    HWND chkSub = RMk(d, L"BUTTON", L"Inclure les sous-dossiers", WS_GROUP | WS_TABSTOP | BS_AUTOCHECKBOX, 0, RID_CHK_SUB);
    MoveWindow(radA,  mg + S(66),  y1, S(90),  S(22), TRUE);
    MoveWindow(radB,  mg + S(160), y1, S(90),  S(22), TRUE);
    MoveWindow(radAB, mg + S(254), y1, S(130), S(22), TRUE);
    MoveWindow(chkSub, mg + S(400), y1, S(230), S(22), TRUE);

    wchar_t selTxt[160];
    _snwprintf(selTxt, 160, L"Uniquement les lignes sélectionnées dans les listes (%d)", ctx.selCount); selTxt[159] = 0;
    HWND chkSel = RMk(d, L"BUTTON", selTxt, WS_TABSTOP | BS_AUTOCHECKBOX, 0, RID_CHK_SEL);
    MoveWindow(chkSel, mg + S(66), y1 + S(28), cw - 2 * mg - S(66), S(22), TRUE);
    if (ctx.selCount == 0) EnableWindow(chkSel, FALSE);

    int y2 = y1 + S(64);
    HWND lblFind = RMk(d, L"STATIC", L"Rechercher :", SS_LEFT | SS_CENTERIMAGE, 0, RID_LBL_FIND);
    MoveWindow(lblFind, mg, y2, S(110), S(26), TRUE);
    ctx.edFind = RMk(d, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, RID_ED_FIND);
    MoveWindow(ctx.edFind, mg + S(116), y2, cw - 2 * mg - S(116), S(26), TRUE);
    HWND lblRepl = RMk(d, L"STATIC", L"Remplacer par :", SS_LEFT | SS_CENTERIMAGE, 0, RID_LBL_REPL);
    MoveWindow(lblRepl, mg, y2 + S(34), S(110), S(26), TRUE);
    ctx.edRepl = RMk(d, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, RID_ED_REPL);
    MoveWindow(ctx.edRepl, mg + S(116), y2 + S(34), cw - 2 * mg - S(116), S(26), TRUE);

    HWND chkCase = RMk(d, L"BUTTON", L"Respecter la casse (majuscules / minuscules)", WS_TABSTOP | BS_AUTOCHECKBOX, 0, RID_CHK_CASE);
    HWND chkExt  = RMk(d, L"BUTTON", L"Ne pas toucher à l'extension (.txt, .mp4, ...)", WS_TABSTOP | BS_AUTOCHECKBOX, 0, RID_CHK_EXT);
    MoveWindow(chkCase, mg + S(116), y2 + S(68), S(300), S(22), TRUE);
    MoveWindow(chkExt,  mg + S(424), y2 + S(68), S(340), S(22), TRUE);

    ctx.lblCount = RMk(d, L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, 0, RID_COUNT);
    MoveWindow(ctx.lblCount, mg, y2 + S(98), cw - 2 * mg, S(22), TRUE);

    int yl = y2 + S(126);
    ctx.list = RMk(d, WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL, WS_EX_CLIENTEDGE, RID_LIST);
    MoveWindow(ctx.list, mg, yl, cw - 2 * mg, ch - yl - S(56), TRUE);
    SendMessageW(ctx.list, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    SetWindowTheme(ctx.list, L"Explorer", NULL);
    {
        static const wchar_t *cn[5] = { L"Source", L"Dossier", L"Nom actuel", L"Nouveau nom", L"État" };
        int cwid[5] = { S(56), S(170), S(230), S(230), S(150) };
        for (int i = 0; i < 5; i++) {
            LVCOLUMNW c; ZeroMemory(&c, sizeof c);
            c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM | LVCF_FMT;
            c.pszText = (LPWSTR)cn[i]; c.cx = cwid[i]; c.iSubItem = i; c.fmt = LVCFMT_LEFT;
            SendMessageW(ctx.list, LVM_INSERTCOLUMNW, (WPARAM)i, (LPARAM)&c);
        }
    }

    ctx.btnGo = RMk(d, L"BUTTON", L"Renommer", WS_TABSTOP | BS_PUSHBUTTON, 0, RID_BTN_GO);
    HWND btnClose = RMk(d, L"BUTTON", L"Fermer", WS_TABSTOP | BS_PUSHBUTTON, 0, RID_BTN_CLOSE);
    MoveWindow(ctx.btnGo, cw - mg - S(110) - S(10) - S(150), ch - S(44), S(150), S(32), TRUE);
    MoveWindow(btnClose, cw - mg - S(110), ch - S(44), S(110), S(32), TRUE);
    EnableWindow(ctx.btnGo, FALSE);
    ctx.btnUndo = RMk(d, L"BUTTON", L"Annuler le dernier renommage", WS_TABSTOP | BS_PUSHBUTTON, 0, RID_BTN_UNDO);
    MoveWindow(ctx.btnUndo, mg, ch - S(44), S(240), S(32), TRUE);
    RenUpdateUndo();

    /* valeurs par defaut */
    {
        wchar_t *pa = GetSourcePath(0), *pb = GetSourcePath(1);
        int rad = RID_RAD_AB;
        if (pa && !pb) rad = RID_RAD_A; else if (!pa && pb) rad = RID_RAD_B;
        free(pa); free(pb);
        CheckRadioButton(d, RID_RAD_A, RID_RAD_AB, rad);
    }
    CheckDlgButton(d, RID_CHK_SUB, IniInt(L"RenSub", 1) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(d, RID_CHK_EXT, IniInt(L"RenExt", 1) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(d, RID_CHK_CASE, IniInt(L"RenCase", 0) ? BST_CHECKED : BST_UNCHECKED);
    if (selDefault && ctx.selCount > 0) CheckDlgButton(d, RID_CHK_SEL, BST_CHECKED);
    RenUpdateScopeUi();
    RenScanAll();

    /* un seul fichier selectionne : on pre-remplit avec son nom pour le modifier directement */
    HWND focus = ctx.edFind;
    if (RenChecked(RID_CHK_SEL) && ctx.n == 1) {
        wchar_t nm[400];
        RenPart(ctx.items[0].rel, FALSE, nm, 400);
        const wchar_t *ext = ExtOf(nm);
        if (ext) nm[ext - nm] = 0;
        SetWindowTextW(ctx.edFind, nm);
        SetWindowTextW(ctx.edRepl, nm);
        SendMessageW(ctx.edRepl, EM_SETSEL, 0, -1);
        focus = ctx.edRepl;
    }
    ctx.building = FALSE;
    RenRecompute();

    EnableWindow(owner, FALSE);
    ShowWindow(d, SW_SHOW);
    UpdateWindow(d);
    SetFocus(focus);

    MSG m;
    while (!ctx.done && GetMessageW(&m, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(d, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    if (!ctx.done) {            /* WM_QUIT recu : on referme proprement et on relaie */
        PostQuitMessage((int)m.wParam);
        EnableWindow(owner, TRUE);
        DestroyWindow(d);
    }
    BOOL changed = ctx.changed;
    RenClear();
    free(ctx.items);
    free(ctx.root[0]); free(ctx.root[1]);
    gr = NULL;
    SetForegroundWindow(owner);
    return changed;
}

static void DoRename(BOOL selDefault) {
    if (g.busy != BUSY_NONE) return;
    BOOL changed = RenameDialog(g.hwnd, selDefault);
    if (changed) {
        if (g.analyzed) DoAnalyze();
        else SetStatus(L"Renommage terminé.");
    }
}

/* ---------- synchronisation ---------- */
typedef struct { ULONGLONG done, total; DWORD lastTick; const wchar_t *rel; int idx, n; } SyncCtx;

static DWORD CALLBACK CopyCb(LARGE_INTEGER total, LARGE_INTEGER xfer, LARGE_INTEGER sTotal, LARGE_INTEGER sXfer,
                             DWORD sNo, DWORD reason, HANDLE hs, HANDLE hd, LPVOID data) {
    SyncCtx *c = (SyncCtx *)data;
    DWORD now = GetTickCount();
    if (now - c->lastTick > 80) {
        c->lastTick = now;
        if (c->total > 0) {
            ULONGLONG cur = c->done + (ULONGLONG)xfer.QuadPart;
            SendMessageW(g.progress, PBM_SETPOS, (WPARAM)(cur * 1000ULL / c->total), 0);
        }
        Pump();
    }
    return g.cancel ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}

static void EnsureParentDir(const wchar_t *file) {
    wchar_t *lp = LongPath(file);
    wchar_t *last = wcsrchr(lp, L'\\');
    if (!last) { free(lp); return; }
    *last = 0;
    size_t start = 4;
    if (wcsncmp(lp, L"\\\\?\\UNC\\", 8) == 0) start = 8;
    for (wchar_t *p = lp + start; *p; p++) {
        if (*p == L'\\') {
            *p = 0;
            if (wcslen(lp) > start + 2) CreateDirectoryW(lp, NULL);
            *p = L'\\';
        }
    }
    CreateDirectoryW(lp, NULL);
    free(lp);
}

static void DoSync(void) {
    if (g.busy == BUSY_SYNC) { g.cancel = TRUE; return; }
    if (!g.analyzed) { MessageBoxW(g.hwnd, L"Lancez d'abord l'analyse.", L"SyncDuo", MB_ICONWARNING); return; }
    OpSum sum; OpVec ops = { NULL, 0, 0 };
    SyncCheckedFromLists();
    ComputeOps(&sum, &ops);
    if (sum.conflicts > 0) {
        if (!g.noConfirm) MessageBoxW(g.hwnd, L"Sens opposés sur un même fichier (A vers B et B vers A).\nCorrigez la sélection avant de synchroniser.", L"Conflit", MB_ICONWARNING);
        free(ops.v); return;
    }
    if (sum.count == 0) { MessageBoxW(g.hwnd, L"Aucun fichier sélectionné à synchroniser.", L"SyncDuo", MB_ICONINFORMATION); free(ops.v); return; }

    int over = 0;
    for (size_t i = 0; i < ops.n; i++) {
        wchar_t *dst = JoinPath(g.root[ops.v[i].dir == ACT_AB ? 1 : 0], ops.v[i].rel);
        wchar_t *ld = LongPath(dst);
        if (GetFileAttributesW(ld) != INVALID_FILE_ATTRIBUTES) over++;
        free(ld); free(dst);
    }
    if (!g.noConfirm) {
        wchar_t sz[40], msg[512];
        FormatSize(sum.size, sz, 40);
        if (over > 0)
            _snwprintf(msg, 512, L"%d fichier(s) à copier (%s).\n\nATTENTION : %d fichier(s) existant(s) seront ÉCRASÉS par la version choisie.\n\nLancer la synchronisation ?", sum.count, sz, over);
        else
            _snwprintf(msg, 512, L"%d fichier(s) à copier (%s).\n\nLancer la synchronisation ?", sum.count, sz);
        msg[511] = 0;
        if (MessageBoxW(g.hwnd, msg, L"Confirmer la synchronisation", MB_YESNO | (over ? MB_ICONWARNING : MB_ICONQUESTION)) != IDYES) { free(ops.v); return; }
    }

    SetBusy(BUSY_SYNC);
    g.cancel = FALSE;
    SendMessageW(g.progress, PBM_SETRANGE32, 0, 1000);
    SendMessageW(g.progress, PBM_SETPOS, 0, 0);
    SyncCtx ctx; ZeroMemory(&ctx, sizeof ctx);
    ctx.total = sum.size; ctx.n = (int)ops.n;
    int ok = 0, nerr = 0, cancelled = 0;
    wchar_t *errs[8]; int nerrShown = 0;

    for (size_t i = 0; i < ops.n; i++) {
        if (g.cancel) { cancelled = 1; break; }
        const Op *op = &ops.v[i];
        wchar_t st[400];
        _snwprintf(st, 400, L"Copie %d/%d : %s", (int)i + 1, (int)ops.n, op->rel); st[399] = 0;
        SetStatus(st);
        Pump();
        wchar_t *src = JoinPath(g.root[op->dir == ACT_AB ? 0 : 1], op->rel);
        wchar_t *dst = JoinPath(g.root[op->dir == ACT_AB ? 1 : 0], op->rel);
        EnsureParentDir(dst);
        wchar_t *ls = LongPath(src), *ld = LongPath(dst);
        DWORD at = GetFileAttributesW(ld);
        if (at != INVALID_FILE_ATTRIBUTES && (at & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)))
            SetFileAttributesW(ld, FILE_ATTRIBUTE_NORMAL);
        ctx.rel = op->rel; ctx.idx = (int)i; ctx.lastTick = 0;
        BOOL cancelFlag = FALSE;
        BOOL r = CopyFileExW(ls, ld, CopyCb, &ctx, &cancelFlag, 0);
        DWORD err = GetLastError();
        if (r) ok++;
        else if (g.cancel || err == ERROR_REQUEST_ABORTED) { cancelled = 1; DeleteFileW(ld); }
        else {
            nerr++;
            if (nerrShown < 8) {
                wchar_t *m = xmalloc(900 * sizeof(wchar_t));
                wchar_t sys[300] = L"";
                FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, err, 0, sys, 300, NULL);
                size_t sl = wcslen(sys);
                while (sl > 0 && (sys[sl - 1] == L'\r' || sys[sl - 1] == L'\n' || sys[sl - 1] == L' ')) sys[--sl] = 0;
                _snwprintf(m, 900, L"%s : %s (code %lu)", op->rel, sys, err); m[899] = 0;
                errs[nerrShown++] = m;
            }
        }
        ctx.done += op->size;
        SendMessageW(g.progress, PBM_SETPOS, ctx.total ? (WPARAM)(ctx.done * 1000ULL / ctx.total) : 1000, 0);
        free(ls); free(ld); free(src); free(dst);
        if (cancelled) break;
    }
    free(ops.v);
    SetBusy(BUSY_NONE);

    wchar_t *res = xmalloc(12000 * sizeof(wchar_t));
    _snwprintf(res, 12000, L"%d fichier(s) copié(s) avec succès.%s", ok, cancelled ? L"\nSynchronisation annulée." : L"");
    res[11999] = 0;
    if (nerr > 0) {
        wchar_t head[80]; _snwprintf(head, 80, L"\n\n%d erreur(s) :", nerr); head[79] = 0;
        wcscat(res, head);
        for (int i = 0; i < nerrShown; i++) { wcscat(res, L"\n"); wcscat(res, errs[i]); free(errs[i]); }
    }
    if (!g.noConfirm)
        MessageBoxW(g.hwnd, res, nerr ? L"Synchronisation terminée avec erreurs" : L"Synchronisation terminée", nerr ? MB_ICONWARNING : MB_ICONINFORMATION);
    free(res);
    if (g.closeReq) { DestroyWindow(g.hwnd); return; }
    DoAnalyze();
}

/* ---------- mise en page ---------- */
static void Relayout(void) {
    RECT rc; GetClientRect(g.hwnd, &rc);
    int W = rc.right, H = rc.bottom;
    int m = S(8), gap = S(6), topH = S(236), barH = S(44), botH = S(78), stripe = S(5), headH = S(40), hdrH = S(30);
    int colW = (W - 2 * m - gap) / 2;
    if (colW < S(200)) colW = S(200);
    int yTop = m;
    for (int s = 0; s < 2; s++) {
        int x = m + s * (colW + gap);
        g.panel[s].left = x; g.panel[s].top = yTop; g.panel[s].right = x + colW; g.panel[s].bottom = yTop + topH;
        g.stripe[s].left = x; g.stripe[s].top = yTop; g.stripe[s].right = x + colW; g.stripe[s].bottom = yTop + stripe;
        int hy = yTop + stripe + S(8), bw = S(112), tw = S(72), bh = S(26);
        MoveWindow(g.title[s], x + S(8), hy, tw, bh, TRUE);
        int ex = x + S(8) + tw + S(4), ex2 = x + colW - S(8) - bw - S(6);
        MoveWindow(g.edit[s], ex, hy, ex2 - ex, bh, TRUE);
        MoveWindow(g.btn[s], x + colW - S(8) - bw, hy, bw, bh, TRUE);
        int ty = yTop + stripe + headH + S(6);
        MoveWindow(g.tree[s], x + S(8), ty, colW - S(16), yTop + topH - ty - S(8), TRUE);
    }
    int yBar = yTop + topH + gap;
    int xRen = m + S(128), wRen = S(160), xUpd = xRen + wRen + S(8), wUpd = S(170), xLbl = xUpd + wUpd + S(12);
    MoveWindow(g.btnAnalyze, m, yBar + S(7), S(120), S(30), TRUE);
    MoveWindow(g.btnRename, xRen, yBar + S(7), wRen, S(30), TRUE);
    MoveWindow(g.btnUpdate, xUpd, yBar + S(7), wUpd, S(30), TRUE);
    MoveWindow(g.lblStatus, xLbl, yBar + S(7), W - m - xLbl, S(30), TRUE);

    int yList = yBar + barH;
    int listBottom = H - botH - gap;
    for (int s = 0; s < 2; s++) {
        int x = m + s * (colW + gap);
        g.hdrRect[s].left = x; g.hdrRect[s].top = yList; g.hdrRect[s].right = x + colW; g.hdrRect[s].bottom = yList + hdrH;
        MoveWindow(g.hdr[s], x + S(10), yList, colW - S(240), hdrH, TRUE);
        MoveWindow(g.all[s], x + colW - S(228), yList + S(4), S(106), hdrH - S(8), TRUE);
        MoveWindow(g.none[s], x + colW - S(116), yList + S(4), S(108), hdrH - S(8), TRUE);
        int ly = yList + hdrH;
        int lh = listBottom - ly; if (lh < S(60)) lh = S(60);
        MoveWindow(g.list[s], x, ly, colW, lh, TRUE);
        AdjustColumns(s);
    }
    int yBot = H - botH;
    int bwE = S(160), bwS = S(220);
    MoveWindow(g.lblSummary, m, yBot, W - 2 * m - bwE - bwS - S(20), S(36), TRUE);
    MoveWindow(g.btnExport, W - m - bwS - S(8) - bwE, yBot + S(2), bwE, S(32), TRUE);
    MoveWindow(g.btnSync, W - m - bwS, yBot + S(2), bwS, S(32), TRUE);
    MoveWindow(g.progress, m, yBot + S(44), W - 2 * m, S(16), TRUE);
    InvalidateRect(g.hwnd, NULL, TRUE);
}

static void CreateFonts(void) {
    if (g.fNormal) DeleteObject(g.fNormal);
    if (g.fBold) DeleteObject(g.fBold);
    if (g.fTitle) DeleteObject(g.fTitle);
    if (g.fGear) DeleteObject(g.fGear);
    g.fNormal = CreateFontW(-MulDiv(9, g.dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g.fBold   = CreateFontW(-MulDiv(10, g.dpi, 72), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g.fTitle  = CreateFontW(-MulDiv(10, g.dpi, 72), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g.fGear   = CreateFontW(-MulDiv(10, g.dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI Symbol");
}

static void ApplyFonts(void) {
    HWND all[] = { g.btnAnalyze, g.btnRename, g.btnUpdate, g.lblStatus, g.lblSummary, g.btnExport, g.btnSync, g.progress };
    for (int i = 0; i < 8; i++) SendMessageW(all[i], WM_SETFONT, (WPARAM)g.fNormal, TRUE);
    for (int s = 0; s < 2; s++) {
        SendMessageW(g.edit[s], WM_SETFONT, (WPARAM)g.fNormal, TRUE);
        SendMessageW(g.btn[s], WM_SETFONT, (WPARAM)g.fNormal, TRUE);
        SendMessageW(g.tree[s], WM_SETFONT, (WPARAM)g.fNormal, TRUE);
        SendMessageW(g.list[s], WM_SETFONT, (WPARAM)g.fNormal, TRUE);
        SendMessageW(g.all[s], WM_SETFONT, (WPARAM)g.fNormal, TRUE);
        SendMessageW(g.none[s], WM_SETFONT, (WPARAM)g.fNormal, TRUE);
        SendMessageW(g.title[s], WM_SETFONT, (WPARAM)g.fTitle, TRUE);
        SendMessageW(g.hdr[s], WM_SETFONT, (WPARAM)g.fBold, TRUE);
    }
    SendMessageW(g.btnSync, WM_SETFONT, (WPARAM)g.fBold, TRUE);
    SendMessageW(g.btnUpdate, WM_SETFONT, (WPARAM)g.fGear, TRUE);
}

static HWND Mk(const wchar_t *cls, const wchar_t *txt, DWORD style, DWORD ex, int id) {
    return CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, g.hwnd, (HMENU)(INT_PTR)id, g.hInst, NULL);
}

static void CreateControls(void) {
    static const wchar_t *colNames[6] = { L"Nom", L"Format", L"Créé le", L"Poids", L"État", L"Action" };
    for (int s = 0; s < 2; s++) {
        wchar_t t[16]; _snwprintf(t, 16, L"Source %c", s ? L'B' : L'A'); t[15] = 0;
        g.title[s] = Mk(L"STATIC", t, SS_LEFT | SS_CENTERIMAGE, 0, ID_TITLE_A + s);
        g.edit[s]  = Mk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, ID_EDIT_A + s);
        g.btn[s]   = Mk(L"BUTTON", L"Parcourir...", WS_TABSTOP | BS_PUSHBUTTON, 0, ID_BTN_A + s);
        g.tree[s]  = Mk(WC_TREEVIEWW, L"", WS_TABSTOP | TVS_HASLINES | TVS_HASBUTTONS | TVS_LINESATROOT | TVS_SHOWSELALWAYS | TVS_DISABLEDRAGDROP, WS_EX_CLIENTEDGE, ID_TREE_A + s);
        g.hdr[s]   = Mk(L"STATIC", s ? L"Différences Source B (0)" : L"Différences Source A (0)", SS_LEFT | SS_CENTERIMAGE, 0, ID_HDR_A + s);
        g.all[s]   = Mk(L"BUTTON", L"Tout cocher", WS_TABSTOP | BS_PUSHBUTTON, 0, ID_ALL_A + s);
        g.none[s]  = Mk(L"BUTTON", L"Tout décocher", WS_TABSTOP | BS_PUSHBUTTON, 0, ID_NONE_A + s);
        g.list[s]  = Mk(WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS, WS_EX_CLIENTEDGE, ID_LIST_A + s);

        SendMessageW(g.list[s], LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER | LVS_EX_HEADERDRAGDROP);
        SendMessageW(g.list[s], LVM_SETBKCOLOR, 0, BG2[s]);
        SendMessageW(g.list[s], LVM_SETTEXTBKCOLOR, 0, BG2[s]);
        for (int i = 0; i < 6; i++) {
            LVCOLUMNW c; ZeroMemory(&c, sizeof c);
            c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM | LVCF_FMT;
            c.pszText = (LPWSTR)colNames[i];
            c.cx = S(i == 0 ? 200 : 80);
            c.iSubItem = i; c.fmt = LVCFMT_LEFT;
            SendMessageW(g.list[s], LVM_INSERTCOLUMNW, (WPARAM)i, (LPARAM)&c);
        }
        SendMessageW(g.tree[s], TVM_SETEXTENDEDSTYLE, 0, TVS_EX_DOUBLEBUFFER);
        SetWindowTheme(g.tree[s], L"Explorer", NULL);
        SetWindowTheme(g.list[s], L"Explorer", NULL);
        if (g.sysImg) {
            SendMessageW(g.tree[s], TVM_SETIMAGELIST, TVSIL_NORMAL, (LPARAM)g.sysImg);
            SendMessageW(g.list[s], LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)g.sysImg);
        }
        g.sortCol[s] = -1; g.sortAsc[s] = TRUE;
    }
    g.btnAnalyze = Mk(L"BUTTON", L"Analyser", WS_TABSTOP | BS_PUSHBUTTON, 0, ID_ANALYZE);
    g.btnRename  = Mk(L"BUTTON", L"Renommer en lot...", WS_TABSTOP | BS_PUSHBUTTON, 0, ID_RENAME);
    g.btnUpdate  = Mk(L"BUTTON", L"\u2699  v" APP_VERSION, WS_TABSTOP | BS_PUSHBUTTON, 0, ID_UPDATE);
    g.lblStatus  = Mk(L"STATIC", L"Choisissez les deux sources (ou glissez-déposez des dossiers / lecteurs dans la fenêtre) puis cliquez sur Analyser.  F2 : renommer.  Clic droit ou double-clic sur une ligne : changer le sens (A \u2192 B, B \u2192 A, Ignorer).", SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, 0, ID_STATUS);
    g.lblSummary = Mk(L"STATIC", L"0 opération(s) sélectionnée(s) - 0 o à copier", SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, 0, ID_SUMMARY);
    g.btnExport  = Mk(L"BUTTON", L"Exporter le rapport", WS_TABSTOP | BS_PUSHBUTTON, 0, ID_EXPORT);
    g.btnSync    = Mk(L"BUTTON", L"Synchroniser la sélection", WS_TABSTOP | BS_PUSHBUTTON, 0, ID_SYNC);
    g.progress   = Mk(PROGRESS_CLASSW, L"", PBS_SMOOTH, 0, ID_PROGRESS);
    ShowWindow(g.progress, SW_HIDE);
    SendMessageW(g.progress, PBM_SETRANGE32, 0, 1000);
    ApplyFonts();
}

/* ---------- memorisation des reglages ---------- */
static void LoadSettings(void) {
    wchar_t b[4096];
    for (int s = 0; s < 2; s++) {
        IniGet(s ? L"SourceB" : L"SourceA", b, 4096);
        if (b[0] && IsDirectory(b)) { SetWindowTextW(g.edit[s], b); RefreshTreeFromEdit(s); }
    }
}

static void SaveSettings(void) {
    wchar_t b[4096];
    for (int s = 0; s < 2; s++) {
        GetWindowTextW(g.edit[s], b, 4096);
        IniSet(s ? L"SourceB" : L"SourceA", b);
    }
}

/* =====================================================================
   MISE A JOUR EN LIGNE
   Source : depot GitHub agentia-GIT/Syn-Duo, branche main, fichier
   version.json (version, exe, sha256_exe, notes). Rien n'est installe
   sans votre accord, et le fichier telecharge est refuse si son SHA-256
   ne correspond pas a celui de version.json.
   ===================================================================== */
#define UPD_BASE  L"https://raw.githubusercontent.com/agentia-GIT/Syn-Duo/main/"
#define UPD_PAGE  L"https://github.com/agentia-GIT/Syn-Duo"

typedef struct { wchar_t ver[32], exe[420], notes[700]; char sha[72]; BOOL avail; } UpdInfo;
static UpdInfo g_upd;
static volatile LONG g_updBusy = 0;

static void ParseVer(const wchar_t *s, int v[4]) {
    v[0] = v[1] = v[2] = v[3] = 0;
    swscanf(s, L"%d.%d.%d.%d", &v[0], &v[1], &v[2], &v[3]);
}
static int CmpVer(const wchar_t *a, const wchar_t *b) {
    int x[4], y[4];
    ParseVer(a, x); ParseVer(b, y);
    for (int i = 0; i < 4; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}

/* valeur texte d'une cle JSON ("cle": "valeur") ; suffisant pour version.json */
static BOOL JsonStr(const char *j, const char *key, char *out, size_t n) {
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(j, pat);
    if (!p) return FALSE;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') return FALSE;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != '"') return FALSE;
    p++;
    size_t k = 0;
    while (*p && *p != '"' && k + 1 < n) {
        if (*p == '\\' && p[1]) {
            p++;
            char c = *p++;
            out[k++] = (c == 'n' || c == 't') ? ' ' : c;
        } else out[k++] = *p++;
    }
    out[k] = 0;
    return TRUE;
}

static BOOL Sha256File(const wchar_t *path, char hex[65]) {
    BOOL ok = FALSE;
    HCRYPTPROV prov = 0; HCRYPTHASH hash = 0;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    if (CryptAcquireContextW(&prov, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) && CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash)) {
        BYTE *buf = xmalloc(65536); DWORD r;
        ok = TRUE;
        while (ReadFile(h, buf, 65536, &r, NULL) && r) { if (!CryptHashData(hash, buf, r, 0)) { ok = FALSE; break; } }
        free(buf);
        if (ok) {
            BYTE d[32]; DWORD dl = 32;
            if (CryptGetHashParam(hash, HP_HASHVAL, d, &dl, 0) && dl == 32) { for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", d[i]); hex[64] = 0; }
            else ok = FALSE;
        }
    }
    if (hash) CryptDestroyHash(hash);
    if (prov) CryptReleaseContext(prov, 0);
    CloseHandle(h);
    return ok;
}

/* lit %APPDATA%\SyncDuo\version.json (telecharge par le thread) */
static BOOL ReadUpdateInfo(void) {
    wchar_t path[MAX_PATH];
    _snwprintf(path, MAX_PATH, L"%s\\version.json", DataDir()); path[MAX_PATH - 1] = 0;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    char *b = xmalloc(16385); DWORD r = 0;
    ReadFile(h, b, 16384, &r, NULL); CloseHandle(h);
    b[r] = 0;
    char ver[40], exe[300], sha[80], notes[900];
    BOOL ok = JsonStr(b, "version", ver, sizeof ver) && JsonStr(b, "exe", exe, sizeof exe) && JsonStr(b, "sha256_exe", sha, sizeof sha);
    if (!JsonStr(b, "notes", notes, sizeof notes)) notes[0] = 0;
    free(b);
    if (!ok || strlen(sha) != 64) return FALSE;
    if (strstr(exe, "://") || strstr(exe, "..") || exe[0] == '/' || exe[0] == '\\') return FALSE;   /* chemin relatif du depot uniquement */
    ZeroMemory(&g_upd, sizeof g_upd);
    MultiByteToWideChar(CP_UTF8, 0, ver, -1, g_upd.ver, 32);
    wchar_t rel[300];
    MultiByteToWideChar(CP_UTF8, 0, exe, -1, rel, 300);
    _snwprintf(g_upd.exe, 420, L"%s%s", UPD_BASE, rel); g_upd.exe[419] = 0;
    MultiByteToWideChar(CP_UTF8, 0, notes, -1, g_upd.notes, 700);
    for (int i = 0; i < 64; i++) g_upd.sha[i] = (char)((sha[i] >= 'A' && sha[i] <= 'Z') ? sha[i] + 32 : sha[i]);
    g_upd.sha[64] = 0;
    return TRUE;
}

static DWORD WINAPI UpdThread(LPVOID p) {
    wchar_t url[200], dst[MAX_PATH];
    _snwprintf(url, 200, UPD_BASE L"version.json?t=%lu", GetTickCount()); url[199] = 0;
    _snwprintf(dst, MAX_PATH, L"%s\\version.json", DataDir()); dst[MAX_PATH - 1] = 0;
    DeleteFileW(dst);
    HRESULT hr = URLDownloadToFileW(NULL, url, dst, 0, NULL);
    PostMessageW(g.hwnd, WM_APP_UPDCHK, SUCCEEDED(hr) ? 1 : 0, (LPARAM)p);
    return 0;
}

static void StartUpdateCheck(BOOL manual) {
    if (InterlockedCompareExchange(&g_updBusy, 1, 0) != 0) return;
    DataDir(); IniPath();                         /* initialises ici, pas dans le thread */
    HANDLE t = CreateThread(NULL, 0, UpdThread, (LPVOID)(INT_PTR)(manual ? 1 : 0), 0, NULL);
    if (t) CloseHandle(t); else InterlockedExchange(&g_updBusy, 0);
    if (manual) SetStatus(L"Recherche d'une mise à jour...");
}

static void GearRefresh(void);
static void InstallUpdate(void) {
    if (g.busy != BUSY_NONE) { MessageBoxW(g.hwnd, L"Terminez d'abord l'opération en cours.", L"SyncDuo", MB_ICONINFORMATION); return; }
    wchar_t self[MAX_PATH], neu[MAX_PATH + 8], old[MAX_PATH + 8], url[500], msg[900];
    GetModuleFileNameW(NULL, self, MAX_PATH);
    _snwprintf(neu, MAX_PATH + 8, L"%s.new", self);
    _snwprintf(old, MAX_PATH + 8, L"%s.old", self);
    _snwprintf(url, 500, L"%s?t=%lu", g_upd.exe, GetTickCount()); url[499] = 0;

    HCURSOR cur = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    SetStatus(L"Téléchargement de la mise à jour...");
    DeleteFileW(neu);
    HRESULT hr = URLDownloadToFileW(NULL, url, neu, 0, NULL);
    SetCursor(cur);
    if (FAILED(hr)) {
        DeleteFileW(neu);
        SetStatus(L"Mise à jour : téléchargement impossible.");
        MessageBoxW(g.hwnd, L"Le téléchargement a échoué (connexion Internet ou dépôt indisponible).\nRéessayez plus tard.", L"Mise à jour", MB_ICONWARNING);
        return;
    }
    /* controles : taille, signature "MZ", SHA-256 identique a version.json */
    BOOL good = FALSE; char got[65] = "";
    {
        HANDLE h = CreateFileW(neu, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD sz = GetFileSize(h, NULL), r = 0; char mz[2] = { 0, 0 };
            ReadFile(h, mz, 2, &r, NULL); CloseHandle(h);
            if (sz > 100000 && sz != INVALID_FILE_SIZE && r == 2 && mz[0] == 'M' && mz[1] == 'Z' && Sha256File(neu, got) && strcmp(got, g_upd.sha) == 0) good = TRUE;
        }
    }
    if (!good) {
        DeleteFileW(neu);
        SetStatus(L"Mise à jour refusée : fichier corrompu.");
        MessageBoxW(g.hwnd, L"Le fichier téléchargé est incomplet ou son empreinte SHA-256 ne correspond pas à celle de version.json.\nLa mise à jour est annulée : rien n'a été modifié.", L"Mise à jour", MB_ICONERROR);
        return;
    }
    /* un exe en cours d'execution peut etre renomme (pas ecrase) : ancien -> .old, nouveau -> nom d'origine */
    DeleteFileW(old);
    if (!MoveFileExW(self, old, 0)) {
        DeleteFileW(neu);
        SetStatus(L"Mise à jour impossible : dossier protégé en écriture.");
        _snwprintf(msg, 900, L"SyncDuo ne peut pas se remplacer dans son dossier actuel (droits insuffisants).\n\nDéplacez SyncDuo.exe dans un dossier modifiable (par exemple Documents), ou téléchargez la nouvelle version à la main :\n%s", UPD_PAGE);
        msg[899] = 0;
        MessageBoxW(g.hwnd, msg, L"Mise à jour", MB_ICONWARNING);
        return;
    }
    if (!MoveFileExW(neu, self, 0)) {
        MoveFileExW(old, self, 0);                 /* retour arriere */
        DeleteFileW(neu);
        MessageBoxW(g.hwnd, L"Le remplacement a échoué ; l'ancienne version a été restaurée.", L"Mise à jour", MB_ICONERROR);
        return;
    }
    g_upd.avail = FALSE;
    GearRefresh();
    _snwprintf(msg, 900, L"SyncDuo %s est installé.\n\nRedémarrer maintenant ?", g_upd.ver); msg[899] = 0;
    if (MessageBoxW(g.hwnd, msg, L"Mise à jour terminée", MB_YESNO | MB_ICONINFORMATION) == IDYES) {
        STARTUPINFOW si; PROCESS_INFORMATION pi;
        ZeroMemory(&si, sizeof si); si.cb = sizeof si; ZeroMemory(&pi, sizeof pi);
        if (CreateProcessW(self, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); DestroyWindow(g.hwnd); return; }
    }
    SetStatus(L"Mise à jour installée : elle sera active au prochain démarrage.");
}

static void PromptInstall(void) {
    wchar_t msg[1400];
    _snwprintf(msg, 1400, L"Une nouvelle version est disponible : %s (vous utilisez la %s).\n\n%s\n\nTélécharger et installer maintenant ?", g_upd.ver, APP_VERSION, g_upd.notes);
    msg[1399] = 0;
    if (MessageBoxW(g.hwnd, msg, L"Mise à jour de SyncDuo", MB_YESNO | MB_ICONQUESTION) == IDYES) InstallUpdate();
}

/* texte du bouton engrenage : version (+ pastille si une mise a jour existe) */
static void GearRefresh(void) {
    wchar_t t[100];
    if (g_upd.avail) _snwprintf(t, 100, L"\u2699  v%s  \u25B2 %s", APP_VERSION, g_upd.ver);
    else _snwprintf(t, 100, L"\u2699  v%s", APP_VERSION);
    t[99] = 0;
    SetWindowTextW(g.btnUpdate, t);
}

/* resultat du thread de verification */
static void OnUpdateChecked(BOOL downloaded, BOOL manual) {
    InterlockedExchange(&g_updBusy, 0);
    if (!downloaded || !ReadUpdateInfo()) {
        if (manual) {
            SetStatus(L"Mise à jour : serveur injoignable.");
            MessageBoxW(g.hwnd, L"Impossible de lire les informations de version (connexion Internet ou dépôt indisponible).", L"Mise à jour", MB_ICONWARNING);
        }
        return;
    }
    g_upd.avail = CmpVer(g_upd.ver, APP_VERSION) > 0;
    if (g_upd.avail) {
        GearRefresh();
        SetStatus(L"Une nouvelle version de SyncDuo est disponible : cliquez sur le bouton de mise à jour.");
        if (manual) PromptInstall();
    } else {
        GearRefresh();
        if (manual) {
            wchar_t m[200]; _snwprintf(m, 200, L"SyncDuo est à jour (version %s).", APP_VERSION); m[199] = 0;
            SetStatus(m);
            MessageBoxW(g.hwnd, m, L"Mise à jour", MB_ICONINFORMATION);
        }
    }
}

/* bouton engrenage : version + mise a jour directe */
enum { GM_UPDATE = 4001, GM_AUTO, GM_PAGE, GM_VER };

static void OnUpdateButton(void) {
    if (g.busy != BUSY_NONE) return;
    HMENU m = CreatePopupMenu();
    wchar_t t[160];
    _snwprintf(t, 160, L"SyncDuo version %s", APP_VERSION); t[159] = 0;
    AppendMenuW(m, MF_STRING | MF_DISABLED, GM_VER, t);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    if (g_upd.avail) {
        _snwprintf(t, 160, L"Mettre à jour maintenant vers la version %s", g_upd.ver); t[159] = 0;
    } else {
        wcscpy(t, L"Rechercher une mise à jour");
    }
    AppendMenuW(m, MF_STRING, GM_UPDATE, t);
    if (g_upd.avail) SetMenuDefaultItem(m, GM_UPDATE, FALSE);
    AppendMenuW(m, MF_STRING | (IniInt(L"AutoUpdate", 1) ? MF_CHECKED : 0), GM_AUTO, L"Vérifier au démarrage");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, GM_PAGE, L"Page du projet (GitHub)...");
    RECT rc; GetWindowRect(g.btnUpdate, &rc);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, rc.left, rc.bottom, 0, g.hwnd, NULL);
    DestroyMenu(m);
    if (cmd == GM_UPDATE) { if (g_upd.avail) PromptInstall(); else StartUpdateCheck(TRUE); }
    else if (cmd == GM_AUTO) IniSetInt(L"AutoUpdate", IniInt(L"AutoUpdate", 1) ? 0 : 1);
    else if (cmd == GM_PAGE) ShellExecuteW(g.hwnd, L"open", UPD_PAGE, NULL, NULL, SW_SHOWNORMAL);
}

/* supprime l'ancienne version laissee par une mise a jour precedente */
static void CleanupOldExe(void) {
    wchar_t self[MAX_PATH], old[MAX_PATH + 8];
    GetModuleFileNameW(NULL, self, MAX_PATH);
    _snwprintf(old, MAX_PATH + 8, L"%s.old", self);
    DeleteFileW(old);
}

/* ---------- procedure principale ---------- */
static int SideOfId(int id) {
    switch (id) {
    case ID_TITLE_A: case ID_HDR_A: case ID_ALL_A: case ID_NONE_A: return 0;
    case ID_TITLE_B: case ID_HDR_B: case ID_ALL_B: case ID_NONE_B: return 1;
    }
    return -1;
}

static LRESULT OnNotify(NMHDR *nm) {
    int id = (int)nm->idFrom;
    if (id == ID_TREE_A || id == ID_TREE_B) {
        if (nm->code == TVN_ITEMEXPANDINGW) {
            NMTREEVIEWW *tv = (NMTREEVIEWW *)nm;
            if (tv->action == TVE_EXPAND) {
                NodeData *nd = (NodeData *)tv->itemNew.lParam;
                if (nd && !nd->loaded) TreePopulate(nm->hwndFrom, tv->itemNew.hItem, nd);
            }
        } else if (nm->code == TVN_DELETEITEMW) {
            NMTREEVIEWW *tv = (NMTREEVIEWW *)nm;
            NodeData *nd = (NodeData *)tv->itemOld.lParam;
            if (nd) { free(nd->path); free(nd); }
        }
        return 0;
    }
    if (id == ID_LIST_A || id == ID_LIST_B) {
        int side = id - ID_LIST_A;
        switch (nm->code) {
        case LVN_GETDISPINFOW: {
            NMLVDISPINFOW *di = (NMLVDISPINFOW *)nm;
            if (di->item.mask & LVIF_TEXT) {
                Row *r = (Row *)di->item.lParam;
                if (!r) r = RowAt(side, di->item.iItem);
                if (r) RowText(r, di->item.iSubItem, di->item.pszText, di->item.cchTextMax);
            }
            return 0;
        }
        case LVN_ITEMCHANGED: {
            NMLISTVIEW *lv = (NMLISTVIEW *)nm;
            if (!g.lvBusy && (lv->uChanged & LVIF_STATE) && ((lv->uNewState ^ lv->uOldState) & LVIS_STATEIMAGEMASK)) {
                Row *r = (lv->iItem >= 0) ? RowAt(side, lv->iItem) : NULL;
                if (r) {
                    r->checked = ((lv->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2;
                    UpdateSummary();
                }
            }
            return 0;
        }
        case LVN_COLUMNCLICK: {
            NMLISTVIEW *lv = (NMLISTVIEW *)nm;
            if (g.sortCol[side] == lv->iSubItem) g.sortAsc[side] = !g.sortAsc[side];
            else { g.sortCol[side] = lv->iSubItem; g.sortAsc[side] = TRUE; }
            LPARAM key = lv->iSubItem | (g.sortAsc[side] ? 0 : 0x100);
            SendMessageW(g.list[side], LVM_SORTITEMS, (WPARAM)key, (LPARAM)LvCompare);
            return 0;
        }
        case NM_CUSTOMDRAW: {
            NMLVCUSTOMDRAW *cd = (NMLVCUSTOMDRAW *)nm;
            switch (cd->nmcd.dwDrawStage) {
            case CDDS_PREPAINT: return CDRF_NOTIFYITEMDRAW;
            case CDDS_ITEMPREPAINT: {
                Row *r = (Row *)cd->nmcd.lItemlParam;
                if (r && r->tone == TONE_NEWER) cd->clrText = RGB(0x1B, 0x6B, 0x2F);
                else if (r && r->tone == TONE_OLDER) cd->clrText = RGB(0xA2, 0x4B, 0x00);
                else return CDRF_DODEFAULT;
                return CDRF_NEWFONT;
            }
            }
            return CDRF_DODEFAULT;
        }
        case LVN_KEYDOWN: {
            NMLVKEYDOWN *kd = (NMLVKEYDOWN *)nm;
            if (kd->wVKey == VK_F2 && g.busy == BUSY_NONE) PostMessageW(g.hwnd, WM_APP_RENAME, 1, 0);
            if (kd->wVKey == L'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {      /* Ctrl+A : tout selectionner */
                LVITEMW all; ZeroMemory(&all, sizeof all);
                all.stateMask = LVIS_SELECTED; all.state = LVIS_SELECTED;
                SendMessageW(g.list[side], LVM_SETITEMSTATE, (WPARAM)-1, (LPARAM)&all);
            }
            return 0;
        }
        case NM_RCLICK:
            ShowRowMenu(side);
            return 0;
        case NM_DBLCLK: {
            NMITEMACTIVATE *ia = (NMITEMACTIVATE *)nm;
            LVHITTESTINFO ht; ZeroMemory(&ht, sizeof ht); ht.pt = ia->ptAction;
            int hit = (int)SendMessageW(g.list[side], LVM_HITTEST, 0, (LPARAM)&ht);
            if (hit >= 0 && !(ht.flags & LVHT_ONITEMSTATEICON)) CycleAction(side, hit);
            return 0;
        }
        }
    }
    return 0;
}

/* ---------- glisser-deposer de dossiers / lecteurs ---------- */
static POINT gDropPt; static BOOL gDropPtValid = FALSE;

static void DropSetSource(int side, const wchar_t *path) {
    wchar_t buf[MAX_PATH * 2];
    wcsncpy(buf, path, MAX_PATH * 2 - 1); buf[MAX_PATH * 2 - 1] = 0;
    if (!IsDirectory(buf)) {                 /* fichier lache : on prend son dossier */
        PathRemoveFileSpecW(buf);
        if (!buf[0] || !IsDirectory(buf)) return;
    }
    SetWindowTextW(g.edit[side], buf);
    RefreshTreeFromEdit(side);
}

static void OnDropFiles(HDROP hd) {
    POINT pt; BOOL inClient = DragQueryPoint(hd, &pt);
    if (gDropPtValid) { pt = gDropPt; gDropPtValid = FALSE; inClient = TRUE; }
    UINT n = DragQueryFileW(hd, 0xFFFFFFFF, NULL, 0);
    if (g.busy != BUSY_NONE) { DragFinish(hd); SetStatus(L"Opération en cours : déposez vos dossiers une fois terminée."); return; }
    if (n >= 1) {
        wchar_t p0[MAX_PATH * 2], p1[MAX_PATH * 2];
        DragQueryFileW(hd, 0, p0, MAX_PATH * 2);
        if (n >= 2) {
            DragQueryFileW(hd, 1, p1, MAX_PATH * 2);
            DropSetSource(0, p0); DropSetSource(1, p1);
            SetStatus(L"Deux sources déposées : A et B. Cliquez sur Analyser.");
        } else {
            RECT rc; GetClientRect(g.hwnd, &rc);
            int side = (!inClient || pt.x < rc.right / 2) ? 0 : 1;
            DropSetSource(side, p0);
            SetStatus(side ? L"Source B définie par glisser-déposer." : L"Source A définie par glisser-déposer.");
        }
    }
    DragFinish(hd);
}

static LRESULT CALLBACK DropSubclass(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref) {
    if (m == WM_DROPFILES) {
        POINT pt; DragQueryPoint((HDROP)w, &pt);
        MapWindowPoints(h, g.hwnd, &pt, 1);
        gDropPt = pt; gDropPtValid = TRUE;
        SendMessageW(g.hwnd, WM_DROPFILES, w, 0);
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

static void EnableDropTargets(void) {
    ChangeWindowMessageFilterEx(g.hwnd, WM_DROPFILES, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(g.hwnd, 0x0049, MSGFLT_ALLOW, NULL);
    DragAcceptFiles(g.hwnd, TRUE);
    HWND kids[] = { g.edit[0], g.edit[1], g.btn[0], g.btn[1], g.tree[0], g.tree[1], g.list[0], g.list[1] };
    for (size_t i = 0; i < sizeof kids / sizeof *kids; i++) {
        if (!kids[i]) continue;
        DragAcceptFiles(kids[i], TRUE);
        SetWindowSubclass(kids[i], DropSubclass, 1, 0);
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        g.hwnd = hwnd;
        CreateControls();
        EnableDropTargets();
        Relayout();
        if (!(g.argc >= 2 && wcscmp(g.argv[1], L"--selftest") == 0)) {
            CleanupOldExe();
            LoadSettings();
            if (IniInt(L"AutoUpdate", 1)) StartUpdateCheck(FALSE);
        }
        return 0;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED && g.progress) Relayout();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        mm->ptMinTrackSize.x = S(980); mm->ptMinTrackSize.y = S(640);
        return 0;
    }
    case WM_DPICHANGED: {
        g.dpi = HIWORD(wp);
        RECT *r = (RECT *)lp;
        SetWindowPos(hwnd, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        CreateFonts(); ApplyFonts(); Relayout();
        return 0;
    }
    case WM_ERASEBKGND: {
        HDC dc = (HDC)wp; RECT rc; GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, g.brFace);
        for (int s = 0; s < 2; s++) {
            FillRect(dc, &g.panel[s], g.brBg[s]);
            HBRUSH st = CreateSolidBrush(STROKE[s]);
            FillRect(dc, &g.stripe[s], st); DeleteObject(st);
            FillRect(dc, &g.hdrRect[s], g.brBg[s]);
        }
        return 1;
    }
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: {
        HDC dc = (HDC)wp; HWND hc = (HWND)lp;
        int id = GetDlgCtrlID(hc);
        int s = SideOfId(id);
        if (s >= 0) {
            SetTextColor(dc, TEXTC[s]); SetBkColor(dc, BG[s]); SetBkMode(dc, TRANSPARENT);
            return (LRESULT)g.brBg[s];
        }
        SetBkColor(dc, GetSysColor(COLOR_BTNFACE));
        if (id == ID_STATUS) SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
        else if (id == ID_SUMMARY) SetTextColor(dc, g.summaryRed ? RGB(0xB2, 0x22, 0x22) : GetSysColor(COLOR_WINDOWTEXT));
        else SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        return (LRESULT)g.brFace;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == ID_BTN_A || id == ID_BTN_B) {
            if (code == BN_CLICKED && g.busy == BUSY_NONE) {
                int s = id - ID_BTN_A;
                wchar_t path[MAX_PATH * 2];
                if (PickFolder(hwnd, path, MAX_PATH * 2)) {
                    SetWindowTextW(g.edit[s], path);
                    RefreshTreeFromEdit(s);
                }
            }
        } else if ((id == ID_EDIT_A || id == ID_EDIT_B) && code == EN_KILLFOCUS) {
            RefreshTreeFromEdit(id - ID_EDIT_A);
        } else if (id == ID_ANALYZE && code == BN_CLICKED) {
            DoAnalyze();
        } else if (id == ID_RENAME && code == BN_CLICKED) {
            DoRename(FALSE);
        } else if (id == ID_UPDATE && code == BN_CLICKED) {
            OnUpdateButton();
        } else if (id == ID_SYNC && code == BN_CLICKED) {
            DoSync();
        } else if (id == ID_EXPORT && code == BN_CLICKED) {
            ExportReport();
        } else if ((id == ID_ALL_A || id == ID_ALL_B) && code == BN_CLICKED) {
            int s = id - ID_ALL_A;
            SetAllChecked(s, TRUE);
        } else if ((id == ID_NONE_A || id == ID_NONE_B) && code == BN_CLICKED) {
            SetAllChecked(id - ID_NONE_A, FALSE);
        } else if (id == IDOK) {
            HWND f = GetFocus();
            if (f == g.edit[0]) RefreshTreeFromEdit(0);
            else if (f == g.edit[1]) RefreshTreeFromEdit(1);
        } else if (id == IDCANCEL) {
            if (g.busy != BUSY_NONE) g.cancel = TRUE;
        }
        return 0;
    }
    case WM_DROPFILES:
        OnDropFiles((HDROP)wp);
        return 0;
    case WM_APP_RENAME:
        DoRename(wp != 0);
        return 0;
    case WM_APP_UPDCHK:
        OnUpdateChecked(wp != 0, lp != 0);
        return 0;
    case WM_NOTIFY:
        return OnNotify((NMHDR *)lp);
    case WM_CLOSE:
        if (g.busy != BUSY_NONE) { g.cancel = TRUE; g.closeReq = TRUE; return 0; }
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (!(g.argc >= 2 && wcscmp(g.argv[1], L"--selftest") == 0)) SaveSettings();   /* l'auto-test ne touche pas aux reglages */
        FreeAnalysis();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ---------- auto-test (utilise par le developpeur : --selftest) ---------- */
static void LogLine(FILE *f, const wchar_t *fmt, ...) {
    wchar_t buf[2048];
    va_list ap; va_start(ap, fmt);
    _vsnwprintf(buf, 2048, fmt, ap);
    va_end(ap);
    buf[2047] = 0;
    int n = WideCharToMultiByte(CP_UTF8, 0, buf, -1, NULL, 0, NULL, NULL);
    char *b = xmalloc(n + 2);
    WideCharToMultiByte(CP_UTF8, 0, buf, -1, b, n, NULL, NULL);
    fputs(b, f); fputs("\n", f); fflush(f);
    free(b);
}

static void SaveWindowBmp(const wchar_t *path) {
    RECT rc; GetClientRect(g.hwnd, &rc);
    HDC wdc = GetDC(g.hwnd);
    HDC mdc = CreateCompatibleDC(wdc);
    BITMAPINFO bi; ZeroMemory(&bi, sizeof bi);
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = rc.right; bi.bmiHeader.biHeight = -rc.bottom;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HBITMAP bmp = CreateDIBSection(wdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    HGDIOBJ old = SelectObject(mdc, bmp);
    FillRect(mdc, &rc, g.brFace);
    SendMessageW(g.hwnd, WM_PRINT, (WPARAM)mdc, PRF_CLIENT | PRF_CHILDREN | PRF_ERASEBKGND);
    /* certains controles ne repondent pas a WM_PRINT : on les redessine un par un */
    HWND kids[] = { g.tree[0], g.tree[1], g.list[0], g.list[1] };
    for (int i = 0; i < 4; i++) {
        RECT r; GetWindowRect(kids[i], &r);
        POINT p = { r.left, r.top }; ScreenToClient(g.hwnd, &p);
        int ox = 0;
        POINT org; GetViewportOrgEx(mdc, &org);
        SetViewportOrgEx(mdc, p.x, p.y, NULL);
        SendMessageW(kids[i], WM_PRINT, (WPARAM)mdc, PRF_CLIENT | PRF_NONCLIENT | PRF_CHILDREN | PRF_ERASEBKGND);
        SetViewportOrgEx(mdc, org.x, org.y, NULL);
        (void)ox;
    }
    BITMAPFILEHEADER bf; ZeroMemory(&bf, sizeof bf);
    DWORD imgSize = (DWORD)(rc.right * rc.bottom * 4);
    bf.bfType = 0x4D42; bf.bfOffBits = sizeof(bf) + sizeof(BITMAPINFOHEADER); bf.bfSize = bf.bfOffBits + imgSize;
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w;
        BITMAPINFOHEADER bh = bi.bmiHeader;
        WriteFile(h, &bf, sizeof bf, &w, NULL);
        WriteFile(h, &bh, sizeof bh, &w, NULL);
        WriteFile(h, bits, imgSize, &w, NULL);
        CloseHandle(h);
    }
    SelectObject(mdc, old); DeleteObject(bmp); DeleteDC(mdc); ReleaseDC(g.hwnd, wdc);
}

static void DumpRows(FILE *f, const wchar_t *tag) {
    LogLine(f, L"--- %s ---", tag);
    for (int s = 0; s < 2; s++) {
        for (size_t i = 0; i < g.rows[s].n; i++) {
            const Row *r = g.rows[s].v[i];
            LogLine(f, L"%c | %s | %s | %s | %s", s ? L'B' : L'A', r->e->rel, STATE_TXT[r->state], ACT_TXT[r->action], r->checked ? L"coche" : L"decoche");
        }
    }
}

static void RunSelfTest(void) {
    /* args : --selftest A B log [bmp] */
    if (g.argc < 5) return;
    FILE *f = _wfopen(g.argv[4], L"wb");
    if (!f) return;
    g.noConfirm = TRUE;
    SetWindowTextW(g.edit[0], g.argv[2]);
    SetWindowTextW(g.edit[1], g.argv[3]);
    RefreshTreeFromEdit(0); RefreshTreeFromEdit(1);
    LogLine(f, L"arbre A : %d noeuds, arbre B : %d noeuds", (int)TreeView_GetCount(g.tree[0]), (int)TreeView_GetCount(g.tree[1]));
    {   /* test glisser-deposer : 2 dossiers puis un fichier sur la moitie droite */
        wchar_t sa[MAX_PATH*2], sb[MAX_PATH*2], tmp[MAX_PATH*2];
        wcscpy(sa, g.argv[2]); wcscpy(sb, g.argv[3]);
        SetWindowTextW(g.edit[0], L""); SetWindowTextW(g.edit[1], L"");
        size_t la = wcslen(sa)+1, lb = wcslen(sb)+1;
        HGLOBAL hg = GlobalAlloc(GHND, sizeof(DROPFILES) + (la + lb + 1) * sizeof(wchar_t));
        DROPFILES *df = GlobalLock(hg); df->pFiles = sizeof(DROPFILES); df->fWide = TRUE;
        wchar_t *q = (wchar_t *)((char *)df + sizeof(DROPFILES));
        memcpy(q, sa, la*sizeof(wchar_t)); memcpy(q+la, sb, lb*sizeof(wchar_t));
        GlobalUnlock(hg);
        SendMessageW(g.hwnd, WM_DROPFILES, (WPARAM)hg, 0);
        GetWindowTextW(g.edit[0], tmp, MAX_PATH*2); LogLine(f, L"drop 2 dossiers -> A=%s", tmp);
        GetWindowTextW(g.edit[1], tmp, MAX_PATH*2); LogLine(f, L"drop 2 dossiers -> B=%s", tmp);
        LogLine(f, L"drop : arbres %d / %d noeuds", (int)TreeView_GetCount(g.tree[0]), (int)TreeView_GetCount(g.tree[1]));
        /* un seul element, un fichier, depose a droite -> dossier parent en B */
        wchar_t fp[MAX_PATH*2]; _snwprintf(fp, MAX_PATH*2, L"%s\\__droptest.txt", sb);
        HANDLE hf = CreateFileW(fp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); if (hf != INVALID_HANDLE_VALUE) CloseHandle(hf);
        SetWindowTextW(g.edit[1], L"");
        size_t lf = wcslen(fp)+1;
        hg = GlobalAlloc(GHND, sizeof(DROPFILES) + (lf + 1) * sizeof(wchar_t));
        df = GlobalLock(hg); df->pFiles = sizeof(DROPFILES); df->fWide = TRUE; df->pt.x = 5000; df->pt.y = 100; df->fNC = FALSE;
        memcpy((char *)df + sizeof(DROPFILES), fp, lf*sizeof(wchar_t)); GlobalUnlock(hg);
        SendMessageW(g.hwnd, WM_DROPFILES, (WPARAM)hg, 0);
        DeleteFileW(fp);
        GetWindowTextW(g.edit[1], tmp, MAX_PATH*2); LogLine(f, L"drop fichier a droite -> B=%s", tmp);
    }
    DoAnalyze();
    {   /* test selection selective : tout decocher, cocher 1 seule case, compter */
        OpSum o0; ComputeOps(&o0, NULL);
        for (int sd = 0; sd < 2; sd++) { int nn = (int)SendMessageW(g.list[sd], LVM_GETITEMCOUNT, 0, 0); for (int i = 0; i < nn; i++) SetCheckState(g.list[sd], i, FALSE); }
        OpSum o1; ComputeOps(&o1, NULL);
        SetCheckState(g.list[0], 0, TRUE);
        SyncCheckedFromLists();
        OpSum o2; ComputeOps(&o2, NULL);
        LogLine(f, L"selection selective : defaut=%d, tout decoche=%d, une case=%d (attendu %d, %d, 1)", o0.count, o1.count, o2.count, o0.count, 0);
        DoAnalyze();
    }
    LogLine(f, L"statut : %s", L"(voir ligne suivante)");
    wchar_t t[512];
    GetWindowTextW(g.lblStatus, t, 512); LogLine(f, L"%s", t);
    GetWindowTextW(g.lblSummary, t, 512); LogLine(f, L"%s", t);
    GetWindowTextW(g.hdr[0], t, 512); LogLine(f, L"%s", t);
    GetWindowTextW(g.hdr[1], t, 512); LogLine(f, L"%s", t);
    LogLine(f, L"lignes liste A : %d, liste B : %d", (int)SendMessageW(g.list[0], LVM_GETITEMCOUNT, 0, 0), (int)SendMessageW(g.list[1], LVM_GETITEMCOUNT, 0, 0));
    /* texte reel des cellules de la 1ere ligne de chaque liste */
    for (int s = 0; s < 2; s++) {
        int n = (int)SendMessageW(g.list[s], LVM_GETITEMCOUNT, 0, 0);
        if (n > 0) {
            for (int c = 0; c < 6; c++) {
                wchar_t cell[256] = L"";
                LVITEMW it; ZeroMemory(&it, sizeof it);
                it.iSubItem = c; it.pszText = cell; it.cchTextMax = 256;
                SendMessageW(g.list[s], LVM_GETITEMTEXTW, 0, (LPARAM)&it);
                LogLine(f, L"liste %c ligne0 col%d = [%s]", s ? L'B' : L'A', c, cell);
            }
        }
    }
    DumpRows(f, L"apres analyse");
    {
        LogLine(f, L"== tests d'actions ==");
        SendMessageW(g.list[0], LVM_SORTITEMS, (WPARAM)(3 | 0x100), (LPARAM)LvCompare);
        Row *r0 = RowAt(0, 0);
        LogLine(f, L"tri par poids decroissant, 1ere ligne A : %s (%llu o)", r0 ? r0->e->rel : L"?", r0 ? r0->e->size : 0ULL);
        SendMessageW(g.list[0], LVM_SORTITEMS, (WPARAM)(0), (LPARAM)LvCompare);
        r0 = RowAt(0, 0);
        LogLine(f, L"tri par nom croissant, 1ere ligne A : %s", r0 ? r0->e->rel : L"?");
        int ia = -1, ib = -1, n;
        n = (int)SendMessageW(g.list[0], LVM_GETITEMCOUNT, 0, 0);
        for (int i = 0; i < n; i++) { Row *r = RowAt(0, i); if (r && _wcsicmp(r->e->rel, L"budget.xlsx") == 0) ia = i; }
        n = (int)SendMessageW(g.list[1], LVM_GETITEMCOUNT, 0, 0);
        for (int i = 0; i < n; i++) { Row *r = RowAt(1, i); if (r && _wcsicmp(r->e->rel, L"budget.xlsx") == 0) ib = i; }
        LogLine(f, L"budget.xlsx : index A=%d, index B=%d", ia, ib);
        if (ia >= 0 && ib >= 0) {
            for (int k = 0; k < 4; k++) {
                CycleAction(0, ia);
                Row *r = RowAt(0, ia);
                LogLine(f, L"double-clic %d -> action=%s coche=%d", k + 1, ACT_TXT[r->action], (int)r->checked);
            }
            g.lvBusy = TRUE; ApplyAction(0, ia, ACT_AB); ApplyAction(1, ib, ACT_BA); g.lvBusy = FALSE; UpdateSummary();
            GetWindowTextW(g.lblSummary, t, 512); LogLine(f, L"conflit simule : %s", t);
            DoSync();
            GetWindowTextW(g.lblStatus, t, 512); LogLine(f, L"synchro avec conflit (doit etre refusee) : %s", t);
            g.lvBusy = TRUE; ApplyAction(1, ib, ACT_AB); g.lvBusy = FALSE; UpdateSummary();
            GetWindowTextW(g.lblSummary, t, 512); LogLine(f, L"meme sens des deux cotes : %s", t);
            g.lvBusy = TRUE; ApplyAction(0, ia, ACT_IGN); ApplyAction(1, ib, ACT_IGN); g.lvBusy = FALSE; UpdateSummary();
            GetWindowTextW(g.lblSummary, t, 512); LogLine(f, L"budget ignore : %s", t);
            g.lvBusy = TRUE; ApplyAction(0, ia, ACT_AB); ApplyAction(1, ib, ACT_AB); g.lvBusy = FALSE;
        }
        wchar_t csv[MAX_PATH * 2]; _snwprintf(csv, MAX_PATH * 2, L"%s.csv", g.argv[4]); csv[MAX_PATH * 2 - 1] = 0;
        LogLine(f, L"export CSV : %s", WriteReport(csv) ? L"ok" : L"ECHEC");
    }
    if (g.argc >= 6 && wcscmp(g.argv[5], L"-") != 0) SaveWindowBmp(g.argv[5]);
    if (g.argc >= 7) { /* pause pour permettre une capture d'ecran externe */
        DWORD until = GetTickCount() + (DWORD)_wtoi(g.argv[6]) * 1000;
        while ((long)(until - GetTickCount()) > 0) { Pump(); Sleep(40); }
    }
    /* coche tout puis synchronise */
    SetAllChecked(0, TRUE);
    SetAllChecked(1, TRUE);
    GetWindowTextW(g.lblSummary, t, 512); LogLine(f, L"tout coche : %s", t);
    DoSync();
    GetWindowTextW(g.lblStatus, t, 512); LogLine(f, L"apres synchro : %s", t);
    DumpRows(f, L"apres synchro");
    fclose(f);
    DestroyWindow(g.hwnd);
}

/* ---------- point d'entree ---------- */
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR cmd, int show) {
    g.hInst = hInst;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    g.argv = CommandLineToArgvW(GetCommandLineW(), &g.argc);
    g.brFace = GetSysColorBrush(COLOR_BTNFACE);
    for (int s = 0; s < 2; s++) g.brBg[s] = CreateSolidBrush(BG[s]);

    HDC sdc = GetDC(NULL);
    g.dpi = GetDeviceCaps(sdc, LOGPIXELSX);
    ReleaseDC(NULL, sdc);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    typedef UINT (WINAPI *PFN_DPI)(void);
    PFN_DPI getDpi = u32 ? (PFN_DPI)GetProcAddress(u32, "GetDpiForSystem") : NULL;
    if (getDpi) { UINT d = getDpi(); if (d) g.dpi = (int)d; }
    if (g.dpi < 96) g.dpi = 96;

    CreateFonts();

    SHFILEINFOW sfi; ZeroMemory(&sfi, sizeof sfi);
    g.sysImg = (HIMAGELIST)SHGetFileInfoW(L"C:\\", FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof sfi, SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
    ZeroMemory(&sfi, sizeof sfi);
    SHGetFileInfoW(L"dossier", FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof sfi, SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
    g.iconFolder = sfi.iIcon;
    ZeroMemory(&sfi, sizeof sfi);
    SHGetFileInfoW(L"dossier", FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof sfi, SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES | SHGFI_OPENICON);
    g.iconFolderOpen = sfi.iIcon;

    WNDCLASSEXW wc; ZeroMemory(&wc, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wc.lpszClassName = L"SyncDuoWnd";
    RegisterClassExW(&wc);

    int w = S(1300), h = S(840);
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    if (w > sw - S(40)) w = sw - S(40);
    if (h > sh - S(60)) h = sh - S(60);
    HWND hwnd = CreateWindowExW(0, L"SyncDuoWnd", APP_TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                (sw - w) / 2, (sh - h) / 2, w, h, NULL, NULL, hInst, NULL);
    if (!hwnd) { MessageBoxW(NULL, L"Impossible de créer la fenêtre.", L"SyncDuo", MB_ICONERROR); return 1; }
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    if (g.argc >= 2 && wcscmp(g.argv[1], L"--selftest") == 0) RunSelfTest();

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    return (int)m.wParam;
}
