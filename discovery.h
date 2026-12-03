#ifndef DISCOVERY_H
#define DISCOVERY_H

#include <windows.h>

/*
  توجه مهم (طبق بند 3.3 مستند):
  بدون دسترسی مدیریتی روی خود سرور، کشف "کارت شبکه دوم" (که معمولا روی
  یک ساب‌نت جدا مثل 192.168.1.x است) از لپ‌تاپی که فقط به کارت اول دسترسی
  دارد، در حالت عمومی ممکن نیست مگر اینکه لپ‌تاپ روی همان ساب‌نت دوم هم
  باشد یا از ARP/Host-file/Database به عنوان Expected استفاده شود.
  به همین دلیل این ماژول هرگز MAC دوم را حدس نمی‌زند؛ فقط اگر واقعا از
  ARP Table یا فایل Host/Database آمده باشد پر می‌شود و Origin متناظرش
  ثبت می‌گردد.
*/

/* یک بار کل ARP Table سیستم را می‌خواند (IP Helper API) و در حافظه نگه می‌دارد */
BOOL Discovery_RefreshArpTable();

/* بعد از RefreshArpTable، برای یک IP مشخص MAC را برمی‌گرداند (در bufOut، حداقل 32 بایت) */
BOOL Discovery_LookupMacFromArp(const char* ip, char* bufOut, int bufLen);

/* Ping یک IP، true/false بر میگرداند که Reply گرفته یا نه (ICMP Echo) */
BOOL Discovery_PingHost(const char* ip, DWORD timeoutMs);

/*
  Ping Sweep یک رنج IPv4 (startIp تا endIp، هر دو به فرم "a.b.c.d").
  برای هر IP که Reply بدهد: hostname را با DNS/NetBIOS resolve می‌کند و
  MAC را از ARP table می‌خواند (اگر لپ‌تاپ و آن IP روی یک ساب‌نت باشند)،
  سپس به g_servers اضافه یا رکورد موجود را به‌روز می‌کند (Origin=Discovered).
  سیستم‌هایی که پاسخ نمی‌دهند Online=ONLINE_NO علامت می‌خورند تا به جای
  حذف شدن، به صورت "در دسترس نبود" گزارش شوند.
  pfnProgress اختیاری است: برای آپدیت UI در حین اسکن (می‌تواند NULL باشد).
*/
typedef void (*DiscoveryProgressCB)(const char* currentIp, int done, int total);

int Discovery_PingSweep(const char* startIp, const char* endIp,
                         DWORD timeoutMs, DiscoveryProgressCB pfnProgress);

/* Hostname را برای یک IP مشخص resolve می‌کند (DNS/NetBIOS)، FALSE یعنی ناموفق */
BOOL Discovery_ResolveHostname(const char* ip, char* bufOut, int bufLen);

/*
  Import از فایل Hosts (مثلا C:\WINDOWS\system32\drivers\etc\hosts یا هر
  مسیر دلخواه). خطوط به فرم "IP   hostname   [alias...]" پارس می‌شوند.
  رکوردهایی که از این طریق اضافه می‌شوند Origin=Expected می‌گیرند، نه
  Discovered، چون صرفا از یک فایل متنی خوانده شده‌اند نه از شبکه واقعی.
  برمی‌گرداند تعداد رکوردهای وارد شده، یا -1 در صورت خطای باز کردن فایل.
*/
int Discovery_ImportHostsFile(const char* path);

#endif
