use fm1_soc::machine::{Machine, Options};
use std::io::{self, Write};
use std::time::{Duration, Instant};

const CHECKPOINTS_MS: &[u64] = &[100, 250, 600, 1000, 1750, 2300, 2700, 3900, 4500];
const PANEL_SCRIPT: &str = "1750:21,2300:21^,2700:21,2700:25,2700:28,3900:21^,3900:25^,3900:28^";
const WORK_SIZE: u32 = 4096;

#[derive(Default)]
struct Audio {
    frames: u64,
    left: i32,
    right: i32,
    different: u64,
    hash: u32,
}

impl Audio {
    fn add(&mut self, pcm: &[i16]) {
        for sample in pcm.chunks_exact(2) {
            self.frames += 1;
            self.left = self.left.max(i32::from(sample[0]).abs());
            self.right = self.right.max(i32::from(sample[1]).abs());
            self.different += u64::from(sample[0] != sample[1]);
            for value in sample {
                self.hash = self.hash.rotate_left(5) ^ u32::from(*value as u16);
            }
        }
    }
}

type Frame = extern "C" fn(*const u16, usize, bool);

pub fn run(
    package: &[u8],
    limit: Duration,
    present: Option<Frame>,
    jit: bool,
) -> Result<(), String> {
    let started = Instant::now();
    let mhz: u64 = option_env!("FM1_PROBE_MHZ")
        .unwrap_or("240")
        .parse()
        .map_err(|_| "Invalid FM1_PROBE_MHZ")?;
    if !(60..=240).contains(&mhz) {
        return Err("FM1_PROBE_MHZ must be between 60 and 240".into());
    }
    let options = Options {
        jit,
        mhz,
        ..Options::default()
    };
    let mut machine = Machine::from_package(package, None, &options)?;
    fm1_soc::script::queue(&mut machine.soc, PANEL_SCRIPT);
    let mut shown = 0;
    let engine = if jit { "native JIT" } else { "interpreter" };
    println!("FM1 probe start, guest clock {mhz} MHz, {engine}");
    io::stdout().flush().map_err(|error| error.to_string())?;
    for stop_ms in CHECKPOINTS_MS {
        let target = machine.soc.periph.cycle_of_ms(*stop_ms);
        let begin_us = started.elapsed().as_micros();
        let mut audio = Audio::default();
        let mut longest_run_us = 0;
        while machine.soc.periph.cycles < target {
            if started.elapsed() > limit {
                let elapsed = started.elapsed().as_micros();
                return Err(format!(
                    "host time limit at guest_cycles={} host_us={elapsed} partial_to_ms={stop_ms} frames={} peak_l={} peak_r={} different={} pcm_hash={:08x}",
                    machine.soc.periph.cycles, audio.frames, audio.left, audio.right, audio.different, audio.hash
                ));
            }
            let before = started.elapsed().as_micros();
            machine.run(WORK_SIZE)?;
            longest_run_us = longest_run_us.max(started.elapsed().as_micros() - before);
            audio.add(&machine.soc.periph.audio);
            machine.soc.periph.audio.clear();
        }
        let lcd = &machine.soc.lcd;
        let lcd_hash = lcd
            .fb
            .iter()
            .fold(0u32, |hash, pixel| hash.rotate_left(5) ^ u32::from(*pixel));
        if lcd.revision != shown && lcd.display_on {
            if let Some(draw) = present {
                draw(lcd.fb.as_ptr(), lcd.fb.len(), lcd.inverted);
            }
            shown = lcd.revision;
        }
        let end_us = started.elapsed().as_micros();
        println!(
            "FM1 probe guest_ms={stop_ms} guest_cycles={} host_us={end_us} interval_us={} max_run_us={longest_run_us} lcd={} lcd_hash={lcd_hash:08x} frames={} peak_l={} peak_r={} different={} pcm_hash={:08x}",
            machine.soc.periph.cycles, end_us - begin_us, lcd.revision, audio.frames,
            audio.left, audio.right, audio.different, audio.hash
        );
        io::stdout().flush().map_err(|error| error.to_string())?;
    }
    Ok(())
}

/// Run a package mapped into ESP-IDF's application image for the duration of this call.
///
/// # Safety
/// The package pointer must have length readable bytes. The presentation callback
/// may use the RGB565 frame during the callback only.
#[no_mangle]
pub unsafe extern "C" fn modulox_fm1_probe(
    package: *const u8,
    length: usize,
    seconds: u32,
    present: Option<Frame>,
) -> i32 {
    let bytes = unsafe { std::slice::from_raw_parts(package, length) };
    match run(
        bytes,
        Duration::from_secs(u64::from(seconds)),
        present,
        false,
    ) {
        Ok(()) => 0,
        Err(error) => {
            println!("FM1 probe stopped: {error}");
            let _ = io::stdout().flush();
            1
        }
    }
}
