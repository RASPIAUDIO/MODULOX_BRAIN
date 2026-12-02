mod link;
mod realtime;

fn main() -> Result<(), Box<dyn std::error::Error>> {
    const USAGE: &str =
        "Usage: modulox-fm1-probe <firmware.fwsc> [--jit | --realtime | --link /dev/ttyACM0]";
    let mut args = std::env::args_os().skip(1);
    let path = args.next().ok_or(USAGE)?;
    let mode = args.next();
    let serial = if mode.as_deref() == Some(std::ffi::OsStr::new("--link")) {
        Some(args.next().ok_or(USAGE)?)
    } else {
        None
    };
    if args.next().is_some() {
        return Err(USAGE.into());
    }
    let binary = std::fs::read(path)?;
    let duration = std::time::Duration::from_secs(60);
    match mode.as_deref().and_then(std::ffi::OsStr::to_str) {
        None if mode.is_none() => modulox_fm1_probe::run(&binary, duration, None, false)?,
        Some("--jit") => modulox_fm1_probe::run(&binary, duration, None, true)?,
        Some("--realtime") => realtime::run(&binary, duration, None)?,
        Some("--link") => {
            let serial = serial.ok_or(USAGE)?;
            realtime::run(&binary, duration, Some(link::Link::open(serial.as_ref())?))?;
        }
        _ => return Err(USAGE.into()),
    }
    Ok(())
}
