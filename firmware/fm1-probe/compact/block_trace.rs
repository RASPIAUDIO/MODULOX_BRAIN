use super::BOp;
use std::{cell::RefCell, collections::HashMap};

type Samples = HashMap<u32, (u64, Vec<BOp>)>;
thread_local! { static BLOCKS: RefCell<Option<Samples>> = RefCell::default(); }

pub fn start() {
    BLOCKS.with(|blocks| blocks.replace(Some(HashMap::new())));
}

pub(super) fn visit(pc: u32, ops: &[BOp]) {
    BLOCKS.with(|blocks| {
        if let Some(samples) = blocks.borrow_mut().as_mut() {
            samples.entry(pc).or_insert_with(|| (0, ops.to_vec())).0 += 1;
        }
    });
}

pub fn finish() {
    let mut rows: Vec<_> = BLOCKS.with(|b| b.take().unwrap()).into_iter().collect();
    rows.sort_unstable_by_key(|(pc, (hits, ops))| {
        (std::cmp::Reverse(*hits * ops.len() as u64), *pc)
    });
    for (pc, (hits, ops)) in rows {
        if ops.iter().any(|op| op.careful || op.pair_head || op.glue) {
            continue;
        }
        print!("NATIVE {pc:08x} {hits}");
        for op in ops {
            print!("|{} {:?}", op.len, op.fast);
        }
        println!();
    }
}
