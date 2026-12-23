#pragma once

#include "Allocator/AppAllocator.h"
#include "CommonRenderTypes.h"
#include "math/MathTypes.h"
#include "imageutils/TextureIO.h"

#include <stdint.h>

#define MAX_MODEL_VERTEX_INPUT_DESCRIPTIONS 16
#define MAX_MATERIALS 8
#define MAX_MODEL_MATERIAL_TEXTURES MAX_MATERIALS * 2

enum MaterialComponentFlags
{
	HAS_ALBEDO_MAP = 1,
	HAS_NORMAL_MAP = 2,
};

struct ModelData
{
	void* vertices;
	void* indices;
	StringView textures[MAX_MODEL_MATERIAL_TEXTURES];
	VertexInputDescription vertexAttributes[MAX_MODEL_VERTEX_INPUT_DESCRIPTIONS];
	TextureIOType textureTypes[MAX_MODEL_MATERIAL_TEXTURES];
	uint32_t indexCount;
	uint32_t indexType;
	uint32_t vertexCount;
	uint32_t vertexSize;
	AxisBox aabb;
	Vector3f translation;
	uint32_t textureCount;
	uint32_t materialCount;
	uint32_t modelComponentFlags;
	uint32_t materialComponentFlags[MAX_MATERIALS];
	Vector4f albedoColor[MAX_MATERIALS];
	Vector4f emissiveColor[MAX_MATERIALS];
	Vector4f specularColor[MAX_MATERIALS];
	bool hasVertexNormal;
};

int LoadGLBModel(StringView fileName, Allocator* scratchAllocator, ModelData** modelData, int* meshCount);
