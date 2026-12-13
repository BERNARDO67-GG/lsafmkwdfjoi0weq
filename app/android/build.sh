#!/usr/bin/env bash
# Monta o APK do Xeque sem Gradle: aapt2 + javac + d8 + zipalign + apksigner.
# Requer o SDK do Android (build-tools 34, platform 34) e o NDK para o motor nativo.
#   ANDROID_HOME=/caminho/do/sdk app/android/build.sh
set -euo pipefail
cd "$(dirname "$0")"
SDK=${ANDROID_HOME:-/home/user/android-sdk}
BT=$SDK/build-tools/35.0.0
JAR=$SDK/platforms/android-34/android.jar
NDK=${ANDROID_NDK:-$SDK/ndk/27.2.12479018}
TC=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin
OUT=build

rm -rf "$OUT"
mkdir -p "$OUT/classes" "$OUT/assets/web"

# 1. Motor nativo (o mesmo código C++ do Xeque), um executável por arquitetura
SRC=$(ls ../../src/*.cpp)
for t in aarch64-linux-android24:arm64-v8a armv7a-linux-androideabi24:armeabi-v7a x86_64-linux-android24:x86_64; do
    abi=${t##*:}
    mkdir -p "lib/$abi"
    "$TC/${t%%:*}-clang++" -O3 -flto -std=c++17 -DNDEBUG -static-libstdc++ -fPIE -pie \
        -o "lib/$abi/libxeque.so" $SRC
    "$TC/llvm-strip" "lib/$abi/libxeque.so"
done

# 1b. Stockfish (opcional, só arm64): binário pré-compilado com a rede embutida.
# Fica fora do git pelo tamanho (~133 MB); se existir, entra como segundo motor.
if [ -f prebuilt/libstockfish-arm64.so ]; then
    cp prebuilt/libstockfish-arm64.so lib/arm64-v8a/libstockfish.so
    echo "Stockfish incluído (arm64)."
else
    echo "AVISO: prebuilt/libstockfish-arm64.so não encontrado; o app sai só com o Xeque."
fi

# 2. Página web (sem fontes externas: o app não acessa a internet)
cp ../web/engine-worker.js ../web/pieces.js ../web/engine.wasm "$OUT/assets/web/"
grep -v 'fonts.googleapis.com\|fonts.gstatic.com' ../web/index.html > "$OUT/assets/web/index.html"

# 3. Recursos e manifesto
"$BT/aapt2" compile --dir res -o "$OUT/res.zip"
"$BT/aapt2" link -I "$JAR" --manifest AndroidManifest.xml -A "$OUT/assets" "$OUT/res.zip" \
    --min-sdk-version 24 --target-sdk-version 34 --version-code 10 --version-name 3.7 -o "$OUT/base.apk"

# 4. Código Java -> dex
javac -encoding UTF-8 --release 8 -Xlint:-options -cp "$JAR" -d "$OUT/classes" src/com/xeque/app/*.java
"$BT/d8" --release --lib "$JAR" --min-api 24 --output "$OUT" $(find "$OUT/classes" -name '*.class')

# 5. Junta tudo, alinha e assina
cp "$OUT/base.apk" "$OUT/unsigned.apk"
(cd "$OUT" && zip -q unsigned.apk classes.dex)
zip -q -r "$OUT/unsigned.apk" lib
"$BT/zipalign" -p -f 4 "$OUT/unsigned.apk" "$OUT/aligned.apk"
KS=${XEQUE_KEYSTORE:-xeque.keystore}
if [ ! -f "$KS" ]; then
    keytool -genkeypair -keystore "$KS" -storepass xequexeque -keypass xequexeque -alias xeque \
        -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Xeque" >/dev/null 2>&1
fi
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:xequexeque --out Xeque.apk "$OUT/aligned.apk"
"$BT/apksigner" verify Xeque.apk
ls -l Xeque.apk
