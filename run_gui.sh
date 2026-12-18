#!/bin/sh
# Run with:  sh run_gui.sh   (starts the planner and opens the browser)
cd "$(dirname "$0")" && python3 gui/gui_server.py
