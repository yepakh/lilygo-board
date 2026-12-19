#include "../manager_config.h"
#include <assert.h>
#include <string>

int main() {
  const char* values[] = {"51.05", "13.74", "33000736", "1", "33000733", "4"};
  assert(validDashboardConfig(values));
  values[0] = "-90"; values[1] = "180"; assert(validDashboardConfig(values));
  values[0] = "90.01"; assert(!validDashboardConfig(values));
  values[0] = "nan"; assert(!validDashboardConfig(values));
  values[0] = ""; assert(!validDashboardConfig(values));
  values[0] = "51.05"; values[1] = "181"; assert(!validDashboardConfig(values));
  values[1] = "13.74junk"; assert(!validDashboardConfig(values));
  values[1] = "13.74"; values[2] = nullptr; assert(!validDashboardConfig(values));
  std::string tooLong(101, '1'); values[2] = tooLong.c_str(); assert(!validDashboardConfig(values));
  return 0;
}
