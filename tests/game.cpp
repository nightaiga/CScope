// Win32 integration fixture. Load the packaged ASI in a stand-in for the game.
// Only this test process has the synthetic pad, camera and weapon below.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>

namespace {
BYTE world[0x800000];
constexpr DWORD ped = 0x900000, cam = 0xB6F19C, gun = ped + 0x648;
constexpr DWORD pad = 0xB73458, pads = 0x53BEE6, camera = 0x527A73;
template<class T> T& ref(DWORD address) {
    return *reinterpret_cast<T*>(address);
}

void setCall(DWORD site, DWORD destination) {
    ref<BYTE>(site) = 0xE8;
    const DWORD offset = destination - site - 5;
    std::memcpy(reinterpret_cast<void*>(site + 1), &offset, 4);
}

DWORD callee(DWORD site) {
    DWORD offset;
    std::memcpy(&offset, reinterpret_cast<void*>(site + 1), 4);
    return site + 5 + offset;
}

void prepare() {
    assert(reinterpret_cast<DWORD>(GetModuleHandleW(nullptr)) == 0x400000);
    const auto start = reinterpret_cast<DWORD>(world);
    assert(start < 0x510000 && start + sizeof(world) > 0xBA67A4);
    DWORD old;
    assert(VirtualProtect(reinterpret_cast<void*>(0x510000), 0x32000, PAGE_EXECUTE_READWRITE, &old));
    setCall(pads, 0x541DD0);
    setCall(camera, 0x5105C0);
    ref<BYTE>(0x541DD0) = 0xC3; // CPad::UpdatePads returns after our supplied input.
    std::memcpy(reinterpret_cast<void*>(0x5105C0), "\xC2\x10\x00", 3); // ret 16
    std::memcpy(reinterpret_cast<void*>(0x5106FB), "\x66\x8B\x46\x0C", 4);
    std::memcpy(reinterpret_cast<void*>(0x540670), "\x66\x83\xB9\x0E", 4);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}

void reset() {
    std::memset(world + (ped - reinterpret_cast<DWORD>(world)), 0, 0x2B0000);
    ref<DWORD>(0xB7CD98) = ped;
    ref<float>(ped + 0x540) = 100;
    ref<BYTE>(ped + 0x718) = 6;
    ref<DWORD>(gun) = 34;
    ref<DWORD>(gun + 8) = 1;
    ref<DWORD>(gun + 12) = 4;
    ref<DWORD>(cam + 0x21C) = ped;
    ref<WORD>(cam + 12) = 7;
    ref<float>(cam + 0xB4) = 70;
}

struct Plugin {
    HMODULE handle;
    explicit Plugin(const char* config) {
        reset();
        if (config) {
            FILE* ini = std::fopen("build/CScope.ini", "wb");
            assert(ini);
            std::fprintf(ini, "[CScope]\r\n%s\r\n", config);
            std::fclose(ini);
        }
        handle = LoadLibraryW(L"build\\CScope.asi");
        assert(handle);
    }
    ~Plugin() {
        assert(FreeLibrary(handle));
        assert(callee(pads) == 0x541DD0 && callee(camera) == 0x5105C0);
    }
};

std::string readIni(const char* path) {
    FILE* file = std::fopen(path, "rb");
    assert(file);
    std::string contents;
    for (int c; (c = std::fgetc(file)) != EOF; ) contents.push_back(char(c));
    assert(!std::ferror(file));
    std::fclose(file);
    return contents;
}

int frames = 0;
void clearMouseHistory() {
    // CPad::ClearMouseHistory runs during camera changes, even with RMB held.
    ref<BYTE>(0xB73419) = 0;
    ref<BYTE>(0xB7342D) = 0;
}

void frame(bool down, bool aim, bool alternate = false) {
    ++frames;
    const DWORD button = pad + (ref<WORD>(pad + 0x10A) == 3 ? 8 : 12);
    ref<short>(button + 0x30) = ref<short>(button);
    ref<short>(button) = down || alternate ? 255 : 0;
    ref<BYTE>(0xB7342D) = ref<BYTE>(0xB73419);
    ref<BYTE>(0xB73419) = down;
    reinterpret_cast<void(__cdecl*)()>(callee(pads))();
    if (ref<short>(button) != (aim ? 255 : 0)) {
        std::fprintf(stderr, "Frame %d: aim=%d, expected %d\n", frames, ref<short>(button), aim);
        std::abort();
    }
}

void view(float expected) {
    using Fn = void(__thiscall*)(DWORD, DWORD, DWORD, DWORD, DWORD);
    reinterpret_cast<Fn>(callee(camera))(cam, 1, 2, 3, 4);
    assert(ref<float>(cam + 0xB4) == expected);
}

void shoot() {
    ref<DWORD>(gun + 4) = 2;
    ref<DWORD>(gun + 8) = 0;
    --ref<DWORD>(gun + 12);
}

void reload() {
    ref<DWORD>(gun + 4) = 0;
    ref<DWORD>(gun + 8) = 1;
}
} // namespace

int main() {
    prepare();
    constexpr auto iniPath = "build/CScope.ini";
    const auto defaults = readIni("CScope.ini");
    assert(!defaults.empty());
    // Only the fixture copy is removed. The working directory is the project
    // root, so a misplaced write would also be caught by this comparison.
    assert(readIni(iniPath) == defaults);
    assert(std::remove(iniPath) == 0);
    {
        Plugin plugin(nullptr);
        assert(readIni(iniPath) == defaults);
        assert(callee(pads) != 0x541DD0 && callee(camera) == 0x5105C0);
        frame(false, true, true); frame(false, false);
        frame(true, true); frame(true, true); frame(false, true);
        shoot(); frame(false, true); reload(); frame(false, true);
        frame(true, false); frame(true, false); frame(false, false);
    }
    {
        Plugin plugin("Enabled=0\n; Keep this comment\nCustomKey=123");
        assert(callee(pads) == 0x541DD0);
    }
    {
        Plugin plugin(nullptr);
        assert(callee(pads) == 0x541DD0);
        assert(readIni(iniPath) == "[CScope]\r\nEnabled=0\n; Keep this comment\nCustomKey=123\r\n");
    }
    assert(std::remove(iniPath) == 0);
    assert(CreateDirectoryW(L"build\\CScope.ini", nullptr));
    {
        Plugin plugin(nullptr); // Config path unavailable, use built-in defaults.
        assert(callee(pads) != 0x541DD0 && callee(camera) == 0x5105C0);
    }
    assert(RemoveDirectoryW(L"build\\CScope.ini"));
    {
        Plugin plugin(nullptr);
        assert(readIni(iniPath) == defaults);
        assert(readIni("CScope.ini") == defaults);
    }
    std::puts("INI creation, preservation, fallback and recreation passed.");
    for (const char* ini : {
            "DoubleZoom=1",
            "ToggleAim=1\nDoubleZoom=1\nFirstFOV=70\nSecondFOV=15\nExitAfterShot=1\nAutoRescope=1"}) {
        Plugin plugin(ini);
        for (int cycle = 0; cycle < 3; ++cycle) {
            frame(true, true); view(70);
            frame(false, true);
            frame(true, true); view(15);
            frame(false, true);
            frame(true, false);  // Third click, no shot
            clearMouseHistory();
            frame(true, false);  // Same physical press during transition
            frame(true, false);
            frame(false, false);
        }
    }
    {
        Plugin plugin("ExitAfterShot=1\nAutoRescope=1");
        frame(true, true); frame(false, true);
        frame(true, false); clearMouseHistory(); frame(true, false);
        frame(false, false); frame(true, true); frame(false, true);
        shoot(); frame(false, false);
        frame(true, false); clearMouseHistory(); reload();
        frame(true, false); frame(false, false);
    }
    {
        Plugin plugin("ToggleAim=1\nDoubleZoom=1\nFirstFOV=70\nSecondFOV=15\nExitAfterShot=1\nAutoRescope=1");
        // Two full click cycles with a shot from each zoom level in the second.
        // Compare pad output with a second two-click toggle writing after us.
        const int expected[] = {70, 15, 0, 70, 15, 0};
        const int withOtherToggle[] = {70, 15, 15, 70, 15, 0};
        bool otherHeld = false;
        for (int i = 0; i < 6; ++i) {
            otherHeld = !otherHeld;
            frame(true, expected[i] != 0);
            if (expected[i]) view(float(expected[i]));
            frame(false, expected[i] != 0);
            const bool aiming = ref<short>(pad + 12) != 0;
            const int fov = int(ref<float>(cam + 0xB4));
            assert((aiming ? fov : 0) == expected[i]);
            assert(((aiming || otherHeld) ? fov : 0) == withOtherToggle[i]);
            if (i == 3 || i == 4) {
                shoot(); frame(false, false);
                assert((ref<short>(pad + 12) != 0 || otherHeld) == (i == 4));
                reload(); frame(false, true); view(float(expected[i]));
            }
        }
    }
    {
        Plugin plugin("DoubleZoom=1\nExitAfterShot=1\nAutoRescope=1");
        frame(true, true); view(70); clearMouseHistory();
        frame(true, true); view(70); frame(false, true);
        frame(true, true); view(15); clearMouseHistory();
        frame(true, true); view(15); frame(false, true);
        shoot(); frame(false, false); reload(); frame(false, true); view(15);
        frame(true, false); clearMouseHistory();
        frame(true, false); frame(false, false);
        frame(true, true); view(70); frame(false, true);
    }
    {
        Plugin plugin("DoubleZoom=1\nFirstFOV=48\nSecondFOV=19\nAutoRescope=1\nExitAfterShot=1");
        ref<WORD>(pad + 0x10A) = 3;
        frame(true, true);
        ref<WORD>(cam + 12) = 46; view(70); // Photo camera cannot consume a zoom.
        ref<WORD>(cam + 12) = 7; view(48);
        frame(false, true); frame(true, true); view(19);
        assert(ref<float>(0xB6FFE8) == 19);
        frame(false, true); ref<float>(cam + 0xB4) = 23; view(23); // Mouse wheel
        shoot(); frame(false, false);
        ref<float>(cam + 0xB4) = 70;
        ref<DWORD>(gun + 4) = 0; frame(false, false); // No round yet
        reload(); frame(false, true); view(23);
        frame(true, false); frame(false, false);
        frame(true, true); view(48); frame(false, true);
        shoot(); frame(false, false); frame(true, false); reload(); frame(false, false);
        frame(true, true); frame(false, true); shoot(); frame(false, false);
        ref<BYTE>(ped + 0x718) = 5; frame(false, false);
        ref<BYTE>(ped + 0x718) = 6; reload(); frame(false, false);
        frame(true, true); frame(false, true); shoot(); frame(false, false);
        reload(); frame(false, false); // No reserve left
    }
    {
        Plugin plugin("ExitAfterShot=1");
        frame(true, true); frame(false, true); frame(false, true);
        shoot(); frame(false, false); reload(); frame(false, false);
        frame(true, true); shoot(); frame(true, false); reload(); frame(true, false);
        frame(false, false); frame(true, true);
    }
    {
        Plugin plugin("ToggleAim=0\nExitAfterShot=1\nDoubleZoom=1");
        frame(true, true); frame(false, false); frame(true, true);
        shoot(); frame(true, false); reload(); frame(true, false);
        frame(false, false); frame(true, true);
    }
    {
        Plugin plugin("ToggleAim=0\nAutoRescope=1");
        frame(true, true); shoot(); frame(true, false); reload(); frame(true, true);
        shoot(); frame(true, false); frame(false, false); reload(); frame(false, false);
    }
    {
        Plugin plugin("DoubleZoom=1\nFirstFOV=999\nSecondFOV=85");
        frame(true, true); view(70); frame(false, true); frame(true, true); view(15);
        frame(false, true); frame(true, false);
        frame(false, false); frame(true, true); frame(false, true);
        ref<DWORD>(gun) = 33; frame(false, false); frame(true, true); frame(false, false);
        ref<DWORD>(gun) = 34; frame(false, false);
        for (DWORD flag : {0xBA67A4ul, 0xB7CB49ul, pad + 0x10Eu, ped + 0x46Du}) {
            frame(true, true); frame(false, true);
            ref<BYTE>(flag) = 1; frame(false, false);
            ref<BYTE>(flag) = 0; frame(false, false);
        }
        frame(true, true); frame(false, true);
        ref<float>(ped + 0x540) = 0; frame(false, false);
        ref<DWORD>(0xB7CD98) = 0; frame(false, false);
    }
    {
        Plugin plugin("AutoRescope=1");
        frame(true, true); frame(false, true); view(70);
        shoot(); frame(false, false);
        ref<DWORD>(gun + 8) = 1; frame(false, false); // Still reloading
        reload(); frame(false, true);
        frame(true, false); frame(false, false);
        shoot(); frame(true, false); frame(false, false);
        reload(); frame(false, true); // Asked to scope while already reloading
    }
    {
        Plugin plugin("DoubleZoom=1\nFirstFOV=40\nSecondFOV=22");
        frame(true, true); view(40); frame(false, true);
        ref<float>(cam + 0xB4) = 17; view(17);
        frame(true, true); view(17); // Second click must not zoom out
        frame(false, true); frame(true, false);
    }
    {
        Plugin plugin("Enabled=0\nDoubleZoom=1");
        assert(callee(pads) == 0x541DD0 && callee(camera) == 0x5105C0);
    }
    {
        ref<BYTE>(0x540670) = 0; // Unsupported build
        Plugin plugin("AutoRescope=1");
        assert(callee(pads) == 0x541DD0 && callee(camera) == 0x5105C0);
    }
    std::printf("CScope ASI tests passed (%d input frames).\n", frames);
}
