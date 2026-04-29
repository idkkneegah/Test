#include "driver_wrapper.h"
#include <stdio.h>
#include <intrin.h>

// ============================================================
// SealiumDriver shared-memory usermode communication layer
// Protocol:
//   1) VirtualAlloc a mapped_memory page
//   2) Write our PID + page address to registry
//   3) Driver maps the physical page via MmMapIoSpace
//   4) Both sides read/write the same physical page
//   5) Client sets operation, driver processes, sets op_complete
// ============================================================

DriverInterface::DriverInterface() {}

DriverInterface::~DriverInterface() {
    Cleanup();
}

// ---- Initialization --------------------------------------------------------

bool DriverInterface::Initialize() {
    if (!SetupSharedMemory()) {
        printf("  [!] Failed to allocate shared memory\n");
        return false;
    }
    if (!WriteRegistryParams()) {
        printf("  [!] Failed to write registry parameters\n");
        return false;
    }
    printf("  [*] Waiting for SealiumDriver to connect...\n");
    if (!WaitForDriver(15000)) {
        printf("  [!] Driver did not respond (is it loaded?)\n");
        return false;
    }
    driverConnected = true;
    printf("  [+] SealiumDriver connected!\n");
    return true;
}

bool DriverInterface::SetupSharedMemory() {
    // Allocate page-aligned committed memory.
    // MmGetPhysicalAddress in the driver needs the pages to be resident.
    sharedMemory = reinterpret_cast<mapped_memory*>(
        VirtualAlloc(NULL, sizeof(mapped_memory),
                     MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!sharedMemory) return false;

    // Zero-init and mark idle so the driver idles after mapping.
    memset(sharedMemory, 0, sizeof(mapped_memory));
    sharedMemory->operation = op_complete;

    // Touch the page so it is backed by a physical frame.
    volatile uint8_t* p = reinterpret_cast<volatile uint8_t*>(sharedMemory);
    for (size_t i = 0; i < sizeof(mapped_memory); i += 4096)
        p[i] = p[i];

    return true;
}

bool DriverInterface::WriteRegistryParams() {
    HKEY hKey = NULL;
    DWORD disp = 0;
    LONG res = RegCreateKeyExW(
        HKEY_LOCAL_MACHINE,
        L"SOFTWARE\\SealiumDriver",
        0, NULL, REG_OPTION_NON_VOLATILE,
        KEY_WRITE | KEY_WOW64_64KEY, NULL, &hKey, &disp);
    if (res != ERROR_SUCCESS) {
        printf("  [!] RegCreateKeyExW failed: %ld (run as admin?)\n", res);
        return false;
    }

    DWORD pid = GetCurrentProcessId();
    res = RegSetValueExW(hKey, L"ClientPid", 0, REG_DWORD,
                         reinterpret_cast<const BYTE*>(&pid), sizeof(DWORD));
    if (res != ERROR_SUCCESS) {
        RegCloseKey(hKey);
        return false;
    }

    ULONGLONG addr = reinterpret_cast<ULONGLONG>(sharedMemory);
    res = RegSetValueExW(hKey, L"SharedMemoryAddress", 0, REG_QWORD,
                         reinterpret_cast<const BYTE*>(&addr), sizeof(ULONGLONG));
    if (res != ERROR_SUCCESS) {
        RegCloseKey(hKey);
        return false;
    }

    RegCloseKey(hKey);
    return true;
}

bool DriverInterface::WaitForDriver(int timeoutMs) {
    // The driver polls registry every ~2 seconds.
    // After finding our params it maps the shared page and enters the
    // command loop.  We repeatedly send pings until one is answered.
    ULONGLONG start = GetTickCount64();
    while (GetTickCount64() - start < static_cast<ULONGLONG>(timeoutMs)) {
        // Attempt a ping
        sharedMemory->operation = op_ping;
        MemoryBarrier();

        // Give the driver time to process
        ULONGLONG pingStart = GetTickCount64();
        while (GetTickCount64() - pingStart < 600) {
            MemoryBarrier();
            if (sharedMemory->operation == op_complete) {
                return true;  // Driver answered!
            }
            Sleep(5);
        }

        // Reset to idle and retry
        sharedMemory->operation = op_complete;
        Sleep(400);
    }
    return false;
}

void DriverInterface::WaitForCompletion(int timeoutMs) {
    ULONGLONG start = GetTickCount64();
    while (static_cast<int>(GetTickCount64() - start) < timeoutMs) {
        MemoryBarrier();
        if (sharedMemory->operation == op_complete)
            return;
        _mm_pause();
    }
}

void DriverInterface::Cleanup() {
    if (driverConnected && sharedMemory) {
        // Tell the driver to end the session
        sharedMemory->operation = op_unload;
        MemoryBarrier();
        Sleep(200);
    }
    driverConnected = false;

    // Clean up registry keys
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\SealiumDriver");

    if (sharedMemory) {
        VirtualFree(sharedMemory, 0, MEM_RELEASE);
        sharedMemory = nullptr;
    }
}

// ---- Process helpers -------------------------------------------------------

DWORD DriverInterface::GetProcessId(const wchar_t* processName) {
    DWORD pid = 0;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W entry = { sizeof(entry) };
        if (Process32FirstW(snapshot, &entry)) {
            do {
                if (_wcsicmp(entry.szExeFile, processName) == 0) {
                    pid = entry.th32ProcessID;
                    break;
                }
            } while (Process32NextW(snapshot, &entry));
        }
        CloseHandle(snapshot);
    }
    return pid;
}

// ---- Module base via driver ------------------------------------------------

uintptr_t DriverInterface::GetModuleBase(DWORD pid, const wchar_t* moduleName) {
    (void)moduleName; // SealiumDriver uses PsGetProcessSectionBaseAddress
    if (!driverConnected || !sharedMemory) return 0;

    auto& params = sharedMemory->memory_operation_params;
    memset(&params, 0, sizeof(params));
    params.target_pid = pid;

    MemoryBarrier();
    sharedMemory->operation = op_base;
    MemoryBarrier();

    WaitForCompletion(5000);

    if (sharedMemory->operation == op_complete) {
        return static_cast<uintptr_t>(params.base_address);
    }
    return 0;
}

// ---- Memory read / write ---------------------------------------------------

bool DriverInterface::ReadMemory(DWORD pid, uintptr_t address, void* buffer, size_t size) {
    if (!driverConnected || !sharedMemory || !pid || !address || !buffer || !size)
        return false;

    auto& params = sharedMemory->memory_operation_params;
    params.source_pid     = pid;
    params.source_address = static_cast<uint64_t>(address);
    params.target_pid     = GetCurrentProcessId();
    params.target_address = reinterpret_cast<uint64_t>(buffer);
    params.size           = size;

    MemoryBarrier();
    sharedMemory->operation = op_memory;
    MemoryBarrier();

    WaitForCompletion(5000);
    return (sharedMemory->operation == op_complete);
}

bool DriverInterface::WriteMemory(DWORD pid, uintptr_t address, void* buffer, size_t size) {
    if (!driverConnected || !sharedMemory || !pid || !address || !buffer || !size)
        return false;

    // For writes: source = our process (buffer), target = game process
    auto& params = sharedMemory->memory_operation_params;
    params.source_pid     = GetCurrentProcessId();
    params.source_address = reinterpret_cast<uint64_t>(buffer);
    params.target_pid     = pid;
    params.target_address = static_cast<uint64_t>(address);
    params.size           = size;

    MemoryBarrier();
    sharedMemory->operation = op_memory;
    MemoryBarrier();

    WaitForCompletion(5000);
    return (sharedMemory->operation == op_complete);
}

// ---- Misc stubs (same as original) -----------------------------------------

void DriverInterface::SetCurrentPid(DWORD pid) {
    currentPid = pid;
}

void DriverInterface::TestRandomMouseMoveLoop(std::atomic<bool>& running) {
    while (running.load(std::memory_order_relaxed)) {
        float x = static_cast<float>(rand() % 21 - 10);
        float y = static_cast<float>(rand() % 21 - 10);
        InjectMouseMove(x, y);
        Sleep(20);
    }
}

bool DriverInterface::InjectMouseClick(int key) {
    INPUT inputs[2] = { 0 };
    inputs[0].type = INPUT_MOUSE;
    inputs[1].type = INPUT_MOUSE;

    if (key == VK_LBUTTON) {
        inputs[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        inputs[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    } else if (key == VK_RBUTTON) {
        inputs[0].mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
        inputs[1].mi.dwFlags = MOUSEEVENTF_RIGHTUP;
    } else {
        return false;
    }

    SendInput(2, inputs, sizeof(INPUT));
    return true;
}

void DriverInterface::InjectMouseMove(float x, float y) {
    mouseXRemainder += x;
    mouseYRemainder += y;

    int moveX = static_cast<int>(mouseXRemainder);
    int moveY = static_cast<int>(mouseYRemainder);

    mouseXRemainder -= static_cast<float>(moveX);
    mouseYRemainder -= static_cast<float>(moveY);

    if (moveX != 0 || moveY != 0) {
        INPUT input = { 0 };
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = MOUSEEVENTF_MOVE;
        input.mi.dx = static_cast<LONG>(moveX);
        input.mi.dy = static_cast<LONG>(moveY);
        SendInput(1, &input, sizeof(INPUT));
    }
}

void DriverInterface::SetMouseSignature(int x, int y) {
    (void)x; (void)y;
}

bool DriverInterface::MoveMouse(float x, float y) {
    InjectMouseMove(x, y);
    return true;
}

void DriverInterface::ProtectProcess(DWORD pid) {
    (void)pid; // Not supported by SealiumDriver
}

void DriverInterface::KillProcess(DWORD pid) {
    (void)pid; // Not supported by SealiumDriver
}
