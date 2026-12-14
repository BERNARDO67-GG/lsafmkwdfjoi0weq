# Xeque: motor de xadrez em C++

Motor de xadrez com protocolo **UCI** e modo de jogo no terminal.

## A História do Xeque

O Xeque não começou com a ideia de ser um dos melhores motores do mundo. Começou dentro de casa, entre eu e meu irmão.

A gente sempre jogou xadrez junto, mas teve uma época que começou a jogar muito mais. Foi aí que meu irmão teve a ideia: criar um motor de xadrez pra botar os dois pra competir, um contra o outro. A gente tava até numa viagem quando começou a mexer nisso.

O motor dele se chamava Stock Heitor. O nome é uma brincadeira — Heitor é o nome dele, e "Stock" porque por baixo era só o Stockfish rodando.

A primeira coisa que eu pedi foi simples assim: "vamos criar um motor de xadrez". E a gente foi. Virou até um aplicativo, e a meta era clara desde o começo: fazer o nosso enfrentar o do meu irmão e deixar o nosso cada vez mais forte.

No início o nosso era fraquinho. O primeiro rating que a gente mediu foi uns 2350. E eu fiquei meio obcecado com esse número — o tempo todo eu perguntava "tá acabando? qual que tá o rating agora?". Deve ter sido a pergunta que eu mais fiz no projeto inteiro.

A gente começou tentando fazer tudo no celular. Só que logo bateu na parede: o Stockfish é forte demais, não dava pra competir com um motorzinho rodando no telefone. A coisa precisou crescer.

O grande salto foi a rede neural. A cada rodada de treino o motor ficava mais forte, e o rating foi subindo degrau por degrau.

Pra fazer os dois motores se enfrentarem, meu irmão me mandou o protocolo do Bluetooth dele — e eu fiquei cagando de medo de implementar aquilo. No fundo era tudo zoeira entre a gente, mas na hora de montar a conexão eu morria de medo de deixar escapar alguma coisa nossa no meio que desse vantagem pro nosso lado. Eu não queria isso. Se fosse pra ganhar, tinha que ser limpo.

A disputa de verdade contra o Stock Heitor foi tensa. Cada lance meu demorava mais de um minuto, e eu com um medo danado de perder. Deu empate — acabou peça dos dois lados até não sobrar quase nada. E aí veio a parte mais engraçada: meu irmão simplesmente desistiu da ideia e largou o Stock Heitor. No fim das contas, o Xeque nunca chegou a ganhar do rival. O rival desistiu antes.

Teve também o banho de realidade: quando a gente botou o Xeque 3.3 contra o Stockfish de verdade, o placar foi 0 vitórias, 1 empate e 39 derrotas. Doeu, mas foi importante — mostrou o tamanho do mundo lá em cima.

E, mesmo assim, teve a hora que eu percebi o quanto o Xeque tinha ficado forte. Foi quando eu vi os números lado a lado: o nosso já tava em uns 3000, e o Stockfish, o melhor do mundo, em 3650. Só 650 de diferença. Pra um motor que começou em 2350, feito em casa, aquilo me pegou.

Mas eu não larguei. Continuei caçando falha, adicionando coisa, arrumando o Bluetooth e treinando — por um tempo até pelo meu próprio celular. E o momento que eu percebi que aquilo tinha deixado de ser brincadeira foi quando botei meu próprio PC na jogada. Quando caiu a ficha de que eu tinha colocado um processador inteiro só pra treinar o Xeque, eu pensei: isso aqui virou uma loucura. Já não era mais só pra ganhar do meu irmão.

Hoje o objetivo é um só: deixar o Xeque o mais forte que der. E, de quebra, somar com a comunidade brasileira de xadrez — que ainda é um mundo pequeno aqui, mas que não para de crescer, ainda mais agora com as redes sociais.

O nome ficou Xeque, de "check", o xeque do xadrez. Brasileiro, e vai continuar assim.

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
cadastre o executável `xeque` como motor UCI. Opções: `Hash` (MB), `Threads` e `Clear Hash`.

Comandos extras no modo UCI: `d` (mostra o tabuleiro), `eval`, `perft N`, `bench N`, `play`, `help`.

## Arena: duelo entre motores

`tools/arena.py` coloca dois motores UCI para jogar entre si (requer `pip install chess`).
Cada abertura de `tools/aberturas.txt` é jogada duas vezes, com as cores trocadas.

```bash
# Duelo contra outro motor (qualquer motor que fale UCI)
python3 tools/arena.py ./xeque /caminho/do/outro-motor --jogos 100 --tempo 10+0.1

# Testar se uma mudança melhorou o motor (para sozinho quando há confiança estatística)
python3 tools/arena.py ./xeque bin/xeque-anterior --jogos 1000 --tempo 5+0.05 --sprt 0 10
```

Opções úteis: `--concorrencia N` (partidas simultâneas), `--opcoes-a "Hash=64,Threads=1"`,
`--pgn partidas.pgn` (salva as partidas). O resultado mostra vitórias, empates, derrotas e a
diferença de Elo com margem de erro de 95%.

Para um duelo justo, os dois motores devem usar o mesmo relógio, `Threads=1`
e a mesma quantidade de memória (`Hash`).

## Como funciona

| Parte | Arquivo | Técnicas |
|---|---|---|
| Tabuleiro | `position.*`, `bitboard.*` | bitboards com magic bitboards, hash Zobrist, avaliação posicional incremental, SEE |
| Geração de lances | `position.cpp` | pseudo-legais + verificação de legalidade ao executar |
| Avaliação | `eval.cpp` | tabelas PeSTO com fase de jogo, peões (passados, dobrados, isolados), mobilidade, colunas abertas, par de bispos, escudo do rei |
| Busca | `search.cpp` | aprofundamento iterativo, PVS, janela de aspiração, Lazy SMP (várias threads), lance nulo, LMR, LMP, razoring, podas de futilidade e por SEE, extensões singulares, killers, contra-lance, histórico e histórico de continuação, quiescência com TT |
| Tabela de transposição | `tt.cpp` | baldes de 2 registros, idade de busca, acesso sem travas entre threads |
| Protocolo | `uci.cpp` | UCI com busca em thread separada (suporta `stop`) |
| Terminal | `play.cpp` | partida interativa |
| Testes | `perft.cpp` | suíte perft e bench |

## Ideias para evoluir

- Ajuste automático dos pesos da avaliação (Texel tuning) com partidas da arena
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
