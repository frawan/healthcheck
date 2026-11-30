@echo off
REM Starts the Laptop Status Screen - opens in your browser at http://127.0.0.1:8765
cd /d "%~dp0"
if not exist ".venv\Scripts\python.exe" (
  echo First run: setting up Python environment, please wait...
  python -m venv .venv || (echo Python not found. Install Python first. & pause & exit /b 1)
  ".venv\Scripts\python.exe" -m pip install --quiet --upgrade pip
  ".venv\Scripts\python.exe" -m pip install --quiet -r requirements.txt || (echo Could not install requirements. & pause & exit /b 1)
)
if not exist "index.html" (
  echo index.html not found in %CD% - keep app.py and index.html in the same folder.
  pause
  exit /b 1
)
".venv\Scripts\python.exe" app.py
pause
