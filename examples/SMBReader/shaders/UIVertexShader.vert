#version 460
#extension GL_ARB_shader_draw_parameters : require
#extension GL_GOOGLE_include_directive: require

#include "include/UI.iglsl"

layout(location = 0) out vec4 backGroundColor;
layout(location = 1) flat out uvec4 uiAncillaryData;
layout(location = 2) out vec2 adjustedLocalPos;
layout(location = 3) out vec2 rectSize;
layout(location = 4) flat out uint uiDetails; 
layout(location = 5) flat out uvec4 uiRetainedData;

layout(set = 0, binding = 0) readonly buffer globalUICPUContainers
{
    UIContainer renderables[];
} uiCPUConts;

layout(set = 0, binding = 1) uniform usamplerBuffer globalUIIndirectionBuffer;

layout(set = 0, binding = 2) readonly buffer globalUIGPUResidentContainers
{
    UIRetainedContainer renderables[];
} uiGPUConts;

void main()
{
    uint renderableIndex =  uint(texelFetch(globalUIIndirectionBuffer, int(gl_DrawID)).r);

    vec2 poses[4] = vec2[](
        vec2(0.0, 0.0),
        vec2(1.0, 0.0),
        vec2(0.0, 1.0),
        vec2(1.0, 1.0)
    );

    vec2 start = uiGPUConts.renderables[renderableIndex].anchorPoint;

    vec2 end = uiGPUConts.renderables[renderableIndex].absoluteSize;

    vec2 mixer = poses[gl_VertexIndex];

    vec2 pos =  2.0 * ((end * mixer) + start) - 1.0;

    gl_Position = vec4(pos, 0.0, 1.0);

    backGroundColor = uiCPUConts.renderables[renderableIndex].color;

    rectSize = end;

    adjustedLocalPos = (mixer - 0.5) * 2.0 * end;

    uiDetails = uiCPUConts.renderables[renderableIndex].bitfields.x;

    uiAncillaryData = uiCPUConts.renderables[renderableIndex].packedData;

    uiRetainedData = uiGPUConts.renderables[renderableIndex].retainedDrawData;
}