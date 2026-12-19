#pragma once
#include "Behaviour/Behaviour.h"

class Model;

class Ghost : public Behaviour
{
public:
    DEFINE_BEHAVIOUR(Ghost);

    void Update(Scene* Scene, double DeltaTime) override;

    void SetTarget(Model* Target) { this->Target = Target; }
    float GhostSpeed = 4.0f;
private:

    bool Started = false;

    Model* Target = nullptr;
    Model* m_Model = nullptr;
};

