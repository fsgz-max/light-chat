#!/usr/bin/env bash
# Собрать приложение: out/light-chat-<версия>.apk
# Нужны Android SDK (platforms;android-36 и build-tools;37.0.0), Android NDK и JDK 25: под неё собран LiteRT-LM, движок Gemma. Он и его
# библиотеки (app/libs.txt) при первой сборке скачиваются с Google Maven и Maven Central в libs/ и сверяются по SHA-256. Где они лежат, говорят
# ANDROID_HOME, ANDROID_NDK_HOME и JAVA_HOME; на Mac с Homebrew находятся сами.
# Подпись: ключ signing/light-chat.jks и пароль к нему в signing/password, в git их нет. Без них сборка подписывается отладочным
# ключом, который создаётся тут же: такая сборка не встанет поверх приложения из Releases, его придётся сначала удалить
set -euo pipefail
cd "$(dirname "$0")"
ROOT="$(cd .. && pwd)"; W="$ROOT/build-app"; . "$ROOT/tests/tools.sh"
SDK="${ANDROID_HOME:-/opt/homebrew/share/android-commandlinetools}"; BT="$SDK/build-tools/37.0.0"; JAR="$SDK/platforms/android-36/android.jar"
[ -f "$JAR" ] || { echo "Не найден Android SDK 36: укажите ANDROID_HOME"; exit 1; }
rm -rf "$W/java" "$W/gen" "$W/dex" "$W/res" "$W/lib"; mkdir -p "$W/java" "$W/gen" "$W/dex" "$W/res" "$W/obj" "$W/lib/arm64-v8a" "$ROOT/out"

# чужие библиотеки: из aar нужны классы и то, что собрано под arm64
mkdir -p "$ROOT/libs"; LIBS=()
while read -r sum url; do
  f="$ROOT/libs/${url##*/}"
  [ -f "$f" ] || { curl -fsSL --retry 3 -o "$f.part" "$url" && mv "$f.part" "$f"; }
  [ "$(shasum -a 256 "$f" | cut -d' ' -f1)" = "$sum" ] || { echo "Не та контрольная сумма: $f"; exit 1; }
  if [ "${f##*.}" = aar ]; then
    n="$(basename "$f" .aar)"; unzip -qo -p "$f" classes.jar > "$W/lib/$n.jar"; unzip -qoj "$f" 'jni/arm64-v8a/*.so' -d "$W/lib/arm64-v8a"; LIBS+=("$W/lib/$n.jar")
  else LIBS+=("$f"); fi
done < libs.txt

# движок Neutrino-2 и поиск по Википедии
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
"$JAVA_HOME/bin/javac" --release 17 -Xlint:all,-options,-serial,-this-escape -cp "$JAR:$(IFS=:; echo "${LIBS[*]}")" -d "$W/java" $(find java "$W/gen" -name '*.java')
"$BT/d8" --release --min-api 33 --lib "$JAR" --output "$W/dex" $(find "$W/java" -name '*.class') "${LIBS[@]}"

# сборка и подпись
VER="$(sed -n 's/.*versionName="\([^"]*\)".*/\1/p' AndroidManifest.xml)"; APK="$ROOT/out/light-chat-$VER.apk"
cp "$W/base.apk" "$W/a.apk"
# библиотеки Google просят раздавать вместе с ними список чужого кода, из которого они собраны
rm -rf "$W/assets"; mkdir -p "$W/assets"
for f in litertlm-android litert-gpu; do unzip -p "$ROOT"/libs/$f-*.aar THIRD_PARTY_NOTICE.txt > "$W/assets/$f-notice.txt"; done
(cd "$W" && zip -q -9 a.apk assets/*.txt)
(cd "$W/dex" && zip -q "$W/a.apk" *.dex); (cd "$W" && zip -q -0 a.apk lib/arm64-v8a/*.so)
"$BT/zipalign" -f -P 16 4 "$W/a.apk" "$W/b.apk"
KEY="$ROOT/signing/light-chat.jks"; PASS="$ROOT/signing/password"
if [ ! -f "$KEY" ]; then
  echo "Ключа signing/light-chat.jks нет: подписываю отладочным"
  KEY="$ROOT/signing/debug.jks"; PASS="$ROOT/signing/debug-password"; mkdir -p "$ROOT/signing"
  [ -f "$KEY" ] || { echo android > "$PASS"; "$JAVA_HOME/bin/keytool" -genkeypair -keystore "$KEY" -storepass:file "$PASS" -alias debug -keyalg EC -groupname secp256r1 -validity 10000 -dname "CN=debug"; }
fi
"$BT/apksigner" sign --ks "$KEY" --ks-pass "file:$PASS" --v1-signing-enabled false --v4-signing-enabled false --out "$APK" "$W/b.apk"
echo "Готово: $APK ($(($(wc -c < "$APK")/1024)) КБ)"
