#pragma once

#include <vector>
#include <cstdint>

struct ResourceData
{
    std::vector<uint8_t> Data;

    const uint8_t* GetData() const
    {
        return Data.data();
    }

    const size_t GetSize() const
    {
        return Data.size();
    }

    bool IsEmpty() const
    {
        return Data.empty();
    }
};