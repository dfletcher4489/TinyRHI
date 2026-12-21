#include "ModelLoader.h"

#include "json/JSON.h"

#include <array>

#include <stdio.h>

#define GLB_MAGIC 1179937895 // "glTF"
#define GLB_JSON_CHUNK 1313821514 // "JSON"
#define GLB_BINARY_CHUNK 5130562 // "BIN\0"

#define MAX_GLTF_SCENES 4
#define MAX_GLTF_SCENE_NODES 4
#define MAX_GLTF_MESHES 4
#define MAX_GLTF_ACCESSORS 16
#define MAX_GLTF_BUFFER_VIEWS 16
#define MAX_GLTF_BUFFERS 16
#define MAX_GLTF_VERTEX_ATTRIBUTES 8
#define MAX_GLTF_MATERIALS 24
#define MAX_GLTF_PER_MESH_MATERIALS 8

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
	VertexUsage inputUsages[MAX_GLTF_VERTEX_ATTRIBUTES];
	int accesors[MAX_GLTF_VERTEX_ATTRIBUTES];
	int attributeCount; 
	int indexAccesor;
	int materialCount;
	int materialIndices[MAX_GLTF_PER_MESH_MATERIALS];
	int nodeIndex;
};

struct GLTFMaterial
{
	StringView* materialName;
	int baseColorTextureIndex = -1;
	float metallicFactor;
	float roughnessFactor;
	Vector4f colorFactor;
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

enum GLTFInternalImageType
{
	DDS = 1,
	BMP = 2,
};

struct GLTFImage
{
	StringView* texturePath;
	GLTFInternalImageType imageType;
};

struct GLTFRoot
{
	int sceneCount; 
	int nodesCount;
	int meshCount;
	int materialCount;
	int textureCount;
	int imageCount;
	int defaultScene;
	uint32_t currentBufferBeingLoaded;
	StringView* sceneNames[MAX_GLTF_SCENES];
	int sceneNodes[MAX_GLTF_SCENES][MAX_GLTF_SCENE_NODES];
	int sceneNodeCounts[MAX_GLTF_SCENES];
	StringView* nodeNames[MAX_GLTF_SCENE_NODES];
	GLTFNodeType nodeType[MAX_GLTF_SCENE_NODES];
	int nodeAccessorIndex[MAX_GLTF_SCENE_NODES];
	Vector3f nodeTranslations[MAX_GLTF_SCENE_NODES];
	GLTFMesh meshes[MAX_GLTF_MESHES];
	uint32_t binaryBufferLocationsPerView[MAX_GLTF_BUFFER_VIEWS];
	uint32_t byteLength[MAX_GLTF_BUFFER_VIEWS];
	uint32_t byteOffset[MAX_GLTF_BUFFER_VIEWS];
	GLTFBufferViewTarget bufferViewTargets[MAX_GLTF_BUFFER_VIEWS];
	GLTFAccessorData accessors[MAX_GLTF_ACCESSORS];
	uint32_t bufferSizes[MAX_GLTF_BUFFERS];
	uint32_t glbBufferOffset;
	GLTFMaterial materials[MAX_GLTF_MATERIALS];
	GLTFTexture textures[MAX_GLTF_MATERIALS];
	GLTFImage images[MAX_GLTF_MATERIALS];
};

static int LoadGLBData(FileCursor* cursor, GLTFRoot* root);
static int LoadGLBMeshes(FileCursor* cursor, ModelData* outData, GLTFRoot* root, Allocator* scratch);

static int ReadGLBParsedJSON(JSONObject* head, GLTFRoot* root);

static int ReadDefaultScene(const JSONIterator& head, GLTFRoot* root);
static int ReadScenes(const JSONIterator& head, GLTFRoot* root);
static int ReadNodes(const JSONIterator& head, GLTFRoot* root);
static int ReadMeshes(const JSONIterator& head, GLTFRoot* root);
static int ReadAccessors(const JSONIterator& head, GLTFRoot* root);
static int ReadBufferViews(const JSONIterator& head, GLTFRoot* root);
static int ReadBuffers(const JSONIterator& head, GLTFRoot* root);
static int ReadMaterials(const JSONIterator& head, GLTFRoot* root);
static int ReadTextures(const JSONIterator& head, GLTFRoot* root);
static int ReadImages(const JSONIterator& head, GLTFRoot* root);

int LoadGLBModel(StringView fileName, Allocator* scratchAllocator, ModelData** modelData, int* meshCount)
{
	int returnCode = -1;

	uint64_t binaryCount = 0;

	GLBChunkHeader currentHeader{};

	GLBHeader header{};

	GLTFRoot root{};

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
				returnCode = ReadGLBParsedJSON(objectHead, &root);
			}

			break;
		}
		case GLB_BINARY_CHUNK:
			returnCode = LoadGLBData(&cursor, &root);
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

	outPtr = (ModelData*)scratchAllocator->Allocate(sizeof(ModelData) * root.meshCount);

	if (root.glbBufferOffset)
	{
		returnCode = LoadGLBMeshes(&cursor, outPtr, &root, scratchAllocator);
	}

	*meshCount = root.meshCount;

	*modelData = outPtr;

cleanup:
	OSCloseFile(&handle);

	return returnCode;
}

int ReadGLBParsedJSON(JSONObject* head, GLTFRoot* root)
{
	int retCode = 0;

	JSONIterator mainIter = JSONIterator::CreateJSONIterator(head);

	do
	{
		switch (mainIter.GetCurrentHashCode())
		{
		case jsonhash("scene"):
		{
			retCode = ReadDefaultScene(mainIter.CreateJSONIteratorChild(), root);
			break;
		}
		case jsonhash("scenes"):
		{
			retCode = ReadScenes(mainIter.CreateJSONIteratorChild(), root);
			break;
		}
		case jsonhash("nodes"):
		{
			retCode = ReadNodes(mainIter.CreateJSONIteratorChild(), root);
			break;
		}
		case jsonhash("meshes"):
		{
			retCode = ReadMeshes(mainIter.CreateJSONIteratorChild(), root);
			break;
		}
		case jsonhash("accessors"):
		{
			retCode = ReadAccessors(mainIter.CreateJSONIteratorChild(), root);
			break;
		}
		case jsonhash("bufferViews"):
		{
			retCode = ReadBufferViews(mainIter.CreateJSONIteratorChild(), root);
			break;
		}
		case jsonhash("buffers"):
		{
			retCode = ReadBuffers(mainIter.CreateJSONIteratorChild(), root);
			break;
		}
		case jsonhash("materials"):
		{
			retCode = ReadMaterials(mainIter.CreateJSONIteratorChild(), root);
			break;
		}
		case jsonhash("images"):
		{
			retCode = ReadImages(mainIter.CreateJSONIteratorChild(), root);
			break;
		}
		case jsonhash("textures"):
		{
			retCode = ReadTextures(mainIter.CreateJSONIteratorChild(), root);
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

int LoadGLBMeshes(FileCursor* cursor, ModelData* outData, GLTFRoot* root, Allocator* scratch)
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

		accessorIndex = mesh->indexAccesor;

		currOut->indexType = (root->accessors[accessorIndex].format == ComponentFormatType::R32_UINT ? 4 :
			root->accessors[accessorIndex].format == ComponentFormatType::R16_UINT ? 2 : 0);
		currOut->indexCount = root->accessors[accessorIndex].count;

		currOut->hasVertexNormal = false;

		meshAttributeCount = mesh->attributeCount;

		std::array<int, POSSIZE> positionalOffsets{};

		uint32_t vertexSize = 0;

		for (currAttribute = 0; currAttribute < meshAttributeCount; currAttribute++)
		{
			currOut->vertexAttributes[currAttribute].vertexusage = mesh->inputUsages[currAttribute];

			accessorIndex = mesh->accesors[currAttribute];

			accessor = &root->accessors[accessorIndex];

			currOut->vertexAttributes[currAttribute].format = accessor->format;

			if (mesh->inputUsages[currAttribute] == VertexUsage::POSITION)
			{
				currOut->aabb.max = accessor->max;
				currOut->aabb.min = accessor->min;
			}

			uint32_t compSize = 0;

			switch (accessor->format)
			{
			case ComponentFormatType::R32G32B32_SFLOAT:
				compSize = sizeof(Vector3f);
				break;
			case ComponentFormatType::R32G32_SFLOAT:
				compSize = sizeof(Vector2f);
				break;
			}

			vertexSize += compSize;

			switch (mesh->inputUsages[currAttribute])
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
			accessorIndex = mesh->accesors[currAttribute];

			accessor = &root->accessors[accessorIndex];

			viewBuffer = root->binaryBufferLocationsPerView[accessor->bufferView];
			viewBufferLength = root->byteLength[accessor->bufferView];
			viewBufferOffset = root->byteOffset[accessor->bufferView];
			bufferViewTarget = root->bufferViewTargets[accessor->bufferView];

			uint32_t compSize = 0;

			switch (accessor->format)
			{
			case ComponentFormatType::R32G32B32_SFLOAT:
				compSize = sizeof(Vector3f);
				break;
			case ComponentFormatType::R32G32_SFLOAT:
				compSize = sizeof(Vector2f);
				break;
			}

			uint32_t compByteOffset = 0;

			int pos = 0;

			switch (mesh->inputUsages[currAttribute])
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

		accessor = &root->accessors[mesh->indexAccesor];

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

		currOut->materialCount = mesh->materialCount;

		for (int mat = 0; mat < mesh->materialCount; mat++)
		{
			GLTFMaterial* material = &root->materials[mesh->materialIndices[mat]];

			currOut->materialComponentFlags[mat] = 0;

			if (material->baseColorTextureIndex >= 0)
			{
				uint32_t currIndex = currOut->textureCount++;
				currOut->textures[currIndex] = *root->images[root->textures[material->baseColorTextureIndex].sourceImageIndex].texturePath;
				currOut->materialComponentFlags[mat] |= HAS_ALBEDO_MAP;
			}
		}
	}

	return 0;
}

int LoadGLBData(FileCursor* cursor, GLTFRoot* root)
{
	root->glbBufferOffset = cursor->file->filePointer - (cursor->fetchSize - cursor->fetchIter);

	return 0;
}

int ReadDefaultScene(const JSONIterator& head, GLTFRoot* root)
{
	root->defaultScene = head.GetIntegerType();

	return 0;
}

int ReadScenes(const JSONIterator& head, GLTFRoot* root)
{
	JSONIterator sceneIter = head.CreateJSONIteratorChild();

	int sceneCount = sceneIter.headChildCount;

	root->sceneCount = sceneCount;

	for (int scene = 0; scene < sceneCount; scene++)
	{
		JSONIterator objIter = sceneIter.CreateJSONIteratorChild();

		for (int ele = 0; ele < objIter.headChildCount; ele++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("name"):
				root->sceneNames[scene] = objIter.GetStringViewType();
				break;
			case jsonhash("nodes"):
			{
				JSONIterator nodeIter = objIter.CreateJSONIteratorArrayChild();

				for (int node = 0; node < nodeIter.headChildCount; node++)
				{
					root->sceneNodes[scene][node] = nodeIter.GetIntegerType();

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

int ReadNodes(const JSONIterator& head, GLTFRoot* root)
{
	JSONIterator nodeIter = head.CreateJSONIteratorChild();

	int nodesCount = nodeIter.headChildCount;

	root->nodesCount = nodesCount;

	for (int node = 0; node < nodesCount; node++)
	{
		JSONIterator objIter = nodeIter.CreateJSONIteratorChild();

		for (int ele = 0; ele < objIter.headChildCount; ele++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("mesh"):
			{
				uint64_t val = objIter.GetIntegerType();

				root->nodeType[node] = MESH;

				root->nodeAccessorIndex[node] = val;

				root->meshes[val].nodeIndex = node;

				break;
			}
			case jsonhash("name"):
				root->nodeNames[node] = objIter.GetStringViewType();;
				break;
			case jsonhash("translation"):
			{
				JSONIterator transIter = objIter.CreateJSONIteratorArrayChild();

				Vector3f* translate = &root->nodeTranslations[node];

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

int ReadMeshes(const JSONIterator& head, GLTFRoot* root)
{
	JSONIterator meshIter = head.CreateJSONIteratorChild();

	int meshCount = meshIter.headChildCount;

	root->meshCount = meshCount;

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

				for (int prim = 0; prim < primIter.headChildCount; prim++)
				{
					JSONIterator objPrimCompsIter = primIter.CreateJSONIteratorChild();

					for (int comp = 0; comp < objPrimCompsIter.headChildCount; comp++)
					{
						switch (objPrimCompsIter.GetCurrentHashCode())
						{
						case jsonhash("attributes"):
						{
							JSONIterator attributeIter = objPrimCompsIter.CreateJSONIteratorObjectChild();
							
							int attributeCount = attributeIter.headChildCount;

							root->meshes[mesh].attributeCount = attributeCount;

							for (int attr = 0; attr < attributeCount; attr++)
							{
								int attrIndex = attributeIter.GetIntegerType();

								switch (attributeIter.GetCurrentHashCode())
								{
								case jsonhash("POSITION"):
									root->meshes[mesh].inputUsages[attr] = VertexUsage::POSITION;
									break;
								case jsonhash("NORMAL"):
									root->meshes[mesh].inputUsages[attr] = VertexUsage::NORMAL;
									break;
								case jsonhash("TEXCOORD_0"):
									root->meshes[mesh].inputUsages[attr] = VertexUsage::TEX0;
									break;
								}

								root->meshes[mesh].accesors[attr] = attrIndex;

								attributeIter.AdvanceIterator();
							}
							break;
						}
						case jsonhash("indices"):
						{
							root->meshes[mesh].indexAccesor = objPrimCompsIter.GetIntegerType();
							break;
						}
						case jsonhash("material"):
						{
							root->meshes[mesh].materialIndices[root->meshes[mesh].materialCount++] = objPrimCompsIter.GetIntegerType();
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

int ReadAccessors(const JSONIterator& head, GLTFRoot* root)
{
	JSONIterator accessorIter = head.CreateJSONIteratorChild();

	int accessorCount = accessorIter.headChildCount;

	for (int accessor = 0; accessor < accessorCount; accessor++)
	{
		JSONIterator objIter = accessorIter.CreateJSONIteratorChild();

		for (int objIndex = 0; objIndex < objIter.headChildCount; objIndex++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("bufferView"):
			{
				root->accessors[accessor].bufferView = objIter.GetIntegerType();
				break;
			}
			case jsonhash("componentType"):
			{
				root->accessors[accessor].componentFormatStride = objIter.GetIntegerType();
				break;
			}
			case jsonhash("count"):
			{
				root->accessors[accessor].count = objIter.GetIntegerType();
				break;
			}
			case jsonhash("type"):
			{
				switch (objIter.GetCurrentFirstChildHashCode())
				{
				case jsonhash("VEC3"):
				{
					root->accessors[accessor].format = ComponentFormatType::R32G32B32_SFLOAT;
					break;
				}
				case jsonhash("VEC2"):
				{
					root->accessors[accessor].format = ComponentFormatType::R32G32_SFLOAT;
					break;
				}
				case jsonhash("SCALAR"):
				{
					if (root->accessors[accessor].componentFormatStride == 5126)
					{
						root->accessors[accessor].format = ComponentFormatType::R32_SFLOAT;
					}
					else if (root->accessors[accessor].componentFormatStride == 5123)
					{
						root->accessors[accessor].format = ComponentFormatType::R16_UINT;
					}
					else if (root->accessors[accessor].componentFormatStride == 5125)
					{
						root->accessors[accessor].format = ComponentFormatType::R32_UINT;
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
						root->accessors[accessor].max.x = elem;
					}
					else if (compIter == 1)
					{
						root->accessors[accessor].max.y = elem;
					}
					else if (compIter == 2)
					{
						root->accessors[accessor].max.z = elem;
					}
					else if (compIter == 3)
					{
						root->accessors[accessor].max.w = elem;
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
						root->accessors[accessor].min.x = elem;
					}
					else if (compIter == 1)
					{
						root->accessors[accessor].min.y = elem;
					}
					else if (compIter == 2)
					{
						root->accessors[accessor].min.z = elem;
					}
					else if (compIter == 3)
					{
						root->accessors[accessor].min.w = elem;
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

int ReadBufferViews(const JSONIterator& head, GLTFRoot* root)
{ 
	JSONIterator viewIter = head.CreateJSONIteratorChild();	

	int bufferViewsCount = viewIter.headChildCount;

	for (int view = 0; view < bufferViewsCount; view++)
	{
		JSONIterator objIter = viewIter.CreateJSONIteratorChild();
			
		for (int objIndex = 0; objIndex < objIter.headChildCount; objIndex++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("buffer"):
			{
				root->binaryBufferLocationsPerView[view] = objIter.GetIntegerType();
				break;
			}
			case jsonhash("byteLength"):
			{
				root->byteLength[view] = objIter.GetIntegerType();
				break;
			}
			case jsonhash("byteOffset"):
			{
				root->byteOffset[view] = objIter.GetIntegerType();
				break;
			}
			case jsonhash("target"):
			{
				if (objIter.GetIntegerType() == 34962)
				{
					root->bufferViewTargets[view] = ARRAY_BUFFER;
				}
				else if (objIter.GetIntegerType() == 34963)
				{
					root->bufferViewTargets[view] = ELEMENT_ARRAY_BUFFER;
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

int ReadBuffers(const JSONIterator& head, GLTFRoot* root)
{
	int bufferCount = head.headChildCount;

	JSONIterator bufferIter = head.CreateJSONIteratorChild();

	for (int buffer = 0; buffer < bufferCount; buffer++)
	{
		JSONIterator objIter = bufferIter.CreateJSONIteratorChild();
		for (int objIndex = 0; objIndex < objIter.headChildCount; objIndex++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("byteLength"):
				root->bufferSizes[buffer] = objIter.GetIntegerType();
				break;
			}
			objIter.AdvanceIterator();
		}
		bufferIter.AdvanceIterator();
	}
	return 0;
}

int ReadMaterials(const JSONIterator& head, GLTFRoot* root)
{
	int materialCount = head.headChildCount;

	JSONIterator materialIter = head.CreateJSONIteratorChild();

	root->materialCount = materialCount;

	for (int material = 0; material < materialCount; material++)
	{
		JSONIterator objIter = materialIter.CreateJSONIteratorChild();
		for (int objIndex = 0; objIndex < objIter.headChildCount; objIndex++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("doubleSided"):
				root->materials[material].doubleSided = objIter.GetIntegerType();
				break;
			case jsonhash("name"):
				root->materials[material].materialName = objIter.GetStringViewType();
				break;
			case jsonhash("pbrMetallicRoughness"):
			{
				JSONIterator pbrIter = objIter.CreateJSONIteratorObjectChild();
				for (int pbrProp = 0; pbrProp < pbrIter.headChildCount; pbrProp++)
				{
					switch (pbrIter.GetCurrentHashCode())
					{
					case jsonhash("metallicFactor"):
						root->materials[material].metallicFactor = pbrIter.GetFloatType(GLTF_JSON_FLOAT_CHECK_LB, GLTF_JSON_FLOAT_CHECK_UB);
						break;
					case jsonhash("roughnessFactor"):
						root->materials[material].roughnessFactor = pbrIter.GetFloatType(GLTF_JSON_FLOAT_CHECK_LB, GLTF_JSON_FLOAT_CHECK_UB);
						break;
					case jsonhash("baseColorTexture"):
					{
						JSONIterator textureIter = pbrIter.CreateJSONIteratorObjectChild();
						for (int texProp = 0; texProp < textureIter.headChildCount; texProp++)
						{
							switch (textureIter.GetCurrentHashCode())
							{
							case jsonhash("index"):
								root->materials[material].baseColorTextureIndex = textureIter.GetIntegerType();
								break;
							}

							textureIter.AdvanceIterator();
						}
						break;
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


int ReadTextures(const JSONIterator& head, GLTFRoot* root)
{
	int textureCount = head.headChildCount;

	JSONIterator textureIter = head.CreateJSONIteratorChild();

	root->textureCount = textureCount;

	for (int texture = 0; texture < textureCount; texture++)
	{
		JSONIterator objIter = textureIter.CreateJSONIteratorChild();
		for (int objIndex = 0; objIndex < objIter.headChildCount; objIndex++)
		{
			switch (objIter.GetCurrentHashCode())
			{
			case jsonhash("sampler"):
				root->textures[texture].samplerIndex = objIter.GetIntegerType();
				break;
			case jsonhash("source"):
				root->textures[texture].sourceImageIndex = objIter.GetIntegerType();
				break;
			}

			objIter.AdvanceIterator();
		}

		textureIter.AdvanceIterator();
	}

	return 0;
}

int ReadImages(const JSONIterator& head, GLTFRoot* root)
{
	int imageCount = head.headChildCount;

	JSONIterator imageIter = head.CreateJSONIteratorChild();

	root->imageCount = imageCount;

	for (int image = 0; image < imageCount; image++)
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
					root->images[image].texturePath = objIter.GetStringViewType();
				}
				break;
			case jsonhash("uri"):
				if (useNameOrURI)
				{
					root->images[image].texturePath = objIter.GetStringViewType();
				}
				break;
			}

			objIter.AdvanceIterator();
		}

		imageIter.AdvanceIterator();
	}

	return 0;
}