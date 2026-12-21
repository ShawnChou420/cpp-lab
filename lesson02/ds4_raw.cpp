// lesson02 / ds4_raw.cpp
// 用 hidapi 直接讀 DualShock 4 的原始 HID input report，印出 hex 並手動解碼。
// 這就是之後在 ESP32 上（USB Host 或 BT HID）要自己做的事：拿到一串 byte → 拆欄位。
//
// Java 對照：
//   - uint8_t buf[64] 就像 byte[64]，但 uint8_t 是「無號」0..255；Java 的 byte 是 -128..127，
//     所以 Java 要寫 (b & 0xFF)，C++ 用 uint8_t 就不用。
//   - 多位元組整數是 little-endian（低位元組在前），Java 要用
//     ByteBuffer.order(ByteOrder.LITTLE_ENDIAN).getShort()，這裡我們手動用位移組合。
//
// 編譯：make ds4_raw      執行：./ds4_raw      結束：Ctrl+C

#include <hidapi.h>
#ifdef __APPLE__
#include <hidapi_darwin.h>
#endif

#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdio>

namespace {

constexpr uint16_t kSonyVid = 0x054C;
constexpr uint16_t kDs4Pids[] = {0x05C4 /* DS4 v1 */, 0x09CC /* DS4 v2 */, 0x0BA0 /* 無線接收器 */};

std::atomic<bool> g_running{true};  // 類似 Java 的 AtomicBoolean / volatile
void onSigint(int) { g_running = false; }

// little-endian 兩個 byte → 有號 16 位元
int16_t le16(const uint8_t* p) { return static_cast<int16_t>(p[0] | (p[1] << 8)); }

// 解碼後的狀態。struct 預設成員是 public，就是個純資料 class（像 Java record）
struct Ds4State {
    uint8_t lx, ly, rx, ry;  // 0..255，128 置中
    uint8_t l2, r2;          // 板機類比值 0..255
    uint8_t dpad;            // 0=上 1=右上 2=右 ... 7=左上, 8=放開
    bool square, cross, circle, triangle;
    bool l1, r1, l2btn, r2btn, share, options, l3, r3, ps, touchClick;
    uint8_t counter;  // 每份 report 遞增（6 bits）
    bool hasExtended = false;
    int16_t gyro[3], accel[3];
    uint8_t battery;  // 0..10 (USB 上會到 11)
    bool cable;
    struct Touch {
        bool active;
        uint8_t id;
        uint16_t x, y;  // x: 0..1919, y: 0..942
    } touch[2];
};

// d 指向「report ID 之後」的資料；USB report 0x01 與藍牙 0x11（跳過 2 byte 後）的格式相同。
// 下面的 index = DS4 文件中的 byte offset 減 1（因為我們已經跳過 report ID）。
Ds4State decode(const uint8_t* d, int len) {
    Ds4State s{};  // {} = 全部清零（C++ 區域變數預設是垃圾值，不像 Java 有預設 0）
    s.lx = d[0];
    s.ly = d[1];
    s.rx = d[2];
    s.ry = d[3];

    // byte 4：低 4 bits = 方向鍵，高 4 bits = 四個面按鈕（位元旗標）
    s.dpad = d[4] & 0x0F;
    s.square = d[4] & 0x10;
    s.cross = d[4] & 0x20;
    s.circle = d[4] & 0x40;
    s.triangle = d[4] & 0x80;

    s.l1 = d[5] & 0x01;
    s.r1 = d[5] & 0x02;
    s.l2btn = d[5] & 0x04;
    s.r2btn = d[5] & 0x08;
    s.share = d[5] & 0x10;
    s.options = d[5] & 0x20;
    s.l3 = d[5] & 0x40;
    s.r3 = d[5] & 0x80;

    s.ps = d[6] & 0x01;
    s.touchClick = d[6] & 0x02;
    s.counter = d[6] >> 2;

    s.l2 = d[7];
    s.r2 = d[8];

    // 藍牙預設的精簡 report 只有到這裡；完整 report 才有感測器與觸控
    if (len < 42) return s;
    s.hasExtended = true;
    // d[9..10] timestamp, d[11] 溫度
    for (int i = 0; i < 3; ++i) {
        s.gyro[i] = le16(d + 12 + i * 2);
        s.accel[i] = le16(d + 18 + i * 2);
    }
    s.battery = d[29] & 0x0F;
    s.cable = d[29] & 0x10;

    // 觸控點：每點 4 bytes。bit7=1 代表「沒有」手指（反邏輯！）；座標是 12-bit 打包在 3 個 byte 裡
    for (int i = 0; i < 2; ++i) {
        const uint8_t* t = d + 34 + i * 4;
        s.touch[i].active = !(t[0] & 0x80);
        s.touch[i].id = t[0] & 0x7F;
        s.touch[i].x = t[1] | ((t[2] & 0x0F) << 8);
        s.touch[i].y = (t[2] >> 4) | (t[3] << 4);
    }
    return s;
}

const char* dpadName(uint8_t v) {
    static const char* names[] = {"↑", "↗", "→", "↘", "↓", "↙", "←", "↖", "·"};
    return v <= 8 ? names[v] : "?";
}

void print(const uint8_t* buf, int n, const Ds4State& s) {
    std::printf("\x1b[H\x1b[J");  // ANSI：游標回左上 + 清除畫面
    std::printf("Raw report (%d bytes):\n", n);
    for (int i = 0; i < n; ++i) std::printf("%02X%c", buf[i], (i % 16 == 15) ? '\n' : ' ');
    std::printf("\n\n");

    std::printf("左搖桿 (%3u,%3u)  右搖桿 (%3u,%3u)  L2=%3u R2=%3u  D-pad=%s  counter=%2u\n", s.lx, s.ly, s.rx,
                s.ry, s.l2, s.r2, dpadName(s.dpad), s.counter);
    auto b = [](bool on, const char* name) { std::printf("%s ", on ? name : "  ."); };  // lambda ≈ Java lambda
    b(s.square, "□");
    b(s.cross, "×");
    b(s.circle, "○");
    b(s.triangle, "△");
    b(s.l1, "L1");
    b(s.r1, "R1");
    b(s.l2btn, "L2");
    b(s.r2btn, "R2");
    b(s.l3, "L3");
    b(s.r3, "R3");
    b(s.share, "SHARE");
    b(s.options, "OPT");
    b(s.ps, "PS");
    b(s.touchClick, "PAD");
    std::printf("\n");

    if (!s.hasExtended) {
        std::printf("(精簡 report：沒有感測器/觸控資料，藍牙常見)\n");
        return;
    }
    std::printf("Gyro  %6d %6d %6d\n", s.gyro[0], s.gyro[1], s.gyro[2]);
    std::printf("Accel %6d %6d %6d\n", s.accel[0], s.accel[1], s.accel[2]);
    std::printf("電量 %u  %s\n", s.battery, s.cable ? "(插線)" : "");
    for (int i = 0; i < 2; ++i) {
        if (s.touch[i].active)
            std::printf("觸控 #%d id=%3u (%4u, %3u)\n", i, s.touch[i].id, s.touch[i].x, s.touch[i].y);
        else
            std::printf("觸控 #%d -\n", i);
    }
}

}  // namespace

int main() {
    std::signal(SIGINT, onSigint);

    if (hid_init() != 0) {
        std::fprintf(stderr, "hid_init 失敗\n");
        return 1;
    }
#ifdef __APPLE__
    // macOS 上 hidapi 預設「獨佔」開啟裝置；改成共用，SDL/遊戲等其他程式也能同時讀
    hid_darwin_set_open_exclusive(0);
#endif

    hid_device* dev = nullptr;  // nullptr ≈ Java 的 null
    for (uint16_t pid : kDs4Pids) {
        dev = hid_open(kSonyVid, pid, nullptr);
        if (dev) {
            std::printf("已開啟 DS4 PID=%04X\n", pid);
            break;
        }
    }
    if (!dev) {
        std::fprintf(stderr, "找不到 DS4（VID 054C）。請確認已用 USB 或藍牙連線。\n");
        hid_exit();
        return 1;
    }

    // 藍牙時，讀一次 feature report 0x05 會讓 DS4 切換成完整的 0x11 report（含感測器/觸控）
    uint8_t feat[64] = {0x05};
    hid_get_feature_report(dev, feat, sizeof feat);  // USB 上沒影響，失敗也無所謂

    uint8_t buf[128];
    unsigned reports = 0;
    while (g_running) {
        // 最多等 200ms；回傳讀到的 byte 數，0 = timeout，-1 = 錯誤（例如拔線）
        int n = hid_read_timeout(dev, buf, sizeof buf, 200);
        if (n < 0) {
            std::fprintf(stderr, "\n讀取錯誤：%ls\n", hid_error(dev));
            break;
        }
        if (n == 0) continue;

        const uint8_t* data;
        int len;
        if (buf[0] == 0x01) {  // USB（或藍牙精簡）
            data = buf + 1;
            len = n - 1;
        } else if (buf[0] == 0x11 && n > 3) {  // 藍牙完整 report：多 2 byte 標頭
            data = buf + 3;
            len = n - 3;
        } else {
            continue;  // 其他 report ID 不處理
        }

        // DS4 每秒送 ~250 份 report，每 10 份才重畫一次（約 25 fps）
        if (++reports % 10 == 0) print(buf, n, decode(data, len));
    }

    hid_close(dev);
    hid_exit();
    std::printf("\nbye\n");
    return 0;
}
