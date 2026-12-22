# Linux validation

Use cmake -S . -B build -G "Unix Makefiles" followed by cmake --build build -j8 and ./build/plastik_army from the game checkout. Local assets and the sibling simplegl checkout are required. Use xvfb-run -a for unattended graphical checks.
