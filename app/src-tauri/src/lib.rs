//! Thin shell around the C++ engine: reads and writes the settings file and runs the
//! `email-cleaner` program, streaming its output to the window. All mail and secrets work
//! happens in the engine. Runs on macOS, Linux and Windows.

use std::io::{BufRead, BufReader, Read, Write};
#[cfg(unix)]
use std::os::unix::net::UnixStream;
#[cfg(unix)]
use std::os::unix::process::CommandExt;
#[cfg(windows)]
use std::os::windows::process::CommandExt;
use std::path::PathBuf;
use std::process::{Command, Stdio};
use std::time::{Duration, Instant};

use serde::Serialize;
use tauri::{AppHandle, Emitter};
#[cfg(windows)]
use uds_windows::UnixStream;

/// Windows process flags: no console window for the engine, which is a console program.
#[cfg(windows)]
const CREATE_NO_WINDOW: u32 = 0x0800_0000;
#[cfg(windows)]
const CREATE_NEW_PROCESS_GROUP: u32 = 0x0000_0200;
#[cfg(windows)]
const CREATE_BREAKAWAY_FROM_JOB: u32 = 0x0100_0000;

#[derive(Serialize)]
struct EngineResult {
    exit_code: i32,
    standard_output: String,
    standard_error: String,
}

#[derive(Clone, Serialize)]
struct EngineLine {
    stream_identifier: String,
    line: String,
    is_error: bool,
}

/// Email Cleaner's own folder, which the engine uses too: ~/.config/email-cleaner on macOS and
/// Linux, and %APPDATA%\Email Cleaner on Windows.
#[cfg(not(windows))]
fn data_directory() -> Result<PathBuf, String> {
    std::env::var_os("HOME")
        .map(|home| PathBuf::from(home).join(".config").join("email-cleaner"))
        .ok_or_else(|| "HOME is not set".to_string())
}

#[cfg(windows)]
fn data_directory() -> Result<PathBuf, String> {
    std::env::var_os("APPDATA")
        .map(|application_data| PathBuf::from(application_data).join("Email Cleaner"))
        .ok_or_else(|| "APPDATA is not set".to_string())
}

fn settings_file_path() -> Result<PathBuf, String> {
    Ok(data_directory()?.join("settings.json"))
}

/// The engine's file name: email-cleaner, or email-cleaner.exe on Windows.
fn engine_file_name() -> String {
    format!("email-cleaner{}", std::env::consts::EXE_SUFFIX)
}

/// Keeps the engine from opening a console window on Windows.
fn hide_console(command: &mut Command) -> &mut Command {
    #[cfg(windows)]
    command.creation_flags(CREATE_NO_WINDOW);
    command
}

/// Finds the engine: an explicit override, the copy bundled next to this program, or the
/// engine built in the repository during development.
fn engine_path() -> Result<PathBuf, String> {
    if let Some(path) = std::env::var_os("EMAIL_CLEANER_ENGINE") {
        return Ok(PathBuf::from(path));
    }
    if let Ok(current) = std::env::current_exe() {
        if let Some(directory) = current.parent() {
            let bundled = directory.join(engine_file_name());
            if bundled.exists() {
                return Ok(bundled);
            }
        }
    }
    // Visual Studio builds put the program in a folder named for the configuration.
    let build = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../../build");
    for development in [build.join(engine_file_name()), build.join("Release").join(engine_file_name())] {
        if development.exists() {
            return Ok(development);
        }
    }
    Err("Cannot find the email-cleaner engine. Build it with cmake first.".to_string())
}

#[tauri::command]
fn settings_location() -> Result<String, String> {
    Ok(settings_file_path()?.to_string_lossy().into_owned())
}

#[tauri::command]
fn read_settings() -> Result<Option<String>, String> {
    let path = settings_file_path()?;
    if !path.exists() {
        return Ok(None);
    }
    std::fs::read_to_string(&path)
        .map(Some)
        .map_err(|error| format!("Cannot read {}: {error}", path.display()))
}

#[tauri::command]
fn write_settings(text: String) -> Result<(), String> {
    serde_json::from_str::<serde_json::Value>(&text).map_err(|error| format!("Settings are not valid JSON: {error}"))?;
    let path = settings_file_path()?;
    if let Some(directory) = path.parent() {
        std::fs::create_dir_all(directory).map_err(|error| error.to_string())?;
    }
    // Write to a temporary file first so a crash never leaves half a settings file.
    let temporary = path.with_extension("json.saving");
    std::fs::write(&temporary, text).map_err(|error| error.to_string())?;
    std::fs::rename(&temporary, &path).map_err(|error| error.to_string())
}

/// Runs the engine with the given arguments. Secrets are passed on standard input, never as
/// arguments. With a stream identifier, each output line is also sent to the window as it arrives.
#[tauri::command]
async fn run_engine(
    application: AppHandle,
    arguments: Vec<String>,
    input: Option<String>,
    stream_identifier: Option<String>,
) -> Result<EngineResult, String> {
    let engine = engine_path()?;
    tauri::async_runtime::spawn_blocking(move || {
        let mut child = hide_console(&mut Command::new(&engine))
            .args(&arguments)
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .map_err(|error| format!("Cannot start {}: {error}", engine.display()))?;

        {
            let mut standard_input = child.stdin.take().ok_or("No standard input")?;
            if let Some(text) = input {
                standard_input
                    .write_all(text.as_bytes())
                    .and_then(|_| standard_input.write_all(b"\n"))
                    .map_err(|error| error.to_string())?;
            }
        }

        let standard_error = child.stderr.take().ok_or("No standard error")?;
        let error_application = application.clone();
        let error_stream = stream_identifier.clone();
        let error_reader = std::thread::spawn(move || {
            let mut collected = String::new();
            for line in BufReader::new(standard_error).lines().map_while(Result::ok) {
                if let Some(identifier) = &error_stream {
                    let _ = error_application.emit(
                        "engine-line",
                        EngineLine { stream_identifier: identifier.clone(), line: line.clone(), is_error: true },
                    );
                }
                collected.push_str(&line);
                collected.push('\n');
            }
            collected
        });

        let mut standard_output = String::new();
        let output = child.stdout.take().ok_or("No standard output")?;
        for line in BufReader::new(output).lines().map_while(Result::ok) {
            if let Some(identifier) = &stream_identifier {
                let _ = application.emit(
                    "engine-line",
                    EngineLine { stream_identifier: identifier.clone(), line: line.clone(), is_error: false },
                );
            }
            standard_output.push_str(&line);
            standard_output.push('\n');
        }

        let status = child.wait().map_err(|error| error.to_string())?;
        let standard_error = error_reader.join().unwrap_or_default();
        Ok(EngineResult { exit_code: status.code().unwrap_or(-1), standard_output, standard_error })
    })
    .await
    .map_err(|error| error.to_string())?
}

fn service_socket_path() -> Result<PathBuf, String> {
    Ok(data_directory()?.join("service.sock"))
}

fn send_to_service(request: &serde_json::Value) -> std::io::Result<serde_json::Value> {
    let mut stream = UnixStream::connect(service_socket_path().map_err(std::io::Error::other)?)?;
    stream.set_read_timeout(Some(Duration::from_secs(30)))?;
    stream.write_all(format!("{request}\n").as_bytes())?;
    let mut response = String::new();
    stream.read_to_string(&mut response)?;
    serde_json::from_str(response.trim()).map_err(std::io::Error::other)
}

/// Starts the background service in its own process group, so it keeps running after the app quits.
fn start_service() -> Result<(), String> {
    let engine = engine_path()?;
    let log_path = data_directory()?.join("service.log");
    if let Some(directory) = log_path.parent() {
        std::fs::create_dir_all(directory).map_err(|error| error.to_string())?;
    }
    let log = std::fs::OpenOptions::new()
        .create(true)
        .append(true)
        .open(&log_path)
        .map_err(|error| error.to_string())?;
    let error_log = log.try_clone().map_err(|error| error.to_string())?;
    let mut command = Command::new(&engine);
    command.arg("serve").stdin(Stdio::null()).stdout(log).stderr(error_log);
    spawn_detached(&mut command).map_err(|error| format!("Cannot start the background service: {error}"))?;
    Ok(())
}

#[cfg(unix)]
fn spawn_detached(command: &mut Command) -> std::io::Result<()> {
    command.process_group(0).spawn().map(|_| ())
}

/// On Windows a child keeps running when the app closes unless it is in the app's job, so ask to
/// leave any job; if the job does not allow that, start it normally.
#[cfg(windows)]
fn spawn_detached(command: &mut Command) -> std::io::Result<()> {
    let flags = CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP;
    match command.creation_flags(flags | CREATE_BREAKAWAY_FROM_JOB).spawn() {
        Ok(_) => Ok(()),
        Err(_) => command.creation_flags(flags).spawn().map(|_| ()),
    }
}

/// Sends one request to the background service. With start_if_needed, the service is started
/// when it is not running; otherwise a missing service answers {"ok": true, "running": false}.
#[tauri::command]
async fn service_request(request: serde_json::Value, start_if_needed: bool) -> Result<serde_json::Value, String> {
    tauri::async_runtime::spawn_blocking(move || {
        match send_to_service(&request) {
            Ok(response) => return Ok(response),
            Err(_) if !start_if_needed => return Ok(serde_json::json!({ "ok": true, "running": false })),
            Err(_) => start_service()?,
        }
        let deadline = Instant::now() + Duration::from_secs(5);
        loop {
            std::thread::sleep(Duration::from_millis(150));
            match send_to_service(&request) {
                Ok(response) => return Ok(response),
                Err(error) if Instant::now() > deadline => {
                    return Err(format!("The background service did not start: {error}"))
                }
                Err(_) => continue,
            }
        }
    })
    .await
    .map_err(|error| error.to_string())?
}

#[cfg_attr(mobile, tauri::mobile_entry_point)]
pub fn run() {
    tauri::Builder::default()
        .plugin(tauri_plugin_opener::init())
        .invoke_handler(tauri::generate_handler![settings_location, read_settings, write_settings, run_engine, service_request])
        .run(tauri::generate_context!())
        .expect("error while running the Email Cleaner settings app");
}
