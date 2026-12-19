#pragma once

#include "File/FilePath.h"

#include <string>

#include <json.hpp>

using json = nlohmann::json;

class Project
{
public:
    Project() : Name("Untitled Project") {}
    Project(std::string name) : Name(name) {}

    void LoadFromFile(const FilePath& FilePath);

    void SaveToFile(const FilePath& FilePath);

    std::string Name;
    std::vector<std::string> IncludedLevels;
    FilePath ProjectFilePath;
};