ENABLE_MOCK ?= $(if $(wildcard mock_hardware/mock_gpio.cpp),1,0)
HAS_TESTS := $(if $(wildcard tests/test_main.cpp),1,0)

CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic -pthread
CPPFLAGS := -Idevelopment/include -I. -MMD -MP
ifeq ($(ENABLE_MOCK),1)
CPPFLAGS += -DDATN_ENABLE_MOCK
endif
LDFLAGS ?= -pthread

BUILD_DIR := build
APP_BIN := $(BUILD_DIR)/datn_app
TEST_BIN := $(BUILD_DIR)/datn_tests

SDK_TOOLCHAIN_BIN ?= embedded_linux/sdk/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf/bin
ARM_CROSS_PREFIX ?= $(SDK_TOOLCHAIN_BIN)/arm-rockchip830-linux-uclibcgnueabihf-
STATIC_CXX ?= 0

ARM_LDFLAGS := -pthread
ifeq ($(STATIC_CXX),1)
ARM_LDFLAGS += -static-libstdc++ -static-libgcc
endif

CORE_SRCS := \
	development/src/config.cpp \
	development/src/logger.cpp \
	development/src/validators.cpp \
	development/src/sha256.cpp \
	development/src/json_utils.cpp \
	development/src/fsm.cpp \
	development/src/button_monitor.cpp \
	development/src/led_controller.cpp \
	development/src/wifi_monitor.cpp \
	development/src/config_storage.cpp \
	development/src/application.cpp \
	development/src/hardware_factory.cpp \
	development/src/linux_hardware.cpp \
	web_interface/http_server.cpp

ifeq ($(ENABLE_MOCK),1)
CORE_SRCS += \
	mock_hardware/mock_gpio.cpp \
	mock_hardware/mock_wifi.cpp \
	mock_hardware/mock_console.cpp
endif

APP_SRCS := $(CORE_SRCS) development/src/main.cpp

TEST_SRCS := $(CORE_SRCS) \
	tests/test_main.cpp \
	tests/test_t1.cpp \
	tests/test_t2.cpp \
	tests/test_t3.cpp \
	tests/test_t4.cpp \
	tests/test_t5_hardware.cpp

CORE_OBJS := $(patsubst %.cpp,$(BUILD_DIR)/obj/%.o,$(CORE_SRCS))
APP_OBJS := $(patsubst %.cpp,$(BUILD_DIR)/obj/%.o,$(APP_SRCS))
TEST_OBJS := $(patsubst %.cpp,$(BUILD_DIR)/obj/%.o,$(TEST_SRCS))

.PHONY: all app arm test clean

all: $(APP_BIN)

app: $(APP_BIN)

arm:
	$(MAKE) BUILD_DIR=build_arm \
		ENABLE_MOCK="$(ENABLE_MOCK)" \
		CXX="$(ARM_CROSS_PREFIX)g++" \
		CXXFLAGS="-std=c++17 -Os -Wall -Wextra -Wpedantic -Wno-psabi -pthread" \
		LDFLAGS="$(ARM_LDFLAGS)" \
		app
	$(ARM_CROSS_PREFIX)strip --strip-unneeded build_arm/datn_app -o build_arm/datn_app.stripped
	@ls -lh build_arm/datn_app build_arm/datn_app.stripped

$(APP_BIN): $(APP_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

$(TEST_BIN): $(TEST_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

$(BUILD_DIR)/obj/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c -o $@ $<

-include $(APP_OBJS:.o=.d) $(TEST_OBJS:.o=.d)

ifeq ($(ENABLE_MOCK)$(HAS_TESTS),11)
test: $(TEST_BIN) $(APP_BIN)
	./$(TEST_BIN)
else
test:
	@echo "Skipping PC mock unit tests: mock_hardware/ or tests/ is not present."
endif

clean:
	rm -rf $(BUILD_DIR)
