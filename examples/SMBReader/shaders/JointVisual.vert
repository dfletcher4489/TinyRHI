#version 460

#extension GL_GOOGLE_include_directive: require

#include "include/Math.iglsl"

layout(location = 0) in vec4 position;
layout(location = 1) in vec4 inColor;
layout(location = 0) out vec4 color;

layout(push_constant) uniform globalConstantContext
{
    uint startingLocation;
} gcc;

layout(set = 0, binding = 0) uniform globalCameraBuffer 
{
    mat4 view;
    mat4 proj;
    mat4 world;
    Frustum f;
} cData;

layout(set = 1, binding = 0) readonly buffer globalJointMeshTransforms
{
    mat4 worldMats[];
} jmt;

layout(set = 1, binding = 1) uniform usamplerBuffer globalJointParentIndices;

void main()
{
	vec4 pos = (jmt.worldMats[gl_InstanceIndex + gcc.startingLocation] * vec4(position.xyz, 1.0));
    
	gl_Position = cData.proj * cData.view * pos;

    color = inColor;
}