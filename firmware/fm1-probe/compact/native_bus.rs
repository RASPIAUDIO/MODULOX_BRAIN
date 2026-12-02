use super::Bus;

/// A shared memory interface for the precompiled arithmetic and load/store blocks.
/// The real bus retains its own clock, peripheral side effects and RAM code tracking.
pub(super) struct NativeBus<'a>(pub(super) &'a mut dyn Bus);

impl Bus for NativeBus<'_> {
    fn read8(&mut self, addr: u32) -> u8 {
        self.0.read8(addr)
    }
    fn read16(&mut self, addr: u32) -> u16 {
        self.0.read16(addr)
    }
    fn read32(&mut self, addr: u32) -> u32 {
        self.0.read32(addr)
    }
    fn write8(&mut self, addr: u32, v: u8) {
        self.0.write8(addr, v)
    }
    fn write16(&mut self, addr: u32, v: u16) {
        self.0.write16(addr, v)
    }
    fn write32(&mut self, addr: u32, v: u32) {
        self.0.write32(addr, v)
    }
}
