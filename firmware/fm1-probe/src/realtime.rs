use crate::link::Link;
use fm1_soc::machine::Machine;
use std::thread;
use std::time::{Duration, Instant};

const SEQUENCE: &str =
    "1250:SEQ,1350:SEQ^,1490:REC,1590:REC^,1710:21,1900:21^,2050:25,2250:25^,2400:28,2600:28^,2800:REC,2900:REC^,3100:PLAY,3200:PLAY^";
const WORK_SIZE: u32 = 4096;
const AHEAD: u64 = 4096;
// The emulated FM-1 DAC plays 240 MHz / 5,440 frames a second at any guest CPU clock.
const CLOCK: u64 = 240_000_000;
const DAC_PERIOD: u64 = 5440;

pub fn run(package: &[u8], duration: Duration, mut link: Option<Link>) -> Result<(), String> {
    let options = modulox_fm1_probe::options(true, modulox_fm1_probe::guest_mhz()?);
    let mut machine = Machine::from_package(package, None, &options)?;
    fm1_soc::script::queue(&mut machine.soc, SEQUENCE);
    let prefill_start = Instant::now();
    while machine.soc.periph.audio.len() < (2 * AHEAD) as usize {
        if prefill_start.elapsed() > Duration::from_secs(10) {
            return Err("Felucca did not fill the PCM buffer in 10 seconds".into());
        }
        machine.run(WORK_SIZE)?;
    }

    let mut queued = machine.soc.periph.audio.len() as u64 / 2;
    if let Some(link) = &mut link {
        link.start()?;
        link.pcm(&machine.soc.periph.audio)?;
    }
    machine.soc.periph.audio.clear();
    let mut produced = queued;
    let mut consumed = 0;
    let mut lost = 0;
    let mut minimum_queue = queued;
    let mut work_time = Duration::ZERO;
    let mut longest_run = Duration::ZERO;
    let mut peak_sequence = 0;
    let mut lcd_frames = 0;
    let mut lcd_hash = 0u32;
    let mut previous_revision = 0;
    let mut next_lcd = Duration::ZERO;
    let mut next_stripe = Duration::ZERO;
    let mut usb_pcm = Vec::with_capacity(1024);
    let start = Instant::now();
    loop {
        let elapsed = start.elapsed();
        let total_due = elapsed.min(duration).as_micros() as u64 * CLOCK / (DAC_PERIOD * 1_000_000);
        let due = total_due.saturating_sub(consumed);
        consumed = total_due;
        lost += due.saturating_sub(queued);
        queued = queued.saturating_sub(due);
        minimum_queue = minimum_queue.min(queued);
        if elapsed >= duration {
            break;
        }
        if elapsed >= next_stripe {
            // Limit screen traffic and spread changed areas between PCM packets.
            next_stripe = elapsed + Duration::from_millis(24);
            let lcd = &machine.soc.lcd;
            if let Some(link) = &mut link {
                if lcd.display_on {
                    next_stripe = elapsed + link.lcd(&lcd.fb, lcd.inverted)?;
                }
            }
        }
        if elapsed >= next_lcd {
            next_lcd = elapsed + Duration::from_millis(50);
            let lcd = &machine.soc.lcd;
            if lcd.display_on && lcd.revision != previous_revision {
                previous_revision = lcd.revision;
                lcd_frames += 1;
                lcd_hash ^= lcd
                    .fb
                    .iter()
                    .fold(0u32, |hash, pixel| hash.rotate_left(5) ^ u32::from(*pixel));
            }
        }
        if queued >= AHEAD {
            thread::sleep(Duration::from_millis(1));
            continue;
        }
        let before = Instant::now();
        machine.run(WORK_SIZE)?;
        let runtime = before.elapsed();
        work_time += runtime;
        longest_run = longest_run.max(runtime);
        let pcm = &mut machine.soc.periph.audio;
        let frames = pcm.len() as u64 / 2;
        produced += frames;
        queued += frames;
        if elapsed > Duration::from_secs(5) {
            peak_sequence = pcm.iter().fold(peak_sequence, |peak, sample| {
                peak.max(i32::from(*sample).abs())
            });
        }
        if let Some(link) = &mut link {
            usb_pcm.extend_from_slice(pcm);
            if usb_pcm.len() >= 512 {
                link.pcm(&usb_pcm)?;
                usb_pcm.clear();
            }
        }
        pcm.clear();
    }
    if let Some(link) = &mut link {
        link.pcm(&usb_pcm)?;
        link.finish()?;
    }
    println!(
        "FM1 realtime seconds={} produced_frames={produced} consumed_frames={consumed} missing_frames={lost} min_buffer_frames={minimum_queue} emulation_busy_us={} max_run_us={} sequence_peak={peak_sequence} lcd_updates={lcd_frames} lcd_hash={lcd_hash:08x}",
        duration.as_secs(), work_time.as_micros(), longest_run.as_micros()
    );
    if lost != 0 || peak_sequence == 0 || lcd_frames < 2 {
        return Err("Timing, sequencer or LCD requirement failed in the real-time probe".into());
    }
    Ok(())
}
