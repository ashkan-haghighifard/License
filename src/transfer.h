#ifndef TRANSFER_H
#define TRANSFER_H

#include <windows.h>

/*
  روش کار (طبق بند 8 مستند):
  فایل Bash خط به خط خوانده می‌شود. هر جا یکی از توکن‌های زیر داخل یک خط
  دیده شود، فقط همان توکن با مقدار واقعی جایگزین می‌شود و بقیه‌ی خط
  (مثلا export HOST="...") دست‌نخورده می‌ماند:

      HOSTNAME_PLACEHOLDER
      MAC1_PLACEHOLDER
      MAC2_PLACEHOLDER
      SIGNATURE_PLACEHOLDER

  قبل از نوشتن خروجی، از فایل اصلی یک بک‌آپ با پسوند .bak.<timestamp>
  ساخته می‌شود. شمار خطوطی که تغییر کردند هم برگردانده می‌شود تا در UI
  به صورت خلاصه (نه diff کامل) نمایش داده شود - یک ابزار diff واقعی برای
  نسخه‌های بعدی می‌تواند اضافه شود.
*/

typedef struct {
    char hostname[64];
    char mac1[32];
    char mac2[32];
    char signature[64];
} TransferValues;

typedef struct {
    int linesChanged;
    char backupPath[MAX_PATH];
} TransferResult;

BOOL Transfer_ApplyToBashFile(const char* bashFilePath,
                               const char* outputPath,
                               const TransferValues* values,
                               TransferResult* result);

#endif
