#include "Behaviour.h"

Behaviour::Behaviour()
    : SceneObjectID(-1)
{
}

Behaviour::Behaviour(uGUID SceneObjectID)
    : SceneObjectID(SceneObjectID)
{
}

bool Behaviour::ValidOnSceneObject(SceneObject* Object)
{
    return true;
}

void Behaviour::SetSystemInputState(SystemInputState* InSystemInputState)
{
    InputState = InSystemInputState;
}

void Behaviour::SetRunningLocally(bool inRunningLocally)
{
    RunningLocally = inRunningLocally;
}

bool Behaviour::IsRunningLocally()
{
    return RunningLocally;
}

void Behaviour::SetCamera(Camera* inCamera)
{
    Cam = inCamera;
}

Camera* Behaviour::GetCamera()
{
    return Cam;
}

