#![cfg_attr(windows, windows_subsystem = "windows")]

#[cfg(any(target_os = "macos", windows))]
mod bridge;
mod editor;
mod geometry;
mod pixels;
#[cfg(any(windows, test))]
mod win_pixels;

#[cfg(any(target_os = "macos", windows))]
fn main() {
    unsafe extern "C" {
        fn satto_run() -> i32;
    }
    // The native message loop owns the editor and dispatches its events.
    std::process::exit(unsafe { satto_run() });
}
#[cfg(not(any(target_os = "macos", windows)))]
fn main() {
    eprintln!("Satto requires macOS or Windows");
}
