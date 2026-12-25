#include "ModelLoader.h"

#include <array>
#include <stddef.h>
#include <stdio.h>

struct GLTFSceneArgs
{
	int maxScenes; 
	int maxNodes;
	StringView** sceneNames;
	int* sceneNodes;
	int* sceneNodeCounts;
};

struct GLTFNodesArgs
{
	int maxNodes;
	int maxMeshes;
	StringView** nodeNames;
	GLTFNodeType* nodeType;
	int* nodeAccessorIndex;
	Vector3f* nodeTranslations;
	GLTFMesh* meshes;
};

struct GLTFBufferViewsArgs
{
	int maxViews;
	uint32_t* binaryBufferLocationsPerView;
	uint32_t* byteLength;
	uint32_t* byteOffset;
	GLTFBufferViewTarget* bufferViewTargets;
};

static int LoadGLBData(FileCursor* cursor, uint32_t* glbBinaryOffset);
static int LoadGLBMeshes(FileCursor* cursor, ModelData* outData, GLTFRootSmall* root, Allocator* scratch);
static int LoadGLBMeshes(FileCursor* cursor, ModelData* outData, GLTFRootLarge* root, Allocator* scratch);

static int ReadGLBParsedJSON(JSONObject* head, GLTFRootSmall* root);
static int ReadGLBParsedJSON(JSONObject* head, GLTFRootLarge* root);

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

int LoadGLBModel(StringView fileName, Allocator* scratchAllocator, ModelData** modelData, int* meshCount)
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

	GLTFRootSmall* root = (GLTFRootSmall*)scratchAllocator->CAllocate(sizeof(GLTFRootSmall));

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
				returnCode = ReadGLBParsedJSON(objectHead, root);
			}

			break;
		}
		case GLB_BINARY_CHUNK:
			returnCode = LoadGLBData(&cursor, &root->glbBufferOffset);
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

	returnCode = 0;

	outPtr = (ModelData*)scratchAllocator->Allocate(sizeof(ModelData) * root->meshCount);

	if (root->glbBufferOffset)
	{
		returnCode = LoadGLBMeshes(&cursor, outPtr, root, scratchAllocator);
	}

	*meshCount = root->meshCount;

	*modelData = outPtr;

cleanup:
	OSCloseFile(&handle);

	return returnCode;
}

int LoadGLBModel(StringView fileName, GLTFRootLarge* root, Allocator* scratchAllocator, ModelData** modelData, int* meshCount)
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
				returnCode = ReadGLBParsedJSON(objectHead, root);
			}

			break;
		}
		case GLB_BINARY_CHUNK:
			returnCode = LoadGLBData(&cursor, &root->glbBufferOffset);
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

	returnCode = 0;

	outPtr = (ModelData*)scratchAllocator->Allocate(sizeof(ModelData) * root->meshCount);

	if (root->glbBufferOffset)
	{
		returnCode = LoadGLBMeshes(&cursor, outPtr, root, scratchAllocator);
	}

	*meshCount = root->meshCount;

	*modelData = outPtr;

cleanup:
	OSCloseFile(&handle);

	return returnCode;
}

int ReadGLBParsedJSON(JSONObject* head, GLTFRootSmall* root)
{
	int retCode = 0;

	JSONIterator mainIter = JSONIterator::CreateJSONIterator(head);

	do
	{
		switch (mainIter.GetCurrentHashCode())
		{
		case jsonhash("scene"):
		{
			retCode = ReadDefaultScene(mainIter.CreateJSONIteratorChild(), &root->defaultScene);
			break;
		}
		case jsonhash("scenes"):
		{
			
			retCode = ReadScenes(mainIter.CreateJSONIteratorChild(), &root->sceneCount, 
				{ MAX_GLTF_SCENES_SMALL, MAX_GLTF_SCENE_NODES_SMALL, 
				root->sceneNames, &root->sceneNodes[0][0],
				root->sceneNodeCounts }
			);
			break;
		}
		case jsonhash("nodes"):
		{
			retCode = ReadNodes(mainIter.CreateJSONIteratorChild(), &root->nodesCount,
				{ MAX_GLTF_TOTAL_NODES_SMALL, MAX_GLTF_MESHES_SMALL,
				root->nodeNames, root->nodeType,
				root->nodeAccessorIndex, root->nodeTranslations, root->meshes });
			break;
		}
		case jsonhash("meshes"):
		{
			retCode = ReadMeshes(mainIter.CreateJSONIteratorChild(), &root->meshCount, root->meshes, MAX_GLTF_MESHES_SMALL);
			break;
		}
		case jsonhash("accessors"):
		{
			retCode = ReadAccessors(mainIter.CreateJSONIteratorChild(), &root->accessorCount, root->accessors, MAX_GLTF_ACCESSORS_SMALL);
			break;
		}
		case jsonhash("bufferViews"):
		{
			retCode = ReadBufferViews(mainIter.CreateJSONIteratorChild(), &root->bufferViewCount, { 
				MAX_GLTF_BUFFER_VIEWS_SMALL, 
				root->binaryBufferLocationsPerView,
				root->byteLength,
				root->byteOffset,
				root->bufferViewTargets
				});
			break;
		}
		case jsonhash("buffers"):
		{
			retCode = ReadBuffers(mainIter.CreateJSONIteratorChild(), &root->bufferCount, root->bufferSizes, MAX_GLTF_BUFFERS_SMALL);
			break;
		}
		case jsonhash("materials"):
		{
			retCode = ReadMaterials(mainIter.CreateJSONIteratorChild(), &root->materialCount, root->materials, MAX_GLTF_MATERIALS_SMALL);
			break;
		}
		case jsonhash("images"):
		{
			retCode = ReadImages(mainIter.CreateJSONIteratorChild(), &root->imageCount, root->images, MAX_GLTF_IMAGES_SMALL);
			break;
		}
		case jsonhash("textures"):
		{
			retCode = ReadTextures(mainIter.CreateJSONIteratorChild(), &root->textureCount, root->textures, MAX_GLTF_TEXTURES_SMALL);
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

int ReadGLBParsedJSON(JSONObject* head, GLTFRootLarge* root)
{
	int retCode = 0;

	JSONIterator mainIter = JSONIterator::CreateJSONIterator(head);

	do
	{
		switch (mainIter.GetCurrentHashCode())
		{
		case jsonhash("scene"):
		{
			retCode = ReadDefaultScene(mainIter.CreateJSONIteratorChild(), &root->defaultScene);
			break;
		}
		case jsonhash("scenes"):
		{
			retCode = ReadScenes(mainIter.CreateJSONIteratorChild(), &root->sceneCount,
				{ MAX_GLTF_SCENES_LARGE, MAX_GLTF_SCENE_NODES_LARGE,
				root->sceneNames, &root->sceneNodes[0][0],
				root->sceneNodeCounts }
			);
			break;
		}
		case jsonhash("nodes"):
		{
			retCode = ReadNodes(mainIter.CreateJSONIteratorChild(), &root->nodesCount,
				{ MAX_GLTF_TOTAL_NODES_LARGE, MAX_GLTF_MESHES_LARGE,
				root->nodeNames, root->nodeType,
				root->nodeAccessorIndex, root->nodeTranslations, root->meshes });
			break;
		}
		case jsonhash("meshes"):
		{
			retCode = ReadMeshes(mainIter.CreateJSONIteratorChild(), &root->meshCount, root->meshes, MAX_GLTF_MESHES_LARGE);
			break;
		}
		case jsonhash("accessors"):
		{
			retCode = ReadAccessors(mainIter.CreateJSONIteratorChild(), &root->accessorCount, root->accessors, MAX_GLTF_ACCESSORS_LARGE);
			break;
		}
		case jsonhash("bufferViews"):
		{
			retCode = ReadBufferViews(mainIter.CreateJSONIteratorChild(), &root->bufferViewCount, {
				MAX_GLTF_BUFFER_VIEWS_LARGE,
				root->binaryBufferLocationsPerView,
				root->byteLength,
				root->byteOffset,
				root->bufferViewTargets
				});
			break;
		}
		case jsonhash("buffers"):
		{
			retCode = ReadBuffers(mainIter.CreateJSONIteratorChild(), &root->bufferCount, root->bufferSizes, MAX_GLTF_BUFFERS_LARGE);
			break;
		}
		case jsonhash("materials"):
		{
			retCode = ReadMaterials(mainIter.CreateJSONIteratorChild(), &root->materialCount, root->materials, MAX_GLTF_MATERIALS_LARGE);
			break;
		}
		case jsonhash("images"):
		{
			retCode = ReadImages(mainIter.CreateJSONIteratorChild(), &root->imageCount, root->images, MAX_GLTF_IMAGES_LARGE);
			break;
		}
		case jsonhash("textures"):
		{
			retCode = ReadTextures(mainIter.CreateJSONIteratorChild(), &root->textureCount, root->textures, MAX_GLTF_TEXTURES_LARGE);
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

int LoadGLBMeshes(FileCursor* cursor, ModelData* outData, GLTFRootLarge* root, Allocator* scratch)
{
	uint32_t meshCount = root->meshCount;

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
		GLTFMesh* mesh = &root->meshes[i];

		ModelData* currOut = &outData[i];

		currOut->translation = root->nodeTranslations[mesh->nodeIndex];

		currOut->vertexCount = 0;

		currOut->modelComponentFlags = 0;

		currOut->textureCount = 0;

		for (uint32_t prim = 0; prim < mesh->primitiveCount; prim++)
		{
			accessorIndex = mesh->indexAccesor[prim];

			currOut->indexType =
				(root->accessors[accessorIndex].format == ComponentFormatType::R32_UINT ? 4 :
					root->accessors[accessorIndex].format == ComponentFormatType::R16_UINT ? 2 : 0);

			currOut->indexCount = root->accessors[accessorIndex].count;

			currOut->hasVertexNormal = false;

			currOut->albedoColor[0] = Vector4f(1.0, 1.0, 1.0, 1.0);
			currOut->specularColor[0] = Vector4f(.0, .0, .0, 1.0);
			currOut->emissiveColor[0] = Vector4f(.0, .0, .0, 1.0);

			meshAttributeCount = mesh->attributeCount[prim];

			std::array<int, POSSIZE> positionalOffsets{};

			uint32_t vertexSize = 0;

			for (currAttribute = 0; currAttribute < meshAttributeCount; currAttribute++)
			{
				currOut->vertexAttributes[currAttribute].vertexusage = mesh->inputUsages[prim][currAttribute];

				accessorIndex = mesh->accesors[prim][currAttribute];

				accessor = &root->accessors[accessorIndex];

				currOut->vertexAttributes[currAttribute].format = accessor->format;

				if (mesh->inputUsages[prim][currAttribute] == VertexUsage::POSITION)
				{
					currOut->aabb.max = accessor->max;
					currOut->aabb.min = accessor->min;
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
						currOut->modelComponentFlags |= POSITION3;
					}
					else if (compSize == 16)
					{
						currOut->modelComponentFlags |= POSITION4;
					}
					break;
				case VertexUsage::NORMAL:
					positionalOffsets[PNORMAL] = compSize;
					currOut->modelComponentFlags |= NORMAL;
					currOut->hasVertexNormal = true;
					break;
				case VertexUsage::TEX0:
					positionalOffsets[PTEX0] = compSize;
					currOut->modelComponentFlags |= TEXTURE0;
					break;
				case VertexUsage::TEX1:
					positionalOffsets[PTEX1] = compSize;
					currOut->modelComponentFlags |= TEXTURE1;
					break;
				case VertexUsage::TEX2:
					positionalOffsets[PTEX2] = compSize;
					currOut->modelComponentFlags |= TEXTURE2;
					break;
				case VertexUsage::TANGENTS:
					positionalOffsets[PTANGENT] = compSize;
					currOut->modelComponentFlags |= TANGENT;
					break;
				}

				if (currOut->vertexCount)
				{
					if (currOut->vertexCount != accessor->count)
					{
						return -1;
					}
				}

				currOut->vertexCount = accessor->count;
			}

			currOut->vertexSize = vertexSize;

			currOut->vertices = scratch->Allocate(currOut->vertexSize * currOut->vertexCount);
			currOut->indices = scratch->Allocate(currOut->indexType * currOut->indexCount);

			byteAddressBuffer = (char*)currOut->vertices;

			for (currAttribute = 0; currAttribute < meshAttributeCount; currAttribute++)
			{
				accessorIndex = mesh->accesors[prim][currAttribute];

				accessor = &root->accessors[accessorIndex];

				viewBuffer = root->binaryBufferLocationsPerView[accessor->bufferView];
				viewBufferLength = root->byteLength[accessor->bufferView];
				viewBufferOffset = root->byteOffset[accessor->bufferView];
				bufferViewTarget = root->bufferViewTargets[accessor->bufferView];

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

				currOut->vertexAttributes[currAttribute].byteoffset = compByteOffset;

				needSeek = FileCursorCheckIfInRange(cursor, root->glbBufferOffset + viewBufferOffset);

				if (needSeek)
				{
					FileCursorSeek(cursor, root->glbBufferOffset + viewBufferOffset);
				}

				for (uint32_t vertComp = 0; vertComp < accessor->count; vertComp++)
				{
					char* outByte = byteAddressBuffer + (vertComp * vertexSize) + compByteOffset;

					FileCursorRead(cursor, compSize, outByte);
				}
			}

			accessor = &root->accessors[mesh->indexAccesor[prim]];

			viewBuffer = root->binaryBufferLocationsPerView[accessor->bufferView];
			viewBufferLength = root->byteLength[accessor->bufferView];
			viewBufferOffset = root->byteOffset[accessor->bufferView];
			bufferViewTarget = root->bufferViewTargets[accessor->bufferView];

			byteAddressBuffer = (char*)currOut->indices;

			needSeek = FileCursorCheckIfInRange(cursor, root->glbBufferOffset + viewBufferOffset);

			if (needSeek)
			{
				FileCursorSeek(cursor, root->glbBufferOffset + viewBufferOffset);
			}

			for (uint32_t indexComp = 0; indexComp < accessor->count; indexComp++)
			{
				FileCursorRead(cursor, currOut->indexType, byteAddressBuffer + (indexComp * currOut->indexType));
			}

			currOut->materialCount = MAX(mesh->materialCount[prim], 1);

			for (int mat = 0; mat < mesh->materialCount[prim]; mat++)
			{
				GLTFMaterial* material = &root->materials[mesh->materialIndices[prim][mat]];

				currOut->materialComponentFlags[mat] = 0;

				uint32_t gltfTexture = 0, currIndex = 0;

				if (material->baseColorTextureIndex >= 0)
				{
					currIndex = currOut->textureCount++;

					gltfTexture = root->textures[material->baseColorTextureIndex].sourceImageIndex;

					currOut->textures[currIndex] = *root->images[gltfTexture].texturePath;
					currOut->textureTypes[currIndex] = root->images[gltfTexture].imageType;
					currOut->materialComponentFlags[mat] |= HAS_ALBEDO_MAP;
				}

				if (material->normalTextureIndex >= 0)
				{
					currIndex = currOut->textureCount++;

					gltfTexture = root->textures[material->normalTextureIndex].sourceImageIndex;

					currOut->textures[currIndex] = *root->images[gltfTexture].texturePath;
					currOut->textureTypes[currIndex] = root->images[gltfTexture].imageType;
					currOut->materialComponentFlags[mat] |= HAS_NORMAL_MAP;
				}

				currOut->albedoColor[mat] = material->albedoFactor;
				currOut->emissiveColor[mat] = material->emissiveFactor;
				currOut->specularColor[mat] = material->specularFactor;
			}
		}
	}

	return 0;
}

int LoadGLBMeshes(FileCursor* cursor, ModelData* outData, GLTFRootSmall* root, Allocator* scratch)
{
	uint32_t meshCount = root->meshCount;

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
		GLTFMesh* mesh = &root->meshes[i];

		ModelData* currOut = &outData[i];

		currOut->translation = root->nodeTranslations[mesh->nodeIndex];

		currOut->vertexCount = 0;

		currOut->modelComponentFlags = 0;

		currOut->textureCount = 0;

		for (uint32_t prim = 0; prim < mesh->primitiveCount; prim++)
		{
			accessorIndex = mesh->indexAccesor[prim];

			currOut->indexType =
				(root->accessors[accessorIndex].format == ComponentFormatType::R32_UINT ? 4 :
					root->accessors[accessorIndex].format == ComponentFormatType::R16_UINT ? 2 : 0);

			currOut->indexCount = root->accessors[accessorIndex].count;

			currOut->hasVertexNormal = false;

			currOut->albedoColor[0] = Vector4f(1.0, 1.0, 1.0, 1.0);
			currOut->specularColor[0] = Vector4f(.0, .0, .0, 1.0);
			currOut->emissiveColor[0] = Vector4f(.0, .0, .0, 1.0);

			meshAttributeCount = mesh->attributeCount[prim];

			std::array<int, POSSIZE> positionalOffsets{};

			uint32_t vertexSize = 0;

			for (currAttribute = 0; currAttribute < meshAttributeCount; currAttribute++)
			{
				currOut->vertexAttributes[currAttribute].vertexusage = mesh->inputUsages[prim][currAttribute];

				accessorIndex = mesh->accesors[prim][currAttribute];

				accessor = &root->accessors[accessorIndex];

				currOut->vertexAttributes[currAttribute].format = accessor->format;

				if (mesh->inputUsages[prim][currAttribute] == VertexUsage::POSITION)
				{
					currOut->aabb.max = accessor->max;
					currOut->aabb.min = accessor->min;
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
						currOut->modelComponentFlags |= POSITION3;
					}
					else if (compSize == 16)
					{
						currOut->modelComponentFlags |= POSITION4;
					}
					break;
				case VertexUsage::NORMAL:
					positionalOffsets[PNORMAL] = compSize;
					currOut->modelComponentFlags |= NORMAL;
					currOut->hasVertexNormal = true;
					break;
				case VertexUsage::TEX0:
					positionalOffsets[PTEX0] = compSize;
					currOut->modelComponentFlags |= TEXTURE0;
					break;
				case VertexUsage::TEX1:
					positionalOffsets[PTEX1] = compSize;
					currOut->modelComponentFlags |= TEXTURE1;
					break;
				case VertexUsage::TEX2:
					positionalOffsets[PTEX2] = compSize;
					currOut->modelComponentFlags |= TEXTURE2;
					break;
				case VertexUsage::TANGENTS:
					positionalOffsets[PTANGENT] = compSize;
					currOut->modelComponentFlags |= TANGENT;
					break;
				}

				if (currOut->vertexCount)
				{
					if (currOut->vertexCount != accessor->count)
					{
						return -1;
					}
				}

				currOut->vertexCount = accessor->count;
			}

			currOut->vertexSize = vertexSize;

			currOut->vertices = scratch->Allocate(currOut->vertexSize * currOut->vertexCount);
			currOut->indices = scratch->Allocate(currOut->indexType * currOut->indexCount);

			byteAddressBuffer = (char*)currOut->vertices;

			for (currAttribute = 0; currAttribute < meshAttributeCount; currAttribute++)
			{
				accessorIndex = mesh->accesors[prim][currAttribute];

				accessor = &root->accessors[accessorIndex];

				viewBuffer = root->binaryBufferLocationsPerView[accessor->bufferView];
				viewBufferLength = root->byteLength[accessor->bufferView];
				viewBufferOffset = root->byteOffset[accessor->bufferView];
				bufferViewTarget = root->bufferViewTargets[accessor->bufferView];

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

				currOut->vertexAttributes[currAttribute].byteoffset = compByteOffset;

				needSeek = FileCursorCheckIfInRange(cursor, root->glbBufferOffset + viewBufferOffset);

				if (needSeek)
				{
					FileCursorSeek(cursor, root->glbBufferOffset + viewBufferOffset);
				}

				for (uint32_t vertComp = 0; vertComp < accessor->count; vertComp++)
				{
					char* outByte = byteAddressBuffer + (vertComp * vertexSize) + compByteOffset;

					FileCursorRead(cursor, compSize, outByte);
				}
			}

			accessor = &root->accessors[mesh->indexAccesor[prim]];

			viewBuffer = root->binaryBufferLocationsPerView[accessor->bufferView];
			viewBufferLength = root->byteLength[accessor->bufferView];
			viewBufferOffset = root->byteOffset[accessor->bufferView];
			bufferViewTarget = root->bufferViewTargets[accessor->bufferView];

			byteAddressBuffer = (char*)currOut->indices;

			needSeek = FileCursorCheckIfInRange(cursor, root->glbBufferOffset + viewBufferOffset);

			if (needSeek)
			{
				FileCursorSeek(cursor, root->glbBufferOffset + viewBufferOffset);
			}

			for (uint32_t indexComp = 0; indexComp < accessor->count; indexComp++)
			{
				FileCursorRead(cursor, currOut->indexType, byteAddressBuffer + (indexComp * currOut->indexType));
			}

			currOut->materialCount = MAX(mesh->materialCount[prim], 1);

			for (int mat = 0; mat < mesh->materialCount[prim]; mat++)
			{
				GLTFMaterial* material = &root->materials[mesh->materialIndices[prim][mat]];

				currOut->materialComponentFlags[mat] = 0;

				uint32_t gltfTexture = 0, currIndex = 0;

				if (material->baseColorTextureIndex >= 0)
				{
					currIndex = currOut->textureCount++;

					gltfTexture = root->textures[material->baseColorTextureIndex].sourceImageIndex;

					currOut->textures[currIndex] = *root->images[gltfTexture].texturePath;
					currOut->textureTypes[currIndex] = root->images[gltfTexture].imageType;
					currOut->materialComponentFlags[mat] |= HAS_ALBEDO_MAP;
				}

				if (material->normalTextureIndex >= 0)
				{
					currIndex = currOut->textureCount++;

					gltfTexture = root->textures[material->normalTextureIndex].sourceImageIndex;

					currOut->textures[currIndex] = *root->images[gltfTexture].texturePath;
					currOut->textureTypes[currIndex] = root->images[gltfTexture].imageType;
					currOut->materialComponentFlags[mat] |= HAS_NORMAL_MAP;
				}

				currOut->albedoColor[mat] = material->albedoFactor;
				currOut->emissiveColor[mat] = material->emissiveFactor;
				currOut->specularColor[mat] = material->specularFactor;
			}
		}
	}

	return 0;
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
				uint64_t val = objIter.GetIntegerType();

				args.nodeType[node] = MESH;
				args.nodeAccessorIndex[node] = val;
				args.meshes[val].nodeIndex = node;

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
					accessors[accessor].format = ComponentFormatType::R32G32B32A32_SFLOAT;
					break;
				}
				case jsonhash("VEC3"):
				{
					accessors[accessor].format = ComponentFormatType::R32G32B32_SFLOAT;
					break;
				}
				case jsonhash("VEC2"):
				{
					accessors[accessor].format = ComponentFormatType::R32G32_SFLOAT;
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
						JSONIterator color = objIter.CreateJSONIteratorArrayChild();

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
	uint32_t totalSize = (offsetof(ModelData, hasVertexNormal) - offsetof(ModelData, vertexAttributes)) + sizeof(data->hasVertexNormal);

	OSWriteFile(handle, totalSize, (char*)data);

	for (uint32_t i = 0; i < data->textureCount; i++)
	{
		OSWriteFile(handle, sizeof(int), (char*)&data->textures[i].charCount);
		OSWriteFile(handle, data->textures[i].charCount, data->textures[i].stringData);
	}

	uint32_t totalVertexSize = data->vertexCount * data->vertexSize;
	uint32_t totalIndexSize = data->indexType * data->indexCount;

	OSWriteFile(handle, totalVertexSize, (char*)data->vertices);
	OSWriteFile(handle, totalIndexSize, (char*)data->indices);

	return 0;
}

int WriteOutModelDataHeader(OSFileHandle* handle, uint32_t count)
{
	ModelDataFileHeader header{};

	header.meshCount = count;

	OSWriteFile(handle, sizeof(ModelDataFileHeader), (char*)&header);

	return 0;
}

int LoadModelDataFile(StringView fileName, Allocator* scratchAllocator, ModelData** modelData, int* meshCount)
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

	const uint32_t totalMeshLoadSize = (offsetof(ModelData, hasVertexNormal) - offsetof(ModelData, vertexAttributes)) + sizeof(modelData[0]->hasVertexNormal);

	if (header.code = 0xADEEDADA)
	{
		*meshCount = header.meshCount;

		ModelData* data = (ModelData*)scratchAllocator->CAllocate(sizeof(ModelData) * header.meshCount);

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

			size_t verticesSize = data[i].vertexSize * data[i].vertexCount;
			size_t indicesSize = data[i].indexType * data[i].indexCount;

			data[i].vertices = scratchAllocator->Allocate(verticesSize);
			data[i].indices = scratchAllocator->Allocate(indicesSize);

			OSReadFile(&handle, verticesSize, (char*)data[i].vertices);
			OSReadFile(&handle, indicesSize, (char*)data[i].indices);
		}

		*modelData = data;

		ret = 0;
	}

	OSCloseFile(&handle);

	return ret;
}