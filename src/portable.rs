//! Portable host for native conversions. No GTK, external converters or network.
use prism::{Result, convert, platform_contract::PlatformCapabilities};
use std::{
    env,
    fs::File,
    path::{Path, PathBuf},
};

fn run() -> Result<()> {
    let args: Vec<_> = env::args_os().skip(1).collect();
    if args.is_empty() || args[0] == "--help" {
        println!(
            "prism-core convert OP OUTPUT INPUT...\n{}",
            convert::OPERATIONS.join(" ")
        );
        return Ok(());
    }
    if args[0] == "--capabilities" {
        println!(
            "{:?}\n{}",
            PlatformCapabilities::current_portable().platform,
            convert::OPERATIONS.join(" ")
        );
        return Ok(());
    }
    if args.len() < 4 || args[0] != "convert" {
        return Err("Expected convert OP OUTPUT INPUT...".into());
    }
    let op = args[1].to_str().ok_or("Invalid operation")?;
    let dest = PathBuf::from(&args[2]);
    let dir = dest
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    if dest.try_exists()? {
        return Err("Destination exists".into());
    }
    let temp = tempfile::Builder::new().prefix("prism-").tempdir_in(dir)?;
    let output = temp.path().join("output");
    let inputs: Vec<_> = args[3..].iter().map(Path::new).collect();
    convert::staged(op, &inputs, &output)?;
    let file = File::open(&output)?;
    if file.metadata()?.len() == 0 {
        return Err("Empty engine output".into());
    }
    file.sync_all()?;
    drop(file);
    // A same-volume hard link atomically publishes without replacing an existing path.
    std::fs::hard_link(output, dest)?;
    Ok(())
}
fn main() {
    if let Err(error) = run() {
        eprintln!("{error}");
        std::process::exit(1);
    }
}
