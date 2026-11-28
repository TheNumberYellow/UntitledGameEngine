#pragma once

#include "Resource/ResourceModule.h"
#include "Camera.h"

#include "Interfaces/Resizeable_i.h"
#include "Math/Geometry.h"
#include "Math/Transform.h"
#include "Platform/RendererPlatform.h"

#include "Graphics/Material.h"
#include "Graphics/Model.h"
#include "Graphics/PointLight.h"
#include "Graphics/DirectionalLight.h"
#include "Graphics/SpotLight.h"
#include "Graphics/Decal.h"

#include <unordered_map>
#include <vector>

typedef std::pair<std::vector<float>, std::vector<ElementIndex>> MeshData;

class GraphicsModule;

namespace he
{
    struct HalfEdgeMesh;
    struct PolygonFace;
}

struct GBuffer
{
    Framebuffer_ID Buffer;

    Texture_ID PositionTex;
    Texture_ID NormalTex;
    Texture_ID AlbedoTex;
    Texture_ID MetallicTex;
    Texture_ID RoughnessTex;
    Texture_ID AOTex;

    Framebuffer_ID SkyBuffer;
    Texture_ID SkyTex;

    Framebuffer_ID LightBuffer;
    Texture_ID LightTex;

    Framebuffer_ID DebugBuffer;
    Texture_ID DebugTex;

    StaticMesh_ID QuadMesh;

    Framebuffer_ID FinalOutput;

    Vec2f Size;
};

enum class Vis
{
    SHADOW_CAST = 1,
    SHADOW_RECV = 2,

};

enum class RenderMode
{
    FULLBRIGHT,
    DEFAULT
};

struct DebugDrawLineInfo
{
    Vec3f a, b;
    Vec4f colour;
    float thickness;
};

struct DebugDrawTriangleInfo
{
    Vec3f a, b, c;
    Vec4f colour;
};

struct TimedDebugDrawLineInfo
{
    TimedDebugDrawLineInfo(DebugDrawLineInfo info, float duration, float startTime) 
        : info(info), duration(duration), startTime(startTime) {}
    DebugDrawLineInfo info;
    float duration;
    float startTime;
};

struct TimedDebugDrawTriangleInfo
{
    TimedDebugDrawTriangleInfo(DebugDrawTriangleInfo info, float duration, float startTime) 
        : info(info), duration(duration), startTime(startTime) {}
    DebugDrawTriangleInfo info;
    float duration;
    float startTime;
};

struct BillboardRenderCommand
{
    Texture_ID m_Texture;
    Vec3f m_Position;
    Vec3f m_Colour = Vec3f(1.0f, 1.0f, 1.0f);
    float m_Size = 1.0f;
};

struct AmbientLightRenderCommand
{
    Vec3f m_Light;
};

struct SkyboxRenderCommand
{
    Cubemap_ID m_Cubemap;
};

struct ProceduralSkyRenderCommand
{
    Colour m_ZenithColour;
    Colour m_HorizonColour;
    Colour m_GroundColour;

    float m_ZenithExponent;
    float m_GroundExponent;

    float m_HorizonFalloff;
};

class GraphicsModule
    : public IResizeable
{
public:
    GraphicsModule(Renderer& renderer);
    ~GraphicsModule();

    void Initialize();

    GBuffer CreateGBuffer(Vec2i Size);
    void DeleteGBuffer(GBuffer& GBuf);

    void AddRenderCommand(StaticMeshRenderCommand Command);
    void AddRenderCommand(BillboardRenderCommand Command);
    void AddRenderCommand(PointLightRenderCommand Command);
    void AddRenderCommand(SpotLightRenderCommand Command);
    void AddRenderCommand(DirectionalLightRenderCommand Command);
    void AddRenderCommand(AmbientLightRenderCommand Command);
    void AddRenderCommand(SkyboxRenderCommand Command);
    void AddRenderCommand(ProceduralSkyRenderCommand Command);

    // Render all submitted render commands into the specified buffer
    //void Render(Framebuffer_ID OutBuffer, Camera Cam, DirectionalLight DirLight);

    void Render(GBuffer Buffer, Camera Cam);

    Shader_ID CreateShader(std::string vertShaderSource, std::string fragShaderSource);

    Framebuffer_ID CreateFBuffer(Vec2i size, FBufferFormat format = FBufferFormat::COLOUR);
    void DeleteFBuffer(Framebuffer_ID Buffer);

    void AttachTextureToFBuffer(Texture texture, Framebuffer_ID fBufferID);
    
    Texture_ID CreateTexture(Vec2i size);
    Texture_ID LoadTexture(const ResourceData& data, TextureMode minFilter = TextureMode::LINEAR, TextureMode magFilter = TextureMode::LINEAR);
    Texture* LoadTextureAsync(ResourceData* data, FilePath path);

    void DeleteTexture(Texture_ID texID);

    StaticMesh_ID LoadMesh(const ResourceData& data);

    void SetActiveFrameBuffer(Framebuffer_ID fBufferID, bool clearBuffer = true);
    void SetActiveCubemapFace(Cubemap_ID fBufferID, int faceIndex, bool clearBuffer = true);
    void ResizeFrameBuffer(Framebuffer_ID fBufferID, Vec2i size);
    void ResizeGBuffer(GBuffer& Buffer, Vec2i Size);
    void ResetFrameBuffer();

    Material CreateMaterial(Texture* AlbedoMap, Texture* NormalMap, Texture* RoughnessMap, Texture* MetallicMap, Texture* AOMap);
    Material CreateMaterial(Texture* AlbedoMap, Texture* NormalMap, Texture* RoughnessMap, Texture* MetallicMap);
    Material CreateMaterial(Texture* AlbedoMap, Texture* NormalMap, Texture* RoughnessMap);
    Material CreateMaterial(Texture* AlbedoMap, Texture* NormalMap);
    Material CreateMaterial(Texture* AlbedoMap);

    Model CreateModel(StaticMesh inStaticMesh, Material inMaterial);

    Model CloneModel(const Model& original);

    Model LoadModel(std::vector<float>& BufferData, std::vector<unsigned int>& IndexData, Material Mat);

    //TODO(fraser) Going to want something that's not a model for level geometry like this, something that can be edited easily (and which doesn't need use a transform matrix)
    Model CreateBoxModel(AABB box);
    Model CreateBoxModel(AABB box, Material texture);

    void UpdateHEMeshModel(Scene* inScene, he::HalfEdgeMesh* mesh);

    std::vector<he::PolygonFace> GetPolygonsInsideDecalProjectionCube(Decal& decal, he::HalfEdgeMesh* mesh);
    void UpdateDecalRepModel(Decal* decal, Scene* inScene);

    Model CreatePlaneModel(Scene* inScene, Vec2f min, Vec2f max, float elevation = 0.0f, int subsections = 1);
    Model CreatePlaneModel(Scene* inScene, Vec2f min, Vec2f max, Material material, float elevation = 0.0f, int subsections = 1);

    void RecalculateTerrainModelNormals(Model& model);

    void Draw(Model& model);

    void SetCamera(Camera* camera);

    void SetDirectionalLight(DirectionalLight dirLight);

    StaticMesh CreateStaticMesh(std::vector<float>& BufferData, std::vector<unsigned int>& IndexData);

    std::vector<float> GetModelVertexBuffer(Model& model);
    std::vector<unsigned int> GetModelIndexBuffer(Model& model);

    // todo(Fraser): these two should not be called from client code (only the engine)
    // look up a better way to do this
    void OnFrameStart();
    void OnFrameEnd();

    void InitializeDebugDraw();
    void InitializeDebugDraw(Framebuffer_ID fBuffer);
    
    void DebugDrawLine(Vec3f a, Vec3f b, float duration = 0.0f, Vec3f colour = Vec3f(1.0f, 1.0f, 1.0f), float thickness = 0.03f);
    void DebugDrawLine(LineSegment line, float duration = 0.0f, Vec3f colour = Vec3f(1.0f, 1.0f, 1.0f), float thickness = 0.03f);
    
    // Extremely slow, basically never use this
    void DebugDrawModelMesh(Model model, float duration = 0.0f, Vec3f colour = Vec3f(1.0f, 1.0f, 1.0f));
    void DebugDrawAABB(AABB box, float duration = 0.0f, Vec3f colour = Vec3f(1.0f, 1.0f, 1.0f), Mat4x4f transform = Mat4x4f());
    void DebugDrawPoint(Vec3f p, float duration = 0.0f, Vec3f colour = Vec3f(1.0f, 1.0f, 1.0f));
    void DebugDrawSphere(Vec3f p, float radius = 1.0f, float duration = 0.0f, Vec3f colour = Vec3f(1.0f, 1.0f, 1.0f));
    void DebugDrawArrow(Vec3f a, Vec3f b, float duration = 0.0f, Vec3f colour = Vec3f(1.0f, 1.0f, 1.0f));
    void DebugDrawCylinder(Vec3f base, Vec3f tip, float radius, int numSegments, float duration = 0.0f, Vec3f colour = Vec3f(1.0f, 1.0f, 1.0f));
    void DebugDrawFrustum(Vec3f pos, Vec3f forward, Vec3f up, float fov, float aspectRatio, float nearPlane, float farPlane, float duration = 0.0f, Vec3f colour = Vec3f(1.0f, 1.0f, 1.0f));
    void DebugDrawCone(Vec3f base, Vec3f tip, float baseRadius, int numSegments, float duration = 0.0f, Vec3f colour = Vec3f(1.0f, 1.0f, 1.0f));

    void DebugDrawTriangle(Vec3f a, Vec3f b, Vec3f c, float duration = 0.0f, Vec4f colour = Vec4f(1.0f, 1.0f, 1.0f, 1.0f));

    void DebugDrawPlane(Vec3f pointOnPlane, Vec3f planeNormal, float planeSize = 1.0f, float duration = 0.0f, Vec3f colour = Vec3f(1.0f, 1.0f, 1.0f));
    void DebugDrawPlane(Plane plane, float planeSize = 1.0f, float duration = 0.0f, Vec3f colour = Vec3f(1.0f, 1.0f, 1.0f));

    Vec2i GetViewportSize();

    void SetRenderMode(RenderMode mode);

    // Inherited via IResizeable
    virtual void Resize(Vec2i newSize) override;

    static GraphicsModule* Get() { return s_Instance; }

    //TEMP: public
    Renderer& m_Renderer;
    Camera* m_Camera;
private:

    bool m_CameraMatrixSetThisFrame;

public:
    Shader_ID m_UnlitShader;
    Shader_ID m_TexturedMeshShader;
    Shader_ID m_DirShadowShader;
    Shader_ID m_PointShadowShader;
    Shader_ID m_SpotShadowShader;
private:
    Shader_ID m_SkyboxShader;
    Shader_ID m_ProceduralSkyShader;
    Shader_ID m_DebugLineShader;
    Shader_ID m_UIShader;

    Texture m_DefaultNormalMap;
    Texture m_DefaultMetallicMap;
    Texture m_DefaultRoughnessMap;
    Texture m_DefaultAOMap;
    Texture m_DefaultHeightMap;

    // Temp public
public:
    Material m_DebugMaterial;

private:

    Material m_TestMaterial;

    VertexBufferFormat m_TexturedMeshFormat;

    //TODO(Fraser): this should likely be moved to some sort of "Scene" and cubemaps should have a more generic interface in the graphics module
    Cubemap_ID m_SkyboxCubemap;
    StaticMesh_ID m_SkyboxMesh;
    
    bool m_IsSkyboxSet;

    RenderMode m_RenderMode;

    Framebuffer_ID m_ActiveFrameBuffer;

    bool m_IsDebugDrawInitialized;
    bool m_IsDebugDrawAttachedToFBuffer;
    Framebuffer_ID m_DebugFBuffer;

    void DrawDebugDrawMesh(Camera cam);

    MeshData GetVertexDataForQuad();
    MeshData GetVertexDataFor3DQuad();

    std::vector<DebugDrawLineInfo> m_DebugLineInfos;
    std::vector<DebugDrawTriangleInfo> m_DebugTriangleInfos;

    std::vector<TimedDebugDrawLineInfo> m_TimedDebugLineInfos;
    std::vector<TimedDebugDrawTriangleInfo> m_TimedDebugTriangleInfos;    

    VertexBufferFormat m_DebugVertFormat;
    StaticMesh_ID m_DebugDrawMesh;

    StaticMesh_ID m_BillboardQuadMesh;

    Framebuffer_ID m_ShadowBuffer;
    Framebuffer_ID m_SpotLightShadowBuffer;
    Cubemap_ID m_PointLightShadowCubemap;

    Camera m_ShadowCamera;
    Shader_ID m_PosShader;
    Shader_ID m_NormalsShader;
    Shader_ID m_AlbedoShader;

    std::vector<StaticMeshRenderCommand> m_StaticMeshRenderCommands;
    std::vector<BillboardRenderCommand> m_BillboardRenderCommands;
    std::vector<PointLightRenderCommand> m_PointLightRenderCommands;
    std::vector<SpotLightRenderCommand> m_SpotLightRenderCommands;
    std::vector<DirectionalLightRenderCommand> m_DirectionalLightRenderCommands;
    std::vector<AmbientLightRenderCommand> m_AmbientLightRenderCommands;
    std::vector<SkyboxRenderCommand> m_SkyboxRenderCommands;
    std::vector<ProceduralSkyRenderCommand> m_ProceduralSkyRenderCommands;

    // Deferred rendering meshes
    StaticMesh m_UnitSphereMesh;
    StaticMesh m_UnitCubeMesh;

    // GBuffer stuff
    Shader_ID m_GBufferShader;
    Shader_ID m_GBufferOldLightingShader;
    Shader_ID m_GBufferSkyShader;
    Shader_ID m_GBufferDebugShader;

    Shader_ID m_GBufferDirectionalLightShader;
    Shader_ID m_GBufferPointLightShader;
    Shader_ID m_GBufferPointLightShaderWithShadow;
    Shader_ID m_GBufferSpotLightShaderWithShadow;

    Shader_ID m_GBufferCombinerShader;

    // todo(Fraser): move this to some GUI module?
    Mat4x4f m_OrthoProjection;

    static GraphicsModule* s_Instance;
};