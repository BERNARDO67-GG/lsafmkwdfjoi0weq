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

## Experimentos que FALHARAM no SPRT (não repetir às cegas)
- Xeque 3.5 do zero (5,3M profundos): **−280 Elo** (pouca data).
- rede8 fine-tune do rede6 (5,3M profundos): **−193 Elo** (pouca data; profundo não ajuda).
- ProbCut na busca: **−11 Elo** (neutro). Fica atrás da macro `XQ_PROBCUT=0`.
- Lição: a busca já é madura (PVS, null-move, RFP, LMR, históricos, etc.). Ganho real =
  **rede maior + muito mais data**.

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
- Treinar: `[REDE_INICIAL=rede6.bin] [LR_MAX=0.0003] ./treino saida.bin <epocas> <arquivos...>`
  (REDE_INICIAL = fine-tune/warm-start; sem ela = do zero).
- SPRT: `python3 tools/arena.py A B --jogos 2000 --tempo 8+0.08 --concorrencia 14 --sprt 0 10 --opcoes-a Hash=32,Threads=1 --opcoes-b Hash=32,Threads=1`.
  Placar/Elo do ponto de vista de **A**. **LLR→+2.94 = A aprovado; →−2.94 = reprovado.**
- Testar rede sem recompilar: `--opcoes-a EvalFile=rede.bin` (o motor carrega .bin em runtime).

## Estado atual (ATUALIZAR a cada avanço)
- Gerando data rápida (5000 nós) em `dados_rapido/`. Chegamos a **18,87M** quando o PC
  foi **desligado na mão com ~1h25 por causa de tempestade com raios** (não foi falha
  técnica — decisão certa pra proteger o PC). Relançar com seeds novas pra chegar em
  ~150-200M e treinar o **512**. Dados antigos: dados/ (447k), dados2/ (4,88M),
  dados3/ (570k) — profundos, somam ~5,9M. Só gerar com tempo firme; se cair raio,
  desligar sem medo (dados já gerados ficam salvos, geração é cumulativa).
