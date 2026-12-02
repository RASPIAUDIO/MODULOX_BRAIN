use crate::link::Link;
use fm1_soc::machine::{Machine, Options};
use fm1_soc::Action;
use std::fs::{self, File};
use std::io::{self, BufRead, Write};
use std::path::{Path, PathBuf};
use std::sync::mpsc::{self, Receiver, TrySendError};
use std::thread;
use std::time::{Duration, Instant};

const PREFILL: u64 = 4096;
const STARTUP_FRAMES: usize = 6144;
const BOOT_AUDIO_FRAMES: usize = 44_100;
const SAMPLE_RATE: f64 = 44_100.0;
const MIN_PRESS_CYCLES: u64 = 240_000 * 45;
const WORK_SIZE: u32 = 4096;

struct AudioClock {
    previous: Duration,
    due: f64,
    reservoir: Option<f64>,
    correction: f64,
}

impl AudioClock {
    fn new() -> Self {
        Self {
            previous: Duration::ZERO,
            due: 0.0,
            reservoir: None,
            correction: 0.0,
        }
    }

    fn advance(&mut self, elapsed: Duration, depth: Option<u32>) -> u64 {
        self.due += (elapsed - self.previous).as_secs_f64() * SAMPLE_RATE * (1.0 + self.correction);
        self.previous = elapsed;
        if let Some(depth) = depth {
            // Samples are in bursts of a few hundred frames. Low-pass the observed
            // reservoir before correcting for the independent host and I2S clocks.
            let measured = f64::from(depth);
            let estimate = self
                .reservoir
                .map_or(measured, |old| old + (measured - old) / 8.0);
            self.reservoir = Some(estimate);
            self.correction = ((3584.0 - estimate) * 0.0000015).clamp(-0.0025, 0.0025);
        }
        self.due as u64
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reservoir_stays_bounded_across_different_audio_clocks() {
        for drift in [-0.0016, -0.0004, 0.0004, 0.0016] {
            let mut clock = AudioClock::new();
            let mut queue = PREFILL as f64;
            let mut previous = 0;
            for step in 1..=2400 {
                let due = clock.advance(Duration::from_millis(step * 250), Some(queue as u32));
                queue += (due - previous) as f64 - SAMPLE_RATE * (1.0 + drift) / 4.0;
                previous = due;
                assert!(
                    (2048.0..6144.0).contains(&queue),
                    "drift={drift}, buffered={queue}"
                );
            }
        }
    }
}

enum Input {
    Key(u8, bool),
    Encoder(u8, i32),
    Master(u16),
    Speaker(u8, i8),
    Midi(Vec<u8>),
    Release,
    Heartbeat,
    Stop,
}

fn input(line: &str) -> Option<Input> {
    let words: Vec<_> = line.split_ascii_whitespace().collect();
    match words.as_slice() {
        ["key", id, down @ ("0" | "1")] => Some(Input::Key(
            id.parse::<u8>().ok().filter(|id| *id < 41)?,
            *down == "1",
        )),
        ["encoder", id, clicks] => Some(Input::Encoder(
            id.parse::<u8>().ok().filter(|id| *id < 7)?,
            clicks
                .parse::<i32>()
                .ok()
                .filter(|n| (-16..=16).contains(n))?,
        )),
        ["master", value] => Some(Input::Master(
            value.parse::<u16>().ok().filter(|v| *v <= 1023)?,
        )),
        ["speaker", output, db] => Some(Input::Speaker(
            output.parse::<u8>().ok().filter(|v| *v <= 3)?,
            db.parse::<i8>().ok().filter(|v| (-60..=0).contains(v))?,
        )),
        ["midi", bytes @ ..] if !bytes.is_empty() && bytes.len() <= 64 => bytes
            .iter()
            .map(|b| b.parse::<u8>().ok())
            .collect::<Option<_>>()
            .map(Input::Midi),
        ["release"] => Some(Input::Release),
        ["heartbeat"] => Some(Input::Heartbeat),
        ["stop"] => Some(Input::Stop),
        _ => None,
    }
}

fn read_controls() -> Receiver<Input> {
    let (writer, reader) = mpsc::sync_channel(128);
    thread::spawn(move || {
        for line in io::stdin().lock().lines().map_while(Result::ok) {
            if let Some(command) = input(&line) {
                if writer.send(command).is_err() {
                    return;
                }
            }
        }
        let _ = writer.send(Input::Stop);
    });
    reader
}

struct Panel {
    since: [Option<u64>; 41],
    release_at: [Option<u64>; 41],
    lease: Option<Instant>,
    events: u64,
    browser_notes: [u128; 16],
    browser_pedal: u16,
}

impl Panel {
    fn new() -> Self {
        Self {
            since: [None; 41],
            release_at: [None; 41],
            lease: None,
            events: 0,
            browser_notes: [0; 16],
            browser_pedal: 0,
        }
    }

    fn release(&mut self, machine: &mut Machine, id: u8) {
        machine.soc.periph.apply(&Action::Key { id, down: false });
        self.since[id as usize] = None;
        self.release_at[id as usize] = None;
    }

    fn release_all(&mut self, machine: &mut Machine) {
        for id in 0..41 {
            if self.since[id].is_some() {
                self.release(machine, id as u8);
            }
        }
        for (index, notes) in self.browser_notes.iter_mut().enumerate() {
            let channel = index as u8;
            while *notes != 0 {
                let note = notes.trailing_zeros() as u8;
                for b in [0x80 | channel, note, 0] {
                    machine.soc.periph.apply(&Action::Midi { b });
                }
                *notes &= *notes - 1;
            }
            if self.browser_pedal & (1 << index) != 0 {
                for b in [0xb0 | channel, 64, 0] {
                    machine.soc.periph.apply(&Action::Midi { b });
                }
            }
        }
        self.browser_pedal = 0;
    }

    fn browser_midi(&mut self, machine: &mut Machine, bytes: &[u8]) {
        if machine.soc.periph.midi_room() < bytes.len() {
            return;
        }
        if let [status, key @ 0..=127, value @ 0..=127] = *bytes {
            let index = usize::from(status & 15);
            match status & 0xf0 {
                0x90 if value != 0 => self.browser_notes[index] |= 1u128 << key,
                0x80 | 0x90 => self.browser_notes[index] &= !(1u128 << key),
                0xb0 if key == 64 && value >= 64 => self.browser_pedal |= 1 << index,
                0xb0 if key == 64 => self.browser_pedal &= !(1 << index),
                0xb0 if key == 120 || key == 123 => self.browser_notes[index] = 0,
                _ => {}
            }
        }
        for &b in bytes {
            machine.soc.periph.apply(&Action::Midi { b });
        }
    }

    fn tick(
        &mut self,
        machine: &mut Machine,
        controls: &Receiver<Input>,
        output: &mut Option<Link>,
    ) -> Result<bool, String> {
        let now = machine.soc.periph.cycles;
        if self
            .lease
            .is_some_and(|lease| lease.elapsed() > Duration::from_secs(8))
        {
            self.release_all(machine);
            self.lease = None;
        }
        for id in 0..41 {
            if self.release_at[id].is_some_and(|at| at <= now) {
                self.release(machine, id as u8);
            }
        }
        for message in controls.try_iter().take(32) {
            self.lease = Some(Instant::now());
            match message {
                Input::Key(id, true) => {
                    self.since[id as usize] = Some(now);
                    self.release_at[id as usize] = None;
                    machine.soc.periph.apply(&Action::Key { id, down: true });
                }
                Input::Key(id, false) => {
                    if let Some(started) = self.since[id as usize] {
                        self.release_at[id as usize] = Some((started + MIN_PRESS_CYCLES).max(now));
                    }
                }
                Input::Encoder(enc, clicks) => {
                    machine.soc.periph.apply(&Action::Enc { enc, clicks })
                }
                Input::Master(value) => machine.soc.periph.apply(&Action::Adc { ch: 4, value }),
                Input::Speaker(mode, level) => {
                    if let Some(link) = output {
                        link.set_speaker(mode, level)?;
                    }
                }
                Input::Midi(bytes) => self.browser_midi(machine, &bytes),
                Input::Release => self.release_all(machine),
                Input::Heartbeat => continue,
                Input::Stop => return Ok(false),
            }
            self.events += 1;
        }
        Ok(true)
    }
}

fn atomic_write(path: &Path, bytes: &[u8], durable: bool) -> io::Result<()> {
    let pending = path.with_extension("tmp");
    let mut output = File::create(&pending)?;
    output.write_all(bytes)?;
    if durable {
        output.sync_all()?;
    }
    fs::rename(pending, path)?;
    if durable {
        if let Some(parent) = path.parent() {
            File::open(parent)?.sync_all()?;
        }
    }
    Ok(())
}

pub fn boot(package: &[u8]) -> Result<Machine, String> {
    boot_at_mhz(package, Options::default().mhz)
}

pub fn boot_at_mhz(package: &[u8], mhz: u64) -> Result<Machine, String> {
    let options = Options {
        jit: true,
        mhz,
        ..Options::default()
    };
    let machine = Machine::from_package(package, None, &options)?;
    if machine.soc.board != fm1_soc::Board::Fm1 {
        return Err("This package targets a different instrument".into());
    }
    Ok(machine)
}

pub fn run(
    package: &[u8],
    state: PathBuf,
    session: &Path,
    mut output: Option<Link>,
    commission: bool,
) -> Result<(), Box<dyn std::error::Error>> {
    let mut machine = boot(package)?;
    match fs::read(&state) {
        Ok(image) if image.len() == machine.soc.flash.mem.len() => {
            machine.soc.restore_flash(&image)
        }
        Ok(_) => return Err("Saved flash size does not match this firmware".into()),
        Err(e) if e.kind() == io::ErrorKind::NotFound => (),
        Err(e) => return Err(e.into()),
    }
    let (save, snapshots) = mpsc::sync_channel::<Vec<u8>>(1);
    let flash_writer = thread::spawn(move || -> io::Result<()> {
        for snapshot in snapshots {
            atomic_write(&state, &snapshot, true)?;
        }
        Ok(())
    });
    let controls = read_controls();
    let mut panel = Panel::new();
    let mut flash_operations = machine.soc.flash.ops;
    let mut produced = 0u64;
    let mut missing = 0u64;
    let mut peak = 0u16;
    let mut revision = None;
    let mut frame_version = 0u64;
    let mut display_on = false;
    let mut next_report = Duration::ZERO;
    let mut next_stripe = Duration::ZERO;
    let mut next_save = Duration::from_secs(2);
    let mut next_feedback = Duration::from_millis(250);
    let mut audio_clock = AudioClock::new();
    let mut queue_depth = 0;
    let mut minimum_queue = 8192;
    let mut maximum_queue = 0;
    let mut next_confirmation = Duration::from_secs(8);
    let mut midi_in = 0u64;
    let mut midi_out = 0u64;
    let mut midi_dropped = 0u64;
    let mut usb_pcm = Vec::with_capacity(1536);
    let mut lcd_bytes = Vec::with_capacity(115200);
    let started = Instant::now();
    // Let the JIT reach the main loop before starting the I2S clock. Preserve
    // every frame and pace the boot audio into the smaller receiver queue.
    while machine.soc.periph.audio.len() < 2 * BOOT_AUDIO_FRAMES {
        if started.elapsed() > Duration::from_secs(10) {
            return Err("Guest DAC did not start".into());
        }
        machine.run(WORK_SIZE)?;
    }
    let boot_audio = std::mem::take(&mut machine.soc.periph.audio);
    let mut bootstrap_position = 2 * STARTUP_FRAMES;
    produced += STARTUP_FRAMES as u64;
    if let Some(link) = &mut output {
        link.start()?;
        if link.midi_output {
            machine.soc.usb_plug();
        }
        link.pcm(&boot_audio[..bootstrap_position])?;
    }

    let started = Instant::now();
    while panel.tick(&mut machine, &controls, &mut output)? {
        let elapsed = started.elapsed();
        let feedback = output.as_mut().and_then(|link| {
            link.feedback(|bytes| {
                if machine.soc.periph.midi_room() >= bytes.len() {
                    for &b in bytes {
                        machine.soc.periph.apply(&Action::Midi { b });
                    }
                    midi_in += bytes.len() as u64;
                } else {
                    midi_dropped += bytes.len() as u64;
                }
            })
        });
        let due = audio_clock.advance(elapsed, feedback);
        if let Some(depth) = feedback {
            queue_depth = depth;
            minimum_queue = minimum_queue.min(depth);
            maximum_queue = maximum_queue.max(depth);
        }
        if elapsed >= next_feedback {
            next_feedback = elapsed + Duration::from_millis(250);
            if let Some(link) = &mut output {
                link.request_queue()?;
            }
        }
        let bridge_confirmed = output.as_ref().is_some_and(|link| link.confirmed);
        if commission && !bridge_confirmed && elapsed >= next_confirmation && queue_depth > 1024 {
            next_confirmation = elapsed + Duration::from_secs(2);
            output
                .as_mut()
                .ok_or("Commissioning requires a USB bridge")?
                .confirm_bridge()?;
        }
        if commission && !bridge_confirmed && elapsed >= Duration::from_secs(19) {
            return Err("The USB bridge did not confirm a healthy first boot".into());
        }
        if elapsed >= next_report {
            next_report = elapsed + Duration::from_millis(125);
            let lcd = &machine.soc.lcd;
            if revision != Some(lcd.revision) || display_on != lcd.display_on {
                lcd_bytes.clear();
                for &pixel in &lcd.fb {
                    let value = if !lcd.display_on {
                        0
                    } else if lcd.inverted {
                        !pixel
                    } else {
                        pixel
                    };
                    lcd_bytes.extend_from_slice(&value.to_le_bytes());
                }
                atomic_write(&session.join("lcd.rgb565"), &lcd_bytes, false)?;
                frame_version += 1;
                revision = Some(lcd.revision);
                display_on = lcd.display_on;
            }
            atomic_write(
                &session.join("status.json"),
                format!(
                    "{{\"running\":{},\"hardware\":{},\"ms\":{},\"peak\":{peak},\"events\":{},\"missed\":{missing},\"flashWrites\":{},\"lcdRevision\":{},\"frameVersion\":{frame_version},\"queue\":{queue_depth},\"bridgeConfirmed\":{bridge_confirmed},\"midiInput\":{},\"midiOutput\":{},\"midiInBytes\":{midi_in},\"midiOutBytes\":{midi_out},\"midiDroppedBytes\":{midi_dropped},\"speakerControl\":{},\"speaker\":{},\"speakerFault\":{}}}",
                    bootstrap_position == boot_audio.len(), output.is_some(), elapsed.as_millis(),
                    panel.events, machine.soc.flash.ops, lcd.revision,
                    output.as_ref().is_some_and(|link| link.midi_input),
                    output.as_ref().is_some_and(|link| link.midi_output),
                    output.as_ref().is_some_and(|link| link.speaker_control),
                    output.as_ref().map_or(0, |link| link.speaker_output),
                    output.as_ref().is_some_and(|link| link.speaker_fault),
                ).as_bytes(),
                false,
            )?;
            peak = 0;
        }
        if elapsed >= next_stripe {
            next_stripe = elapsed + Duration::from_millis(24);
            let lcd = &machine.soc.lcd;
            if let Some(link) = &mut output {
                if lcd.display_on {
                    next_stripe = elapsed + link.lcd(&lcd.fb, lcd.inverted)?;
                }
            }
        }
        if elapsed >= next_save {
            next_save = elapsed + Duration::from_secs(2);
            let ops = machine.soc.flash.ops;
            if ops != flash_operations {
                match save.try_send(machine.soc.flash.mem.clone()) {
                    Ok(()) => flash_operations = ops,
                    Err(TrySendError::Full(_)) => (),
                    Err(TrySendError::Disconnected(_)) => {
                        return Err("Could not save guest flash".into())
                    }
                }
            }
        }
        if due > produced {
            missing += due - produced;
            produced = due;
        }
        if produced - due >= PREFILL {
            thread::sleep(Duration::from_millis(1));
            continue;
        }
        if bootstrap_position < boot_audio.len() {
            let end = (bootstrap_position + 512).min(boot_audio.len());
            if let Some(link) = &mut output {
                link.pcm(&boot_audio[bootstrap_position..end])?;
            }
            produced += ((end - bootstrap_position) / 2) as u64;
            bootstrap_position = end;
            continue;
        }
        machine.run(WORK_SIZE)?;
        if let Some(link) = output.as_mut().filter(|link| link.midi_output) {
            for message in machine.soc.usb.midi_take() {
                link.send_midi(&message)?;
                midi_out += message.len() as u64;
            }
        }
        let pcm = &mut machine.soc.periph.audio;
        produced += pcm.len() as u64 / 2;
        peak = pcm
            .iter()
            .fold(peak, |previous, sample| previous.max(sample.unsigned_abs()));
        if let Some(link) = &mut output {
            usb_pcm.extend_from_slice(pcm);
            if usb_pcm.len() >= 512 {
                link.pcm(&usb_pcm)?;
                usb_pcm.clear();
            }
        }
        pcm.clear();
    }
    if machine.soc.flash.ops != flash_operations {
        save.send(machine.soc.flash.mem.clone())?;
    }
    drop(save);
    flash_writer
        .join()
        .map_err(|_| "Flash writer stopped unexpectedly")??;
    if let Some(link) = &mut output {
        link.pcm(&usb_pcm)?;
        if maximum_queue > 0 {
            println!("FM1 audio queue min={minimum_queue} max={maximum_queue}");
        }
        link.finish()?;
    }
    Ok(())
}
