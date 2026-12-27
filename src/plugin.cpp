#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstring>
#include <cwchar>
#include "scope.hpp"

namespace {
using namespace cscope;
using Address = std::uintptr_t;
static_assert(sizeof(Address) == 4, "Build for Win32 / x86");

template<class T>
T& at(Address address) {
    return *reinterpret_cast<T*>(address);
}

Settings settings;
Scope scope;
Address owner = 0;
bool previousRmb = false;

void createDefaultIni(HMODULE module, const wchar_t* path) {
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return;

    const auto resource = FindResourceW(module, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(10)); // RT_RCDATA
    if (!resource) return;
    const DWORD size = SizeofResource(module, resource);
    const auto loaded = LoadResource(module, resource);
    const void* data = loaded ? LockResource(loaded) : nullptr;
    if (!data || !size) return;

    // CREATE_NEW protects existing settings even if another instance starts at once.
    const HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    const bool complete = WriteFile(file, data, size, &written, nullptr) && written == size;
    CloseHandle(file);
    if (!complete) DeleteFileW(path); // Allow a retry on the next launch.
}

bool loadSettings(HMODULE module) {
    wchar_t file[MAX_PATH];
    const DWORD size = GetModuleFileNameW(module, file, MAX_PATH);
    if (!size || size >= MAX_PATH) return false;
    auto ext = std::wcsrchr(file, L'.');
    if (!ext || std::wcslen(ext) != 4) return false;
    std::memcpy(ext, L".ini", sizeof(L".ini"));
    createDefaultIni(module, file);
    auto read = [&](const wchar_t* name, int fallback) {
        return int(GetPrivateProfileIntW(L"CScope", name, fallback, file));
    };
    if (!read(L"Enabled", 1)) return false;
    settings.toggle = read(L"ToggleAim", 1) != 0;
    settings.doubleZoom = settings.toggle && read(L"DoubleZoom", 0);
    settings.exitAfterShot = read(L"ExitAfterShot", 0) != 0;
    settings.autoRescope = read(L"AutoRescope", 0) != 0;
    const int first = read(L"FirstFOV", 70);
    const int second = read(L"SecondFOV", 15);
    if (first >= 16 && first <= 70) settings.firstFov = first;
    if (second >= 15 && second < settings.firstFov) settings.secondFov = second;
    return settings.toggle || settings.exitAfterShot || settings.autoRescope;
}

// GTA SA 1.0 US. These are CALL instructions inside CGame::Process and CCam::Process.
constexpr Address padCall = 0x53BEE6, updatePads = 0x541DD0;
constexpr Address cameraCall = 0x527A73, processFirstPerson = 0x5105C0;
constexpr Address pad = 0xB73458;
constexpr Address camera = 0xB6F028;
constexpr Address sniperWeapon = 0x5A0 + 6 * 0x1C;

Address activeSniper() {
    if (at<BYTE>(0xBA67A4) || at<BYTE>(0xB7CB48) || at<BYTE>(0xB7CB49) ||
        at<BYTE>(camera + 0x3D) || at<WORD>(pad + 0x10E) ||
        at<WORD>(pad + 0x10A) > 3 || at<BYTE>(0xB7CD74) != 0) return 0;

    const Address ped = at<Address>(0xB7CD98); // CWorld::Players[0].m_pPed
    if (!ped || at<float>(ped + 0x540) <= 0 || (at<BYTE>(ped + 0x46D) & 1) ||
        at<BYTE>(ped + 0x718) != 6 || at<DWORD>(ped + sniperWeapon) != 34) return 0;
    return ped;
}

void __cdecl onUpdatePads() {
    reinterpret_cast<void(__cdecl*)()>(updatePads)();
    // The follow camera calls CPad::ClearMouseHistory on entry. GTA's old
    // mouse state can therefore report a second press before a physical release.
    // Sample every pad update, including frames outside the sniper context.
    const bool rmb = at<BYTE>(0xB73419) != 0;
    const bool clicked = rmb && !previousRmb;
    previousRmb = rmb;

    const Address ped = activeSniper();
    if (owner != ped) {
        owner = ped;
        scope = {};
    }
    if (!ped) return;

    // CPad::GetTarget uses LeftShoulder1 in mode 3, RightShoulder1 otherwise.
    // Leave OldState and the mouse history alone so GTA sees normal press edges.
    auto& target = at<short>(pad + (at<WORD>(pad + 0x10A) == 3 ? 8 : 12));
    const Address weapon = ped + sniperWeapon;
    const Ammo ammo{at<DWORD>(weapon + 8), at<DWORD>(weapon + 12),
                    at<DWORD>(weapon + 4) == 2};
    switch (scope.update(settings, rmb, clicked, target != 0, ammo)) {
        case Aim::press: target = 255; break;
        case Aim::release: target = 0; break;
        case Aim::native: break;
    }
}

// Adapt thiscall to fastcall. The four stack arguments are passed through unchanged.
using CameraFn = void(__thiscall*)(Address, DWORD, DWORD, DWORD, DWORD);
void __fastcall onFirstPerson(Address cam, DWORD, DWORD a, DWORD b, DWORD c, DWORD d) {
    const bool sniper = owner && at<WORD>(cam + 0xC) == 7 &&
                        at<Address>(cam + 0x21C) == owner;
    if (sniper) {
        if (const float fov = scope.takeFov()) {
            at<float>(cam + 0xB4) = fov;
            at<float>(cam + 0xB8) = 0;
            at<float>(0xB6FFE8) = fov; // GTA's mouse-wheel zoom destination
        }
    }
    reinterpret_cast<CameraFn>(processFirstPerson)(cam, a, b, c, d);
    if (sniper) scope.rememberFov(at<float>(cam + 0xB4));
}

bool calls(Address site, Address expected) {
    Address displacement;
    std::memcpy(&displacement, reinterpret_cast<void*>(site + 1), 4);
    return at<BYTE>(site) == 0xE8 && site + 5 + displacement == expected;
}

bool redirect(Address site, Address from, Address to) {
    if (!calls(site, from)) return false;
    auto bytes = reinterpret_cast<void*>(site + 1);
    DWORD protection;
    if (!VirtualProtect(bytes, 4, PAGE_EXECUTE_READWRITE, &protection)) return false;
    const Address displacement = to - (site + 5);
    std::memcpy(bytes, &displacement, 4);
    FlushInstructionCache(GetCurrentProcess(), bytes, 4);
    DWORD ignored;
    VirtualProtect(bytes, 4, protection, &ignored);
    return true;
}

bool installed = false;
const Address padHandler = reinterpret_cast<Address>(&onUpdatePads);
const Address cameraHandler = reinterpret_cast<Address>(&onFirstPerson);

void install() {
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    if (base != 0x400000) return;
    const auto& nt = at<IMAGE_NT_HEADERS>(base + at<IMAGE_DOS_HEADER>(base).e_lfanew);
    const bool needCamera = settings.doubleZoom || settings.autoRescope;
    if (nt.OptionalHeader.SizeOfImage < 0x7B0000 ||
        !calls(padCall, updatePads) || at<DWORD>(0x540670) != 0x0EB98366 ||
        (needCamera && !calls(cameraCall, processFirstPerson)) ||
        std::memcmp(reinterpret_cast<void*>(0x5106FB), "\x66\x8B\x46\x0C", 4) != 0) {
        OutputDebugStringW(L"CScope: unsupported GTA SA build or conflicting hook.");
        return;
    }
    if (!redirect(padCall, updatePads, padHandler)) return;
    if (needCamera && !redirect(cameraCall, processFirstPerson, cameraHandler)) {
        redirect(padCall, padHandler, updatePads);
        return;
    }
    installed = true;
}
} // namespace

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH && loadSettings(module)) {
        install();
    } else if (reason == DLL_PROCESS_DETACH && !reserved && installed) {
        redirect(padCall, padHandler, updatePads);
        if (settings.doubleZoom || settings.autoRescope)
            redirect(cameraCall, cameraHandler, processFirstPerson);
    }
    return TRUE;
}
