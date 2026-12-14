#!/bin/bash
# Gera dados de treino FUNDOS em paralelo (1 processo por núcleo).
# Uso: tools/gerar_dados.sh <pasta_saida> <jogos_por_processo> <nós_por_lance> [n_processos]
set -e
OUT=${1:-dados}
GAMES=${2:-30000}
NODES=${3:-50000}
N=${4:-$(nproc)}
mkdir -p "$OUT"
echo "Gerando: $N processos x $GAMES jogos, $NODES nós/lance (~profundidade 14) -> $OUT/"
for i in $(seq 1 "$N"); do
  ./xeque datagen "$OUT/parte$i.txt" "$GAMES" "$((1000 + i))" "$NODES" > "$OUT/log$i.txt" 2>&1 &
done
echo "Lançados $N processos. PIDs: $(jobs -p | tr '\n' ' ')"
echo "Acompanhe com: wc -l $OUT/parte*.txt"
wait
echo "CONCLUIDO. Total de posicoes:"
cat "$OUT"/parte*.txt | wc -l
