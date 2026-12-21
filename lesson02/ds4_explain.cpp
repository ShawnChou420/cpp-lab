// lesson02 / ds4_explain.cpp（教學版：畫面上直接標註每個 byte 的意思）
// 用 hidapi 直接讀 DualShock 4 的原始 HID input report，印出 hex 並手動解碼。
// 這就是之後在 ESP32 上（USB Host 或 BT HID）要自己做的事：拿到一串 byte → 拆欄位。
//
// Java 對照：
//   - uint8_t buf[64] 就像 byte[64]，但 uint8_t 是「無號」0..255；Java 的 byte 是 -128..127，
//     所以 Java 要寫 (b & 0xFF)，C++ 用 uint8_t 就不用。
//   - 多位元組整數是 little-endian（低位元組在前），Java 要用
//     ByteBuffer.order(ByteOrder.LITTLE_ENDIAN).getShort()，這裡我們手動用位移組合。
//
// 編譯：make ds4_explain      執行：./ds4_explain      結束：Ctrl+C

#include <hidapi.h>
#ifdef __APPLE__
#include <hidapi_darwin.h>
#endif

#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cstring>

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

// ───────────── 以下是教學版的顯示（其他部分和 ds4_raw.cpp 相同）─────────────
// ANSI 顏色碼：終端機看到這些特殊字串會改變文字顏色
const char* const kOn = "\x1b[1;32m";   // 粗體綠：bit 是 1 / 有按
const char* const kDim = "\x1b[2m";     // 灰：bit 是 0 / 沒按
const char* const kHead = "\x1b[1;36m"; // 粗體青：段落標題
const char* const kNote = "\x1b[33m";   // 黃：說明文字
const char* const kRst = "\x1b[0m";     // 恢復預設

// 印一行並清掉該行殘留的舊字（\x1b[K），避免整個畫面閃爍
void ln(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::vprintf(fmt, ap);
    va_end(ap);
    std::printf("\x1b[K\n");
}

// 把一個 byte 印成 "0000 1000"，是 1 的位置用綠色
void bin(uint8_t v) {
    for (int i = 7; i >= 0; --i) {
        int b = (v >> i) & 1;
        std::printf("%s%d%s", b ? kOn : kDim, b, kRst);
        if (i == 4) std::printf(" ");
    }
}

// 一列 8 格的 bit 值，每格寬 5，對齊上面的標籤
void bitCells(uint8_t v, int sepAfterBit) {
    for (int i = 7; i >= 0; --i) {
        int b = (v >> i) & 1;
        std::printf("%s%-5d%s", b ? kOn : kDim, b, kRst);
        if (i == sepAfterBit) std::printf("│  ");
    }
}

const char* yes(bool on) { return on ? "\x1b[1;32m有按\x1b[0m" : "\x1b[2m沒按\x1b[0m"; }

// 蘑菇頭位置條：0 在最左、255 在最右，| 是中間 128
void stickBar(const char* name, int idx, uint8_t v) {
    char bar[24];
    int pos = v * 20 / 255;
    for (int i = 0; i < 21; ++i) bar[i] = (i == 10) ? '|' : '-';
    bar[pos] = 'O';
    bar[21] = '\0';
    int diff = int(v) - 128;
    ln("  d[%d] %-8s 0x%02X = %3u   [%s]  %s", idx, name, v, v, bar,
       (diff > -12 && diff < 12) ? "\x1b[2m(在中間附近，小跳動是雜訊)\x1b[0m" : "\x1b[1;32m← 有推\x1b[0m");
}

void print(const uint8_t* buf, int n, const uint8_t* d, int len, const Ds4State& s, unsigned reports) {
    std::printf("\x1b[H");  // 游標回左上角（不清整個畫面，下面每行自己清，比較不閃）
    ln("%sDS4 教學版即時解碼%s   已收到 %u 份資料（畫面每 10 份更新一次）   Ctrl+C 結束", kHead, kRst, reports);
    ln("");

    // ── 原始資料 ──
    ln("%s① 原始資料（前 10 組 hex）%s  第 1 組是 report ID，從第 2 組開始才是 d[0]", kHead, kRst);
    std::printf("  hex  ");
    for (int i = 0; i < 10 && i < n; ++i) std::printf("%02X    ", buf[i]);
    ln("");
    ln("  位置 ID    d[0]  d[1]  d[2]  d[3]  d[4]  d[5]  d[6]  d[7]  d[8]");
    ln("  內容       左X   左Y   右X   右Y   按鈕  肩膀  PS等  L2    R2");
    ln("");

    // ── 蘑菇頭 ──
    ln("%s② 蘑菇頭：整個 byte 就是一個數字，直接讀%s  %s0=左/上  128=中間  255=右/下%s", kHead, kRst, kNote, kRst);
    stickBar("左蘑菇X", 0, d[0]);
    stickBar("左蘑菇Y", 1, d[1]);
    stickBar("右蘑菇X", 2, d[2]);
    stickBar("右蘑菇Y", 3, d[3]);
    ln("");

    // ── d[4] ──
    std::printf("%s③ d[4] = 0x%02X = ", kHead, d[4]);
    bin(d[4]);
    ln("%s   左 4 格：面按鈕（每格一個）  右 4 格：十字鍵號碼", kRst);
    ln("     bit  7    6    5    4    │  3    2    1    0");
    ln("          △    ○    ×    □    │  [ 十字鍵號碼 0~8  ]");
    std::printf("          ");
    bitCells(d[4], 4);
    ln("");
    ln("     △ & 0x80 → %s   ○ & 0x40 → %s   × & 0x20 → %s   □ & 0x10 → %s", yes(s.triangle), yes(s.circle),
       yes(s.cross), yes(s.square));
    ln("     十字鍵 & 0x0F → %u → %s%s%s   %s(0=↑ 順時針 +1，8=放開)%s", s.dpad, s.dpad == 8 ? kDim : kOn,
       s.dpad == 8 ? "放開" : dpadName(s.dpad), kRst, kNote, kRst);
    ln("");

    // ── d[5] ──
    std::printf("%s④ d[5] = 0x%02X = ", kHead, d[5]);
    bin(d[5]);
    ln("%s   肩膀按鈕 + 功能鍵（每格一個按鈕）", kRst);
    ln("     bit  7    6    5    4    3    2    1    0");
    ln("          R3   L3   OPT  SHR  R2   L2   R1   L1");
    std::printf("          ");
    bitCells(d[5], -1);
    ln("");
    {
        static const char* names[8] = {"L1", "R1", "L2", "R2", "SHARE", "OPTIONS", "L3", "R3"};
        char list[96] = "";
        for (int i = 0; i < 8; ++i)
            if (d[5] & (1 << i)) {
                std::strcat(list, names[i]);
                std::strcat(list, " ");
            }
        ln("     有按的：%s%s%s   %s(遮罩：L1=0x01 R1=0x02 L2=0x04 R2=0x08 SHARE=0x10 OPT=0x20 L3=0x40 R3=0x80)%s",
           kOn, list[0] ? list : "\x1b[2m（全部沒按）", kRst, kNote, kRst);
    }
    ln("");

    // ── d[6] ──
    std::printf("%s⑤ d[6] = 0x%02X = ", kHead, d[6]);
    bin(d[6]);
    ln("%s   左 6 格：計數器（流水號）  右 2 格：觸控板、PS", kRst);
    ln("     bit  7    6    5    4    3    2    │  1     0");
    ln("          [        計數器 6 格       ]  │  觸控  PS");
    ln("     計數器 >> 2 = %2u %s(每份 +1，到 63 繞回 0，所以一直在跳)%s", s.counter, kNote, kRst);
    ln("     觸控板 & 0x02 → %s   PS & 0x01 → %s", yes(s.touchClick), yes(s.ps));
    ln("");

    // ── 板機 ──
    ln("%s⑥ 板機按多深：整個 byte 直接讀%s  %s0=放開  255=按到底%s", kHead, kRst, kNote, kRst);
    ln("  d[7] L2 = %3u    d[8] R2 = %3u", s.l2, s.r2);
    ln("");

    // ── 拼 2 個 byte：<< 和 | ──
    if (s.hasExtended) {
        uint8_t lo = d[20], hi = d[21];                // 加速度 Y：低位在前、高位在後（little-endian）
        uint16_t shifted = uint16_t(hi << 8);          // 高位往左推 8 格，右邊空出 8 格
        uint16_t joined = uint16_t(shifted | lo);      // 用 | 把低位放進空出來的右邊
        int16_t asSigned = int16_t(joined);            // 同樣的 16 個 bit，用「有號」眼鏡讀
        ln("%s⑦ 拼 2 個 byte：加速度 Y = d[20] + d[21]%s  %s一個 byte 只到 255 不夠用，所以拆成 2 個 byte 送%s", kHead,
           kRst, kNote, kRst);
        std::printf("     低位 d[20]            = 0x%02X = ", lo);
        std::printf("%s0000 0000%s ", kDim, kRst);
        bin(lo);
        ln("");
        std::printf("     高位 d[21]            = 0x%02X = ", hi);
        std::printf("%s0000 0000%s ", kDim, kRst);
        bin(hi);
        ln("");
        std::printf("     ① 高位 << 8         = 0x%04X = ", shifted);
        bin(uint8_t(shifted >> 8));
        std::printf(" ");
        bin(uint8_t(shifted));
        ln("   %s← 推到左半邊，右半邊補 0%s", kNote, kRst);
        std::printf("     ② | 低位            = 0x%04X = ", joined);
        bin(uint8_t(joined >> 8));
        std::printf(" ");
        bin(uint8_t(joined));
        ln("   %s← 低位放進右半邊%s", kNote, kRst);
        ln("     ③ 用有號(int16_t)讀 → %s%d%s   %s(最左邊是 1 就是負數；把手把翻面看看正負號怎麼變)%s", kOn, asSigned,
           kRst, kNote, kRst);
        ln("");
    }

    // ── 其他感測器 ──
    if (s.hasExtended) {
        ln("%s⑧ 其他感測器（都用 ⑦ 的方法拼出來）%s  %s放在桌上也會跳：感測器很靈敏%s", kHead, kRst, kNote, kRst);
        ln("  陀螺儀  %6d %6d %6d   %s(轉動手把看看)%s", s.gyro[0], s.gyro[1], s.gyro[2], kNote, kRst);
        ln("  加速度  %6d %6d %6d   %s(傾斜手把看看，靜止時主要在感測重力)%s", s.accel[0], s.accel[1], s.accel[2],
           kNote, kRst);
        std::printf("  電量 d[29] = 0x%02X = ", d[29]);
        bin(d[29]);
        ln("  → 電量 & 0x0F = %u   插線 & 0x10 → %s", s.battery, s.cable ? "插著" : "沒插");
        for (int i = 0; i < 2; ++i) {
            if (s.touch[i].active)
                ln("  觸控板手指 #%d：%s有%s  座標 (%4u, %3u)", i, kOn, kRst, s.touch[i].x, s.touch[i].y);
            else
                ln("  觸控板手指 #%d：%s沒有%s", i, kDim, kRst);
        }
    } else {
        ln("%s⑧ 這份是精簡資料（藍牙常見），沒有感測器與觸控%s", kDim, kRst);
    }
    (void)len;
    std::printf("\x1b[J");  // 清掉畫面下方的殘留
    std::fflush(stdout);
}

}  // namespace

int main() {
    std::signal(SIGINT, onSigint);
    std::printf("\x1b[2J");  // 開始前先清一次畫面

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
        if (++reports % 10 == 0) print(buf, n, data, len, decode(data, len), reports);
    }

    hid_close(dev);
    hid_exit();
    std::printf("\nbye\n");
    return 0;
}
