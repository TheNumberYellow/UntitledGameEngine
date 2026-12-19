#pragma once
#include <string>
#include <unordered_map>

class Behaviour;
class BehaviourPrototypeManager
{
public:
    static BehaviourPrototypeManager* Get();

    Behaviour* AddBehaviourPrototype(std::string BehaviourName, Behaviour* NewBehaviour);

    Behaviour* GetBehaviourPrototype(std::string BehaviourName);

    std::unordered_map<std::string, Behaviour*> GetBehaviours();

private:
    std::unordered_map<std::string, Behaviour*> m_BehaviourPrototypes;

    static BehaviourPrototypeManager* Instance;
};

