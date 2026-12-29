#pragma once
#include <cstddef>
#include <string>

namespace muse_voice {

// a34: tee logging to a file. Until a33 the only log was the
// console, so on-device reports meant copy-pasting a console
// window (with Japanese mojibake from the console code page).
// a47: the Windows build is a GUI-subsystem app with no
// console window; logPrintf() goes to the log file only
// there (stdout only for explicit CLI modes that attach to
// the parent terminal). Every line goes to
// muse-voice.log next to the executable (UTF-8 with BOM, so
// it opens correctly in Windows editors and can be attached
// or pasted as-is). a35 moved the config into the per-user
// data folder but deliberately kept the log here: it exists
// to be found and pasted into a report, and the folder the
// user extracted is easier to reach than hidden AppData.
// If the exe folder is not writable, the file falls back to
// the per-user app-data folder (appDataBaseDir()).
//
// Rotation: each startup moves the previous run's file to
// muse-voice.prev.log (two generations kept, prev2 behind
// it, so an early-death auto-launch log survives the manual
// launch that follows) and starts
// fresh; a single run is also capped (kLogMaxBytes) with
// the same rotation, so the log never grows without bound.

constexpr std::size_t kLogMaxBytes = 5 * 1024 * 1024;

// Previous-generation path for a log file path
// (".../muse-voice.log" -> ".../muse-voice.prev.log").
// Pure, unit-tested.
std::string rotatedLogPath(const std::string& path);

// Start file logging in exeDir ("" = current directory).
// Returns true when a log file is open. Safe to call once;
// later calls re-open (rotating the previous file).
bool initLogFile(const std::string& exeDir);
// Start file logging at an explicit path (tests).
bool initLogFileAt(const std::string& path);
// Full path of the open log file, "" when file logging is off.
std::string logFilePath();
void closeLogFile();
// Append one line to the existing muse-voice.log in exeDir
// (same fallback as initLogFile) WITHOUT rotating or
// truncating it. For a launch that must not touch the
// running copy's log ownership -- a duplicate refused by
// the single-instance lock -- so the refusal still leaves a
// trace in the file a bug report would attach. The line is
// written as given (include the trailing newline). Returns
// true when the line was written.
bool appendLogLine(const std::string& exeDir,
                   const std::string& line);

// printf-style log line: log file (+ stdout when enabled),
// thread-safe, flushed immediately (a crash keeps the tail).
void logPrintf(const char* fmt, ...);
// a47: stdout echo on/off. Default on (Linux / tests / CLI
// modes); the Windows GUI launch turns it off so no console
// is involved at all.
void setLogToStdout(bool enabled);
bool logToStdout();

}  // namespace muse_voice
