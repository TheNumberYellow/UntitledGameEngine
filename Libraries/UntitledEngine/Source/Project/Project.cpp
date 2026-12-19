#include "Project.h"

#include "Resource/ResourceModule.h"

#include <spanstream>
#include <fstream>

void Project::LoadFromFile(const FilePath& FilePath)
{
    ResourceData projectData = ResourceModule::Get()->LoadFile(FilePath.GetFullPath());

    if (projectData.IsEmpty())
    {
        Engine::Alert("Failed to load project " + FilePath.GetFullPath());
        return;
    }

    std::span<const char> dataSpan(reinterpret_cast<const char*>(projectData.GetData()), projectData.GetSize());

    std::ispanstream File(dataSpan);

    if (!json::accept(File))
    {
        Engine::Alert("Failed to parse project " + FilePath.GetFullPath() + ". Error code: " + strerror(errno));
        return;
    }

    File.clear();
    File.seekg(0, std::ios::beg);

    json ProjectJson = json::parse(File);

    // Populate included levels vector
    IncludedLevels.clear();

    if (!ProjectJson.contains("IncludedLevels") || !ProjectJson["IncludedLevels"].is_array())
    {
        Engine::Alert("Project file " + FilePath.GetFullPath() + " is missing the 'IncludedLevels' array.");
        return;
    }

    for (const auto& LevelPath : ProjectJson["IncludedLevels"])
    {
        IncludedLevels.emplace_back(LevelPath.get<std::string>());
    }

    ProjectFilePath = FilePath;
    Name = FilePath.GetFileNameNoExt();
}

void Project::SaveToFile(const FilePath& FilePath)
{
    json ProjectJson;

    ProjectJson["IncludedLevels"] = json::array();

    for (const auto& LevelPath : IncludedLevels)
    {
        ProjectJson["IncludedLevels"].push_back(LevelPath);
    }

    std::ofstream File(FilePath.GetFullPath());

    if (!File.is_open())
    {
        Engine::Alert("Failed to open project file for writing: " + FilePath.GetFullPath());
        return;
    }

    File << ProjectJson.dump(4); // Pretty print with 4 spaces indentation

    File.close();

}
