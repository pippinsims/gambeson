@echo off
rem Builds gLevelMaker.exe (Gambeson Level Maker) into the parent folder (next to pixel_game and levels).
rem Needs PyInstaller once:  python -m pip install pyinstaller
cd /d "%~dp0.."
rem The icon: the toolbar's 9, drawn by Windows in the toolbar's font
python levelmaker\levelmaker.py --make-icon levelmaker\icon.ico
python -m PyInstaller --onefile --windowed --name gLevelMaker --icon "%~dp0icon.ico" --distpath . --workpath levelmaker\build --specpath levelmaker levelmaker\levelmaker.py
pause
