#pragma once

#include "BehaviourPrototypeManager.h"
#include "GUID.h"
#include "Modules/InputModule.h"
#include "Platform/EnginePlatform.h"
#include "Scene/Scene.h"

#include <unordered_map>
#include <string>

#define DEFINE_BEHAVIOUR(Type) static Behaviour* Type ## _Prototype; \
                               virtual Behaviour* Clone() const { return new Type(*this); }
#define REGISTER_BEHAVIOUR(Type) Behaviour* Type::Type ## _Prototype = BehaviourPrototypeManager::Get()->AddBehaviourPrototype(#Type, new Type()); \

class Camera;
class Model;
class SceneObject;

class Behaviour
{
public:
    Behaviour();
    Behaviour(uGUID SceneObjectID);

    // Returns true if the behaviour can be attached to the given scene object
    // Override this in derived classes to implement custom behaviour attachment rules
    virtual bool ValidOnSceneObject(SceneObject* Object);

    void SetSystemInputState(SystemInputState* InSystemInputState);

    void SetRunningLocally(bool inRunningLocally);
    bool IsRunningLocally();

    void SetCamera(Camera* inCamera);
    Camera* GetCamera();

    virtual Behaviour* Clone() const = 0;

    virtual void Initialize(Scene* Scene) {}
    virtual void Update(Scene* Scene, double DeltaTime) {}

    virtual void DrawInspectorPanel() {}

    std::string BehaviourName;
    uGUID SceneObjectID;

protected:
    SystemInputState* InputState;
    Camera* Cam;
    bool RunningLocally = true;
};

