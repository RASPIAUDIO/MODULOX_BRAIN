use super::{IsaEntry, SlotKind, SlotSpec};
use std::sync::OnceLock;

struct Reader(&'static [u8]);

impl Reader {
    fn take(&mut self, bytes: usize) -> &'static [u8] {
        let (part, rest) = self.0.split_at(bytes);
        self.0 = rest;
        part
    }

    fn number<const N: usize>(&mut self) -> [u8; N] {
        self.take(N).try_into().unwrap()
    }

    fn byte(&mut self) -> u8 {
        self.take(1)[0]
    }

    fn word(&mut self) -> u16 {
        u16::from_le_bytes(self.number())
    }

    fn string(&mut self) -> &'static str {
        let size = usize::from(self.word());
        std::str::from_utf8(self.take(size)).unwrap()
    }

    fn list<T>(&mut self, count: usize, mut item: impl FnMut(&mut Self) -> T) -> &'static [T] {
        Box::leak((0..count).map(|_| item(self)).collect::<Vec<_>>().into_boxed_slice())
    }

    fn entry(&mut self) -> IsaEntry {
        let name = self.string();
        let syntax = self.string();
        let len = self.byte();
        let count = u32::from_le_bytes(self.number());
        let mask = u64::from_le_bytes(self.number());
        let match_ = u64::from_le_bytes(self.number());
        let group = self.string();
        let aliases = usize::from(self.byte());
        let alt = self.list(aliases, Self::string);
        let observations = usize::from(self.word());
        let samples = self.list(observations, |data| u64::from_le_bytes(data.number()));
        let operands = usize::from(self.byte());
        let slots = self.list(operands, Self::slot);
        IsaEntry { name, syntax, len, count, mask, match_, group, alt, samples, slots }
    }

    fn slot(&mut self) -> SlotSpec {
        const KINDS: [SlotKind; 11] = [
            SlotKind::Imm, SlotKind::Rel, SlotKind::Adj, SlotKind::Blk, SlotKind::Scaled,
            SlotKind::Const, SlotKind::Zero32, SlotKind::Bit, SlotKind::NBit,
            SlotKind::Composed, SlotKind::NComposed,
        ];
        let kind = KINDS[usize::from(self.byte())];
        let hi = self.byte();
        let lo = self.byte();
        let mult = i32::from_le_bytes(self.number());
        let adj = i32::from_le_bytes(self.number());
        let count = usize::from(self.byte());
        let pieces = self.list(count, |data| (data.byte(), data.byte()));
        SlotSpec { kind, pieces, mult, adj, hi, lo }
    }
}

struct Table {
    entries: &'static [IsaEntry],
    offsets: [usize; 257],
    indices: Vec<u16>,
}

fn table() -> &'static Table {
    static TABLE: OnceLock<Table> = OnceLock::new();
    TABLE.get_or_init(|| {
        let packed = include_bytes!("isa.zlib");
        let data = miniz_oxide::inflate::decompress_to_vec_zlib_with_limit(packed, 1024 * 1024)
            .expect("compiled-in pi32v2 table");
        let mut reader = Reader(Box::leak(data.into_boxed_slice()));
        let entries = usize::from(reader.word());
        let entries = reader.list(entries, Reader::entry);
        assert!(reader.0.is_empty());
        let mut offsets = [0; 257];
        let mut indices = Vec::new();
        for byte in 0..=u8::MAX {
            indices.extend(entries.iter().enumerate().filter_map(|(index, entry)| {
                ((byte & entry.mask as u8) == entry.match_ as u8).then_some(index as u16)
            }));
            offsets[usize::from(byte) + 1] = indices.len();
        }
        Table { entries, offsets, indices }
    })
}

pub fn isa() -> &'static [IsaEntry] {
    table().entries
}

pub fn candidates(first_byte: u8) -> impl Iterator<Item = &'static IsaEntry> {
    let table = table();
    let byte = usize::from(first_byte);
    // Keep source order so the full mask and observed-encoding tiebreak are unchanged.
    table.indices[table.offsets[byte]..table.offsets[byte + 1]]
        .iter()
        .map(|&index| &table.entries[usize::from(index)])
}
