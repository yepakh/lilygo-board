#include <cassert>
#include <string>
#include "../daily_time_response.h"

static DailyTimeResponseState response(const std::string& bytes, int64_t& seconds) {
  DailyTimeResponse parser(0);
  DailyTimeResponseState state = DailyTimeResponseState::Reading;
  for (char c : bytes) {
    state = parser.feed(c, 0);
    if (state != DailyTimeResponseState::Reading) break;
  }
  seconds = parser.seconds;
  return state;
}

static std::string http(const std::string& body) {
  return "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}

int main() {
  int64_t seconds = 0;
  assert(response(http("{\"unix_seconds\": 1767225600}"), seconds) == DailyTimeResponseState::Complete);
  assert(seconds == 1767225600);
  assert(response("HTTP/1.1 404 Not Found\r\n\r\n", seconds) == DailyTimeResponseState::Http);
  assert(response(http("{\"unix_seconds\": 1699999999}"), seconds) == DailyTimeResponseState::Invalid);
  assert(response(http("{\"unix_seconds\": 1767225600}junk"), seconds) == DailyTimeResponseState::Invalid);
  assert(response(http(std::string(65, 'x')), seconds) == DailyTimeResponseState::Invalid);
  assert(response("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n", seconds) == DailyTimeResponseState::Invalid);
  assert(response("HTTP/1.1 200 OK\r\n\r\n", seconds) == DailyTimeResponseState::Invalid);
  assert(response("HTTP/1.1 200 OK\r\nContent-Length: 27\r\n\r\n{", seconds) == DailyTimeResponseState::Reading);
}
