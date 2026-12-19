#pragma once
#include "speech.h"
#include <string_view>
namespace rt {
enum class Region { China, Singapore, Europe, Standard };
const wchar_t* hostname(Region r);
bool validKey(std::wstring_view key,Region r);
std::string audioBody(const PCM& data);
Result decodeReply(std::string_view data);
Result requestMimo(const PCM& data,std::wstring_view key,Region region);
}