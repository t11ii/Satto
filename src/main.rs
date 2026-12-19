#[cfg(target_os = "macos")]
mod bridge;
mod editor;
mod geometry;
mod pixels;

#[cfg(target_os = "macos")]
fn main() {
    unsafe extern "C" {
        fn satto_run() -> i32;
    }
    // AppKit owns the main thread and dispatches the editor's events on it.
    std::process::exit(unsafe { satto_run() });
}
#[cfg(not(target_os = "macos"))]
fn main() {
    eprintln!("Satto requires macOS 26 or newer");
}
