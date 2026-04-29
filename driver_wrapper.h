#pragma once
#include "driver_interface.h"
#include <Windows.h>
#include <stdint.h>
#include <string>
#include <atomic>
#include <TlHelp32.h>

class DriverInterface {
public:
    DriverInterface();
    ~DriverInterface();

    bool Initialize();
    void Cleanup();

    DWORD GetProcessId(const wchar_t* processName);
    uintptr_t GetModuleBase(DWORD pid, const wchar_t* moduleName);

    bool ReadMemory(DWORD pid, uintptr_t address, void* buffer, size_t size);
    bool WriteMemory(DWORD pid, uintptr_t address, void* buffer, size_t size);

    void SetCurrentPid(DWORD pid);
    void TestRandomMouseMoveLoop(std::atomic<bool>& running);

    bool InjectMouseClick(int key = VK_LBUTTON);
    void InjectMouseMove(float x, float y);

    void SetMouseSignature(int x, int y);
    bool MoveMouse(float x, float y);

    void ProtectProcess(DWORD pid);
    void KillProcess(DWORD pid);

private:
    mapped_memory* sharedMemory = nullptr;
    DWORD currentPid = 0;
    bool driverConnected = false;
    float mouseXRemainder = 0.0f;
    float mouseYRemainder = 0.0f;

    bool SetupSharedMemory();
    bool WriteRegistryParams();
    bool WaitForDriver(int timeoutMs = 15000);
    void WaitForCompletion(int timeoutMs = 5000);
};
