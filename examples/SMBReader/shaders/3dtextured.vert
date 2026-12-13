#version 460
#extension GL_EXT_shader_8bit_storage : enable
#extension GL_ARB_shader_draw_parameters : require
#extension GL_EXT_debug_printf : enable
#extension GL_EXT_spirv_intrinsics : enable
#extension GL_GOOGLE_include_directive: require

#include "include/Math.iglsl"
#include "include/Mesh.iglsl"

layout(location = 0) out vec4 worldPosition;
layout(location = 1) out vec2 texCoords[8];
layout(location = 9) out vec3 normal;
layout(location = 10) out vec4 outColor;
layout(location = 11) flat out uint renderableIndex;
layout(location = 12) out vec4 tangent;

layout(set = 0, binding = 0) uniform globalCameraBuffer
{
    mat4 view;
    mat4 proj;
    mat4 world;
    Frustum f;
} cData;

layout(set = 2, binding = 0) readonly buffer globalMeshDetailsBuffer 
{
    MeshDetails objects[];
} mdb;

layout(set = 2, binding = 1) readonly buffer globalInputVertices
{
	uint8_t vertexByteBuffer[];
} inputVertices;

#include "include/MeshVertexFetch.iglsl"

layout(set = 2, binding = 2) uniform usamplerBuffer globalRenderableIndices;

layout(set = 2, binding = 6) readonly buffer globalMeshRenderablesBuffer
{
    MeshRenderable renderables[];
} mrb;

layout(set = 2, binding = 10) readonly buffer globalGeometryDetailsBuffer
{
    GeometryDetails details[];
} gdb;

layout(set = 2, binding = 11) readonly buffer globalGeometryRenderablesBuffer
{
    GeometryRenderable geomRenderables[];
} grb;

layout(set = 2, binding = 15) readonly buffer globalMeshGeometryTransformAdjoints
{
    mat4 matrices[];
} mgrta[3];

void main() 
{
    renderableIndex = uint(texelFetch(globalRenderableIndices, gl_DrawID).r);

    uint geomInstIndex = mrb.renderables[renderableIndex].geomInstIndex;
    
    uint meshIndex = mrb.renderables[renderableIndex].meshIndex;

    GeometryDetails lGeomDetails = gdb.details[grb.geomRenderables[geomInstIndex].geomDescIndex];

    mat3 normalMatrix = mat3(mgrta[1].matrices[renderableIndex]);
    
    mat4 worldMatrix = mgrta[2].matrices[geomInstIndex] * mgrta[0].matrices[renderableIndex]; 

    uint comp = GET_MESH_DETAILS_VERTEX_COMPONENTS(mdb.objects[meshIndex].vertexComponentsVertexStrideMeshTopologyType);

    uint stride = GET_MESH_DETAILS_VERTEX_STRIDE(mdb.objects[meshIndex].vertexComponentsVertexStrideMeshTopologyType);

    uint offset = (stride * gl_VertexIndex) + mdb.objects[meshIndex].vertexByteOffset;

    normal = vec3(0.0);
    outColor = vec4(1.0);

    if ((comp&COMPONENT_COMPRESSED)==COMPONENT_COMPRESSED)
    {
        if ((comp&COMPONENT_BONES2)==COMPONENT_BONES2)
        {
            offset += 4;
        }

        if ((comp & COMPONENT_TEXTURES1) == COMPONENT_TEXTURES1)
        {
            texCoords[0] = CreateVec2TexCoord16(offset);
            offset += 4;
        }

        if ((comp & COMPONENT_TEXTURES2) == COMPONENT_TEXTURES2)
        {
            texCoords[1] = CreateVec2TexCoord16(offset);
            offset += 4;
        }

        if ((comp & COMPONENT_TEXTURES3) == COMPONENT_TEXTURES3)
        {
            texCoords[2] = CreateVec2TexCoord16(offset);
            offset += 4;
        }

        if ((comp&COMPONENT_NORMAL)==COMPONENT_NORMAL)
        {
            normal = normalMatrix * DecompressNormal(offset);
            offset += 4;
        }

        if ((comp&COMPONENT_TANGENT)==COMPONENT_TANGENT)
        {
            vec4 tangentLocal = DecompressTangent(offset);
            vec3 tangentCopy = normalMatrix * tangentLocal.xyz;
            tangent = vec4(tangentCopy, tangentLocal.w);
            offset += 4;
        }

        if ((comp&COMPONENT_COLOR)==COMPONENT_COLOR)
        {
            outColor = DecompressColor(offset);
            offset += 4;
        }

        if (((comp & COMPONENT_POSITION4) == COMPONENT_POSITION4) || ((comp & COMPONENT_POSITION3) == COMPONENT_POSITION3))
        {
            mat4 VP = cData.proj * cData.view;
            vec4 intPos = vec4(DecompressPosition3FromAABB(offset, lGeomDetails.minMaxBox), 1.0f);
            gl_Position = VP * worldMatrix * intPos;
            worldPosition = worldMatrix * intPos;
        }
    } 
    else 
    {
        if ((comp&COMPONENT_BONES2) == COMPONENT_BONES2)
        {
            offset += 16;
        }

        if ((comp & COMPONENT_TEXTURES1) == COMPONENT_TEXTURES1)
        {
            texCoords[0] = ReconstructVEC2(offset);
            offset += 8;
        }

        if ((comp & COMPONENT_TEXTURES2) == COMPONENT_TEXTURES2)
        {
            texCoords[1] = ReconstructVEC2(offset);
            offset += 8;
        }

        if ((comp & COMPONENT_TEXTURES3) == COMPONENT_TEXTURES3)
        {
            texCoords[2] = ReconstructVEC2(offset);
            offset += 8;
        }

        if ((comp&COMPONENT_NORMAL) == COMPONENT_NORMAL)
        {
            normal = normalMatrix * ReconstructVEC3(offset);
            offset += 12;
        }

        if ((comp&COMPONENT_TANGENT) == COMPONENT_TANGENT)
        {
            vec4 tangentLocal = ReconstructVEC4(offset);
            vec3 tangentCopy = normalMatrix * tangentLocal.xyz;    
            tangent = vec4(tangentCopy, tangentLocal.w);
            offset += 16;
        }

        if ((comp&COMPONENT_COLOR)==COMPONENT_COLOR)
        {
            outColor = ReconstructVEC4(offset);
            offset += 16;
        }

        if ((comp & COMPONENT_POSITION4) == COMPONENT_POSITION4)
        {
            mat4 MVP = cData.proj * cData.view;
            vec4 intPos = ReconstructVEC4(offset);
            gl_Position = MVP * worldMatrix * intPos;
            worldPosition = worldMatrix * intPos;
        }
        else if ((comp &COMPONENT_POSITION3) == COMPONENT_POSITION3)
        {
            mat4 MVP = cData.proj * cData.view;
            vec4 intPos = vec4(ReconstructVEC3(offset), 1.0);
            gl_Position = MVP * worldMatrix * intPos;
            worldPosition = worldMatrix * intPos;
        }
    }
}