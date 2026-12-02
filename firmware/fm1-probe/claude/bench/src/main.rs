use fm1_soc::machine::{Machine, Options};
use std::time::Instant;

const MIDI: &str = concat!(
    "2800:m903064,3800:m803000,",
    "4600:m903064903464903764903c64904064904364904864904c64,",
    "6600:m803000803400803700803c00804000804300804800804c00",
);

fn main() -> Result<(), String> {
    let mut args = std::env::args().skip(1);
    let path = args.next().ok_or("usage: fm1-bench <fwsc> [jit] [mhz]")?;
    let jit = args.next().as_deref() == Some("jit");
    let mhz: u64 = args.next().map(|s| s.parse().unwrap()).unwrap_or(240);
    let dump = args.next();
    let mut all: Vec<i16> = Vec::new();
    let mut hist: std::collections::HashMap<(&str, u32), u32> = Default::default();
    let package = std::fs::read(path).map_err(|e| e.to_string())?;
    let options = Options { jit, mhz, ..Options::default() };
    let mut m = Machine::from_package(&package, None, &options)?;
    fm1_soc::script::queue(&mut m.soc, MIDI);
    let phases = [("boot", 2000u64), ("idle", 2800), ("one_note", 3800), ("release", 4600), ("eight_notes", 6600), ("final_release", 6800)];
    let (mut pc, mut p0, mut p1) = (0u64, 0u64, 0u64);
    for (name, stop) in phases {
        let target = m.soc.periph.cycle_of_ms(stop);
        let t = Instant::now();
        let (mut frames, mut hash) = (0usize, 0u32);
        let (mut smp, mut isr) = (0u32, 0u32);
        let rev0 = m.soc.lcd.revision;
        while m.soc.periph.cycles < target {
            m.run(4099)?;
            smp += 1; isr += !m.cpu.irq_levels.is_empty() as u32;
            *hist.entry((name, m.cpu.pc & !0x3f)).or_default() += 1;
            let pcm = &mut m.soc.periph.audio;
            all.extend_from_slice(pcm);
            frames += pcm.len() / 2;
            for &s in pcm.iter() { hash = hash.rotate_left(5) ^ u32::from(s as u16); }
            pcm.clear();
        }
        let us = t.elapsed().as_micros() as u64;
        let c = m.soc.periph.cycles;
        let i0 = m.cpu.insn_count;
        let i1 = m.cpu1.as_ref().map_or(0, |c| c.insn_count);
        let dc = c - pc;
        println!("{name:14} cycles={dc:>11} insn0={:>11} ({:5.1}%) insn1={:>11} ({:5.1}%) host_ms={:>7} mips={:6.1} frames={frames} pcm={hash:08x} isr={:4.1}% lcdrev={}",
            i0 - p0, 100.0 * (i0 - p0) as f64 / dc as f64, i1 - p1, 100.0 * (i1 - p1) as f64 / dc as f64, us / 1000,
            ((i0 - p0) + (i1 - p1)) as f64 / us as f64, 100.0 * isr as f64 / smp as f64, m.soc.lcd.revision - rev0);
        pc = c; p0 = i0; p1 = i1;
    }
    if let Some(d) = dump {
        let bytes: Vec<u8> = all.iter().flat_map(|s| s.to_le_bytes()).collect();
        std::fs::write(&d, bytes).unwrap();
        for ph in ["idle", "eight_notes"] {
            let mut v: Vec<_> = hist.iter().filter(|((n, _), _)| *n == ph).map(|((_, pc), c)| (*c, *pc)).collect();
            v.sort_unstable_by(|a, b| b.cmp(a));
            let tot: u32 = v.iter().map(|x| x.0).sum();
            println!("pc histogram {ph} ({} buckets)", v.len());
            for (c, pc) in v.iter().take(25) { println!("  {pc:#010x} {:5.1}%", 100.0 * *c as f64 / tot as f64); }
        }
    }
    Ok(())
}
