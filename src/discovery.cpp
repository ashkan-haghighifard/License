#include "discovery.h"
#include "server_db.h"
#include <iphlpapi.h>
#include <icmpapi.h>
#include <stdio.h>
#include <string.h>

#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")

/* ---------- ARP Table ---------- */

static MIB_IPNETTABLE* g_arpTable = NULL;

BOOL Discovery_RefreshArpTable() {
    if (g_arpTable) { free(g_arpTable); g_arpTable = NULL; }

    ULONG size = 0;
    GetIpNetTable(NULL, &size, FALSE); /* اولین فراخوانی فقط اندازه لازم را می‌دهد */
    if (size == 0) return FALSE;

    g_arpTable = (MIB_IPNETTABLE*)malloc(size);
    if (!g_arpTable) return FALSE;

    DWORD res = GetIpNetTable(g_arpTable, &size, FALSE);
    if (res != NO_ERROR) {
        free(g_arpTable);
        g_arpTable = NULL;
        return FALSE;
    }
    return TRUE;
}

BOOL Discovery_LookupMacFromArp(const char* ip, char* bufOut, int bufLen) {
    if (!g_arpTable || !ip || !bufOut) return FALSE;

    struct in_addr target;
    target.s_addr = inet_addr(ip);
    if (target.s_addr == INADDR_NONE) return FALSE;

    for (DWORD i = 0; i < g_arpTable->dwNumEntries; i++) {
        MIB_IPNETROW* row = &g_arpTable->table[i];
        if (row->dwAddr == target.s_addr && row->dwPhysAddrLen == 6) {
            _snprintf(bufOut, bufLen, "%02X-%02X-%02X-%02X-%02X-%02X",
                      row->bPhysAddr[0], row->bPhysAddr[1], row->bPhysAddr[2],
                      row->bPhysAddr[3], row->bPhysAddr[4], row->bPhysAddr[5]);
            bufOut[bufLen - 1] = '\0';
            return TRUE;
        }
    }
    return FALSE;
}

/* ---------- Ping (ICMP Echo) ---------- */

BOOL Discovery_PingHost(const char* ip, DWORD timeoutMs) {
    HANDLE hIcmp = IcmpCreateFile();
    if (hIcmp == INVALID_HANDLE_VALUE) return FALSE;

    char sendData[32] = "T2000-Discovery-Probe";
    char replyBuf[sizeof(ICMP_ECHO_REPLY) + sizeof(sendData) + 8];

    DWORD dwAddr = inet_addr(ip);
    if (dwAddr == INADDR_NONE) {
        IcmpCloseHandle(hIcmp);
        return FALSE;
    }

    DWORD ret = IcmpSendEcho(hIcmp, dwAddr, sendData, (WORD)strlen(sendData),
                              NULL, replyBuf, sizeof(replyBuf), timeoutMs);

    IcmpCloseHandle(hIcmp);

    if (ret == 0) return FALSE;
    PICMP_ECHO_REPLY reply = (PICMP_ECHO_REPLY)replyBuf;
    return (reply->Status == IP_SUCCESS);
}

/* ---------- Hostname resolution (DNS + fallback) ---------- */

BOOL Discovery_ResolveHostname(const char* ip, char* bufOut, int bufLen) {
    if (!ip || !bufOut) return FALSE;

    struct in_addr addr;
    addr.s_addr = inet_addr(ip);
    if (addr.s_addr == INADDR_NONE) return FALSE;

    /*
      NOTE: این نسخه از gethostbyaddr استفاده می‌کند که روی اکثر شبکه‌های
      صنعتی به WINS/NetBIOS یا DNS داخلی برمی‌گردد. اگر نیاز به NetBIOS
      خالص (بدون DNS) باشد، باید از Netbios() API مبتنی بر NCB استفاده شود؛
      آن بخش به دلیل پیچیدگی و نیاز به تست مستقیم روی XP واقعی، در این
      نسخه اولیه پیاده نشده و باید جداگانه اضافه و روی سخت‌افزار واقعی
      صحت‌سنجی شود - طبق مستند، چیزی که تایید نشده نباید به عنوان واقعی ثبت شود.
    */
    struct hostent* he = gethostbyaddr((const char*)&addr, sizeof(addr), AF_INET);
    if (!he || !he->h_name) return FALSE;

    strncpy(bufOut, he->h_name, bufLen - 1);
    bufOut[bufLen - 1] = '\0';
    return TRUE;
}

/* ---------- Ping Sweep ---------- */

static DWORD ip_to_u32(const char* ip) {
    return ntohl(inet_addr(ip));
}

static void u32_to_ip(DWORD v, char* out, int outLen) {
    struct in_addr a;
    a.s_addr = htonl(v);
    strncpy(out, inet_ntoa(a), outLen - 1);
    out[outLen - 1] = '\0';
}

int Discovery_PingSweep(const char* startIp, const char* endIp,
                         DWORD timeoutMs, DiscoveryProgressCB pfnProgress,
                         volatile LONG* pauseFlag, volatile LONG* stopFlag) {
    DWORD start = ip_to_u32(startIp);
    DWORD end   = ip_to_u32(endIp);
    if (end < start) { DWORD t = start; start = end; end = t; }

    int total = (int)(end - start + 1);
    if (total <= 0 || total > 65536) return -1; /* محافظت در برابر رنج اشتباه/خیلی بزرگ */

    Discovery_RefreshArpTable();

    int found = 0;
    int done = 0;

    for (DWORD cur = start; cur <= end; cur++, done++) {
        if (stopFlag && *stopFlag) break;
        while (pauseFlag && *pauseFlag) {
            if (stopFlag && *stopFlag) break;
            Sleep(150);
        }
        if (stopFlag && *stopFlag) break;

        char ip[32];
        u32_to_ip(cur, ip, sizeof(ip));

        if (pfnProgress) pfnProgress(ip, done, total);

        BOOL alive = Discovery_PingHost(ip, timeoutMs);

        /* بعد از ping، ARP table را دوباره بخوانیم تا رکورد تازه ایجادشده دیده شود */
        if (alive) Discovery_RefreshArpTable();

        char mac[32] = "";
        Discovery_LookupMacFromArp(ip, mac, sizeof(mac));

        char hostname[64] = "";
        if (alive) Discovery_ResolveHostname(ip, hostname, sizeof(hostname));

        int existing = -1;
        BOOL hasRecord = hostname[0] && ServerDb_FindByHostname(hostname, &existing);

        if (hasRecord) {
            ServerRecord* rec = &g_servers[existing];
            rec->online = alive ? ONLINE_YES : ONLINE_NO;
            if (alive) {
                /* فقط اگر واقعا IP این سرور همین است IP/MAC را به‌روز کن */
                if (strcmp(rec->ip1, ip) == 0 || !rec->ip1[0]) {
                    strncpy(rec->ip1, ip, sizeof(rec->ip1) - 1);
                    if (mac[0]) strncpy(rec->mac1, mac, sizeof(rec->mac1) - 1);
                    rec->origin = ORIGIN_DISCOVERED;
                }
            }
            found++;
        } else if (alive) {
            ServerRecord rec;
            memset(&rec, 0, sizeof(rec));
            strncpy(rec.hostname, hostname[0] ? hostname : ip, sizeof(rec.hostname) - 1);
            strncpy(rec.ip1, ip, sizeof(rec.ip1) - 1);
            if (mac[0]) strncpy(rec.mac1, mac, sizeof(rec.mac1) - 1);
            rec.online = ONLINE_YES;
            rec.origin = ORIGIN_DISCOVERED;
            ServerDb_Add(&rec);
            found++;
        }
        /* اگر alive==FALSE و رکوردی هم از قبل نبود، چیزی اضافه نمی‌شود -
           فقط سیستم‌هایی که قبلا (از Host/Database/Plan) انتظار می‌رفت
           وجود داشته باشند، در صورت عدم پاسخ Offline علامت می‌خورند. */
    }

    return found;
}

/* ---------- Verify Imported Hosts (بدون اسکن کل رنج) ---------- */

int Discovery_VerifyImportedHosts(DWORD timeoutMs, DiscoveryProgressCB pfnProgress,
                                   volatile LONG* pauseFlag, volatile LONG* stopFlag) {
    Discovery_RefreshArpTable();

    int total = g_serverCount;
    int okCount = 0;

    for (int i = 0; i < g_serverCount; i++) {
        if (stopFlag && *stopFlag) break;
        while (pauseFlag && *pauseFlag) {
            if (stopFlag && *stopFlag) break;
            Sleep(150);
        }
        if (stopFlag && *stopFlag) break;

        ServerRecord* rec = &g_servers[i];
        if (rec->origin != ORIGIN_EXPECTED) continue; /* فقط آنهایی که از فایل آمده‌اند */
        if (!rec->ip1[0]) continue;

        if (pfnProgress) pfnProgress(rec->ip1, i, total);

        BOOL alive = Discovery_PingHost(rec->ip1, timeoutMs);
        if (alive) {
            Discovery_RefreshArpTable();
            char mac[32] = "";
            if (Discovery_LookupMacFromArp(rec->ip1, mac, sizeof(mac))) {
                strncpy(rec->mac1, mac, sizeof(rec->mac1) - 1);
            }
            rec->online = ONLINE_YES;
            rec->origin = ORIGIN_DISCOVERED; /* حالا واقعا تایید شد */
            okCount++;
        } else {
            /* همچنان Expected می‌ماند ولی Online=NO -> در UI قرمز نشان داده می‌شود */
            rec->online = ONLINE_NO;
        }
    }
    return okCount;
}

/* ---------- Import CSV (جایگزین ساده‌ی Excel) ---------- */

int Discovery_ImportCsvFile(const char* path) {
    FILE* f = fopen(path, "r");
    if (!f) return -1;

    int count = 0;
    char line[512];
    int lineNo = 0;

    while (fgets(line, sizeof(line), f)) {
        lineNo++;
        char* p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0' || *p == '\r' || *p == '\n' || *p == '#') continue;

        /* هدر احتمالی (ip,hostname) را رد کن */
        if (lineNo == 1 && (strstr(p, "ip") || strstr(p, "IP")) && strstr(p, ",")) continue;

        char ip[32] = "", host[64] = "";
        char* comma1 = strchr(p, ',');
        if (!comma1) continue;
        *comma1 = '\0';
        strncpy(ip, p, sizeof(ip) - 1);

        char* rest = comma1 + 1;
        char* comma2 = strchr(rest, ',');
        if (comma2) *comma2 = '\0';
        /* حذف \r\n و فاصله انتهایی */
        char* end = rest + strlen(rest) - 1;
        while (end > rest && (*end == '\r' || *end == '\n' || *end == ' ')) *end-- = '\0';
        strncpy(host, rest, sizeof(host) - 1);

        if (!ip[0] || !host[0]) continue;
        if (inet_addr(ip) == INADDR_NONE) continue;
        if (ServerDb_IsDuplicateHostname(host)) continue;

        ServerRecord rec;
        memset(&rec, 0, sizeof(rec));
        strncpy(rec.hostname, host, sizeof(rec.hostname) - 1);
        strncpy(rec.ip1, ip, sizeof(rec.ip1) - 1);
        rec.origin = ORIGIN_EXPECTED;
        rec.online = ONLINE_UNKNOWN;

        if (ServerDb_Add(&rec) >= 0) count++;
    }

    fclose(f);
    return count;
}

/* ---------- Import Hosts File ---------- */

int Discovery_ImportHostsFile(const char* path) {
    FILE* f = fopen(path, "r");
    if (!f) return -1;

    int count = 0;
    char line[512];

    while (fgets(line, sizeof(line), f)) {
        /* رد کردن کامنت و خط خالی */
        char* p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\r' || *p == '\n' || *p == '\0') continue;

        char ip[32] = "", host[64] = "", alias[64] = "";
        int n = sscanf(p, "%31s %63s %63s", ip, host, alias);
        if (n < 2) continue;

        /* اعتبارسنجی حداقلی IP */
        if (inet_addr(ip) == INADDR_NONE) continue;

        if (ServerDb_IsDuplicateHostname(host)) continue; /* بند 11: جلوگیری از رکورد تکراری */

        ServerRecord rec;
        memset(&rec, 0, sizeof(rec));
        strncpy(rec.hostname, host, sizeof(rec.hostname) - 1);
        strncpy(rec.ip1, ip, sizeof(rec.ip1) - 1);
        rec.origin = ORIGIN_EXPECTED;  /* از فایل آمده، هنوز شبکه تاییدش نکرده */
        rec.online = ONLINE_UNKNOWN;

        if (ServerDb_Add(&rec) >= 0) count++;
    }

    fclose(f);
    return count;
}
