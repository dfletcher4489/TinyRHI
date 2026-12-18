#include "ModelLoader.h"

#include "json/JSON.h"

#include <array>
#include <cmath>

#include <ctype.h>
#include <limits.h>
#include <float.h>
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

#define GLTF_JSON_FLOAT_CHECK_LB 1.0e-9
#define GLTF_JSON_FLOAT_CHECK_UB 1.0e9

#define CHECK_GLTF_JSON_FLOAT(val) ((((val) >= 0.0) && ((val) <= GLTF_JSON_FLOAT_CHECK_LB)) || \
									(((val) >= GLTF_JSON_FLOAT_CHECK_UB) && ((val) <= DBL_MAX)) || \
									(((val) >= -GLTF_JSON_FLOAT_CHECK_LB) && ((val) <= 0.0)) || \
									(((val) <= -GLTF_JSON_FLOAT_CHECK_UB) && ((val) >= DBL_MIN))) || \
									std::isnan(val)	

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
};

struct GLTFRoot
{
	int sceneCount; 
	int nodesCount;
	int meshCount;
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
};

static int LoadGLBData(FileCursor* cursor, GLTFRoot* root);
static int LoadGLBMeshes(FileCursor* cursor, ModelData* outData, GLTFRoot* root, Allocator* scratch);

static int ReadGLBParsedJSON(JSONObject* head, GLTFRoot* root);

static int ReadDefaultScene(JSONObject* head, GLTFRoot* root);
static int ReadScenes(JSONObject* head, GLTFRoot* root);
static int ReadNodes(JSONObject* head, GLTFRoot* root);
static int ReadMeshes(JSONObject* head, GLTFRoot* root);
static int ReadAccessors(JSONObject* head, GLTFRoot* root);
static int ReadBufferViews(JSONObject* head, GLTFRoot* root);
static int ReadBuffers(JSONObject* head, GLTFRoot* root);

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
	JSONObject* curr = head->children;

	int retCode = 0;

	while (curr && !retCode)
	{
		switch (curr->hashCode)
		{
		case jsonhash("scene"):
		{
			ReadDefaultScene(curr, root);
			break;
		}
		case jsonhash("scenes"):
		{
			ReadScenes(curr, root);
			break;
		}
		case jsonhash("nodes"):
		{
			ReadNodes(curr, root);
			break;
		}
		case jsonhash("meshes"):
		{
			ReadMeshes(curr, root);
			break;
		}
		case jsonhash("accessors"):
		{
			ReadAccessors(curr, root);
			break;
		}
		case jsonhash("bufferViews"):
		{
			ReadBufferViews(curr, root);
			break;
		}
		case jsonhash("buffers"):
		{
			ReadBuffers(curr, root);
			break;
		}
		default:
			break;
		}
		curr = curr->nextSibling;
	}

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

		currOut->translation = root->nodeTranslations[i];

		currOut->vertexCount = 0;

		currOut->modelComponentFlags = 0;

		accessorIndex = mesh->indexAccesor;

		currOut->indexType = (root->accessors[accessorIndex].format == ComponentFormatType::R32_UINT ? 4 :
			root->accessors[accessorIndex].format == ComponentFormatType::R16_UINT ? 2 : 0);
		currOut->indexCount = root->accessors[accessorIndex].count;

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
	}

	return 0;
}

int LoadGLBData(FileCursor* cursor, GLTFRoot* root)
{
	root->glbBufferOffset = cursor->file->filePointer - (cursor->fetchSize - cursor->fetchIter);

	return 0;
}

int ReadDefaultScene(JSONObject* head, GLTFRoot* root)
{
	int childCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

	if (childCount)
	{
		root->defaultScene = head->children->numericType.i;

		return 0;
	}

	return -1;
}

int ReadScenes(JSONObject* head, GLTFRoot* root)
{
	int childCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

	if (childCount)
	{
		head = head->children;

		if (GET_JSON_OBJECT_IS_ARRAY(head->childrenCountJSONType))
		{
			int sceneCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

			root->sceneCount = sceneCount;

			JSONObject* sceneNodes = head->children;

			for (int scene = 0; scene < sceneCount; scene++)
			{
				if (GET_JSON_OBJECT_IS_OBJECT(sceneNodes->childrenCountJSONType))
				{
					JSONObject* objIter = sceneNodes->children;

					for (int ele = 0; ele < GET_JSON_OBJECT_CHILD_COUNT(sceneNodes->childrenCountJSONType); ele++)
					{
						switch (objIter->hashCode)
						{
							case jsonhash("name"):
								root->sceneNames[scene] = &objIter->children->view;
								break;
							case jsonhash("nodes"):
							{
								JSONObject* nodeStart = objIter->children;

								if (GET_JSON_OBJECT_IS_ARRAY(nodeStart->childrenCountJSONType))
								{
									JSONObject* currNode = nodeStart->children;

									for (int node = 0; node < GET_JSON_OBJECT_CHILD_COUNT(nodeStart->childrenCountJSONType); node++)
									{
										root->sceneNodes[scene][node] = currNode->numericType.i;

										currNode = currNode->nextSibling;
									}
								}

								break;
							}
						}

						objIter = objIter->nextSibling;
					}
				}

				sceneNodes = sceneNodes->nextSibling;
			}
		}

		return 0;
	}

	return -1;
}

int ReadNodes(JSONObject* head, GLTFRoot* root)
{
	int childCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

	if (childCount)
	{
		head = head->children;

		if (GET_JSON_OBJECT_IS_ARRAY(head->childrenCountJSONType))
		{
			int nodesCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

			root->nodesCount = nodesCount;

			JSONObject* nodes = head->children;

			for (int node = 0; node < nodesCount; node++)
			{
				if (GET_JSON_OBJECT_IS_OBJECT(nodes->childrenCountJSONType))
				{
					JSONObject* objIter = nodes->children;

					for (int ele = 0; ele < GET_JSON_OBJECT_CHILD_COUNT(nodes->childrenCountJSONType); ele++)
					{
						switch (objIter->hashCode)
						{
						case jsonhash("mesh"):
							root->nodeType[objIter->children->numericType.i] = MESH;
							root->nodeAccessorIndex[node] = objIter->children->numericType.i;
							break;
						case jsonhash("name"):
							root->nodeNames[node] = &objIter->children->view;
							break;
						case jsonhash("translation"):
						{
							JSONObject* transIter = objIter->children;

							Vector3f* translate = &root->nodeTranslations[node];

							if (GET_JSON_OBJECT_IS_ARRAY(transIter->childrenCountJSONType))
							{
								int compCount = GET_JSON_OBJECT_CHILD_COUNT(transIter->childrenCountJSONType);

								transIter = transIter->children;

								for (int compIter = 0; compIter < compCount; compIter++)
								{
									double elem = transIter->numericType.f;

									if (CHECK_GLTF_JSON_FLOAT(elem))
									{
										elem = (double)transIter->numericType.i;
									}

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

									transIter = transIter->nextSibling;
								}
							}
						}
						}

						objIter = objIter->nextSibling;
					}
				}

				nodes = nodes->nextSibling;
			}
		}
		return 0;
	}

	return -1;
}

int ReadMeshes(JSONObject* head, GLTFRoot* root)
{
	int childCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

	if (childCount)
	{
		head = head->children;

		if (GET_JSON_OBJECT_IS_ARRAY(head->childrenCountJSONType))
		{
			int meshCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

			JSONObject* meshes = head->children;

			root->meshCount = meshCount;

			for (int mesh = 0; mesh < meshCount; mesh++)
			{
				if (GET_JSON_OBJECT_IS_OBJECT(meshes->childrenCountJSONType))
				{
					JSONObject* objIter = meshes->children;

					for (int ele = 0; ele < GET_JSON_OBJECT_CHILD_COUNT(meshes->childrenCountJSONType); ele++)
					{
						switch (objIter->hashCode)
						{
						case jsonhash("name"):
							break;
						case jsonhash("primitives"):
						{
							JSONObject* primIter = objIter->children;

							if (GET_JSON_OBJECT_IS_ARRAY(primIter->childrenCountJSONType))
							{
								int primCount = GET_JSON_OBJECT_CHILD_COUNT(primIter->childrenCountJSONType);

								JSONObject* objPrimIter = primIter->children;

								for (int prim = 0; prim < primCount; prim++)
								{
									if (GET_JSON_OBJECT_IS_OBJECT(objPrimIter->childrenCountJSONType))
									{
										JSONObject* objPrimComps = objPrimIter->children;

										for (int comp = 0; comp < GET_JSON_OBJECT_CHILD_COUNT(objPrimIter->childrenCountJSONType); comp++)
										{
											switch (objPrimComps->hashCode)
											{
											case jsonhash("attributes"):
											{
												JSONObject* attributeIter = objPrimComps->children;
												if (GET_JSON_OBJECT_IS_OBJECT(attributeIter->childrenCountJSONType))
												{
													int attributeCount = GET_JSON_OBJECT_CHILD_COUNT(attributeIter->childrenCountJSONType);

													JSONObject* specAttrIter = attributeIter->children;

													root->meshes[mesh].attributeCount = attributeCount;

													for (int attr = 0; attr < attributeCount; attr++)
													{
														int attrIndex = specAttrIter->children->numericType.i;

														switch (specAttrIter->hashCode)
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

														specAttrIter = specAttrIter->nextSibling;
													}
												}
												break;
											}
											case jsonhash("indices"):
											{
												root->meshes[mesh].indexAccesor = objPrimComps->children->numericType.i;
												break;
											}
											}

											objPrimComps = objPrimComps->nextSibling;
										}
									}

									objPrimIter = objPrimIter->nextSibling;
								}
							}

							break;
						}
						}

						objIter = objIter->nextSibling;
					}
				}

				meshes = meshes->nextSibling;
			}
		}
		return 0;
	}

	return -1;
}

int ReadAccessors(JSONObject* head, GLTFRoot* root)
{
	int childCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

	if (childCount)
	{
		head = head->children;

		if (GET_JSON_OBJECT_IS_ARRAY(head->childrenCountJSONType))
		{
			int accessorCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

			JSONObject* accessorIter = head->children;

			for (int accessor = 0; accessor < accessorCount; accessor++)
			{
				if (GET_JSON_OBJECT_IS_OBJECT(accessorIter->childrenCountJSONType))
				{
					JSONObject* objIter = accessorIter->children;

					for (int objIndex = 0; objIndex < GET_JSON_OBJECT_CHILD_COUNT(accessorIter->childrenCountJSONType); objIndex++)
					{
						switch (objIter->hashCode)
						{
						case jsonhash("bufferView"):
						{
							root->accessors[accessor].bufferView = objIter->children->numericType.i;
							break;
						}
						case jsonhash("componentType"):
						{
							root->accessors[accessor].componentFormatStride = objIter->children->numericType.i;
							break;
						}
						case jsonhash("count"):
						{
							root->accessors[accessor].count = objIter->children->numericType.i;
							break;
						}
						case jsonhash("type"):
						{
							switch (objIter->children->hashCode)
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
							JSONObject* maxIter = objIter->children;

							if (GET_JSON_OBJECT_IS_ARRAY(maxIter->childrenCountJSONType))
							{
								int compCount = GET_JSON_OBJECT_CHILD_COUNT(maxIter->childrenCountJSONType);

								maxIter = maxIter->children;

								for (int compIter = 0; compIter < compCount; compIter++)
								{
									double elem = maxIter->numericType.f;

									if (CHECK_GLTF_JSON_FLOAT(elem))
									{
										elem = (double)maxIter->numericType.i;
									}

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

									maxIter = maxIter->nextSibling;
								}
							}

							break;
						}
						case jsonhash("min"):
						{
							JSONObject* minIter = objIter->children;

							if (GET_JSON_OBJECT_IS_ARRAY(minIter->childrenCountJSONType))
							{
								int compCount = GET_JSON_OBJECT_CHILD_COUNT(minIter->childrenCountJSONType);

								minIter = minIter->children;

								for (int compIter = 0; compIter<compCount; compIter++)
								{
									double elem = minIter->numericType.f;

									if (CHECK_GLTF_JSON_FLOAT(elem))
									{
										elem = (double)minIter->numericType.i;
									}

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

									minIter = minIter->nextSibling;
								}
							}
							break;
						}
						}

						objIter = objIter->nextSibling;
					}
				}
				accessorIter = accessorIter->nextSibling;
			}
		}
		return 0;
	}

	return -1;
}

int ReadBufferViews(JSONObject* head, GLTFRoot* root)
{ 
	int childCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

	if (childCount)
	{
		head = head->children;

		if (GET_JSON_OBJECT_IS_ARRAY(head->childrenCountJSONType))
		{
			int bufferViewsCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

			JSONObject* viewIter = head->children;

			for (int view = 0; view < bufferViewsCount; view++)
			{
				if (GET_JSON_OBJECT_IS_OBJECT(viewIter->childrenCountJSONType))
				{
					JSONObject* objIter = viewIter->children;

					for (int objIndex = 0; objIndex < GET_JSON_OBJECT_CHILD_COUNT(viewIter->childrenCountJSONType); objIndex++)
					{
						switch (objIter->hashCode)
						{
						case jsonhash("buffer"):
						{
							root->binaryBufferLocationsPerView[view] = objIter->children->numericType.i;
							break;
						}
						case jsonhash("byteLength"):
						{
							root->byteLength[view] = objIter->children->numericType.i;
							break;
						}
						case jsonhash("byteOffset"):
						{
							root->byteOffset[view] = objIter->children->numericType.i;
							break;
						}
						case jsonhash("target"):
						{
							if (objIter->children->numericType.i == 34962)
							{
								root->bufferViewTargets[view] = ARRAY_BUFFER;
							}
							else if (objIter->children->numericType.i == 34963)
							{
								root->bufferViewTargets[view] = ELEMENT_ARRAY_BUFFER;
							}
							break;
						}
						}

						objIter = objIter->nextSibling;
					}
				}

				viewIter = viewIter->nextSibling;
			}
		}
		return 0;
	}
	return -1;
}

int ReadBuffers(JSONObject* head, GLTFRoot* root)
{
	int childCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

	if (childCount)
	{
		head = head->children;

		if (GET_JSON_OBJECT_IS_ARRAY(head->childrenCountJSONType))
		{
			int bufferCount = GET_JSON_OBJECT_CHILD_COUNT(head->childrenCountJSONType);

			JSONObject* bufferIter = head->children;

			for (int buffer = 0; buffer < bufferCount; buffer++)
			{
				if (GET_JSON_OBJECT_IS_OBJECT(bufferIter->childrenCountJSONType))
				{
					JSONObject* objIter = bufferIter->children;

					for (int objIndex = 0; objIndex < GET_JSON_OBJECT_CHILD_COUNT(bufferIter->childrenCountJSONType); objIndex++)
					{
						switch (objIter->hashCode)
						{
						case jsonhash("byteLength"):
							root->bufferSizes[buffer] = objIter->children->numericType.i;
							break;
						}

						objIter = objIter->nextSibling;
					}
				}

				bufferIter = bufferIter->nextSibling;
			}
		}
		return 0;
	}

	return -1;
}
