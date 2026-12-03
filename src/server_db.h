#ifndef SERVER_DB_H
#define SERVER_DB_H

#include <windows.h>

#define MAX_SERVERS 512

/* وضعیت اطلاعات هر رکورد - این سه حالت باید از هم تفکیک بمانند
   (طبق بند 3.3 مستند: Discovered / Expected / Unverified) */
enum RecordOrigin {
    ORIGIN_UNVERIFIED = 0,  /* فقط ساخته‌شده از الگوی نام‌گذاری، هنوز هیچ تایید شبکه‌ای نشده */
    ORIGIN_EXPECTED   = 1,  /* از فایل Host یا دیتابیس وارد شده، اما شبکه تاییدش نکرده */
    ORIGIN_DISCOVERED = 2   /* واقعاً از طریق Ping/ARP/NetBIOS روی شبکه پیدا شده */
};

enum OnlineState {
    ONLINE_UNKNOWN = 0,
    ONLINE_YES     = 1,
    ONLINE_NO      = 2
};

typedef struct {
    char hostname[64];
    char ip1[32];
    char mac1[32];      /* خالی یعنی هنوز کشف نشده - هرگز حدسی پر نمی‌شود */
    char ip2[32];
    char mac2[32];
    char serverType[16]; /* ES / SU / OT / PU */
    char unitLabel[32];  /* مثلا "Gas-1" یا "Steam-2" یا خالی برای ES/SU/OT عمومی */
    char signature[64];  /* دقیقا 61 بایت کافیست (60 کاراکتر + NUL) */
    RecordOrigin origin;
    OnlineState online;
} ServerRecord;

/* استخر سراسری ساده - برای V1 کافی است، بعدا میشه به فایل XML/CSV واقعی وصلش کرد */
extern ServerRecord g_servers[MAX_SERVERS];
extern int g_serverCount;

void ServerDb_Clear();
int  ServerDb_Add(const ServerRecord* rec);   /* برمیگرداند index یا -1 */
BOOL ServerDb_FindByHostname(const char* hostname, int* outIndex);

/* تشخیص تکراری بودن قبل از افزودن (بند 11: مدیریت خطا) */
BOOL ServerDb_IsDuplicateIP(const char* ip);
BOOL ServerDb_IsDuplicateMAC(const char* mac);
BOOL ServerDb_IsDuplicateHostname(const char* hostname);

#endif
