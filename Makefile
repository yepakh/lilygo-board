ARDUINO_CLI ?= arduino-cli
FQBN ?= esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi

# Optional paths for portable Arduino installations.
ARDUINO_CONFIG_DIR ?=
EPD_LIBRARY ?=
CLI_FLAGS = --library "libraries/LilyGoSetup" --library "libraries/LilyGoDashboard" $(if $(ARDUINO_CONFIG_DIR),--config-dir "$(ARDUINO_CONFIG_DIR)") $(if $(EPD_LIBRARY),--library "$(EPD_LIBRARY)")

APPS := Dashboard DashboardPreview BusScheduler FirmwareUpdater WeatherDashboard DailyDashboard

.PHONY: all $(APPS) $(addprefix compile-,$(APPS)) help
all: $(APPS)

$(APPS): %: compile-%

$(addprefix compile-,$(APPS)): compile-%:
	"$(ARDUINO_CLI)" compile --fqbn "$(FQBN)" $(CLI_FLAGS) --build-path "build/cache/$*" --output-dir "build/firmware/$*" "apps/$*"

help:
	@echo Build all apps with make, or one with make Dashboard
	@echo Apps: $(APPS)
	@echo Application binaries are in build/firmware/APP/

.PHONY: test-dashboard-config
test-dashboard-config:
	mkdir -p build/tests
	$(CXX) -std=c++11 -Wall -Wextra -Werror apps/Dashboard/tests/manager_config_test.cpp -o build/tests/dashboard-config-test
	./build/tests/dashboard-config-test


.PHONY: test-wifi-setup
test-wifi-setup:
	mkdir -p build/tests
	$(CXX) -std=c++11 -Wall -Wextra -Werror libraries/LilyGoSetup/tests/setup_config_test.cpp -o build/tests/wifi-setup-test
	./build/tests/wifi-setup-test


.PHONY: test-updater-flow
test-updater-flow:
	python libraries/LilyGoSetup/tests/updater_flow_test.py

.PHONY: test-deployment
test-deployment:
	mkdir -p build/tests
	$(CXX) -std=c++11 -Wall -Wextra -Werror libraries/LilyGoSetup/tests/deployment_policy_test.cpp -o build/tests/deployment-policy-test
	./build/tests/deployment-policy-test

.PHONY: test-diagnostics
test-diagnostics:
	mkdir -p build/tests
	$(CXX) -std=c++11 -Wall -Wextra -Werror libraries/LilyGoSetup/tests/diagnostics_queue_test.cpp -o build/tests/diagnostics-queue-test
	./build/tests/diagnostics-queue-test
	python -m unittest discover -s service/tests -p "test_diagnostics.py"

.PHONY: test-base-firmware
test-base-firmware:
	mkdir -p build/tests
	$(CXX) -std=c++11 -Wall -Wextra -Werror libraries/LilyGoSetup/tests/base_firmware_policy_test.cpp -o build/tests/base-firmware-test
	./build/tests/base-firmware-test
	python bootloader/tests/base_boot_test.py
	python libraries/LilyGoSetup/tests/updater_base_flow_test.py

.PHONY: test-bus-scheduler
ARDUINOJSON_DIR ?= $(HOME)/Documents/Arduino/libraries/ArduinoJson/src
test-bus-scheduler:
	mkdir -p build/tests
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src apps/BusScheduler/tests/bus_policy_test.cpp -o build/tests/bus-policy-test
	./build/tests/bus-policy-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src -I"$(ARDUINOJSON_DIR)" apps/BusScheduler/tests/bus_json_test.cpp -o build/tests/bus-json-test
	./build/tests/bus-json-test
	python apps/BusScheduler/tests/manifest_test.py

.PHONY: test-weather-dashboard
test-weather-dashboard:
	mkdir -p build/tests
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src -I"$(ARDUINOJSON_DIR)" apps/WeatherDashboard/tests/weather_test.cpp -o build/tests/weather-test
	./build/tests/weather-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src apps/WeatherDashboard/tests/weather_flow_test.cpp -o build/tests/weather-flow-test
	./build/tests/weather-flow-test
	python apps/WeatherDashboard/tests/manifest_test.py
	python apps/WeatherDashboard/tests/diagnostics_test.py

.PHONY: test-daily-dashboard
test-daily-dashboard:
	mkdir -p build/tests
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src apps/DailyDashboard/tests/daily_requests_test.cpp -o build/tests/daily-requests-test
	./build/tests/daily-requests-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src apps/DailyDashboard/tests/daily_wake_test.cpp -o build/tests/daily-wake-test
	./build/tests/daily-wake-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src -I"$(ARDUINOJSON_DIR)" apps/DailyDashboard/tests/daily_weather_test.cpp -o build/tests/daily-weather-test
	./build/tests/daily-weather-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoSetup/src -I libraries/LilyGoDashboard/src apps/DailyDashboard/tests/daily_diagnostics_test.cpp -o build/tests/daily-diagnostics-test
	./build/tests/daily-diagnostics-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src apps/DailyDashboard/tests/daily_time_exchange_test.cpp -o build/tests/daily-time-exchange-test
	./build/tests/daily-time-exchange-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src apps/DailyDashboard/tests/daily_time_response_test.cpp -o build/tests/daily-time-response-test
	./build/tests/daily-time-response-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror -pthread apps/DailyDashboard/tests/daily_refresh_test.cpp -o build/tests/daily-refresh-test
	./build/tests/daily-refresh-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src apps/DailyDashboard/tests/daily_clock_test.cpp -o build/tests/daily-clock-test
	./build/tests/daily-clock-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror apps/DailyDashboard/tests/daily_buttons_test.cpp -o build/tests/daily-buttons-test
	./build/tests/daily-buttons-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src apps/DailyDashboard/tests/daily_schedule_test.cpp -o build/tests/daily-schedule-test
	./build/tests/daily-schedule-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src -I"$(ARDUINOJSON_DIR)" apps/DailyDashboard/tests/daily_transit_test.cpp -o build/tests/daily-transit-test
	./build/tests/daily-transit-test
	$(CXX) -std=c++11 -Wall -Wextra -Werror -I libraries/LilyGoDashboard/src apps/DailyDashboard/tests/daily_http_test.cpp -o build/tests/daily-http-test
	./build/tests/daily-http-test
	python apps/DailyDashboard/tests/manifest_test.py
	python apps/DailyDashboard/tests/daily_setup_flow_test.py
