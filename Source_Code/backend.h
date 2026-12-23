/* backend.h  -  AttendX backend (pure C, no Windows GUI code)
   Handles: users/login, file storage, dates, attendance maths */
   

#ifndef BACKEND_H
#define BACKEND_H

#define MAX_SLOTS 10      // max periods per day               
#define MAX_DAYS   7      // Mon..Sun                          
#define MAX_LOG 6000      // max attendance records per user   
#define MAX_SUBJ  40      //max distinct (subject,type) pairs 

#define RGBX(r,g,b) ((unsigned long)((r)|((g)<<8)|((b)<<16)))

typedef struct { int y, m, d; } Date;
typedef struct { char name[32]; int lab; } Cell;      //one timetable cell 

typedef struct {                                       //one attendance record 
    int  y, m, d;
    int  slot;
    char subj[32];
    int  lab;
    char status;        // 'P' present, 'A' absent, 'C' cancelled 
    int  autoMarked;    // 1 = marked by location              
} LogEntry;

typedef struct {
    char usn[32], name[64], stream[48], sem[24], photo[260];
    int  minPct;
    Date start, end;                       // academic term 
    double lat, lon;                       // campus point  
    int  radius, hasLoc, autoLoc;
    int  nSlots, nDays;
    int  slotStart[MAX_SLOTS], slotEnd[MAX_SLOTS];   // minutes after midnight 
    unsigned long hdrColor, bgColor;
    char font[32];
    int  fontSize, colorful;
    Cell cell[MAX_SLOTS][MAX_DAYS];
} Profile;

typedef struct {
    char name[32]; int lab;
    int scheduled;                         // total classes in the whole term 
    int present, absent, cancelled;
    int remaining;                         //future, not yet logged 
} SubjStat;

//the logged-in user's data lives in these globals
extern Profile  gP;
extern LogEntry gLog[MAX_LOG];
extern int      gNLog;

// accounts
int  normalizeUSN(char *usn);                                   // 1 = valid 
int  registerUser(const char *usn, const char *name, const char *pw );  // 0 ok, 1 exists, 2 io error
int  checkLogin(const char *usn, const char *pw );               // 1 = ok  

//storage
void defaultProfile(Profile *p, const char *usn, const char *name);
int  loadUserData(const char *usn);
int  saveUserData(void);

//dates & time 
long dateToSerial(Date d);
Date serialToDate(long s);
int  weekdayOfDate(Date d);                // Mon=0 .. Sun=6
int  sameDate(Date a, Date b);
Date today(void);
int  nowMinutes(void);
void fmtTime(int mins, char *buf);         //"09:30"
int  parseTime(const char *s, int *mins);

//attendance 
int  findLog(Date d, int slot);            // index or -1 
void setStatus(Date d, int slot, char status, int autoMarked);   // status 0 = clear 
int  buildStats(SubjStat out[MAX_SUBJ]);   // returns number of subjects 

//location 
double haversineM(double lat1, double lon1, double lat2, double lon2);

#endif
