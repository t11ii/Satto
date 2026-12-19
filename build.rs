use std::{env, path::PathBuf, process::Command};

fn main() {
    println!("cargo:rerun-if-changed=mac");
    if env::var("CARGO_CFG_TARGET_OS").as_deref() != Ok("macos") {
        return;
    }
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());
    let mut objects = Vec::new();
    for name in ["App", "Canvas", "Render", "Smoke"] {
        let file = format!("mac/{name}.m");
        let obj = out.join(format!("{name}.o"));
        assert!(
            Command::new("xcrun")
                .args([
                    "clang",
                    "-c",
                    "-O2",
                    "-fobjc-arc",
                    "-fblocks",
                    "-Wall",
                    "-Wextra",
                    "-Wno-unused-parameter",
                    "-Werror=implicit-function-declaration",
                    "-mmacosx-version-min=26.0",
                    "-o"
                ])
                .arg(&obj)
                .arg(file)
                .status()
                .unwrap()
                .success()
        );
        objects.push(obj);
    }
    assert!(
        Command::new("xcrun")
            .args(["libtool", "-static", "-o"])
            .arg(out.join("libsatto_ui.a"))
            .args(objects)
            .status()
            .unwrap()
            .success()
    );
    println!("cargo:rustc-link-search=native={}", out.display());
    println!("cargo:rustc-link-lib=static=satto_ui");
    println!("cargo:rustc-link-arg=-ObjC");
    for name in [
        "AppKit",
        "Foundation",
        "ScreenCaptureKit",
        "CoreGraphics",
        "Carbon",
        "QuartzCore",
        "UniformTypeIdentifiers",
        "ImageIO",
    ] {
        println!("cargo:rustc-link-lib=framework={name}");
    }
}
