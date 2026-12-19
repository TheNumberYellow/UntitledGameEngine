#include "ResourceModule.h"

#include <cstring>
#include <fstream>

#include "Modules/GraphicsModule.h"
#include "Resource/ResourceData.h"
#include "Utils/Hash.h"

ResourceModule* ResourceModule::s_Instance = nullptr;

void PackageFile::AddResource(FilePath resourcePath)
{
    if (std::find(Resources.begin(), Resources.end(), resourcePath) != Resources.end())
    {
        Engine::DEBUGPrintf("Resource {} already added to package file.\n", resourcePath.GetRelativePath());
        return;
    }
    Resources.push_back(resourcePath);
}

void PackageFile::WriteToFile(FilePath packagePath)
{
    ResourceModule* resourceModule = ResourceModule::Get();

    PackageFileHeader header;
    
    header.directoryOffset = sizeof(PackageFileHeader);
    header.directorySize = Resources.size() * sizeof(ResourceEntry);
    header.resourceCount = Resources.size();

    uint64_t dataOffset = header.directoryOffset + header.directorySize;

    uint64_t currentOffset = 0;

    std::vector<ResourceEntry> entries;
    std::vector<ResourceData> datas;

    for (FilePath& resourceFile : Resources)
    {
        ResourceData data = resourceModule->LoadFile(resourceFile.GetRelativePath());

        datas.push_back(data);

        ResourceEntry newEntry;
        
        std::string relPath = resourceFile.GetRelativePath();

        int64_t hash = Hash::Hash_Value(relPath);

        Engine::DEBUGPrintf("Hashing {}\n as {}", relPath, hash);

        newEntry.resourceId = hash;
        newEntry.dataOffset = currentOffset;
        newEntry.dataSize = data.GetSize();

        entries.push_back(newEntry);

        currentOffset += data.GetSize();
    }

    std::ofstream outFile(packagePath.GetRelativePath(), std::ios::binary);

    if (!outFile.is_open())
    {
        Engine::FatalError("Could not open package file for writing");
        return;
    }

    outFile.write(reinterpret_cast<const char*>(&header), sizeof(header));

    for (ResourceEntry& entry : entries)
    {
        outFile.write(reinterpret_cast<const char*>(&entry), sizeof(entry));
    }

    for (ResourceData& data : datas)
    {
        outFile.write(reinterpret_cast<const char*>(data.GetData()), data.GetSize());
    }

    outFile.close();
}

ResourceData LooseFileLoader::LoadFile(const std::string& filePath)
{
    ResourceData resourceData;

    std::ifstream file(filePath, std::ios::binary | std::ios::ate);

    if (!file.is_open())
    {
        Engine::FatalError("Failed to open file: " + filePath);
        return resourceData;
    }

    std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);

    resourceData.Data.resize(size);

    if (!file.read(reinterpret_cast<char*>(resourceData.Data.data()), size))
    {
        Engine::FatalError("Failed to read file: " + filePath);
        return resourceData;
    }

    return resourceData;
}

ResourceData PackageFileLoader::LoadFile(const std::string& filePath)
{
    ResourceData resourceData;

    if (!m_IsOpen)
    {
        Open();
    }

    int64_t resourceNameHash = Hash::Hash_Value(filePath);

    Engine::DEBUGPrintf("Searching for string {} \n with hash {}", filePath, resourceNameHash);

    int foundIndex = -1;

    // Loop through resource entries to find resource id
    for (int i = 0; i < m_ResourceEntries.size(); ++i)
    {
        if (m_ResourceEntries[i].resourceId == resourceNameHash)
        {
            foundIndex = i;
            break;
        }
    }

    if (foundIndex == -1)
    {
        Engine::FatalError("Could not find resource " + filePath + " in package file.");
        return resourceData;
    }

    uint64_t offset = m_ResourceEntries[foundIndex].dataOffset;
    uint64_t size = m_ResourceEntries[foundIndex].dataSize;

    resourceData.Data.resize(size);

    std::memcpy(resourceData.Data.data(), m_ResourceData.data() + offset, size);

    return resourceData;
}

void PackageFileLoader::Open()
{
    Close();

    std::ifstream packageFile(m_PackageFilePath, std::ios::binary | std::ios::ate);

    if (!packageFile.is_open())
    {
        Engine::FatalError("Could not open package file " + m_PackageFilePath);
        return;
    }

    const std::streamsize fileSize = packageFile.tellg();

    if (fileSize <= 0)
    {
        Engine::FatalError("Package file " + m_PackageFilePath + " is empty");
        return;
    }

    std::vector<std::byte> fileContents;

    fileContents.resize(
        static_cast<size_t>(fileSize));

    packageFile.seekg(0, std::ios::beg);

    if (!packageFile.read(
        reinterpret_cast<char*>(fileContents.data()),
        fileSize))
    {
        Close();
    }

    size_t currentFilePos = 0;

    // Read header
    assert(fileContents.size() > sizeof(PackageFileHeader));

    std::memcpy(&m_PackageFileHeader, fileContents.data(), sizeof(PackageFileHeader));

    if (std::memcmp(m_PackageFileHeader.identifier, "RESP", 4) != 0)
    {
        Engine::FatalError("Package file malformed.");
    }

    currentFilePos += sizeof(PackageFileHeader);

    uint64_t dirOffset = m_PackageFileHeader.directoryOffset;
    uint64_t dirSize = m_PackageFileHeader.directorySize;
    uint64_t numResourceEntries = m_PackageFileHeader.resourceCount;

    m_ResourceEntries.resize(numResourceEntries);

    std::memcpy(m_ResourceEntries.data(), fileContents.data() + dirOffset, dirSize);

    uint64_t dataOffset = dirOffset + dirSize;
    uint64_t dataSize = fileContents.size() - dataOffset;

    m_ResourceData.resize(dataSize);

    std::memcpy(m_ResourceData.data(), fileContents.data() + dataOffset, dataSize);

    packageFile.close();
}

void PackageFileLoader::Close()
{
    m_PackageFileHeader = {};
    m_ResourceEntries.clear();
    m_ResourceData.clear();
}

Texture_ID Texture::GetID()
{
    if (Loaded)
    {
        return Id;
    }
    else
    {
        return ResourceModule::Get()->DefaultTexture;
    }
}

void Texture::SetID(Texture_ID inId)
{
    Id = inId;
}

ResourceModule::ResourceModule(IFileLoader* InFileLoader)
    : m_FileLoader(InFileLoader)
{
    s_Instance = this;
}

void ResourceModule::SetGraphicsModule(GraphicsModule* InGraphicsModule)
{
    m_GraphicsModule = InGraphicsModule;
    
    ResourceData defaultTextureData = m_FileLoader->LoadFile("Assets/textures/DefaultTexture.png");
    AddToEngineRequiredAssets("Assets/textures/DefaultTexture.png");
    DefaultTexture = m_GraphicsModule->LoadTexture(defaultTextureData, TextureMode::NEAREST, TextureMode::NEAREST);
}

ResourceModule* ResourceModule::Get()
{
    return s_Instance;
}

ResourceData ResourceModule::LoadFile(const std::string& filePath)
{
    return m_FileLoader->LoadFile(filePath);
}

void ResourceModule::LoadAsset(std::string Path)
{
    LoadAsset(FilePath(Path));
}

void ResourceModule::LoadAsset(FilePath Path)
{
    std::string Ext = Path.GetExt();

}

Texture* ResourceModule::LoadTexture(FilePath Path, bool LazyLoad)
{
    auto it = m_LoadedTextures.find(Path.GetRelativePath());
    if (it != m_LoadedTextures.end())
    {
        return it->second;
    }
    if (LazyLoad)
    {
        ResourceData* data = new ResourceData(m_FileLoader->LoadFile(Path.GetRelativePath()));
        m_LoadedTextures[Path.GetRelativePath()] = m_GraphicsModule->LoadTextureAsync(data, Path);
    }
    else
    {        
        ResourceData data = m_FileLoader->LoadFile(Path.GetRelativePath());

        Texture_ID texID = m_GraphicsModule->LoadTexture(data);

        Texture* newTextureResource = new Texture();

        newTextureResource->SetID(texID);
        newTextureResource->Loaded = true;
        newTextureResource->LoadedFromFile = true;
        newTextureResource->Path = Path;

        m_LoadedTextures[Path.GetRelativePath()] = newTextureResource;
    }
    
    return m_LoadedTextures[Path.GetRelativePath()];
}

StaticMesh* ResourceModule::LoadStaticMesh(FilePath Path)
{
    auto it = m_LoadedStaticMeshes.find(Path.GetRelativePath());
    if (it != m_LoadedStaticMeshes.end())
    {
        return &it->second;
    }
    
    ResourceData data = m_FileLoader->LoadFile(Path.GetRelativePath());
    
    StaticMesh_ID meshID = m_GraphicsModule->LoadMesh(data);
    
    StaticMesh newMeshResource;

    newMeshResource.Id = meshID;
    newMeshResource.Loaded = true;
    newMeshResource.LoadedFromFile = true;
    newMeshResource.Path = Path;

    m_LoadedStaticMeshes[Path.GetRelativePath()] = newMeshResource;

    return &m_LoadedStaticMeshes[Path.GetRelativePath()];
}

HotspotTexture* ResourceModule::LoadHotspotTexture(FilePath Path)
{
    auto it = m_LoadedHotspotTextures.find(Path.GetRelativePath());
    if (it != m_LoadedHotspotTextures.end())
    {
        return &it->second;
    }
    m_LoadedHotspotTextures[Path.GetRelativePath()] = HotspotTexture();
    m_LoadedHotspotTextures[Path.GetRelativePath()].Load(Path.GetRelativePath());
    return &m_LoadedHotspotTextures[Path.GetRelativePath()];
}

std::vector<FilePath> ResourceModule::GetEngineRequiredAssets()
{
    return m_EngineRequiredAssets;
}

void ResourceModule::AddToEngineRequiredAssets(FilePath Path)
{
    m_EngineRequiredAssets.push_back(Path);
}

void ResourceModule::AddToEngineRequiredAssets(std::initializer_list<FilePath> Paths)
{
    for (const auto& Path : Paths)
    {
        m_EngineRequiredAssets.push_back(Path);
    }
}
