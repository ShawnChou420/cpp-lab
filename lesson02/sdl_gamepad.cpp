// lesson02 / sdl_gamepad.cpp
// 用 SDL2 的 GameController API 讀 PS4 (DualShock 4) 手把事件。
//
// Java 對照：
//   - SDL 是 C 函式庫，沒有物件/例外，錯誤靠回傳值 + SDL_GetError()（像 errno）。
//   - SDL_PollEvent 就像 BlockingQueue.poll()：一次拿一個事件，沒事件就回 0。
//   - SDL_Event 是 union（同一塊記憶體可解讀成不同型別），用 e.type 決定讀哪個欄位，
//     概念上像 Java 的 sealed interface + switch pattern matching，但沒有型別安全。
//
// 編譯：make sdl_gamepad      執行：./sdl_gamepad      結束：Ctrl+C

#define SDL_MAIN_HANDLED  // 我們自己寫 main，不讓 SDL 用巨集把 main 換掉
#include <SDL.h>

#include <cstdio>
#include <map>

// RAII：建構時初始化、解構時清理，等同 Java 的 try-with-resources，
// 但不用寫 try：離開作用域（包含提早 return）就會自動呼叫解構子。
struct SdlSession {
    bool ok = false;
    SdlSession() {
        SDL_SetMainReady();
        // 沒有視窗 → 程式永遠不會「取得焦點」，預設 SDL 會丟掉背景時的搖桿事件。
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        ok = SDL_Init(SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) == 0;
    }
    ~SdlSession() { SDL_Quit(); }
    // 禁止複製（否則複製出來的物件解構時會重複呼叫 SDL_Quit）
    SdlSession(const SdlSession&) = delete;
    SdlSession& operator=(const SdlSession&) = delete;
};

static const char* buttonName(Uint8 b) {
    // SDL 用 Xbox 命名；這裡翻成 PS4 的叫法
    switch (b) {
        case SDL_CONTROLLER_BUTTON_A: return "Cross ×";
        case SDL_CONTROLLER_BUTTON_B: return "Circle ○";
        case SDL_CONTROLLER_BUTTON_X: return "Square □";
        case SDL_CONTROLLER_BUTTON_Y: return "Triangle △";
        case SDL_CONTROLLER_BUTTON_BACK: return "Share";
        case SDL_CONTROLLER_BUTTON_GUIDE: return "PS";
        case SDL_CONTROLLER_BUTTON_START: return "Options";
        case SDL_CONTROLLER_BUTTON_LEFTSTICK: return "L3";
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return "R3";
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return "L1";
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return "R1";
        case SDL_CONTROLLER_BUTTON_DPAD_UP: return "D-Up";
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return "D-Down";
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return "D-Left";
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return "D-Right";
        case SDL_CONTROLLER_BUTTON_TOUCHPAD: return "Touchpad click";
        default: {
            const char* n = SDL_GameControllerGetStringForButton(static_cast<SDL_GameControllerButton>(b));
            return n ? n : "?";
        }
    }
}

static const char* axisName(Uint8 a) {
    switch (a) {
        case SDL_CONTROLLER_AXIS_LEFTX: return "LX";
        case SDL_CONTROLLER_AXIS_LEFTY: return "LY";
        case SDL_CONTROLLER_AXIS_RIGHTX: return "RX";
        case SDL_CONTROLLER_AXIS_RIGHTY: return "RY";
        case SDL_CONTROLLER_AXIS_TRIGGERLEFT: return "L2";
        case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: return "R2";
        default: return "?";
    }
}

int main() {
    SdlSession sdl;
    if (!sdl.ok) {
        std::fprintf(stderr, "SDL_Init 失敗: %s\n", SDL_GetError());
        return 1;
    }
    std::printf("等待手把連線（USB 或藍牙）… Ctrl+C 結束\n");

    // instance id → 開啟的 controller。std::map 約等於 Java 的 TreeMap。
    // SDL_GameController* 是「裸指標」：記憶體歸 SDL 管，我們負責呼叫 Close。
    std::map<SDL_JoystickID, SDL_GameController*> pads;

    constexpr Sint16 kDeadzone = 4000;  // 搖桿軸範圍 -32768..32767，小幅抖動不印
    bool running = true;

    while (running) {
        SDL_Event e;
        // SDL_WaitEventTimeout：沒事件時睡覺，不會像 busy loop 吃滿 CPU
        if (!SDL_WaitEventTimeout(&e, 100)) continue;

        switch (e.type) {
            case SDL_QUIT:  // SDL 會把 Ctrl+C (SIGINT) 轉成 SDL_QUIT
                running = false;
                break;

            case SDL_CONTROLLERDEVICEADDED: {
                // 注意：ADDED 事件的 which 是「裝置索引」，其他事件的 which 是「instance id」
                SDL_GameController* gc = SDL_GameControllerOpen(e.cdevice.which);
                if (!gc) {
                    std::fprintf(stderr, "開啟失敗: %s\n", SDL_GetError());
                    break;
                }
                SDL_JoystickID id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gc));
                pads[id] = gc;
                std::printf("[+] 連線 id=%d  名稱=%s  VID=%04x PID=%04x\n", id, SDL_GameControllerName(gc),
                            SDL_GameControllerGetVendor(gc), SDL_GameControllerGetProduct(gc));
                // DS4 有加速度計/陀螺儀，開啟後會收到 SDL_CONTROLLERSENSORUPDATE（量很大，這裡不印）
                if (SDL_GameControllerHasLED(gc)) SDL_GameControllerSetLED(gc, 0, 64, 255);  // 燈條改藍色
                SDL_GameControllerRumble(gc, 0x4000, 0x4000, 200);                           // 震一下打招呼
                break;
            }

            case SDL_CONTROLLERDEVICEREMOVED: {
                auto it = pads.find(e.cdevice.which);
                if (it != pads.end()) {
                    SDL_GameControllerClose(it->second);
                    pads.erase(it);
                }
                std::printf("[-] 斷線 id=%d\n", e.cdevice.which);
                break;
            }

            case SDL_CONTROLLERBUTTONDOWN:
            case SDL_CONTROLLERBUTTONUP:
                std::printf("id=%d  按鈕 %-14s %s\n", e.cbutton.which, buttonName(e.cbutton.button),
                            e.type == SDL_CONTROLLERBUTTONDOWN ? "按下" : "放開");
                break;

            case SDL_CONTROLLERAXISMOTION: {
                Sint16 v = e.caxis.value;
                bool trigger = e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ||
                               e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
                // 板機 0..32767；搖桿 -32768..32767。死區內就不印，避免洗版
                if (!trigger && v > -kDeadzone && v < kDeadzone) break;
                if (trigger && v < kDeadzone) break;
                std::printf("id=%d  軸   %-3s = %6d\n", e.caxis.which, axisName(e.caxis.axis), v);
                break;
            }

            case SDL_CONTROLLERTOUCHPADDOWN:
            case SDL_CONTROLLERTOUCHPADUP:
            case SDL_CONTROLLERTOUCHPADMOTION: {
                const char* kind = e.type == SDL_CONTROLLERTOUCHPADDOWN ? "觸碰"
                                   : e.type == SDL_CONTROLLERTOUCHPADUP ? "離開"
                                                                        : "移動";
                // x, y 已正規化成 0.0 ~ 1.0
                std::printf("id=%d  觸控板 finger=%d %s (%.3f, %.3f)\n", e.ctouchpad.which, e.ctouchpad.finger,
                            kind, e.ctouchpad.x, e.ctouchpad.y);
                break;
            }
        }
    }

    for (auto& [id, gc] : pads) SDL_GameControllerClose(gc);  // C++17 structured binding
    std::printf("bye\n");
    return 0;  // sdl 的解構子在這之後自動呼叫 SDL_Quit()
}
