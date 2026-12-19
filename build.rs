use std::{env, path::PathBuf, process::Command};

fn main() {
    println!("cargo:rerun-if-changed=native");
    if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows") {
        windows();
        return;
    }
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

// MSVC uses the x64 Developer Command Prompt. GNU uses the same MinGW tools
// for native builds and cross-compilation, without any runtime DLLs to ship.
fn windows() {
    println!("cargo:rerun-if-changed=win");
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());
    let msvc = env::var("CARGO_CFG_TARGET_ENV").unwrap() == "msvc";
    let static_crt = env::var("CARGO_CFG_TARGET_FEATURE")
        .unwrap()
        .split(',')
        .any(|v| v == "crt-static");
    let run = |mut cmd: Command, obj: PathBuf| {
        assert!(
            cmd.status()
                .unwrap_or_else(|e| panic!("Cannot start {cmd:?}: {e}"))
                .success(),
            "{cmd:?}"
        );
        println!("cargo:rustc-link-arg={}", obj.display());
    };
    for name in ["App", "Render", "Output", "Smoke"] {
        let file = format!("win/{name}.cpp");
        let obj = out.join(format!("{name}.obj"));
        let mut c = Command::new(if msvc {
            "cl.exe"
        } else {
            "x86_64-w64-mingw32-g++"
        });
        if msvc {
            c.args([
                "/nologo",
                "/std:c++17",
                "/utf-8",
                "/EHsc",
                "/W4",
                "/O2",
                "/c",
                if static_crt { "/MT" } else { "/MD" },
            ])
            .arg(format!("/Fo{}", obj.display()))
            .arg(file);
        } else {
            c.args(["-std=c++17", "-Wall", "-Wextra", "-Werror", "-O2", "-c"])
                .arg(file)
                .arg("-o")
                .arg(&obj);
        }
        run(c, obj);
    }
    let res = out.join(if msvc { "Satto.res" } else { "Satto.o" });
    let mut rc = Command::new(if msvc {
        "rc.exe"
    } else {
        "x86_64-w64-mingw32-windres"
    });
    rc.current_dir("win");
    if msvc {
        rc.args(["/nologo", "/fo"]).arg(&res).arg("Satto.rc");
    } else {
        rc.args(["-i", "Satto.rc", "-O", "coff", "-o"]).arg(&res);
    }
    run(rc, res);
    if !msvc {
        // rustc passes -nodefaultlibs, and these objects come after its runtime.
        for arg in [
            "-Wl,--start-group",
            "-l:libstdc++.a",
            "-l:libwinpthread.a",
            "-lgcc_eh",
            "-lgcc",
            "-lmingw32",
            "-lmingwex",
            "-lmsvcrt",
            "-lkernel32",
        ] {
            println!("cargo:rustc-link-arg={arg}");
        }
    }
    for lib in [
        "user32", "gdi32", "gdiplus", "comdlg32", "ole32", "shell32", "uuid", "advapi32",
        "shlwapi", "dwmapi", "imm32",
    ] {
        println!(
            "cargo:rustc-link-arg={}",
            if msvc {
                format!("{lib}.lib")
            } else {
                format!("-l{lib}")
            }
        );
    }
    if !msvc {
        println!("cargo:rustc-link-arg=-Wl,--end-group");
    }
}
