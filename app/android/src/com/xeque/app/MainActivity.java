package com.xeque.app;

import android.Manifest;
import android.app.Activity;
import android.app.ActivityManager;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothManager;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.webkit.JavascriptInterface;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.util.HashMap;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Tela única: o app web do Xeque (tabuleiro, motor em WebAssembly para jogar
 * contra a pessoa) dentro de um WebView, mais a ponte "XequeAndroid" para as
 * partidas por Bluetooth, em que joga o motor nativo (mais rápido) via UCI.
 */
public final class MainActivity extends Activity {
    private static final String HOST = "appassets.androidplatform.net";
    private static final int REQ_BT = 7;

    private WebView web;
    private final ExecutorService bg = Executors.newSingleThreadExecutor();
    private final ExecutorService reviewer = Executors.newSingleThreadExecutor();  // revisão de partida
    private UciEngine engine;               // juiz (Xeque), sempre
    private UciEngine brain;                // cérebro (Stockfish) quando escolhido, senão null
    private boolean engineIsStockfish;      // o cache atual foi montado com o cérebro Stockfish
    private volatile boolean useStockfish;  // escolha da tela para a próxima partida
    private BtLink bt;
    private MatchSession session;
    private volatile LineLink link;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        web = new WebView(this);
        setContentView(web);
        WebSettings ws = web.getSettings();
        ws.setJavaScriptEnabled(true);
        ws.setDomStorageEnabled(true);
        ws.setAllowFileAccess(false);
        ws.setAllowContentAccess(false);
        web.setWebViewClient(new WebViewClient() {
            @Override
            public WebResourceResponse shouldInterceptRequest(WebView view, WebResourceRequest req) {
                Uri u = req.getUrl();
                if (!HOST.equals(u.getHost())) return null;
                String path = u.getPath() == null || u.getPath().equals("/") ? "index.html" : u.getPath().substring(1);
                try {
                    InputStream in = getAssets().open("web/" + path);
                    WebResourceResponse r = new WebResourceResponse(mime(path), "utf-8", in);
                    Map<String, String> h = new HashMap<>();
                    h.put("Access-Control-Allow-Origin", "https://" + HOST);
                    r.setResponseHeaders(h);
                    return r;
                } catch (IOException e) {
                    return new WebResourceResponse("text/plain", "utf-8", 404, "Not Found", null, null);
                }
            }

            @Override
            public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest req) {
                return !HOST.equals(req.getUrl().getHost());  // não navega para fora do app
            }
        });
        web.addJavascriptInterface(new Bridge(), "XequeAndroid");
        web.loadUrl("https://" + HOST + "/index.html");
    }

    private static String mime(String path) {
        if (path.endsWith(".html")) return "text/html";
        if (path.endsWith(".js")) return "text/javascript";
        if (path.endsWith(".wasm")) return "application/wasm";
        if (path.endsWith(".css")) return "text/css";
        if (path.endsWith(".png")) return "image/png";
        if (path.endsWith(".svg")) return "image/svg+xml";
        return "application/octet-stream";
    }

    /** Evento para a página: window.xqBt(tipo, dados). Os textos vão como JSON (escapados). */
    private void emit(String type, JSONObject data) {
        String js = "window.xqBt && window.xqBt(" + JSONObject.quote(type) + "," + data + ")";
        web.post(() -> web.evaluateJavascript(js, null));
    }

    private static JSONObject obj(Object... kv) {
        JSONObject o = new JSONObject();
        try {
            for (int i = 0; i + 1 < kv.length; i += 2) o.put((String) kv[i], kv[i + 1]);
        } catch (JSONException ignored) {
        }
        return o;
    }

    private BluetoothAdapter adapter() {
        BluetoothManager m = (BluetoothManager) getSystemService(BLUETOOTH_SERVICE);
        return m == null ? null : m.getAdapter();
    }

    private String[] btPermissions() {
        if (Build.VERSION.SDK_INT >= 31)
            return new String[] {Manifest.permission.BLUETOOTH_CONNECT, Manifest.permission.BLUETOOTH_SCAN};
        return new String[0];  // até o Android 11 as permissões de Bluetooth são concedidas na instalação
    }

    private boolean hasBtPermissions() {
        for (String p : btPermissions())
            if (checkSelfPermission(p) != PackageManager.PERMISSION_GRANTED) return false;
        return true;
    }

    @Override
    public void onRequestPermissionsResult(int code, String[] perms, int[] results) {
        if (code == REQ_BT) emit("perm", obj("ok", hasBtPermissions()));
    }

    private String libDir() {
        return getApplicationInfo().nativeLibraryDir;
    }

    /** O Stockfish só existe em arm64; em outros aparelhos sobra o Xeque. */
    private boolean stockfishAvailable() {
        return new File(libDir() + "/libstockfish.so").exists();
    }

    private void closeEngines() {
        if (engine != null) engine.close();
        if (brain != null) brain.close();
        engine = null;
        brain = null;
    }

    /**
     * Prepara os motores. O Xeque é sempre o juiz (valida lances e detecta fim).
     * Quando o lado local é motor e o Stockfish está escolhido, cria também o
     * Stockfish como cérebro, com ponder ligado; aí o Xeque fica só de juiz,
     * com configuração mínima. Senão, o próprio Xeque joga.
     */
    private void prepareEngines(boolean engineWillPlay) throws IOException {
        boolean wantBrain = engineWillPlay && useStockfish && stockfishAvailable();
        if (engine != null && engineIsStockfish != wantBrain) closeEngines();
        if (engine == null) {
            if (wantBrain) {
                engine = new UciEngine(libDir() + "/libxeque.so", 16, 1);  // juiz: não busca
                int[] r = engineResources(true);
                brain = new UciEngine(libDir() + "/libstockfish.so", r[1], r[0]);
                brain.send("setoption name Ponder value true");
            } else {
                int[] r = engineResources(false);
                engine = new UciEngine(libDir() + "/libxeque.so", r[1], r[0]);
            }
            engineIsStockfish = wantBrain;
        }
    }

    /**
     * Mede o aparelho na hora e escolhe núcleos e memória deixando folga,
     * para não travar o sistema nem os outros apps. Num celular de 8 núcleos
     * usa 4 threads (os fortes + 2) e deixa 4 livres; o hash acompanha a
     * memória livre, com teto.
     */
    private int[] engineResources(boolean sf) {
        int cores = Math.max(1, Runtime.getRuntime().availableProcessors());
        int threads = sf ? Math.max(2, Math.min(cores - 2, (cores + 1) / 2))
                         : Math.max(1, Math.min(4, cores / 2));
        if (threads < 1) threads = 1;

        long availMb = 512;
        try {
            ActivityManager am = (ActivityManager) getSystemService(ACTIVITY_SERVICE);
            ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
            am.getMemoryInfo(mi);
            availMb = mi.availMem / (1024 * 1024);
        } catch (Exception ignored) {
        }
        int cap = sf ? 512 : 128;                       // teto; não precisa de mais numa partida
        int hash = (int) Math.max(64, Math.min(cap, availMb / 6));  // 1/6 da memória livre
        return new int[]{threads, hash};
    }

    private void closeMatch() {
        if (session != null) session.shutdown();
        session = null;
        if (bt != null) bt.close();
        bt = null;
        link = null;
    }

    /** Liga a sessão à tela e ao Bluetooth. A sessão existe antes da conexão: nenhuma linha se perde. */
    private void openMatch(boolean host, boolean useEngine, String name, long minMoveMs, Runnable onConnected) throws IOException {
        closeMatch();
        MatchSession.Listener ui = new MatchSession.Listener() {
            @Override public void onLog(boolean outgoing, String line) {
                emit("log", obj("out", outgoing, "line", line));
            }
            @Override public void onStart(boolean localWhite, int tc, boolean localEngine, String opp, boolean oppEngine) {
                emit("start", obj("white", localWhite, "tc", tc, "base", Protocol.TIME_CONTROLS[tc][0],
                        "inc", Protocol.TIME_CONTROLS[tc][1], "engine", localEngine, "opp", opp,
                        "oppEngine", oppEngine, "host", host));
            }
            @Override public void onMove(String uci, boolean byLocal, long w, long b, boolean whiteToMove) {
                emit("move", obj("uci", uci, "local", byLocal, "w", w, "b", b, "whiteToMove", whiteToMove));
            }
            @Override public void onEnd(String result, String reason) {
                emit("end", obj("result", result, "reason", reason));
            }
            @Override public void onIgnored(String line, String why) {
                emit("ignored", obj("line", line, "why", why));
            }
        };
        prepareEngines(useEngine);
        final MatchSession s = new MatchSession(host, engine, line -> {
            LineLink l = link;
            if (l != null) l.send(line);
        }, ui, useEngine, name, 150);
        s.setBrain(brain);  // Stockfish (se escolhido) escolhe o lance e pondera; null = o Xeque joga
        s.setMinMoveTime(minMoveMs);
        session = s;
        bt = new BtLink(adapter(), new BtLink.Callback() {
            @Override public void onConnected(String deviceName, LineLink l) {
                link = l;
                emit("connected", obj("name", deviceName));
                if (onConnected != null) onConnected.run();
            }
            @Override public void onLine(String line) { s.onLine(line); }
            @Override public void onClosed(String reason) {
                s.connectionLost(reason);
                emit("closed", obj("reason", reason));
            }
            @Override public void onError(String message) { emit("error", obj("message", message)); }
        });
    }

    /** Métodos chamados pela página (em uma thread do WebView, nunca a principal). */
    final class Bridge {
        @JavascriptInterface
        public boolean hasBluetooth() {
            return adapter() != null;
        }

        @JavascriptInterface
        public boolean isEnabled() {
            BluetoothAdapter a = adapter();
            return a != null && a.isEnabled();
        }

        @JavascriptInterface
        public void requestPermissions() {
            if (hasBtPermissions()) emit("perm", obj("ok", true));
            else runOnUiThread(() -> MainActivity.this.requestPermissions(btPermissions(), REQ_BT));
        }

        @JavascriptInterface
        public String pairedDevices() {
            JSONArray arr = new JSONArray();
            BluetoothAdapter a = adapter();
            if (a == null || !hasBtPermissions()) return arr.toString();
            try {
                for (BluetoothDevice d : a.getBondedDevices())
                    arr.put(obj("name", d.getName() == null ? d.getAddress() : d.getName(), "address", d.getAddress()));
            } catch (SecurityException ignored) {
            }
            return arr.toString();
        }

        /** A tela escolhe o motor antes de hospedar/entrar: true = Stockfish, false = Xeque. */
        @JavascriptInterface
        public void setEngine(boolean stockfish) {
            useStockfish = stockfish;
        }

        @JavascriptInterface
        public boolean hasStockfish() {
            return stockfishAvailable();
        }

        /** color: 1 = anfitrião de brancas, 0 = de pretas, 2 = sortear. */
        @JavascriptInterface
        public void host(int color, int tc, boolean useEngine, String name, int minMoveMs) {
            bg.execute(() -> {
                try {
                    final boolean white = color == 2 ? Math.random() < 0.5 : color == 1;
                    final int t = Math.max(0, Math.min(Protocol.TIME_CONTROLS.length - 1, tc));
                    openMatch(true, useEngine, name, minMoveMs, null);
                    final MatchSession s = session;
                    bt = new BtLink(adapter(), wrapHost(s, white, t));
                    bt.host();
                    emit("waiting", obj());
                } catch (IOException | SecurityException e) {
                    emit("error", obj("message", String.valueOf(e.getMessage())));
                }
            });
        }

        @JavascriptInterface
        public void join(String address, boolean useEngine, String name, int minMoveMs) {
            bg.execute(() -> {
                try {
                    openMatch(false, useEngine, name, minMoveMs, null);
                    bt.connect(adapter().getRemoteDevice(address));
                    emit("connecting", obj("address", address));
                } catch (IOException | IllegalArgumentException | SecurityException e) {
                    emit("error", obj("message", String.valueOf(e.getMessage())));
                }
            });
        }

        @JavascriptInterface
        public boolean move(String uci) {
            MatchSession s = session;
            return s != null && s.localMove(uci);
        }

        @JavascriptInterface
        public void resign() {
            MatchSession s = session;
            if (s != null) s.resign();
        }

        @JavascriptInterface
        public void rematch() {
            MatchSession s = session;
            if (s != null) s.rematch();
        }

        @JavascriptInterface
        public void disconnect() {
            bg.execute(MainActivity.this::closeMatch);
        }

        @JavascriptInterface
        public String clocks() {
            MatchSession s = session;
            if (s == null) return "[0,0]";
            long[] c = s.clocks();
            return "[" + c[0] + "," + c[1] + "]";
        }

        /**
         * Revisa uma partida já terminada (qualquer modo): analisa cada lance com
         * motores próprios (Xeque de juiz + Stockfish, se houver, de analisador) e
         * devolve um texto. Emite 'reviewProgress', depois 'reviewDone' ou 'reviewError'.
         * 'moves' são os lances em UCI separados por espaço.
         */
        @JavascriptInterface
        public void review(String moves, String whiteName, String blackName,
                           String result, String reason, String tc) {
            reviewer.execute(() -> runReview(moves, whiteName, blackName, result, reason, tc));
        }
    }

    private void runReview(String movesStr, String whiteName, String blackName,
                           String result, String reason, String tc) {
        UciEngine ref = null, an = null;
        try {
            java.util.List<String> moves = new java.util.ArrayList<>();
            for (String s : movesStr.trim().split("\\s+")) if (!s.isEmpty()) moves.add(s);
            if (moves.isEmpty()) { emit("reviewError", obj("message", "a partida não tem lances")); return; }

            boolean sf = stockfishAvailable();
            int[] r = engineResources(sf);
            ref = new UciEngine(libDir() + "/libxeque.so", 16, 1);  // juiz: lances legais e fim
            an = sf ? new UciEngine(libDir() + "/libstockfish.so", r[1], r[0]) : ref;
            String analyzerName = sf ? "Stockfish" : "Xeque";

            long positions = moves.size() + 1;
            long mt = Math.max(300, Math.min(900, 30000 / positions));  // ~30 s no total, 0,3–0,9 s/lance

            String text = GameReview.generate(moves, nz(whiteName, "Brancas"), nz(blackName, "Pretas"),
                    nz(result, "*"), reason, tc, ref, an, mt, analyzerName,
                    (done, total) -> emit("reviewProgress", obj("done", done, "total", total)));
            emit("reviewDone", obj("text", text));
        } catch (Exception e) {
            emit("reviewError", obj("message", String.valueOf(e.getMessage())));
        } finally {
            if (an != null && an != ref) an.close();
            if (ref != null) ref.close();
        }
    }

    private static String nz(String s, String def) {
        return s == null || s.isEmpty() ? def : s;
    }

    /** Anfitrião: ao conectar, manda o START. */
    private BtLink.Callback wrapHost(MatchSession s, boolean white, int tc) {
        return new BtLink.Callback() {
            @Override public void onConnected(String deviceName, LineLink l) {
                link = l;
                emit("connected", obj("name", deviceName));
                s.hostStart(white, tc);
            }
            @Override public void onLine(String line) { s.onLine(line); }
            @Override public void onClosed(String reason) {
                s.connectionLost(reason);
                emit("closed", obj("reason", reason));
            }
            @Override public void onError(String message) { emit("error", obj("message", message)); }
        };
    }

    @Override
    protected void onDestroy() {
        closeMatch();
        if (engine != null) engine.close();
        bg.shutdownNow();
        reviewer.shutdownNow();
        super.onDestroy();
    }
}
