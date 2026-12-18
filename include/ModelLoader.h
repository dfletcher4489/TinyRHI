#pragma once


#include "Allocator/AppAllocator.h"
#include "CommonRenderTypes.h"
#include "math/MathTypes.h"

#include <stdint.h>

#define MAX_MODEL_LOADING_TEXTURES 32
#define MAX_MODEL_VERTEX_INPUT_DESCRIPTIONS 16

struct ModelData
{
	void* vertices;
	void* indices;
	StringView textures[MAX_MODEL_LOADING_TEXTURES];
	VertexInputDescription vertexAttributes[MAX_MODEL_VERTEX_INPUT_DESCRIPTIONS];
	uint32_t indexCount;
	uint32_t indexType;
	uint32_t vertexCount;
	uint32_t vertexSize;
	int modelComponentFlags;
	AxisBox aabb;
	Vector3f translation;
};

int LoadGLBModel(StringView fileName, Allocator* scratchAllocator, ModelData** modelData, int* meshCount);
