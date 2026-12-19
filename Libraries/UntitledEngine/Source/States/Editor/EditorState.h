#pragma once
#ifdef USE_EDITOR

#include "State/BaseState.h"

#include "HalfEdge/HalfEdge.h"
#include "Entities/Entity.h"
#include "Graphics/HotspotTexture.h"

#include "Project/Project.h"

#include "GameEngine.h"

#include "CursorState.h"
#include <iostream>

class EditorState;

// todo(fraser): move elsewhere?
struct EntityCreateInfo
{

};

enum class SceneObjectActionType
{
    NONE,
    CREATE,
    DELETE,
    MODIFY
};

struct SceneObjectAction
{
    SceneObjectActionType Type = SceneObjectActionType::NONE;
    uGUID ObjectID = 0;

    // Pointer to the object
    // For DELETE, this will be the object that was deleted
    // For CREATE, this will be the object that was created
    // For MODIFY, this will be the pre-modified object (so we can undo the modification)
    SceneObject* Object = nullptr;
};

enum class GameType
{
    SINGLEPLAYER,
    MULTIPLAYER
};

enum class DrawerMode
{
    CONTENT,
    BROWSER
};

enum class TabType
{
    TEXTURE,
    MODEL
};

struct ResourceTab
{
    TabType Type;
    FilePath ResourcePath;
};

class EditorState : public BaseState
{
    //--------------------
    // BaseState Implementation
    //--------------------
public:
    void OnInitialized(ArgsList) override;
    void OnUninitialized() override;
    void OnEnter() override;
    void OnExit() override;
    void Update(double DeltaTime) override;
    void OnResize() override;

    //--------------------
    // Private Member Functions
    //--------------------
private:
    void LoadEditorConfigFile(FilePath EditorConfigPath);
    void SaveEditorConfigFile(FilePath EditorConfigPath);

    void LoadProjectFile(FilePath ProjectFilePath);
    void SaveProjectFile(FilePath ProjectFilePath);

    void UpdateEditor(double DeltaTime);

    void UpdateGame(double DeltaTime);

    Rect GetEditorSceneViewportRect();

    Ray GetMouseRay(Camera& cam, Vec2i mousePosition, Rect viewPort);

    void LoadEditorResources();

    std::vector<Model> LoadModels(GraphicsModule& graphics);

    std::vector<Material> LoadMaterials(GraphicsModule& graphics);
    Material LoadMaterial(std::filesystem::path materialPath);
    std::vector<HotspotTexture> LoadHotspotTextures(GraphicsModule& graphics);

    void ReloadHotspotTextures(GraphicsModule& graphics);

    void MoveCamera(Camera* Camera, float PixelToRadians, double DeltaTime);

    void DrawLevelEditor(GraphicsModule* Graphics, UIModule* UI, double DeltaTime);
    void DrawProjectSettingsEditor();

    void DrawEntityEditor();
    void ClearEntity();
    void SaveEntity(std::string Entityname);
    void LoadEntity(std::string Filename);

    void DrawMaterialEditor();

    void DrawHotSpotMaterialEditor();

    void SaveHotspotTexture(std::string TextureName, HotspotTexture& HotspotTex);
    HotspotTexture LoadHotspotTexture(std::string TextureName);

    void DrawNewTabScreen();

    void DrawEditorUI();

    void DrawTopPanel();
    void DrawToolSettingsPanel();
    void DrawDrawerSettingsPanel();
    void DrawResourcesPanel(Scene& FocusedScene);
    void DrawInspectorPanel();

    void DrawEntityInspectorPanel();

    void DrawResourceTab(ResourceTab& Tab);

    //--------------------
    // Private member variables
    //--------------------
private:
    friend class CursorState;
    CursorState Cursor;

    Scene EditorScene;
    Camera ViewportCamera;
    Camera ModelCamera;

    bool CursorLocked = false;

    std::vector<float> RandomSizes;
    std::vector<Vec3f> RandomColours;

    DrawerMode Drawer = DrawerMode::CONTENT;

    std::string CurrentLevelName = "Untitled_Level";

    Project CurrentProject;

    GameType CurrentGameType = GameType::SINGLEPLAYER;
    
    std::vector<std::string> CustomGameStateNames;
    int CurrentCustomStateIndex = 0;
    bool UsingCustomGameState = false;

    json EditorConfig;

    //--------------------
    // Editor Textures
    //--------------------
    Texture playButtonTexture;

    Texture genericSelectToolTexture;
    Texture vertexSelectToolTexture;
    Texture edgeSelectToolTexture;
    Texture faceSelectToolTexture;

    Texture boxToolTexture;
    Texture cylinderToolTexture;
    Texture planeToolTexture;
    Texture waterToolTexture;

    Texture translateToolTexture;
    Texture rotateToolTexture;
    Texture scaleToolTexture;

    Texture vertexToolTexture;

    Texture sculptToolTexture;

    Texture gridTexture;
    
    Texture lightEntityTexture;
    Texture directionalLightEntityTexture;
    Texture spotLightEntityTexture;
    Texture cameraEntityTexture;
    Texture brainEntityTexture;
    Texture billboardEntityTexture;
    Texture decalEntityTexture;
    Texture pointEntityTexture;

    Material WhiteMaterial;

    //--------------------
    // Editor Fonts
    //--------------------
    Font DefaultFont;
    Font InspectorFont;

    //--------------------
    // Editor Models
    //--------------------
    Model xAxisArrow;
    Model yAxisArrow;
    Model zAxisArrow;

    Model TranslateBall;

    Model xAxisRing;
    Model yAxisRing;
    Model zAxisRing;

    Model xScaleWidget;
    Model yScaleWidget;
    Model zScaleWidget;

    Model ScaleRing;

    //--------------------
    // Resources loaded from folders
    //--------------------
    std::vector<Material> LoadedMaterials;
    std::vector<Model> LoadedModels;
    std::vector<HotspotTexture> LoadedHotspotTextures;

    //--------------------
    // Editor Frame Buffers (Come back here when I change how framebuffers are used)
    //--------------------
    GBuffer ViewportBuffer;

    Framebuffer_ID WidgetBuffer;

    //--------------------
    // Entity Editor Stuff (maybe want to move this elsewhere for organizational purposes)
    //--------------------
    Camera EntityCamera;
    Vec3f EntityCamCenterPoint = Vec3f(0.0f, 0.0f, 0.0f);
    float EntityCamDistance = 4.0f;
    float EntityCamXAxis = 0.0f;
    float EntityCamYAxis = 0.0f;

    bool EntityCamMoving = false;

    bool LightEnabled = true;
    bool UseStaticLight = false;

    Scene EntityEditorScene;
    Entity CurrentEntity;

    //--------------------
    // Material Editor Stuff (maybe want to move this elsewhere for organizational purposes)
    //--------------------
    Camera MaterialPreviewCamera;
    Vec3f MaterialPreviewCamCenterPoint = Vec3f(0.0f, 0.0f, 0.0f);
    float MaterialPreviewCamDistance = 4.0f;
    float MaterialPreviewCamXAxis = 0.0f;
    float MaterialPreviewCamYAxis = 0.0f;

    //--------------------
    // Hotspot Material Editor Stuff
    //--------------------
    //Material* SelectedHotspotMaterial = nullptr;
    //std::vector<Rect> HotspotRects;
    bool HasSelectedMaterial = false;
    int SelectedHotspotRectIndex = -1;
    bool DraggingNewHotspotRect = false;
    Vec2f NewHotspotRectStartPos = Vec2f(0.0f, 0.0f);
    Rect NewHotspotRect = Rect(Vec2f(0.0f, 0.0f), Vec2f(0.0f, 0.0f));
    HotspotTexture CurrentHotspotTexture;
    float HotspotTextureZoom = 1.0f;
    Vec2f HotspotTextureOffset = Vec2f(0.0f);

    std::vector<int> HotspotPixelSnaps =
    {
        1,
        2,
        4,
        8,
        16
    };
    size_t SelectedHotspotPixelSnapIndex = 4;
    int HotspotPixelSnap = HotspotPixelSnaps[SelectedHotspotPixelSnapIndex];

    //--------------------
    // Resource Tab Stuff
    //--------------------
    std::vector<ResourceTab> ResourceTabs;

    //--------------------
    // Constants
    //--------------------
    const Vec3f c_NiceBlue = Vec3f(0.0f, 150.f / 255.f, 255.f / 255.f);
    const Vec3f c_NiceLighterBlue = Vec3f(40.f / 255.f, 190.f / 255.f, 255.f / 255.f);
    const Vec3f c_NicePurple = Vec3f(207.f / 255.f, 159.f / 255.f, 255.f / 255.f);
    const Vec3f c_NicePink = Vec3f(248.f / 255.f, 131.f / 255.f, 121.f / 255.f);
    const Vec3f c_NiceRed = Vec3f(238.f / 255.f, 75.f / 255.f, 43.f / 255.f);
    const Vec3f c_NiceBrightBlue = Vec3f(125.f / 255.f, 249.f / 255.f, 255.f / 255.f);
    const Vec3f c_NiceGreen = Vec3f(11.f / 255.f, 218.f / 255.f, 81.f / 255.f);
    const Vec3f c_NiceBrightGreen = Vec3f(152.f / 255.f, 251.f / 255.f, 152.f / 255.f);
    const Vec3f c_NiceYellow = Vec3f(255.f / 255.f, 191.5f / 255.f, 0.f / 255.f);

    const Colour c_VegasGold = Colour(197.f / 255.f, 179.f / 255.f, 88.f / 255.f);
    const Colour c_LightGoldenRodYellow = Colour(250.f / 255.f, 250.f / 255.f, 210.f / 255.f);
    const Colour c_GoldenYellow = Colour(255.f / 255.f, 223.f / 255.f, 0.0f);
    const Colour c_DarkOrange = Colour(255.f / 255.f, 140.f / 255.f, 0.0f);

    // Test Palette
    const Colour c_Black = MakeColour(21, 21, 21);
    const Colour c_Maroon = MakeColour(169, 29, 58);
    const Colour c_Red = MakeColour(199, 54, 89);
    const Colour c_Grey = MakeColour(238, 238, 238);

    // Another palette
    const Colour c_Navy = MakeColour(1, 32, 78);
    const Colour c_Teal = MakeColour(2, 131, 145);
    const Colour c_Beige = MakeColour(246, 220, 172);
    const Colour c_Orange = MakeColour(254, 174, 111);

    // Another another palette
    const Colour c_RetroGrey = MakeColour(238, 238, 238);
    const Colour c_RetroDarkGrey = MakeColour(104, 109, 118);
    const Colour c_RetroBlack = MakeColour(55, 58, 64);
    const Colour c_RetroOrange = MakeColour(220, 95, 0);
    const Colour c_RetroBlue = MakeColour(38, 54, 139);

    const Colour c_TopButton = c_RetroBlue;
    const Colour c_TopButtonAlt = c_Teal;
    const Colour c_FrameDark = c_RetroBlack;
    const Colour c_FrameLight = c_RetroDarkGrey;
    const Colour c_Button = c_RetroGrey;
    const Colour c_SelectedButton = c_RetroOrange;
    const Colour c_Tab = c_RetroOrange;
    const Colour c_Hierarchy = c_RetroDarkGrey;
    const Colour c_Inspector = c_RetroGrey;
    const Colour c_ResourceButton = c_RetroGrey;

    // TEMP
    int PrevFrameTimeCount = 0;
    double PrevFrameTimeSum = 0.0f;
    int PrevAveFPS = 0;

    Font TestFont;

    Material* lastUsedMaterial = nullptr;
};
#endif