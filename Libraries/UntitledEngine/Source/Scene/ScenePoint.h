#pragma once

#include "Interfaces/EditorClickable_i.h"
#include "Scene/SceneObject.h"

class ScenePoint;

class SelectedScenePoint : public ISelectedObject
{
public:
    SelectedScenePoint(std::shared_ptr<ScenePoint> inScenePointPtr);
    virtual void Draw() override;
    virtual void Update() override;
    virtual bool DrawInspectorPanel() override;
    virtual Transform* GetTransform() override;
    virtual void DeleteObject() override;

private:
    virtual bool IsEqual(const ISelectedObject& Other) const override;
    
    std::shared_ptr<ScenePoint> ScenePointPtr;
    Transform Trans;
};

struct ScenePoint 
    : public IEditorClickable
    , public SceneObject
{
    ScenePoint();

    virtual RayCastHit ClickCast(Ray mouseRay, ISelectedObject*& outSelectedObject) override;
    
    Vec3f Position;
};