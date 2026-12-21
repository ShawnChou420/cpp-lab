// lesson01 / bits.cpp
// 從 bit 和 byte 開始：同一個數字用十進位、二進位、十六進位來看。
//
// 編譯：clang++ -std=c++17 -Wall bits.cpp -o bits      執行：./bits

#include <bitset>   // std::bitset<N>：把數字印成 N 個 0/1
#include <cstdint>  // uint8_t 等「明確寬度」的整數型別
#include <cstdio>
#include <iostream>

int main() {
    // ── 1. 一個 byte = 8 個 bit，能表示 0..255 ──
    std::cout << "十進位  二進位      十六進位\n";
    for (int n : {0, 1, 2, 3, 4, 5, 8, 15, 16, 128, 255}) {
        uint8_t b = n;
        std::cout << std::dec;
        std::printf("%5d   ", n);
        std::cout << std::bitset<8>(b);
        std::printf("    0x%02X\n", b);
    }

    // ── 2. 每種型別佔幾個 byte？（sizeof 回傳 byte 數）──
    std::cout << "\nsizeof(uint8_t)  = " << sizeof(uint8_t) << " byte\n";
    std::cout << "sizeof(uint16_t) = " << sizeof(uint16_t) << " bytes\n";
    std::cout << "sizeof(uint32_t) = " << sizeof(uint32_t) << " bytes\n";
    std::cout << "sizeof(int)      = " << sizeof(int) << " bytes (這台電腦)\n";

    // ── 3. 溢位：255 再 +1 會怎樣？就像里程表從 999 跳回 000 ──
    uint8_t x = 255;
    x = x + 1;
    std::cout << "\nuint8_t 255 + 1 = " << int(x) << "\n";  // int(x)：不然會被當成字元印出

    return 0;
}
