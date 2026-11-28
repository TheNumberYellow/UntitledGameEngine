#pragma once

#include "Platform\RendererPlatform.h"

#include "Resource/ResourceModule.h"

enum class Token
{
    Texture,
    Static_Mesh,
    Vertex,
    Indices,
    End,
    Error
};

enum class ParseState
{
    Static_Mesh
};

class FileLoader
{
public:
    static StaticMesh_ID LoadOBJFileFromData(const ResourceData& data, Renderer& renderer);
    //static Scene LoadScene(std::string sceneFilePath, Renderer* renderer);

private:

    //static std::pair<unsigned int, Texture_ID> ProcessTexture(std::vector<std::string> line, Renderer* renderer);
    static Vertex ProcessVertex(std::vector<std::string> line);
    static std::vector<unsigned int> ProcessIndices(std::vector<std::string> line);
};

