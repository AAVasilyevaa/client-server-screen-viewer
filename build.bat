@echo off
setlocal
cd /d "%~dp0"
set "options=-std=c++17 -O2 -Wall -Wextra -static"
set "libraries=-lgdiplus -lgdi32 -lws2_32 -lshlwapi"

g++ %options% client.cpp -o client.exe %libraries% -lole32
if errorlevel 1 exit /b 1

g++ %options% server.cpp -o server.exe %libraries%
if errorlevel 1 exit /b 1

echo Built client.exe and server.exe
 
