#!/bin/sh
# build_vita.sh -- cross-build the PS Vita port (goingmobile/port/build_vita/goingmobile_vita.vpk).
#
# Needs VitaSDK (default /c/vitasdk on Windows, $VITASDK elsewhere).
# The game data is not packaged: copy the unpacked a1 jar to
# ux0:data/GoingMobile/data/ on the console.
set -e

VITASDK="${VITASDK:-/c/vitasdk}"
export VITASDK
PATH="$VITASDK/bin:$PATH"
export PATH

cmake -G Ninja -S "$(dirname "$0")" -B "$(dirname "$0")/build_vita" \
  -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build "$(dirname "$0")/build_vita"
echo "VPK: $(dirname "$0")/build_vita/goingmobile_vita.vpk"
