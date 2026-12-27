#!/bin/sh
# Builds web_mock (needs g++ and one firmware build for ArduinoJson).
set -e
cd "$(dirname "$0")"
ROOT=../..
mkdir -p build
g++ -std=gnu++17 -O1 -DSIM_BUILD=1 -DARDUINOJSON_ENABLE_ARDUINO_STRING=1 \
  -I . -I ../compat -I $ROOT/src -I $ROOT/.pio/libdeps/cyd/ArduinoJson/src \
  server.cpp ../arduino_compat.cpp $ROOT/src/net/web_admin.cpp $ROOT/src/net/quote_store.cpp \
  $ROOT/src/settings/settings_store.cpp $ROOT/src/power/battery.cpp -o build/web_mock
