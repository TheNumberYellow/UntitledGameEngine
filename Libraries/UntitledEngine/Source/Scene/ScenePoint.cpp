#include "ScenePoint.h"

#include "Modules/GraphicsModule.h"
#include "Modules/InputModule.h"
#include "Scene/Scene.h"

SelectedScenePoint::SelectedScenePoint(std::shared_ptr<ScenePoint> inScenePointPtr)
{
    ScenePointPtr = inScenePointPtr;

    Trans.SetPosition(ScenePointPtr->Position);
}

void SelectedScenePoint::Draw()
{
    GraphicsModule* Graphics = GraphicsModule::Get();

    Graphics->DebugDrawAABB(AABB(Vec3f(-0.35f, -0.35f, -0.35f), Vec3f(0.35f, 0.35f, 0.35f)), 0.0f, Vec3f(1.0f, 1.0f, 0.0f), Trans.GetTransformMatrix());
}

void SelectedScenePoint::Update()
{
    ScenePointPtr->Position = Trans.GetPosition();
}

bool SelectedScenePoint::DrawInspectorPanel()
{
    return false;
}

Transform* SelectedScenePoint::GetTransform()
{
    return &Trans;
}

void SelectedScenePoint::DeleteObject()
{
    ScenePtr->DeleteObject(ScenePointPtr);
}

bool SelectedScenePoint::IsEqual(const ISelectedObject& Other) const
{
    const SelectedScenePoint* OtherScenePoint = dynamic_cast<const SelectedScenePoint*>(&Other);
    if (OtherScenePoint == nullptr)
    {
        return false;
    }
    return ScenePointPtr == OtherScenePoint->ScenePointPtr;
}

ScenePoint::ScenePoint()
{
}

RayCastHit ScenePoint::ClickCast(Ray mouseRay, ISelectedObject*& outSelectedObject)
{
    CollisionModule* collisions = CollisionModule::Get();

    AABB pointAABB(Position - Vec3f(0.35f, 0.35f, 0.35f), Position + Vec3f(0.35f, 0.35f, 0.35f));

    RayCastHit hit = collisions->RayCast(mouseRay, pointAABB);

    if (hit.hit)
    {
        outSelectedObject = new SelectedScenePoint(std::shared_ptr<ScenePoint>(this));
    }
    return hit;
}
