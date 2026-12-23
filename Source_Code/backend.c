/*
backend.c  -  AttendX backend (pure C)
*/
#include "backend.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <time.h>
#include <math.h>
#include <direct.h>

#define PI_    3.14159265358979323846
#define MAGIC  0x41545432u

Profile  gP;
LogEntry gLog[MAX_LOG];
int      gNLog = 0;

typedef struct { char usn[32]; unsigned long long hash; } UserRec;

/* password hashing (salted + stretched FNV-1a) 
   Fine for a college project. A real product should use bcrypt/argon2.*/
static unsigned long long hashPw(const char *usn, const char *pw)
{
    unsigned long long h = 1469598103934665603ULL;
    char buf[220]; const char *p; int r;
    snprintf(buf, sizeof buf, "Attendease|%s|%s", usn, pw);
    for (r = 0; r < 5000; r++) {
        for (p = buf; *p; p++) { h ^= (unsigned char)*p; h *= 1099511628211ULL; }
        h ^= (unsigned long long)r;
    }
    return h;
}

// upper-cases, strips spaces, validates. 1 = ok

int normalizeUSN(char *s)
{
    char t[64]; int i, j = 0, n;
    for (i = 0; s[i] && j < 40; i++) {
        if (isspace((unsigned char)s[i])) 
		    continue;
        t[j++] = (char)toupper((unsigned char)s[i]);
    }
    t[j] = 0; n = j;
    if (n < 3 || n > 30) return 0;
    for (i = 0; i < n; i++)
        if (!(isalnum((unsigned char)t[i]) || t[i] == '-' || t[i] == '_')) return 0;
    strcpy(s, t);
    return 1;
}

//default data for a new account
void defaultProfile(Profile *p, const char *usn, const char *name)
{
    static const int st[6] = { 9*60, 10*60, 11*60+15, 12*60+15, 14*60, 15*60 };
    static const int en[6] = { 10*60, 11*60, 12*60+15, 13*60+15, 15*60, 16*60 };
    int i; Date t = today();
    memset(p, 0, sizeof *p);
    strncpy(p->usn, usn, 31);
    strncpy(p->name, name, 63);
    strcpy(p->stream, "Your stream");
    strcpy(p->sem, "Sem 1");
    p->minPct = 75;
    p->start = t;
    p->end = serialToDate(dateToSerial(t) + 120);
    p->radius = 1000;
    p->nSlots = 6; p->nDays = 5;
    for (i = 0; i < 6; i++) { p->slotStart[i] = st[i]; p->slotEnd[i] = en[i]; }
    p->hdrColor = RGBX(84, 70, 190);
    p->bgColor  = RGBX(255, 255, 255);
    strcpy(p->font, "Segoe UI");
    p->fontSize = 11;
    p->colorful = 1;
    p->autoLoc = 1;
}

// accounts
int registerUser(const char *usn, const char *name, const char *pw)
{
    FILE *f; UserRec r;
    _mkdir("data");
    f = fopen("data\\users.dat", "rb");
    if (f) {
        while (fread(&r, sizeof r, 1, f) == 1){
            if (strcmp(r.usn, usn) == 0) { 
			    fclose(f); return 1; 
			}
	    }
        fclose(f);
    }
    memset(&r, 0, sizeof r);
    strncpy(r.usn, usn, 31);
    r.hash = hashPw(usn, pw);
    f = fopen("data\\users.dat", "ab");
    if (!f) return 2;
    fwrite(&r, sizeof r, 1, f);
    fclose(f);
    defaultProfile(&gP, usn, name);
    gNLog = 0;
    return saveUserData() ? 0 : 2;
}

int checkLogin(const char *usn, const char *pw)
{
    FILE *f; UserRec r;
    f = fopen("data\\users.dat", "rb");
    if (!f) {
	  return 0;
    }
    while (fread(&r, sizeof r, 1, f) == 1) {
        if (strcmp(r.usn, usn) == 0) {
            fclose(f);
            return r.hash == hashPw(usn, pw);
        }
    }
    fclose(f);
    return 0;
}

//storage

int saveUserData(void)
{
    char p[128]; FILE *f; unsigned m = MAGIC; int sz = (int)sizeof(Profile);
    _mkdir("data");
    sprintf(p, "data\\%s.dat", gP.usn);
    f = fopen(p, "wb");
    if (!f) return 0;
    fwrite(&m, sizeof m, 1, f);
    fwrite(&sz, sizeof sz, 1, f);
    fwrite(&gP, sizeof gP, 1, f);
    fwrite(&gNLog, sizeof gNLog, 1, f);
    if (gNLog > 0) fwrite(gLog, sizeof(LogEntry), (size_t)gNLog, f);
    fclose(f);
    return 1;
}

int loadUserData(const char *usn)
{
    char p[128]; FILE *f; unsigned m; int sz, n;
    sprintf(p, "data\\%s.dat", usn);
    f = fopen(p, "rb");
    if (!f) return 0;
    if (fread(&m, sizeof m, 1, f) != 1 || m != MAGIC ||
        fread(&sz, sizeof sz, 1, f) != 1 || sz != (int)sizeof(Profile) ||
        fread(&gP, sizeof gP, 1, f) != 1 ||
        fread(&n, sizeof n, 1, f) != 1 || n < 0 || n > MAX_LOG ||
        (n > 0 && fread(gLog, sizeof(LogEntry), (size_t)n, f) != (size_t)n)) {
        fclose(f);
        return 0;
    }
    fclose(f);
    gNLog = n;
    return 1;
}

// dates
long dateToSerial(Date d)
{
    long y = d.y, m = d.m, era, yoe, doy, doe;
    if (m <= 2) y -= 1;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = y - era * 400;
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d.d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

Date serialToDate(long z)
{
    long era, doe, yoe, y, doy, mp; Date r;
    z += 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y   = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp  = (5 * doy + 2) / 153;
    r.d = (int)(doy - (153 * mp + 2) / 5 + 1);
    r.m = (int)(mp < 10 ? mp + 3 : mp - 9);
    r.y = (int)(y + (r.m <= 2));
    return r;
}

static int weekdayOfSerial(long s) { return (int)((((s + 3) % 7) + 7) % 7); }   // Mon=0 
int weekdayOfDate(Date d) { return weekdayOfSerial(dateToSerial(d)); }
int sameDate(Date a, Date b) { return a.y == b.y && a.m == b.m && a.d == b.d; }

Date today(void)
{
    time_t t = time(NULL); struct tm *lt = localtime(&t); Date d;
    d.y = lt->tm_year + 1900; d.m = lt->tm_mon + 1; d.d = lt->tm_mday;
    return d;
}

int nowMinutes(void)
{
    time_t t = time(NULL); struct tm *lt = localtime(&t);
    return lt->tm_hour * 60 + lt->tm_min;
}

void fmtTime(int m, char *b) { sprintf(b, "%02d:%02d", (m / 60) % 24, m % 60); }

int parseTime(const char *s, int *out)
{
    int h, m;
    if (sscanf(s, "%d:%d", &h, &m) != 2) return 0;
    if (h < 0 || h > 23 || m < 0 || m > 59) return 0;
    *out = h * 60 + m;
    return 1;
}

//attendance log
int findLog(Date d, int slot)
{
    int i;
    for (i = 0; i < gNLog; i++)
        if (gLog[i].slot == slot && gLog[i].d == d.d && gLog[i].m == d.m && gLog[i].y == d.y)
            return i;
    return -1;
}

void setStatus(Date d, int slot, char st, int autoM)
{
    int i = findLog(d, slot);
    int wd = weekdayOfDate(d);
    if (st == 0) {                          clear 
        if (i >= 0) gLog[i] = gLog[--gNLog];
        return;
    }
    if (wd >= gP.nDays || slot < 0 || slot >= gP.nSlots || !gP.cell[slot][wd].name[0]) return;
    if (i < 0) {
        if (gNLog >= MAX_LOG) return;
        i = gNLog++;
    }
    gLog[i].y = d.y; gLog[i].m = d.m; gLog[i].d = d.d;
    gLog[i].slot = slot;
    strncpy(gLog[i].subj, gP.cell[slot][wd].name, 31);
    gLog[i].subj[31] = 0;
    gLog[i].lab = gP.cell[slot][wd].lab;
    gLog[i].status = st;
    gLog[i].autoMarked = autoM;
}

//statistics
static int findSubj(SubjStat *s, int n, const char *name, int lab)
{
    int i;
    for (i = 0; i < n; i++)
        if (s[i].lab == lab && _stricmp(s[i].name, name) == 0) return i;
    return -1;
}

static int addSubj(SubjStat *s, int *n, const char *name, int lab)
{
    int i = findSubj(s, *n, name, lab);
    if (i >= 0) return i;
    if (*n >= MAX_SUBJ) return -1;
    memset(&s[*n], 0, sizeof(SubjStat));
    strncpy(s[*n].name, name, 31);
    s[*n].lab = lab;
    return (*n)++;
}

/* Builds one row per distinct (subject, theory/lab).
   scheduled = every matching weekday between start and end
   present/absent/cancelled = from the log
   remaining = future classes (today onwards) that are not logged yet */
int buildStats(SubjStat out[MAX_SUBJ])
{
    int n = 0, i, s, d, wdCount[7] = {0,0,0,0,0,0,0};
    long a = dateToSerial(gP.start), b = dateToSerial(gP.end), ser, from;
    Date dt;

    if (b - a > 800) b = a + 800;            /* safety cap */

    for (s = 0; s < gP.nSlots; s++)
        for (d = 0; d < gP.nDays; d++)
            if (gP.cell[s][d].name[0]) addSubj(out, &n, gP.cell[s][d].name, gP.cell[s][d].lab);

    for (ser = a; ser <= b; ser++) wdCount[weekdayOfSerial(ser)]++;

    for (s = 0; s < gP.nSlots; s++)
        for (d = 0; d < gP.nDays; d++)
            if (gP.cell[s][d].name[0]) {
                i = findSubj(out, n, gP.cell[s][d].name, gP.cell[s][d].lab);
                if (i >= 0) out[i].scheduled += wdCount[d];
            }

    for (i = 0; i < gNLog; i++) {
        int k = addSubj(out, &n, gLog[i].subj, gLog[i].lab);
        if (k < 0) continue;
        if (gLog[i].status == 'P') out[k].present++;
        else if (gLog[i].status == 'A') out[k].absent++;
        else if (gLog[i].status == 'C') out[k].cancelled++;
    }

    from = dateToSerial(today());
    if (from < a) from = a;
    for (ser = from; ser <= b; ser++) {
        d = weekdayOfSerial(ser);
        if (d >= gP.nDays) continue;
        dt = serialToDate(ser);
        for (s = 0; s < gP.nSlots; s++) {
            if (!gP.cell[s][d].name[0]) continue;
            if (findLog(dt, s) >= 0) continue;
            i = findSubj(out, n, gP.cell[s][d].name, gP.cell[s][d].lab);
            if (i >= 0) out[i].remaining++;
        }
    }
    return n;
}

//location
double haversineM(double la1, double lo1, double la2, double lo2)
{
    double R = 6371000.0;
    double p1 = la1 * PI_ / 180.0, p2 = la2 * PI_ / 180.0;
    double dp = (la2 - la1) * PI_ / 180.0, dl = (lo2 - lo1) * PI_ / 180.0;
    double a = sin(dp / 2) * sin(dp / 2) + cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
    return 2.0 * R * atan2(sqrt(a), sqrt(1.0 - a));
}
