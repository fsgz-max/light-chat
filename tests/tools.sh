# Чем собирать: общее для app/build.sh и tests/build.sh
if [ -z "${JAVA_HOME:-}" ] && [ -x /usr/libexec/java_home ]; then JAVA_HOME="$(/usr/libexec/java_home -v 17+)"; fi
export JAVA_HOME
find_ndk() { ls -d "${ANDROID_HOME:-/opt/homebrew/share/android-commandlinetools}"/ndk/* /opt/homebrew/Caskroom/android-ndk/*/AndroidNDK*.app/Contents/NDK 2>/dev/null | tail -1 || true; }
NDK="${ANDROID_NDK_HOME:-$(find_ndk)}"
PHONE_CXX="$(ls -d "$NDK"/toolchains/llvm/prebuilt/*/bin/aarch64-linux-android33-clang++ 2>/dev/null | head -1 || true)"
[ -n "$PHONE_CXX" ] || { echo "Не найден Android NDK: укажите ANDROID_NDK_HOME"; exit 1; }
# -mtune только настраивает порядок команд: работает на любом процессоре с dotprod и fp16. i8mm включена лишь там, где есть замена (engine/kern.h)
PHONE_FLAGS=(-std=c++20 -O3 -march=armv8.2-a+dotprod+fp16 -mtune=cortex-x4 -Wall -Wextra -Wno-unused-parameter -I"$ROOT/engine" -I"$ROOT/engine/opencl")
