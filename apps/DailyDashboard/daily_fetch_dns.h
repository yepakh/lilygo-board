#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <lwip/dns.h>
#include <lwip/tcpip.h>

// Arduino's hostByName shares completion bits between callers. Each data
// provider gets persistent state for its own lwIP callback, including after a
// timeout. The callback never points into a fetch task's stack.
struct DailyFetchDns {
  const char* host;
  portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
  bool pending = false;
  uint32_t address = 0;
  explicit DailyFetchDns(const char* name) : host(name) {}
};
static DailyFetchDns dailyTransitDns("webapi.vvo-online.de");
static DailyFetchDns dailyWeatherDns("api.open-meteo.com");
inline void dailyFetchDnsFound(const char*, const ip_addr_t* address, void* context) {
  auto& state = *static_cast<DailyFetchDns*>(context);
  uint32_t value = address && IP_IS_V4(address) ? ip4_addr_get_u32(ip_2_ip4(address)) : 0;
  portENTER_CRITICAL(&state.lock);
  state.address = value;
  state.pending = false;
  portEXIT_CRITICAL(&state.lock);
}
inline void dailyFetchDnsBegin(void* context) {
  auto& state = *static_cast<DailyFetchDns*>(context);
  ip_addr_t address;
  err_t status = dns_gethostbyname_addrtype(state.host, &address, dailyFetchDnsFound, &state, LWIP_DNS_ADDRTYPE_IPV4);
  if (status != ERR_INPROGRESS) dailyFetchDnsFound(state.host, status == ERR_OK ? &address : nullptr, &state);
}
inline bool dailyResolveFetch(const char* host, IPAddress& result) {
  DailyFetchDns* state = !strcmp(host, dailyTransitDns.host) ? &dailyTransitDns
                        : !strcmp(host, dailyWeatherDns.host) ? &dailyWeatherDns : nullptr;
  if (!state) return false;
  portENTER_CRITICAL(&state->lock);
  bool start = !state->pending && !state->address;
  if (start) state->pending = true;
  portEXIT_CRITICAL(&state->lock);
  if (start && tcpip_try_callback(dailyFetchDnsBegin, state) != ERR_OK) dailyFetchDnsFound(host, nullptr, state);
  uint32_t began = millis();
  while (uint32_t(millis() - began) < 8000) {
    portENTER_CRITICAL(&state->lock);
    bool pending = state->pending;
    uint32_t address = state->address;
    portEXIT_CRITICAL(&state->lock);
    if (!pending) {
      if (!address) return false;
      result = IPAddress(address);
      return true;
    }
    delay(1);
  }
  return false;
}
