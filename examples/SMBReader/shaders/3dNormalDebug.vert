#version 460
#extension GL_EXT_shader_8bit_storage : enable
#extension GL_ARB_shader_draw_parameters : require
#extension GL_GOOGLE_include_directive: require

#include "include/Math.iglsl"
#include "include/Mesh.iglsl"

layout(location = 0) out vec4 color;

layout(set = 0, binding = 0) uniform GlobalContext 
{
    mat4 view;
    mat4 proj;
    mat4 world;
    Frustum f;
} gs;

layout(set = 1, binding = 1) uniform texture2D Textures[];
layout(set = 1, binding = 0) uniform sampler samplerLinear;

layout(set = 2, binding = 0) readonly buffer PMBuffer 
{
    MeshDetails objects[];
} perModelBuffer;

layout(set = 2, binding = 1) readonly buffer InputVertices 
{
	uint8_t vertexData[];
} VertexData;

#include "include/MeshVertexFetch.iglsl"

layout(set = 2, binding = 2) uniform usamplerBuffer globalRenderableIndices;

layout(set = 2, binding = 3) readonly buffer RENDBuffer
{
    MeshRenderable renderables[];
} rends;

layout(set = 2, binding = 4) readonly buffer GeomDescBuffer
{
    GeometryDetails details[];
} geomDetails;

layout(set = 2, binding = 5) readonly buffer GeomInstBuffer
{
    GeometryRenderable geomRenderables[];
} geomRends;

layout(set = 2, binding = 6) readonly buffer Transforms
{
    mat4 matrices[];
} mats[2];

void main() {
   
    uint renderableIndex = uint(texelFetch(globalRenderableIndices, gl_DrawID).r);

    uint geomInstIndex = rends.renderables[renderableIndex].geomInstIndex;
    
    uint meshIndex = rends.renderables[renderableIndex].meshIndex;

    GeometryDetails lGeomDetails = geomDetails.details[geomRends.geomRenderables[geomInstIndex].geomDescIndex];

    MeshDetails modelData = perModelBuffer.objects[meshIndex];

    uint comp = GET_MESH_DETAILS_VERTEX_COMPONENTS(perModelBuffer.objects[meshIndex].vertexComponentsVertexStrideMeshTopologyType);

    uint stride = GET_MESH_DETAILS_VERTEX_STRIDE(perModelBuffer.objects[meshIndex].vertexComponentsVertexStrideMeshTopologyType);

    uint vertexByteOffset = perModelBuffer.objects[meshIndex].vertexByteOffset;

    uint offset = (stride * uint(gl_VertexIndex/2)) +  vertexByteOffset;
    
    vec3 normal = vec3(0.0);

    color = vec4(1.0, 1.0, 0.0, 1.0);

    mat4 meshWorld = mats[1].matrices[geomInstIndex] * mats[0].matrices[renderableIndex];

    if ((comp&COMPONENT_COMPRESSED)==COMPONENT_COMPRESSED)
    {
        if ((comp&COMPONENT_BONES2)==COMPONENT_BONES2)
        {
            offset += 4;
        }

        if ((comp & COMPONENT_TEXTURES1) == COMPONENT_TEXTURES1)
        {
            offset += 4;
        }

        if ((comp & COMPONENT_TEXTURES2) == COMPONENT_TEXTURES2)
        {
            offset += 4;
        }

        if ((comp & COMPONENT_TEXTURES3) == COMPONENT_TEXTURES3)
        {
            offset += 4;
        }

        if ((comp&COMPONENT_NORMAL)==COMPONENT_NORMAL)
        {
            normal = convertnormal(offset);

            offset += 4;
        }

        if ((comp&COMPONENT_TANGENT)==COMPONENT_TANGENT)
        {
            offset += 4;
        }

        if ((comp&COMPONENT_COLOR)==COMPONENT_COLOR)
        {
            offset += 4;
        }

        if ((comp & COMPONENT_POSITION4) == COMPONENT_POSITION4)
        {
            mat4 VP = gs.proj * gs.view;
            vec4 intPos = vec4(pack6decomp(offset, lGeomDetails.minMaxBox), 1.0f);
            gl_Position = VP * meshWorld * intPos;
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
            offset += 8;
        }

        if ((comp & COMPONENT_TEXTURES2) == COMPONENT_TEXTURES2)
        {
            offset += 8;
        }

        if ((comp & COMPONENT_TEXTURES3) == COMPONENT_TEXTURES3)
        {
            offset += 8;
        }

        if ((comp&COMPONENT_NORMAL) == COMPONENT_NORMAL)
        {
            normal = ReconstructVEC4(offset).xyz;

            offset += 12;
        }

        if ((comp&COMPONENT_TANGENT) == COMPONENT_TANGENT)
        {
            offset += 16;
        }

        if ((comp&COMPONENT_COLOR)==COMPONENT_COLOR)
        {
            offset += 16;
        }

        if ((comp & COMPONENT_POSITION4) == COMPONENT_POSITION4)
        {
            mat4 MVP = gs.proj * gs.view * meshWorld;
            vec4 intPos = ReconstructVEC4(offset);
            gl_Position = MVP * intPos;
            offset += 16;
        }
    }
}