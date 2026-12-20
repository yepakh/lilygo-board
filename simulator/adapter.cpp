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
#include "weather_render.h"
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

extern "C" __declspec(dllexport) unsigned char* draw_weather(
    int battery, int view, long long fetched, const char* name, const int* current,
    const int* today, const long long* times, const int* hours, const int* dates, const int* days) {
 static uint8_t frame[EPD_WIDTH*EPD_HEIGHT/2], scratch[EPD_WIDTH*stripHeight/2];
 page=frame; strip=scratch; memset(page,255,sizeof frame);
 WeatherLocation location=defaultWeatherLocation();
 if (name) { strncpy(location.name,name,sizeof location.name-1); location.name[sizeof location.name-1]=0; }
 WeatherSnapshot data{}; data.fetched=fetched;
 data.current={int16_t(current[0]),int16_t(current[1]),int16_t(current[2]),int16_t(current[3])};
 data.high=today[0]; data.low=today[1]; data.apparentHigh=today[2];
 data.apparentLow=today[3]; data.precipitation=today[4];
 for(int i=0;i<weatherHours;i++) data.hours[i]={times[i],int16_t(hours[4*i]),int16_t(hours[4*i+1]),int16_t(hours[4*i+2]),int16_t(hours[4*i+3])};
 for(int i=0;i<weatherDays;i++) data.days[i]={dates[i],int16_t(days[4*i]),int16_t(days[4*i+1]),int16_t(days[4*i+2]),int16_t(days[4*i+3])};
 renderWeather(location,view==2 ? nullptr : &data,static_cast<WeatherView>(view),battery);
 return page;
}
