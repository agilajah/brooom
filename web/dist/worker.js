// BROOOM v0.5.0 Web Worker: instantiates shared brooom.wasm module and renders an assigned
// tile band [tyStart, tyEnd) with zero COOP/COEP headers required!
let ex = null;
let bandPtr = 0;
let bandCap = 0;

function ensureBand(bytes) {
  if (bytes <= bandCap && bandPtr) return;
  if (bandPtr) ex.blood_free(bandPtr, bandCap);
  bandCap = bytes;
  bandPtr = ex.blood_alloc(bytes, 16) >>> 0;
}

self.onmessage = async (e) => {
  const msg = e.data;
  if (msg.type === 'init') {
    const inst = await WebAssembly.instantiate(msg.module, {});
    ex = inst.exports;
    if (typeof ex.__wasm_call_ctors === 'function') ex.__wasm_call_ctors();
    self.postMessage({ type: 'ready' });
    return;
  }
  if (msg.type === 'band') {
    const { frameId, width, height, tyStart, tyEnd, timeS, yaw, pitch, dist, mode, splitX, sceneId, flags } = msg;
    const yStart = tyStart * 32;
    const yEnd = Math.min(height, tyEnd * 32);
    const bandH = yEnd - yStart;
    const pxCount = width * bandH;
    const bytes = pxCount * 4;
    ensureBand(bytes);
    const tris = ex.brooom_wasm_render_band(
      width, height, tyStart, tyEnd, timeS, yaw, pitch, dist, mode, splitX, sceneId, flags, bandPtr, pxCount
    ) >>> 0;
    const out = new Uint32Array(pxCount);
    out.set(new Uint32Array(ex.memory.buffer, bandPtr, pxCount));
    self.postMessage({ type: 'done', frameId, yStart, bandH, tris, buf: out.buffer }, [out.buffer]);
  }
};
