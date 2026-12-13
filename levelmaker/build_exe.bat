@echo off
rem Builds LevelMaker.exe into the parent folder (next to pixel_game and levels).
rem Needs PyInstaller once:  python -m pip install pyinstaller
cd /d "%~dp0.."
python -m PyInstaller --onefile --windowed --name LevelMaker --distpath . --workpath levelmaker\build --specpath levelmaker levelmaker\levelmaker.py
pause
