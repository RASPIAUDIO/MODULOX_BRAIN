use std::fs::{File, OpenOptions};
use std::io::{BufRead, BufReader, Write};
use std::path::Path;
use std::process::Command;
use std::time::{Duration, Instant};

const STRIPE_PIXELS: usize = 240 * 8;
const STRIPES: usize = 30;

pub struct Link {
    port: BufReader<File>,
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
        Ok(Self {
            port: BufReader::new(port),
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
        let port = self.port.get_mut();
        port.write_all(&[b'F', b'1', message, value, length[0], length[1]])
            .and_then(|()| port.write_all(&self.packet))
            .map_err(|error| error.to_string())?;
        self.packet.clear();
        Ok(())
    }

    pub fn start(&mut self) -> Result<(), String> {
        self.send(0, 0)?;
        let deadline = Instant::now() + Duration::from_secs(5);
        while Instant::now() < deadline {
            let mut line = Vec::new();
            self.port
                .read_until(b'\n', &mut line)
                .map_err(|error| error.to_string())?;
            if line.ends_with(b"FM1 link started\n") || line.ends_with(b"FM1 link started\r\n") {
                return Ok(());
            }
        }
        Err("Missing start acknowledgement from the Modulox".into())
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
        while Instant::now() < deadline {
            let mut line = String::new();
            self.port
                .read_line(&mut line)
                .map_err(|error| error.to_string())?;
            if line.starts_with("FM1 link result=") {
                println!("{}", line.trim());
                let mut fields = line.split_ascii_whitespace();
                if fields.nth(2) == Some("result=0")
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
}
