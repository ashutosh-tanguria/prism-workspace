fn main() {
    println!("cargo:rerun-if-changed=ui");
    println!("cargo:rerun-if-changed=assets");
    println!("cargo:rerun-if-changed=scripts/native");
    assert!(
        std::process::Command::new("bash")
            .arg("scripts/native")
            .status()
            .unwrap()
            .success()
    );
    println!(
        "cargo:rustc-link-arg={}/native.o",
        std::env::var("OUT_DIR").unwrap()
    );
    for lib in [
        "gtk-4.so.1",
        "gtksourceview-5.so.0",
        "gio-2.0.so.0",
        "gobject-2.0.so.0",
        "glib-2.0.so.0",
        "gdk_pixbuf-2.0.so.0",
        "sqlite3.so.0",
        "cairo.so.2",
        "poppler-glib.so.8",
        "pangocairo-1.0.so.0",
        "pango-1.0.so.0",
        "archive.so.13",
        "json-c.so.5",
        "m.so.6",
    ] {
        println!("cargo:rustc-link-arg=-l:lib{lib}");
    }
}
