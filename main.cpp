#include <Windows.h>
#include <winternl.h>
#include <vector>
#include <thread>
#include <mutex>
#include <time.h>
#include <fstream>
#include <conio.h>
#include <stdarg.h>
#include "driver/driver_wrapper.h"
#include "memory/memory_reader.h"
#include "memory/offsets.h"
#include "game/entity.h"
#include "game/math.h"
#include "OS-ImGui/OS-ImGui.h"
#include <random>   // 为随机数生成器
#include "Font.h"
#include "game/feature_manager.h"
#include "game/triggerbot.h"
#include "game/esp_feature.h"
#include "game/distance_manager.h"
#include "game/aimbot.h"

ImFont* g_Font = nullptr;
ImFont* g_FontBig = nullptr;    
DriverInterface* g_Driver = nullptr;
Overlay* g_Overlay = nullptr;
DWORD g_ApexPid = 0;
uintptr_t g_ApexBase = 0;

FeatureManager* g_FeatureManager = nullptr;

Aimbot* g_Aimbot = nullptr;
TriggerBot* g_TriggerBot = nullptr;
ESPFeature* g_ESP = nullptr;
DistanceManager* g_DistanceManager = nullptr;

bool g_IsInFiringRange = false;

std::vector<Entity> g_Entities;
std::mutex g_EntityMutex;
Vector3 g_LocalPos;
uintptr_t g_LocalPlayerAddress = 0;
int g_LocalTeam = 0;
Matrix g_ViewMatrix;
bool g_IsRunning = true;

Vector3 g_PunchAngles;

float g_ClosestEnemyDistance = 999999.0f;
int g_AdaptiveSleepTime = 33;

float g_ProjectileSpeed = 30000.0f;
float g_ProjectileScale = 1.0f;

Vector2 g_ScreenSize = { 0, 0 };

bool g_ShowMenu = false;

int g_SleepTime = 30;   




void SecurityWatchdog() {
    
    while (g_IsRunning) {
        Sleep(5000);
    }
}


void ProcessSettingsHotkeys() {
    
}

bool InitializeDriver() {
    g_Driver = new DriverInterface();
    printf("  Installing driver...\n");
    if (!g_Driver->Initialize()) {
        printf("  Driver install failed!\n");
        delete g_Driver;
        g_Driver = nullptr;
        return false;
    }
    printf("  Driver installed successfully!\n");
    
    g_Driver->SetMouseSignature(0, 0);
    
    return true;
}


void SleepWithJitter(int baseMs, int jitterMs) {
    if (jitterMs <= 0) {
        Sleep(baseMs);
        return;
    }
    static std::random_device rd;
    static std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(-jitterMs, jitterMs);
    int actualSleep = baseMs + dis(gen);
    if (actualSleep < 1) actualSleep = 1;
    Sleep(actualSleep);
}


bool WaitForApex() {
    const char* dots[] = { ".", "..", "...", ".", "..", "..." };
    int dotIndex = 0;
    
    const wchar_t* processName = L"r5apex_dx12.exe";
    
    while (true) {
        g_ApexPid = g_Driver->GetProcessId(processName);
        if (g_ApexPid) break;
        
        
        printf("\r  [*] Waiting for Apex%s   ", dots[dotIndex]);
        fflush(stdout);
        dotIndex = (dotIndex + 1) % 6;
        
        Sleep(500);
    }
    printf("\r   Apex Found! PID: %d              \n", g_ApexPid);
    
    g_Driver->SetCurrentPid(g_ApexPid);
    return true;
}

bool GetModuleBase() {
    const wchar_t* moduleName = L"r5apex_dx12.exe";
    
    g_ApexBase = g_Driver->GetModuleBase(g_ApexPid, moduleName);
    
    if (!g_ApexBase || g_ApexBase < 0x10000) {
        printf("  Module base invalid: 0x%llx\n", g_ApexBase);
        return false;
    }
    
    printf("  Module base: 0x%llx\n", g_ApexBase);
    
    return true;
}

bool InitializeFeatures() {
    g_FeatureManager = new FeatureManager();
    
    g_Overlay = new Overlay();

    g_ESP = new ESPFeature();
    g_FeatureManager->RegisterFeature("f1", g_ESP, 0);
    
    g_DistanceManager = new DistanceManager();
    g_FeatureManager->RegisterFeature("f2", g_DistanceManager, 0);
    
    g_TriggerBot = new TriggerBot(g_Driver, g_Overlay);
    g_FeatureManager->RegisterFeature("f3", g_TriggerBot, 0);

    g_Aimbot = new Aimbot(g_Driver);
    g_FeatureManager->RegisterFeature("f4", g_Aimbot, 0);
    
    return true;
}

Vector3 GetLocalPlayerPosition() {
    uintptr_t localPlayer = Read<uintptr_t>(g_ApexBase + OFF_LOCAL_PLAYER);
    if (!localPlayer) return Vector3();
    return Read<Vector3>(localPlayer + OFF_LOCAL_ORIGIN);
}

int GetLocalPlayerTeam() {
    uintptr_t localPlayer = Read<uintptr_t>(g_ApexBase + OFF_LOCAL_PLAYER);
    if (!localPlayer) return 0;
    return Read<int>(localPlayer + OFF_TEAM_NUMBER);
}

void UpdateWeaponInfo() {
    uintptr_t localPlayer = Read<uintptr_t>(g_ApexBase + OFF_LOCAL_PLAYER);
    if (!localPlayer) return;
    
    
    uintptr_t weaponHandle = Read<uintptr_t>(localPlayer + OFF_WEAPON_HANDLE);
    if (!weaponHandle || weaponHandle == 0xFFFFFFFF) {
        g_ProjectileSpeed = 30000.0f; 
        g_ProjectileScale = 1.0f;
        return;
    }
    
    
    uintptr_t weaponEntity = Read<uintptr_t>(g_ApexBase + OFF_ENTITY_LIST + ((weaponHandle & 0xFFFF) << 5));
    if (!weaponEntity) {
        g_ProjectileSpeed = 30000.0f;
        g_ProjectileScale = 1.0f;
        return;
    }
    
    
    g_ProjectileSpeed = Read<float>(weaponEntity + OFF_PROJECTILESPEED);
    g_ProjectileScale = Read<float>(weaponEntity + OFF_PROJECTILESCALE);
    
    
    if (g_ProjectileSpeed <= 0 || g_ProjectileSpeed > 100000.0f) {
        g_ProjectileSpeed = 30000.0f;
    }
    if (g_ProjectileScale <= 0 || g_ProjectileScale > 10.0f) {
        g_ProjectileScale = 1.0f;
    }
}

Matrix GetViewMatrix() {
    uintptr_t viewRender = Read<uintptr_t>(g_ApexBase + OFF_VIEWRENDER);
    if (!viewRender) return Matrix();
    
    
    uintptr_t viewMatrixPtr = Read<uintptr_t>(viewRender + OFF_VIEWMATRIX);
    if (!viewMatrixPtr) return Matrix();
    
    Matrix matrix;
    ReadArray<float>(viewMatrixPtr, matrix.matrix, 16);
    return matrix;
}


void MemoryLoop() {
    
    
    
    
    int loopCounter = 0;
    
    while (g_IsRunning) {
        
        
        if (++loopCounter >= 1000) {
            loopCounter = 0;
        }
        
        if (g_ApexBase != 0) {
            uintptr_t localPlayer = 0;
            
            try {
                
                localPlayer = Read<uintptr_t>(g_ApexBase + OFF_LOCAL_PLAYER);
                
                if (!localPlayer || localPlayer < 0x10000 || localPlayer > 0x7FFFFFFFFFFF) {
                    Sleep(g_AdaptiveSleepTime);
                    continue;
                }
                
                
                Vector3 localPos = GetLocalPlayerPosition();
                if (localPos.x == 0 && localPos.y == 0 && localPos.z == 0) {
                    Sleep(g_AdaptiveSleepTime);
                    continue; 
                }
                
                int localTeam = GetLocalPlayerTeam();
                if (localTeam < 0 || localTeam > 50) {
                    Sleep(g_AdaptiveSleepTime);
                    continue; 
                }
                
                Matrix viewMatrix = GetViewMatrix();

                
                Vector3 punch = Read<Vector3>(localPlayer + OFF_PUNCH_ANGLES);
                
                
                UpdateWeaponInfo();
                
                
                auto entities = EntityScanner::ScanEntities(64);
                
                static int debugCounter = 0;
                if (++debugCounter % 300 == 0) {
                    printf("  LocalPlayer: 0x%llx, Entities: %zu\n", localPlayer, entities.size());
                }
                
                float closestDist = 999999.0f;
                for (auto& ent : entities) {
                    if (ent.valid && ent.team != localTeam) {
                        ent.CalculateDistance(localPos);
                        if (ent.distance < closestDist) {
                            closestDist = ent.distance;
                        }
                    }
                }
                
                
                float closestMeters = closestDist / 39.37f;
                g_ClosestEnemyDistance = closestMeters;
                
                
                
                
                
                
                if (closestMeters < 50.0f) {
                    g_AdaptiveSleepTime = 10;  
                } else if (closestMeters < 100.0f) {
                    g_AdaptiveSleepTime = 16;  
                } else if (closestMeters < 200.0f) {
                    g_AdaptiveSleepTime = 22;  
                } else {
                    g_AdaptiveSleepTime = 33;  
                }
                
                
                {
                    std::lock_guard<std::mutex> lock(g_EntityMutex);
                    g_LocalPos = localPos;
                    g_LocalPlayerAddress = localPlayer;
                    g_LocalTeam = localTeam;
                    g_ViewMatrix = viewMatrix;
                    g_PunchAngles = punch;
                    g_Entities = entities;
                }
                
                
                if (g_FeatureManager && localPlayer) {
                    g_FeatureManager->UpdateAllFeatures(localPlayer, g_ApexBase);
                }
            } catch (...) {
                
                
            }
        }
        SleepWithJitter(g_AdaptiveSleepTime, 5);
    }
}

void Helpmarker(const char* Text, ImVec4 Color) {
    ImGui::TextColored(Color, "(?)");
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", Text);
    }
}




void RenderMenu() {
    if (!g_ShowMenu) return;

    ImGuiStyle& Style = ImGui::GetStyle();
    auto& Color = Style.Colors;

    // ========== 强制所有背景为黑色 ==========
    Color[ImGuiCol_WindowBg] = ImVec4(0.00f, 0.00f, 0.00f, 1.00f); // 窗口背景
    Color[ImGuiCol_ChildBg] = ImVec4(0.00f, 0.00f, 0.00f, 1.00f); // 子窗口背景
    Color[ImGuiCol_PopupBg] = ImVec4(0.00f, 0.00f, 0.00f, 1.00f); // 弹出框背景
    Color[ImGuiCol_FrameBg] = ImVec4(0.10f, 0.10f, 0.10f, 1.00f); // 输入框背景（深灰，接近黑）
    Color[ImGuiCol_FrameBgHovered] = ImVec4(0.15f, 0.15f, 0.15f, 1.00f);
    Color[ImGuiCol_FrameBgActive] = ImVec4(0.20f, 0.20f, 0.20f, 1.00f);
    Color[ImGuiCol_TitleBg] = ImVec4(0.00f, 0.00f, 0.00f, 1.00f);
    Color[ImGuiCol_TitleBgActive] = ImVec4(0.00f, 0.00f, 0.00f, 1.00f);
    Color[ImGuiCol_TitleBgCollapsed] = ImVec4(0.00f, 0.00f, 0.00f, 1.00f);
    Color[ImGuiCol_MenuBarBg] = ImVec4(0.00f, 0.00f, 0.00f, 1.00f);
    Color[ImGuiCol_ScrollbarBg] = ImVec4(0.00f, 0.00f, 0.00f, 1.00f);
    Color[ImGuiCol_ScrollbarGrab] = ImVec4(0.30f, 0.30f, 0.30f, 1.00f);
    Color[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.40f, 0.40f, 0.40f, 1.00f);
    Color[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.50f, 0.50f, 0.50f, 1.00f);
    Color[ImGuiCol_CheckMark] = ImVec4(0.80f, 0.80f, 0.80f, 1.00f); // 临时占位，会被主题覆盖
    Color[ImGuiCol_SliderGrab] = ImVec4(0.80f, 0.80f, 0.80f, 1.00f); // 临时占位
    Color[ImGuiCol_SliderGrabActive] = ImVec4(0.90f, 0.90f, 0.90f, 1.00f); // 临时占位
    Color[ImGuiCol_Button] = ImVec4(0.80f, 0.80f, 0.80f, 1.00f); // 临时占位
    Color[ImGuiCol_ButtonHovered] = ImVec4(0.90f, 0.90f, 0.90f, 1.00f);
    Color[ImGuiCol_ButtonActive] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
    Color[ImGuiCol_Header] = ImVec4(0.20f, 0.20f, 0.20f, 1.00f);
    Color[ImGuiCol_HeaderHovered] = ImVec4(0.30f, 0.30f, 0.30f, 1.00f);
    Color[ImGuiCol_HeaderActive] = ImVec4(0.40f, 0.40f, 0.40f, 1.00f);
    Color[ImGuiCol_Separator] = ImVec4(0.20f, 0.20f, 0.20f, 1.00f);
    Color[ImGuiCol_Border] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f); // 边框透明（黑色不可见）

    // 设置圆角
    Style.ChildRounding = 8.0f;
    Style.FrameRounding = 5.0f;
    Style.GrabRounding = 5.0f;
    Style.WindowRounding = 8.0f;
    Style.FrameBorderSize = 0.0f;      // 无边框
    Style.WindowBorderSize = 0.0f;

    static int activeTab = 0;    // 0:ESP, 1:AIMBOT, 2:TRIGGER, 3:MISC
    static int themeIndex = 0;   // 0:红, 1:绿, 2:蓝, 3:橙

    // ========== 应用主题颜色（覆盖按钮、滑块、复选框等） ==========
    switch (themeIndex) {
    case 0: // 红
        Color[ImGuiCol_Button] = ImVec4(192 / 255.f, 51 / 255.f, 74 / 255.f, 1.f);
        Color[ImGuiCol_ButtonHovered] = ImVec4(212 / 255.f, 71 / 255.f, 94 / 255.f, 1.f);
        Color[ImGuiCol_ButtonActive] = ImVec4(172 / 255.f, 31 / 255.f, 54 / 255.f, 1.f);
        Color[ImGuiCol_CheckMark] = ImVec4(192 / 255.f, 51 / 255.f, 74 / 255.f, 1.f);
        Color[ImGuiCol_SliderGrab] = ImVec4(192 / 255.f, 51 / 255.f, 74 / 255.f, 1.f);
        Color[ImGuiCol_SliderGrabActive] = ImVec4(172 / 255.f, 31 / 255.f, 54 / 255.f, 1.f);
        Color[ImGuiCol_Header] = ImVec4(192 / 255.f, 51 / 255.f, 74 / 255.f, 1.f);
        Color[ImGuiCol_HeaderHovered] = ImVec4(212 / 255.f, 71 / 255.f, 94 / 255.f, 1.f);
        Color[ImGuiCol_HeaderActive] = ImVec4(172 / 255.f, 31 / 255.f, 54 / 255.f, 1.f);
        break;
    case 1: // 绿
        Color[ImGuiCol_Button] = ImVec4(10 / 255.f, 105 / 255.f, 56 / 255.f, 1.f);
        Color[ImGuiCol_ButtonHovered] = ImVec4(30 / 255.f, 125 / 255.f, 76 / 255.f, 1.f);
        Color[ImGuiCol_ButtonActive] = ImVec4(0 / 255.f, 95 / 255.f, 46 / 255.f, 1.f);
        Color[ImGuiCol_CheckMark] = ImVec4(10 / 255.f, 105 / 255.f, 56 / 255.f, 1.f);
        Color[ImGuiCol_SliderGrab] = ImVec4(10 / 255.f, 105 / 255.f, 56 / 255.f, 1.f);
        Color[ImGuiCol_SliderGrabActive] = ImVec4(0 / 255.f, 95 / 255.f, 46 / 255.f, 1.f);
        Color[ImGuiCol_Header] = ImVec4(10 / 255.f, 105 / 255.f, 56 / 255.f, 1.f);
        Color[ImGuiCol_HeaderHovered] = ImVec4(30 / 255.f, 125 / 255.f, 76 / 255.f, 1.f);
        Color[ImGuiCol_HeaderActive] = ImVec4(0 / 255.f, 95 / 255.f, 46 / 255.f, 1.f);
        break;
    case 2: // 蓝
        Color[ImGuiCol_Button] = ImVec4(51 / 255.f, 120 / 255.f, 255 / 255.f, 1.f);
        Color[ImGuiCol_ButtonHovered] = ImVec4(71 / 255.f, 140 / 255.f, 255 / 255.f, 1.f);
        Color[ImGuiCol_ButtonActive] = ImVec4(31 / 255.f, 100 / 255.f, 225 / 255.f, 1.f);
        Color[ImGuiCol_CheckMark] = ImVec4(51 / 255.f, 120 / 255.f, 255 / 255.f, 1.f);
        Color[ImGuiCol_SliderGrab] = ImVec4(51 / 255.f, 120 / 255.f, 255 / 255.f, 1.f);
        Color[ImGuiCol_SliderGrabActive] = ImVec4(31 / 255.f, 100 / 255.f, 225 / 255.f, 1.f);
        Color[ImGuiCol_Header] = ImVec4(51 / 255.f, 120 / 255.f, 255 / 255.f, 1.f);
        Color[ImGuiCol_HeaderHovered] = ImVec4(71 / 255.f, 140 / 255.f, 255 / 255.f, 1.f);
        Color[ImGuiCol_HeaderActive] = ImVec4(31 / 255.f, 100 / 255.f, 225 / 255.f, 1.f);
        break;
    case 3: // 橙
        Color[ImGuiCol_Button] = ImVec4(233 / 255.f, 87 / 255.f, 33 / 255.f, 1.f);
        Color[ImGuiCol_ButtonHovered] = ImVec4(253 / 255.f, 107 / 255.f, 53 / 255.f, 1.f);
        Color[ImGuiCol_ButtonActive] = ImVec4(213 / 255.f, 67 / 255.f, 13 / 255.f, 1.f);
        Color[ImGuiCol_CheckMark] = ImVec4(233 / 255.f, 87 / 255.f, 33 / 255.f, 1.f);
        Color[ImGuiCol_SliderGrab] = ImVec4(233 / 255.f, 87 / 255.f, 33 / 255.f, 1.f);
        Color[ImGuiCol_SliderGrabActive] = ImVec4(213 / 255.f, 67 / 255.f, 13 / 255.f, 1.f);
        Color[ImGuiCol_Header] = ImVec4(233 / 255.f, 87 / 255.f, 33 / 255.f, 1.f);
        Color[ImGuiCol_HeaderHovered] = ImVec4(253 / 255.f, 107 / 255.f, 53 / 255.f, 1.f);
        Color[ImGuiCol_HeaderActive] = ImVec4(213 / 255.f, 67 / 255.f, 13 / 255.f, 1.f);
        break;
    }

    int screenWidth = GetSystemMetrics(SM_CXSCREEN);
    int screenHeight = GetSystemMetrics(SM_CYSCREEN);

    ImGui::SetNextWindowPos(ImVec2((screenWidth - 600) / 2.0f, (screenHeight - 400) / 2.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(600, 400), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(400, 300), ImVec2(FLT_MAX, FLT_MAX));
    ImGui::Begin("NOVA Apex Legends", nullptr,
        ImGuiWindowFlags_NoSavedSettings);  // 默认标题靠左

    // 绘制左侧垂直分割线（颜色保持深灰以可见）
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 windowPos = ImGui::GetWindowPos();
    drawList->AddLine(ImVec2(windowPos.x + 200, windowPos.y + 10),
        ImVec2(windowPos.x + 200, windowPos.y + 390),
        IM_COL32(60, 60, 60, 255));  // 深灰色分割线，避免全黑不可见

    // ========== 左侧导航区（x 0-200）==========

    // 在标题绘制前
    float originalScale = ImGui::GetFont()->Scale;  // 保存原缩放
    ImGui::SetCursorPos(ImVec2(20, 20));
    ImGui::SetWindowFontScale(2.f);                // 放大 1.5 倍

    // 绘制标题
    ImGui::TextColored(Color[ImGuiCol_Button], u8" \u9B08 NOVA");

    // 恢复原缩放
    ImGui::SetWindowFontScale(originalScale);

    // ESP 按钮
    ImGui::SetCursorPos(ImVec2(20, 65));
    ImGui::PushStyleColor(ImGuiCol_Button, activeTab == 0 ? Color[ImGuiCol_Button] : ImVec4(0, 0, 0, 0));
    if (ImGui::Button("屏幕绘制", ImVec2(160, 40))) activeTab = 0;
    ImGui::PopStyleColor();

    // AIMBOT 按钮
    ImGui::SetCursorPos(ImVec2(20, 115));
    ImGui::PushStyleColor(ImGuiCol_Button, activeTab == 1 ? Color[ImGuiCol_Button] : ImVec4(0, 0, 0, 0));
    if (ImGui::Button("自动瞄准", ImVec2(160, 40))) activeTab = 1;
    ImGui::PopStyleColor();

    // TRIGGER 按钮
    ImGui::SetCursorPos(ImVec2(20, 165));
    ImGui::PushStyleColor(ImGuiCol_Button, activeTab == 2 ? Color[ImGuiCol_Button] : ImVec4(0, 0, 0, 0));
    if (ImGui::Button("死区扳机", ImVec2(160, 40))) activeTab = 2;
    ImGui::PopStyleColor();

    // MISC 按钮
    ImGui::SetCursorPos(ImVec2(20, 215));
    ImGui::PushStyleColor(ImGuiCol_Button, activeTab == 3 ? Color[ImGuiCol_Button] : ImVec4(0, 0, 0, 0));
    if (ImGui::Button("其它功能", ImVec2(160, 40))) activeTab = 3;
    ImGui::PopStyleColor();

    // Exit 按钮（完全透明背景）
    ImGui::SetCursorPos(ImVec2(20, 265));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0, 0, 0, 0));
    if (ImGui::Button("退出程序", ImVec2(160, 40))) exit(0);
    ImGui::PopStyleColor(3);

    // 主题切换
    float textWidth = ImGui::CalcTextSize("主题:").x;          // 文本宽度
    float comboWidth = 120.0f;                                 // 组合框加大宽度
    float spacing = 10.0f;                                     // 文本与组合框间距（与原 SameLine 一致）
    float totalWidth = textWidth + spacing + comboWidth;       // 整体宽度
    float startX = (200.0f - totalWidth) * 0.5f;               // 左侧区域宽度200，计算居中起始X

    ImGui::SetCursorPos(ImVec2(startX, 330));                  // 设置光标位置
    ImGui::Text("主题:");
    ImGui::SameLine(0, spacing);
    ImGui::SetNextItemWidth(comboWidth);                        // 设置组合框宽度
    const char* themes[] = { "红色", "绿色", "蓝色", "橙色" };
    ImGui::Combo("##Theme", &themeIndex, themes, IM_ARRAYSIZE(themes));

    // 当前时间（居中，默认字体）
    time_t t = time(0);
    struct tm tmBuf;
    localtime_s(&tmBuf, &t);
    char tmp[32];
    strftime(tmp, sizeof(tmp), "%Y-%m-%d %H:%M", &tmBuf);

    ImVec2 textSize = ImGui::CalcTextSize(tmp);          // 计算文本宽度
    float textX = (200.0f - textSize.x) * 0.5f;          // 左侧区域宽度200，水平居中
    ImGui::SetCursorPos(ImVec2(textX, 365));              // 保持原垂直位置
    ImGui::TextColored(Color[ImGuiCol_Button], "%s", tmp);

    // ========== 右侧内容区（带边框，背景黑色）==========
    ImGui::SetCursorPos(ImVec2(205, 10));
    ImGui::BeginChild("Content", ImVec2(390, 380), true);

    // 根据选项卡显示内容
    switch (activeTab) {
    case 0: // ESP
        if (g_ESP) {
            ImGui::Text("屏幕绘制");
            ImGui::SameLine();
            Helpmarker("屏幕绘制功能的启用与关闭，以及参数调节", Color[ImGuiCol_Button]);
            ImGui::Separator();
            ImGui::Spacing();

            bool enabled = g_ESP->IsEnabled();
            ImGui::Checkbox("Enable ESP", &enabled);
            g_ESP->SetEnabled(enabled);
            ImGui::Spacing();

            ImGui::Checkbox("Box ESP", &g_ESP->config.showBoxes);
            ImGui::Checkbox("Health Bars", &g_ESP->config.showHealthBars);
            ImGui::Checkbox("Shield Bars", &g_ESP->config.showShieldBars);
            ImGui::Checkbox("Distance", &g_ESP->config.showDistances);
            ImGui::Checkbox("Knocked State", &g_ESP->config.showKnocked);
            ImGui::Spacing();

            float maxDist = g_DistanceManager ? g_DistanceManager->GetMaxDistance() : 400.0f;
            ImGui::SliderFloat("Max Distance", &maxDist, 100.0f, 500.0f, "%.0fm");
            if (g_DistanceManager) g_DistanceManager->SetMaxDistance(maxDist);
        }
        break;
    case 1: // AIMBOT
        if (g_Aimbot) {
            ImGui::Text("自动瞄准");
            ImGui::SameLine();
            Helpmarker("自动瞄准功能的启用与关闭，以及参数调节,建议低参数绿色演员。", Color[ImGuiCol_Button]);
            ImGui::Separator();
            ImGui::Spacing();
            g_Aimbot->RenderMenu();
        }
        break;
    case 2: // TRIGGER
        if (g_TriggerBot) {
            ImGui::Text("死区扳机");
            ImGui::SameLine();
            Helpmarker("死区扳机功能的启用与关闭，以及参数调节,高危功能，小心使用。", Color[ImGuiCol_Button]);
            ImGui::Separator();
            ImGui::Spacing();
            g_TriggerBot->RenderMenu();
        }
        break;
    case 3: // MISC
        ImGui::Text("其它功能");
        ImGui::SameLine();
        Helpmarker("其它功能的启用与关闭，以及参数调节,热能，大地图为写入功能，高危功能，小心使用。", Color[ImGuiCol_Button]);
        ImGui::Separator();
        ImGui::Spacing();
        // 在此添加其他设置项
        break;
    }

    ImGui::EndChild();
    ImGui::End();
}

void RenderESP() {
    
    try {
        
        g_ScreenSize.x = ImGui::GetIO().DisplaySize.x;
        g_ScreenSize.y = ImGui::GetIO().DisplaySize.y;
        
        
        static bool homeKeyWasPressed = false;
        bool homeKeyIsPressed = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
        
        if (homeKeyIsPressed && !homeKeyWasPressed) {
            g_ShowMenu = !g_ShowMenu;
        }
        homeKeyWasPressed = homeKeyIsPressed;

        RenderMenu();
        
        if (g_ApexBase == 0) return;
        
        
        std::vector<Entity> entities;
        Vector3 localPos;
        int localTeam;
        Matrix viewMatrix;
        
        {
            std::lock_guard<std::mutex> lock(g_EntityMutex);
            entities = g_Entities;
            localPos = g_LocalPos;
            localTeam = g_LocalTeam;
            viewMatrix = g_ViewMatrix;
        }
        
        
        if (localPos.x == 0 && localPos.y == 0 && localPos.z == 0) {
            return; 
        }
    
        
        if (g_ESP && g_ESP->IsEnabled()) {
            ImDrawList* drawList = ImGui::GetBackgroundDrawList();
            
            
            float maxDistanceMeters = g_DistanceManager ? g_DistanceManager->GetMaxDistance() : 500.0f;
            float maxDistanceInches = maxDistanceMeters * 39.37f; 
            
            for (auto& entity : entities) {
                if (!entity.IsValidForESP(localPos, localTeam, maxDistanceInches))
                    continue;
                
                
                Vector2 head = WorldToScreen(entity.position + Vector3(0, 0, 70), viewMatrix, g_ScreenSize.x, g_ScreenSize.y);
                Vector2 feet = WorldToScreen(entity.position, viewMatrix, g_ScreenSize.x, g_ScreenSize.y);
                
                if (!head.IsValid(g_ScreenSize.x, g_ScreenSize.y) || !feet.IsValid(g_ScreenSize.x, g_ScreenSize.y)) {
                    
                    continue;
                }
                
                float height = feet.y - head.y;
                float width = height / 2.0f;
                float x = feet.x - width / 2.0f;
                float y = head.y;
                
                ImVec2 topLeft(x, y);
                ImVec2 bottomRight(x + width, y + height);
                
                
                ImU32 boxColor;
                if (entity.isDummy) {
                    boxColor = IM_COL32(255, 165, 0, 255); 
                } else if (entity.isKnocked) {
                    boxColor = IM_COL32(128, 128, 128, 255); 
                } else if (entity.isVisible) {
                    boxColor = IM_COL32(255, 255, 0, 255); 
                } else {
                    boxColor = IM_COL32(255, 0, 0, 255); 
                }
                
                
                if (g_ESP->config.showBoxes) {
                    
                    drawList->AddRect(topLeft, bottomRight, IM_COL32(0, 0, 0, 255), 0, 0, g_ESP->config.boxThickness + 1.0f);
                    drawList->AddRect(topLeft, bottomRight, boxColor, 0, 0, g_ESP->config.boxThickness);
                }
                
                
                if (g_ESP->config.showHealthBars || g_ESP->config.showShieldBars) {
                    g_ESP->DrawHealthAndShieldBar(drawList, topLeft, bottomRight, 
                        entity.health, entity.maxHealth, entity.shield, entity.maxShield, entity.armorType);
                }
                
                
                float distanceMeters = entity.distance / 39.37f; 
                g_ESP->DrawPlayerInfo(drawList, ImVec2(x, y - 16), entity, distanceMeters, false);
            }
        }

        
        if (g_Aimbot && g_Aimbot->IsEnabled()) {
            AimbotConfig& cfg = g_Aimbot->GetConfig();
            if (cfg.drawFovCircle && cfg.fovDegrees > 0.1f) {
                ImDrawList* drawList = ImGui::GetBackgroundDrawList();
                float screenCenterX = g_ScreenSize.x * 0.5f;
                float screenCenterY = g_ScreenSize.y * 0.5f;

                
                float fovRad = cfg.fovDegrees * 3.14159265f / 180.0f;
                float radius = std::tan(fovRad * 0.5f) * g_ScreenSize.y;
                radius = std::clamp(radius, 10.0f, g_ScreenSize.y * 0.5f);

                ImU32 col = IM_COL32(255, 255, 255, 60);
                drawList->AddCircle(ImVec2(screenCenterX, screenCenterY), radius, col, 64, 1.0f);
            }
        }
    
        
        if (g_TriggerBot && g_TriggerBot->IsEnabled()) {
            g_TriggerBot->RenderHitboxes();
        }

        
    
    } catch (...) {
        
        
    }
}

int RunClient();


namespace LzStage {
    struct LicenseResponse;
    bool StageCheck(LicenseResponse& outResponse);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    UNREFERENCED_PARAMETER(hInstance);
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);
    UNREFERENCED_PARAMETER(nCmdShow);

    return RunClient();
}

void SetupImGuiFonts() {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    io.IniFilename = nullptr;  // 不保存 imgui.ini

    ImFontConfig fontCfg;
    fontCfg.FontDataOwnedByAtlas = false;  // 字体数据由外部管理（Font.h 中定义）

    // 构建包含中文和特殊字符（0x9B08）的字形范围
    static ImVector<ImWchar> ranges;
    if (ranges.empty()) {
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
        builder.AddRanges(io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
        builder.AddChar(0x9B08);  // 特殊字符“䬈”
        builder.BuildRanges(&ranges);
    }

    // 添加两个字体：常规 18px，大号 24px
    g_Font = io.Fonts->AddFontFromMemoryTTF((void*)Font_data, Font_size, 18.0f, &fontCfg, ranges.Data);
    g_FontBig = io.Fonts->AddFontFromMemoryTTF((void*)Font_data, Font_size, 24.0f, &fontCfg, ranges.Data);


    io.Fonts->Build();
}
int RunClient() {
    AllocConsole();
    FILE* fDummy;
    freopen_s(&fDummy, "CONOUT$", "w", stdout);
    freopen_s(&fDummy, "CONOUT$", "w", stderr);
    
    
    char _rT[16];
    srand((unsigned)time(NULL) ^ GetTickCount());
    for (int i = 0; i < 8; i++) _rT[i] = 'a' + (rand() % 26);
    _rT[8] = 0;
    SetConsoleTitleA(_rT);

    printf("\n");
    printf("  [*] Everything is ready\n");
    printf("  [*] Menu Key: INSERT\n");
    printf("\n");

    printf("  Driver init..\n");
    if (!InitializeDriver()) {
        printf("  Failed\n");
        _getch();
        return 1;
    }
    
    if (!WaitForApex()) {
        if (g_Driver) {
            g_Driver->Cleanup();
            delete g_Driver;
        }
        return 1;
    }
    
    
    bool baseFound = false;
    for (int i = 0; i < 10; i++) {
        if (GetModuleBase()) {
            baseFound = true;
            break;
        }
        Sleep(2000);
    }
    if (!baseFound) {
        printf("  Base not found\n");
        _getch();
        return 1;
    }

    
    if (!InitializeFeatures()) {
        printf("  Init fail\n");
        _getch();
        return 1;
    }
    
    
    std::thread memoryThread(MemoryLoop);
    memoryThread.detach();
    
    
    HWND apexWindow = NULL;
    const char* windowClass = "Respawn001";
    while (!apexWindow) {
        apexWindow = FindWindowA(windowClass, NULL);
        Sleep(500);
    }
    
    
    ShowWindow(GetConsoleWindow(), SW_HIDE);
    
    Sleep(1000);
    ImGui::CreateContext();
    SetupImGuiFonts();
    
    try {
        Gui.AttachAnotherWindow("", windowClass, RenderESP);
    }
    catch (...) {
        
    }
    
    
    g_IsRunning = false;
    
    
    if (g_TriggerBot) { delete g_TriggerBot; g_TriggerBot = nullptr; }
    if (g_Aimbot) { delete g_Aimbot; g_Aimbot = nullptr; }
    if (g_ESP) { delete g_ESP; g_ESP = nullptr; }
    if (g_DistanceManager) { delete g_DistanceManager; g_DistanceManager = nullptr; }
    if (g_FeatureManager) { delete g_FeatureManager; g_FeatureManager = nullptr; }
    
    if (g_Driver) {
        g_Driver->Cleanup();
        delete g_Driver;
        g_Driver = nullptr;
    }
    
    return 0;
}
