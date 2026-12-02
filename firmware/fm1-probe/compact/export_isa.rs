use fm1_isa::{IsaEntry, SlotKind, ISA};
use std::io::{self, Write};

fn write_string(out: &mut impl Write, value: &str) -> io::Result<()> {
    let bytes = value.as_bytes();
    out.write_all(&u16::try_from(bytes.len()).unwrap().to_le_bytes())?;
    out.write_all(bytes)
}

fn write_entry(out: &mut impl Write, entry: &IsaEntry, groups: &[Vec<&IsaEntry>; 256]) -> io::Result<()> {
    write_string(out, entry.name)?;
    write_string(out, entry.syntax)?;
    out.write_all(&[entry.len])?;
    out.write_all(&entry.count.to_le_bytes())?;
    out.write_all(&entry.mask.to_le_bytes())?;
    out.write_all(&entry.match_.to_le_bytes())?;
    write_string(out, entry.group)?;
    out.write_all(&[u8::try_from(entry.alt.len()).unwrap()])?;
    for alias in entry.alt {
        write_string(out, alias)?;
    }

    // Samples only break ties. Exclude a sample if no other entry could match
    // its bytes, even allowing any suffix for entries with longer encodings.
    let known = (1u64 << (8 * entry.len)) - 1;
    let samples: Vec<_> = entry.samples.iter().copied().filter(|sample|
        groups[(sample & 255) as usize].iter().any(|other| !std::ptr::eq(*other, entry)
            && (sample ^ other.match_) & other.mask & known == 0)
    ).collect();
    out.write_all(&u16::try_from(samples.len()).unwrap().to_le_bytes())?;
    for sample in samples {
        out.write_all(&sample.to_le_bytes())?;
    }
    out.write_all(&[u8::try_from(entry.slots.len()).unwrap()])?;
    for slot in entry.slots {
        let kind = match slot.kind {
            SlotKind::Imm => 0, SlotKind::Rel => 1, SlotKind::Adj => 2,
            SlotKind::Blk => 3, SlotKind::Scaled => 4, SlotKind::Const => 5,
            SlotKind::Zero32 => 6, SlotKind::Bit => 7, SlotKind::NBit => 8,
            SlotKind::Composed => 9, SlotKind::NComposed => 10,
        };
        out.write_all(&[kind, slot.hi, slot.lo])?;
        out.write_all(&slot.mult.to_le_bytes())?;
        out.write_all(&slot.adj.to_le_bytes())?;
        out.write_all(&[u8::try_from(slot.pieces.len()).unwrap()])?;
        for &(from, to) in slot.pieces {
            out.write_all(&[from, to])?;
        }
    }
    Ok(())
}

fn main() -> io::Result<()> {
    let groups: [Vec<&IsaEntry>; 256] = std::array::from_fn(|byte|
        ISA.iter().filter(|entry| byte as u64 & entry.mask & 255 == entry.match_ & 255).collect()
    );
    let mut out = io::BufWriter::new(io::stdout().lock());
    out.write_all(&u16::try_from(ISA.len()).unwrap().to_le_bytes())?;
    for entry in ISA {
        write_entry(&mut out, entry, &groups)?;
    }
    out.flush()
}
