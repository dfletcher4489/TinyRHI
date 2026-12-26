@echo off
@SETLOCAL EnableDelayedExpansion
CD ./assets/
set "assetfiles="
for %%f in (*.glb) do set "assetfiles=!assetfiles! %%f"
for %%f in (*.obj) do set "assetfiles=!assetfiles! %%f"
"%~f1" %assetfiles%
