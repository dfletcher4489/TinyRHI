#version 460
#extension GL_ARB_shader_draw_parameters : require
#extension GL_GOOGLE_include_directive: require

#include "include/UI.iglsl"

layout(location = 0) out vec2 adjustedLocalPos;
layout(location = 1) out vec2 rectSize;
layout(location = 2) flat out uint uiDetails; 
layout(location = 3) flat out uint objectID; 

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
    uint renderableIndex = uint(texelFetch(globalUIIndirectionBuffer, int(gl_DrawID)).r);

    objectID = renderableIndex;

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

    rectSize = end;

    adjustedLocalPos = (mixer - 0.5) * 2.0 * end;

    uiDetails = uiCPUConts.renderables[renderableIndex].bitfields.x;
}