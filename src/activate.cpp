#include "activate.h"
#include <stdio.h>

static void WriteLicenseBlock(FILE* f, const ServerRecord* rec) {
    fprintf(f, "HOSTNAME=%s\r\n", rec->hostname);
    fprintf(f, "MAC1=%s\r\n", rec->mac1[0] ? rec->mac1 : "");
    fprintf(f, "MAC2=%s\r\n", rec->mac2[0] ? rec->mac2 : "");
    fprintf(f, "SIGNATURE=%s\r\n", rec->signature);
    fprintf(f, "----\r\n");
}

BOOL Activate_WriteLicenseFile(const char* outputPath,
                                const int* serverIndexes, int count) {
    if (!outputPath || !serverIndexes || count <= 0) return FALSE;

    FILE* f = fopen(outputPath, "wb"); /* باینری تا CRLF خودمان کنترل شود */
    if (!f) return FALSE;

    for (int i = 0; i < count; i++) {
        int idx = serverIndexes[i];
        if (idx < 0 || idx >= g_serverCount) continue;

        const ServerRecord* rec = &g_servers[idx];
        if (!rec->signature[0]) {
            /* سروری که هنوز GENERATE روی آن انجام نشده، نباید در لایسنس بیفتد */
            continue;
        }
        WriteLicenseBlock(f, rec);
    }

    fclose(f);
    return TRUE;
}
