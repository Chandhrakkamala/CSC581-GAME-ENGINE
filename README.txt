Milestone 4 shared engine: full files, same paths as the repo root.
Extract over your repo (milestone-4/chandhra branch, which already has Raghav's commit).
Modified files are replaced whole: CMakeLists.txt, tests/CMakeLists.txt, EventManager.hpp/.cpp,
ClientSession.cpp, GameServer.hpp/.cpp, NetworkSession.hpp, Protocol.hpp, Scene.hpp.
Then: cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build --output-on-failure
