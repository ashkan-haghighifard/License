#ifndef GENERATE_H
#define GENERATE_H

#include <windows.h>

#define SIGNATURE_LEN 60  /* دقیقا 60 کاراکتر طبق مستند، فقط 0-9 و A-F */

/*
  یک رشته HEX کاملا تصادفی به طول دقیق SIGNATURE_LEN می‌سازد و در bufOut
  می‌نویسد (bufOut باید حداقل SIGNATURE_LEN+1 بایت باشد).
  این تابع صرفا یک شناسه یکتای تصادفی تولید می‌کند - هیچ validation/checksum
  و هیچ وابستگی ریاضی به MAC یا Hostname در خودِ تولید رشته اعمال نمی‌شود؛
  ترکیب این رشته با MAC/Hostname برای ساخت لایسنس نهایی، در ماژول ACTIVATE
  (خارج از این تابع) انجام می‌شود، دقیقا طبق خواسته‌ی کاربر.
  از CryptGenRandom استفاده می‌شود (نه rand() ساده) تا کیفیت تصادفی‌بودن
  برای یک شناسه یکتا کافی باشد.
*/
BOOL Generate_RandomSignature(char* bufOut, int bufLen);

/* تضمین عدم تکرار در محدوده‌ی پروژه فعلی: تا وقتی رشته تولیدی در بین
   signature های موجود در g_servers تکراری نباشد، دوباره تولید می‌کند. */
BOOL Generate_UniqueSignature(char* bufOut, int bufLen);

#endif
