#version 460

#extension GL_GOOGLE_include_directive: require

#include "include/UI.iglsl"

layout(location = 0) in vec4 backGroundColor;
layout(location = 1) flat in uvec4 uiAncillaryData;
layout(location = 2) in vec2 adjustedLocalPos;
layout(location = 3) in vec2 rectSize;
layout(location = 4) flat in uint uiDetails; 
layout(location = 5) flat in uvec4 uiRetainedData;
layout(location = 0) out vec4 outColor;

layout(push_constant) uniform globalConstantContext 
{
    float aspect;
} gcc;

void main() 
{
    float alpha = 1.0;

    vec4 fragmentColor = backGroundColor;

    uint typeSpecData = GET_TYPE_SPECIFIC_DATA(uiDetails);

    vec2 scaledPos = adjustedLocalPos;

    vec2 scaledRectSize = rectSize;

    vec4 marginColor = makeColorFrom10_11_10_1(uiAncillaryData.x);

    scaledPos.x *= gcc.aspect;
    scaledRectSize.x *= gcc.aspect;

    float hoverFactor = float(uiRetainedData.x & HOVER_OVER);

    fragmentColor = mix(fragmentColor, makeColorFrom10_11_10_1(uiAncillaryData.y), hoverFactor);

    if ((typeSpecData & ROUNDED_CORNERS) == ROUNDED_CORNERS)
    {
        float dist = roundCorners(scaledPos, scaledRectSize, 0.2);

        float softness = 0.01;

        if ((typeSpecData & BORDERED_CONTAINER) == BORDERED_CONTAINER)
        {
            float margin = 0.025;

            float aa = fwidth(dist) * .4;

            float aliasedMarginColor = smoothstep(-margin - aa, -margin + aa, dist);
            
            fragmentColor = mix(fragmentColor, marginColor, aliasedMarginColor);
        }

        alpha = 1.0 - smoothstep(0.0, softness, dist);
    }
    else
    {
        if ((typeSpecData & BORDERED_CONTAINER) == BORDERED_CONTAINER)
        {
            float withinMargin = rectBorder(scaledPos, scaledRectSize, 0.025);

            fragmentColor = mix(marginColor, fragmentColor, withinMargin);
        }
    }

    fragmentColor.w *= alpha;
   
    outColor = fragmentColor;
}