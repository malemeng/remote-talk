#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace rt {
using PCM = std::vector<int16_t>;
struct Result {
    std::wstring text, error;
};
Result transcribe(const PCM& mono, bool english);
bool available(bool english);
#ifdef RT_TEST
PCM synth(const std::wstring &text, bool english);
#endif
}