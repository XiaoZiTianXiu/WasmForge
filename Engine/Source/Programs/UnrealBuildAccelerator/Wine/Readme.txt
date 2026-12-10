This folder contains code to create a custom .dll.so file that can be loaded in wine to be able to access native Linux api directly

To build the Wine dll.so file, just run Build.sh from wsl or linux machine

Note, you might need to run these first

sudo apt update
sudo apt install --yes mingw-w64
sudo apt install wine64-tools

UbaWineServerAffinity.so (BuildWineServerAffinity.sh) is a separate, plain Linux shared
library meant to be LD_PRELOADed into wineserver on hosts with more than 64 logical CPUs.
Without it Wine pins every thread, and every process spawned through Wine, to CPUs 0-63.
Start the server with it before the first wine invocation:

    LD_PRELOAD=.../Binaries/Win64/UnrealBuildAccelerator/x64/UbaWineServerAffinity.so wineserver -p
