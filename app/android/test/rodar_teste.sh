#!/usr/bin/env bash
# Teste do protocolo Bluetooth sem Bluetooth: o Xeque conversa com um "outro app"
# simulado por um socket TCP local. Uso: app/android/test/rodar_teste.sh [motor]
set -euo pipefail
cd "$(dirname "$0")/.."
MOTOR=${1:-../../xeque}
OUT=$(mktemp -d)
javac -encoding UTF-8 -d "$OUT" src/com/xeque/app/Protocol.java src/com/xeque/app/UciEngine.java \
    src/com/xeque/app/LineLink.java src/com/xeque/app/MatchSession.java test/com/xeque/app/ProtocolTest.java
java -Dstdout.encoding=UTF-8 -cp "$OUT" com.xeque.app.ProtocolTest "$MOTOR"
