#pragma once

#include "Allocator/AppAllocator.h"
#include "CommonRenderTypes.h"
#include "imageutils/TextureIO.h"
#include "json/JSON.h"
#include "math/MathTypes.h"

#include <stdint.h>

#define MAX_MODEL_VERTEX_INPUT_DESCRIPTIONS 16
#define MAX_MATERIALS 8
#define MAX_MODEL_MATERIAL_TEXTURES MAX_MATERIALS * 2
#define MAX_SUB_RENDERABLE_TYPES 8 

enum MaterialComponentFlags
{
	HAS_ALBEDO_MAP = 1,
	HAS_NORMAL_MAP = 2,
};

struct ModelData
{
	VertexInputDescription vertexAttributes[MAX_SUB_RENDERABLE_TYPES][MAX_MODEL_VERTEX_INPUT_DESCRIPTIONS];
	TextureIOType textureTypes[MAX_MODEL_MATERIAL_TEXTURES];
	uint32_t indexCount[MAX_SUB_RENDERABLE_TYPES];
	uint32_t indexType[MAX_SUB_RENDERABLE_TYPES];
	uint32_t vertexCount[MAX_SUB_RENDERABLE_TYPES];
	uint32_t vertexSize[MAX_SUB_RENDERABLE_TYPES];
	AxisBox aabb;
	uint32_t textureCount;
	uint32_t renderbaleCount;
	uint32_t materialCount[MAX_SUB_RENDERABLE_TYPES];
	uint32_t modelComponentFlags[MAX_SUB_RENDERABLE_TYPES];
	uint32_t materialComponentFlags[MAX_MATERIALS];
	Vector4f albedoColor[MAX_SUB_RENDERABLE_TYPES][MAX_MATERIALS];
	Vector4f emissiveColor[MAX_SUB_RENDERABLE_TYPES][MAX_MATERIALS];
	Vector4f specularColor[MAX_SUB_RENDERABLE_TYPES][MAX_MATERIALS];
	uint32_t hasVertexNormal[MAX_SUB_RENDERABLE_TYPES];
	StringView textures[MAX_MODEL_MATERIAL_TEXTURES];
	void* vertices[MAX_SUB_RENDERABLE_TYPES];
	void* indices[MAX_SUB_RENDERABLE_TYPES];
};

struct ModelInstanceData
{
	uint32_t meshInstanceIndex;
	Vector3f translation;
};

struct ModelDataFileHeader
{
	uint32_t code = 0xADEEDADA;
	uint32_t meshCount;
	uint32_t nodeCount;
};

#define GLB_MAGIC 1179937895 // "glTF"
#define GLB_JSON_CHUNK 1313821514 // "JSON"
#define GLB_BINARY_CHUNK 5130562 // "BIN\0"

#define MAX_GLTF_SCENES_SMALL 4
#define MAX_GLTF_SCENE_NODES_SMALL 4
#define MAX_GLTF_TOTAL_NODES_SMALL 24
#define MAX_GLTF_MESHES_SMALL 4
#define MAX_GLTF_ACCESSORS_SMALL 128
#define MAX_GLTF_BUFFER_VIEWS_SMALL 128
#define MAX_GLTF_BUFFERS_SMALL 4
#define MAX_GLTF_MATERIALS_SMALL 24
#define MAX_GLTF_TEXTURES_SMALL 48
#define MAX_GLTF_IMAGES_SMALL 48

#define MAX_GLTF_SCENES_LARGE 16
#define MAX_GLTF_SCENE_NODES_LARGE 256
#define MAX_GLTF_TOTAL_NODES_LARGE 4096
#define MAX_GLTF_MESHES_LARGE 256
#define MAX_GLTF_ACCESSORS_LARGE 1024
#define MAX_GLTF_BUFFER_VIEWS_LARGE 1024
#define MAX_GLTF_BUFFERS_LARGE 64
#define MAX_GLTF_MATERIALS_LARGE 256
#define MAX_GLTF_TEXTURES_LARGE 256
#define MAX_GLTF_IMAGES_LARGE 256

#define MAX_GLTF_PER_PRIMITIVE_VERTEX_ATTRIBUTES 8
#define MAX_GLTF_PER_MESH_MATERIALS 8
#define MAX_GLTF_PER_MESH_PRIMITIVES MAX_SUB_RENDERABLE_TYPES

#define GLTF_JSON_FLOAT_CHECK_LB 1.0e-9
#define GLTF_JSON_FLOAT_CHECK_UB 1.0e9

enum GLTFNodeType
{
	MESH = 1,
};

enum GLTFBufferViewTarget
{
	ARRAY_BUFFER = 1,
	ELEMENT_ARRAY_BUFFER = 2,
};

struct GLBHeader
{
	uint32_t magic;
	uint32_t version;
	uint32_t length;
};

struct GLBChunkHeader
{
	uint32_t chunkLength;
	uint32_t chunkType;
};

struct GLTFBufferView
{
	uint32_t byteLength;
	uint32_t byteOffsetInGLBFile;
};

struct GLTFAccessorData
{
	uint32_t componentFormatStride;
	ComponentFormatType format;
	uint32_t count;
	Vector4f max;
	Vector4f min;
	uint32_t bufferView;
};

struct GLTFMesh
{
	VertexUsage inputUsages[MAX_GLTF_PER_MESH_PRIMITIVES][MAX_GLTF_PER_PRIMITIVE_VERTEX_ATTRIBUTES];
	int accesors[MAX_GLTF_PER_MESH_PRIMITIVES][MAX_GLTF_PER_PRIMITIVE_VERTEX_ATTRIBUTES];
	int attributeCount[MAX_GLTF_PER_MESH_PRIMITIVES];
	int indexAccesor[MAX_GLTF_PER_MESH_PRIMITIVES];
	int materialCount[MAX_GLTF_PER_MESH_PRIMITIVES];
	int materialIndices[MAX_GLTF_PER_MESH_PRIMITIVES][MAX_GLTF_PER_MESH_MATERIALS];
	int primitiveCount;
};

struct GLTFMaterial
{
	StringView* materialName;
	int baseColorTextureIndex = -1;
	int normalTextureIndex = -1;
	int emissiveTextureIndex = -1;
	int metallicRoughnessTextureIndex = -1;
	float metallicFactor;
	float roughnessFactor;
	Vector4f albedoFactor = Vector4f(1.0, 1.0, 1.0, 1.0);
	Vector4f emissiveFactor = Vector4f(0.0, 0.0, 0.0, 1.0);
	Vector4f specularFactor = Vector4f(0.0, 0.0, 0.0, 1.0);;
	bool doubleSided;
};

struct GLTFTexture
{
	int samplerIndex;
	int sourceImageIndex;
};

enum GLTFImageType
{
	PNG = jsonhash("image/png"),
};

struct GLTFImage
{
	StringView* texturePath;
	TextureIOType imageType;
};

struct GLTFRootSmall
{
	int sceneCount;
	int nodesCount;
	int meshCount;
	int materialCount;
	int textureCount;
	int imageCount;
	int accessorCount;
	int bufferViewCount;
	int bufferCount;
	int defaultScene;
	uint32_t currentBufferBeingLoaded;
	StringView* sceneNames[MAX_GLTF_SCENES_SMALL];
	int sceneNodes[MAX_GLTF_SCENES_SMALL][MAX_GLTF_SCENE_NODES_SMALL];
	int sceneNodeCounts[MAX_GLTF_SCENES_SMALL];
	StringView* nodeNames[MAX_GLTF_TOTAL_NODES_SMALL];
	GLTFNodeType nodeType[MAX_GLTF_TOTAL_NODES_SMALL];
	int nodeAccessorIndex[MAX_GLTF_TOTAL_NODES_SMALL];
	Vector3f nodeTranslations[MAX_GLTF_TOTAL_NODES_SMALL];
	GLTFMesh meshes[MAX_GLTF_MESHES_SMALL];
	uint32_t binaryBufferLocationsPerView[MAX_GLTF_BUFFER_VIEWS_SMALL];
	uint32_t byteLength[MAX_GLTF_BUFFER_VIEWS_SMALL];
	uint32_t byteOffset[MAX_GLTF_BUFFER_VIEWS_SMALL];
	GLTFBufferViewTarget bufferViewTargets[MAX_GLTF_BUFFER_VIEWS_SMALL];
	GLTFAccessorData accessors[MAX_GLTF_ACCESSORS_SMALL];
	uint32_t bufferSizes[MAX_GLTF_BUFFERS_SMALL];
	uint32_t glbBufferOffset;
	GLTFMaterial materials[MAX_GLTF_MATERIALS_SMALL];
	GLTFTexture textures[MAX_GLTF_TEXTURES_SMALL];
	GLTFImage images[MAX_GLTF_IMAGES_SMALL];
};

struct GLTFRootLarge
{
	int sceneCount;
	int nodesCount;
	int meshCount;
	int materialCount;
	int textureCount;
	int imageCount;
	int accessorCount;
	int bufferViewCount;
	int bufferCount;
	int defaultScene;
	uint32_t currentBufferBeingLoaded;
	StringView* sceneNames[MAX_GLTF_SCENES_LARGE];
	int sceneNodes[MAX_GLTF_SCENES_LARGE][MAX_GLTF_SCENE_NODES_LARGE];
	int sceneNodeCounts[MAX_GLTF_SCENES_LARGE];
	StringView* nodeNames[MAX_GLTF_TOTAL_NODES_LARGE];
	GLTFNodeType nodeType[MAX_GLTF_TOTAL_NODES_LARGE];
	int nodeAccessorIndex[MAX_GLTF_TOTAL_NODES_LARGE];
	Vector3f nodeTranslations[MAX_GLTF_TOTAL_NODES_LARGE];
	GLTFMesh meshes[MAX_GLTF_MESHES_LARGE];
	uint32_t binaryBufferLocationsPerView[MAX_GLTF_BUFFER_VIEWS_LARGE];
	uint32_t byteLength[MAX_GLTF_BUFFER_VIEWS_LARGE];
	uint32_t byteOffset[MAX_GLTF_BUFFER_VIEWS_LARGE];
	GLTFBufferViewTarget bufferViewTargets[MAX_GLTF_BUFFER_VIEWS_LARGE];
	GLTFAccessorData accessors[MAX_GLTF_ACCESSORS_LARGE];
	uint32_t bufferSizes[MAX_GLTF_BUFFERS_LARGE];
	uint32_t glbBufferOffset;
	GLTFMaterial materials[MAX_GLTF_MATERIALS_LARGE];
	GLTFTexture textures[MAX_GLTF_TEXTURES_LARGE];
	GLTFImage images[MAX_GLTF_IMAGES_LARGE];
};


int LoadModelDataFile(StringView fileName, Allocator* scratchAllocator, ModelData** modelData, int* meshCount, ModelInstanceData** instData, int* instCount);
int LoadGLBModel(
	StringView fileName, 
	GLTFRootLarge* root, Allocator* scratchAllocator, 
	ModelData** modelData, int* meshCount, 
	ModelInstanceData** instData, int* instCount);
int WriteOutModelData(OSFileHandle* handle, ModelData* data);
int WriteOutModelInstanceData(OSFileHandle* handle, ModelInstanceData* data);
int WriteOutModelDataHeader(OSFileHandle* handle, uint32_t meshCount, uint32_t nodeCount);


