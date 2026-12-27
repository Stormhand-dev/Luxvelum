#pragma once

#include <windows.h>

#include <cstdint>
#include <vector>

template <typename Shader>
std::vector<uint32_t> TokensOf(Shader* shader)
{
    UINT bytes = 0;
    if (!shader || FAILED(shader->GetFunction(nullptr, &bytes)) || bytes < sizeof(uint32_t))
        return {};
    std::vector<uint32_t> tokens(bytes / sizeof(uint32_t));
    return SUCCEEDED(shader->GetFunction(tokens.data(), &bytes)) ? tokens : std::vector<uint32_t>{};
}

inline uint32_t BytesOf(const std::vector<uint32_t>& tokens)
{
    return static_cast<uint32_t>(tokens.size() * sizeof(uint32_t));
}
