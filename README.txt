Milestone 4 shared engine: full files, same paths as the repo root.
Extract over your repo (milestone-4/chandhra branch, which already has Raghav's commit).
Modified files are replaced whole: CMakeLists.txt, tests/CMakeLists.txt, EventManager.hpp/.cpp,
ClientSession.cpp, GameServer.hpp/.cpp, NetworkSession.hpp, Protocol.hpp, Scene.hpp.
Then: cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build --output-on-failure

Relic Run Milestone 4: see docs/milestone4/RELIC_RUN_INTEGRATION.md.
F5 record, F6 end recording, F7 playback, F8 pause/resume, F9 return live.
Touch the blue switch near the pit to open the shared bridge. M4 multiplayer
uses client-server mode; --p2p is rejected because peer sessions lack events.
