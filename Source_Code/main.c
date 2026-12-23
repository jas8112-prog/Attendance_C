/*
   main.c  -  AttendX : Student Attendance Manager
   Pure C + Win32 API (works with Dev-C++ / MinGW)
   Front end: login page, 4 tabs (Timetable, Daily Log, Dashboard, Simulator)
   Back end : backend.c / backend.h
  */
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <wininet.h>
#include <olectl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <math.h>
#include "backend.h"


#ifndef DTS_SHORTDATE
#define DTS_SHORTDATE 0x0000
#endif

#ifndef CLEARTYPE_QUALITY
#define CLEARTYPE_QUALITY 5
#endif

#define WIN_W 1100
#define WIN_H 700
#define WM_LOCRES (WM_APP + 1)
#define NOCLR ((COLORREF)0xFFFFFFFFUL)
#define PH 140                                  /* profile picture size */

//palette 
#define C_BG    RGB(244,246,251)
#define C_CARD  RGB(255,255,255)
#define C_INK   RGB(30,35,60)
#define C_MUTE  RGB(120,128,155)
#define C_PRIM  RGB(84,70,190)
#define C_TOP1  RGB(40,44,110)
#define C_ACC   RGB(0,170,160)
#define C_GOOD  RGB(34,170,98)
#define C_WARN  RGB(238,158,28)
#define C_BAD   RGB(226,70,80)
#define C_GRAY  RGB(140,148,178)

/* ---------- control ids ---------- */
enum {
    ID_USN = 100, ID_PASS, ID_NAME, ID_PASS2, ID_LOGIN, ID_TOGGLE, ID_LOGOUT,
    ID_E1, ID_E2, ID_LAB, ID_APPLY, ID_CLEAR, ID_ADDROW, ID_DELROW, ID_ADDDAY, ID_DELDAY,
    ID_FONT, ID_FSIZE, ID_HDRCLR, ID_BGCLR, ID_COLORFUL, ID_DTSTART, ID_DTEND,
    ID_PRESENT, ID_ABSENT, ID_CANCEL, ID_UNMARK, ID_DAYOFF, ID_LOGDATE,
    ID_LAT, ID_LON, ID_RAD, ID_AUTO, ID_GETLOC, ID_SAVELOC,
    ID_PNAME, ID_PSTREAM, ID_PSEM, ID_PHOTO, ID_SAVEPROF,
    ID_MINPCT, ID_RUN, ID_SUBJCMB, ID_BUNKS, ID_WHATIF
};

enum { ST_LOGIN, ST_MAIN };
enum { G_LOGIN, G_REG, G_TOP, G_T1, G_T2, G_T3, G_T4 };   /* control groups */

typedef struct { HWND h; int grp; } Ctl;
typedef struct { int ok, purpose; double lat, lon; } LocRes;
typedef struct { int held, total, need, maxAtt, bunk; double pct; } Calc;

static const char *DAYN[7]  = { "Mon","Tue","Wed","Thu","Fri","Sat","Sun" };
static const char *TABN[4]  = { "Timetable","Daily Log","Dashboard","Simulator" };

/* ---------- globals ---------- */
static HINSTANCE hInst;
static HWND hMain;
static HFONT fUI, fSm, fBd, fTitle, fBig, fHuge, fTab, fTabB;
static HBRUSH brCard;
static HBITMAP hPhoto = NULL;
static Ctl ctl[128]; static int nctl = 0;

static int state = ST_LOGIN, regMode = 0, tab = 0, initing = 0;
static char loginMsg[160] = "";
static int selRow = -1, selCol = -2;            /* timetable selection */
static Date logDate; static int selSlot = -1, picked = 0;
static SubjStat SS[MAX_SUBJ]; static int nSS = 0;
static char locMsg[200] = "";
static volatile int locBusy = 0;
static DWORD lastFetch = 0; static int fetchedOnce = 0, promptedLoc = 0;
static char simMsg[4][160]; static COLORREF simClr = C_INK; static int simShown = 0;

/*small helpers*/

static int lerp(int a, int b, int t) { return a + (b - a) * t / 255; }
static COLORREF mix(COLORREF a, COLORREF b, int pct)
{
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * pct / 100,
               GetGValue(a) + (GetGValue(b) - GetGValue(a)) * pct / 100,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * pct / 100);
}
static int lum(COLORREF c) { return (GetRValue(c) * 299 + GetGValue(c) * 587 + GetBValue(c) * 114) / 1000; }
static COLORREF contrast(COLORREF c) { return lum(c) > 150 ? C_INK : RGB(255,255,255); }

static void trim(char *s)
{
    int n = (int)strlen(s), i = 0;
    while (n > 0 && isspace((unsigned char)s[n-1])) s[--n] = 0;
    while (s[i] && isspace((unsigned char)s[i])) i++;
    if (i) memmove(s, s + i, strlen(s + i) + 1);
}

static COLORREF hsv(double h, double s, double v)
{
    double c = v * s, x = c * (1 - fabs(fmod(h / 60.0, 2) - 1)), m = v - c, r = 0, g = 0, b = 0;
    switch ((int)(h / 60) % 6) {
        case 0: r = c; g = x; break;  case 1: r = x; g = c; break;
        case 2: g = c; b = x; break;  case 3: g = x; b = c; break;
        case 4: r = x; b = c; break;  default: r = c; b = x; break;
    }
    return RGB((int)((r + m) * 255), (int)((g + m) * 255), (int)((b + m) * 255));
}
/* every subject gets its own stable pastel colour */
static COLORREF subjColor(const char *name, int lab)
{
    unsigned h = 5381; const char *p;
    for (p = name; *p; p++) h = h * 33 + (unsigned)tolower((unsigned char)*p);
    return hsv((double)(h % 360), lab ? 0.42 : 0.26, 0.98);
}

static HFONT mkFont(int px, int bold, const char *face)
{
    return CreateFontA(-px, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_SWISS, face);
}
static void rebuildTabFont(void)
{
    int h = -MulDiv(gP.fontSize, 96, 72);
    if (fTab)  DeleteObject(fTab);
    if (fTabB) DeleteObject(fTabB);
    fTab  = CreateFontA(h, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, gP.font);
    fTabB = CreateFontA(h, 0, 0, 0, FW_BOLD,   0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, gP.font);
}

//drawing primitives 
static void fillRect(HDC dc, int x, int y, int w, int h, COLORREF c)
{
    RECT r; r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    SetBkColor(dc, c);
    ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &r, NULL, 0, NULL);
}
static void rrectP(HDC dc, int x, int y, int w, int h, int r, COLORREF fill, COLORREF line, int lw)
{
    HBRUSH b = (fill == NOCLR) ? (HBRUSH)GetStockObject(NULL_BRUSH) : CreateSolidBrush(fill);
    HPEN p = (line == NOCLR) ? (HPEN)GetStockObject(NULL_PEN) : CreatePen(PS_SOLID, lw, line);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
    RoundRect(dc, x, y, x + w + 1, y + h + 1, r, r);
    SelectObject(dc, ob); SelectObject(dc, op);
    if (fill != NOCLR) DeleteObject(b);
    if (line != NOCLR) DeleteObject(p);
}
static void rrect(HDC dc, int x, int y, int w, int h, int r, COLORREF fill, COLORREF line)
{ rrectP(dc, x, y, w, h, r, fill, line, 1); }

static void circle(HDC dc, int cx, int cy, int r, COLORREF fill, COLORREF line, int lw)
{
    HBRUSH b = (fill == NOCLR) ? (HBRUSH)GetStockObject(NULL_BRUSH) : CreateSolidBrush(fill);
    HPEN p = (line == NOCLR) ? (HPEN)GetStockObject(NULL_PEN) : CreatePen(PS_SOLID, lw, line);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
    Ellipse(dc, cx - r, cy - r, cx + r + 1, cy + r + 1);
    SelectObject(dc, ob); SelectObject(dc, op);
    if (fill != NOCLR) DeleteObject(b);
    if (line != NOCLR) DeleteObject(p);
}
static void tx(HDC dc, HFONT f, COLORREF c, int x, int y, const char *s)
{ SelectObject(dc, f); SetTextColor(dc, c); TextOutA(dc, x, y, s, (int)strlen(s)); }

static void txr(HDC dc, HFONT f, COLORREF c, int x, int y, int w, int h, UINT fmt, const char *s)
{
    RECT r; r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    SelectObject(dc, f); SetTextColor(dc, c); DrawTextA(dc, s, -1, &r, fmt);
}
static void card(HDC dc, int x, int y, int w, int h, const char *title)
{
    rrect(dc, x + 2, y + 4, w, h, 18, RGB(226,230,244), NOCLR);
    rrect(dc, x, y, w, h, 18, C_CARD, RGB(231,234,246));
    if (title) tx(dc, fBd, C_INK, x + 16, y + 12, title);
}
static int chip(HDC dc, int x, int y, const char *s, COLORREF bg, COLORREF fg)
{
    SIZE sz; SelectObject(dc, fSm);
    GetTextExtentPoint32A(dc, s, (int)strlen(s), &sz);
    rrect(dc, x, y, sz.cx + 16, 20, 20, bg, NOCLR);
    tx(dc, fSm, fg, x + 8, y + 2, s);
    return sz.cx + 16;
}
static void bar(HDC dc, int x, int y, int w, int h, double frac, COLORREF c)
{
    int fw;
    if (frac < 0) frac = 0; if (frac > 1) frac = 1;
    rrect(dc, x, y, w, h, h, RGB(228,232,246), NOCLR);
    fw = (int)(w * frac);
    if (fw >= h) rrect(dc, x, y, fw, h, h, c, NOCLR);
}

//data helpers
static Calc calc(const SubjStat *s)
{
    Calc c;
    c.held   = s->present + s->absent;
    c.total  = c.held + s->remaining;             // cancelled classes don't count 
    c.need   = (gP.minPct * c.total + 99) / 100;  //ceil(min% of total) 
    c.maxAtt = s->present + s->remaining;         //best case: attend everything left 
    c.bunk   = c.maxAtt - c.need;                 //classes you can still skip 
    c.pct    = c.held ? s->present * 100.0 / c.held : -1.0;
    return c;
}
static int findSS(const char *name, int lab)
{
    int i;
    for (i = 0; i < nSS; i++)
        if (SS[i].lab == lab && _stricmp(SS[i].name, name) == 0) return i;
    return -1;
}
static void fillSubjCombo(void)
{
    int i, sel = (int)SendDlgItemMessageA(hMain, ID_SUBJCMB, CB_GETCURSEL, 0, 0); char b[64];
    SendDlgItemMessageA(hMain, ID_SUBJCMB, CB_RESETCONTENT, 0, 0);
    for (i = 0; i < nSS; i++) {
        sprintf(b, "%s%s", SS[i].name, SS[i].lab ? " (Lab)" : "");
        SendDlgItemMessageA(hMain, ID_SUBJCMB, CB_ADDSTRING, 0, (LPARAM)b);
    }
    if (sel < 0 || sel >= nSS) sel = 0;
    if (nSS) SendDlgItemMessageA(hMain, ID_SUBJCMB, CB_SETCURSEL, sel, 0);
}
static void recalc(void) { nSS = buildStats(SS); fillSubjCombo(); }
static void refresh(void) { RedrawWindow(hMain, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN); }
static void persist(void) { saveUserData(); recalc(); refresh(); }

static int totalTerm(void) { int i, t = 0; for (i = 0; i < nSS; i++) t += SS[i].scheduled; return t; }

/* which class is running now (or next) on the date being viewed */
static int nowSlot(int *isCur)
{
    Date t = today(); int now = nowMinutes(), s, wd, next = -1;
    *isCur = 0;
    if (!sameDate(t, logDate)) return -1;
    wd = weekdayOfDate(t);
    if (wd >= gP.nDays) return -1;
    for (s = 0; s < gP.nSlots; s++) {
        if (!gP.cell[s][wd].name[0]) continue;
        if (now >= gP.slotStart[s] && now < gP.slotEnd[s]) { *isCur = 1; return s; }
        if (now < gP.slotStart[s] && next < 0) next = s;
    }
    return next;
}
static void refreshSel(void)
{
    int cur;
    if (!picked) selSlot = nowSlot(&cur);
}
static const char *statusText(int li, COLORREF *c)
{
    if (li < 0) { *c = C_GRAY; return ""; }
    switch (gLog[li].status) {
        case 'P': *c = C_GOOD; return gLog[li].autoMarked ? "Present (location)" : "Present";
        case 'A': *c = C_BAD;  return "Absent";
        default:  *c = C_WARN; return "Cancelled";
    }
}

/*
   photo loading (JPG / GIF / BMP) -> 140x140 square bitmap
   */
static HBITMAP loadPhotoBmp(const char *path)
{
    WCHAR wp[300]; IPicture *pic = NULL; HBITMAP src = NULL, out = NULL; int own = 0;
    BITMAP bm; int side, sx, sy; HDC screen, sdc, mdc;

    MultiByteToWideChar(CP_ACP, 0, path, -1, wp, 300);
    if (SUCCEEDED(OleLoadPicturePath(wp, NULL, 0, 0, &IID_IPicture, (void **)&pic)) && pic) {
        OLE_HANDLE h = 0;
        pic->lpVtbl->get_Handle(pic, &h);
        src = (HBITMAP)(UINT_PTR)h;
    } else {
        src = (HBITMAP)LoadImageA(NULL, path, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE);
        own = 1;
    }
    if (!src) return NULL;
    GetObject(src, sizeof bm, &bm);
    side = bm.bmWidth < bm.bmHeight ? bm.bmWidth : bm.bmHeight;
    sx = (bm.bmWidth - side) / 2; sy = (bm.bmHeight - side) / 2;
    screen = GetDC(NULL);
    sdc = CreateCompatibleDC(screen); mdc = CreateCompatibleDC(screen);
    out = CreateCompatibleBitmap(screen, PH, PH);
    SelectObject(sdc, src); SelectObject(mdc, out);
    SetStretchBltMode(mdc, HALFTONE); SetBrushOrgEx(mdc, 0, 0, NULL);
    StretchBlt(mdc, 0, 0, PH, PH, sdc, sx, sy, side, side, SRCCOPY);
    DeleteDC(sdc); DeleteDC(mdc); ReleaseDC(NULL, screen);
    if (pic) pic->lpVtbl->Release(pic);
    else if (own) DeleteObject(src);
    return out;
}

static void drawAvatar(HDC dc, int cx, int cy)
{
    int r = PH / 2;
    if (hPhoto) {
        HDC m = CreateCompatibleDC(dc); HGDIOBJ o = SelectObject(m, hPhoto);
        HRGN rg = CreateEllipticRgn(cx - r, cy - r, cx + r + 1, cy + r + 1);
        SelectClipRgn(dc, rg);
        BitBlt(dc, cx - r, cy - r, PH, PH, m, 0, 0, SRCCOPY);
        SelectClipRgn(dc, NULL);
        DeleteObject(rg); SelectObject(m, o); DeleteDC(m);
        circle(dc, cx, cy, r, NOCLR, C_ACC, 4);
    } else {
        char ini[4] = {0,0,0,0}; int k = 0, i = 0, newW = 1;
        for (i = 0; gP.name[i] && k < 2; i++) {
            if (gP.name[i] == ' ') newW = 1;
            else if (newW) { ini[k++] = (char)toupper((unsigned char)gP.name[i]); newW = 0; }
        }
        if (!k) { ini[0] = '?'; }
        circle(dc, cx, cy, r, C_PRIM, C_ACC, 4);
        txr(dc, fHuge, RGB(255,255,255), cx - r, cy - r, 2 * r, 2 * r, DT_CENTER | DT_VCENTER | DT_SINGLELINE, ini);
    }
}

/* 
   location (IP-based, runs in a worker thread so the UI never freezes)
   */
static DWORD WINAPI locThread(LPVOID p)
{
    LocRes *r = (LocRes *)calloc(1, sizeof(LocRes));
    HINTERNET hi, hu; char buf[256]; DWORD n = 0;
    if (!r) return 0;
    r->purpose = (int)(INT_PTR)p;
    hi = InternetOpenA("AttendX", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (hi) {
        hu = InternetOpenUrlA(hi, "http://ip-api.com/line/?fields=status,lat,lon", NULL, 0,
                              INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 0);
        if (hu) {
            if (InternetReadFile(hu, buf, sizeof buf - 1, &n)) {
                char stt[16]; double la, lo;
                buf[n] = 0;
                if (sscanf(buf, "%15s %lf %lf", stt, &la, &lo) == 3 && strcmp(stt, "success") == 0) {
                    r->ok = 1; r->lat = la; r->lon = lo;
                }
            }
            InternetCloseHandle(hu);
        }
        InternetCloseHandle(hi);
    }
    PostMessageA(hMain, WM_LOCRES, 0, (LPARAM)r);
    return 0;
}
static void startLoc(int purpose)
{
    HANDLE h;
    locBusy = 1;
    h = CreateThread(NULL, 0, locThread, (LPVOID)(INT_PTR)purpose, 0, NULL);
    if (h) CloseHandle(h); else locBusy = 0;
}

/* any class running right now that is still unmarked? */
static int inWindow(int s, int now) { return now >= gP.slotStart[s] && now <= gP.slotEnd[s] + 15; }
static int pendingAuto(void)
{
    Date t = today(); int now = nowMinutes(), s, wd;
    if (dateToSerial(t) < dateToSerial(gP.start) || dateToSerial(t) > dateToSerial(gP.end)) return 0;
    wd = weekdayOfDate(t);
    if (wd >= gP.nDays) return 0;
    for (s = 0; s < gP.nSlots; s++)
        if (gP.cell[s][wd].name[0] && findLog(t, s) < 0 && inWindow(s, now)) return 1;
    return 0;
}
static void autoTick(void)
{
    if (state != ST_MAIN || !gP.hasLoc || !gP.autoLoc || locBusy) return;
    if (!pendingAuto()) return;
    if (fetchedOnce && GetTickCount() - lastFetch < 240000UL) return;   /* at most every 4 min */
    fetchedOnce = 1; lastFetch = GetTickCount();
    startLoc(1);
}

/* 
   control creation / visibility
   */
static HWND mk(int grp, const char *cls, const char *txt, DWORD st, int x, int y, int w, int h, int id)
{
    HWND c = CreateWindowExA(0, cls, txt, WS_CHILD | st, x, y, w, h, hMain, (HMENU)(INT_PTR)id, hInst, NULL);
    SendMessageA(c, WM_SETFONT, (WPARAM)fUI, TRUE);
    ctl[nctl].h = c; ctl[nctl].grp = grp; nctl++;
    return c;
}
#define EDIT_ST   (WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL)
#define BTN       (BS_OWNERDRAW | WS_TABSTOP)

static void editorVis(void)
{
    int on = (selRow >= 0), time = (selCol == -1);
    ShowWindow(GetDlgItem(hMain, ID_E1),    on ? SW_SHOW : SW_HIDE);
    ShowWindow(GetDlgItem(hMain, ID_E2),    (on && time) ? SW_SHOW : SW_HIDE);
    ShowWindow(GetDlgItem(hMain, ID_LAB),   (on && !time) ? SW_SHOW : SW_HIDE);
    ShowWindow(GetDlgItem(hMain, ID_APPLY), on ? SW_SHOW : SW_HIDE);
    ShowWindow(GetDlgItem(hMain, ID_CLEAR), (on && !time) ? SW_SHOW : SW_HIDE);
}
static void applyVis(void)
{
    int i, show;
    for (i = 0; i < nctl; i++) {
        int g = ctl[i].grp;
        if (state == ST_LOGIN) show = (g == G_LOGIN) || (g == G_REG && regMode);
        else                   show = (g == G_TOP) || (g == G_T1 + tab);
        ShowWindow(ctl[i].h, show ? SW_SHOW : SW_HIDE);
    }
    if (state == ST_MAIN && tab == 0) editorVis();
    InvalidateRect(hMain, NULL, FALSE);
}

static void loginGeom(int *yU, int *yN, int *yP, int *yC, int *yB, int *yM, int *yT)
{
    if (regMode) { *yU = 194; *yN = 262; *yP = 330; *yC = 398; *yB = 456; *yM = 508; *yT = 92; }
    else         { *yU = 218; *yN = 0;   *yP = 290; *yC = 0;   *yB = 356; *yM = 412; *yT = 100; }
}
static void layoutLogin(void)
{
    int yU, yN, yP, yC, yB, yM, yT;
    loginGeom(&yU, &yN, &yP, &yC, &yB, &yM, &yT);
    MoveWindow(GetDlgItem(hMain, ID_USN),   600, yU, 420, 30, TRUE);
    MoveWindow(GetDlgItem(hMain, ID_NAME),  600, yN, 420, 30, TRUE);
    MoveWindow(GetDlgItem(hMain, ID_PASS),  600, yP, 420, 30, TRUE);
    MoveWindow(GetDlgItem(hMain, ID_PASS2), 600, yC, 420, 30, TRUE);
    MoveWindow(GetDlgItem(hMain, ID_LOGIN), 600, yB, 420, 44, TRUE);
    SetDlgItemTextA(hMain, ID_LOGIN,  regMode ? "Create account" : "Login");
    SetDlgItemTextA(hMain, ID_TOGGLE, regMode ? "Back to login" : "New here?  Create an account");
}

static void createControls(void)
{
    static const char *fonts[] = { "Segoe UI","Calibri","Arial","Verdana","Georgia","Consolas","Tahoma","Comic Sans MS" };
    int i;
    /* ---- login ---- */
    mk(G_LOGIN, "EDIT", "", EDIT_ST | ES_UPPERCASE, 600, 218, 420, 30, ID_USN);
    mk(G_REG,   "EDIT", "", EDIT_ST, 600, 262, 420, 30, ID_NAME);
    mk(G_LOGIN, "EDIT", "", EDIT_ST | ES_PASSWORD, 600, 290, 420, 30, ID_PASS);
    mk(G_REG,   "EDIT", "", EDIT_ST | ES_PASSWORD, 600, 398, 420, 30, ID_PASS2);
    mk(G_LOGIN, "BUTTON", "Login", BTN, 600, 356, 420, 44, ID_LOGIN);
    mk(G_LOGIN, "BUTTON", "New here?  Create an account", BTN, 600, 560, 420, 34, ID_TOGGLE);
    /* ---- top bar ---- */
    mk(G_TOP, "BUTTON", "Logout", BTN, 984, 16, 92, 32, ID_LOGOUT);

    /* ---- tab 1 : timetable ---- */
    mk(G_T1, "EDIT", "", EDIT_ST, 846, 144, 214, 28, ID_E1);
    mk(G_T1, "EDIT", "", EDIT_ST, 846, 200, 214, 28, ID_E2);
    mk(G_T1, "BUTTON", "Lab session (tracked separately)", BS_AUTOCHECKBOX | WS_TABSTOP, 846, 202, 220, 24, ID_LAB);
    mk(G_T1, "BUTTON", "Apply", BTN, 846, 248, 104, 34, ID_APPLY);
    mk(G_T1, "BUTTON", "Clear", BTN, 958, 248, 102, 34, ID_CLEAR);
    mk(G_T1, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 846, 352, 140, 220, ID_FONT);
    mk(G_T1, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 996, 352, 64, 220, ID_FSIZE);
    mk(G_T1, "BUTTON", "Header colour", BTN, 846, 396, 104, 32, ID_HDRCLR);
    mk(G_T1, "BUTTON", "Cell colour", BTN, 958, 396, 102, 32, ID_BGCLR);
    mk(G_T1, "BUTTON", "Colour-code subjects", BS_AUTOCHECKBOX | WS_TABSTOP, 846, 442, 214, 24, ID_COLORFUL);
    mk(G_T1, "BUTTON", "+ Period", BTN, 846, 560, 104, 32, ID_ADDROW);
    mk(G_T1, "BUTTON", "- Period", BTN, 958, 560, 102, 32, ID_DELROW);
    mk(G_T1, "BUTTON", "+ Day", BTN, 846, 602, 104, 32, ID_ADDDAY);
    mk(G_T1, "BUTTON", "- Day", BTN, 958, 602, 102, 32, ID_DELDAY);
    mk(G_T1, "SysDateTimePick32", "", DTS_SHORTDATE | WS_TABSTOP, 44, 582, 200, 28, ID_DTSTART);
    mk(G_T1, "SysDateTimePick32", "", DTS_SHORTDATE | WS_TABSTOP, 270, 582, 200, 28, ID_DTEND);

    /* ---- tab 2 : daily log ---- */
    mk(G_T2, "SysDateTimePick32", "", DTS_SHORTDATE | WS_TABSTOP, 874, 104, 180, 28, ID_LOGDATE);
    mk(G_T2, "BUTTON", "Present", BTN, 40, 188, 140, 38, ID_PRESENT);
    mk(G_T2, "BUTTON", "Absent", BTN, 190, 188, 140, 38, ID_ABSENT);
    mk(G_T2, "BUTTON", "Cancelled", BTN, 340, 188, 140, 38, ID_CANCEL);
    mk(G_T2, "BUTTON", "Clear", BTN, 490, 188, 100, 38, ID_UNMARK);
    mk(G_T2, "BUTTON", "Whole day off", BTN, 600, 188, 150, 38, ID_DAYOFF);
    mk(G_T2, "EDIT", "", EDIT_ST, 672, 338, 180, 28, ID_LAT);
    mk(G_T2, "EDIT", "", EDIT_ST, 868, 338, 180, 28, ID_LON);
    mk(G_T2, "EDIT", "", EDIT_ST, 672, 398, 120, 28, ID_RAD);
    mk(G_T2, "BUTTON", "Auto-mark present", BS_AUTOCHECKBOX | WS_TABSTOP, 812, 400, 236, 24, ID_AUTO);
    mk(G_T2, "BUTTON", "Use my current location", BTN, 672, 446, 226, 36, ID_GETLOC);
    mk(G_T2, "BUTTON", "Save", BTN, 908, 446, 140, 36, ID_SAVELOC);

    /* ---- tab 3 : dashboard ---- */
    mk(G_T3, "EDIT", "", EDIT_ST, 44, 320, 266, 28, ID_PNAME);
    mk(G_T3, "EDIT", "", EDIT_ST, 44, 376, 266, 28, ID_PSTREAM);
    mk(G_T3, "EDIT", "", EDIT_ST, 44, 432, 266, 28, ID_PSEM);
    mk(G_T3, "BUTTON", "Choose photo...", BTN, 44, 480, 266, 34, ID_PHOTO);
    mk(G_T3, "BUTTON", "Save profile", BTN, 44, 524, 266, 36, ID_SAVEPROF);

    /* ---- tab 4 : simulator ---- */
    mk(G_T4, "EDIT", "", EDIT_ST | ES_NUMBER, 330, 106, 70, 28, ID_MINPCT);
    mk(G_T4, "BUTTON", "Run simulation", BTN, 420, 102, 170, 36, ID_RUN);
    mk(G_T4, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 812, 226, 248, 300, ID_SUBJCMB);
    mk(G_T4, "EDIT", "", EDIT_ST | ES_NUMBER, 812, 290, 90, 28, ID_BUNKS);
    mk(G_T4, "BUTTON", "Simulate", BTN, 916, 286, 144, 36, ID_WHATIF);

    for (i = 0; i < 8; i++) SendDlgItemMessageA(hMain, ID_FONT, CB_ADDSTRING, 0, (LPARAM)fonts[i]);
    for (i = 9; i <= 16; i++) { char b[8]; sprintf(b, "%d", i); SendDlgItemMessageA(hMain, ID_FSIZE, CB_ADDSTRING, 0, (LPARAM)b); }
    SetDlgItemTextA(hMain, ID_BUNKS, "1");
    layoutLogin();
}

/* 
   date-picker helpers
   */
static Date getDtp(int id)
{
    SYSTEMTIME s; Date d;
    memset(&s, 0, sizeof s);
    SendDlgItemMessageA(hMain, id, DTM_GETSYSTEMTIME, 0, (LPARAM)&s);
    d.y = s.wYear; d.m = s.wMonth; d.d = s.wDay;
    return d;
}
static void setDtp(int id, Date d)
{
    SYSTEMTIME s; memset(&s, 0, sizeof s);
    s.wYear = (WORD)d.y; s.wMonth = (WORD)d.m; s.wDay = (WORD)d.d;
    SendDlgItemMessageA(hMain, id, DTM_SETSYSTEMTIME, GDT_VALID, (LPARAM)&s);
}

/* 
   PAINTING
  */
static void gridGeom(int *gx, int *gy, int *tw, int *dw, int *hh, int *rh)
{
    *gx = 36; *gy = 124; *tw = 104; *hh = 34;
    *dw = (766 - 104) / gP.nDays;
    *rh = (504 - 10 - 124 - 34) / gP.nSlots;
    if (*rh > 56) *rh = 56;
}

static void drawLogin(HDC dc)
{
    int x, yU, yN, yP, yC, yB, yM, yT; int tt;
    for (x = 0; x < 520; x += 4) {                       //gradient panel
        tt = x * 255 / 520;
        fillRect(dc, x, 0, 4, WIN_H, RGB(lerp(40, 98, tt), lerp(44, 60, tt), lerp(110, 190, tt)));
    }
    circle(dc, 420, 90, 150, RGB(70,62,160), NOCLR, 1);
    circle(dc, 60, 640, 130, RGB(60,56,150), NOCLR, 1);
    circle(dc, 470, 600, 60, C_ACC, NOCLR, 1);
    tx(dc, fHuge, RGB(255,255,255), 60, 120, "AttendX");
    tx(dc, fTitle, RGB(215,218,250), 62, 176, "Know exactly how many classes you can skip.");
    {
        static const char *pts[4] = {
            "Build your timetable once",
            "Log classes in one tap - or let your location do it",
            "Live attendance for every subject and lab",
            "Simulate bunks before you take them" };
        int i;
        for (i = 0; i < 4; i++) {
            circle(dc, 72, 292 + i * 52, 9, C_ACC, NOCLR, 1);
            tx(dc, fBd, RGB(255,255,255), 96, 282 + i * 52, pts[i]);
        }
    }
    card(dc, 570, 70, 480, 560, NULL);
    loginGeom(&yU, &yN, &yP, &yC, &yB, &yM, &yT);
    tx(dc, fBig, C_INK, 600, yT, regMode ? "Create account" : "Welcome back");
    tx(dc, fUI, C_MUTE, 602, yT + 44, regMode ? "Sign up with your USN / roll number" : "Login with your USN / roll number");
    tx(dc, fBd, C_INK, 600, yU - 22, "USN / Roll number");
    if (regMode) { tx(dc, fBd, C_INK, 600, yN - 22, "Full name");
                   tx(dc, fBd, C_INK, 600, yC - 22, "Confirm password"); }
    tx(dc, fBd, C_INK, 600, yP - 22, regMode ? "Create a password (min 4 characters)" : "Password");
    if (loginMsg[0]) txr(dc, fUI, C_BAD, 600, yM, 420, 44, DT_WORDBREAK, loginMsg);
}

static void drawTop(HDC dc)
{
    int x, i, tt;
    for (x = 0; x < WIN_W; x += 4) {
        tt = x * 255 / WIN_W;
        fillRect(dc, x, 0, 4, 64, RGB(lerp(40, 98, tt), lerp(44, 60, tt), lerp(110, 190, tt)));
    }
    tx(dc, fTitle, RGB(255,255,255), 24, 10, "AttendX");
    tx(dc, fSm, RGB(205,208,245), 26, 36, "Smart attendance planner");
    for (i = 0; i < 4; i++) {
        int bx = 250 + i * 128;
        if (i == tab) {
            rrect(dc, bx, 15, 120, 34, 34, RGB(255,255,255), NOCLR);
            txr(dc, fBd, C_TOP1, bx, 15, 120, 34, DT_CENTER | DT_VCENTER | DT_SINGLELINE, TABN[i]);
        } else
            txr(dc, fBd, RGB(215,218,250), bx, 15, 120, 34, DT_CENTER | DT_VCENTER | DT_SINGLELINE, TABN[i]);
    }
    {
        char b[120]; sprintf(b, "%s  (%s)", gP.name, gP.usn);
        txr(dc, fUI, RGB(235,236,255), 770, 20, 205, 24, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, b);
    }
}

// tab 1

 
static void drawTT(HDC dc)
{
    int gx, gy, tw, dw, hh, rh, i, j; char b[64], t1[16], t2[16];
    COLORREF hc = (COLORREF)gP.hdrColor, bc = (COLORREF)gP.bgColor;

    card(dc, 24, 84, 790, 420, "Weekly timetable");
    tx(dc, fSm, C_MUTE, 190, 90, "Click a cell to edit it - click a time to change the timeslot");
    gridGeom(&gx, &gy, &tw, &dw, &hh, &rh);

    rrect(dc, gx + 2, gy + 2, tw - 4, hh - 4, 10, hc, NOCLR);
    txr(dc, fBd, contrast(hc), gx, gy, tw, hh, DT_CENTER | DT_VCENTER | DT_SINGLELINE, "Time");
    for (j = 0; j < gP.nDays; j++) {
        int x = gx + tw + j * dw;
        rrect(dc, x + 2, gy + 2, dw - 4, hh - 4, 10, hc, NOCLR);
        txr(dc, fBd, contrast(hc), x, gy, dw, hh, DT_CENTER | DT_VCENTER | DT_SINGLELINE, DAYN[j]);
    }
    for (i = 0; i < gP.nSlots; i++) {
        int y = gy + hh + i * rh;
        fmtTime(gP.slotStart[i], t1); fmtTime(gP.slotEnd[i], t2);
        sprintf(b, "%s - %s", t1, t2);
        rrectP(dc, gx + 2, y + 2, tw - 4, rh - 4, 10, RGB(238,241,250),
               (selRow == i && selCol == -1) ? C_ACC : NOCLR, 3);
        txr(dc, fSm, C_INK, gx, y, tw, rh, DT_CENTER | DT_VCENTER | DT_SINGLELINE, b);
        for (j = 0; j < gP.nDays; j++) {
            Cell *c = &gP.cell[i][j]; COLORREF f; int x = gx + tw + j * dw, sel = (selRow == i && selCol == j);
            if (!c->name[0]) f = bc;
            else if (gP.colorful) f = subjColor(c->name, c->lab);
            else f = mix(bc, hc, c->lab ? 32 : 16);
            rrectP(dc, x + 2, y + 2, dw - 4, rh - 4, 10, f, sel ? C_ACC : RGB(226,230,243), sel ? 3 : 1);
            if (c->name[0]) {
                if (c->lab && rh >= 40) {
                    txr(dc, fTabB, contrast(f), x + 4, y + 2, dw - 8, rh * 6 / 10, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, c->name);
                    txr(dc, fSm, contrast(f), x + 4, y + rh * 6 / 10 - 2, dw - 8, rh * 4 / 10, DT_CENTER | DT_TOP | DT_SINGLELINE, "LAB");
                } else {
                    sprintf(b, "%s%s", c->name, c->lab ? " (Lab)" : "");
                    txr(dc, fTabB, contrast(f), x + 4, y, dw - 8, rh, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, b);
                }
            }
        }
    }

    /* editor card */
    card(dc, 830, 84, 246, 216, "Edit selection");
    if (selRow < 0)
        txr(dc, fUI, C_MUTE, 846, 124, 214, 90, DT_WORDBREAK, "Pick a cell in the table to type a subject name, or a time to change the period's start / end.");
    else if (selCol == -1) {
        tx(dc, fSm, C_MUTE, 846, 122, "Start time (HH:MM, 24-hour)");
        tx(dc, fSm, C_MUTE, 846, 178, "End time (HH:MM, 24-hour)");
    } else {
        sprintf(b, "Subject for %s, period %d", DAYN[selCol], selRow + 1);
        tx(dc, fSm, C_MUTE, 846, 122, b);
        tx(dc, fSm, C_MUTE, 846, 178, "Type");
    }
    /* appearance card */
    card(dc, 830, 312, 246, 192, "Appearance");
    tx(dc, fSm, C_MUTE, 846, 334, "Font and size");
    /* table size card */
    card(dc, 830, 516, 246, 174, "Table size");
    sprintf(b, "%d periods x %d days", gP.nSlots, gP.nDays);
    tx(dc, fSm, C_MUTE, 846, 646, b);
    tx(dc, fSm, C_MUTE, 846, 540, "Expand the table downward or sideways");

    /* term card */
    card(dc, 24, 516, 790, 174, "Academic term / semester");
    tx(dc, fSm, C_MUTE, 44, 560, "Starts on");
    tx(dc, fSm, C_MUTE, 270, 560, "Ends on");
    txr(dc, fSm, C_MUTE, 44, 626, 440, 50, DT_WORDBREAK,
        "Classes are counted for every matching weekday between the two dates. Use 'Whole day off' in the Daily Log for holidays.");
    rrect(dc, 520, 548, 272, 124, 16, RGB(240,243,252), NOCLR);
    tx(dc, fSm, C_MUTE, 540, 560, "TOTAL CLASSES IN TERM");
    if (dateToSerial(gP.end) <= dateToSerial(gP.start))
        txr(dc, fUI, C_BAD, 540, 590, 240, 60, DT_WORDBREAK, "End date must be after the start date.");
    else {
        sprintf(b, "%d", totalTerm());
        tx(dc, fHuge, C_PRIM, 540, 584, b);
        sprintf(b, "across %d subject%s / lab%s", nSS, nSS == 1 ? "" : "s", nSS == 1 ? "" : "s");
        tx(dc, fSm, C_MUTE, 540, 640, b);
    }
}

/* ---------------- tab 2 ---------------- */
static void drawLog(HDC dc)
{
    static const char *WD[7] = { "Monday","Tuesday","Wednesday","Thursday","Friday","Saturday","Sunday" };
    int cur, ns = nowSlot(&cur), wd = weekdayOfDate(logDate), s; char b[160], t1[16], t2[16];
    int past = dateToSerial(logDate) < dateToSerial(today());
    int now = nowMinutes();

    card(dc, 24, 84, 1052, 152, NULL);
    sprintf(b, "%s, %02d/%02d/%04d", WD[wd], logDate.d, logDate.m, logDate.y);
    tx(dc, fSm, C_MUTE, 836, 82 + 14, "");
    txr(dc, fSm, C_MUTE, 600, 108, 260, 20, DT_RIGHT, b);
    if (wd >= gP.nDays) {
        tx(dc, fBig, C_INK, 40, 100, "No classes this day");
        tx(dc, fUI, C_MUTE, 42, 148, "Your timetable has no column for this weekday.");
    } else if (selSlot < 0) {
        tx(dc, fBig, C_INK, 40, 100, "No class selected");
        tx(dc, fUI, C_MUTE, 42, 148, "Pick a class from the schedule below.");
    } else {
        Cell *c = &gP.cell[selSlot][wd]; COLORREF sc; int li = findLog(logDate, selSlot);
        const char *lbl = (selSlot == ns) ? (cur ? "CURRENT CLASS" : "NEXT CLASS") : "SELECTED CLASS";
        tx(dc, fSm, C_ACC, 42, 96, lbl);
        tx(dc, fBig, C_INK, 40, 112, c->name);
        fmtTime(gP.slotStart[selSlot], t1); fmtTime(gP.slotEnd[selSlot], t2);
        sprintf(b, "%s - %s   |   %s", t1, t2, c->lab ? "Lab" : "Theory");
        tx(dc, fUI, C_MUTE, 42, 152, b);
        {
            const char *stx = statusText(li, &sc);
            if (li >= 0) chip(dc, 330, 156, stx, sc, RGB(255,255,255));
            else chip(dc, 330, 156, "Not marked yet", RGB(228,232,246), C_MUTE);
        }
    }

    /* schedule list */
    card(dc, 24, 248, 616, 442, "Schedule for the day");
    if (wd >= gP.nDays)
        tx(dc, fUI, C_MUTE, 40, 300, "Nothing scheduled.");
    else
        for (s = 0; s < gP.nSlots; s++) {
            int y = 296 + s * 38; Cell *c = &gP.cell[s][wd]; int li = findLog(logDate, s), sel = (selSlot == s);
            COLORREF sc; const char *stx = statusText(li, &sc);
            rrectP(dc, 40, y, 584, 34, 10, sel ? RGB(230,247,245) : RGB(247,248,252), sel ? C_ACC : NOCLR, 2);
            fmtTime(gP.slotStart[s], t1); fmtTime(gP.slotEnd[s], t2);
            sprintf(b, "%s - %s", t1, t2);
            tx(dc, fSm, C_MUTE, 52, y + 9, b);
            if (!c->name[0]) { tx(dc, fUI, RGB(175,180,200), 170, y + 7, "Free period"); continue; }
            txr(dc, fBd, C_INK, 170, y, 190, 34, DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, c->name);
            if (c->lab) chip(dc, 366, y + 7, "LAB", RGB(255,236,205), RGB(150,90,0));
            if (li >= 0) chip(dc, 440, y + 7, stx, sc, RGB(255,255,255));
            else if (past || (sameDate(logDate, today()) && now >= gP.slotEnd[s]))
                chip(dc, 440, y + 7, "Unmarked", RGB(255,236,205), RGB(150,90,0));
            else chip(dc, 440, y + 7, "Upcoming", RGB(228,232,246), C_MUTE);
        }

    /* location card */
    card(dc, 656, 248, 420, 442, "Location auto-mark");
    if (gP.hasLoc)
        sprintf(b, "Campus point: %.5f, %.5f  (radius %d m)", gP.lat, gP.lon, gP.radius);
    else strcpy(b, "Not set up yet - stand in college and press 'Use my current location'.");
    txr(dc, fSm, gP.hasLoc ? C_GOOD : C_WARN, 672, 280, 388, 40, DT_WORDBREAK, b);
    tx(dc, fSm, C_MUTE, 672, 318, "Latitude");
    tx(dc, fSm, C_MUTE, 868, 318, "Longitude");
    tx(dc, fSm, C_MUTE, 672, 378, "Radius (metres)");
    txr(dc, fSm, C_MUTE, 672, 498, 388, 70, DT_WORDBREAK,
        "While AttendX is running and a class is on, it checks where you are. If you are inside the radius and haven't marked the class, it is marked Present for you. It never marks Absent automatically.");
    if (locMsg[0]) txr(dc, fSm, C_PRIM, 672, 580, 388, 80, DT_WORDBREAK, locMsg);
}

/* ---------------- tab 3 ---------------- */
static void drawDash(HDC dc)
{
    int i, held = 0, pres = 0, below = 0, shown; char b[160];
    card(dc, 24, 84, 306, 606, NULL);
    drawAvatar(dc, 177, 190);
    txr(dc, fBd, C_INK, 34, 266, 286, 22, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS, gP.name);
    sprintf(b, "USN: %s", gP.usn);
    txr(dc, fSm, C_MUTE, 34, 288, 286, 18, DT_CENTER | DT_SINGLELINE, b);
    tx(dc, fSm, C_MUTE, 44, 302 + 0, "");
    tx(dc, fSm, C_MUTE, 44, 302, "Full name");
    tx(dc, fSm, C_MUTE, 44, 358, "Stream / branch");
    tx(dc, fSm, C_MUTE, 44, 414, "Semester / year");
    sprintf(b, "Attendance target: %d%%", gP.minPct);
    chip(dc, 44, 580, b, RGB(230,247,245), C_ACC);

    for (i = 0; i < nSS; i++) {
        Calc c = calc(&SS[i]);
        held += c.held; pres += SS[i].present;
        if (c.held && c.pct < gP.minPct) below++;
    }
    card(dc, 346, 84, 730, 46, NULL);
    if (held) sprintf(b, "Overall attendance  %.1f%%     |     target %d%%     |     %d subject%s below target",
                      pres * 100.0 / held, gP.minPct, below, below == 1 ? "" : "s");
    else      sprintf(b, "No classes logged yet - head to the Daily Log tab to start.");
    txr(dc, fBd, below ? C_BAD : C_INK, 362, 84, 700, 46, DT_VCENTER | DT_SINGLELINE, b);

    shown = nSS > 15 ? 15 : nSS;
    for (i = 0; i < shown; i++) {
        int x = 346 + (i % 3) * 246, y = 142 + (i / 3) * 100; Calc c = calc(&SS[i]);
        COLORREF col = (c.held == 0) ? C_GRAY : (c.pct >= gP.minPct ? C_GOOD : (c.pct >= gP.minPct - 5 ? C_WARN : C_BAD));
        card(dc, x, y, 234, 90, NULL);
        txr(dc, fBd, C_INK, x + 14, y + 8, 140, 22, DT_SINGLELINE | DT_END_ELLIPSIS, SS[i].name);
        chip(dc, x + 14, y + 32, SS[i].lab ? "LAB" : "THEORY",
             SS[i].lab ? RGB(255,236,205) : RGB(226,232,255), SS[i].lab ? RGB(150,90,0) : C_PRIM);
        if (c.held) sprintf(b, "%.0f%%", c.pct); else strcpy(b, "--");
        txr(dc, fBig, col, x + 120, y + 4, 100, 40, DT_RIGHT | DT_SINGLELINE, b);
        bar(dc, x + 14, y + 60, 206, 8, c.held ? c.pct / 100.0 : 0, col);
        sprintf(b, "%d / %d attended%s", SS[i].present, c.held, SS[i].cancelled ? "   (cancelled: " : "");
        if (SS[i].cancelled) sprintf(b + strlen(b), "%d)", SS[i].cancelled);
        tx(dc, fSm, C_MUTE, x + 14, y + 68, b);
    }
    if (nSS > 15) { sprintf(b, "+ %d more subjects", nSS - 15); tx(dc, fSm, C_MUTE, 346, 650, b); }
    if (nSS == 0) txr(dc, fUI, C_MUTE, 346, 160, 700, 40, DT_WORDBREAK, "Add subjects in the Timetable tab and they will appear here with their live percentages.");
}

/* ---------------- tab 4 ---------------- */
static void drawSim(HDC dc)
{
    int i, y, held = 0, left = 0, wd, s, line; char b[160], t1[16];
    card(dc, 24, 84, 1052, 76, NULL);
    tx(dc, fBd, C_INK, 40, 110, "Minimum attendance required (%)");
    for (i = 0; i < nSS; i++) { held += SS[i].present + SS[i].absent; left += SS[i].remaining; }
    sprintf(b, "Term total: %d   |   held so far: %d   |   still to come: %d", totalTerm(), held, left);
    txr(dc, fUI, C_MUTE, 610, 108, 450, 26, DT_RIGHT | DT_SINGLELINE, b);

    card(dc, 24, 172, 770, 518, "Safe-to-bunk analysis");
    fillRect(dc, 40, 212, 738, 26, RGB(238,241,250));
    tx(dc, fSm, C_MUTE, 48, 218, "SUBJECT");   tx(dc, fSm, C_MUTE, 262, 218, "TYPE");
    tx(dc, fSm, C_MUTE, 326, 218, "ATT/HELD"); tx(dc, fSm, C_MUTE, 410, 218, "NOW");
    tx(dc, fSm, C_MUTE, 470, 218, "LEFT");     tx(dc, fSm, C_MUTE, 524, 218, "NEED");
    tx(dc, fSm, C_MUTE, 580, 218, "CAN SKIP"); tx(dc, fSm, C_MUTE, 668, 218, "VERDICT");
    for (i = 0; i < nSS && i < 17; i++) {
        Calc c = calc(&SS[i]); COLORREF vc; const char *vt;
        y = 242 + i * 26;
        if (i % 2) fillRect(dc, 40, y, 738, 26, RGB(250,251,254));
        if (c.total == 0)      { vt = "No classes"; vc = C_GRAY; }
        else if (c.bunk >= 1)  { vt = "Safe to skip"; vc = C_GOOD; }
        else if (c.bunk == 0)  { vt = "Attend all"; vc = C_WARN; }
        else                   { vt = "At risk"; vc = C_BAD; }
        txr(dc, fBd, C_INK, 48, y, 210, 26, DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, SS[i].name);
        tx(dc, fSm, SS[i].lab ? RGB(150,90,0) : C_PRIM, 262, y + 6, SS[i].lab ? "Lab" : "Theory");
        sprintf(b, "%d/%d", SS[i].present, c.held);      tx(dc, fUI, C_INK, 326, y + 3, b);
        if (c.held) sprintf(b, "%.0f%%", c.pct); else strcpy(b, "--");
        tx(dc, fUI, C_INK, 410, y + 3, b);
        sprintf(b, "%d", SS[i].remaining);               tx(dc, fUI, C_INK, 470, y + 3, b);
        sprintf(b, "%d", c.need);                        tx(dc, fUI, C_INK, 524, y + 3, b);
        if (c.bunk >= 0) sprintf(b, "%d", c.bunk); else strcpy(b, "-");
        tx(dc, fBd, vc, 580, y + 3, b);
        chip(dc, 668, y + 3, vt, vc, RGB(255,255,255));
    }
    if (nSS == 0) tx(dc, fUI, C_MUTE, 48, 250, "Add subjects to your timetable first.");

    card(dc, 808, 172, 268, 518, "What-if simulator");   /* x kept inside window */
    tx(dc, fSm, C_MUTE, 812, 206, "Subject");
    tx(dc, fSm, C_MUTE, 812, 270, "Classes I plan to skip");
    if (simShown)
        for (line = 0; line < 4; line++)
            if (simMsg[line][0])
                txr(dc, line == 3 ? fBd : fUI, line == 3 ? simClr : C_INK, 822, 336 + line * 32, 240, 56, DT_WORDBREAK, simMsg[line]);
    tx(dc, fBd, C_INK, 822, 470, "Today's classes");
    wd = weekdayOfDate(today());
    y = 496;
    if (wd < gP.nDays)
        for (s = 0; s < gP.nSlots; s++) {
            Cell *c = &gP.cell[s][wd]; int k; Calc cc; COLORREF col; const char *tag;
            if (!c->name[0]) continue;
            k = findSS(c->name, c->lab);
            if (k < 0) continue;
            cc = calc(&SS[k]);
            if (cc.bunk >= 1) { col = C_GOOD; tag = "skip ok"; }
            else if (cc.bunk == 0) { col = C_WARN; tag = "attend"; }
            else { col = C_BAD; tag = "attend!"; }
            fmtTime(gP.slotStart[s], t1);
            circle(dc, 832, y + 10, 5, col, NOCLR, 1);
            sprintf(b, "%s  %s", t1, c->name);
            txr(dc, fSm, C_INK, 844, y, 150, 20, DT_SINGLELINE | DT_END_ELLIPSIS, b);
            tx(dc, fSm, col, 1004, y, tag);
            y += 22;
            if (y > 670) break;
        }
    else tx(dc, fSm, C_MUTE, 822, y, "No classes today.");
}

static void paintAll(HDC dc)
{
    fillRect(dc, 0, 0, WIN_W, WIN_H, C_BG);
    SetBkMode(dc, TRANSPARENT);
    if (state == ST_LOGIN) { drawLogin(dc); return; }
    drawTop(dc);
    switch (tab) {
        case 0: drawTT(dc);   break;
        case 1: drawLog(dc);  break;
        case 2: drawDash(dc); break;
        default: drawSim(dc); break;
    }
}

/* owner-draw buttons */
static COLORREF btnClr(int id)
{
    switch (id) {
        case ID_PRESENT: return C_GOOD;
        case ID_ABSENT:  return C_BAD;
        case ID_CANCEL:  return C_WARN;
        case ID_LOGOUT:  return RGB(255,255,255);
        case ID_HDRCLR:  return (COLORREF)gP.hdrColor;
        case ID_BGCLR:   return (COLORREF)gP.bgColor;
        case ID_CLEAR: case ID_UNMARK: case ID_DELROW: case ID_DELDAY: case ID_TOGGLE: case ID_DAYOFF:
            return C_GRAY;
        case ID_GETLOC: case ID_PHOTO: return C_ACC;
        default: return C_PRIM;
    }
}
static void drawButton(DRAWITEMSTRUCT *d)
{
    char t[80]; int id = (int)d->CtlID; COLORREF c = btnClr(id), tc;
    int w = d->rcItem.right - d->rcItem.left, h = d->rcItem.bottom - d->rcItem.top;
    HDC dc = d->hDC;
    GetWindowTextA(d->hwndItem, t, sizeof t);
    fillRect(dc, 0, 0, w, h, id == ID_LOGOUT ? RGB(92,58,182) : (state == ST_LOGIN && id == ID_TOGGLE ? C_CARD : C_CARD));
    if (d->itemState & ODS_SELECTED) c = mix(c, RGB(0,0,0), 18);
    tc = (id == ID_LOGOUT) ? C_TOP1 : contrast(c);
    if (id == ID_LOGOUT) tc = C_TOP1;
    SetBkMode(dc, TRANSPARENT);
    rrect(dc, 0, 0, w - 1, h - 1, 12, c, id == ID_HDRCLR || id == ID_BGCLR ? RGB(200,205,225) : NOCLR);
    txr(dc, fBd, tc, 0, 0, w, h, DT_CENTER | DT_VCENTER | DT_SINGLELINE, t);
}

/* =================================================================
   actions
   ================================================================= */
static void msg(const char *s) { MessageBoxA(hMain, s, "AttendX", MB_ICONINFORMATION); }

static void updateEditor(void)
{
    char b[64];
    if (selRow >= 0 && selCol == -1) {
        fmtTime(gP.slotStart[selRow], b); SetDlgItemTextA(hMain, ID_E1, b);
        fmtTime(gP.slotEnd[selRow], b);   SetDlgItemTextA(hMain, ID_E2, b);
    } else if (selRow >= 0 && selCol >= 0) {
        Cell *c = &gP.cell[selRow][selCol];
        SetDlgItemTextA(hMain, ID_E1, c->name);
        SendDlgItemMessageA(hMain, ID_LAB, BM_SETCHECK, c->lab ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    applyVis();
}

static void enterApp(void)
{
    char b[64];
    initing = 1;
    SetDlgItemTextA(hMain, ID_PASS, ""); SetDlgItemTextA(hMain, ID_PASS2, "");
    loginMsg[0] = 0;
    logDate = today();
    setDtp(ID_DTSTART, gP.start); setDtp(ID_DTEND, gP.end); setDtp(ID_LOGDATE, logDate);
    SetDlgItemTextA(hMain, ID_PNAME, gP.name);
    SetDlgItemTextA(hMain, ID_PSTREAM, gP.stream);
    SetDlgItemTextA(hMain, ID_PSEM, gP.sem);
    sprintf(b, "%d", gP.minPct); SetDlgItemTextA(hMain, ID_MINPCT, b);
    if (gP.hasLoc) {
        sprintf(b, "%.6f", gP.lat); SetDlgItemTextA(hMain, ID_LAT, b);
        sprintf(b, "%.6f", gP.lon); SetDlgItemTextA(hMain, ID_LON, b);
    } else { SetDlgItemTextA(hMain, ID_LAT, ""); SetDlgItemTextA(hMain, ID_LON, ""); }
    sprintf(b, "%d", gP.radius > 0 ? gP.radius : 1000); SetDlgItemTextA(hMain, ID_RAD, b);
    SendDlgItemMessageA(hMain, ID_AUTO, BM_SETCHECK, gP.autoLoc ? BST_CHECKED : BST_UNCHECKED, 0);
    SendDlgItemMessageA(hMain, ID_COLORFUL, BM_SETCHECK, gP.colorful ? BST_CHECKED : BST_UNCHECKED, 0);
    SendDlgItemMessageA(hMain, ID_FONT, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)gP.font);
    sprintf(b, "%d", gP.fontSize); SendDlgItemMessageA(hMain, ID_FSIZE, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)b);
    rebuildTabFont();
    if (hPhoto) { DeleteObject(hPhoto); hPhoto = NULL; }
    if (gP.photo[0]) hPhoto = loadPhotoBmp(gP.photo);
    selRow = -1; selCol = -2; selSlot = -1; picked = 0; tab = 0;
    locMsg[0] = 0; promptedLoc = 0; simShown = 0; fetchedOnce = 0;
    state = ST_MAIN;
    recalc(); refreshSel(); updateEditor();
    SetTimer(hMain, 1, 30000, NULL);
    initing = 0;
    autoTick();
}

static void setLoginMsg(const char *s) { strncpy(loginMsg, s, 159); loginMsg[159] = 0; InvalidateRect(hMain, NULL, FALSE); }

static void doLogin(void)
{
    char usn[64], pw[64], pw2[64], nm[64];
    GetDlgItemTextA(hMain, ID_USN, usn, 64);
    GetDlgItemTextA(hMain, ID_PASS, pw, 64);
    if (!normalizeUSN(usn)) { setLoginMsg("Enter a valid USN / roll number (letters and digits only, 3-30 characters)."); return; }
    if (regMode) {
        int r;
        GetDlgItemTextA(hMain, ID_NAME, nm, 64); trim(nm);
        GetDlgItemTextA(hMain, ID_PASS2, pw2, 64);
        if (!nm[0]) { setLoginMsg("Please enter your full name."); return; }
        if (strlen(pw) < 4) { setLoginMsg("Password must be at least 4 characters."); return; }
        if (strcmp(pw, pw2) != 0) { setLoginMsg("The two passwords do not match."); return; }
        r = registerUser(usn, nm, pw);
        if (r == 1) { setLoginMsg("That USN is already registered. Go back and log in."); return; }
        if (r == 2) { setLoginMsg("Could not save your account (check folder permissions)."); return; }
        regMode = 0; layoutLogin();
        enterApp();
    } else {
        if (!checkLogin(usn, pw)) { setLoginMsg("Wrong USN or password."); return; }
        if (!loadUserData(usn))  { setLoginMsg("Could not load your saved data."); return; }
        enterApp();
    }
}

static void doLogout(void)
{
    saveUserData();
    KillTimer(hMain, 1);
    if (hPhoto) { DeleteObject(hPhoto); hPhoto = NULL; }
    memset(&gP, 0, sizeof gP); gNLog = 0; nSS = 0;
    state = ST_LOGIN; regMode = 0; loginMsg[0] = 0;
    SetDlgItemTextA(hMain, ID_USN, ""); SetDlgItemTextA(hMain, ID_PASS, "");
    layoutLogin(); applyVis();
}

static void applyEdit(void)
{
    char b1[64], b2[64];
    if (selRow < 0) return;
    GetDlgItemTextA(hMain, ID_E1, b1, 64); trim(b1);
    if (selCol == -1) {
        int a, b;
        GetDlgItemTextA(hMain, ID_E2, b2, 64); trim(b2);
        if (!parseTime(b1, &a) || !parseTime(b2, &b) || b <= a) {
            msg("Enter times as HH:MM (24-hour), with the end after the start."); return;
        }
        gP.slotStart[selRow] = a; gP.slotEnd[selRow] = b;
    } else {
        Cell *c = &gP.cell[selRow][selCol];
        strncpy(c->name, b1, 31); c->name[31] = 0;
        c->lab = (SendDlgItemMessageA(hMain, ID_LAB, BM_GETCHECK, 0, 0) == BST_CHECKED);
        if (!c->name[0]) c->lab = 0;
    }
    persist();
}

static void pickColor(unsigned long *c)
{
    CHOOSECOLORA cc; static COLORREF cust[16];
    memset(&cc, 0, sizeof cc);
    cc.lStructSize = sizeof cc; cc.hwndOwner = hMain; cc.rgbResult = (COLORREF)*c;
    cc.lpCustColors = cust; cc.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (ChooseColorA(&cc)) { *c = cc.rgbResult; persist(); }
}

static void mark(char st)
{
    int wd = weekdayOfDate(logDate);
    if (selSlot < 0 || wd >= gP.nDays || !gP.cell[selSlot][wd].name[0]) { msg("Select a class from the schedule first."); return; }
    if (dateToSerial(logDate) > dateToSerial(today())) { msg("You can't mark classes in the future."); return; }
    setStatus(logDate, selSlot, st, 0);
    persist();
}

static void dayOff(void)
{
    int s, wd = weekdayOfDate(logDate);
    if (wd >= gP.nDays) return;
    if (dateToSerial(logDate) > dateToSerial(today()) &&
        MessageBoxA(hMain, "Mark a future day as cancelled?", "AttendX", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    for (s = 0; s < gP.nSlots; s++)
        if (gP.cell[s][wd].name[0] && findLog(logDate, s) < 0) setStatus(logDate, s, 'C', 0);
    persist();
}

static void saveLoc(void)
{
    char a[64], b[64], r[64]; double la, lo; int rad;
    GetDlgItemTextA(hMain, ID_LAT, a, 64); GetDlgItemTextA(hMain, ID_LON, b, 64); GetDlgItemTextA(hMain, ID_RAD, r, 64);
    la = atof(a); lo = atof(b); rad = atoi(r);
    if (!a[0] || !b[0] || la < -90 || la > 90 || lo < -180 || lo > 180 || rad < 50 || rad > 20000) {
        msg("Enter a valid latitude, longitude and a radius between 50 and 20000 metres."); return;
    }
    gP.lat = la; gP.lon = lo; gP.radius = rad; gP.hasLoc = 1;
    gP.autoLoc = (SendDlgItemMessageA(hMain, ID_AUTO, BM_GETCHECK, 0, 0) == BST_CHECKED);
    strcpy(locMsg, "Campus location saved.");
    persist();
}

static void whatIf(void)
{
    int i = (int)SendDlgItemMessageA(hMain, ID_SUBJCMB, CB_GETCURSEL, 0, 0), x, ok; char b[32]; Calc c; double fin, best;
    memset(simMsg, 0, sizeof simMsg); simShown = 1;
    if (i < 0 || i >= nSS) { strcpy(simMsg[0], "Add subjects to your timetable first."); refresh(); return; }
    GetDlgItemTextA(hMain, ID_BUNKS, b, 32); x = atoi(b); if (x < 0) x = 0;
    c = calc(&SS[i]);
    if (x > SS[i].remaining) { x = SS[i].remaining; sprintf(simMsg[0], "Only %d class(es) are left, so I used %d.", SS[i].remaining, x); }
    fin  = c.total ? (c.maxAtt - x) * 100.0 / c.total : 0.0;
    best = c.total ? c.maxAtt * 100.0 / c.total : 0.0;
    ok = fin + 1e-9 >= gP.minPct;
    sprintf(simMsg[1], "Skip %d more: you end the term on %.1f%% (target %d%%).", x, fin, gP.minPct);
    sprintf(simMsg[2], "Best you can still reach: %.1f%%.   Max safe skips: %d.", best, c.bunk > 0 ? c.bunk : 0);
    strcpy(simMsg[3], ok ? "SAFE - you stay above the target." : "RISKY - you fall below the target.");
    simClr = ok ? C_GOOD : C_BAD;
    refresh();
}

static void setTab(int t)
{
    tab = t;
    if (t == 1) { logDate = getDtp(ID_LOGDATE); refreshSel(); }
    recalc();
    applyVis();
    if (t == 1 && !gP.hasLoc && !promptedLoc) {
        promptedLoc = 1;
        MessageBoxA(hMain,
            "Set up your campus location so AttendX can mark attendance for you.\n\n"
            "Stand inside your college and press 'Use my current location'.",
            "AttendX - location setup", MB_ICONINFORMATION);
    }
}

/* =================================================================
   window procedure
   ================================================================= */
static LRESULT CALLBACK WndProc(HWND hw, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_CREATE:
        hMain = hw;
        fUI = mkFont(15, 0, "Segoe UI"); fSm = mkFont(13, 0, "Segoe UI"); fBd = mkFont(15, 1, "Segoe UI");
        fTitle = mkFont(22, 1, "Segoe UI"); fBig = mkFont(30, 1, "Segoe UI"); fHuge = mkFont(46, 1, "Segoe UI");
        brCard = CreateSolidBrush(C_CARD);
        memset(&gP, 0, sizeof gP);
        strcpy(gP.font, "Segoe UI"); gP.fontSize = 11;
        createControls();
        applyVis();
        return 0;

    case WM_ERASEBKGND: return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps; HDC hdc = BeginPaint(hw, &ps);
        HDC mdc = CreateCompatibleDC(hdc); HBITMAP bmp = CreateCompatibleBitmap(hdc, WIN_W, WIN_H);
        HGDIOBJ old = SelectObject(mdc, bmp);
        paintAll(mdc);
        BitBlt(hdc, 0, 0, WIN_W, WIN_H, mdc, 0, 0, SRCCOPY);
        SelectObject(mdc, old); DeleteObject(bmp); DeleteDC(mdc);
        EndPaint(hw, &ps);
        return 0;
    }

    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: {
        HDC d = (HDC)wp; SetBkColor(d, C_CARD); SetTextColor(d, C_INK);
        return (LRESULT)brCard;
    }

    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *d = (DRAWITEMSTRUCT *)lp;
        if (d->CtlType == ODT_BUTTON) { drawButton(d); return TRUE; }
        break;
    }

    case WM_LBUTTONDOWN: {
        int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        if (state != ST_MAIN) break;
        if (y < 64) {
            int i;
            for (i = 0; i < 4; i++) if (x >= 250 + i * 128 && x < 370 + i * 128 && y >= 15 && y < 49) { setTab(i); break; }
        } else if (tab == 0) {
            int gx, gy, tw, dw, hh, rh;
            gridGeom(&gx, &gy, &tw, &dw, &hh, &rh);
            if (x >= gx && x < gx + tw + dw * gP.nDays && y >= gy + hh && y < gy + hh + rh * gP.nSlots) {
                selRow = (y - gy - hh) / rh;
                selCol = (x < gx + tw) ? -1 : (x - gx - tw) / dw;
                updateEditor(); refresh();
            }
        } else if (tab == 1) {
            if (x >= 40 && x < 624 && y >= 296) {
                int s = (y - 296) / 38, wd = weekdayOfDate(logDate);
                if (s < gP.nSlots && wd < gP.nDays && gP.cell[s][wd].name[0]) { selSlot = s; picked = 1; InvalidateRect(hw, NULL, FALSE); }
            }
        }
        return 0;
    }

    case WM_NOTIFY: {
        NMHDR *nh = (NMHDR *)lp;
        if (!initing && nh->code == DTN_DATETIMECHANGE) {
            if (nh->idFrom == ID_DTSTART) { gP.start = getDtp(ID_DTSTART); persist(); }
            else if (nh->idFrom == ID_DTEND) { gP.end = getDtp(ID_DTEND); persist(); }
            else if (nh->idFrom == ID_LOGDATE) { logDate = getDtp(ID_LOGDATE); picked = 0; refreshSel(); InvalidateRect(hw, NULL, FALSE); }
        }
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        switch (id) {
        case ID_LOGIN:   doLogin(); break;
        case ID_TOGGLE:  regMode = !regMode; loginMsg[0] = 0; layoutLogin(); applyVis(); break;
        case ID_LOGOUT:  doLogout(); break;
        case ID_APPLY:   applyEdit(); break;
        case ID_CLEAR:
            if (selRow >= 0 && selCol >= 0) { gP.cell[selRow][selCol].name[0] = 0; gP.cell[selRow][selCol].lab = 0; updateEditor(); persist(); }
            break;
        case ID_ADDROW:
            if (gP.nSlots < MAX_SLOTS) {
                int n = gP.nSlots; gP.slotStart[n] = gP.slotEnd[n - 1]; gP.slotEnd[n] = gP.slotStart[n] + 60;
                if (gP.slotEnd[n] > 23 * 60 + 59) { gP.slotStart[n] = 18 * 60; gP.slotEnd[n] = 19 * 60; }
                gP.nSlots++; persist();
            } else msg("Maximum of 10 periods per day.");
            break;
        case ID_DELROW:
            if (gP.nSlots > 1) {
                memset(gP.cell[gP.nSlots - 1], 0, sizeof gP.cell[0]);
                gP.nSlots--; if (selRow >= gP.nSlots) { selRow = -1; selCol = -2; }
                updateEditor(); persist();
            }
            break;
        case ID_ADDDAY:
            if (gP.nDays < MAX_DAYS) { gP.nDays++; persist(); } else msg("Maximum of 7 days.");
            break;
        case ID_DELDAY:
            if (gP.nDays > 1) {
                int s; for (s = 0; s < MAX_SLOTS; s++) memset(&gP.cell[s][gP.nDays - 1], 0, sizeof(Cell));
                gP.nDays--; if (selCol >= gP.nDays) { selRow = -1; selCol = -2; }
                updateEditor(); persist();
            }
            break;
        case ID_FONT:
            if (code == CBN_SELCHANGE) {
                int i = (int)SendDlgItemMessageA(hMain, ID_FONT, CB_GETCURSEL, 0, 0);
                if (i >= 0) { SendDlgItemMessageA(hMain, ID_FONT, CB_GETLBTEXT, i, (LPARAM)gP.font); rebuildTabFont(); persist(); }
            }
            break;
        case ID_FSIZE:
            if (code == CBN_SELCHANGE) {
                char b[16]; int i = (int)SendDlgItemMessageA(hMain, ID_FSIZE, CB_GETCURSEL, 0, 0);
                if (i >= 0) { SendDlgItemMessageA(hMain, ID_FSIZE, CB_GETLBTEXT, i, (LPARAM)b); gP.fontSize = atoi(b); rebuildTabFont(); persist(); }
            }
            break;
        case ID_HDRCLR: pickColor(&gP.hdrColor); break;
        case ID_BGCLR:  pickColor(&gP.bgColor);  break;
        case ID_COLORFUL:
            gP.colorful = (SendDlgItemMessageA(hMain, ID_COLORFUL, BM_GETCHECK, 0, 0) == BST_CHECKED);
            persist(); break;
        case ID_PRESENT: mark('P'); break;
        case ID_ABSENT:  mark('A'); break;
        case ID_CANCEL:  mark('C'); break;
        case ID_UNMARK:  mark(0);   break;
        case ID_DAYOFF:  dayOff();  break;
        case ID_GETLOC:
            if (!locBusy) { strcpy(locMsg, "Reading your location..."); startLoc(0); refresh(); }
            break;
        case ID_SAVELOC: saveLoc(); break;
        case ID_AUTO:
            gP.autoLoc = (SendDlgItemMessageA(hMain, ID_AUTO, BM_GETCHECK, 0, 0) == BST_CHECKED);
            saveUserData(); break;
        case ID_PHOTO: {
            OPENFILENAMEA o; char f[260] = "";
            memset(&o, 0, sizeof o);
            o.lStructSize = sizeof o; o.hwndOwner = hMain;
            o.lpstrFilter = "Pictures (jpg, gif, bmp)\0*.jpg;*.jpeg;*.gif;*.bmp\0All files\0*.*\0";
            o.lpstrFile = f; o.nMaxFile = 260;
            o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameA(&o)) {
                HBITMAP b = loadPhotoBmp(f);
                if (!b) { msg("Could not read that picture. Please use a JPG, GIF or BMP file."); break; }
                if (hPhoto) DeleteObject(hPhoto);
                hPhoto = b; strncpy(gP.photo, f, 259); gP.photo[259] = 0;
                persist();
            }
            break;
        }
        case ID_SAVEPROF: {
            GetDlgItemTextA(hMain, ID_PNAME, gP.name, 64); trim(gP.name);
            GetDlgItemTextA(hMain, ID_PSTREAM, gP.stream, 48); trim(gP.stream);
            GetDlgItemTextA(hMain, ID_PSEM, gP.sem, 24); trim(gP.sem);
            if (!gP.name[0]) strcpy(gP.name, gP.usn);
            persist();
            break;
        }
        case ID_RUN: case ID_WHATIF: {
            char b[16]; int v;
            GetDlgItemTextA(hMain, ID_MINPCT, b, 16); v = atoi(b);
            if (v < 1 || v > 100) { msg("Enter a minimum attendance between 1 and 100."); break; }
            gP.minPct = v; saveUserData(); recalc();
            if (id == ID_WHATIF) whatIf(); else { simShown = 0; refresh(); }
            break;
        }
        }
        return 0;
    }

    case WM_LOCRES: {
        LocRes *r = (LocRes *)lp; locBusy = 0;
        if (!r) return 0;
        if (state == ST_MAIN) {
            if (!r->ok) {
                strcpy(locMsg, "Couldn't read your location. Check your internet connection and try again.");
            } else if (r->purpose == 0) {
                char b[32];
                gP.lat = r->lat; gP.lon = r->lon; gP.hasLoc = 1;
                if (gP.radius < 50) gP.radius = 1000;
                sprintf(b, "%.6f", gP.lat); SetDlgItemTextA(hMain, ID_LAT, b);
                sprintf(b, "%.6f", gP.lon); SetDlgItemTextA(hMain, ID_LON, b);
                sprintf(b, "%d", gP.radius); SetDlgItemTextA(hMain, ID_RAD, b);
                strcpy(locMsg, "Campus point saved from your current location (approximate - see note below).");
                saveUserData();
            } else if (gP.hasLoc) {
                double d = haversineM(gP.lat, gP.lon, r->lat, r->lon);
                Date t = today(); int now = nowMinutes(), s, wd = weekdayOfDate(t), cnt = 0;
                if (d <= gP.radius && wd < gP.nDays)
                    for (s = 0; s < gP.nSlots; s++)
                        if (gP.cell[s][wd].name[0] && findLog(t, s) < 0 && inWindow(s, now)) { setStatus(t, s, 'P', 1); cnt++; }
                if (d <= gP.radius)
                    sprintf(locMsg, "%02d:%02d - you are %.0f m from the campus point: %d class(es) marked present.", now / 60, now % 60, d, cnt);
                else
                    sprintf(locMsg, "%02d:%02d - you appear to be %.0f m away from campus, so nothing was auto-marked.", now / 60, now % 60, d);
                saveUserData(); recalc();
            }
        }
        free(r);
        refresh();
        return 0;
    }

    case WM_TIMER:
        if (state == ST_MAIN) { autoTick(); refreshSel(); InvalidateRect(hw, NULL, FALSE); }
        return 0;

    case WM_CLOSE:
        if (state == ST_MAIN) saveUserData();
        DestroyWindow(hw);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hw, m, wp, lp);
}

/* =================================================================
   entry point
   ================================================================= */
int WINAPI WinMain(HINSTANCE hI, HINSTANCE hPrev, LPSTR cmd, int show)
{
    WNDCLASSA wc; MSG msg; RECT r; INITCOMMONCONTROLSEX icc; HWND hw;
    (void)hPrev; (void)cmd;
    hInst = hI;
    CoInitialize(NULL);
    icc.dwSize = sizeof icc; icc.dwICC = ICC_DATE_CLASSES | ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = WndProc; wc.hInstance = hI;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.lpszClassName = "AttendXWnd";
    RegisterClassA(&wc);

    r.left = 0; r.top = 0; r.right = WIN_W; r.bottom = WIN_H;
    AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE);
    hw = CreateWindowExA(0, "AttendXWnd", "AttendX - Attendance Manager",
                         WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                         CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
                         NULL, NULL, hI, NULL);
    ShowWindow(hw, show); UpdateWindow(hw);

    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && state == ST_LOGIN) {
            SendMessageA(hMain, WM_COMMAND, MAKEWPARAM(ID_LOGIN, 0), 0);
            continue;
        }
        TranslateMessage(&msg); DispatchMessageA(&msg);
    }
    CoUninitialize();
    return (int)msg.wParam;
}
