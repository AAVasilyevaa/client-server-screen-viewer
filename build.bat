@echo off
setlocal
cd /d "%~dp0"
for %%P in (client server) do (
    g++ -std=c++17 -O2 -Wall -Wextra -static %%P.cpp -o %%P.exe -lgdiplus -lgdi32 -luser32 -lole32 -lws2_32 -luuid
    if errorlevel 1 exit /b 1
)
echo Built client.exe and server.exe
