#ifndef ACTIVATE_H
#define ACTIVATE_H

#include <windows.h>
#include "server_db.h"

/*
  ساختار دقیق داخلی txp.lic هنوز طبق مستند (بند 14) نامشخص است.
  این تابع یک قالب خط-به-خط ساده و قابل تغییر می‌نویسد:

      HOSTNAME=<hostname>
      MAC1=<mac1>
      MAC2=<mac2 یا خالی>
      SIGNATURE=<60-char hex>
      ----

  برای هر سرور انتخاب‌شده یک بلوک تکرار می‌شود. وقتی فرمت واقعی مشخص شد،
  فقط تابع WriteLicenseBlock باید عوض شود؛ بقیه‌ی برنامه دست نمی‌خورد.
*/

/* یک فایل txp.lic برای لیستی از سرورها (با ایندکس‌هایشان در g_servers) می‌سازد */
BOOL Activate_WriteLicenseFile(const char* outputPath,
                                const int* serverIndexes, int count);

#endif
