#include "GraphicsModule.h"

#include "..\FileLoader.h"

#include "HalfEdge/HalfEdge.h"  
#include "Scene/Scene.h"

#include <future>
#include <random>

GraphicsModule* GraphicsModule::s_Instance = nullptr;

Material::Material(Texture* Albedo, Texture* Normal, Texture* Roughness, Texture* Metallic, Texture* AO)
    : m_Albedo(Albedo)
    , m_Normal(Normal)
    , m_Roughness(Roughness)
    , m_Metallic(Metallic)
    , m_AO(AO)
{
}

GraphicsModule::GraphicsModule(Renderer& renderer)
    : m_Renderer(renderer)
    , m_Camera(nullptr)
    , m_CameraMatrixSetThisFrame(false)
    , m_IsSkyboxSet(false)
    , m_IsDebugDrawInitialized(false)
    , m_IsDebugDrawAttachedToFBuffer(false)
    , m_TexturedMeshFormat({ VertAttribute::Vec3f, VertAttribute::Vec3f, VertAttribute::Vec4f, VertAttribute::Vec2f })
    // DebugVertFormat = 3D position, and colour
    , m_DebugVertFormat({ VertAttribute::Vec3f, VertAttribute::Vec4f })
    , m_RenderMode(RenderMode::DEFAULT)
{

    // ~~~~~~~~~~~~~~~~~~~~~Unlit shader code~~~~~~~~~~~~~~~~~~~~~ //

    std::string unlitVertShader = R"(
    #version 400

	uniform mat4x4 Transformation;
	uniform mat4x4 Camera;

    in vec4 VertPosition;
	in vec4 VertNormal;
	in vec4 VertColour;
	in vec2 VertUV;

    smooth out vec4 FragNormal;
    smooth out vec4 FragColour;
    smooth out vec2 FragUV;

    void main()
    {
        gl_Position = (Camera * Transformation) * VertPosition;
        
        FragNormal = VertNormal;
        FragColour = VertColour;
		FragUV = VertUV;
    }   
    )";

    std::string unlitFragShader = R"(
    #version 400

	smooth in vec4 FragNormal;
	smooth in vec4 FragColour;
	smooth in vec2 FragUV;   

	uniform sampler2D AlbedoMap;

    out vec4 OutColour;

    void main()
    {
        vec4 textureAt = texture(AlbedoMap, FragUV);
        if (textureAt.a < 0.1)
        {
            discard;
        }

        OutColour.rgb = textureAt.rgb * FragColour.rgb;
        OutColour.a = textureAt.a * FragColour.a;       
    }
    )";

    m_UnlitShader = m_Renderer.LoadShader(unlitVertShader, unlitFragShader);

    // ~~~~~~~~~~~~~~~~~~~~~Basic textured mesh shader code~~~~~~~~~~~~~~~~~~~~~ //
    std::string vertShaderSource = R"(
	#version 400	
	
	uniform mat4x4 Transformation;
	uniform mat4x4 Camera;
    uniform mat4x4 LightSpaceMatrix;

	in vec4 VertPosition;
	in vec4 VertNormal;
	in vec4 VertColour;
	in vec2 VertUV;
	
    smooth out vec3 FragPosition;
	smooth out vec3 FragNormal;
	smooth out vec4 FragColour;	
	smooth out vec2 FragUV;
    out vec4 FragPosLightSpace;

	void main()
	{
		gl_Position = (Camera * Transformation) * VertPosition;
		
		FragPosition = vec3(Transformation * VertPosition);
        //TEMP(fraser): costly inverses
		FragNormal = mat3(transpose(inverse(Transformation))) * VertNormal.xyz;
		FragColour = VertColour;
		FragUV = VertUV;
        FragPosLightSpace = LightSpaceMatrix * vec4(FragPosition, 1.0);
	}

	)";

    std::string fragShaderSource = R"(
	
	#version 400

    smooth in vec3 FragPosition;
	smooth in vec3 FragNormal;
	smooth in vec4 FragColour;
	smooth in vec2 FragUV;	
    in vec4 FragPosLightSpace;

	uniform sampler2D AlbedoMap;
    uniform sampler2D NormalMap;
    uniform sampler2D MetallicMap;
    uniform sampler2D RoughnessMap;
    uniform sampler2D AOMap;

    uniform samplerCube SkyBox;	
    uniform sampler2D ShadowMap;

	uniform vec3 SunDirection;
    uniform vec3 SunColour;

    uniform vec3 CameraPos;    

	out vec4 OutColour;

    const float PI = 3.14159265359;
    // ----------------------------------------------------------------------------
    float DistributionGGX(vec3 N, vec3 H, float roughness)
    {
        float a = roughness*roughness;
        float a2 = a*a;
        float NdotH = max(dot(N, H), 0.0);
        float NdotH2 = NdotH*NdotH;

        float nom   = a2;
        float denom = (NdotH2 * (a2 - 1.0) + 1.0);
        denom = PI * denom * denom;

        return nom / denom;
    }
    // ----------------------------------------------------------------------------
    float GeometrySchlickGGX(float NdotV, float roughness)
    {
        float r = (roughness + 1.0);
        float k = (r*r) / 8.0;

        float nom   = NdotV;
        float denom = NdotV * (1.0 - k) + k;

        return nom / denom;
    }
    // ----------------------------------------------------------------------------
    float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness)
    {
        float NdotV = max(dot(N, V), 0.0);
        float NdotL = max(dot(N, L), 0.0);
        float ggx2 = GeometrySchlickGGX(NdotV, roughness);
        float ggx1 = GeometrySchlickGGX(NdotL, roughness);

        return ggx1 * ggx2;
    }

    // ----------------------------------------------------------------------------
    vec3 fresnelSchlick(float cosTheta, vec3 F0)
    {
        return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
    }

    float rand(vec2 co)
    {
        return fract(sin(dot(co, vec2(12.9898, 78.233))) * 43758.5453);
    }

    mat3 cotangent_frame( vec3 N, vec3 p, vec2 uv )
    {
        // get edge vectors of the pixel triangle
        vec3 dp1 = dFdx( p );
        vec3 dp2 = dFdy( p );
        vec2 duv1 = dFdx( uv );
        vec2 duv2 = dFdy( uv );
 
        // solve the linear system
        vec3 dp2perp = cross( dp2, N );
        vec3 dp1perp = cross( N, dp1 );
        vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
        vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
 
        // construct a scale-invariant frame 
        float invmax = inversesqrt( max( dot(T,T), dot(B,B) ) );
        return mat3( T * invmax, B * invmax, N );
    }

    vec3 perturb_normal( vec3 N, vec3 V, vec2 texcoord )
    {
        // assume N, the interpolated vertex normal and 
        // V, the view vector (vertex to eye)
        vec3 map = texture2D( NormalMap, texcoord ).xyz;
        map = normalize(map * 2.0 - 1.0);
        mat3 TBN = cotangent_frame( N, -V, texcoord );
        return normalize( TBN * map );
    }

    float ShadowCalculation(vec4 fragPosLightSpace)
    {
        // perform perspective divide
        vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;
        // transform to [0,1] range
        projCoords = projCoords * 0.5 + 0.5;
        // get closest depth value from light's perspective (using [0,1] range fragPosLight as coords)
        float closestDepth = texture(ShadowMap, projCoords.xy).r; 
        // get depth of current fragment from light's perspective
        float currentDepth = projCoords.z;
        // check whether current frag pos is in shadow  
        vec3 sun = vec3(-SunDirection.x, -SunDirection.y, -SunDirection.z);      
        //float bias = max(0.05 * (1.0 - dot(FragNormal, sun)), 0.005);  
        float bias = max(0.0009 * (1.0 - dot(FragNormal.xyz, sun)), 0.0002);         

    
        float shadow = currentDepth - bias > closestDepth  ? 1.0 : 0.0;  
        if (projCoords.z > 1.0)
        {
            shadow = 0.0;
        }

        return shadow;
    }

	void main()
	{
        //vec3 Albedo = pow(texture(AlbedoMap, FragUV).rgb, vec3(2.2));
        vec4 TexAt = texture(AlbedoMap, FragUV);
        vec3 Albedo = TexAt.rgb;
        vec3 normalizedNormal = normalize(FragNormal);
        vec3 ViewVector = CameraPos - FragPosition;       
        
        vec3 Normal = perturb_normal(normalizedNormal, ViewVector, FragUV);
        float Metallic = texture(MetallicMap, FragUV).r;
        float Roughness = texture(RoughnessMap, FragUV).g;
        float AO = texture(AOMap, FragUV).r;            

        vec3 N = normalize(Normal);
        vec3 V = normalize(CameraPos - FragPosition);

        // calculate reflectance at normal incidence; if dia-electric (like plastic) use F0 
        // of 0.04 and if it's a metal, use the albedo color as F0 (metallic workflow)    
        vec3 F0 = vec3(0.04); 
        F0 = mix(F0, Albedo, Metallic);

        // reflectance equation
        vec3 Lo = vec3(0.0);

        // Directional light
        vec3 L = -SunDirection;
        vec3 H = normalize(V + L);
        //float distance = 0.35;
        //float attenuation = 1.0 / (distance * distance);
        vec3 radiance = SunColour * 3.0;

        // Cook-Torrance BRDF
        float NDF = DistributionGGX(N, H, Roughness);   
        float G   = GeometrySmith(N, V, L, Roughness);      
        vec3 F    = fresnelSchlick(clamp(dot(H, V), 0.0, 1.0), F0);
    
        vec3 numerator    = NDF * G * F; 
        float denominator = 4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) + 0.0001; // + 0.0001 to prevent divide by zero
        vec3 specular = numerator / denominator;    

        // kS is equal to Fresnel
        vec3 kS = F;
        // for energy conservation, the diffuse and specular light can't
        // be above 1.0 (unless the surface emits light); to preserve this
        // relationship the diffuse component (kD) should equal 1.0 - kS.
        vec3 kD = vec3(1.0) - kS;
        // multiply kD by the inverse metalness such that only non-metals 
        // have diffuse lighting, or a linear blend if partly metal (pure metals
        // have no diffuse light).
        kD *= 1.0 - Metallic;	  

        // scale light by NdotL
        float NdotL = max(dot(N, L), 0.0);        

        // add to outgoing radiance Lo
        Lo += (kD * Albedo / PI + specular) * radiance * NdotL;  // note that we already multiplied the BRDF by the Fresnel (kS) so we won't multiply by kS again    

        // ambient lighting (note that the next IBL tutorial will replace 
        // this ambient lighting with environment lighting).
        
        vec3 I = normalize(FragPosition - CameraPos);
        vec3 R = reflect(I, normalize(Normal));
        vec3 reflectColour = texture(SkyBox, R).rgb * Metallic;
        //vec3 reflectColour = texture(Sky;
        vec3 ambient = max(reflectColour, vec3(0.25)) * Albedo * AO;
        
        float shadow = ShadowCalculation(FragPosLightSpace);
        vec3 color = ambient + (1.0 - shadow) * Lo;

        // HDR tonemapping
        //color = color / (color + vec3(1.0));
        // gamma correct
        //color = pow(color, vec3(1.0/2.2)); 

        OutColour = vec4(color, TexAt.a);
    }
	)";

    m_TexturedMeshShader = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    // ~~~~~~~~~~~~~~~~~~~~~Directional light shadow shader code (depth only) ~~~~~~~~~~~~~~~~~~~~~ //

    std::string shadowVertShader = R"(
    #version 400
    layout (location = 0) in vec3 aPos;

    uniform mat4 LightSpaceMatrix;
    uniform mat4 Transformation;

    void main()
    {
        gl_Position = LightSpaceMatrix * Transformation * vec4(aPos, 1.0);
    }   
    )";

    std::string shadowFragShader = R"(
    #version 400
    
    void main()
    {
    }
    )";

    m_DirShadowShader = m_Renderer.LoadShader(shadowVertShader, shadowFragShader);

    // ~~~~~~~~~~~~~~~~~~~~~Point light shadow shader code (depth only) ~~~~~~~~~~~~~~~~~~~~~ //

    shadowVertShader = R"(
    #version 400
    layout (location = 0) in vec3 aPos;


    uniform mat4 Transformation;
    uniform mat4 ShadowVP;

    out vec4 FragPos;

    void main()
    {
        FragPos = vec4(Transformation * vec4(aPos, 1.0));
        gl_Position = ShadowVP * FragPos;
    }
    
    )";

    shadowFragShader = R"(
    #version 400
    in vec4 FragPos;

    uniform vec3 LightPos;
    uniform float FarPlane;

    void main()
    {
        float lightDistance = length(FragPos.xyz - LightPos);
        lightDistance = lightDistance / FarPlane;

        gl_FragDepth = lightDistance;
    }
    )";

    m_PointShadowShader = m_Renderer.LoadShader(shadowVertShader, shadowFragShader);

    // ~~~~~~~~~~~~~~~~~~~~~~Spot light shadow shader code (depth only) ~~~~~~~~~~~~~~~~~~~~~ //

    shadowVertShader = R"(
    #version 400
    layout (location = 0) in vec3 aPos;

    uniform mat4 Transformation;
    uniform mat4 ShadowVP;

    out vec4 FragPos;

    void main()
    {
        FragPos = vec4(Transformation * vec4(aPos, 1.0));
        gl_Position = ShadowVP * FragPos;
    }
    
    )";

    shadowFragShader = R"(
    #version 400
    in vec4 FragPos;

    uniform vec3 LightPos;
    uniform float FarPlane;

    void main()
    {
        float lightDistance = length(FragPos.xyz - LightPos);
        lightDistance = lightDistance / FarPlane;
        gl_FragDepth = lightDistance;
    }
    )";

    m_SpotShadowShader = m_Renderer.LoadShader(shadowVertShader, shadowFragShader);

    // ~~~~~~~~~~~~~~~~~~~~~Skybox shader code~~~~~~~~~~~~~~~~~~~~~ //
    vertShaderSource = R"(
    #version 400

    in vec3 aPos;

    uniform mat4 projection;
    uniform mat4 view;

    out vec3 TexCoords;
    
    void main()
    {
        TexCoords = vec3(aPos.x, aPos.y, aPos.z);
        gl_Position = projection * view * vec4(aPos, 1.0);
        gl_Position.z = gl_Position.w;
    }
    )";

    fragShaderSource = R"(
    #version 400

    in vec3 TexCoords;
    
    uniform samplerCube SkyBox;

    out vec4 OutColour;

    void main()
    {
        vec3 dir = normalize(TexCoords);
        OutColour = texture(SkyBox, dir);
    }
    )";

    m_SkyboxShader = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    // ~~~~~~~~~~~~~~~~~~~~~Procedural sky shader code~~~~~~~~~~~~~~~~~~~~~ //
    vertShaderSource = R"(
    #version 400

    in vec3 aPos;

    uniform mat4 projection;
    uniform mat4 view;

    out vec3 TexCoords;
    
    void main()
    {
        TexCoords = vec3(aPos.x, aPos.y, aPos.z);
        gl_Position = projection * view * vec4(aPos, 1.0);
        gl_Position.z = gl_Position.w;
    }
    )";

    fragShaderSource = R"(
    #version 400

    #define PI 3.14159265359

    in vec3 TexCoords;

    uniform vec3 ZenithColour;
    uniform vec3 HorizonColour;
    uniform vec3 GroundColour;

    //uniform float ZenithExponent;
    //uniform float GroundExponent;

    //uniform float HorizonFalloff;
    
    out vec4 OutColour;

    float hash(ivec3 p)
    {
        uint x = uint(p.x);
        uint y = uint(p.y);
        uint z = uint(p.z);

        uint h =
            x * 1664525u +
            y * 1013904223u +
            z * 374761393u;

        h ^= h >> 16;
        h *= 2246822519u;
        h ^= h >> 13;
        h *= 3266489917u;
        h ^= h >> 16;

        return float(h) / 4294967295.0;
    }


    // ------------------------------------------------------------
    // Convert direction -> cubemap face + UV
    //
    // UV is in [0,1].
    // ------------------------------------------------------------

    vec2 directionToCubeUV(vec3 d, out int face)
    {
        vec3 a = abs(d);

        if (a.x >= a.y && a.x >= a.z)
        {
            if (d.x > 0.0)
            {
                // +X
                face = 0;

                return vec2(
                    -d.z / a.x,
                     d.y / a.x
                ) * 0.5 + 0.5;
            }
            else
            {
                // -X
                face = 1;

                return vec2(
                     d.z / a.x,
                     d.y / a.x
                ) * 0.5 + 0.5;
            }
        }

        if (a.y >= a.x && a.y >= a.z)
        {
            if (d.y > 0.0)
            {
                // +Y
                face = 2;

                return vec2(
                     d.x / a.y,
                    -d.z / a.y
                ) * 0.5 + 0.5;
            }
            else
            {
                // -Y
                face = 3;

                return vec2(
                     d.x / a.y,
                     d.z / a.y
                ) * 0.5 + 0.5;
            }
        }

        if (d.z > 0.0)
        {
            // +Z
            face = 4;

            return vec2(
                 d.x / a.z,
                 d.y / a.z
            ) * 0.5 + 0.5;
        }
        else
        {
            // -Z
            face = 5;

            return vec2(
                -d.x / a.z,
                 d.y / a.z
            ) * 0.5 + 0.5;
        }
    }


    // ------------------------------------------------------------
    // Convert cubemap face + UV -> direction
    // ------------------------------------------------------------

    vec3 cubeUVToDirection(int face, vec2 uv)
    {
        // Convert [0,1] -> [-1,1]
        vec2 p = uv * 2.0 - 1.0;

        vec3 d;

        if (face == 0)
        {
            // +X
            d = vec3(
                 1.0,
                 p.y,
                -p.x
            );
        }
        else if (face == 1)
        {
            // -X
            d = vec3(
                -1.0,
                 p.y,
                 p.x
            );
        }
        else if (face == 2)
        {
            // +Y
            d = vec3(
                 p.x,
                 1.0,
                -p.y
            );
        }
        else if (face == 3)
        {
            // -Y
            d = vec3(
                 p.x,
                -1.0,
                 p.y
            );
        }
        else if (face == 4)
        {
            // +Z
            d = vec3(
                 p.x,
                 p.y,
                 1.0
            );
        }
        else
        {
            // -Z
            d = vec3(
                -p.x,
                 p.y,
                -1.0
            );
        }

        return normalize(d);
    }

    float rand(vec2 co) {
        return fract(sin(dot(co, vec2(12.9898, 78.233))) * 43758.5453);
    }

    

    vec2 getSkyboxUV(vec3 dir) {
        // 1. Normalize the direction vector
        vec3 d = normalize(dir);
    
        // 2. Calculate longitude (-PI to PI) and latitude (-PI/2 to PI/2)
        float lon = atan(d.y, d.x);
        float lat = asin(d.z);
    
        // 3. Map to [0.0, 1.0] range
        float u = (lon + PI) / (2.0 * PI);
        float v = (lat + (PI / 2.0)) / PI;
    
        return vec2(u, v);
    }

    void main()
    {

        vec3 dir = normalize(TexCoords);

        float height = dir.z;
        vec3 skyColour = vec3(1.0, 1.0, 1.0);

        if (height >= 0.0)
        {
            //float t = pow(height, ZenithExponent);
            float t = smoothstep(0.0, 1.0, height);
            skyColour = mix(HorizonColour, ZenithColour, t);            
        }
        else
        {
            //float t = pow(-height, GroundExponent);
            float t = smoothstep(0.0, -1.0, height);;
            skyColour = mix(HorizonColour, GroundColour, t);
        }

        //float horizonDistance = abs(height);

        //float horizonFactor = exp(-horizonDistance * HorizonFalloff);
        
        //skyColour = mix(skyColour, HorizonColour, horizonFactor * 0.25);

        // Noise
        float noise = rand(dir.xz);

        noise = noise - 0.5;        

        skyColour = skyColour + (noise / 255.0);

        // Stars
        const float GRID_SIZE = 512.0;
    
        const float STAR_PROBABILITY = 0.0005;

        int face;
        vec2 cubeUV = directionToCubeUV(dir, face);

        vec2 gridPosition = cubeUV * GRID_SIZE;

        ivec2 cell = ivec2(floor(gridPosition));

        ivec3 hashCell = ivec3(cell, face);

        float starRandom = hash(hashCell);

        if (starRandom < STAR_PROBABILITY)
        {
            // ----------------------------------------------------
            // Generate random star position inside the cell
            // ----------------------------------------------------

            float randomX =
                hash(hashCell + ivec3(17, 53, 101));

            float randomY =
                hash(hashCell + ivec3(71, 29, 137));

            vec2 localPosition =
                mix(
                    vec2(0.15),
                    vec2(0.85),
                    vec2(randomX, randomY)
                );

            vec2 starUV =
                (vec2(cell) + localPosition) / GRID_SIZE;


            // ----------------------------------------------------
            // Convert star position back into a 3D direction
            // ----------------------------------------------------

            vec3 starDirection =
                cubeUVToDirection(face, starUV);


            // ----------------------------------------------------
            // Angular distance from star
            // ----------------------------------------------------

            float cosAngle =
                dot(dir, starDirection);


            // Convert our desired angular radius into a
            // cosine threshold.
            //
            // Larger value = smaller star.
            const float STAR_RADIUS = 0.0015;

            float cosRadius =
                cos(STAR_RADIUS);

            float star =
                smoothstep(
                    cosRadius,
                    1.0,
                    cosAngle
                );


            // ----------------------------------------------------
            // Random star brightness
            // ----------------------------------------------------

            float brightnessRandom =
                hash(hashCell + ivec3(113, 7, 211));

            float brightness =
                mix(
                    0.5,
                    1.5,
                    brightnessRandom
                );

            skyColour +=
                star *
                brightness *
                vec3(1.0);

        }
        //vec2 st = getSkyboxUV(dir);


        //vec2 grid = st * 100.0;
        //vec2 cell = floor(grid);
        //vec2 localPos = fract(grid);
        //
        //float rnd = rand(cell);
        //
        //if (rnd > 0.95)
        //{
        //    float dist = length(localPos - 0.5);

        //    float star = smoothstep(0.15, 0.0, dist);

        //    skyColour += vec3(star);
        //}

        OutColour = vec4(skyColour, 1.0);
    }
    )";

    m_ProceduralSkyShader = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    // ~~~~~~~~~~~~~~~~~~~~~Debug line shader code~~~~~~~~~~~~~~~~~~~~~ //
    vertShaderSource = R"(
	#version 400

	uniform mat4x4 Camera;	

	in vec3 VertPosition;
    in vec4 Colour;

	smooth out vec4 FragColour;

	void main()
	{
		gl_Position = Camera * vec4(VertPosition, 1.0);
		FragColour = Colour;
	}
	)";

    fragShaderSource = R"(
	#version 400

	in vec4 FragColour;
	
	out vec4 OutColour;

	void main()
	{
		OutColour = FragColour;
	}
	)";

    m_DebugLineShader = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    // ~~~~~~~~~~~~~~~~~~~~~GUI shader code~~~~~~~~~~~~~~~~~~~~~ //
    vertShaderSource = R"(
    #version 400
    
    uniform mat4x4 Projection;

    in vec3 VertPosition;
    in vec2 VertUV;

    smooth out vec2 FragUV;

    void main()
    {
        gl_Position = Projection * vec4(VertPosition, 1.0);
        FragUV = VertUV;    
    }
    )";

    fragShaderSource = R"(
    #version 400

    uniform sampler2D Texture;
    
	//uniform vec2 WindowSize;
    
    smooth in vec2 FragUV;	

    out vec4 OutColour;

    void main()
    {
        vec4 textureAt = texture(Texture, FragUV);
        OutColour = textureAt;
    	
        // TEMP (Fraser): Super basic crosshair 
        //      if (gl_FragCoord.x > (WindowSize.x / 2.0) - 4.0 && gl_FragCoord.x < (WindowSize.x / 2.0) + 4.0 && 
		//	gl_FragCoord.y > (WindowSize.y / 2.0) - 4.0 && gl_FragCoord.y < (WindowSize.y / 2.0) + 4.0)
		//{
		//	OutColour.r = OutColour.r > 0.5 ? 0.0 : 1.0;
		//	OutColour.g = OutColour.g > 0.5 ? 0.0 : 1.0;
		//	OutColour.b = OutColour.b > 0.5 ? 0.0 : 1.0;
		//} 
    }
    
    )";

    m_UIShader = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    // GBuffer stuff

    // ~~~~~~~~~~~~~~~~~~~~~GBuffer shader code~~~~~~~~~~~~~~~~~~~~~ //
    vertShaderSource = R"(
    #version 400

	uniform mat4x4 Transformation;
	uniform mat4x4 Camera;

	in vec4 VertPosition;
	in vec4 VertNormal;
	in vec4 VertColour;
	in vec2 VertUV;

    smooth out vec3 FragPosition;
	smooth out vec3 FragNormal;
    smooth out vec4 FragColour;
	smooth out vec2 FragUV;

    void main()
    {
        gl_Position = (Camera * Transformation) * VertPosition;

        FragPosition = vec3(Transformation * VertPosition);
        FragNormal = mat3(transpose(inverse(Transformation))) * VertNormal.xyz;
        FragColour = VertColour;
        FragUV = VertUV;
    }

    )";

    fragShaderSource = R"(
    #version 400

    //out vec4 OutColour;
    layout (location = 0) out vec4 gPosition;
    layout (location = 1) out vec4 gNormal;
    layout (location = 2) out vec4 gAlbedo;
    layout (location = 3) out vec4 gMetallic;
    layout (location = 4) out vec4 gRoughness;
    layout (location = 5) out vec4 gAO;

    smooth in vec3 FragPosition;
    smooth in vec3 FragNormal;   
    smooth in vec4 FragColour;	 
    smooth in vec2 FragUV;

    uniform sampler2D AlbedoMap;
    uniform sampler2D NormalMap;
    uniform sampler2D MetallicMap;
    uniform sampler2D RoughnessMap;
    uniform sampler2D AOMap;

    uniform vec3 CameraPos;

    mat3 cotangent_frame( vec3 N, vec3 p, vec2 uv )
    {
        // get edge vectors of the pixel triangle
        vec3 dp1 = dFdx( p );
        vec3 dp2 = dFdy( p );
        vec2 duv1 = dFdx( uv );
        vec2 duv2 = dFdy( uv );
 
        // solve the linear system
        vec3 dp2perp = cross( dp2, N );
        vec3 dp1perp = cross( N, dp1 );
        vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
        vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
 
        // construct a scale-invariant frame 
        float invmax = inversesqrt( max( dot(T,T), dot(B,B) ) );
        return mat3( T * invmax, B * invmax, N );
    }

    vec3 perturb_normal( vec3 N, vec3 V, vec2 texcoord )
    {
        // assume N, the interpolated vertex normal and 
        // V, the view vector (vertex to eye)
        vec3 map = texture2D( NormalMap, texcoord ).xyz;
        map = normalize(map * 2.0 - 1.0);
        mat3 TBN = cotangent_frame( N, -V, texcoord );
        return normalize( TBN * map );
    }

    void main()
    {
        vec3 ViewVector = CameraPos - FragPosition;       
       
        gPosition = vec4(FragPosition, 1.0);
        gAlbedo = texture(AlbedoMap, FragUV);
        gMetallic = texture(MetallicMap, FragUV);
        gRoughness = texture(RoughnessMap, FragUV);
        gAO = texture(AOMap, FragUV);

        
        vec3 Normal = perturb_normal(normalize(FragNormal), ViewVector, FragUV);
        gNormal = vec4(Normal, 1.0);
        //vec3 Normal = normalize(FragNormal);
        //gNormal = vec4(Normal, 1.0 + tiny);
    }   
        
    )";

    m_GBufferShader = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    // ~~~~~~~~~~~~~~~~~~~~~GBuffer lighting shader code~~~~~~~~~~~~~~~~~~~~~ //
    vertShaderSource = R"(
    #version 400

    in vec2 VertPosition;
    in vec2 VertUV;

    smooth out vec2 FragUV;

    void main()
    {
        gl_Position = vec4(VertPosition, 0.0, 1.0);
        FragUV = VertUV;    
    }

    )";

    fragShaderSource = R"(
    #version 400

    out vec4 OutColour;

    smooth in vec2 FragUV;

    uniform sampler2D gPosition;
    uniform sampler2D gNormal;
    uniform sampler2D gAlbedo;
    uniform sampler2D gMetallic;
    uniform sampler2D gRoughness;
    uniform sampler2D gAO;

    uniform samplerCube SkyBox;	
    
	uniform vec3 SunDirection;
    uniform vec3 SunColour;

    uniform vec3 CameraPos;

    const float PI = 3.14159265359;
    // ----------------------------------------------------------------------------
    float DistributionGGX(vec3 N, vec3 H, float roughness)
    {
        float a = roughness*roughness;
        float a2 = a*a;
        float NdotH = max(dot(N, H), 0.0);
        float NdotH2 = NdotH*NdotH;

        float nom   = a2;
        float denom = (NdotH2 * (a2 - 1.0) + 1.0);
        denom = PI * denom * denom;

        return nom / denom;
    }
    // ----------------------------------------------------------------------------
    float GeometrySchlickGGX(float NdotV, float roughness)
    {
        float r = (roughness + 1.0);
        float k = (r*r) / 8.0;

        float nom   = NdotV;
        float denom = NdotV * (1.0 - k) + k;

        return nom / denom;
    }
    // ----------------------------------------------------------------------------
    float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness)
    {
        float NdotV = max(dot(N, V), 0.0);
        float NdotL = max(dot(N, L), 0.0);
        float ggx2 = GeometrySchlickGGX(NdotV, roughness);
        float ggx1 = GeometrySchlickGGX(NdotL, roughness);

        return ggx1 * ggx2;
    }

    // ----------------------------------------------------------------------------
    vec3 fresnelSchlick(float cosTheta, vec3 F0)
    {
        return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
    }

    void main()
    {
        vec3 Position = texture(gPosition, FragUV).xyz;
        vec3 Normal = texture(gNormal, FragUV).xyz;
        vec3 Albedo = texture(gAlbedo, FragUV).xyz;
        float Metallic = texture(gMetallic, FragUV).r;
        float Roughness = texture(gRoughness, FragUV).g;
        float AO = texture(gAO, FragUV).r;        

        vec3 N = normalize(Normal);
        vec3 V = normalize(CameraPos - Position);        

        // calculate reflectance at normal incidence; if dia-electric (like plastic) use F0 
        // of 0.04 and if it's a metal, use the albedo color as F0 (metallic workflow)    
        vec3 F0 = vec3(0.04); 
        F0 = mix(F0, Albedo, Metallic);

        // reflectance equation
        vec3 Lo = vec3(0.0);

        // Directional light
        vec3 L = -SunDirection;
        vec3 H = normalize(V + L);
        //float distance = 0.35;
        //float attenuation = 1.0 / (distance * distance);
        vec3 radiance = SunColour * 3.0;

        // Cook-Torrance BRDF
        float NDF = DistributionGGX(N, H, Roughness);   
        float G   = GeometrySmith(N, V, L, Roughness);      
        vec3 F    = fresnelSchlick(clamp(dot(H, V), 0.0, 1.0), F0);
    
        vec3 numerator    = NDF * G * F; 
        float denominator = 4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) + 0.0001; // + 0.0001 to prevent divide by zero
        vec3 specular = numerator / denominator;    

        // kS is equal to Fresnel
        vec3 kS = F;
        // for energy conservation, the diffuse and specular light can't
        // be above 1.0 (unless the surface emits light); to preserve this
        // relationship the diffuse component (kD) should equal 1.0 - kS.
        vec3 kD = vec3(1.0) - kS;
        // multiply kD by the inverse metalness such that only non-metals 
        // have diffuse lighting, or a linear blend if partly metal (pure metals
        // have no diffuse light).
        kD *= 1.0 - Metallic;	  

        // scale light by NdotL
        float NdotL = max(dot(N, L), 0.0);        

        // add to outgoing radiance Lo
        Lo += (kD * Albedo / PI + specular) * radiance * NdotL;  // note that we already multiplied the BRDF by the Fresnel (kS) so we won't multiply by kS again    

        // ambient lighting (note that the next IBL tutorial will replace 
        // this ambient lighting with environment lighting).
        
        vec3 I = normalize(Position - CameraPos);
        vec3 R = reflect(I, normalize(Normal));
        vec3 reflectColour = texture(SkyBox, R).rgb * Metallic;
        vec3 ambient = max(reflectColour, vec3(0.25)) * Albedo * AO;

        float shadow = 0.0;//ShadowCalculation(FragPosLightSpace);
        vec3 color = ambient + (1.0 - shadow) * Lo;

        // HDR tonemapping
        //color = color / (color + vec3(1.0));
        // gamma correct
        //color = pow(color, vec3(1.0/2.2)); 


        //float randomTiny = 0.0001 * (Position.x + Normal.x + Albedo.x + Metallic + Roughness + AO + SunDirection.x + SunColour.r + CameraPos.x);
        
        //Normal = normalize(Normal * 2.0 - 1);
        //OutColour = vec4((Albedo + randomTiny) * dot(N, -SunDirection), 1.0);
        
        OutColour = vec4(color, 1.0);   
    }   
        
    )";

    m_GBufferOldLightingShader = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    // ~~~~~~~~~~~~~~~~~~~~~GBuffer sky shader code~~~~~~~~~~~~~~~~~~~~~ //
    vertShaderSource = R"(
    #version 400

    in vec2 VertPosition;
    in vec2 VertUV;

    smooth out vec2 FragUV;

    void main()
    {
        gl_Position = vec4(VertPosition, 0.0, 1.0);
        FragUV = VertUV;    
    }

    )";

    fragShaderSource = R"(
    #version 400

    out vec4 OutColour;

    smooth in vec2 FragUV;

    uniform sampler2D gSky;
    
    void main()
    {
        vec4 Sky = texture(gSky, FragUV);

        OutColour = Sky;
    }   
        
    )";
    m_GBufferSkyShader = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    // ~~~~~~~~~~~~~~~~~~~~~GBuffer debug shader code~~~~~~~~~~~~~~~~~~~~~ //
    vertShaderSource = R"(
    #version 400

    in vec2 VertPosition;
    in vec2 VertUV;

    smooth out vec2 FragUV;

    void main()
    {
        gl_Position = vec4(VertPosition, 0.0, 1.0);
        FragUV = VertUV;    
    }

    )";

    fragShaderSource = R"(
    #version 400

    out vec4 OutColour;

    smooth in vec2 FragUV;

    uniform sampler2D gDebug;
    
    void main()
    {
        vec4 Col = texture(gDebug, FragUV);

        OutColour = Col;
    }   
        
    )";
    m_GBufferDebugShader = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    // ~~~~~~~~~~~~~~~~~~~~~GBuffer directional light shader code~~~~~~~~~~~~~~~~~~~~~ //
    vertShaderSource = R"(
    #version 400

    in vec2 VertPosition;
    in vec2 VertUV;

    smooth out vec2 FragUV;

    void main()
    {
        gl_Position = vec4(VertPosition, 0.0, 1.0);
        FragUV = VertUV;    
    }

    )";

    fragShaderSource = R"(
    #version 400

    // Array of const vec2 pixel offsets for sampling the depth map when calculating shadows
    const vec2 poissonDisk[16] = vec2[](
    vec2(-0.94201624, -0.39906216),
    vec2(0.94558609, -0.76890725),
    vec2(-0.094184101, -0.92938870),
    vec2(0.34495938, 0.29387760),
    vec2(-0.91588581, 0.45771432),
    vec2(-0.81544232, -0.87912464),
    vec2(-0.38277543, 0.27676845),
    vec2(0.97484398, 0.75648379),
    vec2(0.44323325, -0.97511554),
    vec2(0.53742981, -0.47373420),
    vec2(-0.26496911, -0.41893023),
    vec2(0.79197514, 0.19090188),
    vec2(-0.24188840, 0.99706507),
    vec2(-0.81409955, 0.91437590),
    vec2(0.19984126, 0.78641367),
    vec2(0.14383161, -0.14100790)
    );

    out vec4 OutColour;

    smooth in vec2 FragUV;

    uniform sampler2D gPosition;
    uniform sampler2D gNormal;
    uniform sampler2D gAlbedo;
    uniform sampler2D gMetallic;
    uniform sampler2D gRoughness;
    uniform sampler2D gAO;

    uniform samplerCube SkyBox;	

    uniform sampler2D ShadowMap;    
    uniform mat4x4 LightSpaceMatrix;

	uniform vec3 SunDirection;
    uniform vec3 SunColour;
    
    uniform float ShadowBlurMult;
    
    uniform vec3 CameraPos;
    
    const float PI = 3.14159265359;

    // Get random rotation for sampling shadow map
    float random(vec3 st) {
        return fract(sin(dot(st.xy, vec2(12.9898, 78.233))) * 43758.5453123 + st.z);
    }

    // ----------------------------------------------------------------------------
    float DistributionGGX(vec3 N, vec3 H, float roughness)
    {
        float a = roughness*roughness;
        float a2 = a*a;
        float NdotH = max(dot(N, H), 0.0);
        float NdotH2 = NdotH*NdotH;

        float nom   = a2;
        float denom = (NdotH2 * (a2 - 1.0) + 1.0);
        denom = PI * denom * denom;

        return nom / denom;
    }
    // ----------------------------------------------------------------------------
    float GeometrySchlickGGX(float NdotV, float roughness)
    {
        float r = (roughness + 1.0);
        float k = (r*r) / 8.0;

        float nom   = NdotV;
        float denom = NdotV * (1.0 - k) + k;

        return nom / denom;
    }
    // ----------------------------------------------------------------------------
    float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness)
    {
        float NdotV = max(dot(N, V), 0.0);
        float NdotL = max(dot(N, L), 0.0);
        float ggx2 = GeometrySchlickGGX(NdotV, roughness);
        float ggx1 = GeometrySchlickGGX(NdotL, roughness);

        return ggx1 * ggx2;
    }

    // ----------------------------------------------------------------------------
    vec3 fresnelSchlick(float cosTheta, vec3 F0)
    {
        return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
    }

    float ShadowCalculation(vec4 fragPosLightSpace, vec3 FragNormal, vec3 FragPos)
    {
        // perform perspective divide
        vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;
        // transform to [0,1] range
        projCoords = projCoords * 0.5 + 0.5;
        
        // get depth of current fragment from light's perspective
        float currentDepth = projCoords.z;
        
        vec3 sun = vec3(-SunDirection.x, -SunDirection.y, -SunDirection.z);      
        float bias = max(0.0009 * (1.0 - dot(FragNormal.xyz, sun)), 0.0002);         
        
        float totalShadow = 0.0;
        float randomRotation = random(FragPos);
        for (int i = 0; i < 16; ++i)
        {
            vec2 offset = (poissonDisk[i] / 4000.0) * ShadowBlurMult;
            // Rotate offset by random rotation
            float angle = randomRotation * 2.0 * PI;
            float cosAngle = cos(angle);
            float sinAngle = sin(angle);
            vec2 rotatedOffset = vec2(
                offset.x * cosAngle - offset.y * sinAngle,
                offset.x * sinAngle + offset.y * cosAngle
            );
            float closestDepth = texture(ShadowMap, projCoords.xy + rotatedOffset).r; 
            totalShadow += currentDepth - bias > closestDepth ? 1.0 : 0.0;
        }
        totalShadow /= 16.0;        

        if (projCoords.z > 1.0)
        {
            totalShadow = 0.0;
        }

        return totalShadow;
    }

    void main()
    {
        vec3 Position = texture(gPosition, FragUV).xyz;
        vec3 Normal = texture(gNormal, FragUV).xyz;
        vec3 Albedo = texture(gAlbedo, FragUV).xyz;
        float Metallic = texture(gMetallic, FragUV).r;
        float Roughness = texture(gRoughness, FragUV).g;
        float AO = texture(gAO, FragUV).r;        

        vec3 N = normalize(Normal);
        vec3 V = normalize(CameraPos - Position);        

        // calculate reflectance at normal incidence; if dia-electric (like plastic) use F0 
        // of 0.04 and if it's a metal, use the albedo color as F0 (metallic workflow)    
        vec3 F0 = vec3(0.04); 
        F0 = mix(F0, Albedo, Metallic);

        // reflectance equation
        vec3 Lo = vec3(0.0);

        // Directional light
        vec3 L = -SunDirection;
        vec3 H = normalize(V + L);
        //float distance = 0.35;
        //float attenuation = 1.0 / (distance * distance);
        vec3 radiance = SunColour * 3.0;

        // Cook-Torrance BRDF
        float NDF = DistributionGGX(N, H, Roughness);   
        float G   = GeometrySmith(N, V, L, Roughness);      
        vec3 F    = fresnelSchlick(clamp(dot(H, V), 0.0, 1.0), F0);
    
        vec3 numerator    = NDF * G * F; 
        float denominator = 4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) + 0.0001; // + 0.0001 to prevent divide by zero
        vec3 specular = numerator / denominator;    

        // kS is equal to Fresnel
        vec3 kS = F;
        // for energy conservation, the diffuse and specular light can't
        // be above 1.0 (unless the surface emits light); to preserve this
        // relationship the diffuse component (kD) should equal 1.0 - kS.
        vec3 kD = vec3(1.0) - kS;
        // multiply kD by the inverse metalness such that only non-metals 
        // have diffuse lighting, or a linear blend if partly metal (pure metals
        // have no diffuse light).
        kD *= 1.0 - Metallic;	  

        // scale light by NdotL
        float NdotL = max(dot(N, L), 0.0);        

        vec4 FragPosLightSpace = LightSpaceMatrix * vec4(Position, 1.0);
        float shadow = ShadowCalculation(FragPosLightSpace, Normal, Position);

        // add to outgoing radiance Lo
        Lo += (kD / PI + specular) * radiance * NdotL;  // note that we already multiplied the BRDF by the Fresnel (kS) so we won't multiply by kS again

        //float randomTiny = 0.000001 * (Position.x + Normal.x + Albedo.x + Metallic + Roughness + AO + SunDirection.x + SunColour.r + CameraPos.x);
        vec3 color = (1.0 - shadow) * Lo * AO;
        OutColour = vec4(color, 1.0); 
    }   
        
    )";
    m_GBufferDirectionalLightShader = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    // ~~~~~~~~~~~~~~~~~~~~~GBuffer point light shader code (no shadows)~~~~~~~~~~~~~~~~~~~~~ //
    vertShaderSource = R"(
    #version 400

    in vec2 VertPosition;
    in vec2 VertUV;

    smooth out vec2 FragUV;

    void main()
    {
        gl_Position = vec4(VertPosition, 0.0, 1.0);
        FragUV = VertUV;    
    }

    )";

    fragShaderSource = R"(
    #version 400

    out vec4 OutColour;

    smooth in vec2 FragUV;

    uniform sampler2D gPosition;
    uniform sampler2D gNormal;
    uniform sampler2D gAlbedo;
    uniform sampler2D gMetallic;
    uniform sampler2D gRoughness;
    uniform sampler2D gAO;

    uniform samplerCube SkyBox;	
 
    uniform vec3 LightPosition;
    uniform vec3 LightColour;

    uniform vec3 CameraPos;
    
    const float PI = 3.14159265359;
    // ----------------------------------------------------------------------------
    float DistributionGGX(vec3 N, vec3 H, float roughness)
    {
        float a = roughness*roughness;
        float a2 = a*a;
        float NdotH = max(dot(N, H), 0.0);
        float NdotH2 = NdotH*NdotH;

        float nom   = a2;
        float denom = (NdotH2 * (a2 - 1.0) + 1.0);
        denom = PI * denom * denom;

        return nom / denom;
    }
    // ----------------------------------------------------------------------------
    float GeometrySchlickGGX(float NdotV, float roughness)
    {
        float r = (roughness + 1.0);
        float k = (r*r) / 8.0;

        float nom   = NdotV;
        float denom = NdotV * (1.0 - k) + k;

        return nom / denom;
    }
    // ----------------------------------------------------------------------------
    float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness)
    {
        float NdotV = max(dot(N, V), 0.0);
        float NdotL = max(dot(N, L), 0.0);
        float ggx2 = GeometrySchlickGGX(NdotV, roughness);
        float ggx1 = GeometrySchlickGGX(NdotL, roughness);

        return ggx1 * ggx2;
    }

    // ----------------------------------------------------------------------------
    vec3 fresnelSchlick(float cosTheta, vec3 F0)
    {
        return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
    }

    void main()
    {
        vec3 Position = texture(gPosition, FragUV).xyz;
        vec3 Normal = texture(gNormal, FragUV).xyz;
        vec3 Albedo = texture(gAlbedo, FragUV).xyz;
        float Metallic = texture(gMetallic, FragUV).r;
        float Roughness = texture(gRoughness, FragUV).g;
        float AO = texture(gAO, FragUV).r;        

        vec3 N = normalize(Normal);
        vec3 V = normalize(CameraPos - Position);        

        // calculate reflectance at normal incidence; if dia-electric (like plastic) use F0 
        // of 0.04 and if it's a metal, use the albedo color as F0 (metallic workflow)    
        vec3 F0 = vec3(0.04); 
        F0 = mix(F0, Albedo, Metallic);

        // reflectance equation
        vec3 Lo = vec3(0.0);

        // calculate per-light radiance
        vec3 L = normalize(LightPosition - Position);
        vec3 H = normalize(V + L);
        float distance = length(LightPosition - Position);
        float attenuation = 1.0 / (distance * distance);
        //float linear = 0.001;
        //float quadratic = 0.02;
        //float attenuation = 1.0 / (1.0 + linear * distance + quadratic * distance * distance);
        attenuation *= 20.0;
        vec3 radiance = LightColour * attenuation;

        // Cook-Torrance BRDF
        float NDF = DistributionGGX(N, H, Roughness);   
        float G   = GeometrySmith(N, V, L, Roughness);      
        vec3 F    = fresnelSchlick(clamp(dot(H, V), 0.0, 1.0), F0);
    
        vec3 numerator    = NDF * G * F; 
        float denominator = 4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) + 0.0001; // + 0.0001 to prevent divide by zero
        vec3 specular = numerator / denominator;    

        // kS is equal to Fresnel
        vec3 kS = F;
        // for energy conservation, the diffuse and specular light can't
        // be above 1.0 (unless the surface emits light); to preserve this
        // relationship the diffuse component (kD) should equal 1.0 - kS.
        vec3 kD = vec3(1.0) - kS;
        // multiply kD by the inverse metalness such that only non-metals 
        // have diffuse lighting, or a linear blend if partly metal (pure metals
        // have no diffuse light).
        kD *= 1.0 - Metallic;	  

        // scale light by NdotL
        float NdotL = max(dot(N, L), 0.0);        

        // add to outgoing radiance Lo
        Lo += (kD / PI + specular) * radiance * NdotL;  // note that we already multiplied the BRDF by the Fresnel (kS) so we won't multiply by kS again

        //float randomTiny = 0.000001 * (Position.x + Normal.x + Albedo.x + Metallic + Roughness + AO + SunDirection.x + SunColour.r + CameraPos.x);
        
        OutColour = vec4(Lo * AO, 1.0); 
    }   
        
    )";
    m_GBufferPointLightShader = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    // ~~~~~~~~~~~~~~~~~~~~~GBuffer point light shader code (with shadows)~~~~~~~~~~~~~~~~~~~~~ //
    //vertShaderSource = R"(
    //#version 400

    //in vec2 VertPosition;
    //in vec2 VertUV;

    //smooth out vec2 FragUV;

    //void main()
    //{
    //    gl_Position = vec4(VertPosition, 0.0, 1.0);
    //    FragUV = VertUV;    
    //}

    //)";

    vertShaderSource = R"(
    #version 400
    
    uniform mat4x4 Transformation;
	uniform mat4x4 Camera;

    in vec4 VertPosition;


    void main()
    {
        gl_Position = (Camera * Transformation) * VertPosition;
    }

    )";

    fragShaderSource = R"(
    #version 400

    // Array of const vec2 pixel offsets for sampling the depth map when calculating shadows
    const vec2 poissonDisk[16] = vec2[](
    vec2(-0.94201624, -0.39906216),
    vec2(0.94558609, -0.76890725),
    vec2(-0.094184101, -0.92938870),
    vec2(0.34495938, 0.29387760),
    vec2(-0.91588581, 0.45771432),
    vec2(-0.81544232, -0.87912464),
    vec2(-0.38277543, 0.27676845),
    vec2(0.97484398, 0.75648379),
    vec2(0.44323325, -0.97511554),
    vec2(0.53742981, -0.47373420),
    vec2(-0.26496911, -0.41893023),
    vec2(0.79197514, 0.19090188),
    vec2(-0.24188840, 0.99706507),
    vec2(-0.81409955, 0.91437590),
    vec2(0.19984126, 0.78641367),
    vec2(0.14383161, -0.14100790)
    );
    
    //smooth in vec2 FragUV;
    out vec4 OutColour;

    uniform vec2 Resolution;

    uniform sampler2D gPosition;
    uniform sampler2D gNormal;
    uniform sampler2D gAlbedo;
    uniform sampler2D gMetallic;
    uniform sampler2D gRoughness;
    uniform sampler2D gAO;

    //uniform samplerCube SkyBox;	
    uniform samplerCube ShadowMap; 

    uniform vec3 LightPosition;
    uniform vec3 LightColour;

    uniform float LightRadius;

    uniform vec3 CameraPos;
    
    uniform float FarPlane;
    
    const float PI = 3.14159265359;

    // Get random rotation for sampling shadow map
    float random(vec3 st) {
        return fract(sin(dot(st.xy, vec2(12.9898, 78.233))) * 43758.5453123 + st.z);
    }

    // ----------------------------------------------------------------------------
    float DistributionGGX(vec3 N, vec3 H, float roughness)
    {
        float a = roughness*roughness;
        float a2 = a*a;
        float NdotH = max(dot(N, H), 0.0);
        float NdotH2 = NdotH*NdotH;

        float nom   = a2;
        float denom = (NdotH2 * (a2 - 1.0) + 1.0);
        denom = PI * denom * denom;

        return nom / denom;
    }
    // ----------------------------------------------------------------------------
    float GeometrySchlickGGX(float NdotV, float roughness)
    {
        float r = (roughness + 1.0);
        float k = (r*r) / 8.0;

        float nom   = NdotV;
        float denom = NdotV * (1.0 - k) + k;

        return nom / denom;
    }
    // ----------------------------------------------------------------------------
    float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness)
    {
        float NdotV = max(dot(N, V), 0.0);
        float NdotL = max(dot(N, L), 0.0);
        float ggx2 = GeometrySchlickGGX(NdotV, roughness);
        float ggx1 = GeometrySchlickGGX(NdotL, roughness);

        return ggx1 * ggx2;
    }

    // ----------------------------------------------------------------------------
    vec3 fresnelSchlick(float cosTheta, vec3 F0)
    {
        return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
    }

    float ShadowCalculation(vec3 FragPos, vec3 LightPos, vec3 Normal)
    {
        vec3 fragToLight = FragPos - LightPos;
        vec3 lightDir = normalize(fragToLight);
        float bias = max(0.0009 * (1.0 - dot(Normal, lightDir)), 0.0002);         

        //float currentDepth = length(fragToLight);        

        //float totalShadow = 0.0;

        //for (int i = 0; i < 16; ++i)
        //{
        //    // Rotate sampling offset by random rotation
        //    float randomRotation = random(FragPos);
        //    float angle = randomRotation * 2.0 * PI;
        //    float cosAngle = cos(angle);
        //    float sinAngle = sin(angle);
        //    vec2 offset = (poissonDisk[i] / 512.0);
        //    vec2 rotatedOffset = vec2(
        //        offset.x * cosAngle - offset.y * sinAngle,
        //        offset.x * sinAngle + offset.y * cosAngle
        //    );
        //    float closestDepth = texture(ShadowMap, lightDir + vec3(rotatedOffset, 0.0)).r * FarPlane;
        //    totalShadow += currentDepth - bias > closestDepth ? 1.0 : 0.0;
        //}
        //totalShadow /= 16.0;
        //return totalShadow;        
        

        float closestDepth = texture(ShadowMap, lightDir).r * FarPlane; 

        float currentDepth = length(fragToLight);
        
        float shadow = currentDepth - bias > closestDepth ? 1.0 : 0.0;  
        
        return shadow;
        
        //float tex = closestDepth;
        //return tex;
    }

    void main()
    {
        vec2 FragUV = gl_FragCoord.xy / Resolution;

        vec3 Position = texture(gPosition, FragUV).xyz;
        vec3 Normal = texture(gNormal, FragUV).xyz;
        vec3 Albedo = texture(gAlbedo, FragUV).xyz;
        float Metallic = texture(gMetallic, FragUV).r;
        float Roughness = texture(gRoughness, FragUV).g;
        float AO = texture(gAO, FragUV).r;        

        vec3 N = normalize(Normal);
        vec3 V = normalize(CameraPos - Position);        

        // calculate reflectance at normal incidence; if dia-electric (like plastic) use F0 
        // of 0.04 and if it's a metal, use the albedo color as F0 (metallic workflow)    
        vec3 F0 = vec3(0.04); 
        F0 = mix(F0, Albedo, Metallic);

        // reflectance equation
        vec3 Lo = vec3(0.0);

        // calculate per-light radiance
        vec3 L = normalize(LightPosition - Position);
        vec3 H = normalize(V + L);
        float distance = length(LightPosition - Position);
        
        // calculate attenuation
        float attenuation = 1.0;      
        attenuation = smoothstep(LightRadius, 0.0, distance);
        
        vec3 radiance = LightColour * attenuation;
        float randomTiny = (random(Position) - 0.5) * 0.05;
        radiance += randomTiny;


        // Cook-Torrance BRDF
        float NDF = DistributionGGX(N, H, Roughness);   
        float G   = GeometrySmith(N, V, L, Roughness);      
        vec3 F    = fresnelSchlick(clamp(dot(H, V), 0.0, 1.0), F0);
    
        vec3 numerator    = NDF * G * F; 
        float denominator = 4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) + 0.0001; // + 0.0001 to prevent divide by zero
        vec3 specular = numerator / denominator;    

        // kS is equal to Fresnel
        vec3 kS = F;
        // for energy conservation, the diffuse and specular light can't
        // be above 1.0 (unless the surface emits light); to preserve this
        // relationship the diffuse component (kD) should equal 1.0 - kS.
        vec3 kD = vec3(1.0) - kS;
        // multiply kD by the inverse metalness such that only non-metals 
        // have diffuse lighting, or a linear blend if partly metal (pure metals
        // have no diffuse light).
        kD *= 1.0 - Metallic;	  

        // scale light by NdotL
        float NdotL = max(dot(N, L), 0.0);        

        // add to outgoing radiance Lo
        Lo += (kD / PI + specular) * radiance * NdotL;  // note that we already multiplied the BRDF by the Fresnel (kS) so we won't multiply by kS again

        float shadow = ShadowCalculation(Position, LightPosition, Normal);


        vec3 color = (1.0 - shadow) * Lo * AO;
        OutColour = vec4(color, 1.0); 
        
        //OutColour = vec4(radiance, 1.0);
    }   
        
    )";
    m_GBufferPointLightShaderWithShadow = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    // ~~~~~~~~~~~~~~~~~~~~~GBuffer spot light shader code (with shadows)~~~~~~~~~~~~~~~~~~~~~ //
    //vertShaderSource = R"(
    //#version 400

    //in vec2 VertPosition;
    //in vec2 VertUV;

    //smooth out vec2 FragUV;
    //void main()
    //{
    //    gl_Position = vec4(VertPosition, 0.0, 1.0);
    //    FragUV = VertUV;    
    //}
    //)";

    vertShaderSource = R"(
    #version 400
    
	uniform mat4x4 FrustumMat;
    uniform mat4x4 Camera;

    in vec4 VertPosition;


    void main()
    {
        gl_Position = (Camera * FrustumMat) * VertPosition;
    }

    )";

    fragShaderSource = R"(
    #version 400

    // Array of const vec2 pixel offsets for sampling the depth map when calculating shadows
    const vec2 poissonDisk[16] = vec2[](
    vec2(-0.94201624, -0.39906216),
    vec2(0.94558609, -0.76890725),
    vec2(-0.094184101, -0.92938870),
    vec2(0.34495938, 0.29387760),
    vec2(-0.91588581, 0.45771432),
    vec2(-0.81544232, -0.87912464),
    vec2(-0.38277543, 0.27676845),
    vec2(0.97484398, 0.75648379),
    vec2(0.44323325, -0.97511554),
    vec2(0.53742981, -0.47373420),
    vec2(-0.26496911, -0.41893023),
    vec2(0.79197514, 0.19090188),
    vec2(-0.24188840, 0.99706507),
    vec2(-0.81409955, 0.91437590),
    vec2(0.19984126, 0.78641367),
    vec2(0.14383161, -0.14100790)
    );

    out vec4 OutColour;

    uniform vec2 Resolution;

    uniform sampler2D gPosition;
    uniform sampler2D gNormal;
    uniform sampler2D gAlbedo;
    uniform sampler2D gMetallic;
    uniform sampler2D gRoughness;
    uniform sampler2D gAO;

    uniform sampler2D ShadowMap; 
    uniform mat4x4 LightSpaceMatrix;

    uniform vec3 LightPosition;
    uniform vec3 LightDirection;
    uniform vec3 LightColour;
    uniform float LightRange;

    uniform float InnerAngle;
    uniform float OuterAngle;

    uniform vec3 CameraPos;

    uniform float FarPlane;
    
    const float PI = 3.14159265359;
    
    // Get random rotation for sampling shadow map
    float random(vec3 st) {
        return fract(sin(dot(st.xy, vec2(12.9898, 78.233))) * 43758.5453123 + st.z);
    }
    
    // ----------------------------------------------------------------------------
    float DistributionGGX(vec3 N, vec3 H, float roughness)
    {
        float a = roughness*roughness;
        float a2 = a*a;
        float NdotH = max(dot(N, H), 0.0);
        float NdotH2 = NdotH*NdotH;

        float nom   = a2;
        float denom = (NdotH2 * (a2 - 1.0) + 1.0);
        denom = PI * denom * denom;

        return nom / denom;
    }
    // ----------------------------------------------------------------------------
    float GeometrySchlickGGX(float NdotV, float roughness)
    {
        float r = (roughness + 1.0);
        float k = (r*r) / 8.0;

        float nom   = NdotV;
        float denom = NdotV * (1.0 - k) + k;

        return nom / denom;
    }
    // ----------------------------------------------------------------------------
    float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness)
    {
        float NdotV = max(dot(N, V), 0.0);
        float NdotL = max(dot(N, L), 0.0);
        float ggx2 = GeometrySchlickGGX(NdotV, roughness);
        float ggx1 = GeometrySchlickGGX(NdotL, roughness);

        return ggx1 * ggx2;
    }

    // ----------------------------------------------------------------------------
    vec3 fresnelSchlick(float cosTheta, vec3 F0)
    {
        return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
    }

    float ShadowCalculation(vec4 fragPosLightSpace, vec3 FragNormal, vec3 FragPos)
    {
        // perform perspective divide
        vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;

        // transform to [0,1] range
        projCoords = projCoords * 0.5 + 0.5;
        
        
        // get depth of current fragment from light's perspective
        float currentDepth = length(FragPos - LightPosition) / FarPlane;

        vec3 dir = vec3(-LightDirection.x, -LightDirection.y, -LightDirection.z);      
        float bias = max(0.0009 * (1.0 - dot(FragNormal.xyz, dir)), 0.0002);         

        float totalShadow = 0.0;
        
        for (int i = 0; i < 16; ++i)
        {
            vec2 offset = poissonDisk[i] / 256.0;
            // Rotate offset by random rotation
            float randomRotation = random(FragPos);
            float angle = randomRotation * 2.0 * PI;
            float cosAngle = cos(angle);
            float sinAngle = sin(angle);
            vec2 rotatedOffset = vec2(
                offset.x * cosAngle - offset.y * sinAngle,
                offset.x * sinAngle + offset.y * cosAngle
            );
             // Sample the shadow map with the rotated offset
            float closestDepth = texture(ShadowMap, projCoords.xy + rotatedOffset).r; 

            totalShadow += currentDepth - bias > closestDepth ? 1.0 : 0.0;
        }
        totalShadow /= 16.0;

        return totalShadow;
    }

    void main()
    {
        vec2 FragUV = gl_FragCoord.xy / Resolution;

        vec3 Position = texture(gPosition, FragUV).xyz;
        vec3 Normal = texture(gNormal, FragUV).xyz;
        vec3 Albedo = texture(gAlbedo, FragUV).xyz;
        float Metallic = texture(gMetallic, FragUV).r;
        float Roughness = texture(gRoughness, FragUV).g;
        float AO = texture(gAO, FragUV).r;        

        vec3 N = normalize(Normal);
        vec3 V = normalize(CameraPos - Position);        

        // calculate reflectance at normal incidence; if dia-electric (like plastic) use F0 
        // of 0.04 and if it's a metal, use the albedo color as F0 (metallic workflow)    
        vec3 F0 = vec3(0.04); 
        F0 = mix(F0, Albedo, Metallic);

        // reflectance equation
        vec3 Lo = vec3(0.0);

        // calculate per-light radiance
        vec3 L = normalize(LightPosition - Position);
        //vec3 L = normalize(-LightDirection);
        vec3 H = normalize(V + L);
        float distance = length(LightPosition - Position);
        
        // calculate attenuation        
        float attenuation = 1.0;      
        attenuation = smoothstep(LightRange, 0.0, distance);

        vec3 radiance = LightColour * attenuation;
        
        float randomTiny = (random(Position) - 0.5) * 0.01;
        radiance += randomTiny; // Add a tiny random value to prevent banding

        // Cook-Torrance BRDF
        float NDF = DistributionGGX(N, H, Roughness);   
        float G   = GeometrySmith(N, V, L, Roughness);      
        vec3 F    = fresnelSchlick(clamp(dot(H, V), 0.0, 1.0), F0);
    
        vec3 numerator    = NDF * G * F; 
        float denominator = 4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) + 0.0001; // + 0.0001 to prevent divide by zero
        vec3 specular = numerator / denominator;    

        // kS is equal to Fresnel
        vec3 kS = F;
        // for energy conservation, the diffuse and specular light can't
        // be above 1.0 (unless the surface emits light); to preserve this
        // relationship the diffuse component (kD) should equal 1.0 - kS.
        vec3 kD = vec3(1.0) - kS;
        // multiply kD by the inverse metalness such that only non-metals 
        // have diffuse lighting, or a linear blend if partly metal (pure metals
        // have no diffuse light).
        kD *= 1.0 - Metallic;	  

        // scale light by NdotL
        float NdotL = max(dot(N, L), 0.0);        

        // add to outgoing radiance Lo
        Lo += (kD / PI + specular) * radiance * NdotL;  // note that we already multiplied the BRDF by the Fresnel (kS) so we won't multiply by kS again

        // scale light using angle falloff
        float theta = dot(normalize(LightPosition - Position), normalize(-LightDirection));

        float epsilon = InnerAngle - OuterAngle;
        float intensity = clamp((theta - OuterAngle) / epsilon, 0.0, 1.0);
        
        Lo *= intensity;
      

        // Get the fragment position in light space
        vec4 FragPosLightSpace = LightSpaceMatrix * vec4(Position, 1.0);
        

        //vec4 FragPosLightSpace = LightSpaceMatrix * vec4(Position, 1.0);

        float shadow = ShadowCalculation(FragPosLightSpace, Normal, Position);
        //float shadow = 0.0;

        
        //vec3 projCoords = FragPosLightSpace.xyz / FragPosLightSpace.w;
        
        //projCoords = projCoords * 0.5 + 0.5;
        
        //projCoords.x += 0.001 * shadow;

        //OutColour = FragPosLightSpace + vec4(0.0, 0.0, 0.0, 0.0001 * shadow);
        //OutColour = vec4(projCoords, 1.0);
        // OutColour = vec4(shadow, shadow, shadow, 1.0); 
        
        vec3 color = (1.0 - shadow) * Lo * AO;
        OutColour = vec4(color, 1.0); 
    } 


    )";

    m_GBufferSpotLightShaderWithShadow = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);


    // ~~~~~~~~~~~~~~~~~~~~~GBuffer combiner shader code~~~~~~~~~~~~~~~~~~~~~ //
    vertShaderSource = R"(
    #version 400
    
    in vec2 VertPosition;
    in vec2 VertUV;

    smooth out vec2 FragUV;

    void main()
    {
        gl_Position = vec4(VertPosition, 0.0, 1.0);
        FragUV = VertUV;    
    }

    )";

    fragShaderSource = R"(
    #version 400

    smooth in vec2 FragUV;

    out vec4 OutColour;

    uniform sampler2D PositionTex;
    uniform sampler2D NormalTex;
    uniform sampler2D MetallicTex;

    uniform sampler2D UnlitTex;
    uniform sampler2D LightingTex;
    
    uniform samplerCube SkyBox;	

    uniform vec3 CameraPos;

    uniform vec3 Ambient;

    void main()
    {
        vec3 BaseColour = texture(UnlitTex, FragUV).xyz;
        vec3 Light = texture(LightingTex, FragUV).xyz;
    
        vec3 Position = texture(PositionTex, FragUV).xyz;
        vec3 Normal = texture(NormalTex, FragUV).xyz;
        float Metallic = texture(MetallicTex, FragUV).r;

        vec3 I = normalize(Position - CameraPos);
        vec3 R = reflect(I, normalize(Normal));
        vec3 reflectColour = texture(SkyBox, R).rgb * Metallic;
        vec3 ambient = max(reflectColour, Ambient) * BaseColour;

        OutColour.xyz = ambient; // Ambient
        OutColour.xyz += BaseColour * Light; // Lighting
        //OutColour.xyz = BaseColour;
        OutColour.a = 1.0;

        // Gamma correction
        //OutColour.xyz = pow(OutColour.xyz, vec3(1.0/2.2));
    }    

    )";
    m_GBufferCombinerShader = m_Renderer.LoadShader(vertShaderSource, fragShaderSource);

    Vec2i viewportSize = GetViewportSize();
    float sizeX = (float)viewportSize.x;
    float sizeY = (float)viewportSize.y;

    m_OrthoProjection = Math::GenerateOrthoMatrix(0.0f, sizeX, 0.0f, sizeY, 0.1f, 100.0f);
    m_Renderer.SetShaderUniformMat4x4f(m_UIShader, "Projection", m_OrthoProjection);

    // TEMP
    std::vector<float> skyboxVertices = {
        // positions          
        -1.0f,  -1.0f,     1.0f,
        -1.0f,  -1.0f,    -1.0f,
         1.0f,  -1.0f,    -1.0f,
         1.0f,  -1.0f,    -1.0f,
         1.0f,  -1.0f,     1.0f,
        -1.0f,  -1.0f,     1.0f,

        -1.0f,   1.0f,    -1.0f,
        -1.0f,  -1.0f,    -1.0f,
        -1.0f,  -1.0f,     1.0f,
        -1.0f,  -1.0f,     1.0f,
        -1.0f,   1.0f,     1.0f,
        -1.0f,   1.0f,    -1.0f,

         1.0f,  -1.0f,    -1.0f,
         1.0f,   1.0f,    -1.0f,
         1.0f,   1.0f,     1.0f,
         1.0f,   1.0f,     1.0f,
         1.0f,  -1.0f,     1.0f,
         1.0f,  -1.0f,    -1.0f,

        -1.0f,   1.0f,    -1.0f,
        -1.0f,   1.0f,     1.0f,
         1.0f,   1.0f,     1.0f,
         1.0f,   1.0f,     1.0f,
         1.0f,   1.0f,    -1.0f,
        -1.0f,   1.0f,    -1.0f,

        -1.0f,  -1.0f,     1.0f,
         1.0f,  -1.0f,     1.0f,
         1.0f,   1.0f,     1.0f,
         1.0f,   1.0f,     1.0f,
        -1.0f,   1.0f,     1.0f,
        -1.0f,  -1.0f,     1.0f,

        -1.0f,  -1.0f,    -1.0f,
        -1.0f,   1.0f,    -1.0f,
         1.0f,  -1.0f,    -1.0f,
         1.0f,  -1.0f,    -1.0f,
        -1.0f,   1.0f,    -1.0f,
         1.0f,   1.0f,  -1.0f,
    };

    m_SkyboxMesh = m_Renderer.LoadMesh(VertexBufferFormat({ VertAttribute::Vec3f }), skyboxVertices);
        
    m_IsSkyboxSet = true;

    m_PointLightShadowCubemap = m_Renderer.CreateCubemap(Vec2i(1024, 1024), ColourFormat::DEPTH);

    m_ShadowBuffer = CreateFBuffer(Vec2i(8000, 8000), FBufferFormat::DEPTH);
    m_SpotLightShadowBuffer = CreateFBuffer(Vec2i(1024, 1024), FBufferFormat::DEPTH);

    m_ShadowCamera = Camera(Projection::Orthographic);
    m_ShadowCamera.SetScreenSize(Vec2f(200.0f, 200.0f));
    m_ShadowCamera.SetNearPlane(0.0f);
    m_ShadowCamera.SetFarPlane(500.0f);
    m_ShadowCamera.SetPosition(Vec3f(0.0f, -30.0f, 6.0f));

    VertexBufferFormat quadMeshFormat = VertexBufferFormat({ VertAttribute::Vec3f, VertAttribute::Vec3f, VertAttribute::Vec4f, VertAttribute::Vec2f });
    MeshData quadMeshData = GetVertexDataFor3DQuad();

    m_BillboardQuadMesh = m_Renderer.LoadMesh(quadMeshFormat, quadMeshData.first, quadMeshData.second);

    s_Instance = this;
}

GraphicsModule::~GraphicsModule()
{
}

void GraphicsModule::Initialize()
{
    ResourceModule* Registry = ResourceModule::Get();

    m_DefaultNormalMap = *Registry->LoadTexture("Assets/textures/default_norm.png");
    m_DefaultMetallicMap = *Registry->LoadTexture("Assets/textures/default_metallic.png");
    m_DefaultRoughnessMap = *Registry->LoadTexture("Assets/textures/default_roughness.png");
    m_DefaultAOMap = *Registry->LoadTexture("Assets/textures/default_ao.png");
    m_DefaultHeightMap = *Registry->LoadTexture("Assets/textures/default_height.png");

    m_DebugMaterial = CreateMaterial(Registry->LoadTexture("Assets/textures/White_Debug.png"),
        Registry->LoadTexture("Assets/textures/White_Debug.norm.png"));

    m_TestMaterial = CreateMaterial(Registry->LoadTexture("Assets/textures/pirate-gold.png"),
        Registry->LoadTexture("Assets/textures/pirate-gold.norm.png"),
        Registry->LoadTexture("Assets/textures/pirate-gold.rough.png"),
        Registry->LoadTexture("Assets/textures/pirate-gold.metal.png"),
        Registry->LoadTexture("Assets/textures/pirate-gold.ao.png"));

    m_UnitSphereMesh = *Registry->LoadStaticMesh("Assets/models/UnitSphereLess.obj");
    m_UnitCubeMesh = *Registry->LoadStaticMesh("Assets/models/UnitCube.obj");

    // Fraser: temp
    std::vector<std::string> faces
    {
        "Assets/textures/right.png",
        "Assets/textures/left.png",

        "Assets/textures/front.png",
        "Assets/textures/back.png",

        "Assets/textures/top.png",
        "Assets/textures/bottom.png",
    };

    std::vector<ResourceData> skyboxFaces;

    for (int i = 0; i < faces.size(); ++i)
    {
        skyboxFaces.push_back(Registry->LoadFile(faces[i]));
    }

    m_SkyboxCubemap = m_Renderer.LoadCubemap(skyboxFaces);


    Registry->AddToEngineRequiredAssets(
        {
            "Assets/textures/default_norm.png",
            "Assets/textures/default_metallic.png",
            "Assets/textures/default_roughness.png",
            "Assets/textures/default_ao.png",
            "Assets/textures/default_height.png",
            "Assets/textures/White_Debug.png",
            "Assets/textures/White_Debug.norm.png",
            "Assets/textures/pirate-gold.png",
            "Assets/textures/pirate-gold.norm.png",
            "Assets/textures/pirate-gold.rough.png",
            "Assets/textures/pirate-gold.metal.png",
            "Assets/textures/pirate-gold.ao.png",

            "Assets/models/UnitSphereLess.obj",
            "Assets/models/UnitCube.obj",

            // Temp: add skybox textures to required engine resources
            "Assets/textures/right.png",
            "Assets/textures/left.png",
            "Assets/textures/top.png",
            "Assets/textures/bottom.png",
            "Assets/textures/front.png",
            "Assets/textures/back.png"
        });
}

GBuffer GraphicsModule::CreateGBuffer(Vec2i Size)
{
    GBuffer newGBuffer;

    newGBuffer.Buffer = m_Renderer.CreateFrameBuffer(Size, FBufferFormat::EMPTY);
    newGBuffer.PositionTex = m_Renderer.AttachColourAttachmentToFrameBuffer(newGBuffer.Buffer, TextureCreateInfo(Size, ColourFormat::RGBA, ColourFormat::RGBA, DataFormat::FLOAT), 0);
    newGBuffer.NormalTex = m_Renderer.AttachColourAttachmentToFrameBuffer(newGBuffer.Buffer, TextureCreateInfo(Size, ColourFormat::RGBA, ColourFormat::RGBA, DataFormat::FLOAT), 1);
    newGBuffer.AlbedoTex = m_Renderer.AttachColourAttachmentToFrameBuffer(newGBuffer.Buffer, TextureCreateInfo(Size, ColourFormat::RGBA, ColourFormat::RGBA, DataFormat::FLOAT), 2);
    newGBuffer.MetallicTex = m_Renderer.AttachColourAttachmentToFrameBuffer(newGBuffer.Buffer, TextureCreateInfo(Size, ColourFormat::RGBA, ColourFormat::RGBA, DataFormat::FLOAT), 3);
    newGBuffer.RoughnessTex = m_Renderer.AttachColourAttachmentToFrameBuffer(newGBuffer.Buffer, TextureCreateInfo(Size, ColourFormat::RGBA, ColourFormat::RGBA, DataFormat::FLOAT), 4);
    newGBuffer.AOTex = m_Renderer.AttachColourAttachmentToFrameBuffer(newGBuffer.Buffer, TextureCreateInfo(Size, ColourFormat::RGBA, ColourFormat::RGBA, DataFormat::FLOAT), 5);

    newGBuffer.SkyBuffer = m_Renderer.CreateFBufferWithExistingDepthBuffer(newGBuffer.Buffer, Size, FBufferFormat::EMPTY);
    newGBuffer.SkyTex = m_Renderer.AttachColourAttachmentToFrameBuffer(newGBuffer.SkyBuffer, TextureCreateInfo(Size, ColourFormat::RGBA, ColourFormat::RGBA, DataFormat::FLOAT), 0);

    newGBuffer.LightBuffer = m_Renderer.CreateFrameBuffer(Size, FBufferFormat::EMPTY);
    newGBuffer.LightTex = m_Renderer.AttachColourAttachmentToFrameBuffer(newGBuffer.LightBuffer, TextureCreateInfo(Size, ColourFormat::RGBA, ColourFormat::RGBA, DataFormat::FLOAT), 0);

    newGBuffer.DebugBuffer = m_Renderer.CreateFBufferWithExistingDepthBuffer(newGBuffer.Buffer, Size, FBufferFormat::EMPTY);
    newGBuffer.DebugTex = m_Renderer.AttachColourAttachmentToFrameBuffer(newGBuffer.DebugBuffer, TextureCreateInfo(Size, ColourFormat::RGBA, ColourFormat::RGBA, DataFormat::FLOAT), 0);

    newGBuffer.FinalOutput = m_Renderer.CreateFrameBuffer(Size, FBufferFormat::COLOUR);

    newGBuffer.Size = Size;

    VertexBufferFormat quadMeshFormat = VertexBufferFormat({ VertAttribute::Vec2f, VertAttribute::Vec2f });
    MeshData quadMeshData = GetVertexDataForQuad();

    newGBuffer.QuadMesh = m_Renderer.LoadMesh(quadMeshFormat, quadMeshData.first, quadMeshData.second);

    return newGBuffer;
}

void GraphicsModule::DeleteGBuffer(GBuffer& GBuf)
{
    DeleteFBuffer(GBuf.Buffer);

    DeleteTexture(GBuf.PositionTex);
    DeleteTexture(GBuf.NormalTex);
    DeleteTexture(GBuf.AlbedoTex);
    DeleteTexture(GBuf.MetallicTex);
    DeleteTexture(GBuf.RoughnessTex);
    DeleteTexture(GBuf.AOTex);

    DeleteFBuffer(GBuf.SkyBuffer);
    DeleteTexture(GBuf.SkyTex);

    DeleteFBuffer(GBuf.LightBuffer);
    DeleteTexture(GBuf.LightTex);

    DeleteFBuffer(GBuf.DebugBuffer);
    DeleteTexture(GBuf.DebugTex);

    DeleteFBuffer(GBuf.FinalOutput);
    m_Renderer.DeleteMesh(GBuf.QuadMesh);
}

void GraphicsModule::AddRenderCommand(StaticMeshRenderCommand Command)
{
    m_StaticMeshRenderCommands.push_back(Command);
}

void GraphicsModule::AddRenderCommand(BillboardRenderCommand Command)
{
    m_BillboardRenderCommands.push_back(Command);
}

void GraphicsModule::AddRenderCommand(PointLightRenderCommand Command)
{
    m_PointLightRenderCommands.push_back(Command);
}

void GraphicsModule::AddRenderCommand(SpotLightRenderCommand Command)
{
    m_SpotLightRenderCommands.push_back(Command);
}

void GraphicsModule::AddRenderCommand(DirectionalLightRenderCommand Command)
{
    m_DirectionalLightRenderCommands.push_back(Command);
}

void GraphicsModule::AddRenderCommand(AmbientLightRenderCommand Command)
{
    m_AmbientLightRenderCommands.push_back(Command);
}

void GraphicsModule::AddRenderCommand(SkyboxRenderCommand Command)
{
    m_SkyboxRenderCommands.push_back(Command);
}

void GraphicsModule::AddRenderCommand(ProceduralSkyRenderCommand Command)
{
    m_ProceduralSkyRenderCommands.push_back(Command);
}

static Vec3f GetPointLightDirectionForCubemapFace(int faceIndex)
{
    switch (faceIndex)
    {
    case 0:
        return Vec3f(1.0f, 0.0f, 0.0f); // +X
    case 1:
        return Vec3f(-1.0f, 0.0f, 0.0f); // -X
    case 2:
        return Vec3f(0.0f, 1.0f, 0.0f); // +Y
    case 3:
        return Vec3f(0.0f, -1.0f, 0.0f); // -Y
    case 4:
        return Vec3f(0.0f, 0.0f, 1.0f); // +Z
    case 5:
        return Vec3f(0.0f, 0.0f, -1.0f); // -Z
    default:
        return Vec3f(1.0f, 0.0f, 0.0f);
    }
}

static Vec3f GetPointLightUpVecForCubemapFace(int faceIndex)
{
    switch (faceIndex)
    {
    case 0:
        return Vec3f(0.0f, -1.0f, 0.0f); // +X
    case 1:
        return Vec3f(0.0f, -1.0f, 0.0f); // -X
    case 2:
        return Vec3f(0.0f, 0.0f, 1.0f); // +Y
    case 3:
        return Vec3f(0.0f, 0.0f, -1.0f); // -Y
    case 4:
        return Vec3f(0.0f, -1.0f, 0.0f); // +Z
    case 5:
        return Vec3f(0.0f, -1.0f, 0.0f); // -Z
    default:
        return Vec3f(0.0f, -1.0f, 0.0f);
    }
}

void GraphicsModule::Render(GBuffer Buffer, Camera Cam)
{
    m_Renderer.SetActiveFBuffer(Buffer.Buffer);

    m_Renderer.DisableStencilTesting();

    m_Renderer.SetActiveShader(m_GBufferShader);
    m_Renderer.ClearScreenAndDepthBuffer();

    m_Renderer.SetShaderUniformMat4x4f(m_GBufferShader, "Camera", Cam.GetCamMatrix());
    m_Renderer.SetShaderUniformVec3f(m_GBufferShader, "CameraPos", Cam.GetPosition());

    for (StaticMeshRenderCommand& Command : m_StaticMeshRenderCommands)
    {
        m_Renderer.SetShaderUniformMat4x4f(m_GBufferShader, "Transformation", Command.m_TransMat);

        m_Renderer.SetActiveTexture(Command.m_Material.m_Albedo->GetID(), "AlbedoMap");
        m_Renderer.SetActiveTexture(Command.m_Material.m_Normal->GetID(), "NormalMap");
        m_Renderer.SetActiveTexture(Command.m_Material.m_Metallic->GetID(), "MetallicMap");
        m_Renderer.SetActiveTexture(Command.m_Material.m_Roughness->GetID(), "RoughnessMap");
        m_Renderer.SetActiveTexture(Command.m_Material.m_AO->GetID(), "AOMap");

        m_Renderer.DrawMesh(Command.m_Mesh);
    }

    // TEMP: skybox code blech

    for (SkyboxRenderCommand& Command : m_SkyboxRenderCommands)
    {
        m_Renderer.SetActiveFBuffer(Buffer.SkyBuffer);

        m_Renderer.SetActiveShader(m_SkyboxShader);
        m_Renderer.ClearColourBuffer();

        m_Renderer.SetShaderUniformMat4x4f(m_SkyboxShader, "projection", Cam.GetProjectionMatrix());

        Mat4x4f newView = Cam.GetViewMatrix();

        newView[3][0] = 0.0f;
        newView[3][1] = 0.0f;
        newView[3][2] = 0.0f;
        newView[3][3] = 1.0f;

        newView[0][3] = 0.0f;
        newView[1][3] = 0.0f;
        newView[2][3] = 0.0f;

        m_Renderer.SetShaderUniformMat4x4f(m_SkyboxShader, "view", newView);

        m_Renderer.SetActiveCubemap(m_SkyboxCubemap, "SkyBox");
    
        m_Renderer.DrawMesh(m_SkyboxMesh);
    }

    for (ProceduralSkyRenderCommand& Command : m_ProceduralSkyRenderCommands)
    {
        m_Renderer.SetActiveFBuffer(Buffer.SkyBuffer);

        m_Renderer.SetActiveShader(m_ProceduralSkyShader);
        m_Renderer.ClearColourBuffer();

        m_Renderer.SetShaderUniformMat4x4f(m_ProceduralSkyShader, "projection", Cam.GetProjectionMatrix());

        Mat4x4f newView = Cam.GetViewMatrix();

        newView[3][0] = 0.0f;
        newView[3][1] = 0.0f;
        newView[3][2] = 0.0f;
        newView[3][3] = 1.0f;

        newView[0][3] = 0.0f;
        newView[1][3] = 0.0f;
        newView[2][3] = 0.0f;

        m_Renderer.SetShaderUniformMat4x4f(m_ProceduralSkyShader, "view", newView);

        m_Renderer.SetShaderUniformVec3f(m_ProceduralSkyShader, "ZenithColour", Command.m_ZenithColour);
        m_Renderer.SetShaderUniformVec3f(m_ProceduralSkyShader, "HorizonColour", Command.m_HorizonColour);
        m_Renderer.SetShaderUniformVec3f(m_ProceduralSkyShader, "GroundColour", Command.m_GroundColour);

        //m_Renderer.SetShaderUniformFloat(m_ProceduralSkyShader, "ZenithExponent", Command.m_ZenithExponent);
        //m_Renderer.SetShaderUniformFloat(m_ProceduralSkyShader, "GroundExponent", Command.m_GroundExponent);

        //m_Renderer.SetShaderUniformFloat(m_ProceduralSkyShader, "HorizonFalloff", Command.m_HorizonFalloff);

        m_Renderer.DrawMesh(m_SkyboxMesh);
    }

    // Temp skybox code end


    // Debug draw shadow camera frustum
    //m_ShadowCamera.DebugDrawCamFrustum();

    // End debug draw shadow cam frustum


    // Debug draw
    m_Renderer.SetActiveFBuffer(Buffer.DebugBuffer);
    m_Renderer.ClearColourBuffer();
    DrawDebugDrawMesh(Cam);

    // Billboards draw (also to debug buffer)

    m_Renderer.SetActiveShader(m_UnlitShader);
    m_Renderer.SetShaderUniformMat4x4f(m_UnlitShader, "Camera", Cam.GetCamMatrix());

    for (BillboardRenderCommand& Command : m_BillboardRenderCommands)
    {
        Mat4x4f BillboardMatrix;

        Vec3f CamToBill = Math::normalize(Cam.GetPosition() - Command.m_Position);

        Vec3f CrossBill = Cam.GetUp();

        Vec3f BillDir = CamToBill;
        Vec3f BillUp = Cam.GetUp();

        //Vec3f BillUp = Math::cross(BillDir, Cam.GetPerpVector());

        Vec3f xAxis = Math::cross(BillUp, BillDir);
        xAxis = Math::normalize(xAxis);

        Vec3f yAxis = Math::cross(BillDir, xAxis);
        yAxis = Math::normalize(yAxis);

        BillboardMatrix[0][0] = xAxis.x;
        BillboardMatrix[1][0] = yAxis.x;
        BillboardMatrix[2][0] = BillDir.x;

        BillboardMatrix[0][1] = xAxis.y;
        BillboardMatrix[1][1] = yAxis.y;
        BillboardMatrix[2][1] = BillDir.y;

        BillboardMatrix[0][2] = xAxis.z;
        BillboardMatrix[1][2] = yAxis.z;
        BillboardMatrix[2][2] = BillDir.z;

        Transform BillboardTransform;
        BillboardTransform.SetTransformMatrix(BillboardMatrix);
        BillboardTransform.SetPosition(Command.m_Position);
        BillboardTransform.SetScale(Vec3f(Command.m_Size, Command.m_Size, Command.m_Size));

        m_Renderer.SetShaderUniformMat4x4f(m_UnlitShader, "Transformation", BillboardTransform.GetTransformMatrix());
        m_Renderer.SetActiveTexture(Command.m_Texture, "AlbedoMap");

        m_Renderer.SetMeshColour(m_BillboardQuadMesh, Vec4f(Command.m_Colour.x, Command.m_Colour.y, Command.m_Colour.z, 1.0f));
        m_Renderer.DrawMesh(m_BillboardQuadMesh);
    }

    // ~~~~~~~ Render lights ~~~~~~~

    // Sort point light commands by whether they have shadows or not, so we can batch them better
    std::sort(m_PointLightRenderCommands.begin(), m_PointLightRenderCommands.end(), [](const PointLightRenderCommand& a, const PointLightRenderCommand& b) {
        return a.m_CastShadows > b.m_CastShadows; // Sort with shadow-casting lights first
    });

    m_Renderer.SetBlendFunction(BlendFunc::ADDITIVE);
    {
        // Directional lights

        // Loop through directional lights here

        SetActiveFrameBuffer(Buffer.LightBuffer);
        for (DirectionalLightRenderCommand& Command : m_DirectionalLightRenderCommands)
        {
            // Create directional light shadow map
            m_ShadowCamera.SetDirection(Command.m_Direction);
            m_ShadowCamera.SetPosition(Cam.GetPosition() + (-m_ShadowCamera.GetDirection() * 80.0f));


            m_Renderer.SetActiveShader(m_DirShadowShader);
            SetActiveFrameBuffer(m_ShadowBuffer);
            {
                m_Renderer.SetShaderUniformMat4x4f(m_DirShadowShader, "LightSpaceMatrix", m_ShadowCamera.GetCamMatrix());

                m_Renderer.DisableCulling();

                for (StaticMeshRenderCommand& Command : m_StaticMeshRenderCommands)
                {
                    if (!Command.m_CastShadows)
                    {
                        continue;
                    }
                    // Set mesh-specific transform uniform
                    m_Renderer.SetShaderUniformMat4x4f(m_DirShadowShader, "Transformation", Command.m_TransMat);

                    // Draw mesh to shadow map
                    m_Renderer.DrawMesh(Command.m_Mesh);
                }

                m_Renderer.EnableCulling();
            }

            m_Renderer.SetActiveShader(m_GBufferDirectionalLightShader);
            SetActiveFrameBuffer(Buffer.LightBuffer, false);
            {
                m_Renderer.SetShaderUniformVec3f(m_GBufferDirectionalLightShader, "CameraPos", Cam.GetPosition());

                m_Renderer.SetActiveTexture(Buffer.PositionTex, "gPosition");
                m_Renderer.SetActiveTexture(Buffer.NormalTex, "gNormal");
                m_Renderer.SetActiveTexture(Buffer.AlbedoTex, "gAlbedo");
                m_Renderer.SetActiveTexture(Buffer.MetallicTex, "gMetallic");
                m_Renderer.SetActiveTexture(Buffer.RoughnessTex, "gRoughness");
                m_Renderer.SetActiveTexture(Buffer.AOTex, "gAO");

                m_Renderer.SetActiveFBufferTexture(m_ShadowBuffer, "ShadowMap");
                m_Renderer.SetShaderUniformMat4x4f(m_GBufferDirectionalLightShader, "LightSpaceMatrix", m_ShadowCamera.GetCamMatrix());

                m_Renderer.SetShaderUniformVec3f(m_GBufferDirectionalLightShader, "SunDirection", Command.m_Direction);
                m_Renderer.SetShaderUniformVec3f(m_GBufferDirectionalLightShader, "SunColour", Command.m_Colour);
                m_Renderer.SetShaderUniformFloat(m_GBufferDirectionalLightShader, "ShadowBlurMult", Command.m_ShadowBlurMult);

                m_Renderer.DrawMesh(Buffer.QuadMesh);
            }
        }

        // Loop through point lights here
        
        for (PointLightRenderCommand& Command : m_PointLightRenderCommands)
        {
            if (Command.m_CastShadows)
            {
                //float lightRange;

                //// TODO(fraser): test attenuation ranges
                //if (Command.m_QuadraticAttenuation > 0.0f)
                //{
                //    lightRange = sqrt(Command.m_Intensity / (Command.m_QuadraticAttenuation * 0.01f));
                //}
                //else if (Command.m_LinearAttenuation > 0.0f)
                //{
                //    lightRange = Command.m_Intensity / (Command.m_LinearAttenuation * 0.01f);
                //}
                //else
                //{
                //    lightRange = 200.0f; // Arbitrary large distance if no attenuation
                //}

                m_Renderer.SetActiveShader(m_PointShadowShader);
                for (int i = 0; i < 6; i++)
                {
                    SetActiveCubemapFace(m_PointLightShadowCubemap, i);
                    Mat4x4f shadowProj = Math::GenerateProjectionMatrix(90.0f, 1.0f, 0.001f, Command.m_Radius);
                    Mat4x4f shadowView = Math::GenerateViewMatrix(Command.m_Position, GetPointLightDirectionForCubemapFace(i),
                        GetPointLightUpVecForCubemapFace(i));

                    Mat4x4f shadowVP = shadowProj * shadowView;
                    m_Renderer.SetShaderUniformMat4x4f(m_PointShadowShader, "ShadowVP", shadowVP);
                    m_Renderer.SetShaderUniformVec3f(m_PointShadowShader, "LightPos", Command.m_Position);
                    m_Renderer.SetShaderUniformFloat(m_PointShadowShader, "FarPlane", Command.m_Radius);
                    for (StaticMeshRenderCommand& MeshCommand : m_StaticMeshRenderCommands)
                    {
                        if (!MeshCommand.m_CastShadows)
                        {
                            continue;
                        }
                        // Set mesh-specific transform uniform
                        m_Renderer.SetShaderUniformMat4x4f(m_PointShadowShader, "Transformation", MeshCommand.m_TransMat);
                        // Draw mesh to shadow map
                        m_Renderer.DrawMesh(MeshCommand.m_Mesh);
                    }
                }

                // Point lights
                m_Renderer.SetActiveShader(m_GBufferPointLightShaderWithShadow);
                SetActiveFrameBuffer(Buffer.LightBuffer, false);
                {
                    m_Renderer.SetShaderUniformVec2f(m_GBufferPointLightShaderWithShadow, "Resolution", Buffer.Size);
                    m_Renderer.SetShaderUniformMat4x4f(m_GBufferPointLightShaderWithShadow, "Camera", Cam.GetCamMatrix());

                    Transform lightTransform;
                    lightTransform.SetPosition(Command.m_Position);
                    lightTransform.SetScale(Vec3f(Command.m_Radius, Command.m_Radius, Command.m_Radius));
                    m_Renderer.SetShaderUniformMat4x4f(m_GBufferPointLightShaderWithShadow, "Transformation", lightTransform.GetTransformMatrix());

                    m_Renderer.SetShaderUniformVec3f(m_GBufferPointLightShaderWithShadow, "CameraPos", Cam.GetPosition());
                    m_Renderer.SetActiveCubemap(m_PointLightShadowCubemap, "ShadowMap");

                    // Needed?
                    m_Renderer.SetActiveTexture(Buffer.PositionTex, "gPosition");
                    m_Renderer.SetActiveTexture(Buffer.NormalTex, "gNormal");
                    m_Renderer.SetActiveTexture(Buffer.AlbedoTex, "gAlbedo");
                    m_Renderer.SetActiveTexture(Buffer.MetallicTex, "gMetallic");
                    m_Renderer.SetActiveTexture(Buffer.RoughnessTex, "gRoughness");
                    m_Renderer.SetActiveTexture(Buffer.AOTex, "gAO");

                    m_Renderer.SetShaderUniformVec3f(m_GBufferPointLightShaderWithShadow, "LightPosition", Command.m_Position);
                    m_Renderer.SetShaderUniformVec3f(m_GBufferPointLightShaderWithShadow, "LightColour", Command.m_Colour * Command.m_Intensity);
                    m_Renderer.SetShaderUniformFloat(m_GBufferPointLightShaderWithShadow, "LightRadius", Command.m_Radius);

                    m_Renderer.SetShaderUniformFloat(m_GBufferPointLightShaderWithShadow, "FarPlane", Command.m_Radius);

                    m_Renderer.DisableDepthTesting();
                    m_Renderer.SetCulling(Cull::Front);
                    m_Renderer.DrawMesh(m_UnitSphereMesh.Id);
                    m_Renderer.SetCulling(Cull::Back);
                    m_Renderer.EnableDepthTesting();

                    //m_Renderer.DrawMesh(Buffer.QuadMesh);
                }
            }
            else
            {

            }

        }

        // Loop through spot lights here

        for (SpotLightRenderCommand& Command : m_SpotLightRenderCommands)
        {
            // Create spot light shadow map
            float lightRange = Command.m_Range;

            m_Renderer.SetActiveShader(m_SpotShadowShader);

            Mat4x4f shadowProj = Math::GenerateProjectionMatrix(Command.m_OuterAngle * 2.0f, 1.0f, 0.001f, lightRange);
            Mat4x4f shadowView = Math::GenerateViewMatrix(Command.m_Position, Command.m_Direction, Vec3f(0.0f, 0.0f, 1.0f));
            Mat4x4f shadowVP = shadowProj * shadowView;

            SetActiveFrameBuffer(m_SpotLightShadowBuffer);
            m_Renderer.SetShaderUniformMat4x4f(m_SpotShadowShader, "ShadowVP", shadowVP);
            m_Renderer.SetShaderUniformVec3f(m_SpotShadowShader, "LightPos", Command.m_Position);
            m_Renderer.SetShaderUniformFloat(m_SpotShadowShader, "FarPlane", lightRange);
            for (StaticMeshRenderCommand& MeshCommand : m_StaticMeshRenderCommands)
            {
                if (MeshCommand.m_CastShadows)
                {
                    // Set mesh-specific transform uniform
                    m_Renderer.SetShaderUniformMat4x4f(m_SpotShadowShader, "Transformation", MeshCommand.m_TransMat);
                    // Draw mesh to shadow map
                    m_Renderer.DrawMesh(MeshCommand.m_Mesh);
                }
            }

            // Render spot light

            m_Renderer.SetActiveShader(m_GBufferSpotLightShaderWithShadow);
            SetActiveFrameBuffer(Buffer.LightBuffer, false);
            {
                m_Renderer.SetShaderUniformVec2f(m_GBufferSpotLightShaderWithShadow, "Resolution", Buffer.Size);
                m_Renderer.SetShaderUniformMat4x4f(m_GBufferSpotLightShaderWithShadow, "Camera", Cam.GetCamMatrix());

                Mat4x4f invShadowVP = Math::inv(shadowVP);
                m_Renderer.SetShaderUniformMat4x4f(m_GBufferSpotLightShaderWithShadow, "FrustumMat", invShadowVP);

                m_Renderer.SetShaderUniformVec3f(m_GBufferSpotLightShaderWithShadow, "CameraPos", Cam.GetPosition());

                m_Renderer.SetActiveTexture(Buffer.PositionTex, "gPosition");
                m_Renderer.SetActiveTexture(Buffer.NormalTex, "gNormal");
                m_Renderer.SetActiveTexture(Buffer.AlbedoTex, "gAlbedo");
                m_Renderer.SetActiveTexture(Buffer.MetallicTex, "gMetallic");
                m_Renderer.SetActiveTexture(Buffer.RoughnessTex, "gRoughness");
                m_Renderer.SetActiveTexture(Buffer.AOTex, "gAO");

                m_Renderer.SetActiveFBufferTexture(m_SpotLightShadowBuffer, "ShadowMap");

                m_Renderer.SetShaderUniformMat4x4f(m_GBufferSpotLightShaderWithShadow, "LightSpaceMatrix", shadowVP);
                m_Renderer.SetShaderUniformVec3f(m_GBufferSpotLightShaderWithShadow, "LightPosition", Command.m_Position);
                m_Renderer.SetShaderUniformVec3f(m_GBufferSpotLightShaderWithShadow, "LightDirection", Command.m_Direction);
                m_Renderer.SetShaderUniformVec3f(m_GBufferSpotLightShaderWithShadow, "LightColour", Command.m_Colour * Command.m_Intensity);
                m_Renderer.SetShaderUniformFloat(m_GBufferSpotLightShaderWithShadow, "LightRange", lightRange);

                m_Renderer.SetShaderUniformFloat(m_GBufferSpotLightShaderWithShadow, "FarPlane", lightRange);

                m_Renderer.SetShaderUniformFloat(m_GBufferSpotLightShaderWithShadow, "InnerAngle", cos(Deg2Rad(Command.m_InnerAngle)));
                m_Renderer.SetShaderUniformFloat(m_GBufferSpotLightShaderWithShadow, "OuterAngle", cos(Deg2Rad(Command.m_OuterAngle)));

                m_Renderer.DisableDepthTesting();
                //m_Renderer.SetCulling(Cull::Front);
                m_Renderer.DrawMesh(m_UnitCubeMesh.Id);
                //m_Renderer.SetCulling(Cull::Back);
                m_Renderer.EnableDepthTesting();
                //m_Renderer.DrawMesh(Buffer.QuadMesh);
            }

        }
    }
    m_Renderer.SetBlendFunction(BlendFunc::TRANS);

    Vec3f tempAmbientLight = Vec3f(0.1f);
    for (AmbientLightRenderCommand& Command : m_AmbientLightRenderCommands)
    {
        tempAmbientLight = Command.m_Light;
    }

    // Combine everything
    m_Renderer.SetActiveFBuffer(Buffer.FinalOutput);
    {
        m_Renderer.SetActiveShader(m_GBufferCombinerShader);
        m_Renderer.ClearScreenAndDepthBuffer();

        m_Renderer.SetShaderUniformVec3f(m_GBufferCombinerShader, "CameraPos", Cam.GetPosition());
        
        m_Renderer.SetShaderUniformVec3f(m_GBufferCombinerShader, "Ambient", tempAmbientLight);

        m_Renderer.SetActiveTexture(Buffer.PositionTex, "PositionTex");
        m_Renderer.SetActiveTexture(Buffer.NormalTex, "NormalTex");
        m_Renderer.SetActiveTexture(Buffer.MetallicTex, "MetallicTex");
        
        m_Renderer.SetActiveTexture(Buffer.AlbedoTex, "UnlitTex");
        m_Renderer.SetActiveTexture(Buffer.LightTex, "LightingTex");

        m_Renderer.SetActiveCubemap(m_SkyboxCubemap, "SkyBox");

        m_Renderer.DrawMesh(Buffer.QuadMesh);

        // Skybox stuff
        m_Renderer.DisableDepthTesting();
        m_Renderer.SetActiveShader(m_GBufferSkyShader);

        m_Renderer.SetActiveTexture(Buffer.SkyTex, "gSky");
        m_Renderer.DrawMesh(Buffer.QuadMesh);
        
        // Debug stuff
        m_Renderer.SetActiveShader(m_GBufferDebugShader);

        m_Renderer.SetActiveTexture(Buffer.DebugTex, "gDebug");
        m_Renderer.DrawMesh(Buffer.QuadMesh);
        
        m_Renderer.EnableDepthTesting();

    }

    m_StaticMeshRenderCommands.clear();
    m_BillboardRenderCommands.clear();
    m_PointLightRenderCommands.clear();
    m_SpotLightRenderCommands.clear();
    m_DirectionalLightRenderCommands.clear();
    m_AmbientLightRenderCommands.clear();
    m_SkyboxRenderCommands.clear();
    m_ProceduralSkyRenderCommands.clear();

    m_Renderer.EnableStencilTesting();

    ResetFrameBuffer();
}

Shader_ID GraphicsModule::CreateShader(std::string vertShaderSource, std::string fragShaderSource)
{
    return m_Renderer.LoadShader(vertShaderSource, fragShaderSource);
}

Framebuffer_ID GraphicsModule::CreateFBuffer(Vec2i size, FBufferFormat format)
{
    return m_Renderer.CreateFrameBuffer(size, format);
}

void GraphicsModule::DeleteFBuffer(Framebuffer_ID Buffer)
{
    // TODO: MEMORY LEAK!!! Delete additional colour attachments
    // I'm so lazy
    m_Renderer.DeleteFrameBuffer(Buffer);
}

Texture_ID GraphicsModule::CreateTexture(Vec2i size)
{
    Texture_ID Id = m_Renderer.CreateEmptyTexture(size);

    return Id;
}

Texture_ID GraphicsModule::LoadTexture(const ResourceData& data, TextureMode minFilter, TextureMode magFilter)
{
    Texture_ID Id = m_Renderer.LoadTexture(data, minFilter, magFilter);

    return Id;
}

Texture* GraphicsModule::LoadTextureAsync(ResourceData* data, FilePath path)
{
    // Temp - graphics module shouldn't be dealing with async loading, should be handled by resource module

    Texture* newTexture = new Texture();

    newTexture->LoadedFromFile = true;
    newTexture->Loaded = false;

    auto future = m_Renderer.LoadTextureAsync(data);

    std::thread([newTexture, future = std::move(future), path]() mutable
        {
            newTexture->SetID(future.get());
            newTexture->Path = path;
            newTexture->Loaded = true;
        }).detach();

   
    return newTexture;
}

void GraphicsModule::DeleteTexture(Texture_ID texID)
{
    m_Renderer.DeleteTexture(texID);
}

StaticMesh_ID GraphicsModule::LoadMesh(const ResourceData& data)
{
    StaticMesh_ID Id = FileLoader::LoadOBJFileFromData(data, m_Renderer);

    return Id;
}

void GraphicsModule::AttachTextureToFBuffer(Texture texture, Framebuffer_ID fBufferID)
{
    m_Renderer.AttachTextureToFramebuffer(texture.GetID(), fBufferID);
}

void GraphicsModule::SetActiveFrameBuffer(Framebuffer_ID fBufferID, bool clearBuffer)
{
    m_Renderer.DisableStencilTesting();
    m_Renderer.SetActiveFBuffer(fBufferID);
    if (clearBuffer)
    {
        m_Renderer.ClearScreenAndDepthBuffer();
    }
    m_ActiveFrameBuffer = fBufferID;

    if (m_IsSkyboxSet && fBufferID == m_DebugFBuffer)
    {
        //// TEMP: skybox code blech
        //m_Renderer.DisableDepthTesting();

        //m_Renderer.SetActiveShader(m_TexturedMeshShader);
        //m_Renderer.SetActiveCubemap(m_SkyboxCubemap, "SkyBox");

        //m_Renderer.SetActiveShader(m_SkyboxShader);

        //m_Renderer.SetShaderUniformMat4x4f(m_SkyboxShader, "projection", m_Camera->GetProjectionMatrix());

        //Mat4x4f newView = m_Camera->GetViewMatrix();

        //newView[3][0] = 0.0f;
        //newView[3][1] = 0.0f;
        //newView[3][2] = 0.0f;
        //newView[3][3] = 1.0f;

        //newView[0][3] = 0.0f;
        //newView[1][3] = 0.0f;
        //newView[2][3] = 0.0f;

        //m_Renderer.SetShaderUniformMat4x4f(m_SkyboxShader, "view", newView);

        //m_Renderer.SetActiveCubemap(m_SkyboxCubemap, "SkyBox");
        //m_Renderer.DrawMesh(m_SkyboxMesh);

        //m_Renderer.EnableDepthTesting();
    }
}

void GraphicsModule::SetActiveCubemapFace(Cubemap_ID fBufferID, int faceIndex, bool clearBuffer)
{
    m_Renderer.BindCubemapFace(fBufferID, faceIndex);
    if (clearBuffer)
    {
        m_Renderer.ClearDepthBuffer();
        //m_Renderer.ClearScreenAndDepthBuffer();
    }
}

void GraphicsModule::ResizeFrameBuffer(Framebuffer_ID fBufferID, Vec2i size)
{
    m_Renderer.ResizeFBuffer(fBufferID, size);
}

void GraphicsModule::ResizeGBuffer(GBuffer& Buffer, Vec2i Size)
{
    DeleteGBuffer(Buffer);
    Buffer = CreateGBuffer(Size);
    //m_Renderer.ResizeFBuffer(Buffer.Buffer, Size);
    //m_Renderer.ResizeFBuffer(Buffer.FinalOutput, Size);
    //m_Renderer.ResizeFBuffer(Buffer.SkyBuffer, Size);
    //m_Renderer.ResizeFBuffer(Buffer.LightBuffer, Size);
    //m_Renderer.ResizeFBuffer(Buffer.DebugBuffer, Size);

    //m_Renderer.ResizeTexture(Buffer.PositionTex, Size);
    //m_Renderer.ResizeTexture(Buffer.NormalTex, Size);
    //m_Renderer.ResizeTexture(Buffer.AlbedoTex, Size);
    //m_Renderer.ResizeTexture(Buffer.MetallicTex, Size);
    //m_Renderer.ResizeTexture(Buffer.RoughnessTex, Size);
    //m_Renderer.ResizeTexture(Buffer.AOTex, Size);
    //m_Renderer.ResizeTexture(Buffer.DebugTex, Size);

    //m_Renderer.ResizeTexture(Buffer.SkyTex, Size);
    //m_Renderer.ResizeTexture(Buffer.LightTex, Size);
}

void GraphicsModule::ResetFrameBuffer()
{
    if (m_IsDebugDrawAttachedToFBuffer && m_ActiveFrameBuffer == m_DebugFBuffer)
    {
        DrawDebugDrawMesh(*m_Camera);
    }
    m_Renderer.ResetToScreenBuffer();
    m_Renderer.EnableStencilTesting();
}

//Material GraphicsModule::CreateMaterial(Texture AlbedoMap, Texture NormalMap, Texture RoughnessMap, Texture MetallicMap, Texture AOMap, Texture HeightMap)
//{
//    Material Result = Material(AlbedoMap, NormalMap, RoughnessMap, MetallicMap, AOMap, HeightMap);
//    return Result;
//}

Material GraphicsModule::CreateMaterial(Texture* AlbedoMap, Texture* NormalMap, Texture* RoughnessMap, Texture* MetallicMap, Texture* AOMap)
{
    Material Result = Material(AlbedoMap, NormalMap, RoughnessMap, MetallicMap, AOMap);
    return Result;
}

Material GraphicsModule::CreateMaterial(Texture* AlbedoMap, Texture* NormalMap, Texture* RoughnessMap, Texture* MetallicMap)
{
    Material Result = Material(AlbedoMap, NormalMap, RoughnessMap, MetallicMap, &m_DefaultAOMap);
    return Result;
}

Material GraphicsModule::CreateMaterial(Texture* AlbedoMap, Texture* NormalMap, Texture* RoughnessMap)
{
    Material Result = Material(AlbedoMap, NormalMap, RoughnessMap, &m_DefaultMetallicMap, &m_DefaultAOMap);
    return Result;
}

Material GraphicsModule::CreateMaterial(Texture* AlbedoMap, Texture* NormalMap)
{
    Material Result = Material(AlbedoMap, NormalMap, &m_DefaultRoughnessMap, &m_DefaultMetallicMap, &m_DefaultAOMap);
    return Result;
}

Material GraphicsModule::CreateMaterial(Texture* AlbedoMap)
{
    Material Result = Material(AlbedoMap, &m_DefaultNormalMap, &m_DefaultRoughnessMap, &m_DefaultMetallicMap, &m_DefaultAOMap);
    return Result;
}

Model GraphicsModule::CreateModel(StaticMesh inStaticMesh, Material inMaterial)
{
    return Model(inStaticMesh, inMaterial);
}

Model GraphicsModule::CloneModel(const Model& original)
{
    return Model(original.m_StaticMesh, original.m_Material);
}

Model GraphicsModule::LoadModel(std::vector<float>& BufferData, std::vector<unsigned int>& IndexData, Material Mat)
{
    StaticMesh_ID MeshID = m_Renderer.LoadMesh(m_TexturedMeshFormat, BufferData, IndexData);

    StaticMesh Mesh;
    Mesh.Id = MeshID;
    Mesh.LoadedFromFile = false;

    Model Result = Model(Mesh, Mat);

    return Result;
}

Model GraphicsModule::CreateBoxModel(AABB box)
{
    return CreateBoxModel(box, m_DebugMaterial);
}

Model GraphicsModule::CreateBoxModel(AABB box, Material material)
{
    Vec3f min = box.min;
    Vec3f max = box.max;

    Vec3f size = (box.max - box.min) / 2.0f;

    Vec3f points[] =
    {
        box.min,
        box.min + Vec3f(0.0f, box.max.y - box.min.y, 0.0f),
        box.min + Vec3f(box.max.x - box.min.x, box.max.y - box.min.y, 0.0f),
        box.min + Vec3f(box.max.x - box.min.x, 0.0f, 0.0f),

        box.max - Vec3f(box.max.x - box.min.x, box.max.y - box.min.y, 0.0f),
        box.max - Vec3f(box.max.x - box.min.x, 0.0f, 0.0f),
        box.max,
        box.max - Vec3f(0.0f, box.max.y - box.min.y, 0.0f)
    };

    Vec3f averagePoint = Vec3f();
    for (int i = 0; i < 8; ++i)
    {
        averagePoint += points[i];
    }
    averagePoint = averagePoint / 8.0f;

    for (int i = 0; i < 8; ++i)
    {
        points[i] -= averagePoint;
    }

    std::vector<float> vertices =
    {
        // Positions                                // Normals              // Colours                  // Texcoords
        points[0].x, points[0].y, points[0].z,      0.0f, 0.0f, -1.0f,      1.0f, 1.0f, 1.0f, 1.0f,     0.0f, 0.0f,
        points[1].x, points[1].y, points[1].z,      0.0f, 0.0f, -1.0f,      1.0f, 1.0f, 1.0f, 1.0f,     0.0f, size.y,
        points[2].x, points[2].y, points[2].z,      0.0f, 0.0f, -1.0f,      1.0f, 1.0f, 1.0f, 1.0f,     size.x, size.y,
        points[3].x, points[3].y, points[3].z,      0.0f, 0.0f, -1.0f,      1.0f, 1.0f, 1.0f, 1.0f,     size.x, 0.0f,

        points[4].x, points[4].y, points[4].z,      0.0f, 0.0f, 1.0f,       1.0f, 1.0f, 1.0f, 1.0f,     0.0f, 0.0f,
        points[5].x, points[5].y, points[5].z,      0.0f, 0.0f, 1.0f,       1.0f, 1.0f, 1.0f, 1.0f,     0.0f, size.y,
        points[6].x, points[6].y, points[6].z,      0.0f, 0.0f, 1.0f,       1.0f, 1.0f, 1.0f, 1.0f,     size.x, size.y,
        points[7].x, points[7].y, points[7].z,      0.0f, 0.0f, 1.0f,       1.0f, 1.0f, 1.0f, 1.0f,     size.x, 0.0f,

        points[0].x, points[0].y, points[0].z,      -1.0f, 0.0f, 0.0f,      1.0f, 1.0f, 1.0f, 1.0f,     size.y, 0.0f,
        points[1].x, points[1].y, points[1].z,      -1.0f, 0.0f, 0.0f,      1.0f, 1.0f, 1.0f, 1.0f,     0.0f,   0.0f,
        points[5].x, points[5].y, points[5].z,      -1.0f, 0.0f, 0.0f,      1.0f, 1.0f, 1.0f, 1.0f,     0.0f,   size.z,
        points[4].x, points[4].y, points[4].z,      -1.0f, 0.0f, 0.0f,      1.0f, 1.0f, 1.0f, 1.0f,     size.y, size.z,

        points[2].x, points[2].y, points[2].z,      1.0f, 0.0f, 0.0f,       1.0f, 1.0f, 1.0f, 1.0f,     size.y, 0.0f,
        points[3].x, points[3].y, points[3].z,      1.0f, 0.0f, 0.0f,       1.0f, 1.0f, 1.0f, 1.0f,     0.0f,   0.0f,
        points[7].x, points[7].y, points[7].z,      1.0f, 0.0f, 0.0f,       1.0f, 1.0f, 1.0f, 1.0f,     0.0f,   size.z,
        points[6].x, points[6].y, points[6].z,      1.0f, 0.0f, 0.0f,       1.0f, 1.0f, 1.0f, 1.0f,     size.y, size.z,

        points[0].x, points[0].y, points[0].z,      0.0f, -1.0f, 0.0f,      1.0f, 1.0f, 1.0f, 1.0f,     0.0f, 0.0f,
        points[4].x, points[4].y, points[4].z,      0.0f, -1.0f, 0.0f,      1.0f, 1.0f, 1.0f, 1.0f,     0.0f, size.z,
        points[7].x, points[7].y, points[7].z,      0.0f, -1.0f, 0.0f,      1.0f, 1.0f, 1.0f, 1.0f,     size.x, size.z,
        points[3].x, points[3].y, points[3].z,      0.0f, -1.0f, 0.0f,      1.0f, 1.0f, 1.0f, 1.0f,     size.x, 0.0f,

        points[1].x, points[1].y, points[1].z,      0.0f, 1.0f, 0.0f,       1.0f, 1.0f, 1.0f, 1.0f,     0.0f, 0.0f,
        points[5].x, points[5].y, points[5].z,      0.0f, 1.0f, 0.0f,       1.0f, 1.0f, 1.0f, 1.0f,     0.0f, size.z,
        points[6].x, points[6].y, points[6].z,      0.0f, 1.0f, 0.0f,       1.0f, 1.0f, 1.0f, 1.0f,     size.x, size.z,
        points[2].x, points[2].y, points[2].z,      0.0f, 1.0f, 0.0f,       1.0f, 1.0f, 1.0f, 1.0f,     size.x, 0.0f,
    };

    std::vector<ElementIndex> indices =
    {
        0, 2, 1, 0, 3, 2,
        4, 5, 6, 4, 6, 7,
        8, 9, 10, 8, 10, 11,
        12, 13, 14, 12, 14, 15,
        16, 17, 18, 16, 18, 19,
        20, 22, 21, 20, 23, 22
    };

    StaticMesh_ID boxMeshId = m_Renderer.LoadMesh(m_TexturedMeshFormat, vertices, indices);

    StaticMesh boxMesh;
    boxMesh.Id = boxMeshId;
    boxMesh.LoadedFromFile = false;

    Model result = Model(boxMesh, material);
    result.GetTransform().SetPosition(averagePoint);
    result.Type = ModelType::BLOCK;

    return result;
}

void GraphicsModule::UpdateHEMeshModel(Scene* inScene, he::HalfEdgeMesh* mesh)
{
    std::vector<he::FaceIsland> faceIslands = he::BuildFaceIslands(*mesh);

    for (he::Face* face : mesh->m_Faces)
    {
        if (face->appliedHotspotTexture != nullptr)
        {
            face->ApplyHotspotTexture(*face->appliedHotspotTexture);
        }
    }

    size_t numFaces = mesh->m_Faces.size();

    for (auto& repModel : mesh->m_RepModels)
    {
        GraphicsModule::Get()->m_Renderer.DeleteMesh(repModel.m_StaticMesh.Id);
    }
    mesh->m_RepModels.clear();

    
    for (auto& face : mesh->m_Faces)
    {
        // Collect all verts and half edges for this face
        std::vector<he::Vertex*> faceVerts;
        std::vector<he::HalfEdge*> faceHalfEdges;
        he::HalfEdge* startEdge = face->halfEdge;
        he::HalfEdge* currentEdge = startEdge;
        do
        {
            faceVerts.push_back(currentEdge->vert);
            faceHalfEdges.push_back(currentEdge);
            currentEdge = currentEdge->next;
        } while (currentEdge != startEdge);

        // Determine containing rect for this face which minimizes area
        // Use rotating calipers method to find best rect orientation
        // 
        // Loop through face edges, for each edge project all verts onto edge direction 
        // and edge normal to get min/max in both directions, which gives us a rect for this edge orientation, 
        // then find the rect with the smallest area and use that as the face rect to compare against hotspot texture rects
        Vec2f bestRectSize = Vec2f(FLT_MAX, FLT_MAX);
        Vec3f bestRectUp = Vec3f(0.0f, 0.0f, 1.0f);
        Vec3f bestRectRight = Vec3f(1.0f, 0.0f, 0.0f);
        Vec3f bestRectStartPos = Vec3f(0.0f);
        float bestNormalAlignmentScore = -FLT_MAX;

        // Get face plane normal (assuming for now that the face is planar and convex, so we can just use the normal of the first 3 verts)
        Vec3f edge1 = faceVerts[1]->vec - faceVerts[0]->vec;
        Vec3f edge2 = faceVerts[2]->vec - faceVerts[0]->vec;
        Vec3f faceNormal = Math::cross(edge1, edge2).GetNormalized();

        for (he::HalfEdge* edge : faceHalfEdges)
        {
            Vec3f edgeDir = (edge->next->vert->vec - edge->vert->vec).GetNormalized();
            Vec3f edgeNormal = Math::cross(faceNormal, edgeDir).GetNormalized();

            // Project verts onto edge direction and normal to get rect size for this orientation
            float minEdge = FLT_MAX;
            float maxEdge = -FLT_MAX;
            float minNormal = FLT_MAX;
            float maxNormal = -FLT_MAX;


            Vec3f currentBestRectStartPos = edge->vert->vec;

            for (he::Vertex* vert : faceVerts)
            {
                Vec3f vertToEdge = vert->vec - edge->vert->vec;
                float edgeProj = Math::dot(vertToEdge, edgeDir);
                float normalProj = Math::dot(vertToEdge, edgeNormal);
                if (edgeProj < minEdge)
                {
                    minEdge = edgeProj;
                }
                if (edgeProj > maxEdge)
                {
                    maxEdge = edgeProj;
                }
                if (normalProj < minNormal)
                {
                    minNormal = normalProj;
                }
                if (normalProj > maxNormal)
                {
                    maxNormal = normalProj;
                }

                if (minEdge < 0.0f)
                {
                    currentBestRectStartPos = edge->vert->vec + (edgeDir * minEdge);
                }
                if (minNormal < 0.0f)
                {
                    currentBestRectStartPos = edge->vert->vec + (edgeNormal * minNormal);
                }
            }

            Vec2f rectSize = Vec2f(maxEdge - minEdge, maxNormal - minNormal);
            // Prefer rects with normals facing up (since our hotspot textures will be designed with that in mind) by giving them a score boost based on how closely the rect normal aligns with the world up vector
            float normalAlignmentScore = Math::dot(edgeNormal, Vec3f::Up());


            if ((rectSize.x * rectSize.y) - (0.1f * normalAlignmentScore) < (bestRectSize.x * bestRectSize.y) - bestNormalAlignmentScore)
            {
                bestNormalAlignmentScore = normalAlignmentScore;
                bestRectStartPos = currentBestRectStartPos;
                bestRectSize = rectSize;

                bestRectRight = edgeDir;
                bestRectUp = edgeNormal;
            }
        }

        std::vector<float> Vertices;
        std::vector<unsigned int> Indices;

        std::vector<Vec3f> positions;
        std::vector<Vec3f> normals;
        std::vector<Vec2f> uvCoords;

        he::HalfEdge* initialHalfEdge = face->halfEdge;

        he::HalfEdge* currentHalfEdge = initialHalfEdge;

        int uvOverrideCounter = 0;
        do
        {
            he::Vertex* thisVert = currentHalfEdge->vert;

            positions.push_back(thisVert->vec);

            Vec3f n = face->GetNormal();

            std::vector<he::Face*> adjacentFaces;

            // Loop through all faces touching this vert, add to n if they're in the same island as this face
            if (mesh->m_BlendIslands) 
            {
                he::HalfEdge* initialItHalfEdge = currentHalfEdge;
                he::HalfEdge* currItHalfEdge = initialItHalfEdge;

                do
                {
                    he::Face* currItFace = currItHalfEdge->face;

                    if (currItFace != face && !currItHalfEdge->isSeam)
                    {
                        adjacentFaces.push_back(currItFace);
                    }

                    currItHalfEdge = currItHalfEdge->twin->next;
                } while (currItHalfEdge != initialItHalfEdge && currItHalfEdge != nullptr);

                for (he::Face* adjFace : adjacentFaces)
                {
                    for (he::FaceIsland& island : faceIslands)
                    {
                        if (std::find(island.Faces.begin(), island.Faces.end(), face) != island.Faces.end())
                        {
                            if (std::find(island.Faces.begin(), island.Faces.end(), adjFace) != island.Faces.end())
                            {
                                n += adjFace->GetNormal();
                                break;
                            }
                        }
                    }
                }
            }

            n = Math::normalize(n);
            normals.push_back(n);

            if (face->useUVOverride)
            {
                uvCoords.push_back(face->uvOverrides[uvOverrideCounter]);
            }

            currentHalfEdge = currentHalfEdge->next;
            uvOverrideCounter++;

        } while (currentHalfEdge != initialHalfEdge);
    
        assert(positions.size() >= 3);

        // Get centroid of positions
        Vec3f centroid = Vec3f(0.0f);
        for (Vec3f pos : positions)
        {
            centroid += pos;
        }
        centroid /= positions.size();

        for (int i = 0; i < positions.size(); ++i)
        {
            Vec3f pos = positions[i];
            Vec3f normal = normals[i];

            Vec3f a, b, c;
            if (i <= 2)
            {
                a = positions[0];
                b = positions[1];
                c = positions[2];
            }
            else
            {
                a = positions[0];
                b = positions[i - 1];
                c = positions[i];
            }

            Vec3f ba = b - a;
            Vec3f ca = c - a;

            ba = Math::normalize(ba);
            ca = Math::normalize(ca);

            if (face->flipFace)
            {
                normal = -normal;
            }

            Vec2f texCoords;
            Vec3f vertToOrigin = pos;
            float edgeProj = Math::dot(vertToOrigin, bestRectRight);
            float normalProj = Math::dot(vertToOrigin, bestRectUp);

            texCoords.x = edgeProj;
            texCoords.y = normalProj;

            texCoords.x *= 0.25f;
            texCoords.y *= 0.25f;

            // Apply uv nudge
            texCoords.x += face->textureNudgeU;
            texCoords.y += face->textureNudgeV;

            // Apply uv scale
            texCoords.x *= face->textureScaleU;
            texCoords.y *= face->textureScaleV;
            
            // Apply uv rotation
            float cosRot = cosf(face->textureRot);
            float sinRot = sinf(face->textureRot);
            Vec2f rotatedTexCoords;
            rotatedTexCoords.x = texCoords.x * cosRot - texCoords.y * sinRot;
            rotatedTexCoords.y = texCoords.x * sinRot + texCoords.y * cosRot;

            texCoords = rotatedTexCoords;

            if (face->useUVOverride)
            {
                texCoords = uvCoords[i];
            }

            Vertices.insert(Vertices.end(),
                {
                    // Positions            // Normals (TBD)                // Colours                  // Texcoords
                    pos.x, pos.y, pos.z,    normal.x, normal.y, normal.z,   1.0f, 1.0f, 1.0f, 1.0f,     texCoords.x, texCoords.y
                });
            std::vector<unsigned int> newIndices;
        }
        for (unsigned int i = 0; i < positions.size(); ++i)
        {
            Indices.insert(Indices.end(), i);
        }
        //Indices.insert(Indices.end(), 0);

        if (face->flipFace)
        {
            std::reverse(Indices.begin(), Indices.end());
        }

        StaticMesh_ID heMeshId = m_Renderer.LoadMesh(m_TexturedMeshFormat, Vertices, Indices);
        m_Renderer.SetMeshDrawType(heMeshId, DrawType::TriangleFan);

        StaticMesh heMesh;
        heMesh.Id = heMeshId;
        heMesh.LoadedFromFile = false;

        //if (face->material)
        {
            mesh->m_RepModels.push_back(Model(heMesh, face->material));
        }
        //else
        //{
        //    mesh->m_RepModels.push_back(Model(heMesh, m_DebugMaterial));
        //}
    }
}

std::vector<he::PolygonFace> GraphicsModule::GetPolygonsInsideDecalProjectionCube(Decal& decal, he::HalfEdgeMesh* mesh)
{
    std::vector<he::PolygonFace> result;

    // Get decal projection cube plane
    std::vector<Plane> decalPlanes = decal.GetProjectionCubePlanes();

    std::vector<he::PolygonFace> meshFaces;
    he::ConvertHalfEdgeMeshToPolys(*mesh, meshFaces);

    for (he::PolygonFace& face : meshFaces)
    {
        he::PolygonFace clippedFace = face;
        he::PolygonFace frontPolyFace;
        for (Plane& plane : decalPlanes)
        {
            he::SplitPolygonByPlane(clippedFace, plane, frontPolyFace, clippedFace);
        }
        result.push_back(clippedFace);
    }

    return result;
}

void GraphicsModule::UpdateDecalRepModel(Decal* decal, Scene* inScene)
{
    if (decal->m_RepModel)
    {
        m_Renderer.DeleteMesh(decal->m_RepModel->m_StaticMesh.Id);
        delete decal->m_RepModel;
    }

    std::vector<he::PolygonFace> clippedFaces;

    for (std::shared_ptr<he::HalfEdgeMesh> heMesh : inScene->GetHalfEdgeMeshes())
    {
        std::vector<he::PolygonFace> facesInsideDecal = GetPolygonsInsideDecalProjectionCube(*decal, heMesh.get());
        clippedFaces.insert(clippedFaces.end(), facesInsideDecal.begin(), facesInsideDecal.end());
    }

    // Create a new mesh from the clipped faces
    std::vector<float> Vertices;

    std::vector<unsigned int> Indices;

    for (he::PolygonFace& face : clippedFaces)
    {
        if (face.Vertices.size() < 3)
        {
            continue;
        }

        // Triangulate the face (assuming it's convex)
        for (int i = 1; i < face.Vertices.size() - 1; ++i)
        {
            Vec3f a = face.Vertices[0];
            Vec3f b = face.Vertices[i];
            Vec3f c = face.Vertices[i + 1];
            Vec3f normal = Math::cross(b - a, c - a).GetNormalized();

            // Move vertices slightly along the normal to avoid z-fighting with the underlying mesh
            a += normal * -0.01f;
            b += normal * -0.01f;
            c += normal * -0.01f;

            // Get UVs based on position in decal space
            Vec3f decalSpacePosA = decal->GetLocalDecalSpacePosition(a);
            Vec3f decalSpacePosB = decal->GetLocalDecalSpacePosition(b);
            Vec3f decalSpacePosC = decal->GetLocalDecalSpacePosition(c);

            Vec2f uvA = Vec2f(decalSpacePosA.x - 0.5f, decalSpacePosA.y - 0.5f);
            Vec2f uvB = Vec2f(decalSpacePosB.x - 0.5f, decalSpacePosB.y - 0.5f);
            Vec2f uvC = Vec2f(decalSpacePosC.x - 0.5f, decalSpacePosC.y - 0.5f);

            Vertices.insert(Vertices.end(),
                {
                    a.x, a.y, a.z, normal.x, normal.y, normal.z, 1.0f, 1.0f, 1.0f, 1.0f, uvA.x, uvA.y,
                    b.x, b.y, b.z, normal.x, normal.y, normal.z, 1.0f, 1.0f, 1.0f, 1.0f, uvB.x, uvB.y,
                    c.x, c.y, c.z, normal.x, normal.y, normal.z, 1.0f, 1.0f, 1.0f, 1.0f, uvC.x, uvC.y
                });
            Indices.insert(Indices.end(), { (unsigned int)Indices.size(), (unsigned int)Indices.size() + 1, (unsigned int)Indices.size() + 2 });

        }

        StaticMesh_ID decalMeshId = m_Renderer.LoadMesh(m_TexturedMeshFormat, Vertices, Indices);

        StaticMesh decalMesh;
        decalMesh.Id = decalMeshId;
        decalMesh.LoadedFromFile = false;

        decal->m_RepModel = new Model(decalMesh, m_TestMaterial);
    }
}

Model GraphicsModule::CreatePlaneModel(Scene* inScene, Vec2f min, Vec2f max, float elevation, int subsections)
{
    return CreatePlaneModel(inScene, min, max, m_DebugMaterial, elevation, subsections);
}

Model GraphicsModule::CreatePlaneModel(Scene* inScene, Vec2f min, Vec2f max, Material material, float elevation, int subsections)
{
    int Rows = subsections;
    int Columns = subsections;

    float Width = max.x - min.x;
    float Height = max.y - min.y;

    Vec3f SouthWest = Vec3f(min.x, min.y, elevation);
    Vec3f NorthWest = Vec3f(min.x, max.y, elevation);
    Vec3f NorthEast = Vec3f(max.x, max.y, elevation);
    Vec3f SouthEast = Vec3f(max.x, min.y, elevation);

    Vec3f AveragePoint = Vec3f((min.x + max.x) / 2.0f, (min.y + max.y) / 2.0f, elevation);

    std::vector<float> Vertices;
    for (int y = 0; y < Rows + 1; ++y)
    {
        for (int x = 0; x < Columns + 1; ++x)
        {
            float NewX = min.x + (x * Width / Rows);
            float NewY = min.y + (y * Height / Columns);
            float NewZ = elevation;

            float NormX = 0.0f;
            float NormY = 0.0f;
            float NormZ = 1.0f;

            float ColR = 1.0f;
            float ColG = 1.0f;
            float ColB = 1.0f;
            float ColA = 1.0f;

            float TexU = (x * Width / Rows) * .2f;
            float TexV = (y * Height / Columns) * .2f;

            Vec3f NewPoint = Vec3f(NewX, NewY, NewZ) - AveragePoint;
            Vertices.insert(Vertices.end(), { NewPoint.x, NewPoint.y, NewPoint.z, NormX, NormY, NormZ, ColR, ColG, ColB, ColA, TexU, TexV});
        }
    }

    std::vector<ElementIndex> Indices;

    for (int y = 0; y < Rows; ++y)
    {
        for (int x = 0; x < Columns; ++x)
        {
            unsigned int FlatIndex = (y * (Columns + 1)) + x;


            Indices.insert(Indices.end(), { FlatIndex, FlatIndex + (Columns + 1), FlatIndex + (Columns + 2) });
            Indices.insert(Indices.end(), { FlatIndex, FlatIndex + (Columns + 2), FlatIndex + 1 });
        }
    }

    StaticMesh_ID planeMeshId = m_Renderer.LoadMesh(m_TexturedMeshFormat, Vertices, Indices);

    StaticMesh planeMesh;
    planeMesh.Id = planeMeshId;
    planeMesh.LoadedFromFile = false;

    Model result = Model(planeMesh, material);
    result.GetTransform().SetPosition(AveragePoint);
    result.Type = ModelType::PLANE;

    return result;
}

void GraphicsModule::RecalculateTerrainModelNormals(Model& model)
{
    if (model.Type != ModelType::PLANE)
    {
        Engine::Error("Tried to recalculate normals on a non-terrain model");
        return;
    }

    StaticMesh_ID MeshId = model.m_StaticMesh.Id;

    std::vector<Vertex*> Vertices = m_Renderer.MapMeshVertices(MeshId);

    // TODO(fraser): Assumption: plane meshes have same vertex width/height. Will need to store width/height info in model
    int Width = (int)sqrt(Vertices.size());
    int Height = (int)sqrt(Vertices.size());

    for (int i = 0; i < Vertices.size(); ++i)
    {
        int x = i % Width;
        int y = i / Width;

        Vec3f North = Vertices[i]->position + Vec3f(0.0f, 1.0f, 0.0f);
        Vec3f South = Vertices[i]->position + Vec3f(0.0f, -1.0f, 0.0f);
        Vec3f East = Vertices[i]->position + Vec3f(1.0f, 0.0f, 0.0f);
        Vec3f West = Vertices[i]->position + Vec3f(-1.0f, 0.0f, 0.0f);

        if (x != 0)
        {
            West = Vertices[i - 1]->position;
        }
        if (x != Width - 1)
        {
            East = Vertices[i + 1]->position;
        }
        if (y != 0)
        {
            South = Vertices[i - Width]->position;
        }
        if (y != Height - 1)
        {
            North = Vertices[i + Width]->position;
        }

        Vec3f PlaneNorm0 = -Math::cross(North - East, North - West);
        PlaneNorm0 = Math::normalize(PlaneNorm0);

        Vec3f PlaneNorm1 = -Math::cross(South - West, South - East);
        PlaneNorm1 = Math::normalize(PlaneNorm1);

        Vertices[i]->normal = Math::normalize((PlaneNorm0 + PlaneNorm1) / 2.0f);

    }

    m_Renderer.UnmapMeshVertices(MeshId);
}

void GraphicsModule::Draw(Model& model)
{
    if (m_RenderMode == RenderMode::DEFAULT)
    {
        if (!m_CameraMatrixSetThisFrame && m_Camera != nullptr)
        {
            m_Renderer.SetShaderUniformMat4x4f(m_TexturedMeshShader, "Camera", m_Camera->GetCamMatrix());
            m_Renderer.SetShaderUniformVec3f(m_TexturedMeshShader, "CameraPos", m_Camera->GetPosition());
            m_CameraMatrixSetThisFrame = true;
        }

        m_Renderer.SetActiveShader(m_TexturedMeshShader);
        m_Renderer.SetShaderUniformMat4x4f(m_TexturedMeshShader, "Transformation", model.GetTransform().GetTransformMatrix());

        m_Renderer.SetActiveTexture(model.m_Material.m_Normal->GetID(), "NormalMap");
        m_Renderer.SetActiveTexture(model.m_Material.m_Albedo->GetID(), "AlbedoMap");
        m_Renderer.SetActiveTexture(model.m_Material.m_Metallic->GetID(), "MetallicMap");
        m_Renderer.SetActiveTexture(model.m_Material.m_Roughness->GetID(), "RoughnessMap");
        m_Renderer.SetActiveTexture(model.m_Material.m_AO->GetID(), "AOMap");
        m_Renderer.DrawMesh(model.m_StaticMesh.Id);

    }
    else if (m_RenderMode == RenderMode::FULLBRIGHT)
    {
        // Temp(fraser): Matrix set this frame PER render mode
        //if (!m_CameraMatrixSetThisFrame && m_Camera != nullptr)
        //{
        m_Renderer.SetShaderUniformMat4x4f(m_UnlitShader, "Camera", m_Camera->GetCamMatrix());
        m_CameraMatrixSetThisFrame = true;
        //}

        m_Renderer.SetActiveShader(m_UnlitShader);
        m_Renderer.SetShaderUniformMat4x4f(m_UnlitShader, "Transformation", model.GetTransform().GetTransformMatrix());

        m_Renderer.SetActiveTexture(model.m_Material.m_Albedo->GetID(), "AlbedoMap");
        m_Renderer.DrawMesh(model.m_StaticMesh.Id);
    }
}

void GraphicsModule::SetCamera(Camera* camera)
{
    assert(camera);
    m_Camera = camera;
    m_CameraMatrixSetThisFrame = false;
}

void GraphicsModule::SetDirectionalLight(DirectionalLight dirLight)
{
    m_Renderer.SetShaderUniformVec3f(m_TexturedMeshShader, "SunDirection", dirLight.direction);
    m_Renderer.SetShaderUniformVec3f(m_TexturedMeshShader, "SunColour", dirLight.colour);
}

StaticMesh GraphicsModule::CreateStaticMesh(std::vector<float>& BufferData, std::vector<unsigned int>& IndexData)
{
    StaticMesh_ID MeshID = m_Renderer.LoadMesh(m_TexturedMeshFormat, BufferData, IndexData);
    StaticMesh Mesh;
    Mesh.Id = MeshID;
    Mesh.LoadedFromFile = false;
    return Mesh;
}

std::vector<float> GraphicsModule::GetModelVertexBuffer(Model& model)
{
    return m_Renderer.GetMeshVertexData(model.m_StaticMesh.Id);
}

std::vector<unsigned int> GraphicsModule::GetModelIndexBuffer(Model& model)
{
    return m_Renderer.GetMeshIndexData(model.m_StaticMesh.Id);
}

void GraphicsModule::OnFrameStart()
{
    ResetFrameBuffer();

    m_CameraMatrixSetThisFrame = false;
    m_Renderer.ClearScreenAndDepthBuffer();

    if (m_IsDebugDrawInitialized)
    {
        m_DebugLineInfos.clear();
        m_DebugTriangleInfos.clear();
    }
   
}

void GraphicsModule::OnFrameEnd()
{
    if (m_IsDebugDrawInitialized && !m_IsDebugDrawAttachedToFBuffer)
    {
        DrawDebugDrawMesh(*m_Camera);
    }

    //ResetFrameBuffer();
    m_Renderer.SwapBuffer();
}

void GraphicsModule::InitializeDebugDraw()
{
    m_DebugDrawMesh = m_Renderer.CreateEmptyMesh(m_DebugVertFormat, true);
    m_Renderer.SetMeshDrawType(m_DebugDrawMesh, DrawType::Triangle);
    m_IsDebugDrawInitialized = true;
}

void GraphicsModule::InitializeDebugDraw(Framebuffer_ID fBuffer)
{
    InitializeDebugDraw();
    m_IsDebugDrawAttachedToFBuffer = true;
    m_DebugFBuffer = fBuffer;
}

void GraphicsModule::DebugDrawLine(Vec3f a, Vec3f b, float duration, Vec3f colour, float thickness)
{
    assert(m_IsDebugDrawInitialized);

    if (duration == 0.0f)
    {
        DebugDrawLineInfo lineInfo;

        lineInfo.a = a;
        lineInfo.b = b;
        lineInfo.colour = Vec4f(colour.x, colour.y, colour.z, 1.0f);
        lineInfo.thickness = thickness;

        m_DebugLineInfos.push_back(lineInfo);
    }
    else
    {
        float currentTime = Engine::GetElapsedTime();

        TimedDebugDrawLineInfo lineInfo(DebugDrawLineInfo{a, b, Vec4f(colour.x, colour.y, colour.z, 1.0f), thickness}, duration, currentTime);
        m_TimedDebugLineInfos.push_back(lineInfo);
    }
}

void GraphicsModule::DebugDrawLine(LineSegment line, float duration, Vec3f colour, float thickness)
{
    DebugDrawLine(line.a, line.b, duration, colour, thickness);
}

void GraphicsModule::DebugDrawModelMesh(Model model, float duration, Vec3f colour)
{
    assert(m_IsDebugDrawInitialized);

    Mat4x4f modelTransform = model.GetTransform().GetTransformMatrix();

    std::vector<Vertex*> vertices = m_Renderer.MapMeshVertices(model.m_StaticMesh.Id);
    std::vector<unsigned int*> indices = m_Renderer.MapMeshElements(model.m_StaticMesh.Id);
    for (int j = 0; j < indices.size(); j += 3)
    {
        DebugDrawLine(vertices[*indices[j]]->position * modelTransform, vertices[*indices[(size_t)j + 1]]->position * modelTransform, duration, colour);

        DebugDrawLine(vertices[*indices[(size_t)j + 1]]->position * modelTransform, vertices[*indices[(size_t)j + 2]]->position * modelTransform, duration, colour);

        DebugDrawLine(vertices[*indices[(size_t)j + 2]]->position * modelTransform, vertices[*indices[j]]->position * modelTransform, duration, colour);
    }
    m_Renderer.UnmapMeshVertices(model.m_StaticMesh.Id);
    m_Renderer.UnmapMeshElements(model.m_StaticMesh.Id);
}

void GraphicsModule::DebugDrawAABB(AABB box, float duration, Vec3f colour, Mat4x4f transform)
{
    assert(m_IsDebugDrawInitialized);
    Vec3f points[] =
    {
        box.min,
        box.min + Vec3f(0.0f, box.max.y - box.min.y, 0.0f),
        box.min + Vec3f(box.max.x - box.min.x, box.max.y - box.min.y, 0.0f),
        box.min + Vec3f(box.max.x - box.min.x, 0.0f, 0.0f),

        box.max - Vec3f(box.max.x - box.min.x, box.max.y - box.min.y, 0.0f),
        box.max - Vec3f(box.max.x - box.min.x, 0.0f, 0.0f),
        box.max,
        box.max - Vec3f(0.0f, box.max.y - box.min.y, 0.0f)
    };

    for (int i = 0; i < 8; ++i)
    {
        points[i] = points[i] * transform;
    }

    DebugDrawLine(points[0], points[1], duration, colour);
    DebugDrawLine(points[1], points[2], duration, colour);
    DebugDrawLine(points[2], points[3], duration, colour);
    DebugDrawLine(points[3], points[0], duration, colour);

    DebugDrawLine(points[4], points[5], duration, colour);
    DebugDrawLine(points[5], points[6], duration, colour);
    DebugDrawLine(points[6], points[7], duration, colour);
    DebugDrawLine(points[7], points[4], duration, colour);

    DebugDrawLine(points[0], points[4], duration, colour);
    DebugDrawLine(points[1], points[5], duration, colour);
    DebugDrawLine(points[2], points[6], duration, colour);
    DebugDrawLine(points[3], points[7], duration, colour);
}

void GraphicsModule::DebugDrawPoint(Vec3f p, float duration, Vec3f colour)
{
    assert(m_IsDebugDrawInitialized);


    //if (m_DebugLineMap.find(colour) == m_DebugLineMap.end())
    //{
    //    m_DebugLineMap[colour] = std::vector<float>();
    //}

    //m_DebugLineMap[colour].insert(m_DebugLineMap[colour].end(), {
    //    p.x, p.y - 0.5f, p.z, p.x, p.y + 0.5f, p.z,
    //    p.x - 0.5f, p.y, p.z, p.x + 0.5f, p.y, p.z,
    //    p.x, p.y, p.z - 0.5f, p.x, p.y, p.z + 0.5f,

    //    });
}

void GraphicsModule::DebugDrawSphere(Vec3f p, float radius /*= 1.0f*/, float duration /*= 0.0f*/, Vec3f colour /*= Vec3f(1.0f, 1.0f, 1.0f)*/)
{
    Vec3f Top = p + Vec3f(0.0f, 0.0f, 1.0f) * radius;
    Vec3f Bot = p + Vec3f(0.0f, 0.0f, -1.0f) * radius;
    Vec3f Left = p + Vec3f(1.0f, 0.0f, 0.0f) * radius;
    Vec3f Right = p + Vec3f(-1.0f, 0.0f, 0.0f) * radius;
    Vec3f Back = p + Vec3f(0.0f, -1.0f, 0.0f) * radius;
    Vec3f Front = p + Vec3f(0.0f, 1.0f, 0.0f) * radius;

    Vec3f CenterPoints[10];

    for (int i = 0; i < 10; ++i)
    {
        CenterPoints[i] = p + Math::rotate(Vec3f(radius, 0.0f, 0.0f), i * (3.1415f * 2.0f / 10.0f), Vec3f(0.0f, 0.0f, 1.0f));
    }

    for (int i = 0; i < 10; ++i)
    {
        if (i == 9)
        {
            DebugDrawLine(CenterPoints[i], CenterPoints[0], duration, colour);
        }
        else
        {
            DebugDrawLine(CenterPoints[i], CenterPoints[i + 1], duration, colour);
        }
    }

    DebugDrawLine(Top, Left, duration, colour);
    DebugDrawLine(Top, Right, duration, colour);
    DebugDrawLine(Top, Back, duration, colour);
    DebugDrawLine(Top, Front, duration, colour);

    DebugDrawLine(Bot, Left, duration, colour);
    DebugDrawLine(Bot, Right, duration, colour);
    DebugDrawLine(Bot, Back, duration, colour);
    DebugDrawLine(Bot, Front, duration, colour);

    DebugDrawLine(Back, Left, duration, colour);
    DebugDrawLine(Left, Front, duration, colour);
    DebugDrawLine(Front, Right, duration, colour);
    DebugDrawLine(Right, Back, duration, colour);

}

void GraphicsModule::DebugDrawArrow(Vec3f a, Vec3f b, float duration, Vec3f colour)
{
    DebugDrawLine(a, b, duration, colour);

    // Draw arrow head as a cone
    Vec3f dir = b - a;

    Vec3f up = Math::normalize(dir);

    Vec3f right = Math::cross(up, Vec3f(0.0f, 0.0f, 1.0f));

    if (right.IsNearlyZero())
    {
        right = Math::normalize(Math::cross(up, Vec3f(0.0f, 1.0f, 0.0f)));
    }

    right = Math::normalize(right);

    Vec3f forward = Math::cross(right, up);

    float arrowHeadLength = 0.1f * Math::magnitude(dir);

    Vec3f arrowHeadBase = b - up * arrowHeadLength;

    DebugDrawCone(arrowHeadBase, b, arrowHeadLength * 0.5f, 5, duration, colour);
}

void GraphicsModule::DebugDrawCylinder(Vec3f base, Vec3f tip, float radius, int numSegments, float duration, Vec3f colour)
{
    Vec3f dir = tip - base;
    Vec3f up = Math::normalize(dir);
    Vec3f right = Math::cross(up, Vec3f(0.0f, 0.0f, 1.0f));
    if (right.IsNearlyZero())
    {
        right = Math::normalize(Math::cross(up, Vec3f(0.0f, 1.0f, 0.0f)));
    }
    
    right = Math::normalize(right);
    
    Vec3f forward = Math::cross(right, up);
    std::vector<Vec3f> basePoints;
    std::vector<Vec3f> tipPoints;
    for (int i = 0; i < numSegments; ++i)
    {
        float angle = (i / (float)numSegments) * 2.0f * 3.1415f;
        Vec3f offset = (right * cosf(angle) + forward * sinf(angle)) * radius;
        basePoints.push_back(base + offset);
        tipPoints.push_back(tip + offset);
    }
    for (int i = 0; i < numSegments; ++i)
    {
        int nextIndex = (i + 1) % numSegments;
        DebugDrawLine(basePoints[i], basePoints[nextIndex], duration, colour);
        DebugDrawLine(tipPoints[i], tipPoints[nextIndex], duration, colour);
        DebugDrawLine(basePoints[i], tipPoints[i], duration, colour);
    }
}

void GraphicsModule::DebugDrawFrustum(Vec3f pos, Vec3f forward, Vec3f up, float fov, float aspectRatio, float nearPlane, float farPlane, float duration, Vec3f colour)
{

    
}

void GraphicsModule::DebugDrawCone(Vec3f base, Vec3f tip, float baseRadius, int numSegments, float duration, Vec3f colour)
{
    Vec3f axis = base - tip;
    float height = Math::magnitude(axis);

    axis /= height;

    // Find 2 vectors perpendicular to the axis
    Vec3f reference;

    if (std::abs(axis.x) < 0.9f)
        reference = Vec3f(1.0f, 0.0f, 0.0f);
    else
        reference = Vec3f(0.0f, 1.0f, 0.0f);

    Vec3f u = Math::normalize(Math::cross(axis, reference));
    Vec3f v = Math::normalize(Math::cross(axis, u));

    Vec3f previousPoint;

    for (int i = 0; i <= numSegments; ++i)
    {
        float t = (float)i / numSegments;
        float angle = t * 2.0f * 3.1415f;

        Vec3f point = base + 
            u * (std::cos(angle) * baseRadius) + 
            v * (std::sin(angle) * baseRadius);

        if (i > 0)
        {
            DebugDrawLine(previousPoint, point, duration, colour);
        }
        DebugDrawLine(tip, point, duration, colour);

        previousPoint = point;
    }
}

void GraphicsModule::DebugDrawTriangle(Vec3f a, Vec3f b, Vec3f c, float duration, Vec4f colour)
{
    if (duration == 0.0f)
    {
        DebugDrawTriangleInfo triInfo;
        triInfo.a = a;
        triInfo.b = b;
        triInfo.c = c;
        triInfo.colour = colour;
        m_DebugTriangleInfos.push_back(triInfo);
    }
    else
    {
        float currentTime = Engine::GetElapsedTime();
        TimedDebugDrawTriangleInfo triInfo(DebugDrawTriangleInfo{a, b, c, colour}, duration, currentTime);
        m_TimedDebugTriangleInfos.push_back(triInfo);
    }
}

void GraphicsModule::DebugDrawPlane(Vec3f pointOnPlane, Vec3f planeNormal, float planeSize, float duration, Vec3f colour)
{
    Vec3f planeRight = Math::cross(planeNormal, Vec3f(0.0f, 0.0f, 1.0f));
    if (planeRight.IsNearlyZero())
    {
        planeRight = Math::cross(planeNormal, Vec3f(0.0f, 1.0f, 0.0f));
    }
    planeRight = planeRight.GetNormalized();
    Vec3f planeUp = Math::cross(planeRight, planeNormal).GetNormalized();
    Vec3f corner1 = pointOnPlane + (planeRight * planeSize) + (planeUp * planeSize);
    Vec3f corner2 = pointOnPlane - (planeRight * planeSize) + (planeUp * planeSize);
    Vec3f corner3 = pointOnPlane - (planeRight * planeSize) - (planeUp * planeSize);
    Vec3f corner4 = pointOnPlane + (planeRight * planeSize) - (planeUp * planeSize);
    DebugDrawLine(corner1, corner2, duration, colour);
    DebugDrawLine(corner2, corner3, duration, colour);
    DebugDrawLine(corner3, corner4, duration, colour);
    DebugDrawLine(corner4, corner1, duration, colour);

    DebugDrawArrow(pointOnPlane, pointOnPlane + planeNormal * planeSize, duration, colour);
}

void GraphicsModule::DebugDrawPlane(Plane plane, float planeSize, float duration, Vec3f colour)
{
    DebugDrawPlane(plane.center, plane.normal, planeSize, duration, colour);
}

Vec2i GraphicsModule::GetViewportSize()
{
    return m_Renderer.GetViewportSize();
}

void GraphicsModule::SetRenderMode(RenderMode mode)
{
    m_RenderMode = mode;
}

void GraphicsModule::DrawDebugDrawMesh(Camera cam)
{
    m_Renderer.ClearMesh(m_DebugDrawMesh);
    
    for (auto it = m_TimedDebugLineInfos.begin(); it != m_TimedDebugLineInfos.end();)
    {
        float currentTime = Engine::GetElapsedTime();
        if (currentTime - it->startTime >= it->duration)
        {
            it = m_TimedDebugLineInfos.erase(it);
        }
        else
        {
            m_DebugLineInfos.push_back(it->info);
            ++it;
        }
    }
    
    if (m_DebugLineInfos.size() > 0)
    {
        // Create mesh data for all lines in m_DebugLineMap, with each line being a quad with thickness
        std::vector<float> vertices;
        std::vector<ElementIndex> indices;
        
        unsigned int indexOffset = 0;

        for (auto& lineInfo : m_DebugLineInfos)
        {
            Vec3f a = lineInfo.a;
            Vec3f b = lineInfo.b;
            Vec4f colour = lineInfo.colour;
            float thickness = lineInfo.thickness;

            Vec3f dir = b - a;
            Vec3f up = Math::normalize(dir);

            Vec3f camPos = cam.GetPosition();

            Vec3f right = Math::cross(up, Math::normalize(camPos - a));
            if (right.IsNearlyZero())
            {
                right = Math::normalize(Math::cross(up, Math::normalize(camPos - a)));
            }

            right = Math::normalize(right) * thickness * 0.5f;
            
            std::vector<float> lineVertices =
            {
                // Position                                     // Colour
                a.x - right.x, a.y - right.y, a.z - right.z,    colour.x, colour.y, colour.z, colour.w,
                a.x + right.x, a.y + right.y, a.z + right.z,    colour.x, colour.y, colour.z, colour.w,
                b.x + right.x, b.y + right.y, b.z + right.z,    colour.x, colour.y, colour.z, colour.w,
                b.x - right.x, b.y - right.y, b.z - right.z,    colour.x, colour.y, colour.z, colour.w
            };

            std::vector<ElementIndex> lineIndices =
            {
                indexOffset, indexOffset + 2, indexOffset + 1,
                indexOffset, indexOffset + 3, indexOffset + 2
            };

            vertices.insert(vertices.end(), lineVertices.begin(), lineVertices.end());
            indices.insert(indices.end(), lineIndices.begin(), lineIndices.end());

            indexOffset += 4;
        }

        m_Renderer.UpdateMeshData(m_DebugDrawMesh, m_DebugVertFormat, vertices, indices);

        m_Renderer.SetActiveShader(m_DebugLineShader);
        m_Renderer.SetShaderUniformMat4x4f(m_DebugLineShader, "Camera", cam.GetCamMatrix());
        m_Renderer.DrawMesh(m_DebugDrawMesh);
    }

    m_Renderer.ClearMesh(m_DebugDrawMesh);
    
    if (m_TimedDebugTriangleInfos.size() > 0)
    {
        for (auto it = m_TimedDebugTriangleInfos.begin(); it != m_TimedDebugTriangleInfos.end();)
        {
            float currentTime = Engine::GetElapsedTime();
            if (currentTime - it->startTime >= it->duration)
            {
                it = m_TimedDebugTriangleInfos.erase(it);
            }
            else
            {
                m_DebugTriangleInfos.push_back(it->info);
                ++it;
            }
        }
    }

    if (m_DebugTriangleInfos.size() > 0)
    {
        std::vector<float> vertices;
        std::vector<ElementIndex> indices;
        unsigned int indexOffset = 0;
        for (auto& triInfo : m_DebugTriangleInfos)
        {
            Vec3f a = triInfo.a;
            Vec3f b = triInfo.b;
            Vec3f c = triInfo.c;
            Vec4f colour = triInfo.colour;
            std::vector<float> triVertices =
            {
                // Position                 // Colour
                a.x, a.y, a.z,              colour.x, colour.y, colour.z, colour.w,
                b.x, b.y, b.z,              colour.x, colour.y, colour.z, colour.w,
                c.x, c.y, c.z,              colour.x, colour.y, colour.z, colour.w
            };
            std::vector<ElementIndex> triIndices =
            {
                indexOffset, indexOffset + 1, indexOffset + 2
            };
            vertices.insert(vertices.end(), triVertices.begin(), triVertices.end());
            indices.insert(indices.end(), triIndices.begin(), triIndices.end());
            indexOffset += 3;
        }
        m_Renderer.UpdateMeshData(m_DebugDrawMesh, m_DebugVertFormat, vertices, indices);
        m_Renderer.SetActiveShader(m_DebugLineShader);
        m_Renderer.SetShaderUniformMat4x4f(m_DebugLineShader, "Camera", cam.GetCamMatrix());
        m_Renderer.DrawMesh(m_DebugDrawMesh);
    }
}

MeshData GraphicsModule::GetVertexDataForQuad()
{
    std::vector<float> vertices =
    {
        // Position                 // UV
        -1.0f, -1.0f,               0.0f, 0.0f,
        -1.0f, 1.0f,                0.0f, 1.0f,
        1.0f, 1.0f,                 1.0f, 1.0f,
        1.0f, -1.0f,                1.0f, 0.0f,
    };

    std::vector<ElementIndex> indices =
    {
        0, 1, 2,
        0, 2, 3
    };

    return MeshData(vertices, indices);
}

MeshData GraphicsModule::GetVertexDataFor3DQuad()
{
    std::vector<float> vertices =
    {
        // Position             // Normals          // Colours                  // UV
        -1.0f, -1.0f, 0.0f,     0.0f, 0.0f, 1.0f,   1.0f, 1.0f, 1.0f, 1.0f,     0.0f, 0.0f,
        -1.0f, 1.0f, 0.0f,      0.0f, 0.0f, 1.0f,   1.0f, 1.0f, 1.0f, 1.0f,     0.0f, 1.0f,
        1.0f, 1.0f, 0.0f,       0.0f, 0.0f, 1.0f,   1.0f, 1.0f, 1.0f, 1.0f,     1.0f, 1.0f,
        1.0f, -1.0f, 0.0f,      0.0f, 0.0f, 1.0f,   1.0f, 1.0f, 1.0f, 1.0f,     1.0f, 0.0f,
    };

    std::vector<ElementIndex> indices =
    {
        0, 1, 2,
        0, 2, 3
    };

    return MeshData(vertices, indices);
}

void GraphicsModule::Resize(Vec2i newSize)
{
    m_Renderer.ResetToScreenBuffer();
}
