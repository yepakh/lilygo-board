#include <cassert>
#include <string>
#include <LilyGoWeatherFlow.h>
#include "../daily_chunks.h"

static std::string decode(const std::string& input, size_t limit) {
  size_t position = 0;
  auto raw = [&]() { return position < input.size() ? int(static_cast<unsigned char>(input[position++])) : -1; };
  DailyChunkDecoder decoder;
  std::string result;
  for (int c; (c = decoder.read(raw, limit)) >= 0;) result += char(c);
  return result;
}

static WeatherHeaderResult headers(const char* input, bool allow, bool& chunked) {
  WeatherHeaders parser(0, allow);
  WeatherHeaderResult result = WeatherHeaderResult::Reading;
  for (const char* p = input; *p && result == WeatherHeaderResult::Reading; ++p) result = parser.feed(*p, 0);
  chunked = parser.chunked;
  return result;
}

int main() {
  bool chunked = false;
  const char* response = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
  assert(headers(response, true, chunked) == WeatherHeaderResult::Complete && chunked);
  assert(headers(response, false, chunked) == WeatherHeaderResult::Invalid);
  assert(headers("HTTP/1.1 200 OK\r\nContent-Length: 5\r\nTransfer-Encoding: chunked\r\n\r\n", true, chunked) == WeatherHeaderResult::Invalid);
  assert(headers("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Length: 5\r\n\r\n", true, chunked) == WeatherHeaderResult::Invalid);
  assert(decode("3\r\nabc\r\n2;name=value\r\nde\r\n0\r\n\r\n", 100) == "abcde");
  assert(decode("3\r\nabcXX2\r\nde", 100) == "abc");
  assert(decode("1000000000000000000\r\nabc", 100).empty());
  assert(decode("6\r\nabcdef\r\n", 5).empty());
  assert(decode("3\r\nab", 100) == "ab");
}
