#include "Arduino.h"
#include <ctime>
#include <cstdio>
#include <cstdlib>
#include "epd_driver.h"
#include "firasans.h"
#include "display.h"
constexpr int maxDepartures = 6;
int stop = 0;
time_t forecastAt = 0;
int degrees, rain, weatherCode;
String station, status;
struct Bus { String line, destination; time_t departure; int delayMinutes; };
Bus buses[maxDepartures];
int countBus = 0;
String clockAt(time_t t, const char* fmt = "%H:%M") {
 char out[48]; tm local; localtime_s(&local, &t); strftime(out, sizeof out, fmt, &local); return out;
}
void showPage() {}
#include "dashboard_render.inc"
extern "C" __declspec(dllexport) unsigned char* draw_dashboard(int selected, int offline, int temp, int rainfall, int weather, int battery, long long now, const char* name, const char* names, const char* lines, const int* offsets, const int* delays, int count) {
 static uint8_t frame[EPD_WIDTH*EPD_HEIGHT/2], scratch[EPD_WIDTH*stripHeight/2];
 page=frame; strip=scratch; memset(page,255,sizeof frame);
 stop=selected; station=name; status=offline ? "Wi-Fi offline" : "";
 degrees=temp; rain=rainfall; weatherCode=weather; forecastAt=offline ? 0 : (time_t)now;
 countBus=offline ? 0 : min(count, maxDepartures);
 const char *n=names,*l=lines;
 for(int i=0;i<countBus;i++) { buses[i]={l,n,(time_t)now+offsets[i]*60,delays[i]}; n+=strlen(n)+1; l+=strlen(l)+1; }
 render(battery); return page;
}
