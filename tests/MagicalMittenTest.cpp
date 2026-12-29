#include "../ezorsia/MagicalMitten.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

void ClientLog::Append(Component, const char*, ...) {}

static void Require(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

int wmain(int argc, wchar_t** argv) {
    Require(argc == 2, "client image path");
    // Map a private image without starting the client or running its entry point.
    HANDLE file = CreateFileW(argv[1], GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Require(file != INVALID_HANDLE_VALUE, "open client image");
    HANDLE image = CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE, 0, 0, nullptr);
    Require(image != nullptr, "create image mapping");
    auto* base = static_cast<BYTE*>(MapViewOfFile(image, FILE_MAP_READ, 0, 0, 0));
    Require(base != nullptr, "map client image");
    CloseHandle(image);
    CloseHandle(file);

    using Accepts = int(__cdecl*)(int, int);
    const auto accepts = reinterpret_cast<Accepts>(base + 0x4C7F3C);
    constexpr int mitten = 1472063, arrow = 2060000, bolt = 2061000, star = 2070006, bullet = 2330000;
    Require(accepts(mitten, arrow) && !accepts(mitten, star), "original mitten selects arrows");

    auto* check = base + 0x4C7F3C;
    std::vector<BYTE> expected(check, check + 0x7A);
    expected[0x4C7F55 - 0x4C7F3C] = 0;
    Require(MagicalMitten::Install(reinterpret_cast<HMODULE>(base)), "install mitten fix");
    Require(!std::memcmp(check, expected.data(), expected.size()), "only mitten branch offset changed");

    const struct { int weapon, ammo; } cases[] = {
        {mitten, star}, {1472000, star}, {1452000, arrow},
        {1462000, bolt}, {1492000, bullet}, {1442000, 0}
    };
    for (const auto& entry : cases) {
        for (int ammo : {arrow, bolt, star, bullet}) {
            Require(accepts(entry.weapon, ammo) == (entry.ammo == ammo), "native projectile selection");
        }
    }
    Require(accepts(mitten, 2070018), "Balanced Fury");
    UnmapViewOfFile(base);
    std::puts("PASS: reproduced original mitten bug, checked changed byte and 25 projectile combinations");
}
