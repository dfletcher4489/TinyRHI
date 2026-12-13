#version 460

#extension GL_GOOGLE_include_directive: require

#include "include/UI.iglsl"

layout(location = 0) in vec2 adjustedLocalPos;
layout(location = 1) in vec2 rectSize;
layout(location = 2) flat in uint uiDetails; 
layout(location = 3) flat in uint objectID; 
layout(location = 0) out uint outColor;

layout(push_constant) uniform globalConstantContext 
{
    float aspect;
} gcc;

void main() 
{
    float alpha = 1.0;

    uint typeSpecData = GET_TYPE_SPECIFIC_DATA(uiDetails);

    vec2 scaledPos = adjustedLocalPos;

    vec2 scaledRectSize = rectSize;

    scaledPos.x *= gcc.aspect;
    scaledRectSize.x *= gcc.aspect;

    if ((typeSpecData & ROUNDED_CORNERS) == ROUNDED_CORNERS)
    {
        float dist = roundCorners(scaledPos, scaledRectSize, 0.2);

        float softness = 0.01;

        alpha = 1.0 - smoothstep(0.0, softness, dist);
    }

    if (alpha < 1.0)
        discard;
        
    outColor = objectID;
}