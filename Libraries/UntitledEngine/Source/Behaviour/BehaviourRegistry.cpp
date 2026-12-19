#include "BehaviourRegistry.h"

#include "Behaviour.h"

Behaviour* BehaviourRegistry::AttachNewBehaviour(std::string BehaviourName, uGUID SceneObjectID)
{
    Behaviour* prototype = BehaviourPrototypeManager::Get()->GetBehaviourPrototype(BehaviourName);
    if (prototype != nullptr)
    {
        for (auto AttachedBehaviour : m_AttachedBehaviours[SceneObjectID])
        {
            if (AttachedBehaviour->BehaviourName == BehaviourName)
            {
                Engine::Alert(BehaviourName + " already exists on model.");
            }
        }

        Behaviour* NewBehaviour = prototype->Clone();
        NewBehaviour->SceneObjectID = SceneObjectID;
        NewBehaviour->BehaviourName = BehaviourName;

        m_AttachedBehaviours[SceneObjectID].push_back(NewBehaviour);

        return NewBehaviour;
    }
    else
    {
        Engine::FatalError("Could not find behaviour " + BehaviourName);
    }

    return nullptr;
}

Behaviour* BehaviourRegistry::CopyAndAttachNewBehaviour(Behaviour* inBehaviour, uGUID SceneObjectID)
{
    Behaviour* newBehaviour = inBehaviour->Clone();
    newBehaviour->SceneObjectID = SceneObjectID;
    newBehaviour->BehaviourName = inBehaviour->BehaviourName;

    m_AttachedBehaviours[SceneObjectID].push_back(newBehaviour);

    return newBehaviour;
}

void BehaviourRegistry::InitializeSceneObjectBehaviours(uGUID SceneObjectID, Scene* Scene)
{
    auto it = m_AttachedBehaviours.find(SceneObjectID);
    if (it != m_AttachedBehaviours.end())
    {
        for (auto& Behaviour : it->second)
        {
            Behaviour->Initialize(Scene);
        }
    }
}

void BehaviourRegistry::UpdateSceneObjectBehaviours(uGUID SceneObjectID, Scene* Scene, double DeltaTime)
{
    auto it = m_AttachedBehaviours.find(SceneObjectID);
    if (it != m_AttachedBehaviours.end())
    {
        for (auto& Behaviour : it->second)
        {
            Behaviour->Update(Scene, DeltaTime);
        }
    }
}

Behaviour* BehaviourRegistry::GetBehaviourAttachedToSceneObject(uGUID SceneObjectID) const
{
    auto it = m_AttachedBehaviours.find(SceneObjectID);
    if (it != m_AttachedBehaviours.end())
    {
        return it->second[0];
    }
    return nullptr;
}

void BehaviourRegistry::DrawSceneObjectInspectorPanel(uGUID SceneObjectID)
{
    auto it = m_AttachedBehaviours.find(SceneObjectID);
    if (it != m_AttachedBehaviours.end())
    {
        for (auto& Behaviour : it->second)
        {
            Behaviour->DrawInspectorPanel();
        }
    }
}

std::vector<std::string> BehaviourRegistry::GetBehavioursAttachedToSceneObject(uGUID SceneObjectID) const
{
    std::vector<std::string> Result;

    auto it = m_AttachedBehaviours.find(SceneObjectID);
    if (it != m_AttachedBehaviours.end())
    {
        for (auto& Behaviour : it->second)
        {
            Result.push_back(Behaviour->BehaviourName);
        }
    }

    return Result;
}

void BehaviourRegistry::ClearBehavioursOnSceneObject(uGUID SceneObjectID)
{
    auto it = m_AttachedBehaviours.find(SceneObjectID);

    if (it != m_AttachedBehaviours.end())
    {
        for (auto B : m_AttachedBehaviours[SceneObjectID])
        {
            delete B;
        }
        m_AttachedBehaviours[SceneObjectID].clear();
        m_AttachedBehaviours.erase(SceneObjectID);
    }
}

void BehaviourRegistry::ClearAllAttachedBehaviours()
{
    for (auto M : m_AttachedBehaviours)
    {
        for (auto B : M.second)
        {
            delete B;
        }
    }
    m_AttachedBehaviours.clear();
}

std::unordered_map<std::string, Behaviour*> BehaviourRegistry::GetBehaviours()
{
    return BehaviourPrototypeManager::Get()->GetBehaviours();
}
