//! Portable host for native conversions. No GTK, external converters or network.
#[path = "platform/portable.rs"]
mod platform;
#[path = "space_bundle.rs"]
mod space_bundle;
use platform::Host;
use prism::{
    Result, convert,
    platform_contract::{AtomicFilesystem, PlatformCapabilities},
};
use std::{
    env,
    fs::File,
    path::{Path, PathBuf},
};

fn run() -> Result<()> {
    let args: Vec<_> = env::args_os().skip(1).collect();
    if args.is_empty() || args[0] == "--help" {
        println!(
            "prism-core projects | import OFFICE_FILE | convert OP OUTPUT INPUT...\n{}",
            convert::OPERATIONS.join(" ")
        );
        return Ok(());
    }
    if args[0] == "--capabilities" || args[0] == "diagnostics" {
        let caps = PlatformCapabilities::current_portable();
        println!(
            "platform: {:?}\narch: {}\noperations: {}\nspace_bundle: true\noffice_native: docx,pptx,xlsx,odt,odp,ods\nimage_pdf: png,jpeg",
            caps.platform,
            std::env::consts::ARCH,
            convert::OPERATIONS.join(" ")
        );
        return Ok(());
    }
    if args[0] == "space-pack" && args.len() == 3 {
        let snapshot = Path::new(&args[1]);
        let dest = Path::new(&args[2]);
        if dest.try_exists()? {
            return Err("Destination exists".into());
        }
        return space_bundle::pack(snapshot, dest);
    }
    if args[0] == "space-unpack" && args.len() == 3 {
        let source = Path::new(&args[1]);
        let dest = Path::new(&args[2]);
        if dest.try_exists()? {
            return Err("Destination exists".into());
        }
        let parent = dest
            .parent()
            .filter(|p| !p.as_os_str().is_empty())
            .unwrap_or(Path::new("."));
        let stage = tempfile::Builder::new()
            .prefix("prism-space-")
            .tempdir_in(parent)?;
        let out = stage.path().join("space");
        space_bundle::unpack(source, &out, dest)?;
        std::fs::rename(out, dest)?;
        return Ok(());
    }
    if args[0] == "projects" && args.len() == 1 {
        let mut files = Vec::new();
        for entry in std::fs::read_dir(platform::projects()?)? {
            let entry = entry?;
            if entry.file_type()?.is_file()
                && entry.path().extension().is_some_and(|s| s == "prism")
            {
                files.push(entry.path());
            }
        }
        files.sort();
        for path in files {
            println!("{}", path.display());
        }
        return Ok(());
    }
    if args[0] == "import" && args.len() == 2 {
        let input = Path::new(&args[1]);
        let mut name = input.file_name().ok_or("Missing filename")?.to_os_string();
        name.push(".prism");
        let dest = platform::projects()?.join(name);
        publish("office-import", &dest, &[input])?;
        println!("{}", dest.display());
        return Ok(());
    }
    if args.len() < 4 || args[0] != "convert" {
        return Err("Expected convert OP OUTPUT INPUT...".into());
    }
    let op = args[1].to_str().ok_or("Invalid operation")?;
    let dest = PathBuf::from(&args[2]);
    let inputs: Vec<_> = args[3..].iter().map(Path::new).collect();
    publish(op, &dest, &inputs)
}
fn publish(op: &str, dest: &Path, inputs: &[&Path]) -> Result<()> {
    let dir = dest
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    if dest.try_exists()? {
        return Err("Destination exists".into());
    }
    let temp = tempfile::Builder::new().prefix("prism-").tempdir_in(dir)?;
    let output = temp.path().join("output");
    convert::staged(op, inputs, &output)?;
    // Windows FlushFileBuffers requires write access on this private staging file.
    let file = File::options().write(true).open(&output)?;
    if file.metadata()?.len() == 0 {
        return Err("Empty engine output".into());
    }
    file.sync_all()?;
    drop(file);
    // A same-volume hard link atomically publishes without replacing an existing path.
    Host.publish_no_replace(&output, dest)?;
    Ok(())
}
fn main() {
    if let Err(error) = run() {
        eprintln!("{error}");
        std::process::exit(1);
    }
}
