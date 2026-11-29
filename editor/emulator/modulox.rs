//! Virtual front panel and codec on the Modulox Brain ESP32-S3 board.
use crate::i2c::I2cDevice;
use esp_soc::{board::BoardModel, devices::DcsPanel};

const WIDTH: usize = 280;
const HEIGHT: usize = 240;
const LCD_DC: u8 = 8;
const LCD_RESET: u8 = 9;
const BACKLIGHT: u8 = 45;
const BUTTONS: [(&str, u8); 5] = [("menu", 0), ("left", 12), ("center", 1), ("right", 38), ("push", 39)];
const ENCODER: (u8, u8) = (6, 7);

pub struct Modulox {
    lcd: DcsPanel,
    backlight: bool,
}

impl Modulox {
    pub fn new() -> Self {
        Self { lcd: DcsPanel::st7789(), backlight: false }
    }

    fn frame(&self) -> Vec<u16> {
        let mut frame = vec![0; WIDTH * HEIGHT];
        if !self.backlight || self.lcd.sleeping || !self.lcd.on {
            return frame;
        }
        let madctl = self.lcd.madctl;
        for (index, pixel) in frame.iter_mut().enumerate() {
            let (mut col, mut row) = (index % WIDTH + 20, index / WIDTH);
            if madctl & 0x20 != 0 {
                std::mem::swap(&mut col, &mut row);
            }
            if col >= self.lcd.cols || row >= self.lcd.rows {
                continue;
            }
            if madctl & 0x40 != 0 {
                col = self.lcd.cols - 1 - col;
            }
            if madctl & 0x80 != 0 {
                row = self.lcd.rows - 1 - row;
            }
            // The installed glass needs INVON for normal colours. GRAM holds
            // the same RGB565 pixels that the firmware exposes over SCREEN.
            *pixel = self.lcd.gram[row * self.lcd.cols + col];
        }
        frame
    }
}

impl BoardModel for Modulox {
    fn name(&self) -> &'static str { "modulox" }

    fn gpio_changes(&mut self, changes: &[(u8, bool)]) {
        for &(pin, level) in changes {
            match pin {
                LCD_DC => self.lcd.dc = level,
                LCD_RESET if !level => self.lcd.reset(),
                BACKLIGHT => self.backlight = !level,
                _ => {}
            }
        }
    }

    fn spi_tx(&mut self, host: u8, data: &[u8]) {
        if host == 2 {
            for &byte in data { self.lcd.byte(byte); }
        }
    }

    fn i2c_devices(&mut self) -> Vec<(u8, u8, Box<dyn I2cDevice>)> {
        vec![(0, 0x1a, Box::new(Wm8960 { registers: [0; 128], first: None }))]
    }

    fn input_levels(&self) -> Vec<(u8, bool)> {
        BUTTONS.into_iter().map(|(_, pin)| (pin, true)).chain([(ENCODER.0, true), (ENCODER.1, true)]).collect()
    }

    fn named_pin(&self, name: &str) -> Option<u8> {
        BUTTONS.iter().find(|(label, _)| *label == name).map(|(_, pin)| *pin)
    }

    fn encoder(&self) -> Option<(u8, u8)> { Some(ENCODER) }

    fn display(&self) -> Option<(u32, u32, Vec<u16>, u64)> {
        Some((WIDTH as u32, HEIGHT as u32, self.frame(), self.display_version()))
    }

    fn display_version(&self) -> u64 { self.lcd.pixels_written }
    fn display_frames(&self) -> u64 { self.lcd.frames }
    fn display_quiet_push(&self) -> bool { true }

    fn report(&self) -> String {
        format!("[modulox] LCD: {} writes, {} pixels, MADCTL={:#04x}, on={}, bbox={:?}",
            self.lcd.frames, self.lcd.pixels_written, self.lcd.madctl, self.lcd.on, self.lcd.bbox())
    }
}

/// Write-only 7-bit address / 9-bit data control bus. Audio is observed at I2S0.
struct Wm8960 {
    registers: [u16; 128],
    first: Option<u8>,
}

impl I2cDevice for Wm8960 {
    fn start(&mut self, read: bool) -> bool {
        self.first = None;
        !read
    }

    fn write(&mut self, byte: u8) -> bool {
        if let Some(first) = self.first.take() {
            let register = usize::from(first >> 1);
            if register == 0x0f {
                self.registers.fill(0);
            } else {
                self.registers[register] = (u16::from(first & 1) << 8) | u16::from(byte);
            }
        } else {
            self.first = Some(byte);
        }
        true
    }

    fn read(&mut self) -> u8 { 0xff }
}
