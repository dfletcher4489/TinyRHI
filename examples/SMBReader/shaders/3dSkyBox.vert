#version 460

#extension GL_GOOGLE_include_directive: require

#include "include/Math.iglsl"

layout(location = 0) in vec4 position;
layout(location = 0) out vec4 outPos;

layout(push_constant) uniform globalConstantContext 
{
    mat4 world;
} gcc;

layout(set = 0, binding = 0) uniform globalCameraData
{
    mat4 view;
    mat4 proj;
    mat4 world;
	Frustum f;
} cData;

void main()
{
	outPos = position;

	mat4 viewWithoutTranslate = mat4(mat3(cData.view));

	vec4 pos = (cData.proj * viewWithoutTranslate * position);

	gl_Position = pos.xyww;
}