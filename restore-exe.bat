@echo off
rem Restore ProjectorLaser.exe from base64 parts
copy /b "%~dp0exe\ProjectorLaser.exe.b64.part01"+"%~dp0exe\ProjectorLaser.exe.b64.part02"+"%~dp0exe\ProjectorLaser.exe.b64.part03"+"%~dp0exe\ProjectorLaser.exe.b64.part04"+"%~dp0exe\ProjectorLaser.exe.b64.part05"+"%~dp0exe\ProjectorLaser.exe.b64.part06"+"%~dp0exe\ProjectorLaser.exe.b64.part07"+"%~dp0exe\ProjectorLaser.exe.b64.part08"+"%~dp0exe\ProjectorLaser.exe.b64.part09"+"%~dp0exe\ProjectorLaser.exe.b64.part10"+"%~dp0exe\ProjectorLaser.exe.b64.part11"+"%~dp0exe\ProjectorLaser.exe.b64.part12"+"%~dp0exe\ProjectorLaser.exe.b64.part13"+"%~dp0exe\ProjectorLaser.exe.b64.part14"+"%~dp0exe\ProjectorLaser.exe.b64.part15"+"%~dp0exe\ProjectorLaser.exe.b64.part16" "%TEMP%\ProjectorLaser.exe.b64" >nul
certutil -decode "%TEMP%\ProjectorLaser.exe.b64" "%~dp0ProjectorLaser.exe" >nul
echo Restored ProjectorLaser.exe
echo Expected SHA-256: ba49d083343c498f53b7167922cc1827466e0eb330acfa3032ee3756c6cb2fcb
certutil -hashfile "%~dp0ProjectorLaser.exe" SHA256
pause
