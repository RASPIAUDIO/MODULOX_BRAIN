mod link;
mod player;
mod realtime;

fn main() -> Result<(), Box<dyn std::error::Error>> {
    const USAGE: &str = "Usage: modulox-fm1-probe <firmware.fwsc> \
        [--jit | --realtime | --link <serial> | --validate | --play <flash.bin> <session-dir> [serial]]";
    let mut args = std::env::args_os().skip(1);
    let path = args.next().ok_or(USAGE)?;
    let mode = args.next();
    let extra: Vec<_> = args.collect();
    let binary = std::fs::read(path)?;
    let duration = std::time::Duration::from_secs(60);
    let mode_text = mode.as_deref().and_then(std::ffi::OsStr::to_str);
    match (mode_text, extra.as_slice()) {
        (None, []) if mode.is_none() => modulox_fm1_probe::run(&binary, duration, None, false)?,
        (Some("--jit"), []) => modulox_fm1_probe::run(&binary, duration, None, true)?,
        (Some("--realtime"), []) => realtime::run(&binary, duration, None)?,
        (Some("--link"), [serial]) => {
            realtime::run(&binary, duration, Some(link::Link::open(serial.as_ref())?))?;
        }
        (Some("--validate"), []) => {
            player::boot(&binary)?;
        }
        (Some("--play"), [state, session]) => {
            player::run(&binary, state.into(), session.as_ref(), None)?
        }
        (Some("--play"), [state, session, serial]) => {
            player::run(
                &binary,
                state.into(),
                session.as_ref(),
                Some(link::Link::open(serial.as_ref())?),
            )?;
        }
        _ => return Err(USAGE.into()),
    }
    Ok(())
}
