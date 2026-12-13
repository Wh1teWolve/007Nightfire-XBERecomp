@echo off
rem Builds the game and packs it into 007Nightfire-XBERecomp.zip for a release. Run it in a fresh clone.
cd /d "%~dp0"
set CI=1
rem not the game's code: it is not in the release, the first start builds it
set "BUILD_ARGS=--target launcher"
call build.bat || exit /b 1
python tools\make_release.py
