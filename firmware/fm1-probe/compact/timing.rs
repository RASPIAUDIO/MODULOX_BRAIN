//! Inclusive wall times for the bounded ESP32-S3 probe. The emulator runs on one task.
use std::sync::atomic::{AtomicU32, Ordering::Relaxed};

extern "C" {
    fn esp_timer_get_time() -> i64;
}
fn now() -> u32 {
    unsafe { esp_timer_get_time() as u32 }
}

pub struct Meter {
    calls: AtomicU32,
    us: AtomicU32,
}
pub struct Span<'a>(&'a Meter, u32);
impl Meter {
    const fn new() -> Self {
        Self {
            calls: AtomicU32::new(0),
            us: AtomicU32::new(0),
        }
    }
    pub fn start(&self) -> Span<'_> {
        Span(self, now())
    }
    pub fn totals(&self) -> (u32, u32) {
        (self.calls.load(Relaxed), self.us.load(Relaxed))
    }
}
impl Drop for Span<'_> {
    fn drop(&mut self) {
        let elapsed = now().wrapping_sub(self.1);
        self.0.us.fetch_add(elapsed, Relaxed);
        self.0.calls.fetch_add(1, Relaxed);
    }
}
pub static BUILD: Meter = Meter::new();
pub static DECODE: Meter = Meter::new();
pub static PROBE: Meter = Meter::new();
pub static RUN: Meter = Meter::new();
