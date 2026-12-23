#version 460
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_GOOGLE_include_directive: require

#include "include/Math.iglsl"
#include "include/Mesh.iglsl"
#include "include/Lights.iglsl"

layout(location = 0) in vec4 worldPosition;
layout(location = 1) in vec2 texCoords[8];
layout(location = 9) in vec3 inNormal;
layout(location = 10) in vec4 vertColor;
layout(location = 11) flat in uint renderableIndex;
layout(location = 12) in vec4 inTangent;
layout(location = 0) out vec4 outColor;

struct UniformGrid
{
    vec4 max;
    vec4 min;
	uint numberOfDivisions;
    uint currentFrame;
};

layout(push_constant) uniform globalConstantContext 
{
    UniformGrid grid;
} gcc;

layout(set = 0, binding = 0) uniform globalCameraData
{
    mat4 view;
    mat4 proj;
    Frustum f;
    mat4 world;
} cData;

layout(set = 1, binding = 0) uniform sampler globalSamplerLinear;

layout(set = 1, binding = 1) readonly buffer globalShadowMapViewProjs
{
    ShadowMapViewProj viewProjs[];
} sm;

layout(set = 1, binding = 2) readonly buffer globalShadowAtlasViewRanges
{
    ShadowMapView views[];
} sv;

layout(set = 1, binding = 3) readonly buffer globalTextureRange 
{
    uint indices[];
} tr;

layout(set = 1, binding = 4) uniform samplerShadow globalShadowSampler;

layout(set = 1, binding = 5) uniform texture2D globalDepthTextures[3];

layout(set = 1, binding = 6) uniform texture2D globalImageTextures[];

layout(set = 2, binding = 3) readonly buffer globalLightStructsBuffer 
{
    LightSource objects[];
} lsb;

layout(set = 2, binding = 4) uniform usamplerBuffer globalLightTypes;

layout(set = 2, binding = 5) uniform globalMaterialBuffer
{
   Material mData[50];
} mb;

layout(set = 2, binding = 6) readonly buffer globalMeshRenderablesBuffer 
{
    MeshRenderable renderables[];
} mrb;

layout(set = 2, binding = 7) uniform usamplerBuffer globalMaterialIndices;

layout(set = 2, binding = 8) readonly buffer globalBlendBuffer
{
    BlendDetails details[];
} bb;

layout(set = 2, binding = 9) uniform usamplerBuffer globalBlendIndices;

layout(set = 2, binding = 12) uniform usamplerBuffer globalLightGridOffsets;
layout(set = 2, binding = 13) uniform usamplerBuffer globalLightGridCounts;
layout(set = 2, binding = 14) uniform usamplerBuffer globalLightGridAllocations;

layout(set = 2, binding = 15) readonly buffer globalMeshGeometryTransformAdjoints
{
    mat4 matrices[];
} mgrta[3];

uint GetPointCubeFace(vec3 v) {
    vec3 vAbs = abs(v);

    uint faceIndex = 0;
 
    if (vAbs.z >= vAbs.x && vAbs.z >= vAbs.y) 
    {
        faceIndex = v.z < 0.0 ? 5 : 4;
    } 
    else if (vAbs.y >= vAbs.x) 
    {
        faceIndex = v.y < 0.0 ? 3 : 2;
    } 
    else 
    {
        faceIndex = v.x < 0.0 ? 1 : 0;
    }
    
    return faceIndex;
}

float ShadowContribution(uvec2 lightViewIndex, vec3 normal, vec3 lightingDir)
{
    ShadowMapViewProj sViewProj = sm.viewProjs[lightViewIndex.x + lightViewIndex.y];
    ShadowMapView sViewRange = sv.views[lightViewIndex.x + lightViewIndex.y];

    vec4 smTransCoords = sViewProj.shadowMapViewProj * worldPosition;

    vec3 projCoords = smTransCoords.xyz / smTransCoords.w;

    if (projCoords.z < 0.0 || projCoords.z > 1.0)
    {
        return 1.0; // behind the shadow caster or too far away
    }

    if (any(lessThan(projCoords.xy, vec2(-1.0))) || any(greaterThan(projCoords.xy, vec2(1.0))) )
    {
        return 1.0; //outside the projection frustum (guard band is included in fovof projection matrix);
    }

    vec2 projCoordsPair = projCoords.xy * 0.5 + 0.5;

    vec2 sViewOff = vec2(sViewRange.xOff, sViewRange.yOff);
    vec2 sViewScale = vec2(sViewRange.xScale, sViewRange.yScale);

    projCoordsPair  = (sViewScale * projCoordsPair) + sViewOff;

    float bias = max(0.05 * (1.0 - dot(normal, lightingDir)), 0.005);

    float currentDepth = projCoords.z;

    return texture(
        sampler2DShadow(globalDepthTextures[gcc.grid.currentFrame], globalShadowSampler),
        vec3(projCoordsPair, currentDepth - bias)
    );
}

vec4 DoLights(vec3 normal, vec4 color, uint renderableIndex, vec3 specularBase, float shininess)
{
    vec3 camPos = cData.world[3].xyz;

    vec3 DiffuseColor = vec3(0.0);

    vec3 SpecularColor = vec3(0.0);

    vec3 AmbientColor = vec3(0.0);

    vec3 viewPosToWorldPos = normalize(camPos - worldPosition.xyz);

    vec3 range = gcc.grid.max.xyz - gcc.grid.min.xyz;

    vec3 cell = ((worldPosition.xyz - gcc.grid.min.xyz) / range) * float(gcc.grid.numberOfDivisions);

    uvec3 inGridPos = uvec3(clamp(floor(cell), vec3(0.0), vec3(float(gcc.grid.numberOfDivisions - 1))));

    uint gridIndex = (inGridPos.x * gcc.grid.numberOfDivisions * gcc.grid.numberOfDivisions) + (inGridPos.y * gcc.grid.numberOfDivisions) + inGridPos.z;
  
    uint lightOffsets =  texelFetch(globalLightGridOffsets, int(gridIndex)).r;
    uint ltc =  texelFetch(globalLightGridCounts, int(gridIndex)).r;

    uint dc = GET_LIGHT_TYPE_DIRECTIONAL_COUNT(ltc);
    uint poc = GET_LIGHT_TYPE_POINT_COUNT(ltc);
    uint sc = GET_LIGHT_TYPE_SPOT_COUNT(ltc);

    uint lightCount = dc+poc+sc;

    for (uint lightIter = 0; lightIter<lightCount; lightIter++)
    {
        uint currentLightIndex = texelFetch(globalLightGridAllocations, int(lightOffsets+lightIter)).r;

        LightSource light = lsb.objects[currentLightIndex];

        uint lType = uint(texelFetch(globalLightTypes, int(currentLightIndex)).r);

        vec3 lightColor = light.color.xyz/255.0;

        float diffuseIntensity = light.color.w;

        vec3 lightDirection = light.direction.xyz;

        uint lightViewIndex = floatBitsToUint(light.direction.w);
        
        if (lType == LIGHT_TYPE_DIRECTIONAL)
        {
            vec3 lightingDir = normalize(-lightDirection); 

            vec3 H = normalize(lightingDir + viewPosToWorldPos);

            float diffuse = max(dot(normal, lightingDir), 0.0);

            float specFactor = max(dot(normal, H), 0.0);

            specFactor = (diffuse > 0.0) ? pow(specFactor, shininess) : 0.0;

            float shadowColor = ShadowContribution(uvec2(lightViewIndex, 0), normal, lightingDir);

            DiffuseColor += lightColor * diffuse * diffuseIntensity * shadowColor;

            AmbientColor += light.ancillary.xyz * shadowColor;

            SpecularColor += lightColor * specularBase * specFactor * shadowColor;
        }
        else if (lType == LIGHT_TYPE_POINT)
        {
            vec3 lightingDir = light.pos.xyz - worldPosition.xyz;

            float distance = length(lightingDir);

            lightingDir = normalize(lightingDir);

            float diffuse = max(dot(normal, lightingDir), 0.0);

            vec3 H = normalize(lightingDir + viewPosToWorldPos);

            float attenuation = (1.0/(.01 + (.25 * distance) + (.67 * distance * distance)));

            float specFactor = max(dot(normal, H), 0.0);

            specFactor = (diffuse > 0.0) ? pow(specFactor, shininess) : 0.0;

            float shadowColor = ShadowContribution(uvec2(lightViewIndex, GetPointCubeFace(worldPosition.xyz - light.pos.xyz)), normal, lightingDir);

            AmbientColor += light.ancillary.xyz * attenuation;

            DiffuseColor += lightColor * diffuse * diffuseIntensity * attenuation * shadowColor;

            SpecularColor += lightColor * specularBase * specFactor * attenuation * shadowColor;
        }
        else if (lType == LIGHT_TYPE_SPOT)
        {
            vec3 lightingDir = normalize(-lightDirection);

            vec3 lightLook =  light.pos.xyz - worldPosition.xyz;

            float distance = max(length(lightLook), 0.001);

            float d2 = max(distance*distance, 0.01);

            lightLook /= distance;

            vec3 H = normalize(lightLook + viewPosToWorldPos);

            float diffuse = max(dot(normal.xyz, lightLook), 0.0);

            float cosTheta = dot(lightLook, lightingDir);

            float spotFactor = smoothstep(light.ancillary.w, light.ancillary.z, cosTheta);

            float specFactor = max(dot(H, normal), 0.0);

            specFactor = (diffuse > 0.0) ? pow(specFactor, shininess) : 0.0;

            float shadowColor = ShadowContribution(uvec2(lightViewIndex, 0), normal, lightingDir);

            DiffuseColor += lightColor * diffuse * diffuseIntensity * spotFactor * (1.0/d2) * shadowColor;

            SpecularColor += lightColor * specularBase * specFactor * spotFactor * (1.0/d2) * shadowColor;
        }
    }

    return vec4(AmbientColor + (color.xyz * DiffuseColor + SpecularColor), color.w);
}

struct PixelColorData
{
    vec3 diffuse;
    vec3 specular;
    vec3 normal;
    vec3 emissive;
    float shininess;
};

PixelColorData ZeroColorData()
{
    PixelColorData data;

    data.diffuse = vec3(0.0);
    data.specular = vec3(0.0);
    data.normal = vec3(0.0);
    data.emissive = vec3(0.0);
    data.shininess = 0.0; 

    return data;
}

float GetPixelBlendWeight(BlendDetails details)
{
    float ret = 1.0;
    
    uint type = GET_BLEND_DETAILS_TYPE(details.typeAlphaMapHandleBlendFactor);

    uint handOrFact = GET_BLEND_DETAILS_HANDLE_OR_FACTOR(details.typeAlphaMapHandleBlendFactor);

    uint texCoordIndex = GET_BLEND_DETAILS_HANDLE_TEX_COORDS(details.typeAlphaMapHandleBlendFactor);

    switch(type)
    {
        case ConstantAlpha:
            ret = float(handOrFact) / float(BLEND_DETAILS_HANDLE_OR_FACTOR_MAX);
            break;
        case BlendMap:
            ret = texture(sampler2D(globalImageTextures[handOrFact], globalSamplerLinear), texCoords[texCoordIndex]).r;
            break;
        default:
            break;
    }

    return ret;
}

void main() 
{
    uint materialStartBlendLayerStartMaterialCount = mrb.renderables[renderableIndex].meshMaterialStartBlendLayerStartMaterialCount;

    uint materialStart = GET_MESH_RENDERABLE_MATERIAL_START(materialStartBlendLayerStartMaterialCount);

    uint blendStart = GET_MESH_RENDERABLE_BLEND_LAYERS_START(materialStartBlendLayerStartMaterialCount);

    uint materialCount = GET_MESH_RENDERABLE_MATERIAL_COUNT(materialStartBlendLayerStartMaterialCount);

    mat3 normalMatrix = mat3(mgrta[1].matrices[renderableIndex]);

    PixelColorData accumulatedColorData = ZeroColorData();

    bool lightAffected = false;

    for (uint i = 0; i<materialCount; i++)
    {
        uint materialIndex = uint(texelFetch(globalMaterialIndices, int(materialStart + i)).r);

        uint blendIndex = uint(texelFetch(globalBlendIndices, int(blendStart + i)).r);

        Material mat = mb.mData[materialIndex];

        BlendDetails details = bb.details[blendIndex];

        PixelColorData colorData = ZeroColorData();

        float w = GetPixelBlendWeight(details);

        colorData.diffuse = mat.albedoColor.xyz;
        colorData.specular = mat.specular.xyz;
        colorData.emissive = mat.emissive.xyz;
        colorData.shininess = mat.specular.w;

        uint packedMaterialFlacDataTextureCountAndStart = floatBitsToUint(mat.albedoColor.w);

        uint textureStart = GET_MATERIAL_TEXTURE_OFFSET(packedMaterialFlacDataTextureCountAndStart);

        uint materialFlacData = GET_MATERIAL_FLAGS(packedMaterialFlacDataTextureCountAndStart);

        uint textureCount = 0;
        
        if ((materialFlacData & ALBEDOMAPPED) == ALBEDOMAPPED)
        {
           uint textureImageCoordIndex = tr.indices[textureStart + textureCount++];

           uint textureCoordIndex = GET_TEXTURE_RANGE_TEX_COORD_INDEX(textureImageCoordIndex);

           uint textureImageIndex = GET_TEXTURE_RANGE_TEX_IMAGE_INDEX(textureImageCoordIndex);

           colorData.diffuse *= texture(sampler2D(globalImageTextures[textureImageIndex], globalSamplerLinear), texCoords[textureCoordIndex]).rgb;
        }
    
        if ((materialFlacData & WORLDNORMALMAPPED) == WORLDNORMALMAPPED)
        {
            uint textureImageCoordIndex = tr.indices[textureStart + textureCount++];

            uint textureCoordIndex = GET_TEXTURE_RANGE_TEX_COORD_INDEX(textureImageCoordIndex);

            uint textureImageIndex = GET_TEXTURE_RANGE_TEX_IMAGE_INDEX(textureImageCoordIndex);

            vec3 normal = texture(sampler2D(globalImageTextures[textureImageIndex], globalSamplerLinear), texCoords[textureCoordIndex]).rgb;

            colorData.normal = normalMatrix * (2.0 * normal.xyz - 1.0);

            lightAffected = true;
        } 
        else if ((materialFlacData & TANGENTNORMALMAPPED) == TANGENTNORMALMAPPED)
        {
            vec3 N = normalize(inNormal);
            vec3 T = normalize(inTangent.xyz);

            T = normalize(T - N * dot(N, T));
            vec3 B = inTangent.w * cross(N, T);

            mat3 TBN = mat3(T, B, N);

            uint textureImageCoordIndex = tr.indices[textureStart + textureCount++];

            uint textureCoordIndex = GET_TEXTURE_RANGE_TEX_COORD_INDEX(textureImageCoordIndex);

            uint textureImageIndex = GET_TEXTURE_RANGE_TEX_IMAGE_INDEX(textureImageCoordIndex);

            vec3 normal = texture(sampler2D(globalImageTextures[textureImageIndex], globalSamplerLinear), texCoords[textureCoordIndex]).rgb;

            colorData.normal = TBN * (2.0 * normal.xyz - 1.0);

            lightAffected = true;
        }
        else if ((materialFlacData & VERTEXNORMAL) == VERTEXNORMAL)
        {
            colorData.normal = inNormal;

            lightAffected = true;
        }

        accumulatedColorData.diffuse += (colorData.diffuse * w);
        accumulatedColorData.normal += (colorData.normal * w);
        accumulatedColorData.specular += (colorData.specular * w);
        accumulatedColorData.emissive += (colorData.emissive * w);
        accumulatedColorData.shininess += (colorData.shininess * w);
    }

    vec4 albedoColor = vec4(accumulatedColorData.diffuse, 1.0);

    if (lightAffected)
    {
        albedoColor = DoLights(
            normalize(accumulatedColorData.normal), 
            albedoColor, 
            renderableIndex, 
            accumulatedColorData.specular, accumulatedColorData.shininess
        );
    }

    outColor = vertColor * (albedoColor + vec4(accumulatedColorData.emissive, 0.0));
}