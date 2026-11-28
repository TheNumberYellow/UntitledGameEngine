#pragma once

#include <string>
#include <unordered_map>

#include "Resource.h"
#include "Graphics/HotspotTexture.h"
#include "Platform/RendererPlatform.h"
#include "File/FilePath.h"

class GraphicsModule;
struct ResourceData;

// Move this to util file
template<typename T>
bool ReadValue(
    std::span<const std::byte> data,
    size_t& offset,
    T& outValue)
{
    if (offset > data.size() ||
        sizeof(T) > data.size() - offset)
    {
        return false;
    }

    std::memcpy(
        &outValue,
        data.data() + offset,
        sizeof(T));

    offset += sizeof(T);

    return true;
}

#pragma pack(push, 1)
struct PackageFileHeader
{
    char identifier[4] = { 'R', 'E', 'S', 'P' };
    uint32_t version = 1;
    uint64_t directoryOffset;
    uint64_t directorySize;
    uint64_t resourceCount;
};
#pragma pack(pop)

#pragma pack(push, 1)
struct ResourceEntry
{
    uint64_t resourceId;

    uint64_t dataOffset;
    uint64_t dataSize;
};
#pragma pack(pop)

class PackageFile
{
public:
    
    void AddResource(FilePath resourcePath);
    void WriteToFile(FilePath packagePath);

private:

    std::vector<FilePath> Resources;
};

class IFileLoader
{
public:
    virtual ResourceData LoadFile(const std::string& filePath) = 0;
};

class LooseFileLoader : public IFileLoader
{
public:
    ResourceData LoadFile(const std::string& filePath) override;
};

class PackageFileLoader : public IFileLoader
{
public:
    PackageFileLoader(const std::string& packageFilePath)
        : m_PackageFilePath(packageFilePath)
    {
    }

    ResourceData LoadFile(const std::string& filePath) override;

    void SetPackageFilePath(const std::string& packageFilePath)
    {
        m_PackageFilePath = packageFilePath;
    }
private:

    void Open();
    void Close();

    bool m_IsOpen = false;

    std::string m_PackageFilePath;

    PackageFileHeader m_PackageFileHeader;
    std::vector<ResourceEntry> m_ResourceEntries;
    std::vector<std::byte> m_ResourceData;
};

class Texture : public Resource
{
public:
    
    Texture_ID GetID();

    void SetID(Texture_ID inId);

    friend bool operator<(const Texture& lhs, const Texture& rhs)
    {
        return lhs.Id < rhs.Id;
    }

    friend bool operator==(const Texture& lhs, const Texture& rhs)
    {
        return lhs.Id == rhs.Id;
    }
private:
    Texture_ID Id;
};

class StaticMesh : public Resource
{
public:
    StaticMesh_ID Id;

    friend bool operator<(const StaticMesh& lhs, const StaticMesh& rhs)
    {
        return lhs.Id < rhs.Id;
    }

    friend bool operator==(const StaticMesh& lhs, const StaticMesh& rhs)
    {
        return lhs.Id == rhs.Id;
    }
};

// TODO: This should also handle asset unloading and lifecycle management, but for now it just loads assets
class ResourceModule
{
public:
    ResourceModule(IFileLoader* InFileLoader);

    void SetGraphicsModule(GraphicsModule* InGraphicsModule);

    static ResourceModule* Get();
    
    ResourceData LoadFile(const std::string& filePath);

    void LoadAsset(std::string Path);
    void LoadAsset(FilePath Path);

    Texture* LoadTexture(FilePath Path, bool LazyLoad = false);
    StaticMesh* LoadStaticMesh(FilePath Path);
    HotspotTexture* LoadHotspotTexture(FilePath Path);

    Texture_ID DefaultTexture;

    std::vector<FilePath> GetEngineRequiredAssets();

    void AddToEngineRequiredAssets(FilePath Path);
    void AddToEngineRequiredAssets(std::initializer_list<FilePath> Paths);

private:

    ResourceModule() = default;

    std::unordered_map<std::string, Texture*> m_LoadedTextures;
    std::unordered_map<std::string, StaticMesh> m_LoadedStaticMeshes;
    std::unordered_map<std::string, HotspotTexture> m_LoadedHotspotTextures;

    std::vector<FilePath> m_EngineRequiredAssets;

    GraphicsModule* m_GraphicsModule;

    IFileLoader* m_FileLoader = nullptr;

    static ResourceModule* s_Instance;
};

