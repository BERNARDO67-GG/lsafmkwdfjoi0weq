// Roda o motor (engine.wasm) fora da thread da interface.
// Mensagens: {id, cmd: 'new'|'state'|'move'|'undo'|'search', ...} -> {id, result}

let ex = null;
const enc = new TextEncoder();
const dec = new TextDecoder();

const view = () => new DataView(ex.memory.buffer);

// Implementação mínima da interface WASI que o motor usa
const wasi = {
  clock_time_get(id, precision, out) {
    const ms = id === 0 ? performance.timeOrigin + performance.now() : performance.now();
    view().setBigUint64(out, BigInt(Math.round(ms * 1e6)), true);
    return 0;
  },
  fd_write(fd, iovs, count, written) {
    const v = view();
    let total = 0;
    for (let i = 0; i < count; i++) total += v.getUint32(iovs + i * 8 + 4, true);
    v.setUint32(written, total, true);
    return 0;
  },
  fd_close: () => 0,
  fd_seek: () => 0,
  environ_sizes_get(count, size) {
    view().setUint32(count, 0, true);
    view().setUint32(size, 0, true);
    return 0;
  },
  environ_get: () => 0,
  proc_exit(code) { throw new Error('motor encerrou: ' + code); },
};

function writeInput(str) {
  const ptr = ex.xq_input();
  const bytes = enc.encode(str || '');
  const mem = new Uint8Array(ex.memory.buffer, ptr, 1024);
  mem.set(bytes.subarray(0, 1023));
  mem[Math.min(bytes.length, 1023)] = 0;
}

function readOutput(ptr) {
  const mem = new Uint8Array(ex.memory.buffer);
  let end = ptr;
  while (mem[end]) end++;
  const text = dec.decode(mem.subarray(ptr, end));
  return text ? JSON.parse(text) : null;
}

async function load(bytes) {
  if (!bytes) bytes = await (await fetch('engine.wasm')).arrayBuffer();
  const { instance } = await WebAssembly.instantiate(bytes, { wasi_snapshot_preview1: wasi });
  ex = instance.exports;
  ex._initialize();
  ex.xq_init();
}

function run(msg) {
  switch (msg.cmd) {
    case 'new': writeInput(msg.fen); return readOutput(ex.xq_new_game());
    case 'state': return readOutput(ex.xq_state());
    case 'move': writeInput(msg.uci); return readOutput(ex.xq_move());
    case 'undo': return readOutput(ex.xq_undo(msg.n || 1));
    case 'search': return readOutput(ex.xq_search(msg.ms || 1000, msg.depth || 0));
    default: throw new Error('comando desconhecido: ' + msg.cmd);
  }
}

let ready = null;
self.onmessage = async (e) => {
  const msg = e.data;
  try {
    if (!ready) ready = load(msg.bytes);
    await ready;
    self.postMessage({ id: msg.id, result: msg.cmd === 'init' ? true : run(msg) });
  } catch (err) {
    self.postMessage({ id: msg.id, error: String(err && err.message || err) });
  }
};
