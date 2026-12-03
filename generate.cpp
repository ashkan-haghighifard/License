#include "generate.h"
#include "server_db.h"
#include <wincrypt.h>
#include <string.h>

#pragma comment(lib, "advapi32.lib")

static const char HEX_CHARS[] = "0123456789ABCDEF";

BOOL Generate_RandomSignature(char* bufOut, int bufLen) {
    if (!bufOut || bufLen < SIGNATURE_LEN + 1) return FALSE;

    HCRYPTPROV hProv = 0;
    BYTE randomBytes[SIGNATURE_LEN]; /* بیشتر از نیاز، ساده‌ترین روش برای map کردن هر بایت به یک هگزادسیمال */

    BOOL ok = CryptAcquireContext(&hProv, NULL, NULL, PROV_RSA_FULL,
                                   CRYPT_VERIFYCONTEXT);
    if (!ok) {
        /* اگر provider پیش‌فرض نبود، یک تلاش دوم با CRYPT_NEWKEYSET/MS_DEF_PROV
           لازم نیست چون CRYPT_VERIFYCONTEXT نباید به keyset نیاز داشته باشد؛
           در صورت شکست، از GetTickCount+rand به عنوان fallback استفاده می‌شود
           (کیفیت پایین‌تر، صرفا برای این‌که برنامه هرگز متوقف نشود). */
        srand(GetTickCount());
        for (int i = 0; i < SIGNATURE_LEN; i++) {
            bufOut[i] = HEX_CHARS[rand() % 16];
        }
        bufOut[SIGNATURE_LEN] = '\0';
        return TRUE;
    }

    CryptGenRandom(hProv, SIGNATURE_LEN, randomBytes);
    CryptReleaseContext(hProv, 0);

    for (int i = 0; i < SIGNATURE_LEN; i++) {
        bufOut[i] = HEX_CHARS[randomBytes[i] % 16];
    }
    bufOut[SIGNATURE_LEN] = '\0';
    return TRUE;
}

static BOOL IsSignatureTaken(const char* sig) {
    for (int i = 0; i < g_serverCount; i++) {
        if (g_servers[i].signature[0] && strcmp(g_servers[i].signature, sig) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

BOOL Generate_UniqueSignature(char* bufOut, int bufLen) {
    for (int attempt = 0; attempt < 1000; attempt++) {
        if (!Generate_RandomSignature(bufOut, bufLen)) return FALSE;
        if (!IsSignatureTaken(bufOut)) return TRUE;
    }
    return FALSE; /* عملا با 60 کاراکتر hex تصادفی این حالت رخ نمی‌دهد */
}
