#include "server_db.h"
#include <string.h>
#include <strings.h>

ServerRecord g_servers[MAX_SERVERS];
int g_serverCount = 0;

void ServerDb_Clear() {
    g_serverCount = 0;
    memset(g_servers, 0, sizeof(g_servers));
}

static int str_icmp_local(const char* a, const char* b) {
    /* lstrcmpiA هم کار می‌کند؛ این نسخه ساده برای پرهیز از وابستگی اضافه است */
    while (*a && *b) {
        char ca = (*a >= 'a' && *a <= 'z') ? (*a - 32) : *a;
        char cb = (*b >= 'a' && *b <= 'z') ? (*b - 32) : *b;
        if (ca != cb) return (ca < cb) ? -1 : 1;
        a++; b++;
    }
    return (*a == *b) ? 0 : ((*a) ? 1 : -1);
}

BOOL ServerDb_IsDuplicateIP(const char* ip) {
    if (!ip || !ip[0]) return FALSE;
    for (int i = 0; i < g_serverCount; i++) {
        if (g_servers[i].ip1[0] && str_icmp_local(g_servers[i].ip1, ip) == 0) return TRUE;
        if (g_servers[i].ip2[0] && str_icmp_local(g_servers[i].ip2, ip) == 0) return TRUE;
    }
    return FALSE;
}

BOOL ServerDb_IsDuplicateMAC(const char* mac) {
    if (!mac || !mac[0]) return FALSE;
    for (int i = 0; i < g_serverCount; i++) {
        if (g_servers[i].mac1[0] && str_icmp_local(g_servers[i].mac1, mac) == 0) return TRUE;
        if (g_servers[i].mac2[0] && str_icmp_local(g_servers[i].mac2, mac) == 0) return TRUE;
    }
    return FALSE;
}

BOOL ServerDb_IsDuplicateHostname(const char* hostname) {
    if (!hostname || !hostname[0]) return FALSE;
    for (int i = 0; i < g_serverCount; i++) {
        if (str_icmp_local(g_servers[i].hostname, hostname) == 0) return TRUE;
    }
    return FALSE;
}

int ServerDb_Add(const ServerRecord* rec) {
    if (g_serverCount >= MAX_SERVERS) return -1;
    g_servers[g_serverCount] = *rec;
    return g_serverCount++;
}

BOOL ServerDb_FindByHostname(const char* hostname, int* outIndex) {
    for (int i = 0; i < g_serverCount; i++) {
        if (str_icmp_local(g_servers[i].hostname, hostname) == 0) {
            if (outIndex) *outIndex = i;
            return TRUE;
        }
    }
    return FALSE;
}
