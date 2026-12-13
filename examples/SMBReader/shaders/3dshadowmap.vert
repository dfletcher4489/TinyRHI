#version 460
#extension GL_EXT_shader_8bit_storage : enable
#extension GL_ARB_shader_draw_parameters : require
#extension GL_EXT_debug_printf : enable
#extension GL_EXT_spirv_intrinsics : enable
#extension GL_GOOGLE_include_directive: require

#include "include/Math.iglsl"
#include "include/Mesh.iglsl"
#include "include/Lights.iglsl"

out gl_PerVertex {
    vec4  gl_Position;
    float gl_ClipDistance[4];
};

layout(set = 0, binding = 0) readonly buffer globalMeshDetailsBuffer 
{
    MeshDetails objects[];
} mdb;

layout(set = 0, binding = 1) readonly buffer globalInputVertices
{
	uint8_t vertexByteBuffer[];
} inputVertices;

#include "include/MeshVertexFetch.iglsl"

layout(set = 0, binding = 2) uniform usamplerBuffer globalRenderableIndices;

layout(set = 0, binding = 3) readonly buffer globalMeshRenderablesBuffer
{
    MeshRenderable renderables[];
} mrb;

layout(set = 0, binding = 4) uniform usamplerBuffer globalSMRenderableStart;
layout(set = 0, binding = 5) uniform usamplerBuffer globalSMPerRendIndices;

layout(set = 0, binding = 6) readonly buffer globalShadowMapViewProjs
{
    ShadowMapViewProj viewProjs[];
} smvp;

layout(set = 0, binding = 7) readonly buffer globalShadowAtlasViewRanges
{
    ShadowMapView views[];
} sv;

layout(set = 0, binding = 8) readonly buffer globalGeometryDetailsBuffer
{
    GeometryDetails details[];
} gdb;

layout(set = 0, binding = 9) readonly buffer globalGeometryRenderablesBuffer
{
    GeometryRenderable geomRenderables[];
} grb;

layout(set = 0, binding = 10) readonly buffer globalLightStructsBuffer 
{
    LightSource objects[];
} lsb;

layout(set = 0, binding = 11) uniform usamplerBuffer globalLightTypes;

layout(set = 0, binding = 12) readonly buffer globalMeshRenderableTransforms
{
    mat4 matrices[];
} mrtb[2];

void main() 
{    
    uint renderableIndex = uint(texelFetch(globalRenderableIndices, gl_DrawID).r);

    uint shadowMapBase = uint(texelFetch(globalSMRenderableStart, int(renderableIndex)).r);

    uint lightIndexPtrVal = uint(texelFetch(globalSMPerRendIndices, int(shadowMapBase) + gl_InstanceIndex).r);

    uint lightIndex = (lightIndexPtrVal & LIGHT_SHADOW_MAP_LIGHT_INDEX_MASK);

    uint viewSpecificIndex = (lightIndexPtrVal >> LIGHT_SHADOW_MAP_CASCADE_OR_POINT_LIGHT_SLICE_OFF) & LIGHT_SHADOW_MAP_CASCADE_OR_POINT_LIGHT_MASK;

    uint shadowMapViewIndex = floatBitsToUint(lsb.objects[lightIndex].direction.w);

    ShadowMapViewProj sViewProj = smvp.viewProjs[shadowMapViewIndex + viewSpecificIndex];

    ShadowMapView viewSize = sv.views[shadowMapViewIndex + viewSpecificIndex];

    uint geomInstIndex = mrb.renderables[renderableIndex].geomInstIndex;
    
    uint meshIndex = mrb.renderables[renderableIndex].meshIndex;

    GeometryDetails lGeomDetails = gdb.details[grb.geomRenderables[geomInstIndex].geomDescIndex];

    uint comp = GET_MESH_DETAILS_VERTEX_COMPONENTS(mdb.objects[meshIndex].vertexComponentsVertexStrideMeshTopologyType);

    uint stride = GET_MESH_DETAILS_VERTEX_STRIDE(mdb.objects[meshIndex].vertexComponentsVertexStrideMeshTopologyType);

    uint offset = (stride * gl_VertexIndex) + mdb.objects[meshIndex].vertexByteOffset;

    vec2 viewBase = 2.0 * vec2(viewSize.xOff, viewSize.yOff) - 1.0;

    vec4 scale = vec4(2.0 * viewSize.xScale, 2.0 * viewSize.yScale, 1.0, 1.0);

    mat4 meshWorld = mrtb[1].matrices[geomInstIndex] * mrtb[0].matrices[renderableIndex];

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

        if (((comp & COMPONENT_POSITION4) == COMPONENT_POSITION4) || ((comp & COMPONENT_POSITION3) == COMPONENT_POSITION3))
        {
            mat4 MVP = sViewProj.shadowMapViewProj * meshWorld;
        
            vec4 intPos = vec4(DecompressPosition3FromAABB(offset, lGeomDetails.minMaxBox), 1.0f);
            
            vec4 outPos = (MVP * intPos);

            gl_ClipDistance[0] = outPos.w + outPos.x;
            gl_ClipDistance[1] = outPos.w - outPos.x;
            gl_ClipDistance[2] = outPos.w + outPos.y;
            gl_ClipDistance[3] = outPos.w - outPos.y;

            vec2 s = 0.5 * scale.xy;

            gl_Position = vec4(s * outPos.xy + (s + viewBase) * outPos.w, scale.z * outPos.z, outPos.w);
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
            mat4 MVP = sViewProj.shadowMapViewProj * meshWorld;

            vec4 intPos = ReconstructVEC4(offset);

            vec4 outPos = (MVP * intPos);

            gl_ClipDistance[0] = outPos.w + outPos.x;
            gl_ClipDistance[1] = outPos.w - outPos.x;
            gl_ClipDistance[2] = outPos.w + outPos.y;
            gl_ClipDistance[3] = outPos.w - outPos.y;

            vec2 s = 0.5 * scale.xy;

            gl_Position = vec4(s * outPos.xy + (s + viewBase) * outPos.w, scale.z * outPos.z, outPos.w);
        }
        else if ((comp & COMPONENT_POSITION3) == COMPONENT_POSITION3)
        {
            mat4 MVP = sViewProj.shadowMapViewProj * meshWorld;

            vec4 intPos = vec4(ReconstructVEC3(offset), 1.0);

            vec4 outPos = (MVP * intPos);

            gl_ClipDistance[0] = outPos.w + outPos.x;
            gl_ClipDistance[1] = outPos.w - outPos.x;
            gl_ClipDistance[2] = outPos.w + outPos.y;
            gl_ClipDistance[3] = outPos.w - outPos.y;

            vec2 s = 0.5 * scale.xy;

            gl_Position = vec4(s * outPos.xy + (s + viewBase) * outPos.w, scale.z * outPos.z, outPos.w);
        }
    }
}