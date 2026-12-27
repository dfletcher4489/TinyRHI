#include "ModelLoader.h"

#include <array>
#include <stddef.h>
#include <stdio.h>

struct GLTFSceneArgs
{
	uint32_t maxScenes; 
	uint32_t maxNodes;
	StringView** sceneNames;
	int* sceneNodes;
	int* sceneNodeCounts;
};

struct GLTFNodesArgs
{
	uint32_t maxNodes;
	uint32_t maxMeshes;
	StringView** nodeNames;
	GLTFNodeType* nodeType;
	int* nodeAccessorIndex;
	Vector3f* nodeTranslations;
	GLTFMesh* meshes;
};

struct GLTFBufferViewsArgs
{
	uint32_t maxViews;
	uint32_t* binaryBufferLocationsPerView;
	uint32_t* byteLength;
	uint32_t* byteOffset;
	GLTFBufferViewTarget* bufferViewTargets;
};

struct LoadGLBRootArgs
{
	uint32_t nodeCount;
	uint32_t meshCount;
	uint32_t accessorCount;
	uint32_t bufferViewCount;
	uint32_t materialCount;
	uint32_t imageCount;
	uint32_t textureCount;
	uint32_t glbBufferOffset;
	GLTFMesh* meshes;
	GLTFAccessorData* accessors;
	uint32_t* binaryBufferLocationsPerView;
	uint32_t* byteLength;
	uint32_t* byteOffset;
	GLTFBufferViewTarget* bufferViewTargets;
	GLTFMaterial* materials;
	GLTFImage* images;
	GLTFTexture* textures;
	Vector3f* nodeTranslations;
};

struct ReadGLBParsedJSONArgs
{
	int* defaultScene;

	int* sceneCount;
	uint32_t sceneBounds;
	uint32_t sceneNodeBounds;
	StringView** sceneNames;
	int* sceneNodes;
	int* sceneNodeCounts;

	int* nodesCount;
	uint32_t nodeBounds;
	uint32_t nodeMeshBounds;
	StringView** nodeNames;
	GLTFNodeType* nodeType;
	int* nodeAccessorIndex;
	Vector3f* nodeTranslations;

	int* meshCount;
	GLTFMesh* meshes;
	uint32_t meshBounds;

	int* accessorCount;
	GLTFAccessorData* accessors;
	uint32_t accessorBounds;

	int* bufferViewCount;
	uint32_t bufferViewBounds;
	uint32_t* binaryBufferLocationsPerView;
	uint32_t* byteLength;
	uint32_t* byteOffset;
	GLTFBufferViewTarget* bufferViewTargets;

	int* bufferCount;
	uint32_t* bufferSizes;
	uint32_t bufferBounds;

	int* materialCount;
	GLTFMaterial* materials;
	uint32_t materialBounds;

	int* imageCount;
	GLTFImage* images;
	uint32_t imageBounds;

	int* textureCount;
	GLTFTexture* textures;
	uint32_t textureBounds;
};

static LoadGLBRootArgs CreateLoadGLBRootArgs(GLTFRootSmall* root);
static LoadGLBRootArgs CreateLoadGLBRootArgs(GLTFRootLarge* root);
static ReadGLBParsedJSONArgs CreateReadGLBParsedJSONArgs(GLTFRootLarge* root);
static ReadGLBParsedJSONArgs CreateReadGLBParsedJSONArgs(GLTFRootSmall* root);
static int LoadGLBData(FileCursor* cursor, uint32_t* glbBinaryOffset);
static int LoadGLBMeshes(FileCursor* cursor, ModelData* outData, const LoadGLBRootArgs& root, Allocator* scratch);
static int LoadGLBMeshInstances(ModelInstanceData* node, int nodeCount, const GLTFNodesArgs& args);

static int ReadGLBParsedJSON(JSONObject* head, const ReadGLBParsedJSONArgs& args);

static int ReadDefaultScene(const JSONIterator& head, int* defaultSceneOut);
static int ReadScenes(const JSONIterator& head, int* sceneCount, const GLTFSceneArgs& args);
static int ReadNodes(const JSONIterator& head, int* nodeCount, const GLTFNodesArgs& args);
static int ReadMeshes(const JSONIterator& head, int* meshesCount, GLTFMesh* meshes, int maxMeshes);
static int ReadAccessors(const JSONIterator& head, int* accessorCount, GLTFAccessorData* accessors, int maxAccessors);
static int ReadBufferViews(const JSONIterator& head, int* bufferViewCount, const GLTFBufferViewsArgs& args);
static int ReadBuffers(const JSONIterator& head, int* bufferCount, uint32_t* bufferSizes, int maxBuffers);
static int ReadMaterials(const JSONIterator& head, int* materialCount, GLTFMaterial* materials, int maxMaterials);
static int ReadTextures(const JSONIterator& head, int* textureCount, GLTFTexture* textures, int maxTextures);
static int ReadImages(const JSONIterator& head, int* imageCount, GLTFImage* images, int maxImages);

int LoadGLBModel(
	StringView fileName,
	GLTFRootLarge* root, Allocator* scratchAllocator,
	ModelData** modelData, int* meshCount,
	ModelInstanceData** instData, int* instCount)
{
	int returnCode = -1;

	uint64_t binaryCount = 0;

	GLBChunkHeader currentHeader{};

	GLBHeader header{};

	OSFileHandle handle{};

	JSONToken* head = nullptr;

	JSONObject* objectHead = nullptr;

	FileCursor cursor;

	ModelData* outPtr = nullptr;

	GLTFRootSmall* smroot = nullptr;
	
	if (!root)
	{
		smroot = (GLTFRootSmall*)scratchAllocator->CAllocate(sizeof(GLTFRootSmall));
	}

	int fileRet = OSOpenFile(fileName.stringData, fileName.charCount, READ, &handle);

	if (OS_FILE_SUCCESS != fileRet)
	{
		return -1;
	}

	cursor.file = &handle;
	cursor.fetchIter = 0;
	cursor.fetchSize = 0;

	returnCode = FileCursorRead(&cursor, sizeof(GLBHeader), (char*)&header);

	if (returnCode < 0 || header.magic != GLB_MAGIC)
	{
		goto cleanup;
	}

	binaryCount = header.length - 12;

	while (binaryCount)
	{
		returnCode = FileCursorRead(&cursor, sizeof(GLBChunkHeader), (char*)&currentHeader);

		if (returnCode < 0 || !currentHeader.chunkLength)
		{
			goto cleanup;
		}

		binaryCount -= sizeof(GLBChunkHeader);

		switch (currentHeader.chunkType)
		{
		case GLB_JSON_CHUNK:
		{
			head = JSONParseFile(&cursor, currentHeader.chunkLength, scratchAllocator, &returnCode);

			if (!returnCode)
			{
				objectHead = JSONFromTokenToObjects(head, scratchAllocator, &returnCode, 100);
			}

			if (!returnCode)
			{
				if (!root)
				{
					returnCode = ReadGLBParsedJSON(objectHead, CreateReadGLBParsedJSONArgs(smroot));
				}
				else
				{
					returnCode = ReadGLBParsedJSON(objectHead, CreateReadGLBParsedJSONArgs(root));
				}
			}

			break;
		}
		case GLB_BINARY_CHUNK:
			if (root)
			{
				returnCode = LoadGLBData(&cursor, &root->glbBufferOffset);
			}
			else
			{
				returnCode = LoadGLBData(&cursor, &smroot->glbBufferOffset);
			}
			break;
		default:
			goto cleanup;
		}

		if (returnCode)
		{
			goto cleanup;
		}

		binaryCount -= currentHeader.chunkLength;
	}

	if (root)
	{
		if (root->glbBufferOffset)
		{
			outPtr = (ModelData*)scratchAllocator->Allocate(sizeof(ModelData) * root->meshCount);

			*instData = (ModelInstanceData*)scratchAllocator->Allocate(sizeof(ModelInstanceData) * root->nodesCount);

			int meshNodeCount = LoadGLBMeshInstances(*instData, root->nodesCount,
				{
					MAX_GLTF_TOTAL_NODES_LARGE,
					MAX_GLTF_MESHES_LARGE,
					root->nodeNames,
					root->nodeType,
					root->nodeAccessorIndex,
					root->nodeTranslations,
					root->meshes
				});

			returnCode = LoadGLBMeshes(&cursor, outPtr, CreateLoadGLBRootArgs(root), scratchAllocator);

			*meshCount = root->meshCount;

			*instCount = meshNodeCount;
		}
	}
	else
	{
		if (smroot->glbBufferOffset)
		{
			outPtr = (ModelData*)scratchAllocator->Allocate(sizeof(ModelData) * smroot->meshCount);

			*instData = (ModelInstanceData*)scratchAllocator->Allocate(sizeof(ModelInstanceData) * smroot->nodesCount);

			int meshNodeCount = LoadGLBMeshInstances(*instData, root->nodesCount,
				{
					MAX_GLTF_TOTAL_NODES_SMALL,
					MAX_GLTF_MESHES_SMALL,
					smroot->nodeNames,
					smroot->nodeType,
					smroot->nodeAccessorIndex,
					smroot->nodeTranslations,
					smroot->meshes
				});

			returnCode = LoadGLBMeshes(&cursor, outPtr, CreateLoadGLBRootArgs(smroot), scratchAllocator);

			*meshCount = smroot->meshCount;

			*instCount = meshNodeCount;
		}
	}
	
	*modelData = outPtr;

cleanup:
	OSCloseFile(&handle);

	return returnCode;
}

int ReadGLBParsedJSON(JSONObject* head, const ReadGLBParsedJSONArgs& args)
{
	int retCode = 0;

	JSONIterator mainIter = JSONIterator::CreateJSONIterator(head);

	do
	{
		switch (mainIter.GetCurrentHashCode())
		{
		case jsonhash("scene"):
		{
			retCode = ReadDefaultScene(mainIter.CreateJSONIteratorChild(), args.defaultScene);
			break;
		}
		case jsonhash("scenes"):
		{
			retCode = ReadScenes(mainIter.CreateJSONIteratorChild(), args.sceneCount,
				{
					args.sceneBounds,
					args.sceneNodeBounds,
					args.sceneNames,
					args.sceneNodes,
					args.sceneNodeCounts
				}
			);
			break;
		}
		case jsonhash("nodes"):
		{
			retCode = ReadNodes(mainIter.CreateJSONIteratorChild(), args.nodesCount,
				{
					args.nodeBounds,
					args.nodeMeshBounds,
					args.nodeNames,
					args.nodeType,
					args.nodeAccessorIndex,
					args.nodeTranslations,
					args.meshes
				}
			);
			break;
		}
		case jsonhash("meshes"):
		{
			retCode = ReadMeshes(mainIter.CreateJSONIteratorChild(),
				args.meshCount, args.meshes, args.meshBounds);
			break;
		}
		case jsonhash("accessors"):
		{
			retCode = ReadAccessors(mainIter.CreateJSONIteratorChild(),
				args.accessorCount, args.accessors, args.accessorBounds);
			break;
		}
		case jsonhash("bufferViews"):
		{
			retCode = ReadBufferViews(mainIter.CreateJSONIteratorChild(), args.bufferViewCount,
				{
					args.bufferViewBounds,
					args.binaryBufferLocationsPerView,
					args.byteLength,
					args.byteOffset,
					args.bufferViewTargets
				}
			);
			break;
		}
		case jsonhash("buffers"):
		{
			retCode = ReadBuffers(mainIter.CreateJSONIteratorChild(),
				args.bufferCount, args.bufferSizes, args.bufferBounds);
			break;
		}
		case jsonhash("materials"):
		{
			retCode = ReadMaterials(mainIter.CreateJSONIteratorChild(),
				args.materialCount, args.materials, args.materialBounds);
			break;
		}
		case jsonhash("images"):
		{
			retCode = ReadImages(mainIter.CreateJSONIteratorChild(),
				args.imageCount, args.images, args.imageBounds);
			break;
		}
		case jsonhash("textures"):
		{
			retCode = ReadTextures(mainIter.CreateJSONIteratorChild(),
				args.textureCount, args.textures, args.textureBounds);
			break;
		}
		case jsonhash("samplers"):
		{
			retCode = 0;
			break;
		}
		default:
			break;
		}
	} while (mainIter.AdvanceIterator() && !retCode);

	return retCode;
}

ReadGLBParsedJSONArgs CreateReadGLBParsedJSONArgs(GLTFRootSmall* root)
{
	return
	{
		&root->defaultScene,

		&root->sceneCount,
		MAX_GLTF_SCENES_SMALL,
		MAX_GLTF_SCENE_NODES_SMALL,
		root->sceneNames,
		&root->sceneNodes[0][0],
		root->sceneNodeCounts,

		&root->nodesCount,
		MAX_GLTF_TOTAL_NODES_SMALL,
		MAX_GLTF_MESHES_SMALL,
		root->nodeNames,
		root->nodeType,
		root->nodeAccessorIndex,
		root->nodeTranslations,

		&root->meshCount,
		root->meshes,
		MAX_GLTF_MESHES_SMALL,

		&root->accessorCount,
		root->accessors,
		MAX_GLTF_ACCESSORS_SMALL,

		&root->bufferViewCount,
		MAX_GLTF_BUFFER_VIEWS_SMALL,
		root->binaryBufferLocationsPerView,
		root->byteLength,
		root->byteOffset,
		root->bufferViewTargets,

		&root->bufferCount,
		root->bufferSizes,
		MAX_GLTF_BUFFERS_SMALL,

		&root->materialCount,
		root->materials,
		MAX_GLTF_MATERIALS_SMALL,

		&root->imageCount,
		root->images,
		MAX_GLTF_IMAGES_SMALL,

		&root->textureCount,
		root->textures,
		MAX_GLTF_TEXTURES_SMALL
	};
}

ReadGLBParsedJSONArgs CreateReadGLBParsedJSONArgs(GLTFRootLarge* root)
{
	return
	{
		&root->defaultScene,

		&root->sceneCount,
		MAX_GLTF_SCENES_LARGE,
		MAX_GLTF_SCENE_NODES_LARGE,
		root->sceneNames,
		&root->sceneNodes[0][0],
		root->sceneNodeCounts,

		&root->nodesCount,
		MAX_GLTF_TOTAL_NODES_LARGE,
		MAX_GLTF_MESHES_LARGE,
		root->nodeNames,
		root->nodeType,
		root->nodeAccessorIndex,
		root->nodeTranslations,

		&root->meshCount,
		root->meshes,
		MAX_GLTF_MESHES_LARGE,

		&root->accessorCount,
		root->accessors,
		MAX_GLTF_ACCESSORS_LARGE,

		&root->bufferViewCount,
		MAX_GLTF_BUFFER_VIEWS_LARGE,
		root->binaryBufferLocationsPerView,
		root->byteLength,
		root->byteOffset,
		root->bufferViewTargets,

		&root->bufferCount,
		root->bufferSizes,
		MAX_GLTF_BUFFERS_LARGE,

		&root->materialCount,
		root->materials,
		MAX_GLTF_MATERIALS_LARGE,

		&root->imageCount,
		root->images,
		MAX_GLTF_IMAGES_LARGE,

		&root->textureCount,
		root->textures,
		MAX_GLTF_TEXTURES_LARGE
	};
}

int LoadGLBMeshInstances(ModelInstanceData* node, int nodesCount, const GLTFNodesArgs& args)
{
	int meshNodeCount = 0;

	for (int i = 0; i < nodesCount; i++)
	{
		if (args.nodeType[i] == MESH)
		{
			int meshIndex = meshNodeCount++;

			node[meshIndex].meshInstanceIndex = args.nodeAccessorIndex[i];

			node[meshIndex].translation = args.nodeTranslations[i];
		}
	}

	return meshNodeCount;
}

int LoadGLBMeshes(FileCursor* cursor, ModelData* outData, const LoadGLBRootArgs& root, Allocator* scratch)
{
	uint32_t meshCount = root.meshCount;

	uint32_t viewBuffer;
	uint32_t viewBufferLength;
	uint32_t viewBufferOffset;
	GLTFBufferViewTarget bufferViewTarget;

	uint32_t meshAttributeCount;
	uint32_t currAttribute;
	uint32_t accessorIndex;

	GLTFAccessorData* accessor;

	int needSeek = 0;

	char* byteAddressBuffer;

	for (uint32_t i = 0; i < meshCount; i++)
	{
		GLTFMesh* mesh = &root.meshes[i];

		ModelData* currOut = &outData[i];

		currOut->textureCount = 0;

		currOut->renderbaleCount = mesh->primitiveCount;

		currOut->aabb.max = Vector4f(-99999.0f, -99999.0f, -99999.0f, 1.0);
		currOut->aabb.min = Vector4f(99999.0f, 99999.0f, 99999.0f, 1.0);

		for (uint32_t prim = 0; prim < mesh->primitiveCount; prim++)
		{
			accessorIndex = mesh->indexAccesor[prim];

			currOut->indexType[prim] =
				(root.accessors[accessorIndex].format == ComponentFormatType::R32_UINT ? 4 :
					root.accessors[accessorIndex].format == ComponentFormatType::R16_UINT ? 2 : 0);

			currOut->indexCount[prim] = root.accessors[accessorIndex].count;

			currOut->hasVertexNormal[prim] = false;

			currOut->vertexCount[prim] = 0;

			currOut->modelComponentFlags[prim] = 0;

			currOut->albedoColor[prim][0] = Vector4f(1.0, 1.0, 1.0, 1.0);
			currOut->specularColor[prim][0] = Vector4f(.0, .0, .0, 1.0);
			currOut->emissiveColor[prim][0] = Vector4f(.0, .0, .0, 1.0);

			meshAttributeCount = mesh->attributeCount[prim];

			std::array<int, POSSIZE> positionalOffsets{};

			uint32_t vertexSize = 0;

			for (currAttribute = 0; currAttribute < meshAttributeCount; currAttribute++)
			{
				currOut->vertexAttributes[prim][currAttribute].vertexusage = mesh->inputUsages[prim][currAttribute];

				accessorIndex = mesh->accesors[prim][currAttribute];

				accessor = &root.accessors[accessorIndex];

				currOut->vertexAttributes[prim][currAttribute].format = accessor->format;

				if (mesh->inputUsages[prim][currAttribute] == VertexUsage::POSITION)
				{
					currOut->aabb.max.x = MAX(accessor->max.x, currOut->aabb.max.x);
					currOut->aabb.max.y = MAX(accessor->max.y, currOut->aabb.max.y);
					currOut->aabb.max.z = MAX(accessor->max.z, currOut->aabb.max.z);

					currOut->aabb.min.x = MIN(accessor->min.x, currOut->aabb.min.x);
					currOut->aabb.min.y = MIN(accessor->min.y, currOut->aabb.min.y);
					currOut->aabb.min.z = MIN(accessor->min.z, currOut->aabb.min.z);
				}

				uint32_t compSize = 0;

				switch (accessor->format)
				{
				case ComponentFormatType::R32G32B32A32_SFLOAT:
					compSize = sizeof(Vector4f);
					break;
				case ComponentFormatType::R32G32B32_SFLOAT:
					compSize = sizeof(Vector3f);
					break;
				case ComponentFormatType::R32G32_SFLOAT:
					compSize = sizeof(Vector2f);
					break;
				}

				vertexSize += compSize;

				switch (mesh->inputUsages[prim][currAttribute])
				{
				case VertexUsage::POSITION:
					positionalOffsets[PPOSITION] = compSize;
					if (compSize == 12)
					{
						currOut->modelComponentFlags[prim] |= POSITION3;
					}
					else if (compSize == 16)
					{
						currOut->modelComponentFlags[prim] |= POSITION4;
					}
					break;
				case VertexUsage::NORMAL:
					positionalOffsets[PNORMAL] = compSize;
					currOut->modelComponentFlags[prim] |= NORMAL;
					currOut->hasVertexNormal[prim] = true;
					break;
				case VertexUsage::TEX0:
					positionalOffsets[PTEX0] = compSize;
					currOut->modelComponentFlags[prim] |= TEXTURE0;
					break;
				case VertexUsage::TEX1:
					positionalOffsets[PTEX1] = compSize;
					currOut->modelComponentFlags[prim] |= TEXTURE1;
					break;
				case VertexUsage::TEX2:
					positionalOffsets[PTEX2] = compSize;
					currOut->modelComponentFlags[prim] |= TEXTURE2;
					break;
				case VertexUsage::TANGENTS:
					positionalOffsets[PTANGENT] = compSize;
					currOut->modelComponentFlags[prim] |= TANGENT;
					break;
				}

				if (currOut->vertexCount[prim])
				{
					if (currOut->vertexCount[prim] != accessor->count)
					{
						return -1;
					}
				}

				currOut->vertexCount[prim] = accessor->count;
			}

			currOut->vertexSize[prim] = vertexSize;

			currOut->vertices[prim] = scratch->Allocate(currOut->vertexSize[prim] * currOut->vertexCount[prim]);
			currOut->indices[prim] = scratch->Allocate(currOut->indexType[prim] * currOut->indexCount[prim]);

			byteAddressBuffer = (char*)currOut->vertices[prim];

			for (currAttribute = 0; currAttribute < meshAttributeCount; currAttribute++)
			{
				accessorIndex = mesh->accesors[prim][currAttribute];

				accessor = &root.accessors[accessorIndex];

				viewBuffer = root.binaryBufferLocationsPerView[accessor->bufferView];
				viewBufferLength = root.byteLength[accessor->bufferView];
				viewBufferOffset = root.byteOffset[accessor->bufferView];
				bufferViewTarget = root.bufferViewTargets[accessor->bufferView];

				uint32_t compSize = 0;

				switch (accessor->format)
				{
				case ComponentFormatType::R32G32B32A32_SFLOAT:
					compSize = sizeof(Vector4f);
					break;
				case ComponentFormatType::R32G32B32_SFLOAT:
					compSize = sizeof(Vector3f);
					break;
				case ComponentFormatType::R32G32_SFLOAT:
					compSize = sizeof(Vector2f);
					break;
				}

				uint32_t compByteOffset = 0;

				int pos = 0;

				switch (mesh->inputUsages[prim][currAttribute])
				{
				case VertexUsage::POSITION:
					for (; pos < PPOSITION; pos++)
						compByteOffset += positionalOffsets[pos];
					break;
				case VertexUsage::NORMAL:
					for (; pos < PNORMAL; pos++)
						compByteOffset += positionalOffsets[pos];
					break;
				case VertexUsage::TEX0:
					for (; pos < PTEX0; pos++)
						compByteOffset += positionalOffsets[pos];
					break;
				case VertexUsage::TEX1:
					for (; pos < PTEX1; pos++)
						compByteOffset += positionalOffsets[pos];
					break;
				case VertexUsage::TEX2:
					for (; pos < PTEX2; pos++)
						compByteOffset += positionalOffsets[pos];
					break;
				case VertexUsage::TANGENTS:
					for (; pos < PTANGENT; pos++)
						compByteOffset += positionalOffsets[pos];
					break;
				}

				currOut->vertexAttributes[prim][currAttribute].byteoffset = compByteOffset;

				needSeek = FileCursorCheckIfInRange(cursor, root.glbBufferOffset + viewBufferOffset);

				if (needSeek)
				{
					FileCursorSeek(cursor, root.glbBufferOffset + viewBufferOffset);
				}

				for (uint32_t vertComp = 0; vertComp < accessor->count; vertComp++)
				{
					char* outByte = byteAddressBuffer + (vertComp * vertexSize) + compByteOffset;

					FileCursorRead(cursor, compSize, outByte);
				}
			}

			accessor = &root.accessors[mesh->indexAccesor[prim]];

			viewBuffer = root.binaryBufferLocationsPerView[accessor->bufferView];
			viewBufferLength = root.byteLength[accessor->bufferView];
			viewBufferOffset = root.byteOffset[accessor->bufferView];
			bufferViewTarget = root.bufferViewTargets[accessor->bufferView];

			byteAddressBuffer = (char*)currOut->indices[prim];

			needSeek = FileCursorCheckIfInRange(cursor, root.glbBufferOffset + viewBufferOffset);

			if (needSeek)
			{
				FileCursorSeek(cursor, root.glbBufferOffset + viewBufferOffset);
			}

			for (uint32_t indexComp = 0; indexComp < accessor->count; indexComp++)
			{
				FileCursorRead(cursor, currOut->indexType[prim], byteAddressBuffer + (indexComp * currOut->indexType[prim]));
			}

			currOut->materialCount[prim] = MAX(mesh->materialCount[prim], 1);

			for (int mat = 0; mat < mesh->materialCount[prim]; mat++)
			{
				GLTFMaterial* material = &root.materials[mesh->materialIndices[prim][mat]];

				currOut->materialComponentFlags[mat] = 0;

				uint32_t gltfTexture = 0, currIndex = 0;

				if (material->baseColorTextureIndex >= 0)
				{
					currIndex = currOut->textureCount++;

					gltfTexture = root.textures[material->baseColorTextureIndex].sourceImageIndex;

					currOut->textures[currIndex] = *root.images[gltfTexture].texturePath;
					currOut->textureTypes[currIndex] = root.images[gltfTexture].imageType;
					currOut->materialComponentFlags[mat] |= HAS_ALBEDO_MAP;
				}

				if (material->normalTextureIndex >= 0)
				{
					currIndex = currOut->textureCount++;

					gltfTexture = root.textures[material->normalTextureIndex].sourceImageIndex;

					currOut->textures[currIndex] = *root.images[gltfTexture].texturePath;
					currOut->textureTypes[currIndex] = root.images[gltfTexture].imageType;
					currOut->materialComponentFlags[mat] |= HAS_NORMAL_MAP;
				}

				currOut->albedoColor[prim][mat] = material->albedoFactor;
				currOut->emissiveColor[prim][mat] = material->emissiveFactor;
				currOut->specularColor[prim][mat] = material->specularFactor;
			}
		}
	}

	return 0;
}

LoadGLBRootArgs CreateLoadGLBRootArgs(GLTFRootSmall* root)
{
	return
	{
		(uint32_t)root->nodesCount,
		(uint32_t)root->meshCount,
		(uint32_t)root->accessorCount,
		(uint32_t)root->bufferViewCount,
		(uint32_t)root->materialCount,
		(uint32_t)root->imageCount,
		(uint32_t)root->textureCount,
		root->glbBufferOffset,
		root->meshes,
		root->accessors,
		root->binaryBufferLocationsPerView,
		root->byteLength,
		root->byteOffset,
		root->bufferViewTargets,
		root->materials,
		root->images,
		root->textures,
		root->nodeTranslations
	};
}

LoadGLBRootArgs CreateLoadGLBRootArgs(GLTFRootLarge* root)
{
	return
	{
		(uint32_t)root->nodesCount,
		(uint32_t)root->meshCount,
		(uint32_t)root->accessorCount,
		(uint32_t)root->bufferViewCount,
		(uint32_t)root->materialCount,
		(uint32_t)root->imageCount,
		(uint32_t)root->textureCount,
		root->glbBufferOffset,
		root->meshes,
		root->accessors,
		root->binaryBufferLocationsPerView,
		root->byteLength,
		root->byteOffset,
		root->bufferViewTargets,
		root->materials,
		root->images,
		root->textures,
		root->nodeTranslations
	};
}

int LoadGLBData(FileCursor* cursor, uint32_t* glbBinaryOffset)
{
	*glbBinaryOffset = cursor->file->filePointer - (cursor->fetchSize - cursor->fetchIter);

	return 0;
}

int ReadDefaultScene(const JSONIterator& head, int* defaultSceneOut)
{
	*defaultSceneOut = head.GetIntegerType();

	return 0;
}

int ReadScenes(const JSONIterator& head, int* sceneCount, const GLTFSceneArgs& args)
{
	JSONIterator sceneIter = head.CreateJSONIteratorChild();

	*sceneCount = sceneIter.headChildCount;

	for (int scene = 0; scene < *sceneCount; scene++)
	{
		JSONIterator objIter = sceneIter.CreateJSONIteratorChild();

		for (int ele = 0; ele < objIter.headChildCount; ele++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("name"):
				args.sceneNames[scene] = objIter.GetStringViewType();
				break;
			case jsonhash("nodes"):
			{
				JSONIterator nodeIter = objIter.CreateJSONIteratorArrayChild();

				args.sceneNodeCounts[scene] = nodeIter.headChildCount;

				for (int node = 0; node < nodeIter.headChildCount; node++)
				{
					args.sceneNodes[(scene * args.maxNodes) + node] = nodeIter.GetIntegerType();

					nodeIter.AdvanceIterator();
				}
		
				break;
			}
			}

			objIter.AdvanceIterator();
		}
		sceneIter.AdvanceIterator();
	}
	return 0;
}

int ReadNodes(const JSONIterator& head, int* nodeCount, const GLTFNodesArgs& args)
{
	JSONIterator nodeIter = head.CreateJSONIteratorChild();

	*nodeCount = nodeIter.headChildCount;

	for (int node = 0; node < *nodeCount; node++)
	{
		JSONIterator objIter = nodeIter.CreateJSONIteratorChild();

		for (int ele = 0; ele < objIter.headChildCount; ele++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("mesh"):
			{
				int64_t val = objIter.GetIntegerType();

				args.nodeType[node] = MESH;
				args.nodeAccessorIndex[node] = val;
				break;
			}
			case jsonhash("name"):
				args.nodeNames[node] = objIter.GetStringViewType();;
				break;
			case jsonhash("translation"):
			{
				JSONIterator transIter = objIter.CreateJSONIteratorArrayChild();

				Vector3f* translate = &args.nodeTranslations[node];

				for (int compIter = 0; compIter < transIter.headChildCount; compIter++)
				{
					double elem = transIter.GetFloatType(GLTF_JSON_FLOAT_CHECK_LB, GLTF_JSON_FLOAT_CHECK_UB);

					if (compIter == 0)
					{
						translate->x = elem;
					}
					else if (compIter == 1)
					{
						translate->y = elem;
					}
					else if (compIter == 2)
					{
						translate->z = elem;
					}

					transIter.AdvanceIterator();
				}
			}
			}
			
			objIter.AdvanceIterator();
		}

		nodeIter.AdvanceIterator();
	}
	return 0;
}

int ReadMeshes(const JSONIterator& head, int* meshesCount, GLTFMesh* meshes, int maxMeshes)
{
	JSONIterator meshIter = head.CreateJSONIteratorChild();

	int meshCount = meshIter.headChildCount;

	*meshesCount = meshCount;

	for (int mesh = 0; mesh < meshCount; mesh++)
	{
		JSONIterator objIter = meshIter.CreateJSONIteratorChild();
		
		for (int ele = 0; ele < objIter.headChildCount; ele++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("name"):
				break;
			case jsonhash("primitives"):
			{
				JSONIterator primIter = objIter.CreateJSONIteratorArrayChild();

				meshes[mesh].primitiveCount = primIter.headChildCount;

				for (int prim = 0; prim < primIter.headChildCount; prim++)
				{
					JSONIterator objPrimCompsIter = primIter.CreateJSONIteratorChild();
					
					meshes[mesh].materialCount[prim] = 0;

					for (int comp = 0; comp < objPrimCompsIter.headChildCount; comp++)
					{
						switch (objPrimCompsIter.GetCurrentHashCode())
						{
						case jsonhash("attributes"):
						{
							JSONIterator attributeIter = objPrimCompsIter.CreateJSONIteratorObjectChild();
							
							int attributeCount = attributeIter.headChildCount;

							meshes[mesh].attributeCount[prim] = attributeCount;

							for (int attr = 0; attr < attributeCount; attr++)
							{
								int attrIndex = attributeIter.GetIntegerType();

								switch (attributeIter.GetCurrentHashCode())
								{
								case jsonhash("POSITION"):
									meshes[mesh].inputUsages[prim][attr] = VertexUsage::POSITION;
									break;
								case jsonhash("NORMAL"):
									meshes[mesh].inputUsages[prim][attr] = VertexUsage::NORMAL;
									break;
								case jsonhash("TEXCOORD_0"):
									meshes[mesh].inputUsages[prim][attr] = VertexUsage::TEX0;
									break;
								case jsonhash("TEXCOORD_1"):
									meshes[mesh].inputUsages[prim][attr] = VertexUsage::TEX1;
									break;
								case jsonhash("TEXCOORD_2"):
									meshes[mesh].inputUsages[prim][attr] = VertexUsage::TEX2;
									break;
								case jsonhash("TANGENT"):
									meshes[mesh].inputUsages[prim][attr] = VertexUsage::TANGENTS;
									break;
								case jsonhash("COLOR_0"):
									meshes[mesh].inputUsages[prim][attr] = VertexUsage::COLOR0;
									break;
								case jsonhash("WEIGHTS_0"):
									meshes[mesh].inputUsages[prim][attr] = VertexUsage::WEIGHTS;
									break;
								case jsonhash("JOINTS_0"):
									meshes[mesh].inputUsages[prim][attr] = VertexUsage::BONES;
									break;
								}

								meshes[mesh].accesors[prim][attr] = attrIndex;

								attributeIter.AdvanceIterator();
							}
							break;
						}
						case jsonhash("indices"):
						{
							meshes[mesh].indexAccesor[prim] = objPrimCompsIter.GetIntegerType();
							break;
						}
						case jsonhash("material"):
						{
							meshes[mesh].materialIndices[prim][meshes[mesh].materialCount[prim]++] = objPrimCompsIter.GetIntegerType();
							break;
						}
						}

						objPrimCompsIter.AdvanceIterator();
					}

					primIter.AdvanceIterator();
				}

				break;
			}	
			}
			objIter.AdvanceIterator();
		}
		meshIter.AdvanceIterator();
	}
	return 0;
}

int ReadAccessors(const JSONIterator& head, int* accessorCount, GLTFAccessorData* accessors, int maxAccessors)
{
	JSONIterator accessorIter = head.CreateJSONIteratorChild();

	int lAccessorCount = accessorIter.headChildCount;

	*accessorCount = lAccessorCount;

	for (int accessor = 0; accessor < lAccessorCount; accessor++)
	{
		JSONIterator objIter = accessorIter.CreateJSONIteratorChild();

		for (int objIndex = 0; objIndex < objIter.headChildCount; objIndex++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("bufferView"):
			{
				accessors[accessor].bufferView = objIter.GetIntegerType();
				break;
			}
			case jsonhash("componentType"):
			{
				accessors[accessor].componentFormatStride = objIter.GetIntegerType();
				break;
			}
			case jsonhash("count"):
			{
				accessors[accessor].count = objIter.GetIntegerType();
				break;
			}
			case jsonhash("type"):
			{
				switch (objIter.GetCurrentFirstChildHashCode())
				{
				case jsonhash("VEC4"):
				{
					if (accessors[accessor].componentFormatStride == 5126)
					{
						accessors[accessor].format = ComponentFormatType::R32G32B32A32_SFLOAT;
					}
					else if (accessors[accessor].componentFormatStride == 5123)
					{

					}
					else if (accessors[accessor].componentFormatStride == 5125)
					{

					}
					break;
				}
				case jsonhash("VEC3"):
				{
					if (accessors[accessor].componentFormatStride == 5126)
					{
						accessors[accessor].format = ComponentFormatType::R32G32B32_SFLOAT;
					}
					else if (accessors[accessor].componentFormatStride == 5123)
					{

					}
					else if (accessors[accessor].componentFormatStride == 5125)
					{

					}
					break;
				}
				case jsonhash("VEC2"):
				{
					if (accessors[accessor].componentFormatStride == 5126)
					{
						accessors[accessor].format = ComponentFormatType::R32G32_SFLOAT;
					}
					else if (accessors[accessor].componentFormatStride == 5123)
					{

					}
					else if (accessors[accessor].componentFormatStride == 5125)
					{

					}
					break;
				}
				case jsonhash("SCALAR"):
				{
					if (accessors[accessor].componentFormatStride == 5126)
					{
						accessors[accessor].format = ComponentFormatType::R32_SFLOAT;
					}
					else if (accessors[accessor].componentFormatStride == 5123)
					{
						accessors[accessor].format = ComponentFormatType::R16_UINT;
					}
					else if (accessors[accessor].componentFormatStride == 5125)
					{
						accessors[accessor].format = ComponentFormatType::R32_UINT;
					}
					break;
				}
				}
				break;
			}
			case jsonhash("max"):
			{
				JSONIterator maxIter = objIter.CreateJSONIteratorArrayChild();

				for (int compIter = 0; compIter < maxIter.headChildCount; compIter++)
				{
					double elem = maxIter.GetFloatType(GLTF_JSON_FLOAT_CHECK_LB, GLTF_JSON_FLOAT_CHECK_UB);

					if (compIter == 0)
					{
						accessors[accessor].max.x = elem;
					}
					else if (compIter == 1)
					{
						accessors[accessor].max.y = elem;
					}
					else if (compIter == 2)
					{
						accessors[accessor].max.z = elem;
					}
					else if (compIter == 3)
					{
						accessors[accessor].max.w = elem;
					}

					maxIter.AdvanceIterator();
				}

				break;
			}
			case jsonhash("min"):
			{
				JSONIterator minIter = objIter.CreateJSONIteratorArrayChild();

				for (int compIter = 0; compIter < minIter.headChildCount; compIter++)
				{
					double elem = minIter.GetFloatType(GLTF_JSON_FLOAT_CHECK_LB, GLTF_JSON_FLOAT_CHECK_UB);

					if (compIter == 0)
					{
						accessors[accessor].min.x = elem;
					}
					else if (compIter == 1)
					{
						accessors[accessor].min.y = elem;
					}
					else if (compIter == 2)
					{
						accessors[accessor].min.z = elem;
					}
					else if (compIter == 3)
					{
						accessors[accessor].min.w = elem;
					}

					minIter.AdvanceIterator();
				}
				break;
			}
			}

			objIter.AdvanceIterator();
		}
		accessorIter.AdvanceIterator();
	}
	return 0;
}

int ReadBufferViews(const JSONIterator& head, int* bufferViewCount, const GLTFBufferViewsArgs& args)
{ 
	JSONIterator viewIter = head.CreateJSONIteratorChild();	

	int lBufferViewCount = viewIter.headChildCount;

	*bufferViewCount = lBufferViewCount;

	for (int view = 0; view < lBufferViewCount; view++)
	{
		JSONIterator objIter = viewIter.CreateJSONIteratorChild();
			
		for (int objIndex = 0; objIndex < objIter.headChildCount; objIndex++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("buffer"):
			{
				args.binaryBufferLocationsPerView[view] = objIter.GetIntegerType();
				break;
			}
			case jsonhash("byteLength"):
			{
				args.byteLength[view] = objIter.GetIntegerType();
				break;
			}
			case jsonhash("byteOffset"):
			{
				args.byteOffset[view] = objIter.GetIntegerType();
				break;
			}
			case jsonhash("target"):
			{
				if (objIter.GetIntegerType() == 34962)
				{
					args.bufferViewTargets[view] = ARRAY_BUFFER;
				}
				else if (objIter.GetIntegerType() == 34963)
				{
					args.bufferViewTargets[view] = ELEMENT_ARRAY_BUFFER;
				}
				break;
			}
			}

			objIter.AdvanceIterator();
		}
		viewIter.AdvanceIterator();
	}
	return 0;
}

int ReadBuffers(const JSONIterator& head, int* bufferCount, uint32_t* bufferSizes, int maxBuffers)
{
	JSONIterator bufferIter = head.CreateJSONIteratorChild();

	*bufferCount = bufferIter.headChildCount;

	for (int buffer = 0; buffer < *bufferCount; buffer++)
	{
		JSONIterator objIter = bufferIter.CreateJSONIteratorChild();
		for (int objIndex = 0; objIndex < objIter.headChildCount; objIndex++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("byteLength"):
				bufferSizes[buffer] = objIter.GetIntegerType();
				break;
			}
			objIter.AdvanceIterator();
		}
		bufferIter.AdvanceIterator();
	}
	return 0;
}

int ReadMaterials(const JSONIterator& head, int* materialCount, GLTFMaterial* materials, int maxMaterials)
{
	JSONIterator materialIter = head.CreateJSONIteratorChild();

	*materialCount = materialIter.headChildCount;

	for (int material = 0; material < *materialCount; material++)
	{
		JSONIterator objIter = materialIter.CreateJSONIteratorChild();

		materials[material] = {};

		for (int objIndex = 0; objIndex < objIter.headChildCount; objIndex++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("emissiveFactor"):
			{
				JSONIterator color = objIter.CreateJSONIteratorArrayChild();

				for (int compIter = 0; compIter < color.headChildCount; compIter++)
				{
					double elem = color.GetFloatType(GLTF_JSON_FLOAT_CHECK_LB, GLTF_JSON_FLOAT_CHECK_UB);

					if (compIter == 0)
					{
						materials[material].emissiveFactor.x = elem;
					}
					else if (compIter == 1)
					{
						materials[material].emissiveFactor.y = elem;
					}
					else if (compIter == 2)
					{
						materials[material].emissiveFactor.z = elem;
					}
					else if (compIter == 3)
					{
						materials[material].emissiveFactor.w = elem;
					}

					color.AdvanceIterator();
				}

				break;
			}
			case jsonhash("normalTexture"):
			{
				JSONIterator textureIter = objIter.CreateJSONIteratorObjectChild();
				for (int texProp = 0; texProp < textureIter.headChildCount; texProp++)
				{
					switch (textureIter.GetCurrentHashCode())
					{
					case jsonhash("index"):
						materials[material].normalTextureIndex = textureIter.GetIntegerType();
						break;
					}

					textureIter.AdvanceIterator();
				}
				break;
			}
			case jsonhash("doubleSided"):
				materials[material].doubleSided = objIter.GetIntegerType();
				break;
			case jsonhash("name"):
				materials[material].materialName = objIter.GetStringViewType();
				break;
			case jsonhash("pbrMetallicRoughness"):
			{
				JSONIterator pbrIter = objIter.CreateJSONIteratorObjectChild();
				for (int pbrProp = 0; pbrProp < pbrIter.headChildCount; pbrProp++)
				{
					switch (pbrIter.GetCurrentHashCode())
					{
					case jsonhash("metallicFactor"):
						materials[material].metallicFactor = pbrIter.GetFloatType(GLTF_JSON_FLOAT_CHECK_LB, GLTF_JSON_FLOAT_CHECK_UB);
						break;
					case jsonhash("roughnessFactor"):
						materials[material].roughnessFactor = pbrIter.GetFloatType(GLTF_JSON_FLOAT_CHECK_LB, GLTF_JSON_FLOAT_CHECK_UB);
						break;
					case jsonhash("baseColorTexture"):
					{
						JSONIterator textureIter = pbrIter.CreateJSONIteratorObjectChild();
						for (int texProp = 0; texProp < textureIter.headChildCount; texProp++)
						{
							switch (textureIter.GetCurrentHashCode())
							{
							case jsonhash("index"):
								materials[material].baseColorTextureIndex = textureIter.GetIntegerType();
								break;
							}

							textureIter.AdvanceIterator();
						}
						break;
					}
					case jsonhash("baseColorFactor"):
					{
						JSONIterator color = pbrIter.CreateJSONIteratorArrayChild();

						for (int compIter = 0; compIter < color.headChildCount; compIter++)
						{
							double elem = color.GetFloatType(GLTF_JSON_FLOAT_CHECK_LB, GLTF_JSON_FLOAT_CHECK_UB);

							if (compIter == 0)
							{
								materials[material].albedoFactor.x = elem;
							}
							else if (compIter == 1)
							{
								materials[material].albedoFactor.y = elem;
							}
							else if (compIter == 2)
							{
								materials[material].albedoFactor.z = elem;
							}
							else if (compIter == 3)
							{
								materials[material].albedoFactor.w = elem;
							}

							color.AdvanceIterator();
						}
					}
					}
					pbrIter.AdvanceIterator();
				}

				break;
			}
			}
			objIter.AdvanceIterator();
		}
		materialIter.AdvanceIterator();
	}

	return 0;
}

int ReadTextures(const JSONIterator& head, int* textureCount, GLTFTexture* textures, int maxTextures)
{
	JSONIterator textureIter = head.CreateJSONIteratorChild();

	*textureCount = textureIter.headChildCount;

	for (int texture = 0; texture < *textureCount; texture++)
	{
		JSONIterator objIter = textureIter.CreateJSONIteratorChild();
		for (int objIndex = 0; objIndex < objIter.headChildCount; objIndex++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("sampler"):
				textures[texture].samplerIndex = objIter.GetIntegerType();
				break;
			case jsonhash("source"):
				textures[texture].sourceImageIndex = objIter.GetIntegerType();
				break;
			}

			objIter.AdvanceIterator();
		}

		textureIter.AdvanceIterator();
	}

	return 0;
}

int ReadImages(const JSONIterator& head, int* imageCount, GLTFImage* images, int maxImages)
{
	JSONIterator imageIter = head.CreateJSONIteratorChild();

	*imageCount = imageIter.headChildCount;

	for (int image = 0; image < *imageCount; image++)
	{
		bool useNameOrURI = false;
		JSONIterator objIter = imageIter.CreateJSONIteratorChild();
		for (int objIndex = 0; objIndex < objIter.headChildCount; objIndex++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("mimeType"):
				switch (objIter.GetCurrentFirstChildHashCode())
				{
				case PNG:
					useNameOrURI = false;
					break;
				}
				break;
			case jsonhash("name"):
				if (!useNameOrURI)
				{
					images[image].texturePath = objIter.GetStringViewType();

					int extPoint = images[image].texturePath->charCount - 4;

					if (strcmp(images[image].texturePath->stringData + extPoint, "dds") == 0 || strcmp(images[image].texturePath->stringData + extPoint, "DDS") == 0)
					{
						images[image].imageType = DDS;
					}
					else if (strcmp(images[image].texturePath->stringData + extPoint, "bmp") == 0 || strcmp(images[image].texturePath->stringData + extPoint, "BMP") == 0)
					{
						images[image].imageType = BMP;
					}

				}
				break;
			case jsonhash("uri"):
				if (useNameOrURI)
				{
					images[image].texturePath = objIter.GetStringViewType();

					int extPoint = images[image].texturePath->charCount - 4;

					if (strcmp(images[image].texturePath->stringData + extPoint, "dds") == 0 || strcmp(images[image].texturePath->stringData + extPoint, "DDS") == 0)
					{
						images[image].imageType = DDS;
					}
					else if (strcmp(images[image].texturePath->stringData + extPoint, "bmp") == 0 || strcmp(images[image].texturePath->stringData + extPoint, "BMP") == 0)
					{
						images[image].imageType = BMP;
					}
				}
				break;
			}

			objIter.AdvanceIterator();
		}

		imageIter.AdvanceIterator();
	}

	return 0;
}

int WriteOutModelData(OSFileHandle* handle, ModelData* data)
{
	const uint32_t totalMeshLoadSize = (offsetof(ModelData, textures) - offsetof(ModelData, vertexAttributes));

	int64_t ret = OSWriteFile(handle, totalMeshLoadSize, (char*)data);

	if (ret > 0)
	{
		for (uint32_t i = 0; i < data->textureCount && ret > 0; i++)
		{
			ret = OSWriteFile(handle, sizeof(int32_t), (char*)&data->textures[i].charCount);
			ret = OSWriteFile(handle, data->textures[i].charCount, data->textures[i].stringData);
		}

		if (ret > 0)
		{
			for (int j = 0; j < data->renderbaleCount; j++)
			{
				size_t totalVertexSize = data->vertexCount[j] * data->vertexSize[j];
				size_t totalIndexSize = data->indexType[j] * data->indexCount[j];

				ret = OSWriteFile(handle, totalVertexSize, (char*)data->vertices[j]);
				ret = OSWriteFile(handle, totalIndexSize, (char*)data->indices[j]);
			}
		}
	}

	return (ret > 0) ? 0 : -1;
}


int WriteOutModelInstanceData(OSFileHandle* handle, ModelInstanceData* data)
{
	int64_t ret = OSWriteFile(handle, sizeof(ModelInstanceData), (char*)data);

	return (ret > 0) ? 0 : -1;
}

int WriteOutModelDataHeader(OSFileHandle* handle, uint32_t meshCount, uint32_t nodeCount)
{
	ModelDataFileHeader header{};

	header.meshCount = meshCount;
	header.nodeCount = nodeCount;

	int64_t ret = OSWriteFile(handle, sizeof(ModelDataFileHeader), (char*)&header);

	return (ret > 0) ? 0 : -1;
}

int LoadModelDataFile(StringView fileName, Allocator* scratchAllocator, ModelData** modelData, int* meshCount, ModelInstanceData** instData, int* instCount)
{
	OSFileHandle handle;

	int fileRet = OSOpenFile(fileName.stringData, fileName.charCount, READ, &handle);

	if (OS_FILE_SUCCESS != fileRet)
	{
		return -1;
	}

	ModelDataFileHeader header;

	OSReadFile(&handle, sizeof(header), (char*)&header);

	int ret = -1;

	const uint32_t totalMeshLoadSize = (offsetof(ModelData, textures) - offsetof(ModelData, vertexAttributes));

	if (header.code == 0xADEEDADA)
	{
		*meshCount = header.meshCount;

		*instCount = header.nodeCount;

		ModelData* data = (ModelData*)scratchAllocator->CAllocate(sizeof(ModelData) * header.meshCount);

		ModelInstanceData* lInstData = (ModelInstanceData*)scratchAllocator->CAllocate(sizeof(ModelInstanceData) * header.nodeCount);

		for (int i = 0; i < header.nodeCount; i++)
		{
			OSReadFile(&handle,sizeof(ModelInstanceData), (char*)&lInstData[i]);
		}

		for (int i = 0; i < header.meshCount; i++)
		{
			OSReadFile(&handle, totalMeshLoadSize, (char*)&data[i]);

			for (int j = 0; j < data[i].textureCount; j++)
			{
				int charCount = 0;

				OSReadFile(&handle, sizeof(int), (char*)&charCount);

				data[i].textures[j].charCount = charCount;

				char* strData = (char*)scratchAllocator->Allocate(charCount);

				OSReadFile(&handle, charCount, strData);

				data[i].textures[j].stringData = strData;
			}

			for (int j = 0; j < data[i].renderbaleCount; j++)
			{
				size_t verticesSize = data[i].vertexSize[j] * data[i].vertexCount[j];
				size_t indicesSize = data[i].indexType[j] * data[i].indexCount[j];

				data[i].vertices[j] = scratchAllocator->Allocate(verticesSize);
				data[i].indices[j] = scratchAllocator->Allocate(indicesSize);

				OSReadFile(&handle, verticesSize, (char*)data[i].vertices[j]);
				OSReadFile(&handle, indicesSize, (char*)data[i].indices[j]);
			}
		}

		*modelData = data;

		*instData = lInstData;

		ret = 0;
	}

	OSCloseFile(&handle);

	return ret;
}