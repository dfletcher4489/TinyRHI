#include "ModelLoader.h"

#include "json/JSON.h"

#include <array>

#include <ctype.h>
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
	int indexType;
	int indexAccesor;
	uint32_t vertexCount;
	uint32_t indexCount;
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

static int ReadGLBParsedJSON(JSONToken* head, GLTFRoot* root);

static JSONToken* ReadDefaultScene(JSONToken* head, GLTFRoot* root);
static JSONToken* ReadScenes(JSONToken* head, GLTFRoot* root);
static JSONToken* ReadNodes(JSONToken* head, GLTFRoot* root);
static JSONToken* ReadMeshes(JSONToken* head, GLTFRoot* root);
static JSONToken* ReadAccessors(JSONToken* head, GLTFRoot* root);
static JSONToken* ReadBufferViews(JSONToken* head, GLTFRoot* root);
static JSONToken* ReadBuffers(JSONToken* head, GLTFRoot* root);

int LoadGLBModel(StringView fileName, Allocator* scratchAllocator, ModelData** modelData, int* meshCount)
{
	int returnCode = -1;

	uint64_t binaryCount = 0;

	GLBChunkHeader currentHeader{};

	GLBHeader header{};

	GLTFRoot root{};

	OSFileHandle handle{};

	JSONToken* head = nullptr;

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
				returnCode = ReadGLBParsedJSON(head, &root);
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

int ReadGLBParsedJSON(JSONToken* head, GLTFRoot* root)
{
	JSONToken* curr = head;

	int retCode = 0;

	while (curr && !retCode)
	{
		if (curr->type & KEY)
		{
			switch (curr->hashCode)
			{
			case jsonhash("scene"):
			{
				curr = ReadDefaultScene(curr, root);
				break;
			}
			case jsonhash("scenes"):
			{
				curr = ReadScenes(curr, root);
				break;
			}
			case jsonhash("nodes"):
			{
				curr = ReadNodes(curr, root);
				break;
			}
			case jsonhash("meshes"):
			{
				curr = ReadMeshes(curr, root);
				break;
			}
			case jsonhash("accessors"):
			{
				curr = ReadAccessors(curr, root);
				break;
			}
			case jsonhash("bufferViews"):
			{
				curr = ReadBufferViews(curr, root);
				break;
			}
			case jsonhash("buffers"):
			{
				curr = ReadBuffers(curr, root);
				break;
			}
			default:
				curr = curr->next;
				break;
			}
		}
		else
		{
			curr = curr->next;
		}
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

		byteAddressBuffer = (char*)outData->indices;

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

JSONToken* ReadDefaultScene(JSONToken* head, GLTFRoot* root)
{
	if (head->next)
	{
		head = head->next;
		if (head->type & INTEGER_TYPE)
		{
			root->defaultScene = head->numericType.i;

			return head->next;
		}
	}

	return nullptr;
}

JSONToken* ReadScenes(JSONToken* head, GLTFRoot* root)
{
	if (head->next)
	{
		head = head->next;
		if (head->type & START_OF_ARRAY)
		{
			head = head->next;
			while (head && !(head->type & END_OF_ARRAY))
			{
				if (head && (head->type & START_OBJECT))
				{
					head = head->next;

					while (head && !(head->type & END_OBJECT))
					{
						if (head->type & KEY)
						{
							if (head->next)
							{
								if (head->hashCode == jsonhash("name"))
								{
									root->sceneNames[root->sceneCount] = &head->next->view;
									head = head->next;
								}
								else if (head->hashCode == jsonhash("nodes"))
								{
									head = head->next;
									if (head->type & START_OF_ARRAY)
									{
										head = head->next;
										while (head && !(head->type & END_OF_ARRAY) && (head->type & INTEGER_TYPE))
										{
											root->sceneNodes[root->sceneCount][root->sceneNodeCounts[root->sceneCount]++] = head->numericType.i;
											head = head->next;
										}
									}
								}
							}

							head = head->next;
						}
					}

					if (head)
					{
						head = head->next;
					}

					root->sceneCount++;
				}
			}

			if (head)
			{
				return head->next;
			}
		}
	}

	return nullptr;
}

JSONToken* ReadNodes(JSONToken* head, GLTFRoot* root)
{
	if (head->next)
	{
		head = head->next;
		if (head->type & START_OF_ARRAY)
		{
			head = head->next;
			while (head && !(head->type & END_OF_ARRAY))
			{
				if (head && (head->type & START_OBJECT))
				{
					head = head->next;

					while (head && !(head->type & END_OBJECT))
					{
						if (head->type & KEY)
						{
							if (head->next)
							{
								if (head->hashCode == jsonhash("name"))
								{
									root->nodeNames[root->nodesCount] = &head->next->view;
									head = head->next;
								}
								else if (head->hashCode == jsonhash("mesh"))
								{
									root->nodeType[root->nodesCount] = MESH;
									root->nodeAccessorIndex[root->nodesCount] = head->next->numericType.i;
									head = head->next;
								}
							}

							head = head->next;
						}
					}

					if (head)
					{
						head = head->next;
					}

					root->nodesCount++;
				}
			}

			if (head)
			{
				return head->next;
			}
		}
	}

	return nullptr;
}

JSONToken* ReadMeshes(JSONToken* head, GLTFRoot* root)
{
	if (head->next)
	{
		head = head->next;
		if (head->type & START_OF_ARRAY)
		{
			head = head->next;
			while (head && !(head->type & END_OF_ARRAY))
			{
				if (head && (head->type & START_OBJECT))
				{
					head = head->next;

					GLTFMesh* currMesh = &root->meshes[root->meshCount];

					while (head && !(head->type & END_OBJECT))
					{
						if (head->type & KEY)
						{
							if (head->next)
							{
								if (head->hashCode == jsonhash("primitives"))
								{
									head = head->next;

									if (head->type & START_OF_ARRAY)
									{
										head = head->next;

										while (head && !(head->type & END_OF_ARRAY))
										{
											if (head && (head->type & START_OBJECT))
											{
												head = head->next;

												while (head && !(head->type & END_OBJECT))
												{
													if (head->type & KEY)
													{
														if (head->next)
														{
															if (head->hashCode == jsonhash("attributes"))
															{
																head = head->next;

																if (head && (head->type & START_OBJECT))
																{
																	head = head->next;

																	while (head && !(head->type & END_OBJECT))
																	{
																		if (head->type & KEY)
																		{
																			if (head->hashCode == jsonhash("POSITION"))
																			{
																				currMesh->inputUsages[currMesh->attributeCount] = VertexUsage::POSITION;
																			}
																			else if (head->hashCode == jsonhash("NORMAL"))
																			{
																				currMesh->inputUsages[currMesh->attributeCount] = VertexUsage::NORMAL;
																			}
																			else if (head->hashCode == jsonhash("TEXCOORD_0"))
																			{
																				currMesh->inputUsages[currMesh->attributeCount] = VertexUsage::TEX0;
																			}

																			if (head->next)
																			{
																				currMesh->accesors[currMesh->attributeCount] = head->next->numericType.i;

																				head = head->next;
																			}

																			currMesh->attributeCount++;
																		}

																		head = head->next;
																	}
																}
															}
															else if (head->hashCode == jsonhash("indices"))
															{
																currMesh->indexAccesor = head->next->numericType.i;
																head = head->next;
															}
														}
													}

													if (head)
													{
														head = head->next;
													}
												}

												head = head->next;
											}
										}

										head = head->next;
									}
								}
								else
								{
									head = head->next;
								}
							}
						}
						else
						{
							head = head->next;
						}
					}

					if (head)
					{
						head = head->next;
					}

					root->meshCount++;
				}
			}

			if (head)
			{
				return head->next;
			}
		}
	}

	return nullptr;
}

JSONToken* ReadAccessors(JSONToken* head, GLTFRoot* root)
{
	if (head->next)
	{
		head = head->next;
		if (head->type & START_OF_ARRAY)
		{
			head = head->next;
			uint32_t currAccessor = 0;
			while (head && !(head->type & END_OF_ARRAY))
			{
				if (head && (head->type & START_OBJECT))
				{
					head = head->next;
					while (head && !(head->type & END_OBJECT))
					{
						if (head->type & KEY)
						{
							switch (head->hashCode)
							{
							case jsonhash("bufferView"):
							{
								root->accessors[currAccessor].bufferView = head->next->numericType.i;
								head = head->next;
								break;
							}
							case jsonhash("componentType"):
							{
								root->accessors[currAccessor].componentFormatStride = head->next->numericType.i;
								head = head->next;
								break;
							}
							case jsonhash("count"):
							{
								root->accessors[currAccessor].count = head->next->numericType.i;
								head = head->next;
								break;
							}
							case jsonhash("type"):
							{
								head = head->next;
								switch (head->hashCode)
								{
								case jsonhash("VEC3"):
								{
									root->accessors[currAccessor].format = ComponentFormatType::R32G32B32_SFLOAT;
									break;
								}
								case jsonhash("VEC2"):
								{
									root->accessors[currAccessor].format = ComponentFormatType::R32G32_SFLOAT;
									break;
								}
								case jsonhash("SCALAR"):
								{
									if (root->accessors[currAccessor].componentFormatStride == 5126)
									{
										root->accessors[currAccessor].format = ComponentFormatType::R32_SFLOAT;
									}
									else if (root->accessors[currAccessor].componentFormatStride == 5123)
									{
										root->accessors[currAccessor].format = ComponentFormatType::R16_UINT;
									}
									else if (root->accessors[currAccessor].componentFormatStride == 5125)
									{
										root->accessors[currAccessor].format = ComponentFormatType::R32_UINT;
									}
									break;
								}
								}
								break;
							}
							case jsonhash("max"):
							{
								head = head->next;
								if (head && (head->type & START_OF_ARRAY))
								{
									head = head->next;
									int i = 0;
									while (head && !(head->type & END_OF_ARRAY))
									{
										if (i == 0)
										{
											if (head->type & FLOAT_TYPE)
											{
												root->accessors[currAccessor].max.x = head->numericType.f;
											}
											else if (head->type & INTEGER_TYPE)
											{
												root->accessors[currAccessor].max.x = (float)head->numericType.i;
											}
										}
										else if (i == 1)
										{
											if (head->type & FLOAT_TYPE)
											{
												root->accessors[currAccessor].max.y = head->numericType.f;
											}
											else if (head->type & INTEGER_TYPE)
											{
												root->accessors[currAccessor].max.y = (float)head->numericType.i;
											}
										}
										else if (i == 2)
										{
											if (head->type & FLOAT_TYPE)
											{
												root->accessors[currAccessor].max.z = head->numericType.f;
											}
											else if (head->type & INTEGER_TYPE)
											{
												root->accessors[currAccessor].max.z = (float)head->numericType.i;
											}
										}
										else if (i == 3)
										{
											if (head->type & FLOAT_TYPE)
											{
												root->accessors[currAccessor].max.w = head->numericType.f;
											}
											else if (head->type & INTEGER_TYPE)
											{
												root->accessors[currAccessor].max.w = (float)head->numericType.i;
											}
										}

										i++;

										head = head->next;
									}
								}
								break;
							}
							case jsonhash("min"):
							{
								head = head->next;
								if (head && (head->type & START_OF_ARRAY))
								{
									head = head->next;
									int i = 0;
									while (head && !(head->type & END_OF_ARRAY))
									{
										if (i == 0)
										{
											if (head->type & FLOAT_TYPE)
											{
												root->accessors[currAccessor].min.x = head->numericType.f;
											}
											else if (head->type & INTEGER_TYPE)
											{
												root->accessors[currAccessor].min.x = (float)head->numericType.i;
											}
										}
										else if (i == 1)
										{
											if (head->type & FLOAT_TYPE)
											{
												root->accessors[currAccessor].min.y = head->numericType.f;
											}
											else if (head->type & INTEGER_TYPE)
											{
												root->accessors[currAccessor].min.y = (float)head->numericType.i;
											}
										}
										else if (i == 2)
										{
											if (head->type & FLOAT_TYPE)
											{
												root->accessors[currAccessor].min.z = head->numericType.f;
											}
											else if (head->type & INTEGER_TYPE)
											{
												root->accessors[currAccessor].min.z = (float)head->numericType.i;
											}
										}
										else if (i == 3)
										{
											if (head->type & FLOAT_TYPE)
											{
												root->accessors[currAccessor].min.w = head->numericType.f;
											}
											else if (head->type & INTEGER_TYPE)
											{
												root->accessors[currAccessor].min.w = (float)head->numericType.i;
											}
										}

										i++;

										head = head->next;
									}
								}
								break;
							}
							}

							head = head->next;
						}
					}

					if (head)
					{
						currAccessor++;
						head = head->next;
					}
				}
			}
		}

		if (head)
		{
			return head->next;
		}
	}

	return nullptr;
}

JSONToken* ReadBufferViews(JSONToken* head, GLTFRoot* root)
{
	if (head->next)
	{
		head = head->next;
		if (head && (head->type & START_OF_ARRAY))
		{
			head = head->next;
			uint32_t currBufferView = 0;
			while (head && !(head->type & END_OF_ARRAY))
			{
				if (head && head->type & START_OBJECT)
				{
					head = head->next;
					while (head && !(head->type & END_OBJECT))
					{
						if (head->type & KEY)
						{
							switch (head->hashCode)
							{
							case jsonhash("buffer"):
							{
								root->binaryBufferLocationsPerView[currBufferView] = head->next->numericType.i;
								head = head->next;
								break;
							}
							case jsonhash("byteLength"):
							{
								root->byteLength[currBufferView] = head->next->numericType.i;
								head = head->next;
								break;
							}
							case jsonhash("byteOffset"):
							{
								root->byteOffset[currBufferView] = head->next->numericType.i;
								head = head->next;
								break;
							}
							case jsonhash("target"):
							{
								if (head->next->numericType.i == 34962)
								{
									root->bufferViewTargets[currBufferView] = ARRAY_BUFFER;
								}
								else if (head->next->numericType.i == 34963)
								{
									root->bufferViewTargets[currBufferView] = ELEMENT_ARRAY_BUFFER;
								}
								head = head->next;
								break;
							}
							}

							head = head->next;
						}
					}

					if (head)
					{
						currBufferView++;
						head = head->next;
					}
				}
			}
		}

		if (head)
		{
			return head->next;
		}
	}

	return nullptr;
}

JSONToken* ReadBuffers(JSONToken* head, GLTFRoot* root)
{
	if (head->next)
	{
		head = head->next;

		if (head && (head->type & START_OF_ARRAY))
		{
			head = head->next;
			uint32_t currentBuffer = 0;
			while (head && !(head->type & END_OF_ARRAY))
			{
				if (head && (head->type & START_OBJECT))
				{
					head = head->next;
					while (head && !(head->type & END_OBJECT))
					{
						if (head->type & KEY)
						{
							if (head->hashCode == jsonhash("byteLength"))
							{
								root->bufferSizes[currentBuffer] = head->next->numericType.i;
								head = head->next;
							}
						}

						head = head->next;
					}
				}

				if (head)
				{
					head = head->next;
					currentBuffer++;
				}
			}
		}

		if (head)
		{
			return head->next;
		}
	}

	return nullptr;
}
