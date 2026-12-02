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
const SAMPLE_RATE: u128 = 44_100;
const MIN_PRESS_CYCLES: u64 = 240_000 * 45;
const WORK_SIZE: u32 = 4096;

enum Input {
    Key(u8, bool),
    Encoder(u8, i32),
    Master(u16),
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
}

impl Panel {
    fn new() -> Self {
        Self {
            since: [None; 41],
            release_at: [None; 41],
            lease: None,
            events: 0,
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
        for channel in 0..16 {
            for b in [0xb0 | channel, 123, 0] {
                machine.soc.periph.apply(&Action::Midi { b });
            }
        }
    }

    fn tick(&mut self, machine: &mut Machine, controls: &Receiver<Input>) -> bool {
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
                Input::Midi(bytes) => {
                    if machine.soc.periph.midi_room() >= bytes.len() {
                        for b in bytes {
                            machine.soc.periph.apply(&Action::Midi { b });
                        }
                    }
                }
                Input::Release => self.release_all(machine),
                Input::Heartbeat => continue,
                Input::Stop => return false,
            }
            self.events += 1;
        }
        true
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
    let options = Options {
        jit: true,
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
    let mut usb_pcm = Vec::with_capacity(1536);
    let mut lcd_bytes = Vec::with_capacity(115200);
    let started = Instant::now();
    while machine.soc.periph.audio.len() < (2 * PREFILL) as usize {
        if started.elapsed() > Duration::from_secs(10) {
            return Err("Guest DAC did not start".into());
        }
        machine.run(WORK_SIZE)?;
    }
    let initial = &mut machine.soc.periph.audio;
    produced += initial.len() as u64 / 2;
    if let Some(link) = &mut output {
        link.start()?;
        link.pcm(initial)?;
    }
    initial.clear();

    let started = Instant::now();
    while panel.tick(&mut machine, &controls) {
        let elapsed = started.elapsed();
        // Paced by output frames. A continuous USB session can correct the residual
        // difference between the host clock and the audio clock using the S3 buffer.
        let due = (elapsed.as_micros() * SAMPLE_RATE / 1_000_000) as u64;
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
                    "{{\"running\":true,\"hardware\":{},\"ms\":{},\"peak\":{peak},\"events\":{},\"missed\":{missing},\"flashWrites\":{},\"lcdRevision\":{},\"frameVersion\":{frame_version}}}",
                    output.is_some(), elapsed.as_millis(), panel.events, machine.soc.flash.ops, lcd.revision,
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
                    link.lcd(&lcd.fb, lcd.inverted)?;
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
        machine.run(WORK_SIZE)?;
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
        link.finish()?;
    }
    Ok(())
}
