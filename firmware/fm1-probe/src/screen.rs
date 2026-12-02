use std::time::Duration;

pub const SIDE: usize = 240;
pub const STRIPE_HEIGHT: usize = 8;
const STRIPES: usize = SIDE / STRIPE_HEIGHT;
const STRIPE_PIXELS: usize = SIDE * STRIPE_HEIGHT;
const RAW_BYTES: usize = STRIPE_PIXELS * 2;
const LCD_BYTES_PER_SECOND: u64 = 160_000;

pub struct Screen {
    pixels: Vec<u16>,
    known: [bool; STRIPES],
    next: usize,
    rectangle: Vec<u16>,
    pub hash: u32,
    pub bytes: u64,
    pub updates: u64,
    pub first_full: Option<Duration>,
}

impl Screen {
    pub fn new() -> Self {
        Self {
            pixels: vec![0; SIDE * SIDE],
            known: [false; STRIPES],
            next: 0,
            rectangle: Vec::with_capacity(STRIPE_PIXELS),
            hash: 2166136261,
            bytes: 0,
            updates: 0,
            first_full: None,
        }
    }

    pub fn packet(
        &mut self,
        framebuffer: &[u16],
        inverted: bool,
        rectangles: bool,
        packet: &mut Vec<u8>,
    ) -> Option<(u8, u8)> {
        if framebuffer.len() != SIDE * SIDE {
            return None;
        }
        let mask = if inverted { u16::MAX } else { 0 };
        for _ in 0..STRIPES {
            let stripe = self.next;
            self.next = (self.next + 1) % STRIPES;
            let start = stripe * STRIPE_PIXELS;
            let end = start + STRIPE_PIXELS;
            let current = &framebuffer[start..end];
            let cached = &mut self.pixels[start..end];
            let (mut left, mut right) = if self.known[stripe] {
                let mut left = SIDE;
                let mut right = 0;
                for (cy, py) in current.chunks_exact(SIDE).zip(cached.chunks_exact(SIDE)) {
                    for (x, (&incoming, &previous)) in cy.iter().zip(py).enumerate() {
                        if incoming ^ mask != previous {
                            left = left.min(x);
                            right = right.max(x + 1);
                        }
                    }
                }
                if left >= right {
                    continue;
                }
                (left, right)
            } else {
                (0, SIDE)
            };
            if !rectangles {
                left = 0;
                right = SIDE;
            }

            let width = right - left;
            self.rectangle.clear();
            for (incoming, previous) in current
                .chunks_exact(SIDE)
                .zip(cached.chunks_exact_mut(SIDE))
            {
                for (px, saved) in incoming[left..right].iter().zip(&mut previous[left..right]) {
                    *saved = px ^ mask;
                    self.rectangle.push(*saved);
                }
            }
            let kind = if rectangles {
                packet.extend_from_slice(&[left as u8, (width - 1) as u8, 1]);
                encode_runs(&self.rectangle, packet);
                if packet.len() >= 3 + self.rectangle.len() * 2 {
                    packet.truncate(3);
                    packet[2] = 0;
                    append_pixels(&self.rectangle, packet);
                }
                if packet.len() > RAW_BYTES {
                    packet.clear();
                    append_pixels(&self.rectangle, packet);
                    2
                } else {
                    8
                }
            } else {
                append_pixels(&self.rectangle, packet);
                2
            };
            self.known[stripe] = true;
            for word in [stripe as u16, left as u16, width as u16]
                .into_iter()
                .chain(self.rectangle.iter().copied())
            {
                self.hash = (self.hash ^ u32::from(word)).wrapping_mul(16777619);
            }
            self.bytes += (packet.len() + 6) as u64;
            self.updates += 1;
            return Some((kind, stripe as u8));
        }
        None
    }

    pub fn advance(&mut self, elapsed: Duration) {
        if self.first_full.is_none() && self.known.iter().all(|known| *known) {
            self.first_full = Some(elapsed);
        }
    }

    pub fn delay(payload: Option<usize>) -> Duration {
        let micros = payload.map_or(8000, |bytes| {
            (((bytes + 6) as u64 * 1_000_000).div_ceil(LCD_BYTES_PER_SECOND)).max(3000)
        });
        Duration::from_micros(micros)
    }
}

fn append_pixels(pixels: &[u16], packet: &mut Vec<u8>) {
    for pixel in pixels {
        packet.extend_from_slice(&pixel.to_le_bytes());
    }
}

fn encode_runs(mut pixels: &[u16], packet: &mut Vec<u8>) {
    while let Some(&first) = pixels.first() {
        let repeated = pixels
            .iter()
            .take(128)
            .take_while(|&&px| px == first)
            .count();
        if repeated >= 3 {
            packet.push(0x80 | (repeated - 1) as u8);
            packet.extend_from_slice(&first.to_le_bytes());
            pixels = &pixels[repeated..];
        } else {
            let literal = pixels
                .windows(3)
                .take(128)
                .position(|p| p[0] == p[1] && p[1] == p[2])
                .unwrap_or(pixels.len().min(128));
            packet.push((literal - 1) as u8);
            append_pixels(&pixels[..literal], packet);
            pixels = &pixels[literal..];
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn clips_changed_columns_and_encodes_repeated_pixels() {
        let mut screen = Screen::new();
        let mut packet = Vec::new();
        let mut pixels = vec![0; SIDE * SIDE];
        for _ in 0..STRIPES {
            screen.packet(&pixels, false, true, &mut packet).unwrap();
            packet.clear();
        }
        for row in 0..STRIPE_HEIGHT {
            let index = row * SIDE + 18;
            pixels[index..index + 4].fill(0xa6c5);
        }
        let patch = screen.packet(&pixels, false, true, &mut packet);
        assert_eq!(patch, Some((8, 0)));
        assert_eq!(packet, [18, 3, 1, 0x9f, 0xc5, 0xa6]);
        packet.clear();
        assert!(screen.packet(&pixels, false, true, &mut packet).is_none());
    }

    #[test]
    fn incompressible_full_stripe_fits_old_wire_limit() {
        let mut screen = Screen::new();
        let mut packet = Vec::new();
        let pixels: Vec<u16> = (0..(SIDE * SIDE) as u16).collect();
        assert_eq!(
            screen.packet(&pixels, true, true, &mut packet),
            Some((2, 0))
        );
        assert_eq!(packet.len(), RAW_BYTES);
        assert_eq!(&packet[..4], &[255, 255, 254, 255]);
    }
}
