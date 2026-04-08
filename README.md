# Snake Console Game

A Windows console snake game written in C++17 with double-buffer rendering.

## Features

- Console rendering with WinAPI double buffering (reduced flicker)
- Core snake gameplay:
  - movement
  - food and growth
  - wall/self collision detection
  - keyboard control and quit
- Score and high score
- Game state management:
  - Start
  - Running
  - Paused
  - GameOver
  - Exit
- Save/Load system with 3 JSON slots
- Slot preview on Start screen (score, length, save time)

## Requirements

- Windows
- GCC (MinGW-w64) with C++17 support, or CMake + a C++ compiler

## Build And Run (GCC)

```powershell
g++ src/main.cpp -std=c++17 -O2 -o snake.exe
.\snake.exe
```

## Build And Run (CMake)

```powershell
cmake -S . -B build
cmake --build build
```

Then run executable from the generated output folder (for example `build/Debug/snake.exe` on multi-config generators).

## Controls

### Start

- `N`: New game
- `1`/`2`/`3`: Load slot 1/2/3
- `Q`: Quit

### Running

- `W/A/S/D` or Arrow Keys: Move
- `P`: Pause
- `Z`/`X`/`C`: Save to slot 1/2/3
- `1`/`2`/`3`: Load slot 1/2/3
- `Q`: Quit

### Paused

- `P`: Resume
- `Z`/`X`/`C`: Save to slot 1/2/3
- `1`/`2`/`3`: Load slot 1/2/3
- `N`: New game
- `Q`: Quit

### GameOver

- `R`: Restart
- `1`/`2`/`3`: Load slot 1/2/3
- `Q`: Quit

## Save Files

Save files are stored in project root:

- `save_slot1.json`
- `save_slot2.json`
- `save_slot3.json`

High score file:

- `highscore.txt`

## License

This project is licensed under the MIT License. See the `LICENSE` file for details.
