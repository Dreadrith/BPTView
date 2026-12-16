# Project

## Overview
BPTView is a portable Windows 10 photo viewer with basic editing.

## Repository Shape
- `src/` Win32 application and resources
- `docs/` product decisions and issue tracking
- `build.bat` release build
- `.github/workflows/release.yml` GitHub Release via Actions version input or a new `vMAJOR.MINOR.PATCH` tag

## Dev notes
Native C++17, Direct2D, DirectWrite and Windows Imaging Component (WIC). Build intermediates and compiler temp files stay in `obj/`.

## State
- This project is in indie local only development, so do not implement migrations and fallback code for it when making changes. <!-- ALWAYS KEEP THIS POINT -->

## Local development
Visual Studio C++ x64 tools and Windows 10 SDK. `./build.bat [MAJOR.MINOR.PATCH]` produces `bin/BPTView.exe`. Default local version 1.0.0.

<!-- Additional headers may be added for project-wide info that doesn't belong in other docs or headers. -->
