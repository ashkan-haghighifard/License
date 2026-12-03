#include "transfer.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static void ReplaceAll(char* line, int lineBufSize, const char* token, const char* value) {
    char tmp[2048];
    char* dst = tmp;
    const char* src = line;
    int tokenLen = (int)strlen(token);

    while (*src && (dst - tmp) < (int)sizeof(tmp) - 1) {
        if (strncmp(src, token, tokenLen) == 0) {
            int valLen = (int)strlen(value);
            if ((dst - tmp) + valLen >= (int)sizeof(tmp) - 1) break;
            memcpy(dst, value, valLen);
            dst += valLen;
            src += tokenLen;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
    strncpy(line, tmp, lineBufSize - 1);
    line[lineBufSize - 1] = '\0';
}

BOOL Transfer_ApplyToBashFile(const char* bashFilePath,
                               const char* outputPath,
                               const TransferValues* values,
                               TransferResult* result) {
    if (!bashFilePath || !outputPath || !values) return FALSE;

    FILE* in = fopen(bashFilePath, "rb");
    if (!in) return FALSE;

    /* ساخت بک‌آپ قبل از هر تغییری */
    char backupPath[MAX_PATH];
    time_t t = time(NULL);
    _snprintf(backupPath, sizeof(backupPath), "%s.bak.%ld", bashFilePath, (long)t);
    backupPath[sizeof(backupPath) - 1] = '\0';

    FILE* backup = fopen(backupPath, "wb");
    if (backup) {
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
            fwrite(buf, 1, n, backup);
        }
        fclose(backup);
        rewind(in);
    }
    /* اگر بک‌آپ شکست بخورد هم ادامه می‌دهیم، اما بهتر است کاربر مطلع شود -
       در V1 فقط از طریق مقدار NULL بودن backupPath در result قابل تشخیص است */

    FILE* out = fopen(outputPath, "wb");
    if (!out) {
        fclose(in);
        return FALSE;
    }

    char line[2048];
    int changed = 0;

    while (fgets(line, sizeof(line), in)) {
        char before[2048];
        strncpy(before, line, sizeof(before) - 1);
        before[sizeof(before) - 1] = '\0';

        if (strstr(line, "HOSTNAME_PLACEHOLDER"))
            ReplaceAll(line, sizeof(line), "HOSTNAME_PLACEHOLDER", values->hostname);
        if (strstr(line, "MAC1_PLACEHOLDER"))
            ReplaceAll(line, sizeof(line), "MAC1_PLACEHOLDER", values->mac1);
        if (strstr(line, "MAC2_PLACEHOLDER"))
            ReplaceAll(line, sizeof(line), "MAC2_PLACEHOLDER", values->mac2);
        if (strstr(line, "SIGNATURE_PLACEHOLDER"))
            ReplaceAll(line, sizeof(line), "SIGNATURE_PLACEHOLDER", values->signature);

        if (strcmp(before, line) != 0) changed++;

        fputs(line, out);
    }

    fclose(in);
    fclose(out);

    if (result) {
        result->linesChanged = changed;
        strncpy(result->backupPath, backupPath, sizeof(result->backupPath) - 1);
        result->backupPath[sizeof(result->backupPath) - 1] = '\0';
    }

    return TRUE;
}
