use super::{Bus, Cond, Cpu, Fast, Op};

/// Execute whole iterations of a three-instruction delay loop. Each iteration
/// increments a word, reads it back via SP, and branches while it is below a
/// register limit. All three operations leave the flags alone.
pub(super) fn run<B: Bus>(
    cpu: &mut Cpu,
    bus: &mut B,
    pc: u32,
    start: u32,
    budget: u32,
    extra_tick: u64,
) -> Option<(u32, u32)> {
    let ops = &cpu.bops[start as usize..start as usize + 3];
    let Fast::BrR {
        a,
        b: limit,
        cond: Cond::LtU,
        target,
    } = ops[2].fast
    else {
        return None;
    };
    if target != pc {
        return None;
    }
    let Fast::MemA4 {
        b: base,
        off: 0,
        op: Op::Add,
        rk: 1,
        rv: 1,
    } = ops[0].fast
    else {
        return None;
    };
    let Fast::LdWSp { d, off: 0 } = ops[1].fast else {
        return None;
    };
    if a != d
        || d == base
        || d == limit
        || d >= 16
        || base >= 16
        || limit >= 16
        || cpu.regs[usize::from(base)] != cpu.sp
        || ops.iter().any(|op| op.careful || op.pair_head || op.glue)
        || !bus.ordinary_counter_word(cpu.sp)
    {
        return None;
    }

    // The first instruction's tick has been paid at entry to run_fast.
    // Stop before any interrupt, peripheral event or scheduler boundary.
    let room = bus
        .tick_room()
        .saturating_add(1)
        .saturating_sub(extra_tick)
        .min(u64::from(budget));
    let before = bus.read32(cpu.sp);
    let limit = cpu.regs[usize::from(limit)];
    let iterations = (room as u32 / 3).min(limit.saturating_sub(before));
    if iterations < 2 {
        return None;
    }
    let after = before + iterations;
    bus.write32(cpu.sp, after);
    cpu.regs[usize::from(d)] = after;
    let next = if after < limit {
        pc
    } else {
        pc + ops.iter().map(|op| u32::from(op.len)).sum::<u32>()
    };
    Some((3 * iterations, next))
}
