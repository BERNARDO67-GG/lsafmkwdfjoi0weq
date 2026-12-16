# Xeque — memória do projeto (ler toda sessão, manter atualizado)

## O que é
Xeque é um motor de xadrez feito **do zero pelo Bernardo** (o usuário): C++ UCI + NNUE,
app web (WASM) e APK Android com partida Bluetooth no protocolo "Stock Heitor".
**O projeto começou há menos de uma semana** (dez/2026) — desenvolvimento intenso e rápido.

## Objetivo
Deixar o Xeque o mais forte possível. Teto realista acordado: **~3400** (escala estilo
CCRL, não FIDE). O gargalo é o **tempo de teste SPRT**, não o treino.

## Regras de trabalho (IMPORTANTES)
- **Falar SEMPRE em português.** Inglês só em termos técnicos.
- O e-mail do Bernardo é privado — nunca mandar pra serviços externos.
- **Claude NÃO tem acesso direto ao PC do Bernardo (o Xeon).** O Bernardo roda os comandos
  no WSL e cola o resultado. Claude dá comandos prontos pra colar; é "as mãos" dele à distância.
- A integração no repo (embutir rede, recompilar, versão, app) é trabalho do Claude, no repo.
- Commits locais: autor **"Xeque" <xeque@localhost>**. **NÃO dar push nem abrir PR sem o
  Bernardo pedir.** (O "Unverified" no GitHub é cosmético e proposital.)
- Avisos críticos (dormir, não reiniciar o PC): CAIXA ALTA + emoji, só no momento genuíno.
- Irmão = **Heitor** ("Stock Heitor" = o motor dele, Stockfish no celular). **Jogar LIMPO**:
  nada de forjar mensagens do protocolo ou mexer no aparelho dele. Analisar o APK dele é ok.

## Hardware (o Xeon do Bernardo)
- Intel Xeon E5-2680 v4: **14 núcleos / 28 threads**. WSL2 (Ubuntu), host Bernardo-PC,
  usuário "be", repo em **~/xeque-repo**.
- Disco real = C: do Windows, **~192 GB livres**. (O `df` do WSL mostra ~952G = disco
  virtual, enganoso. O que vale é a linha do /mnt/c.)
- Senha sudo: o Bernardo digita quando um comando precisar (NUNCA gravar a senha aqui).
- **PERIGO:** aplicar mudança no WSL Settings (memória/CPU), `wsl --shutdown` ou reiniciar
  o PC mata a VM e para a geração. Só abrir e olhar é seguro. Fechar terminal é seguro
  (setsid segura os processos). O PC não dorme (standby = Nunca, já configurado).

## Redes NNUE (documentado no código)
- Arquitetura: **(768→256)x2→1, SCReLU**. QA=255, QB=64, SCALE=400. LAMBDA=0.75.
- Rede 4 = Xeque 3.2; Rede 5 = Xeque 3.3 (+86 Elo).
- **Rede 6 = Xeque 3.4 = CAMPEÃO ATUAL, treinada com 62,6M de posições de autojogo.**
  Esses 62,6M se acumularam ao longo de VÁRIAS gerações durante os ~5 dias do projeto
  (não foi um run único). Força atual ~3000-3100.
- `rede6.bin` não está no git (bin/ é gitignored); dá pra recriar de `src/net.inc.bak`
  (net.inc = int16 little-endian; 197378 valores = 394756 bytes).

## Experimentos no SPRT (vs rede6 = Xeque 3.4)
- Xeque 3.5 do zero (5,3M profundos): **−280 Elo** (pouca data).
- rede8 fine-tune do rede6 (5,3M profundos): **−193 Elo** (pouca data; profundo não ajuda em pouco volume).
- ProbCut na busca: **−11 Elo** (neutro). Fica atrás da macro `XQ_PROBCUT=0`. Busca já é madura.
- rede 256 em 67M **fast (5000 nós)**: buffer 2M = **−144**; buffer 30M = **−59**.
  → **EMBARALHAMENTO vale ~85 Elo!** Quanto melhor o shuffle, melhor a rede. Por isso o
  treinador agora lê em round-robin (mistura os 28 arquivos). Com shuffle bom, a fast data
  está só **−59 atrás** do rede6 em 67M — perto. Mais volume + rede maior deve passar.
- Lição geral: ganho real = **mais volume + rede maior + shuffle bom**. O rede6 (62,6M) é
  quase certo data PROFUNDA (gerar_dados.sh default = 50000 nós).

## Estratégia de data (de 3 pesquisas — set/dez 2026)
- **Volume > profundidade.** Gerar RASO e RÁPIDO: **5000 nós/lance** (não 50000).
  Ritmo medido no Xeon: **~3.760 pos/s**. Então 62,6M em ~4,6h, 200M em ~15h.
- Filtragem do datagen.cpp já é boa (pula xeque, lance tático, placar extremo). Não mexer.
- Rede **256 satura ~80-150M** (rede6 já tem 62,6M). Rede **512 precisa de 200M+**.
  Rede **1024 precisa de ~1B**.
- Plano: gerar ~150-200M → treinar **512** → SPRT vs rede6 (**PORTÃO DE DECISÃO**).
  Se o 512 ganhar → juntar rumo a 1B e treinar **1024**. Dados são cumulativos (treinar não apaga).

## Comandos-chave (no Xeon, em ~/xeque-repo)
- Gerar: `for i in $(seq 1 28); do setsid ./xeque-3.4 datagen "dados_rapido/parte$i.txt" 1000000 $((SEED+i)) 5000 > "dados_rapido/log$i.txt" 2>&1 < /dev/null & done`
  (usar SEED novo cada vez pra não duplicar jogos).
- Contar: `wc -l ~/xeque-repo/dados_rapido/parte*.txt | tail -1`
- Treinar (treinador faz STREAMING do disco + round-robin, não carrega tudo na RAM):
  `[BUFFER=30000000] [REDE_INICIAL=x.bin] [LR_MAX=0.0003] ./treino saida.bin <epocas> <arquivos...>`
  BUFFER grande = shuffle melhor (vale Elo!). REDE_INICIAL = fine-tune; sem ela = do zero.
  Compilar: `g++ -O3 -march=native -fopenmp -std=c++17 [-DXQ_HID=1024] -o treino tools/treino_nnue.cpp -pthread`
- HID (tamanho da rede) é macro `XQ_HID` no treinador E no motor (src/nnue.h), default 256.
  Pra rede 1024: compilar OS DOIS com `-DXQ_HID=1024`. O net.inc embutido é 256, então um
  motor 1024 ignora o embutido (tamanho diferente) — testar o .bin 1024 via `EvalFile`.
- SPRT: `python3 tools/arena.py A B --jogos 2000 --tempo 8+0.08 --concorrencia 14 --sprt 0 10 --opcoes-a Hash=32,Threads=1 --opcoes-b Hash=32,Threads=1`.
  Placar/Elo do ponto de vista de **A**. **LLR→+2.94 = A aprovado; →−2.94 = reprovado.**
- Testar rede sem recompilar: `--opcoes-a EvalFile=rede.bin` (o motor carrega .bin em runtime).

## PLANO ATUAL: rede 1024 (decidido pelo Bernardo)
A fast data (5000 nós) com shuffle bom está só **−59 atrás do rede6 em 67M**. Aposta:
acumular MUITA fast data (rumo a ~1B) e treinar uma rede **1024** (volume + capacidade pra
passar o rede6). Fast é a escolha certa: só ela chega no ~1B que um 1024 precisa (profundo
levaria semanas). É aposta, não garantia — mas é o caminho coerente.

### Procedimento pra treinar o 1024 (quando houver data suficiente, ~300M-1B)
Raw base: `https://raw.githubusercontent.com/BERNARDO67-GG/lsafmkwdfjoi0weq/v3`
1. Pausar geração: `cd ~/xeque-repo && pkill -f datagen`
2. Treinador 1024: `curl -fsSL <raw>/tools/treino_nnue.cpp -o tools/treino_nnue.cpp && g++ -O3 -march=native -fopenmp -std=c++17 -DXQ_HID=1024 -o treino1024 tools/treino_nnue.cpp -pthread`
3. Treinar (horas — 4x a rede, muita data): `BUFFER=30000000 ./treino1024 rede1024.bin 20 dados_rapido/parte*.txt`
4. Motor 1024: `curl -fsSL <raw>/src/nnue.h -o src/nnue.h && g++ -O3 -march=native -flto -std=c++17 -DNDEBUG -DXQ_HID=1024 -o xeque1024 src/*.cpp -pthread -flto`
5. SPRT: `python3 tools/arena.py ./xeque1024 ./xeque-3.4 --jogos 2000 --tempo 8+0.08 --concorrencia 14 --sprt 0 10 --opcoes-a Hash=32,Threads=1,EvalFile=rede1024.bin --opcoes-b Hash=32,Threads=1`
6. Se ganhar (LLR→+2.94) → novo campeão: embutir rede1024 no net.inc (HID=1024), bump de versão, atualizar app.

## Estado atual (ATUALIZAR a cada avanço)
- Geração **fast (5000 nós)** rodando em `dados_rapido/`, acumulando rumo a ~1B pro 1024.
  Roda no Xeon, **independente do limite de cloud**. Dados cumulativos (treinar não apaga).
- Infra pronta e commitada: treinador faz **streaming + round-robin**; **HID configurável**
  (256 default; `-DXQ_HID=1024` no treinador e no motor).
- Campeão = **rede6 (Xeque 3.4)**. Dados antigos profundos: ~5,9M (dados/dados2/dados3).
- Regra: só gerar com tempo firme (raio → desligar sem medo, dados salvos).
