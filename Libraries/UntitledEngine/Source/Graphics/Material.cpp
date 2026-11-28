#include "Material.h"

#include "Resource/ResourceModule.h"


void Material::Save(json& JsonObject)
{
    JsonObject[0] = m_Albedo->Path.GetRelativePath();
    JsonObject[1] = m_Normal->Path.GetRelativePath();
    JsonObject[2] = m_Roughness->Path.GetRelativePath();
    JsonObject[3] = m_Metallic->Path.GetRelativePath();
    JsonObject[4] = m_AO->Path.GetRelativePath();
}

Material Material::Load(json& JsonObject)
{
    std::string albedoPath = JsonObject[0].get<std::string>();
    std::string normalPath = JsonObject[1].get<std::string>();
    std::string roughPath = JsonObject[2].get<std::string>();
    std::string metalPath = JsonObject[3].get<std::string>();
    std::string aoPath = JsonObject[4].get<std::string>();

    if (albedoPath.find("Assets") == std::string::npos) albedoPath = "Assets/" + albedoPath;
    if (normalPath.find("Assets") == std::string::npos) normalPath = "Assets/" + normalPath;
    if (roughPath.find("Assets") == std::string::npos) roughPath = "Assets/" + roughPath;
    if (metalPath.find("Assets") == std::string::npos) metalPath = "Assets/" + metalPath;
    if (aoPath.find("Assets") == std::string::npos) aoPath = "Assets/" + aoPath;

    Texture* Albedo = ResourceModule::Get()->LoadTexture(albedoPath);
    Texture* Normal = ResourceModule::Get()->LoadTexture(normalPath);
    Texture* Roughness = ResourceModule::Get()->LoadTexture(roughPath);
    Texture* Metallic = ResourceModule::Get()->LoadTexture(metalPath);
    Texture* AO = ResourceModule::Get()->LoadTexture(aoPath);
    return Material(Albedo, Normal, Roughness, Metallic, AO);
}

bool operator<(const Material& lhs, const Material& rhs)
{
    size_t lhsTotal = 0;
    size_t rhsTotal = 0;

    lhsTotal = lhs.m_Albedo->GetID() +
        lhs.m_Normal->GetID() +
        lhs.m_Metallic->GetID() +
        lhs.m_Roughness->GetID() +
        lhs.m_AO->GetID();

    rhsTotal = rhs.m_Albedo->GetID() +
        rhs.m_Normal->GetID() +
        rhs.m_Metallic->GetID() +
        rhs.m_Roughness->GetID() +
        rhs.m_AO->GetID();

    return lhsTotal < rhsTotal;
}

bool operator==(const Material& lhs, const Material& rhs)
{
    return lhs.m_Albedo->GetID() == rhs.m_Albedo->GetID()
        && lhs.m_Normal->GetID() == rhs.m_Normal->GetID()
        && lhs.m_Metallic->GetID() == rhs.m_Metallic->GetID()
        && lhs.m_Roughness->GetID() == rhs.m_Roughness->GetID()
        && lhs.m_AO->GetID() == rhs.m_AO->GetID();
}

