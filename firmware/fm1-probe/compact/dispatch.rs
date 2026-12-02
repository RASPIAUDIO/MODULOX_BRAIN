//! Count interpreted micro-ops and single-step attempts in 256-byte guest code regions.
use std::cell::RefCell;
use std::collections::HashMap;

thread_local! {
    static REGIONS: RefCell<HashMap<u32, u64>> = RefCell::default();
}

pub fn record(pc: u32) {
    REGIONS.with(|regions| *regions.borrow_mut().entry(pc & !255).or_default() += 1);
}

pub fn report() {
    REGIONS.with(|regions| {
        let mut rows: Vec<_> = regions.borrow_mut().drain().collect();
        let total: u64 = rows.iter().map(|(_, hits)| hits).sum();
        rows.sort_unstable_by_key(|&(pc, hits)| (std::cmp::Reverse(hits), pc));
        print!("FM1 dispatch total={total} bins={}", rows.len());
        for (pc, hits) in rows.iter().take(10) {
            print!(" {pc:08x}={hits}");
        }
        println!();
    });
}
