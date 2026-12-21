# lesson02 Makefile
# 依賴（Homebrew）：brew install sdl2-compat hidapi pkgconf
# pkg-config 會吐出正確的 -I（標頭路徑）與 -L/-l（函式庫），等同 Maven 幫你處理 classpath。

CXX      := clang++
CXXFLAGS := -std=c++17 -Wall -Wextra -O2 -g

SDL_FLAGS := $(shell pkg-config --cflags --libs sdl2)
HID_FLAGS := $(shell pkg-config --cflags --libs hidapi)

all: sdl_gamepad ds4_raw ds4_explain

sdl_gamepad: sdl_gamepad.cpp
	$(CXX) $(CXXFLAGS) $< -o $@ $(SDL_FLAGS)

ds4_raw: ds4_raw.cpp
	$(CXX) $(CXXFLAGS) $< -o $@ $(HID_FLAGS)

ds4_explain: ds4_explain.cpp
	$(CXX) $(CXXFLAGS) $< -o $@ $(HID_FLAGS)

clean:
	rm -rf sdl_gamepad ds4_raw ds4_explain *.dSYM

.PHONY: all clean
