import { createJitHost } from "./modulox-emulator-jit.mjs";

const encoder = new TextEncoder(), decoder = new TextDecoder();
const audioCapacity = 8192;

export async function createEmulatorEngine(wasmBinary, rom, flash, board, log) {
  let wasm;
  const jit = createJitHost(() => wasm);
  const imports = { env: { ...jit.imports, host_log: (address, count) => log(decoder.decode(memory(address, count))) } };
  ({ instance: { exports: wasm } } = await WebAssembly.instantiate(wasmBinary, imports));
  const memory = (address, count) => new Uint8Array(wasm.memory.buffer, address, count);
  function withBytes(bytes, receive) {
    const address = wasm.esp32sim_alloc(bytes.length);
    try {
      memory(address, bytes.length).set(bytes);
      return receive(address, bytes.length);
    } finally {
      wasm.esp32sim_free(address, bytes.length);
    }
  }

  const machine = withBytes(encoder.encode("modulox"), (address, count) =>
    wasm.esp32sim_new(address, count, board.flashBytes / 1048576, board.psramBytes / 1048576));
  if (!machine) throw new Error("ESP32-S3");
  const audioAddress = wasm.esp32sim_alloc(audioCapacity * 2);
  function close() {
    wasm.esp32sim_free(audioAddress, audioCapacity * 2);
    wasm.esp32sim_delete(machine);
  }
  try {
    wasm.esp32sim_set_jit(machine, 1);
    if (wasm.esp32sim_modulox_configure(machine, Number(board.octalFlash)) ||
        withBytes(rom, (address, count) => wasm.esp32sim_load(machine, 0, address, count)) ||
        withBytes(flash, (address, count) => wasm.esp32sim_load(machine, 5, address, count)) ||
        wasm.esp32sim_boot(machine, 0)) throw new Error("Boot ROM ESP32-S3");
  } catch (error) {
    close();
    throw error;
  }

  return {
    close,
    cycles: () => wasm.esp32sim_cycles(machine),
    run: cycles => wasm.esp32sim_run(machine, cycles, Date.now()),
    flash: () => memory(wasm.esp32sim_modulox_flash(machine), board.flashBytes),
    command(message) {
      withBytes(encoder.encode(JSON.stringify(message)), (address, count) => wasm.esp32sim_in_text(machine, address, count));
    },
    midi(bytes) {
      withBytes(bytes, (address, count) => wasm.esp32sim_modulox_midi(machine, address, count));
    },
    drain(receive, receiveAudio) {
      const count = wasm.esp32sim_out_take(machine);
      for (let i = 0; i < count; i++) {
        const address = wasm.esp32sim_out_ptr(machine, i);
        const bytes = memory(address, wasm.esp32sim_out_len(machine, i));
        if (wasm.esp32sim_out_kind(machine, i) === 1) receive(JSON.parse(decoder.decode(bytes)));
        else if (bytes[0] === 1) receive(bytes.slice());
      }
      const samples = wasm.esp32sim_modulox_pcm(machine, audioAddress, audioCapacity);
      if (samples) receiveAudio(new Int16Array(wasm.memory.buffer, audioAddress, samples).slice());
    },
  };
}
