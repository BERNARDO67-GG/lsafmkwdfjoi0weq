#!/usr/bin/env python3
"""Arena: coloca dois motores UCI para jogar entre si e mede a diferença de força.

Exemplos:
  python3 tools/arena.py ./xeque ./motor-do-irmao --jogos 100 --tempo 10+0.1
  python3 tools/arena.py ./xeque bin/xeque-v1 --jogos 400 --tempo 5+0.05 --sprt 0 10

Cada abertura de tools/aberturas.txt é jogada duas vezes, com as cores trocadas,
para que nenhum motor leve vantagem pela abertura sorteada.
Requer: pip install chess
"""

import argparse
import math
import os
import queue
import shlex
import sys
import threading
import time

import chess
import chess.engine
import chess.pgn

AQUI = os.path.dirname(os.path.abspath(__file__))


def carregar_aberturas(caminho):
    aberturas = []
    with open(caminho, encoding="utf-8") as f:
        for linha in f:
            linha = linha.strip()
            if not linha or linha.startswith("#"):
                continue
            tab = chess.Board()
            for san in linha.split():
                tab.push_san(san)  # erro aqui = abertura inválida no arquivo
            aberturas.append(tab.move_stack[:])
    return aberturas


def parse_tempo(txt):
    base, _, inc = txt.partition("+")
    return float(base), float(inc or 0)


def parse_opcoes(txt):
    opcoes = {}
    for par in filter(None, (txt or "").split(",")):
        nome, _, valor = par.partition("=")
        opcoes[nome.strip()] = valor.strip()
    return opcoes


def elo_de(pontos):
    pontos = min(max(pontos, 1e-6), 1 - 1e-6)
    return -400 * math.log10(1 / pontos - 1)


class Placar:
    def __init__(self):
        self.v = self.e = self.d = 0  # do ponto de vista do motor A
        self.motivos = {}
        self.decisao_sprt = None  # LLR no momento em que o SPRT decidiu
        self.trava = threading.Lock()

    @property
    def n(self):
        return self.v + self.e + self.d

    def elo(self):
        """Diferença de Elo (A - B) e margem de erro de 95%."""
        n = self.n
        if n == 0:
            return 0.0, 0.0
        s = (self.v + self.e / 2) / n
        var = (self.v * (1 - s) ** 2 + self.e * (0.5 - s) ** 2 + self.d * s ** 2) / n
        dp = math.sqrt(var / n)
        baixo, alto = elo_de(s - 1.96 * dp), elo_de(s + 1.96 * dp)
        return elo_de(s), (alto - baixo) / 2

    def llr(self, elo0, elo1):
        """Razão de log-verossimilhança do SPRT (aproximação normal)."""
        n = self.n
        if n == 0 or self.v + self.d == 0:
            return 0.0
        s = (self.v + self.e / 2) / n
        var = (self.v * (1 - s) ** 2 + self.e * (0.5 - s) ** 2 + self.d * s ** 2) / n
        if var <= 0:
            return 0.0
        s0 = 1 / (1 + 10 ** (-elo0 / 400))
        s1 = 1 / (1 + 10 ** (-elo1 / 400))
        return n * (s1 - s0) * (2 * s - s0 - s1) / (2 * var)


def jogar(motor_brancas, motor_pretas, abertura, base, inc, partida_id, max_lances):
    """Joga uma partida. Retorna (resultado '1-0'/'0-1'/'1/2-1/2', motivo, tabuleiro)."""
    tab = chess.Board()
    for lance in abertura:
        tab.push(lance)
    relogio = {chess.WHITE: base, chess.BLACK: base}
    motores = {chess.WHITE: motor_brancas, chess.BLACK: motor_pretas}
    vantagem = 0   # lances seguidos com avaliação decisiva concordante
    empatado = 0   # lances seguidos com avaliação perto de zero

    while True:
        if tab.is_checkmate():
            return ("0-1" if tab.turn == chess.WHITE else "1-0"), "xeque-mate", tab
        if tab.is_stalemate():
            return "1/2-1/2", "afogamento", tab
        if tab.is_insufficient_material():
            return "1/2-1/2", "material insuficiente", tab
        if tab.can_claim_threefold_repetition():
            return "1/2-1/2", "repetição", tab
        if tab.can_claim_fifty_moves():
            return "1/2-1/2", "50 lances", tab
        if tab.ply() >= max_lances * 2:
            return "1/2-1/2", "limite de lances", tab

        lado = tab.turn
        perdeu = "0-1" if lado == chess.WHITE else "1-0"
        limite = chess.engine.Limit(white_clock=relogio[chess.WHITE], black_clock=relogio[chess.BLACK],
                                    white_inc=inc, black_inc=inc)
        t0 = time.perf_counter()
        try:
            r = motores[lado].play(tab, limite, game=partida_id, info=chess.engine.INFO_SCORE)
        except (chess.engine.EngineError, chess.engine.EngineTerminatedError) as erro:
            return perdeu, f"motor falhou ({erro.__class__.__name__})", tab
        gasto = time.perf_counter() - t0
        relogio[lado] -= gasto
        if relogio[lado] < -0.1:  # pequena tolerância para a comunicação
            return perdeu, "tempo esgotado", tab
        relogio[lado] += inc

        if r.move is None or r.move not in tab.legal_moves:
            return perdeu, f"lance ilegal ({r.move})", tab
        tab.push(r.move)

        # Adjudicação para não perder tempo com partidas decididas
        placar = r.info.get("score")
        if placar is not None:
            cp = placar.white().score(mate_score=100000)
            if abs(cp) >= 1000:
                sinal = 1 if cp > 0 else -1
                vantagem = vantagem + sinal if vantagem * sinal >= 0 else sinal
                if abs(vantagem) >= 8:
                    return ("1-0" if cp > 0 else "0-1"), "adjudicado (vantagem decisiva)", tab
            else:
                vantagem = 0
            empatado = empatado + 1 if abs(cp) <= 10 and tab.ply() >= 80 else 0
            if empatado >= 16:
                return "1/2-1/2", "adjudicado (posição empatada)", tab


def main():
    ap = argparse.ArgumentParser(description="Partidas entre dois motores UCI.")
    ap.add_argument("motor_a", help="executável (ou comando) do motor A")
    ap.add_argument("motor_b", help="executável (ou comando) do motor B")
    ap.add_argument("--jogos", type=int, default=100, help="número de partidas (par)")
    ap.add_argument("--tempo", default="10+0.1", help="relógio por partida: base+incremento em segundos")
    ap.add_argument("--concorrencia", type=int, default=max(1, (os.cpu_count() or 2) - 1),
                    help="partidas simultâneas")
    ap.add_argument("--opcoes-a", default="", help="opções UCI do motor A, ex.: Hash=64,Threads=1")
    ap.add_argument("--opcoes-b", default="", help="opções UCI do motor B")
    ap.add_argument("--aberturas", default=os.path.join(AQUI, "aberturas.txt"))
    ap.add_argument("--pgn", default="", help="arquivo para salvar as partidas")
    ap.add_argument("--sprt", nargs=2, type=float, metavar=("ELO0", "ELO1"),
                    help="para quando houver confiança de que A - B >= ELO1 ou <= ELO0")
    ap.add_argument("--max-lances", type=int, default=200)
    ap.add_argument("--silencioso", action="store_true", help="mostra só o resumo final")
    args = ap.parse_args()

    base, inc = parse_tempo(args.tempo)
    aberturas = carregar_aberturas(args.aberturas)
    total = args.jogos + (args.jogos % 2)
    fila = queue.Queue()
    for i in range(total):
        fila.put(i)

    placar = Placar()
    parar = threading.Event()
    trava_pgn = threading.Lock()
    nomes = {}
    limites_sprt = (math.log(0.05 / 0.95), math.log(0.95 / 0.05))

    def abrir(cmd, opcoes):
        partes = shlex.split(cmd)
        if os.path.isfile(partes[0]):  # aceita "xeque" além de "./xeque"
            partes[0] = os.path.abspath(partes[0])
        motor = chess.engine.SimpleEngine.popen_uci(partes, stderr=open(os.devnull, "w"))
        validas = {k: v for k, v in opcoes.items() if k in motor.options}
        if validas:
            motor.configure(validas)
        return motor

    def trabalhador():
        try:
            a = abrir(args.motor_a, parse_opcoes(args.opcoes_a))
            b = abrir(args.motor_b, parse_opcoes(args.opcoes_b))
        except Exception as erro:
            print(f"Não consegui iniciar os motores: {erro}", file=sys.stderr)
            parar.set()
            return
        with placar.trava:
            if "a" not in nomes:
                na, nb = a.id.get("name", args.motor_a), b.id.get("name", args.motor_b)
                if na == nb:  # mesmo nome: usa o nome do arquivo
                    na, nb = os.path.basename(args.motor_a), os.path.basename(args.motor_b)
                nomes["a"], nomes["b"] = na, nb
        try:
            while not parar.is_set():
                try:
                    i = fila.get_nowait()
                except queue.Empty:
                    break
                abertura = aberturas[(i // 2) % len(aberturas)]
                a_brancas = i % 2 == 0
                brancas, pretas = (a, b) if a_brancas else (b, a)
                resultado, motivo, tab = jogar(brancas, pretas, abertura, base, inc, object(), args.max_lances)
                if motivo.startswith("motor falhou"):
                    # quem caiu perde a partida; reinicia os dois motores
                    for m in (a, b):
                        try:
                            m.quit()
                        except Exception:
                            pass
                    a = abrir(args.motor_a, parse_opcoes(args.opcoes_a))
                    b = abrir(args.motor_b, parse_opcoes(args.opcoes_b))

                pontos_a = {"1-0": 1.0, "0-1": 0.0}.get(resultado, 0.5)
                if not a_brancas:
                    pontos_a = 1 - pontos_a
                with placar.trava:
                    if pontos_a == 1:
                        placar.v += 1
                    elif pontos_a == 0:
                        placar.d += 1
                    else:
                        placar.e += 1
                    placar.motivos[motivo] = placar.motivos.get(motivo, 0) + 1
                    elo, margem = placar.elo()
                    linha = (f"Jogo {placar.n:>4}/{total}: {nomes['a']} {placar.v} vitórias, "
                             f"{placar.e} empates, {placar.d} derrotas | Elo {elo:+.0f} ± {margem:.0f}")
                    if args.sprt:
                        llr = placar.llr(*args.sprt)
                        linha += f" | LLR {llr:+.2f} ({limites_sprt[0]:.2f}, {limites_sprt[1]:.2f})"
                        if llr <= limites_sprt[0] or llr >= limites_sprt[1]:
                            if placar.decisao_sprt is None:
                                placar.decisao_sprt = llr  # as partidas ainda em andamento podem mexer um pouco no LLR
                            parar.set()
                    if not args.silencioso:
                        print(linha, flush=True)

                if args.pgn:
                    jogo = chess.pgn.Game.from_board(tab)
                    jogo.headers.update({
                        "Event": "Arena Xeque", "Round": str(i + 1),
                        "White": nomes["a"] if a_brancas else nomes["b"],
                        "Black": nomes["b"] if a_brancas else nomes["a"],
                        "Result": resultado, "Termination": motivo,
                        "TimeControl": args.tempo,
                    })
                    with trava_pgn, open(args.pgn, "a", encoding="utf-8") as f:
                        print(jogo, file=f, end="\n\n")
        finally:
            for m in (a, b):
                try:
                    m.quit()
                except Exception:
                    pass

    inicio = time.time()
    threads = [threading.Thread(target=trabalhador, daemon=True) for _ in range(args.concorrencia)]
    for t in threads:
        t.start()
    try:
        for t in threads:
            t.join()
    except KeyboardInterrupt:
        parar.set()
        print("\nInterrompido; aguardando as partidas em andamento…")
        for t in threads:
            t.join()

    elo, margem = placar.elo()
    print("\n=== Resultado ===")
    print(f"{nomes.get('a', 'A')} contra {nomes.get('b', 'B')}, {placar.n} partidas, "
          f"relógio {args.tempo}, {time.time() - inicio:.0f} s")
    print(f"Vitórias {placar.v}, empates {placar.e}, derrotas {placar.d} "
          f"(pontuação {100 * (placar.v + placar.e / 2) / max(placar.n, 1):.1f}%)")
    print(f"Diferença de Elo: {elo:+.0f} ± {margem:.0f} (95% de confiança)")
    if args.sprt:
        llr = placar.llr(*args.sprt)
        decisivo = placar.decisao_sprt if placar.decisao_sprt is not None else llr
        if decisivo >= limites_sprt[1]:
            veredito = f"A é mais forte (H1: ganho de pelo menos {args.sprt[1]:.0f} Elo aceito)"
        elif decisivo <= limites_sprt[0]:
            veredito = f"Sem ganho de {args.sprt[1]:.0f} Elo (H0 aceito)"
        else:
            veredito = "inconclusivo: faltam partidas"
        print(f"SPRT [{args.sprt[0]:.0f}, {args.sprt[1]:.0f}]: LLR {llr:+.2f} → {veredito}")
    print("Términos: " + ", ".join(f"{k}: {v}" for k, v in sorted(placar.motivos.items(), key=lambda x: -x[1])))


if __name__ == "__main__":
    main()
