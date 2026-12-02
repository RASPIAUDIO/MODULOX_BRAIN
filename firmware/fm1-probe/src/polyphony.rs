use crate::player;
use std::time::{Duration, Instant};

const WORK_SIZE: u32 = 4096;

pub fn run(package: &[u8], mhz: u64) -> Result<(), String> {
    if !(30..=240).contains(&mhz) {
        return Err("Guest clock must be between 30 and 240 MHz".into());
    }
    let mut machine = player::boot_at_mhz(package, mhz)?;
    fm1_soc::script::queue(&mut machine.soc, modulox_fm1_probe::MIDI_SCRIPT);
    let mut previous_ms = 0;
    for &(phase, stop_ms) in modulox_fm1_probe::MIDI_PHASES {
        let target = machine.soc.periph.cycle_of_ms(stop_ms);
        let starved_before = machine.soc.refill.starved;
        let started = Instant::now();
        let mut frames = 0;
        let mut hash = 0u32;
        let mut peak = 0;
        while machine.soc.periph.cycles < target {
            if started.elapsed() > Duration::from_secs(30) {
                return Err(format!("Host time limit during {phase}"));
            }
            machine.run(WORK_SIZE)?;
            let pcm = &mut machine.soc.periph.audio;
            frames += pcm.len() / 2;
            for &sample in pcm.iter() {
                hash = hash.rotate_left(5) ^ u32::from(sample as u16);
                peak = peak.max(sample.unsigned_abs());
            }
            pcm.clear();
        }
        let host_us = started.elapsed().as_micros();
        let starved_halves = machine.soc.refill.starved - starved_before;
        let guest_ms = stop_ms - previous_ms;
        let screen_hash = machine
            .soc
            .lcd
            .fb
            .iter()
            .fold(0u32, |hash, pixel| hash.rotate_left(5) ^ u32::from(*pixel));
        println!(
            "FM1 polyphony phase={phase} guest_ms={guest_ms} guest_cycles={} host_us={host_us} frames={frames} peak={peak} pcm={hash:08x} lcd={screen_hash:08x} mhz={mhz} starved_halves={starved_halves}",
            machine.soc.periph.cycles
        );
        if (phase == "one_note" || phase == "eight_notes") && peak == 0 {
            return Err(format!("No PCM signal during {phase}"));
        }
        previous_ms = stop_ms;
    }
    Ok(())
}
