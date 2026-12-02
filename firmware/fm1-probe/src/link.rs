use std::fs::{File, OpenOptions};
use std::io::{Read, Write};
use std::path::Path;
use std::process::Command;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{mpsc, Arc};
use std::thread;
use std::time::{Duration, Instant};

const STRIPE_PIXELS: usize = 240 * 8;
const STRIPES: usize = 30;

pub struct Link {
    port: File,
    replies: mpsc::Receiver<String>,
    done: Arc<AtomicBool>,
    flow: bool,
    pub midi_input: bool,
    pub midi_output: bool,
    pub speaker_control: bool,
    pub speaker_output: u8,
    pub speaker_fault: bool,
    pub reusable: bool,
    pub confirmed: bool,
    packet: Vec<u8>,
    lcd: Vec<u16>,
    known: [bool; STRIPES],
    next_stripe: usize,
    frames: u64,
    pcm_hash: u32,
}

impl Link {
    pub fn open(path: &Path) -> Result<Self, String> {
        let status = Command::new("stty")
            .arg("-F")
            .arg(path)
            .args(["raw", "-echo", "-hupcl", "min", "0", "time", "5"])
            .status()
            .map_err(|error| error.to_string())?;
        if !status.success() {
            return Err(format!("Could not configure {}", path.display()));
        }
        let port = OpenOptions::new()
            .read(true)
            .write(true)
            .open(path)
            .map_err(|error| error.to_string())?;
        let reader = port.try_clone().map_err(|error| error.to_string())?;
        let (sender, replies) = mpsc::sync_channel(64);
        let done = Arc::new(AtomicBool::new(false));
        let stop = done.clone();
        thread::spawn(move || {
            let mut reader = reader;
            let mut buffer = [0; 256];
            let mut line = Vec::with_capacity(256);
            while !stop.load(Ordering::Relaxed) {
                let count = match reader.read(&mut buffer) {
                    Ok(count) => count,
                    Err(error) if error.kind() == std::io::ErrorKind::Interrupted => continue,
                    Err(_) => break,
                };
                for &byte in &buffer[..count] {
                    if byte == b'\n' {
                        if let Ok(text) = std::str::from_utf8(&line) {
                            if let Some((_, reply)) = text.split_once("FM1 ") {
                                let _ = sender.try_send(reply.trim_end().to_owned());
                            }
                        }
                        line.clear();
                    } else if line.len() < 1024 {
                        line.push(byte);
                    }
                }
            }
        });
        Ok(Self {
            port,
            replies,
            done,
            flow: false,
            midi_input: false,
            midi_output: false,
            speaker_control: false,
            speaker_output: 0,
            speaker_fault: false,
            reusable: false,
            confirmed: false,
            packet: Vec::with_capacity(2 * STRIPE_PIXELS),
            lcd: vec![0; STRIPE_PIXELS * STRIPES],
            known: [false; STRIPES],
            next_stripe: 0,
            frames: 0,
            pcm_hash: 0,
        })
    }

    fn send(&mut self, message: u8, value: u8) -> Result<(), String> {
        let length = (self.packet.len() as u16).to_le_bytes();
        let port = &mut self.port;
        port.write_all(&[b'F', b'1', message, value, length[0], length[1]])
            .and_then(|()| port.write_all(&self.packet))
            .map_err(|error| error.to_string())?;
        self.packet.clear();
        Ok(())
    }

    pub fn start(&mut self) -> Result<(), String> {
        self.send(0, 0)?;
        let deadline = Instant::now() + Duration::from_secs(5);
        while let Ok(line) = self
            .replies
            .recv_timeout(deadline.saturating_duration_since(Instant::now()))
        {
            if line.starts_with("flow ") {
                self.flow = true;
                self.reusable = line == "flow service";
            } else if line == "bridge active" {
                self.confirmed = true;
            } else if line == "midi input" || line == "midi duplex" {
                self.midi_input = true;
                self.midi_output = line == "midi duplex";
            } else if line == "speaker control" {
                self.speaker_control = true;
            } else if line == "link started" {
                return Ok(());
            }
        }
        Err("Missing start acknowledgement from the Modulox".into())
    }

    pub fn request_queue(&mut self) -> Result<(), String> {
        if self.flow {
            self.send(5, 0)?;
        }
        Ok(())
    }

    pub fn feedback(&mut self, mut midi: impl FnMut(&[u8])) -> Option<u32> {
        let mut latest = None;
        for line in self.replies.try_iter() {
            if line == "service confirmed" {
                self.confirmed = true;
                println!("FM1 {line}");
            }
            if let Some(hex) = line.strip_prefix("midi=") {
                let mut bytes = [0; 32];
                if hex.len() % 2 == 0 && hex.len() <= bytes.len() * 2 {
                    if let Some(count) = decode_midi_hex(hex.as_bytes(), &mut bytes) {
                        midi(&bytes[..count]);
                    }
                }
            }
            if line.starts_with("queue=") {
                for field in line.split_ascii_whitespace() {
                    if let Some(depth) = field
                        .strip_prefix("queue=")
                        .and_then(|v| v.parse::<u32>().ok())
                    {
                        if depth <= 8192 {
                            latest = Some(depth);
                        }
                    } else if let Some(value) =
                        field.strip_prefix("speaker=").and_then(|v| v.parse().ok())
                    {
                        self.speaker_output = value;
                    } else if let Some(value) = field.strip_prefix("speaker_fault=") {
                        self.speaker_fault = value == "1";
                    }
                }
            }
        }
        latest
    }

    pub fn send_midi(&mut self, bytes: &[u8]) -> Result<(), String> {
        if self.midi_output {
            for block in bytes.chunks(64) {
                self.packet.extend_from_slice(block);
                self.send(7, 0)?;
            }
        }
        Ok(())
    }

    pub fn set_speaker(&mut self, output: u8, level: i8) -> Result<(), String> {
        if self.speaker_control {
            self.packet.push((level + 60) as u8);
            self.send(4, output)?;
        }
        Ok(())
    }

    pub fn confirm_bridge(&mut self) -> Result<(), String> {
        if !self.reusable {
            return Err("The temporary USB receiver cannot be installed".into());
        }
        self.send(6, 1)
    }

    pub fn pcm(&mut self, samples: &[i16]) -> Result<(), String> {
        const SAMPLES_PER_PACKET: usize = 512;
        for batch in samples.chunks(SAMPLES_PER_PACKET) {
            for sample in batch {
                self.packet.extend_from_slice(&sample.to_le_bytes());
                self.pcm_hash = self.pcm_hash.rotate_left(5) ^ u32::from(*sample as u16);
            }
            self.send(1, 0)?;
            self.frames += (batch.len() / 2) as u64;
        }
        Ok(())
    }

    pub fn lcd(&mut self, framebuffer: &[u16], inverted: bool) -> Result<(), String> {
        let mask = if inverted { u16::MAX } else { 0 };
        for _ in 0..STRIPES {
            let stripe = self.next_stripe;
            self.next_stripe = (stripe + 1) % STRIPES;
            let start = stripe * STRIPE_PIXELS;
            let end = start + STRIPE_PIXELS;
            let current = &framebuffer[start..end];
            let sent = &mut self.lcd[start..end];
            if self.known[stripe] && current.iter().zip(sent.iter()).all(|(a, b)| a ^ mask == *b) {
                continue;
            }
            for (incoming, previous) in current.iter().zip(sent) {
                *previous = incoming ^ mask;
                self.packet.extend_from_slice(&previous.to_le_bytes());
            }
            self.known[stripe] = true;
            return self.send(2, stripe as u8);
        }
        Ok(())
    }

    pub fn finish(&mut self) -> Result<(), String> {
        self.send(3, 0)?;
        let deadline = Instant::now() + Duration::from_secs(5);
        let expected_frames = format!("sent_frames={}", self.frames);
        let expected_hash = format!("pcm={:08x}", self.pcm_hash);
        while let Ok(line) = self
            .replies
            .recv_timeout(deadline.saturating_duration_since(Instant::now()))
        {
            if line.starts_with("link result=") {
                println!("FM1 {line}");
                let mut fields = line.split_ascii_whitespace();
                if fields.nth(1) == Some("result=0")
                    && fields.clone().any(|field| field == expected_frames)
                    && fields.any(|field| field == expected_hash)
                {
                    return Ok(());
                }
                return Err(
                    "Modulox USB stream disagrees with host PCM or reported a failure".into(),
                );
            }
        }
        Err("Missing Modulox I2S and LCD results".into())
    }

    pub fn restart(&mut self, restore_brain: bool) -> Result<(), String> {
        self.start()?;
        let (command, acknowledgement) = if restore_brain {
            (0, "returning to Brain")
        } else {
            (2, "rebooting bridge")
        };
        self.send(6, command)?;
        let deadline = Instant::now() + Duration::from_secs(5);
        while let Ok(line) = self
            .replies
            .recv_timeout(deadline.saturating_duration_since(Instant::now()))
        {
            if line == acknowledgement {
                return Ok(());
            }
        }
        Err("The bridge did not acknowledge the restart".into())
    }
}

impl Drop for Link {
    fn drop(&mut self) {
        self.done.store(true, Ordering::Relaxed);
    }
}

fn decode_midi_hex(hex: &[u8], output: &mut [u8]) -> Option<usize> {
    for (result, pair) in output.iter_mut().zip(hex.chunks_exact(2)) {
        let high = char::from(pair[0]).to_digit(16)?;
        let low = char::from(pair[1]).to_digit(16)?;
        *result = ((high << 4) | low) as u8;
    }
    Some(hex.len() / 2)
}
