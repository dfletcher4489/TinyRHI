#include "ModelLoader.h"

#include <array>

#include <ctype.h>
#include <stdio.h>

#define GLB_MAGIC 1179937895 // "glTF"
#define GLB_JSON_CHUNK 1313821514 // "JSON"
#define GLB_BINARY_CHUNK 5130562 // "BIN\0"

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

struct GLBCursor
{
	char fetchedData[512];
	OSFileHandle* glbFile;
	int fetchIter;
	int fetchSize;
};

#define JSON_MAX_STRING_INPUT 260

enum JSONType
{
	START_OBJECT = 1,
	END_OBJECT = 2,
	START_OF_ARRAY = 4,
	END_OF_ARRAY = 8,
	KEY = 16,
	VALUE = 32,
	INTEGER_TYPE = 64,
	FLOAT_TYPE = 128,
	BOOLEAN_FALSE = 256,
	BOOLEAN_TRUE = 512,
	NULL_TYPE = 1024
};

struct JSONStringView
{
	char text[JSON_MAX_STRING_INPUT];
	int charLength;
};

union JSONParseNumericType
{
	double f;
	int64_t i;
};

struct JSONToken
{
	uint32_t type;
	uint32_t hashCode;
	StringView view;
	JSONParseNumericType numericType;
	JSONToken* prev;
	JSONToken* next;
};

struct JSONParseCreateNumberFSM
{
	int64_t currentNumber = 0;
	double currentMultiplicand = 0.1;
	double currentFloat = 0.0;
	bool parsingNumber = false;
	bool isNegative = false;
};

struct JSONParseTraversalFSM
{
	JSONToken head{};
	JSONToken* traversalPrev = &head;
};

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

static constexpr uint32_t hash(const char* str)
{
	uint32_t hash = 5381;
	int c;

	while (c = *str++) {
		if (((c - 'A') >= 0 && (c - 'Z') <= 0) || ((c - 'a') >= 0 && (c - 'z') <= 0) || ((c - '0') >= 0 && (c - '9') <= 0))
			hash = ((hash << 5) + hash) + c; /* hash * 33 + c */
	}

	return hash;
}

static int JSONParseReadAndHashString(GLBCursor* cursor, uint32_t* hashCode, JSONStringView* strView);
static int GLBCursorRead(GLBCursor* cursor, uint32_t cursorReadSize, char* buffer);
static int GLBCursorSeek(GLBCursor* cursor, uint64_t cursorSeekPosition);
static int GLBCursorCheckIfInRange(GLBCursor* cursor, uint64_t position);
static JSONToken* JSONParseGLB(GLBCursor* cursor, uint32_t chunkSize, Allocator* scratch, int* errorCode);
static void JSONParseCreateNumber(JSONParseCreateNumberFSM* fsm, JSONToken* element);
static void JSONParseAddNewItem(JSONParseTraversalFSM* fsm, JSONToken* newItem, uint32_t type, uint32_t hash, JSONParseNumericType numeric);
static void JSONParsePrintType(uint32_t type);

static int LoadGLBData(GLBCursor* cursor, GLTFRoot* root);
static int LoadGLBMeshes(GLBCursor* cursor, ModelData* outData, GLTFRoot* root, Allocator* scratch);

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

	GLBCursor cursor;

	ModelData* outPtr = nullptr;

	int fileRet = OSOpenFile(fileName.stringData, fileName.charCount, READ, &handle);

	if (OS_FILE_SUCCESS != fileRet)
	{
		return -1;
	}

	cursor.glbFile = &handle;
	cursor.fetchIter = 0;
	cursor.fetchSize = 0;

	returnCode = GLBCursorRead(&cursor, sizeof(GLBHeader), (char*)&header);

	if (returnCode < 0 || header.magic != GLB_MAGIC)
	{
		goto cleanup;
	}

	binaryCount = header.length - 12;

	while (binaryCount)
	{
		returnCode = GLBCursorRead(&cursor, sizeof(GLBChunkHeader), (char*)&currentHeader);

		if (returnCode < 0 || !currentHeader.chunkLength)
		{
			goto cleanup;
		}

		binaryCount -= sizeof(GLBChunkHeader);

		switch (currentHeader.chunkType)
		{
		case GLB_JSON_CHUNK:
		{
			head = JSONParseGLB(&cursor, currentHeader.chunkLength, scratchAllocator, &returnCode);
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

JSONToken* JSONParseGLB(GLBCursor* cursor, uint32_t chunkSize, Allocator* scratch, int* errorCode)
{
	int cursorReadErr = 0;

	uint32_t start = cursor->glbFile->filePointer - (cursor->fetchSize - cursor->fetchIter);

	uint32_t currPtr = start;

	uint32_t end = (start + chunkSize) - 1;

	uint32_t type = 0;

	uint32_t hashcode = 0;

	JSONParseCreateNumberFSM createNumberFSM{};

	JSONParseTraversalFSM traversalFSM{};

	JSONStringView view{};

	char scratchString[5]{};

	while (end >= currPtr)
	{
		char idiom = 0;

		cursorReadErr = GLBCursorRead(cursor, sizeof(char), &idiom);

		if (cursorReadErr < 0)
		{
			break;
		}

		switch (idiom)
		{
		case '{':
		{
			JSONToken* newItem = (JSONToken*)scratch->Allocate(sizeof(JSONToken), alignof(JSONToken));

			type = START_OBJECT;

			if (traversalFSM.traversalPrev->type & KEY)
			{
				type |= VALUE;
			}

			JSONParseAddNewItem(&traversalFSM, newItem, type, 0, JSONParseNumericType{ 0 });

			break;
		}
		case '}':
		{
			JSONParseCreateNumber(&createNumberFSM, traversalFSM.traversalPrev);

			JSONToken* newItem = (JSONToken*)scratch->Allocate(sizeof(JSONToken), alignof(JSONToken));

			type = END_OBJECT;

			JSONParseAddNewItem(&traversalFSM, newItem, type, 0, JSONParseNumericType{ 0 });

			break;
		}
		case ':':
		{
			traversalFSM.traversalPrev->type |= KEY;
			traversalFSM.traversalPrev->type &= ~VALUE;
			break;
		}
		case ',':
		{
			JSONParseCreateNumber(&createNumberFSM, traversalFSM.traversalPrev);
			break;
		}
		case '[':
		{
			JSONToken* newItem = (JSONToken*)scratch->Allocate(sizeof(JSONToken), alignof(JSONToken));

			type = START_OF_ARRAY | VALUE;

			JSONParseAddNewItem(&traversalFSM, newItem, type, 0, JSONParseNumericType{ 0 });

			break;
		}
		case ']':
		{
			JSONParseCreateNumber(&createNumberFSM, traversalFSM.traversalPrev);

			JSONToken* newItem = (JSONToken*)scratch->Allocate(sizeof(JSONToken), alignof(JSONToken));

			type = END_OF_ARRAY;

			JSONParseAddNewItem(&traversalFSM, newItem, type, 0, JSONParseNumericType{ 0 });

			break;
		}
		case '\"':
		{
			JSONParseReadAndHashString(cursor, &hashcode, &view);

			JSONToken* newItem = (JSONToken*)scratch->Allocate(sizeof(JSONToken), alignof(JSONToken));

			type = VALUE;

			char* strData = (char*)scratch->Allocate(sizeof(char) * view.charLength);

			memcpy(strData, view.text, view.charLength);

			newItem->view.charCount = view.charLength;
			newItem->view.stringData = strData;

			JSONParseAddNewItem(&traversalFSM, newItem, type, hashcode, JSONParseNumericType{ 0 });

			break;
		}
		case '-':
		{
			createNumberFSM.isNegative = true;
			break;
		}
		case '.':
		{
			if (!createNumberFSM.parsingNumber)
			{
				JSONToken* newItem = (JSONToken*)scratch->Allocate(sizeof(JSONToken), alignof(JSONToken));

				type = FLOAT_TYPE | VALUE;

				JSONParseAddNewItem(&traversalFSM, newItem, type, 0, JSONParseNumericType{ 0 });
			}
			else
			{
				traversalFSM.traversalPrev->type &= ~INTEGER_TYPE;
				traversalFSM.traversalPrev->type |= FLOAT_TYPE;
			}

			createNumberFSM.parsingNumber = true;

			break;
		}
		/*
		case 'e':
		{
			if (createNumberFSM.parsingNumber)
			{
				traversalFSM.traversalPrev->type &= ~INTEGER_TYPE;
				traversalFSM.traversalPrev->type |= FLOAT_TYPE;
			}
			break;
		}
		case 't':
		{
			break;
		}
		case 'f':
		{
			break;
		}
		case 'n':
		{
			break;
		}
		*/
		default:
		{
			if (isdigit((int)idiom))
			{
				if (!createNumberFSM.parsingNumber)
				{
					JSONToken* newItem = (JSONToken*)scratch->Allocate(sizeof(JSONToken), alignof(JSONToken));

					type = INTEGER_TYPE | VALUE;

					JSONParseAddNewItem(&traversalFSM, newItem, type, 0, JSONParseNumericType{ 0 });
				}

				createNumberFSM.parsingNumber = true;

				if (traversalFSM.traversalPrev->type & INTEGER_TYPE)
				{
					createNumberFSM.currentNumber = (createNumberFSM.currentNumber * 10) + (int64_t)(idiom - '0');
				}
				else if (traversalFSM.traversalPrev->type & FLOAT_TYPE)
				{
					createNumberFSM.currentFloat += (createNumberFSM.currentMultiplicand * (double)(idiom - '0'));

					createNumberFSM.currentMultiplicand /= 10.0;
				}
			}
			break;
		}
		}

		currPtr = (cursor->glbFile->filePointer - (cursor->fetchSize - cursor->fetchIter));
	}

	/*
	JSONToken* next = traversalFSM.head.next;
	
	while (next)
	{
		if (next->view.stringData)
			printf("text: %s\n", next->view.stringData);
		printf("hash: %u\n", next->hashCode);
		JSONParsePrintType(next->type);

		if (next->type & INTEGER_TYPE)
		{
			printf("ui : %lld\n", next->numericType.i);
		}
		else if (next->type & FLOAT_TYPE)
		{
			printf("float : %f\n", next->numericType.f);
		}

		printf("-----------\n");

		next = next->next;
	}
	*/

	*errorCode = cursorReadErr;
	
	return traversalFSM.head.next;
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
			case hash("scene"):
			{
				curr = ReadDefaultScene(curr, root);
				break;
			}
			case hash("scenes"):
			{
				curr = ReadScenes(curr, root);
				break;
			}
			case hash("nodes"):
			{
				curr = ReadNodes(curr, root);
				break;
			}
			case hash("meshes"):
			{
				curr = ReadMeshes(curr, root);
				break;
			}
			case hash("accessors"):
			{
				curr = ReadAccessors(curr, root);
				break;
			}
			case hash("bufferViews"):
			{
				curr = ReadBufferViews(curr, root);
				break;
			}
			case hash("buffers"):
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

int LoadGLBMeshes(GLBCursor* cursor, ModelData* outData, GLTFRoot* root, Allocator* scratch)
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

			needSeek = GLBCursorCheckIfInRange(cursor, root->glbBufferOffset + viewBufferOffset);

			if (needSeek)
			{
				GLBCursorSeek(cursor, root->glbBufferOffset + viewBufferOffset);
			}

			for (uint32_t vertComp = 0; vertComp < accessor->count; vertComp++)
			{
				char* outByte = byteAddressBuffer + (vertComp * vertexSize) + compByteOffset;

				GLBCursorRead(cursor, compSize, outByte);
			}
		}

		accessor = &root->accessors[mesh->indexAccesor];

		viewBuffer = root->binaryBufferLocationsPerView[accessor->bufferView];
		viewBufferLength = root->byteLength[accessor->bufferView];
		viewBufferOffset = root->byteOffset[accessor->bufferView];
		bufferViewTarget = root->bufferViewTargets[accessor->bufferView];

		byteAddressBuffer = (char*)outData->indices;

		needSeek = GLBCursorCheckIfInRange(cursor, root->glbBufferOffset + viewBufferOffset);

		if (needSeek)
		{
			GLBCursorSeek(cursor, root->glbBufferOffset + viewBufferOffset);
		}

		for (uint32_t indexComp = 0; indexComp < accessor->count; indexComp++)
		{
			GLBCursorRead(cursor, currOut->indexType, byteAddressBuffer + (indexComp * currOut->indexType));
		}
	}

	return 0;
}

int LoadGLBData(GLBCursor* cursor, GLTFRoot* root)
{
	root->glbBufferOffset = cursor->glbFile->filePointer - (cursor->fetchSize - cursor->fetchIter);

	return 0;
}

void JSONParseAddNewItem(JSONParseTraversalFSM* fsm, JSONToken* newItem, uint32_t type, uint32_t hash, JSONParseNumericType numeric)
{
	newItem->type = type;

	newItem->hashCode = hash;

	newItem->numericType = numeric;

	newItem->next = nullptr;

	newItem->prev = fsm->traversalPrev;

	fsm->traversalPrev->next = newItem;

	fsm->traversalPrev = newItem;
}

void JSONParseCreateNumber(JSONParseCreateNumberFSM* fsm, JSONToken* element)
{
	if (fsm->parsingNumber)
	{
		if (element->type & INTEGER_TYPE)
		{
			element->numericType.i = fsm->currentNumber;

			if (fsm->isNegative)
			{
				element->numericType.i *= -1;
			}
		}
		else if (element->type & FLOAT_TYPE)
		{
			element->numericType.f = (double)fsm->currentNumber + fsm->currentFloat;

			if (fsm->isNegative)
			{
				element->numericType.f *= -1.0;
			}
		}

		*fsm = {};
	}
}

#define MAX_CHECK_FOR_QUOTE 50

int JSONParseReadAndHashString(GLBCursor* cursor, uint32_t* hashCode, JSONStringView* strView)
{
	int strCounter = 0;

	int err = 0;

	char c = 0;

	int possibleQuoteIter = 0;

	do
	{
		err = GLBCursorRead(cursor, sizeof(char), &c);

		strView->text[strCounter] = c;
	} while (strView->text[strCounter++] != '\"' && !err && strCounter < JSON_MAX_STRING_INPUT-1);


	while (c != '\"' && possibleQuoteIter < MAX_CHECK_FOR_QUOTE && !err)
	{
		err = GLBCursorRead(cursor, sizeof(char), &c);
		possibleQuoteIter++;
	}

	if (err)
	{
		return -1;
	}

	strView->text[strCounter - 1] = '\0';

	*hashCode = hash(strView->text);

	strView->charLength = strCounter;

	return strCounter;
}

#define PRINT_TYPE_END_OR_CONT(type, mask) ((type) & ~(mask)) ? "| " : "\n"

void JSONParsePrintType(uint32_t type)
{
	if (type & START_OBJECT)		 printf("Start Object %s", PRINT_TYPE_END_OR_CONT(type, END_OBJECT - 1));
	if (type & END_OBJECT)			 printf("End Object %s", PRINT_TYPE_END_OR_CONT(type, START_OF_ARRAY - 1));
	if (type & START_OF_ARRAY)		 printf("Start Array %s", PRINT_TYPE_END_OR_CONT(type, END_OF_ARRAY - 1));
	if (type & END_OF_ARRAY)		 printf("End Array %s", PRINT_TYPE_END_OR_CONT(type, KEY - 1));
	if (type & KEY)					 printf("Key %s", PRINT_TYPE_END_OR_CONT(type, VALUE - 1));
	if (type & VALUE)				 printf("Value %s", PRINT_TYPE_END_OR_CONT(type, INTEGER_TYPE - 1));
	if (type & INTEGER_TYPE)		 printf("Integer\n");
	else if (type & FLOAT_TYPE)      printf("Float\n");
	else if (type & BOOLEAN_FALSE)   printf("False\n");
	else if (type & BOOLEAN_TRUE)    printf("True\n");
	else if (type & NULL_TYPE)       printf("Null\n");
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
								if (head->hashCode == hash("name"))
								{
									root->sceneNames[root->sceneCount] = &head->next->view;
									head = head->next;
								}
								else if (head->hashCode == hash("nodes"))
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
								if (head->hashCode == hash("name"))
								{
									root->nodeNames[root->nodesCount] = &head->next->view;
									head = head->next;
								}
								else if (head->hashCode == hash("mesh"))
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
								if (head->hashCode == hash("primitives"))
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
															if (head->hashCode == hash("attributes"))
															{
																head = head->next;

																if (head && (head->type & START_OBJECT))
																{
																	head = head->next;

																	while (head && !(head->type & END_OBJECT))
																	{
																		if (head->type & KEY)
																		{
																			if (head->hashCode == hash("POSITION"))
																			{
																				currMesh->inputUsages[currMesh->attributeCount] = VertexUsage::POSITION;
																			}
																			else if (head->hashCode == hash("NORMAL"))
																			{
																				currMesh->inputUsages[currMesh->attributeCount] = VertexUsage::NORMAL;
																			}
																			else if (head->hashCode == hash("TEXCOORD_0"))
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
															else if (head->hashCode == hash("indices"))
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
							case hash("bufferView"):
							{
								root->accessors[currAccessor].bufferView = head->next->numericType.i;
								head = head->next;
								break;
							}
							case hash("componentType"):
							{
								root->accessors[currAccessor].componentFormatStride = head->next->numericType.i;
								head = head->next;
								break;
							}
							case hash("count"):
							{
								root->accessors[currAccessor].count = head->next->numericType.i;
								head = head->next;
								break;
							}
							case hash("type"):
							{
								head = head->next;
								switch (head->hashCode)
								{
								case hash("VEC3"):
								{
									root->accessors[currAccessor].format = ComponentFormatType::R32G32B32_SFLOAT;
									break;
								}
								case hash("VEC2"):
								{
									root->accessors[currAccessor].format = ComponentFormatType::R32G32_SFLOAT;
									break;
								}
								case hash("SCALAR"):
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
							case hash("max"):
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
							case hash("min"):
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
							case hash("buffer"):
							{
								root->binaryBufferLocationsPerView[currBufferView] = head->next->numericType.i;
								head = head->next;
								break;
							}
							case hash("byteLength"):
							{
								root->byteLength[currBufferView] = head->next->numericType.i;
								head = head->next;
								break;
							}
							case hash("byteOffset"):
							{
								root->byteOffset[currBufferView] = head->next->numericType.i;
								head = head->next;
								break;
							}
							case hash("target"):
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
							if (head->hashCode == hash("byteLength"))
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

int GLBCursorRead(GLBCursor* cursor, uint32_t cursorReadSize, char* buffer)
{
	uint32_t currentHead = 0;

	if (cursorReadSize > sizeof(cursor->fetchedData))
	{
		return -1;
	}

	if (cursor->fetchIter < cursor->fetchSize)
	{
		uint32_t currentReadSize = (cursorReadSize <= cursor->fetchSize - cursor->fetchIter) ? cursorReadSize : cursor->fetchSize - cursor->fetchIter;

		memcpy(buffer + currentHead, &cursor->fetchedData[cursor->fetchIter], currentReadSize);

		cursorReadSize -= currentReadSize;

		cursor->fetchIter += currentReadSize;

		currentHead += currentReadSize;
	}

	if ((cursor->fetchIter + cursorReadSize) > cursor->fetchSize)
	{
		int64_t readSize = OSReadFile(cursor->glbFile, sizeof(cursor->fetchedData), cursor->fetchedData);

		if (readSize <= 0)
		{
			return -1;
		}

		cursor->fetchIter = 0;
		cursor->fetchSize = readSize;
	}

	if (cursorReadSize)
	{
		uint32_t currentReadSize = (cursorReadSize <= cursor->fetchSize - cursor->fetchIter) ? cursorReadSize : cursor->fetchSize - cursor->fetchIter;

		memcpy(buffer + currentHead, &cursor->fetchedData[cursor->fetchIter], currentReadSize);

		cursor->fetchIter += currentReadSize;
	}

	return 0;
}

int GLBCursorSeek(GLBCursor* cursor, uint64_t cursorSeekPosition)
{
	int retCode = OSSeekFile(cursor->glbFile, cursorSeekPosition, BEGIN);

	if (retCode)
	{
		return -1;
	}

	cursor->fetchSize = 0;
	cursor->fetchIter = 0;

	return 0;
}

int GLBCursorCheckIfInRange(GLBCursor* cursor, uint64_t position)
{
	uint64_t currentBegin = cursor->glbFile->filePointer - (cursor->fetchSize - cursor->fetchIter);

	if (currentBegin > position || position >= cursor->glbFile->filePointer)
	{
		return -1;
	}
	else if (currentBegin < position)
	{
		cursor->fetchIter += (position - currentBegin);
	}

	return 0;
}