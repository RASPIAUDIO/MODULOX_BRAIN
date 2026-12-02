mod link;
mod player;
mod polyphony;
mod realtime;
mod screen;

fn main() -> Result<(), Box<dyn std::error::Error>> {
    const USAGE: &str = "Usage: modulox-fm1-probe <firmware.fwsc> \
        [--jit | --realtime | --polyphony [MHz] | --link <serial> | --validate | --play <flash.bin> <session-dir> [serial [--commission]]]";
    let mut args = std::env::args_os().skip(1);
    let path = args.next().ok_or(USAGE)?;
    if path == "--restore-brain" || path == "--reboot-bridge" {
        const RESTART_USAGE: &str =
            "Usage: modulox-fm1-probe [--restore-brain | --reboot-bridge] <serial>";
        let serial = args.next().ok_or(RESTART_USAGE)?;
        if args.next().is_some() {
            return Err(RESTART_USAGE.into());
        }
        link::Link::open(serial.as_ref())?.restart(path == "--restore-brain")?;
        return Ok(());
    }
    let mode = args.next();
    let extra: Vec<_> = args.collect();
    let binary = std::fs::read(path)?;
    let duration = std::time::Duration::from_secs(60);
    let mode_text = mode.as_deref().and_then(std::ffi::OsStr::to_str);
    match (mode_text, extra.as_slice()) {
        (None, []) if mode.is_none() => modulox_fm1_probe::run(&binary, duration, None, false)?,
        (Some("--jit"), []) => modulox_fm1_probe::run(&binary, duration, None, true)?,
        (Some("--realtime"), []) => realtime::run(&binary, duration, None)?,
        (Some("--polyphony"), []) => {
            polyphony::run(&binary, fm1_soc::machine::Options::default().mhz)?
        }
        (Some("--polyphony"), [clock]) => {
            polyphony::run(&binary, clock.to_str().ok_or(USAGE)?.parse()?)?;
        }
        (Some("--link"), [serial]) => {
            realtime::run(&binary, duration, Some(link::Link::open(serial.as_ref())?))?;
        }
        (Some("--validate"), []) => {
            player::boot(&binary)?;
        }
        (Some("--play"), [state, session]) => {
            player::run(&binary, state.into(), session.as_ref(), None, false)?
        }
        (Some("--play"), [state, session, serial]) => {
            player::run(
                &binary,
                state.into(),
                session.as_ref(),
                Some(link::Link::open(serial.as_ref())?),
                false,
            )?;
        }
        (Some("--play"), [state, session, serial, option]) if option == "--commission" => {
            player::run(
                &binary,
                state.into(),
                session.as_ref(),
                Some(link::Link::open(serial.as_ref())?),
                true,
            )?;
        }
        _ => return Err(USAGE.into()),
    }
    Ok(())
}
