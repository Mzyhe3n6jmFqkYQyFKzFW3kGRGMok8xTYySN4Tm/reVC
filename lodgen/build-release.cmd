@echo off
rem Builds the Rust crate that merges the far field's tiles.
rem
rem Called by the MSBuild and the CMake builds of this tree: the static library it
rem produces is linked into the game, so this step is not optional and there is no
rem C++ fallback for a build without it. Run by hand it does the same thing as
rem `cargo build --release --manifest-path lodgen/Cargo.toml` from the root.
setlocal

pushd "%~dp0" >nul
if errorlevel 1 (
  echo lodgen: cannot enter the crate's directory
  exit /b 1
)

rem A gnu-hosted toolchain produces a library MSVC cannot link. Say that in one
rem line here rather than let the linker fail without naming the cause.
set "LODGEN_HOST="
for /f "tokens=2" %%h in ('rustc -vV 2^>nul ^| findstr /b /c:"host: "') do set "LODGEN_HOST=%%h"
if not "%LODGEN_HOST%"=="" (
  echo %LODGEN_HOST% | findstr /c:"windows-msvc" >nul
  if errorlevel 1 (
    echo lodgen: the Rust toolchain on PATH targets %LODGEN_HOST%, not windows-msvc; the crate has to be built for MSVC to link into the game [rustup default stable-msvc]
    popd >nul
    exit /b 1
  )
)

cargo build --release --manifest-path Cargo.toml
if errorlevel 1 (
  echo lodgen: the Rust crate did not build - the far field's tile merge is part of the game and cannot be skipped; a cargo with the MSVC target is required [rustup default stable-msvc]
  popd >nul
  exit /b 1
)

popd >nul
exit /b 0
