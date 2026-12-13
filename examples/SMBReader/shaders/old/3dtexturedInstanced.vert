#version 450


layout(location = 0) in vec4 inPos;
layout(location = 1) in vec4 inTex;

layout(location = 0) out vec2 texCoords;
layout(location = 1) flat out int instanceID;

layout(set = 0, binding = 0) uniform globalCameraBuffer 
{
    mat4 view;
    mat4 proj;
} gcc;

layout(set = 2, binding = 0) readonly buffer UniformBuffers 
{
	mat4 InstancedData[];
};

void main() {
    mat4 MVP = gcc.proj * gcc.view * InstancedData[gl_InstanceIndex];
    gl_Position = MVP * inPos;
    texCoords = vec2(inTex.xy);
    instanceID = gl_InstanceIndex % 8;
}