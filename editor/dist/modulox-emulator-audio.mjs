// Stereo, 44.1 kHz from the guest. A bounded FIFO absorbs worker scheduling jitter.
class ModuloxAudio extends AudioWorkletProcessor {
  constructor() {
    super();
    this.buffer = new Int16Array(32768);
    this.read = 0;
    this.count = 0;
    this.primed = false;
    this.port.onmessage = ({ data }) => {
      for (const sample of data) {
        if (this.count === this.buffer.length) break;
        this.buffer[(this.read + this.count++) % this.buffer.length] = sample;
      }
    };
  }

  process(_inputs, [[left, right]]) {
    if (!this.primed && this.count >= 2 * 3072) this.primed = true;
    if (!this.primed) return true;
    if (this.count < 2 * left.length) {
      this.primed = false;
      this.port.postMessage("underrun");
      return true;
    }
    for (let index = 0; index < left.length; index++) {
      left[index] = this.buffer[this.read] / 32768;
      right[index] = this.buffer[this.read + 1] / 32768;
      this.read = (this.read + 2) % this.buffer.length;
    }
    this.count -= left.length * 2;
    return true;
  }
}

registerProcessor("modulox-emulator", ModuloxAudio);
