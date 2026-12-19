#pragma once

#include "GUID.h"

#include <string>
#include <unordered_map>
#include <vector>

class Behaviour;
class Scene;

class BehaviourRegistry
{
public:

    BehaviourRegistry() = default;

    Behaviour* AttachNewBehaviour(std::string BehaviourName, uGUID SceneObjectID);
    Behaviour* CopyAndAttachNewBehaviour(Behaviour* inBehaviour, uGUID SceneObjectID);

    void InitializeSceneObjectBehaviours(uGUID SceneObjectID, Scene* Scene);
    void UpdateSceneObjectBehaviours(uGUID SceneObjectID, Scene* Scene, double DeltaTime);

    Behaviour* GetBehaviourAttachedToSceneObject(uGUID SceneObjectID) const;
    void DrawSceneObjectInspectorPanel(uGUID SceneObjectID);
    std::vector<std::string> GetBehavioursAttachedToSceneObject(uGUID SceneObjectID) const;
    void ClearBehavioursOnSceneObject(uGUID SceneObjectID);

    void ClearAllAttachedBehaviours();

    std::unordered_map<std::string, Behaviour*> GetBehaviours();

private:


    std::unordered_map<uGUID, std::vector<Behaviour*>> m_AttachedBehaviours;
};

