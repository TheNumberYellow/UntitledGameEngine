#pragma once

#include "File/FilePath.h"

class Resource
{
public:
    FilePath Path;
    bool LoadedFromFile = false;
    bool Loaded = false;
};