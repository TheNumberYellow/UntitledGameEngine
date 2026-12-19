#include "BehaviourPrototypeManager.h"

#include "Behaviour.h"

BehaviourPrototypeManager* BehaviourPrototypeManager::Instance = nullptr;

BehaviourPrototypeManager* BehaviourPrototypeManager::Get()
{
    if (!Instance)
    {
        Instance = new BehaviourPrototypeManager();
    }
    return Instance;
}

Behaviour* BehaviourPrototypeManager::AddBehaviourPrototype(std::string BehaviourName, Behaviour* NewBehaviour)
{
    auto it = m_BehaviourPrototypes.find(BehaviourName);
    if (it != m_BehaviourPrototypes.end())
    {
        Engine::DEBUGPrint("That behaviour prototype already exists...wtf");
    }
    m_BehaviourPrototypes[BehaviourName] = NewBehaviour;

    return m_BehaviourPrototypes[BehaviourName];
}

Behaviour* BehaviourPrototypeManager::GetBehaviourPrototype(std::string BehaviourName)
{
    auto it = m_BehaviourPrototypes.find(BehaviourName);
    if (it != m_BehaviourPrototypes.end())
    {
        return it->second;
    }
    else
    {
        Engine::FatalError("Could not find behaviour prototype " + BehaviourName);
    }
    return nullptr;
}

std::unordered_map<std::string, Behaviour*> BehaviourPrototypeManager::GetBehaviours()
{
    return m_BehaviourPrototypes;
}

