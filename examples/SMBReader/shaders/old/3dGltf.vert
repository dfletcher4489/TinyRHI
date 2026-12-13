#version 460

#extension GL_GOOGLE_include_directive: require

#include "include/Math.iglsl"

layout(location = 0) in vec2 texCoords;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec3 position;

layout(push_constant) uniform MeshContext 
{
    mat4 world;
} mesh;

layout(set = 0, binding = 0) uniform globalCameraBuffer 
{
    mat4 view;
    mat4 proj;
    mat4 world;
	Frustum f;
} gcc;

void main()
{
	vec4 pos = (gcc.proj * gcc.view * mesh.world * vec4(position, 1.0));

	gl_Position = pos;
}