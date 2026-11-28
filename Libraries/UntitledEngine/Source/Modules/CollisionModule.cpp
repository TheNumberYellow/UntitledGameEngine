#include "CollisionModule.h"

#include "HalfEdge/HalfEdge.h"

CollisionModule* CollisionModule::s_Instance = nullptr;

OctreeNode::~OctreeNode()
{
    if (IsLeaf)
    {
        return;
    }

    for (int i = 0; i < 8; i++)
    {
        delete SubNodes[i];
    }
}

CollisionMesh::~CollisionMesh()
{
    if (OctreeHead)
    {
        delete OctreeHead;
    }
}

void OctreeNode::AddTriangle(Triangle t, int tempDepth)
{
    if (IsLeaf)
    {
        Triangles.push_back(t);

        //Engine::DEBUGPrint("Adding triangle at depth: " + std::to_string(tempDepth));

        bool ShouldNotAddLevel = false;

        if (Bounds.max.x - Bounds.min.x < 0.001f)
        {
            ShouldNotAddLevel = true;
        }

        if (Triangles.size() > MaxTriangles && !ShouldNotAddLevel)
        {
            tempDepth++;
            
            AddLevel(tempDepth);
        }
    }
    else
    {
        bool anyChildIntersects = false;
        for (int i = 0; i < 8; ++i)
        {
            AABB slightlyLargerBounds = SubNodes[i]->Bounds;
            Vec3f expansion = Vec3f(0.1f, 0.1f, 0.1f);
            slightlyLargerBounds.min -= expansion;
            slightlyLargerBounds.max += expansion;

            if (Intersects(t, SubNodes[i]->Bounds).hit)
            {
                anyChildIntersects = true;
                SubNodes[i]->AddTriangle(t, tempDepth);
            }
        }
        if (!anyChildIntersects)
        {
            Engine::DEBUGPrint("Triangle did not intersect any child nodes!");
        }
    }
}

void OctreeNode::AddLevel(int tempDepth)
{
    IsLeaf = false;

    // Create child nodes
    for (int i = 0; i < 8; ++i)
    {
        SubNodes[i] = new OctreeNode();
        SubNodes[i]->IsLeaf = true;
    }

    Vec3f HalfDim = (Bounds.max - Bounds.min) / 2.0f;

    SubNodes[0]->Bounds = AABB( Bounds.min, 
                                Bounds.min + HalfDim);
    SubNodes[1]->Bounds = AABB( Bounds.min + HalfDim.XOnly(), 
                                Bounds.min + HalfDim + HalfDim.XOnly());
    SubNodes[2]->Bounds = AABB( Bounds.min + HalfDim.YOnly(),
                                Bounds.min + HalfDim + HalfDim.YOnly());
    SubNodes[3]->Bounds = AABB( Bounds.min + HalfDim.XYOnly(),
                                Bounds.min + HalfDim + HalfDim.XYOnly());

    SubNodes[4]->Bounds = AABB( Bounds.min + HalfDim.ZOnly(),
                                Bounds.min + HalfDim + HalfDim.ZOnly());
    SubNodes[5]->Bounds = AABB( Bounds.min + HalfDim.XOnly() + HalfDim.ZOnly(),
                                Bounds.min + HalfDim + HalfDim.XOnly() + HalfDim.ZOnly());
    SubNodes[6]->Bounds = AABB( Bounds.min + HalfDim.YOnly() + HalfDim.ZOnly(),
                                Bounds.min + HalfDim + HalfDim.YOnly() + HalfDim.ZOnly());
    SubNodes[7]->Bounds = AABB( Bounds.min + HalfDim.XYOnly() + HalfDim.ZOnly(),
                                Bounds.min + HalfDim + HalfDim.XYOnly() + HalfDim.ZOnly());

    // Add triangles to subnodes
    for (Triangle& Tri : Triangles)
    {
        for (int i = 0; i < 8; ++i)
        {
            if (Intersects(Tri, SubNodes[i]->Bounds).hit)
            {
                SubNodes[i]->AddTriangle(Tri, tempDepth);
            }
        }
    }
    Triangles.clear();
}

CollisionModule::CollisionModule(Renderer& renderer)
    : m_Renderer(renderer)
{
    s_Instance = this;
}

CollisionModule::~CollisionModule()
{

}

CollisionMesh* CollisionModule::GetCollisionMeshFromMesh(StaticMesh mesh)
{
    StaticMesh_ID Id = mesh.Id;

    if (m_CollisionMeshMap.find(Id) == m_CollisionMeshMap.end())
    {
        GenerateCollisionMeshFromMesh(mesh);
    }
    return m_CollisionMeshMap[Id];
}

CollisionMesh* CollisionModule::GenerateCollisionMeshFromMesh(StaticMesh mesh)
{
    CollisionMesh* collMesh = new CollisionMesh();

    std::vector<Vertex*> verts = m_Renderer.MapMeshVertices(mesh.Id);
    std::vector<ElementIndex*> indices = m_Renderer.MapMeshElements(mesh.Id);

    assert(indices.size() > 0
        && verts.size() > 0
        && indices.size() % 3 == 0);

    AABB boundingBox;
    boundingBox.min = Vec3f(std::numeric_limits<float>::max(), 
        std::numeric_limits<float>::max(), 
        std::numeric_limits<float>::max());

    boundingBox.max = Vec3f(std::numeric_limits<float>::lowest(),
        std::numeric_limits<float>::lowest(), 
        std::numeric_limits<float>::lowest());

    for (int i = 0; i < verts.size(); ++i)
    {
        if (verts[i]->position.x < boundingBox.min.x) boundingBox.min.x = verts[i]->position.x;
        if (verts[i]->position.y < boundingBox.min.y) boundingBox.min.y = verts[i]->position.y;
        if (verts[i]->position.z < boundingBox.min.z) boundingBox.min.z = verts[i]->position.z;

        if (verts[i]->position.x > boundingBox.max.x) boundingBox.max.x = verts[i]->position.x;
        if (verts[i]->position.y > boundingBox.max.y) boundingBox.max.y = verts[i]->position.y;
        if (verts[i]->position.z > boundingBox.max.z) boundingBox.max.z = verts[i]->position.z;

        collMesh->points.push_back(verts[i]->position);
    }
    for (int i = 0; i < indices.size(); ++i)
    {
        collMesh->indices.push_back(*indices[i]);
    }

    collMesh->boundingBox = boundingBox;

    m_Renderer.UnmapMeshVertices(mesh.Id);
    m_Renderer.UnmapMeshElements(mesh.Id);

    collMesh->OctreeHead = new OctreeNode(boundingBox);
    
    for (int i = 0; i < collMesh->indices.size(); i += 3)
    {
        Triangle tri;
        tri.a = collMesh->points[collMesh->indices[i]];
        tri.b = collMesh->points[collMesh->indices[i + 1]];
        tri.c = collMesh->points[collMesh->indices[i + 2]];

        collMesh->OctreeHead->AddTriangle(tri, 0);
    }

    StaticMesh_ID Id = mesh.Id;

    // TODO: collision mesh should be removed from this map when StaticMesh_ID is invalidated
    m_CollisionMeshMap[Id] = collMesh;

    return m_CollisionMeshMap[Id];
}

void CollisionModule::InvalidateMeshCollisionData(StaticMesh_ID mesh)
{
    //CollisionMesh* colMesh = GetCollisionMeshFromMesh(mesh);
    if (m_CollisionMeshMap.find(mesh) != m_CollisionMeshMap.end())
    {
        CollisionMesh* colMesh = m_CollisionMeshMap[mesh];
        delete colMesh;
    }
    m_CollisionMeshMap.erase(mesh);
}

RayCastHit CollisionModule::RayCast(Ray ray, Model& model)
{
    return RayCast(ray, *GetCollisionMeshFromMesh(model.m_StaticMesh), model.GetTransform().GetTransformMatrix());
}

RayCastHit CollisionModule::RayCast(Ray ray, he::HalfEdgeMesh& heMesh)
{
    return heMesh.RayCast(ray);
}

RayCastHit CollisionModule::RayCast(Ray ray, const CollisionMesh& mesh, Transform& transform)
{
    return RayCast(ray, mesh, transform.GetTransformMatrix());
}

RayCastHit CollisionModule::RayCast(Ray ray, const CollisionMesh& mesh, const Mat4x4f& meshTransform)
{
    RayCastHit resultHit;

    Mat4x4f invMeshTransform = Math::inv(meshTransform);

    Ray transformedRay;
    
    transformedRay.point = ray.point * invMeshTransform;

    // TODO(fraser): Currently Vec3f Mat4x4f multiplications add a 1 as the w component (meaning a point)
    // If this workaround comes up often, might want to figure out a way of specifying point or vector in math operations
    Vec4f dirVec4 = Vec4f(ray.direction.x, ray.direction.y, ray.direction.z, 0.0f);
    dirVec4 = dirVec4 * invMeshTransform;
    transformedRay.direction = Vec3f(dirVec4.x, dirVec4.y, dirVec4.z);

    RayCastHit aabbHit = RayCast(transformedRay, mesh.boundingBox);
    if (!aabbHit.hit)
    {
        return resultHit;
    }
    
    if (OctreeEnabled)
    {
        resultHit = RayCast(transformedRay, mesh.OctreeHead, meshTransform);
    }
    else
    {
        for (int i = 0; i < mesh.indices.size(); i += 3)
        {
            Vec3f a = mesh.points[mesh.indices[i]];
            Vec3f b = mesh.points[mesh.indices[(size_t)i + 1]];
            Vec3f c = mesh.points[mesh.indices[(size_t)i + 2]];

            RayCastHit newHit = RayCastTri(transformedRay, a, b, c);

            if (newHit.hit && newHit.hitDistance < resultHit.hitDistance)
            {
                resultHit = newHit;
            }
        }
    }

    resultHit.hitPoint = resultHit.hitPoint * meshTransform;

    //TODO(fraser): ^^^
    Vec4f normVec4 = Vec4f(resultHit.hitNormal.x, resultHit.hitNormal.y, resultHit.hitNormal.z, 0.0f);
    normVec4 = normVec4 * meshTransform;

    resultHit.hitNormal = Math::normalize(Vec3f(normVec4.x, normVec4.y, normVec4.z));


    return resultHit;
}

void swap(float& left, float& right)
{
    float temp = left;
    left = right;
    right = temp;
}

RayCastHit CollisionModule::RayCast(Ray ray, AABB aabb)
{
    RayCastHit result;

    // Real Time Collision Detection page 181
    float tmin = 0.0f;

    float tmax = FLT_MAX;

    for (int i = 0; i < 3; i++)
    {
        if (abs(ray.direction[i]) < FLT_EPSILON)
        {
            if (ray.point[i] < aabb.min[i] || ray.point[i] > aabb.max[i])
            {
                return result;
            }
        }
        else
        {
            float ood = 1.0f / ray.direction[i];
            float t1 = (aabb.min[i] - ray.point[i]) * ood;
            float t2 = (aabb.max[i] - ray.point[i]) * ood;

            if (t1 > t2) swap(t1, t2);

            tmin = Math::Max(tmin, t1);
            tmax = Math::Min(tmax, t2);

            if (tmin > tmax) return result;
        }
    }

    result.hit = true;
    result.hitDistance = tmin;
    result.hitPoint = ray.point + (ray.direction * tmin);

    //TODO: not returning hit normal

    return result;
}

RayCastHit CollisionModule::RayCast(Ray ray, Plane plane)
{
    RayCastHit result;

    float denom = Math::dot(plane.normal, ray.direction);
    if (abs(denom) > 0.0001f)
    {
        float t = Math::dot((plane.center - ray.point), plane.normal) / denom;
        if (t >= 0)
        {
            result.hit = true;
            result.hitDistance = t;
            result.hitPoint = ray.point + (ray.direction * t);
            result.hitNormal = plane.normal;
        }
    }

    return result;
}

RayCastHit CollisionModule::RayCast(Ray ray, Triangle tri)
{
    return RayCastTri(ray, tri.a, tri.b, tri.c);
}

RayCastHit CollisionModule::RayCast(Ray ray, Triangle tri, Vec3f& outBarycentric)
{
    return RayCastHit();
}

RayCastHit CollisionModule::RayCast(Ray ray, Sphere sphere)
{
    RayCastHit result;

    float t0, t1;

    Vec3f L = sphere.position - ray.point;
    float tca = Math::dot(L, ray.direction);
    float d2 = Math::dot(L, L) - tca * tca;

    if (d2 > sphere.radius * sphere.radius) return result;
    float thc = sqrt(sphere.radius * sphere.radius - d2);
    t0 = tca - thc;
    t1 = tca + thc;

    if (t0 > t1) std::swap(t0, t1);

    if (t0 < 0) {
        t0 = t1;
        if (t0 < 0) return result;
    }

    float t = t0;

    result.hit = true;
    result.hitPoint = ray.point + (ray.direction * t);
    result.hitDistance = t;
    result.hitNormal = (sphere.position - result.hitPoint).GetNormalized();

    return result;
}

RayCastHit CollisionModule::RayCast(Ray ray, Cylinder cyl)
{
    RayCastHit result;

    Vec3f cylinderCenter = (cyl.top + cyl.bottom) * 0.5f;
    Vec3f cylinderAxis = Math::normalize(cyl.top - cyl.bottom);
    float cylinderHeight = Math::magnitude(cyl.top - cyl.bottom);
    float cylinderRadius = cyl.radius;


    // Rotate cylinder + ray so that cylinder axis aligns with Z axis



    return result;
}

RayCastHit CollisionModule::RayCast(Ray ray, OctreeNode* node, const Mat4x4f& tempTrans)
{
    if (!RayCast(ray, node->Bounds).hit)
    {
        return RayCastHit();
    }
    if (RaycastOctreeDebugDrawEnabled)
    {
        if (node->IsLeaf)
        {
            GraphicsModule::Get()->DebugDrawAABB(node->Bounds, 0.0f, Vec3f(0.95f, 0.35f, 0.25f), tempTrans);
        }
        else
        {
            GraphicsModule::Get()->DebugDrawAABB(node->Bounds, 0.0f, Vec3f(0.2f, 0.9f, 0.1f), tempTrans);
        }
    }

    RayCastHit ClosestHit;
    if (node->IsLeaf)
    {
        for (auto& Tri : node->Triangles)
        {
            RayCastHit TriHit = RayCast(ray, Tri);

            if (RaycastOctreeDebugDrawEnabled)
            {
                Triangle TransformedTri = Tri;
                TransformedTri.a = TransformedTri.a * tempTrans;
                TransformedTri.b = TransformedTri.b * tempTrans;
                TransformedTri.c = TransformedTri.c * tempTrans;

                GraphicsModule::Get()->DebugDrawLine(TransformedTri.a, TransformedTri.b, 0.0f, Vec3f(0.5f, 0.5f, 0.9f));
                GraphicsModule::Get()->DebugDrawLine(TransformedTri.b, TransformedTri.c, 0.0f, Vec3f(0.5f, 0.5f, 0.9f));
                GraphicsModule::Get()->DebugDrawLine(TransformedTri.c, TransformedTri.a, 0.0f, Vec3f(0.5f, 0.5f, 0.9f));

            }

            if (TriHit.hit && TriHit.hitDistance < ClosestHit.hitDistance)
            {
                ClosestHit = TriHit;
            }
        }
    }
    else
    {
        for (int i = 0; i < 8; i++)
        {
            RayCastHit SubHit = RayCast(ray, node->SubNodes[i], tempTrans);
            if (SubHit.hit && SubHit.hitDistance < ClosestHit.hitDistance)
            {
                ClosestHit = SubHit;
            }
        }
    }
    return ClosestHit;
}

Intersection CollisionModule::SphereIntersection(Sphere sphere, Sphere other)
{
    Intersection result;

    Vec3f Delta = sphere.position - other.position;
    float Distance = Math::magnitude(Delta);
    float TotalRadius = sphere.radius + other.radius;

    if (Distance > TotalRadius)
    {
        // No intersection
        return result;
    }

    if (Delta.IsNearlyZero())
    {
        result.penetrationNormal = Vec3f(0.0f, 0.0f, 1.0f);
        result.penetrationDepth = TotalRadius;
    }
    else
    {
        result.penetrationNormal = Math::normalize(Delta);
        result.penetrationDepth = Distance - TotalRadius;
    }

    return result;
}

Intersection CollisionModule::SphereIntersection(Sphere sphere, Triangle tri)
{
    Intersection result;

    //tri.a = tri.a - sphere.position;
    //tri.b = tri.b - sphere.position;
    //tri.c = tri.c - sphere.position;

    // Test sphere against triangle's plane
    Vec3f triPlaneNormal = Math::normalize(Math::cross(tri.b - tri.a, tri.c - tri.a));

    float sphereTriPlaneDistance = Math::dot(sphere.position - tri.a, triPlaneNormal);

    if (sphereTriPlaneDistance < -sphere.radius || sphereTriPlaneDistance > sphere.radius)
    {
        // Sphere does not touch triangle's plane: No intersection
        return result;
    }

    // Sphere intersects triangle's plane so next determine if its center projects to inside the triangle on the plane
    Vec3f SphereCenterProjectionOnPlane = sphere.position - (triPlaneNormal * sphereTriPlaneDistance);

    // Test point against all 3 triangle edges
    bool InsideAB = Math::dot(Math::cross(SphereCenterProjectionOnPlane - tri.a, tri.b - tri.a), triPlaneNormal) <= 0.0f;
    bool InsideBC = Math::dot(Math::cross(SphereCenterProjectionOnPlane - tri.b, tri.c - tri.b), triPlaneNormal) <= 0.0f;
    bool InsideAC = Math::dot(Math::cross(SphereCenterProjectionOnPlane - tri.c, tri.a - tri.c), triPlaneNormal) <= 0.0f;

    if (InsideAB && InsideBC && InsideAC)
    {
        // We're inside all three edges and intersecting with plane
        result.hit = true;
        result.penetrationNormal = triPlaneNormal;
        result.penetrationDepth = sphere.radius + sphereTriPlaneDistance;
        return result;
    }

    // Test sphere against each triangle vertex
    if (Math::magnitude(sphere.position - tri.a) < sphere.radius)
    {
        float penDepth = sphere.radius + -Math::magnitude(tri.a - sphere.position);
        if (!result.hit || penDepth > result.penetrationDepth)
        {
            result.hit = true;
            result.penetrationNormal = Math::normalize(tri.a - sphere.position);
            result.penetrationDepth = penDepth;
        }
    }
    if (Math::magnitude(sphere.position - tri.b) < sphere.radius)
    {
        float penDepth = sphere.radius + -Math::magnitude(tri.b - sphere.position);
        if (!result.hit || penDepth > result.penetrationDepth)
        {
            result.hit = true;
            result.penetrationNormal = Math::normalize(tri.b - sphere.position);
            result.penetrationDepth = penDepth;
        }
    }
    if (Math::magnitude(sphere.position - tri.c) < sphere.radius)
    {
        float penDepth = sphere.radius + -Math::magnitude(tri.c - sphere.position);
        if (!result.hit || penDepth > result.penetrationDepth)
        {
            result.hit = true;
            result.penetrationNormal = Math::normalize(tri.c - sphere.position);
            result.penetrationDepth = penDepth;
        }
    }
    
    // Test sphere against each triangle edge

    Vec3f abPoint = Math::ClosestPointOnLineToPoint(tri.a, tri.b, sphere.position);
    Vec3f acPoint = Math::ClosestPointOnLineToPoint(tri.a, tri.c, sphere.position);
    Vec3f bcPoint = Math::ClosestPointOnLineToPoint(tri.b, tri.c, sphere.position);

    if (Math::magnitude(sphere.position - abPoint) < sphere.radius)
    {
        float penDepth = sphere.radius - Math::magnitude(abPoint - sphere.position);
        if (!result.hit || penDepth > result.penetrationDepth)
        {
            result.hit = true;
            result.penetrationNormal = Math::normalize(abPoint - sphere.position);
            result.penetrationDepth = penDepth;
        }
    }
    if (Math::magnitude(sphere.position - acPoint) < sphere.radius)
    {
        float penDepth = sphere.radius - Math::magnitude(acPoint - sphere.position);
        if (!result.hit || penDepth > result.penetrationDepth)
        {
            result.hit = true;
            result.penetrationNormal = Math::normalize(acPoint - sphere.position);
            result.penetrationDepth = penDepth;
        }
    }
    if (Math::magnitude(sphere.position - bcPoint) < sphere.radius)
    {
        float penDepth = sphere.radius - Math::magnitude(bcPoint - sphere.position);
        if (!result.hit || penDepth > result.penetrationDepth)
        {
            result.hit = true;
            result.penetrationNormal = Math::normalize(bcPoint - sphere.position);
            result.penetrationDepth = penDepth;
        }
    }


    //TODO: Incomplete

    return result;
}

Intersection CollisionModule::SphereIntersection(Sphere sphere, Model& model)
{
    return SphereIntersection(sphere, *GetCollisionMeshFromMesh(model.m_StaticMesh), model.GetTransform());
}

Intersection CollisionModule::SphereIntersection(Sphere sphere, he::HalfEdgeMesh& heMesh)
{
    return heMesh.SphereIntersect(sphere);
}

Intersection CollisionModule::SphereIntersection(Sphere sphere, const CollisionMesh& mesh, Transform& transform)
{
    Intersection resultIntersection;

    Mat4x4f meshTransform = transform.GetTransformMatrix();

    Mat4x4f invMeshTransform = Math::inv(meshTransform);

    Vec4f spherePosHomo = Vec4f(sphere.position, 1.0f);
    spherePosHomo = spherePosHomo * invMeshTransform;
    sphere.position = Vec3f(spherePosHomo.x, spherePosHomo.y, spherePosHomo.z);
    
    // TODO: ASSUMES UNIFORM SCALING
    float transScale = transform.GetScale().x;
    sphere.radius /= transScale;

    //GraphicsModule::Get()->DebugDrawSphere(sphere.position, sphere.radius + 0.1f, MakeColour(255, 23, 90));

    Intersection aabbIntersection = SphereIntersection(sphere, mesh.boundingBox);
    if (!aabbIntersection.hit)
    {
        return resultIntersection;
    }

    if (OctreeEnabled)
    {
        resultIntersection = SphereIntersection(sphere, mesh.OctreeHead, meshTransform);
    }
    else
    {
        for (int i = 0; i < mesh.indices.size(); i += 3)
        {
            Vec3f a = mesh.points[mesh.indices[i]];
            Vec3f b = mesh.points[mesh.indices[(size_t)i + 1]];
            Vec3f c = mesh.points[mesh.indices[(size_t)i + 2]];


            Intersection triIntersection = SphereIntersection(sphere, Triangle{ a, b, c });

            if (triIntersection.hit && triIntersection.penetrationDepth > resultIntersection.penetrationDepth)
            {
                resultIntersection = triIntersection;
            }
        
            //GraphicsModule::Get()->DebugDrawLine(a, b);
            //GraphicsModule::Get()->DebugDrawLine(a, c);
            //GraphicsModule::Get()->DebugDrawLine(b, c);
        }
    }


    if (resultIntersection.hit)
    {
        resultIntersection.penetrationDepth *= transScale;

        Mat4x4f m = meshTransform;

        Vec4f peneHomo = Vec4f(resultIntersection.penetrationNormal, 0.0f);

        peneHomo = peneHomo * m;
        resultIntersection.penetrationNormal = Math::normalize(Vec3f(peneHomo.x, peneHomo.y, peneHomo.z));

    }

    return resultIntersection;
}

Intersection CollisionModule::SphereIntersection(Sphere sphere, AABB aabb)
{
    // Real Time Collision Detection pg. 165

    float squaredDistance = Math::SquaredDistancePointToAABB(sphere.position, aabb);

    // TODO: return penetration normal/depth
    
    Intersection result;
    result.hit = squaredDistance <= sphere.radius * sphere.radius;
    return result;
}

Intersection CollisionModule::SphereIntersection(Sphere sphere, OctreeNode* node, const Mat4x4f& tempTrans)
{
    if (!SphereIntersection(sphere, node->Bounds).hit)
    {
        return Intersection();
    }

    if (SphereCastOctreeDebugDrawEnabled)
    {
        if (node->IsLeaf)
        {
            GraphicsModule::Get()->DebugDrawAABB(node->Bounds, 0.0f, Vec3f(0.95f, 0.35f, 0.25f), tempTrans);
        }
        else
        {
            GraphicsModule::Get()->DebugDrawAABB(node->Bounds, 0.0f, Vec3f(0.2f, 0.9f, 0.1f), tempTrans);
        }
    }

    Intersection DeepestIntersection;
    if (node->IsLeaf)
    {
        for (auto& Tri : node->Triangles)
        {
            Intersection TriIntersection = SphereIntersection(sphere, Tri);

            if (SphereCastOctreeDebugDrawEnabled)
            {
                Triangle TransformedTri = Tri;
                TransformedTri.a = TransformedTri.a * tempTrans;
                TransformedTri.b = TransformedTri.b * tempTrans;
                TransformedTri.c = TransformedTri.c * tempTrans;

                GraphicsModule::Get()->DebugDrawLine(TransformedTri.a, TransformedTri.b, 0.0f, Vec3f(0.5f, 0.5f, 0.9f));
                GraphicsModule::Get()->DebugDrawLine(TransformedTri.b, TransformedTri.c, 0.0f, Vec3f(0.5f, 0.5f, 0.9f));
                GraphicsModule::Get()->DebugDrawLine(TransformedTri.c, TransformedTri.a, 0.0f, Vec3f(0.5f, 0.5f, 0.9f));
            }

            if (TriIntersection.hit && TriIntersection.penetrationDepth > DeepestIntersection.penetrationDepth)
            {
                DeepestIntersection = TriIntersection;
            }
        }
    }
    else
    {
        for (int i = 0; i < 8; i++)
        {
            Intersection SubIntersection = SphereIntersection(sphere, node->SubNodes[i], tempTrans);
            if (SubIntersection.hit && SubIntersection.penetrationDepth > DeepestIntersection.penetrationDepth)
            {
                DeepestIntersection = SubIntersection;
            }
        }
    }

    return DeepestIntersection;
}

LineCastHit CollisionModule::LineCast(Vec3f start, Vec3f end, Plane plane)
{
    LineCastHit result;
    Vec3f lineDir = end - start;
    float denom = Math::dot(plane.normal, lineDir);
    if (abs(denom) > 0.0001f)
    {
        float t = Math::dot(plane.normal, plane.center - start) / denom;
        if (t >= 0 && t <= 1)
        {
            result.hit = true;
            result.hitPoint = start + (lineDir * t);
            result.hitNormal = plane.normal;
        }
    }
    return result;
}

Intersection CollisionModule::AABBTriangleIntersection(AABB box, Triangle tri)
{
    return Intersects(tri, box);
}

const RayCastHit* CollisionModule::Closest(std::initializer_list<RayCastHit> hitList)
{
    const RayCastHit* closestHit = hitList.begin();

    for (auto& hit : hitList)
    {
        if (hit.hit && hit.hitDistance < closestHit->hitDistance)
        {
            closestHit = &hit;
        }
    }
    return closestHit;
}

inline RayCastHit CollisionModule::RayCastTri(Ray ray, Vec3f a, Vec3f b, Vec3f c)
{
    // TODO: Become better at math and understand this better :)

    RayCastHit result;
    result.hit = false;

    Vec3f vecAtoB = b - a;
    Vec3f vecAtoC = c - a;

    Vec3f pVec = Math::cross(ray.direction, vecAtoC);
    float det = Math::dot(vecAtoB, pVec);

    if (abs(det) < 0.00001f)
    {
        return result;
    }

    float invDet = 1.0f / det;
    Vec3f tVec = ray.point - a;

    float u = Math::dot(tVec, pVec) * invDet;

    if (u < 0 || u > 1) return result;

    Vec3f qVec = Math::cross(tVec, vecAtoB);
    float v = Math::dot(ray.direction, qVec) * invDet;

    if (v < 0 || u + v > 1.0f) return result;

    float t = Math::dot(vecAtoC, qVec) * invDet;

    if (t > 0.0f)
    {
        result.hit = true;
        result.hitDistance = t;
        result.hitPoint = ray.point + (ray.direction * t);
        result.hitNormal = Math::normalize(Math::cross(vecAtoC, vecAtoB));
    }

    return result;
}

static void ProjectTriangleOntoAxis(
    const Triangle& tri,
    const Vec3f& axis,
    float& outMin,
    float& outMax)
{
    float p0 = Math::dot(tri.a, axis);
    float p1 = Math::dot(tri.b, axis);
    float p2 = Math::dot(tri.c, axis);

    outMin = std::min(p0, std::min(p1, p2));
    outMax = std::max(p0, std::max(p1, p2));
}

static void ProjectAABBOntoAxis(
    const AABB& box,
    const Vec3f& axis,
    float& outMin,
    float& outMax)
{
    // Get box center + extents
    Vec3f center = {
        (box.min.x + box.max.x) * 0.5f,
        (box.min.y + box.max.y) * 0.5f,
        (box.min.z + box.max.z) * 0.5f
    };

    Vec3f extents = {
        (box.max.x - box.min.x) * 0.5f,
        (box.max.y - box.min.y) * 0.5f,
        (box.max.z - box.min.z) * 0.5f
    };

    float c = Math::dot(center, axis);

    float r =
        extents.x * abs(axis.x) +
        extents.y * abs(axis.y) +
        extents.z * abs(axis.z);

    outMin = c - r;
    outMax = c + r;
}

Intersection Intersects(
    const Triangle& tri,
    const AABB& box)
{
    Intersection result{};
    result.hit = true;
    result.penetrationDepth = std::numeric_limits<float>::max();

    // Triangle edges
    Vec3f e0 = { tri.b.x - tri.a.x, tri.b.y - tri.a.y, tri.b.z - tri.a.z };
    Vec3f e1 = { tri.c.x - tri.b.x, tri.c.y - tri.b.y, tri.c.z - tri.b.z };
    Vec3f e2 = { tri.a.x - tri.c.x, tri.a.y - tri.c.y, tri.a.z - tri.c.z };

    // Box axes
    Vec3f boxAxes[3] = {
        {1,0,0},
        {0,1,0},
        {0,0,1}
    };

    Vec3f axes[13];
    int axisCount = 0;

    // 3 box axes
    axes[axisCount++] = boxAxes[0];
    axes[axisCount++] = boxAxes[1];
    axes[axisCount++] = boxAxes[2];

    // Triangle normal
    axes[axisCount++] = Math::cross(e0, e1);

    // 9 cross product axes
    Vec3f triEdges[3] = { e0, e1, e2 };

    for (int i = 0; i < 3; ++i)
    {
        for (int j = 0; j < 3; ++j)
        {
            axes[axisCount++] = Math::cross(triEdges[i], boxAxes[j]);
        }
    }

    // Box center for normal direction
    Vec3f boxCenter = {
        (box.min.x + box.max.x) * 0.5f,
        (box.min.y + box.max.y) * 0.5f,
        (box.min.z + box.max.z) * 0.5f
    };

    Vec3f triCenter = {
        (tri.a.x + tri.b.x + tri.c.x) / 3.0f,
        (tri.a.y + tri.b.y + tri.c.y) / 3.0f,
        (tri.a.z + tri.b.z + tri.c.z) / 3.0f
    };

    for (int i = 0; i < axisCount; ++i)
    {
        Vec3f axis = axes[i];

        float lenSq = Math::dot(axis, axis);
        if (lenSq < 1e-8f)
            continue; // skip degenerate axes

        axis = Math::normalize(axis);

        float triMin, triMax;
        float boxMin, boxMax;

        ProjectTriangleOntoAxis(tri, axis, triMin, triMax);
        ProjectAABBOntoAxis(box, axis, boxMin, boxMax);

        float overlap = std::min(triMax, boxMax) - std::max(triMin, boxMin);

        if (overlap < 0.0f)
        {
            result.hit = false;
            return result; // separating axis found
        }

        if (overlap < result.penetrationDepth)
        {
            result.penetrationDepth = overlap;

            // direction from box to triangle
            Vec3f d = {
                triCenter.x - boxCenter.x,
                triCenter.y - boxCenter.y,
                triCenter.z - boxCenter.z
            };

            if (Math::dot(d, axis) < 0.0f)
                axis = { -axis.x, -axis.y, -axis.z };

            result.penetrationNormal = axis;
        }
    }

    return result;
}
