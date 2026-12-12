# Xeque: motor de xadrez em C++

Motor de xadrez com protocolo **UCI** e modo de jogo no terminal.

## Compilar

```bash
make            # gera o executável ./xeque
make test       # valida a geração de lances (perft)
make bench      # teste de velocidade da busca
```

Requer g++ ou clang com suporte a C++17.

## Usar

**Jogar no terminal:**

```bash
./xeque play
```

Os lances podem ser digitados em notação UCI (`e2e4`, `e7e8q`) ou algébrica
(`e4`, `Cf3`/`Nf3`, `exd5`, `O-O`). Comandos: `ajuda`, `voltar`, `dica`, `fen`, `virar`, `sair`.

**Em uma interface gráfica (Arena, Cute Chess, BanksiaGUI, lichess-bot…):**
cadastre o executável `xeque` como motor UCI. Opções: `Hash` (MB) e `Clear Hash`.

Comandos extras no modo UCI: `d` (mostra o tabuleiro), `eval`, `perft N`, `bench N`, `play`, `help`.

## Como funciona

| Parte | Arquivo | Técnicas |
|---|---|---|
| Tabuleiro | `position.*`, `bitboard.*` | bitboards, hash Zobrist, lances codificados em 16 bits |
| Geração de lances | `position.cpp` | pseudo-legais + verificação de legalidade ao executar |
| Avaliação | `eval.cpp` | tabelas PeSTO com fase de jogo, peões (passados, dobrados, isolados), mobilidade, colunas abertas, par de bispos, escudo do rei |
| Busca | `search.cpp` | aprofundamento iterativo, PVS, janela de aspiração, tabela de transposição, lance nulo, LMR, poda de futilidade, killers, histórico, quiescência |
| Protocolo | `uci.cpp` | UCI com busca em thread separada (suporta `stop`) |
| Terminal | `play.cpp` | partida interativa |
| Testes | `perft.cpp` | suíte perft e bench |

## Ideias para evoluir

- Magic bitboards (geração de ataques mais rápida)
- SEE (avaliação estática de trocas) para ordenar e podar capturas
- Busca em várias threads (Lazy SMP)
- Avaliação mais rica (segurança do rei, ameaças) ou uma rede neural NNUE
- Livro de aberturas e tabelas de finais (Syzygy)

## App (navegador)

A pasta `app/` tem o app gráfico: o mesmo motor compilado para WebAssembly,
rodando num Web Worker, com tabuleiro de clicar ou arrastar, cinco níveis,
dica, voltar lance, barra de avaliação, lista de lances e modo para duas pessoas.

```bash
./app/build.sh                         # gera app/web/engine.wasm
cd app/web && python3 -m http.server   # abra http://localhost:8000
```

Para compilar o WebAssembly no Ubuntu:
`apt install wasi-libc libc++-18-dev-wasm32 libclang-rt-18-dev-wasm32 binaryen`.
