#include "FileLoader.h"

#include "Utils/StringUtils.h"

#include <fstream>
#include <spanstream>
#include <stack>

StaticMesh_ID FileLoader::LoadOBJFileFromData(const ResourceData& data, Renderer& renderer)
{
    std::string line;

    VertexBufferFormat vertFormat({ VertAttribute::Vec3f, VertAttribute::Vec3f, VertAttribute::Vec4f, VertAttribute::Vec2f });
    std::vector<float> vertices;
    std::vector<ElementIndex> indices;

    unsigned int index = 0;

    std::span<const char> dataSpan(reinterpret_cast<const char*>(data.GetData()), data.GetSize());

    std::ispanstream objFile(dataSpan);

    std::vector<Vec3f> vecs;
    std::vector<Vec2f> uvs;
    std::vector<Vec3f> norms;

    while (getline(objFile, line))
    {
        std::vector<std::string> words = StringUtils::Split(line, " ");

        // Empty line, go to the next one
        if (words.size() == 0) continue;

        // Lines starting with # are comments
        if (words[0] == "#") continue;

        if (words[0] == "v")
        {
            Vec3f newVec;
            newVec.x = std::stof(words[1]);
            newVec.y = std::stof(words[2]);
            newVec.z = std::stof(words[3]);
            vecs.push_back(newVec);
        }

        if (words[0] == "vt")
        {
            Vec2f newUv;
            newUv.x = std::stof(words[1]);
            newUv.y = std::stof(words[2]);
            uvs.push_back(newUv);
        }

        if (words[0] == "vn")
        {
            Vec3f newNorm;
            newNorm.x = std::stof(words[1]);
            newNorm.y = std::stof(words[2]);
            newNorm.z = std::stof(words[3]);
            norms.push_back(newNorm);
        }

        if (words[0] == "f")
        {
            std::vector<std::string> LineWords(words.begin() + 1, words.end());

            if (LineWords.size() > 4)
            {
                LineWords = std::vector<std::string>(LineWords.begin(), LineWords.begin() + 4);
            }

            if (LineWords.size() == 4)
            {
                std::vector<std::string> TempLineWords = {
                    LineWords[0], LineWords[1], LineWords[2],
                    LineWords[0], LineWords[2], LineWords[3]
                };
                LineWords = TempLineWords;
            }

            for (int i = (int)LineWords.size() - 1; i >= 0; --i)
            {
                std::vector<std::string> indexes;
                indexes = StringUtils::Split(LineWords[i], "/");

                Vertex newVert;
                newVert.position = vecs[std::stoul(indexes[0]) - 1];
                newVert.uv = uvs[std::stoul(indexes[1]) - 1];
                if (indexes.size() > 2)
                {
                    newVert.normal = norms[std::stoul(indexes[2]) - 1];
                }

                newVert.colour = Vec4f(1.0f, 1.0f, 1.0f, 1.0f);

                vertices.insert(vertices.end(), {
                    newVert.position.x, newVert.position.y, newVert.position.z,
                    newVert.normal.x, newVert.normal.y, newVert.normal.z,
                    newVert.colour.x, newVert.colour.y, newVert.colour.z, newVert.colour.w,
                    newVert.uv.x, newVert.uv.y
                    });

                // TODO(fraser): here there is no indexed rendering (ie. no exploitation of duplicated vertex data in a mesh)
                // Come back to this if there are memory concerns
                indices.push_back(index++);

            }
        }
    }

    return renderer.LoadMesh(vertFormat, vertices, indices);
}


Token GetTokenFromString(std::string str)
{
    if (str == "texture") { return Token::Texture; }
    if (str == "static_mesh") { return Token::Static_Mesh; }
    if (str == "indices") { return Token::Indices; }
    if (str == "end") { return Token::End; }
    if (str == "vert") { return Token::Vertex; }

    return Token::Error;
}

Vertex FileLoader::ProcessVertex(std::vector<std::string> line)
{
    // TODO (Fraser) take another look at this (generalize if we do more similar to this later)
    Vertex newVertex;
    std::vector<float> floats;
    for (int i = 1; i < line.size(); ++i)
    {
        floats.push_back(std::stof(line[i]));
    }
    newVertex.position = Vec3f(floats[0], floats[1], floats[2]);
    newVertex.normal = Vec3f(floats[3], floats[4], floats[5]);
    newVertex.colour = Vec4f(floats[6], floats[7], floats[8], floats[9]);
    newVertex.uv = Vec2f(floats[10], floats[11]);

    return newVertex;

}

std::vector<unsigned int> FileLoader::ProcessIndices(std::vector<std::string> line)
{
    std::vector<unsigned int> indices;

    // We skip index 0, that will be the "indices" token
    for (int i = 1; i < line.size(); i++)
    {
        indices.push_back(std::stoul(line[i]));
    }

    return indices;
}