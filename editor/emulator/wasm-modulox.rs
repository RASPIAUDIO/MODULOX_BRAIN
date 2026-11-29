//! Host interfaces specific to the Modulox browser target.
use super::{bytes, Emu, MachineKind, SocBus};

fn modulox(emu: &mut Emu) -> Option<&mut esp32s3::Machine> {
    match &mut emu.m {
        MachineKind::S3(machine) if machine.bus.board.name() == "modulox" => Some(machine),
        _ => None,
    }
}

/// The caller owns a live emulator and has not started it yet.
#[no_mangle]
pub unsafe extern "C" fn esp32sim_modulox_configure(emu: *mut Emu, octal: u32) -> u32 {
    let Some(machine) = modulox(unsafe { &mut *emu }) else { return 1; };
    machine.bus.set_flash_octal(octal != 0);
    machine.bus.modulox_streaming = true;
    0
}

/// Read-only flash pointer, valid until the next operation on the emulator.
#[no_mangle]
pub unsafe extern "C" fn esp32sim_modulox_flash(emu: *mut Emu) -> *const u8 {
    modulox(unsafe { &mut *emu }).map_or(std::ptr::null(), |machine| machine.bus.flash.as_ptr())
}

/// Feed the guest's DIN MIDI input through UART2, retaining its own parser and MIDI settings.
#[no_mangle]
pub unsafe extern "C" fn esp32sim_modulox_midi(emu: *mut Emu, data: *const u8, len: usize) {
    if let Some(machine) = modulox(unsafe { &mut *emu }) {
        if len <= 1024 { machine.bus.uart_input(2, unsafe { bytes(data, len) }); }
    }
}

/// Drain signed PCM in left/right order. `out` has room for `length` samples.
#[no_mangle]
pub unsafe extern "C" fn esp32sim_modulox_pcm(emu: *mut Emu, out: *mut i16, length: usize) -> usize {
    let Some(machine) = modulox(unsafe { &mut *emu }) else { return 0; };
    let audio = &mut machine.bus.modulox_audio;
    let count = audio.len().min(length) & !1;
    if count != 0 {
        unsafe { std::ptr::copy_nonoverlapping(audio.as_ptr(), out, count) };
        audio.drain(..count);
    }
    count
}
