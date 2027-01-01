#!/usr/bin/env bash
# Собрать приложение: out/light-chat-<версия>.apk
# Нужны Android SDK (platforms;android-36 и build-tools;36.0.0), Android NDK и JDK 17 или новее. Где они лежат, говорят
# ANDROID_HOME, ANDROID_NDK_HOME и JAVA_HOME; на Mac с Homebrew находятся сами.
# Подпись: ключ signing/light-chat.jks и пароль к нему в signing/password, в git их нет. Без них сборка подписывается отладочным
# ключом, который создаётся тут же: такая сборка не встанет поверх приложения из Releases, его придётся сначала удалить
set -euo pipefail
cd "$(dirname "$0")"
ROOT="$(cd .. && pwd)"; W="$ROOT/build-app"; . "$ROOT/tests/tools.sh"
SDK="${ANDROID_HOME:-/opt/homebrew/share/android-commandlinetools}"; BT="$SDK/build-tools/36.0.0"; JAR="$SDK/platforms/android-36/android.jar"
[ -f "$JAR" ] || { echo "Не найден Android SDK 36: укажите ANDROID_HOME"; exit 1; }
rm -rf "$W/java" "$W/gen" "$W/dex" "$W/res" "$W/lib"; mkdir -p "$W/java" "$W/gen" "$W/dex" "$W/res" "$W/obj" "$W/lib/arm64-v8a" "$ROOT/out"

# движок и поиск по Википедии
pids=()
rm -f "$W"/obj/*.o
for f in engine/{forward,moe,load,gpu,chat,jni} wiki/{wiki,zim,page,words,glass,zstd}; do
  "$PHONE_CXX" "${PHONE_FLAGS[@]}" -I"$ROOT/wiki" -fPIC -fvisibility=hidden -ffunction-sections -c "$ROOT/$f.cpp" -o "$W/obj/${f#*/}.o" & pids+=($!)
done
for p in "${pids[@]}"; do wait "$p"; done
"$PHONE_CXX" -shared -static-libstdc++ -Wl,--gc-sections,--exclude-libs,ALL,-z,max-page-size=16384,-soname,libengine.so -s \
  "$W"/obj/*.o -ldl -lz -o "$W/lib/arm64-v8a/libengine.so"

# экран
"$BT/aapt2" compile --dir res -o "$W/res/all.zip"
"$BT/aapt2" link -I "$JAR" --manifest AndroidManifest.xml --java "$W/gen" -o "$W/base.apk" "$W/res/all.zip"
"$JAVA_HOME/bin/javac" --release 17 -Xlint:all,-options,-serial,-this-escape -cp "$JAR" -d "$W/java" $(find java "$W/gen" -name '*.java')
"$BT/d8" --release --min-api 33 --lib "$JAR" --output "$W/dex" $(find "$W/java" -name '*.class')

# сборка и подпись
VER="$(sed -n 's/.*versionName="\([^"]*\)".*/\1/p' AndroidManifest.xml)"; APK="$ROOT/out/light-chat-$VER.apk"
cp "$W/base.apk" "$W/a.apk"
(cd "$W/dex" && zip -q "$W/a.apk" classes.dex); (cd "$W" && zip -q -0 a.apk lib/arm64-v8a/libengine.so)
"$BT/zipalign" -f -P 16 4 "$W/a.apk" "$W/b.apk"
KEY="$ROOT/signing/light-chat.jks"; PASS="$ROOT/signing/password"
if [ ! -f "$KEY" ]; then
  echo "Ключа signing/light-chat.jks нет: подписываю отладочным"
  KEY="$ROOT/signing/debug.jks"; PASS="$ROOT/signing/debug-password"; mkdir -p "$ROOT/signing"
  [ -f "$KEY" ] || { echo android > "$PASS"; "$JAVA_HOME/bin/keytool" -genkeypair -keystore "$KEY" -storepass:file "$PASS" -alias debug -keyalg EC -groupname secp256r1 -validity 10000 -dname "CN=debug"; }
fi
"$BT/apksigner" sign --ks "$KEY" --ks-pass "file:$PASS" --v1-signing-enabled false --v4-signing-enabled false --out "$APK" "$W/b.apk"
echo "Готово: $APK ($(($(wc -c < "$APK")/1024)) КБ)"
