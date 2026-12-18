@echo off
rem Double-click this file. It starts the planner and opens the browser.
cd /d "%~dp0"
where py >nul 2>nul && (py gui\gui_server.py) || (python gui\gui_server.py)
pause
