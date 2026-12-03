# کامپایل کراس برای Windows XP (32-bit) با mingw32
# روی لینوکس:   sudo apt install mingw-w64
# سپس:          make
#
# نکته سازگاری XP SP1/SP2/SP3:
#   _WIN32_WINNT=0x0501 یعنی حداقل نسخه‌ی هدف Windows XP است، تا از
#   API هایی که فقط در Vista به بعد وجود دارند به اشتباه استفاده نشود.
#   همچنین برای جلوگیری از وابستگی به MSVCRT نسخه‌های جدید، از
#   -static لینک استاتیک کامل انجام می‌شود تا روی XP بدون نصب runtime
#   اضافه اجرا شود (مطابق بند 1: "وابستگی به Python/SSH ندارد" و
#   "Portable").

CXX = i686-w64-mingw32-g++
CC  = i686-w64-mingw32-gcc

CFLAGS = -D_WIN32_WINNT=0x0501 -DWINVER=0x0501 -O2 -municode -mconsole
LDFLAGS = -static -static-libgcc -static-libstdc++ \
          -lcomctl32 -lcomdlg32 -liphlpapi -lws2_32 -ladvapi32 -lgdi32 -luser32 -lkernel32

SRC = src/main.cpp src/server_db.cpp src/discovery.cpp src/generate.cpp src/activate.cpp src/transfer.cpp
OUT = T2000.exe

all:
	$(CXX) $(CFLAGS) -mwindows $(SRC) -o $(OUT) $(LDFLAGS)

clean:
	rm -f $(OUT)
