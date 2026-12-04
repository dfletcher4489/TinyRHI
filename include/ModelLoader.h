#pragma once
#include "Allocator/AppAllocator.h"
#include "OSFile.h"

#include <stdint.h>

#define MAX_MODEL_LOADING_TEXTURES 32

struct ModelData
{
	void* vertices;
	void* indices;
	StringView textures[MAX_MODEL_LOADING_TEXTURES];
	int modelVertexComponents;
};

int LoadGLBModel(StringView fileName, Allocator* scratchAllocator, ModelData** modelData);
