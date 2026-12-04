#include "ModelLoader.h"

#include "CommonRenderTypes.h"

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

#define JSON_MAX_STRING_INPUT 256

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
};

struct JSONStringView
{
	char text[JSON_MAX_STRING_INPUT];
	int charLength;
};

union JSONParseNumericType
{
	double f;
	int32_t i;
};

struct JSONParseItem
{
	uint32_t type;
	uint32_t hashCode;
	StringView view;
	JSONParseNumericType numericType;
	JSONParseItem* prev;
	JSONParseItem* next;
};

struct JSONParseCreateNumberFSM
{
	bool parsingNumber = false;
	int32_t currentNumber = 0;
	double currentMultiplicand = 0.1;
	double currentFloat = 0.0;
	bool isNegative = false;
};

struct JSONParseTraversalFSM
{
	JSONParseItem head{};
	JSONParseItem* currValPrev = &head;
	JSONParseItem** currValPrevNext = &head.next;
};

#define MAX_GLTF_SCENES 4
#define MAX_GLTF_SCENE_NODES 4
#define MAX_GLTF_MESHES 4
#define MAX_ACCESSORS 16
#define MAX_GLTF_VERTEX_ATTRIBUTES 8

enum GLTFNodeType
{
	MESH = 1,
};

struct GLTFBufferView
{
	uint32_t byteLength;
	uint32_t byteOffsetInGLBFile;
};

struct GLTFAccessorData
{
	ComponentFormatType format;
	uint32_t count;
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
	JSONStringView sceneNames[MAX_GLTF_SCENES];
	int sceneNodes[MAX_GLTF_SCENES][MAX_GLTF_SCENE_NODES];
	JSONStringView nodeNames[MAX_GLTF_SCENE_NODES];
	GLTFNodeType nodeType[MAX_GLTF_SCENE_NODES];
	GLTFMesh meshes[MAX_GLTF_MESHES];
	uint32_t byteLength[MAX_ACCESSORS];
	uint32_t byteOffsetInGLBFile[MAX_ACCESSORS];
	GLTFAccessorData accessors[MAX_ACCESSORS];
};

static constexpr unsigned long hash(const char* str)
{
	unsigned long hash = 5381;
	int c;

	while (c = *str++) {
		if (((c - 'A') >= 0 && (c - 'Z') <= 0) || ((c - 'a') >= 0 && (c - 'z') <= 0) || ((c - '0') >= 0 && (c - '9') <= 0))
			hash = ((hash << 5) + hash) + c; /* hash * 33 + c */
	}

	return hash;
}

static int JSONParseReadAndHashString(GLBCursor* cursor, unsigned long* hashCode, JSONStringView* strView);
static int GLBCursorRead(GLBCursor* cursor, uint32_t cursorReadSize, char* buffer);
static int JSONParseGLB(GLBCursor* cursor, uint32_t chunkSize, Allocator* scratch);
static void JSONParseCreateNumber(JSONParseCreateNumberFSM* fsm, JSONParseItem* element);
static void JSONParseAddNewItem(JSONParseTraversalFSM* fsm, JSONParseItem* newItem, uint32_t type);
static void JSONParsePrintType(uint32_t type);

static int BinaryParseGLB(GLBCursor* cursor, uint32_t chunkSize, Allocator* scratch);
static int ReadGLBScenes(GLBCursor* cursor, GLTFRoot* root);
static int ReadStringValue(GLBCursor* cursor, JSONStringView* stringView);
static int ReadArrayValue(GLBCursor* cursor, int* arrayValues, int max);
static int ReadGLBNodes(GLBCursor* cursor, GLTFRoot* root);
static int ReadGLBMeshes(GLBCursor* cursor, uint32_t chunkEnd, GLTFRoot* root);

int LoadGLBModel(StringView fileName, Allocator* scratchAllocator, ModelData** modelData)
{
	int returnCode = -1;

	uint64_t binaryCount = 0;

	GLBChunkHeader currentHeader{};

	GLBHeader header{};

	GLTFRoot root{};

	OSFileHandle handle{};

	int fileRet = OSOpenFile(fileName.stringData, fileName.charCount, READ, &handle);

	if (OS_FILE_SUCCESS != fileRet)
	{
		return -1;
	}

	GLBCursor cursor;

	cursor.glbFile = &handle;
	cursor.fetchIter = 0;
	cursor.fetchSize = 0;

	int readSize = GLBCursorRead(&cursor, sizeof(GLBHeader), (char*)&header);

	if (readSize < 0 || header.magic != GLB_MAGIC)
	{
		goto cleanup;
	}

	binaryCount = header.length - 12;

	while (binaryCount)
	{
		readSize = GLBCursorRead(&cursor, sizeof(GLBChunkHeader), (char*)&currentHeader);

		if (readSize < 0 || !currentHeader.chunkLength)
		{
			goto cleanup;
		}

		binaryCount -= sizeof(GLBChunkHeader);

		switch (currentHeader.chunkType)
		{
		case GLB_JSON_CHUNK:
			returnCode = JSONParseGLB(&cursor, currentHeader.chunkLength, scratchAllocator);
			break;
		case GLB_BINARY_CHUNK:
			returnCode = BinaryParseGLB(&cursor, currentHeader.chunkLength, scratchAllocator);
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

cleanup:
	OSCloseFile(&handle);

	return returnCode;
}



int JSONParseGLB(GLBCursor* cursor, uint32_t chunkSize, Allocator* scratch)
{
	int cursorReadErr = 0;

	uint32_t start = cursor->glbFile->filePointer - (cursor->fetchSize - cursor->fetchIter);

	uint32_t currPtr = start;

	uint32_t type = 0;

	unsigned long hashcode = 0;

	JSONParseCreateNumberFSM createNumberFSM{};

	JSONParseTraversalFSM traversalFSM{};

	JSONStringView view{};

	while (((start + chunkSize)-1) >= currPtr)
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
			JSONParseItem* newItem = (JSONParseItem*)scratch->Allocate(sizeof(JSONParseItem), alignof(JSONParseItem));

			type = START_OBJECT;

			if (traversalFSM.currValPrev->type & KEY)
			{
				type |= VALUE;
			}

			JSONParseAddNewItem(&traversalFSM, newItem, type);

			break;
		}
		case '}':
		{
			JSONParseCreateNumber(&createNumberFSM, traversalFSM.currValPrev);

			JSONParseItem* newItem = (JSONParseItem*)scratch->Allocate(sizeof(JSONParseItem), alignof(JSONParseItem));

			type = END_OBJECT;

			JSONParseAddNewItem(&traversalFSM, newItem, type);

			break;
		}
		case ':':
		{
			traversalFSM.currValPrev->type |= KEY;
			traversalFSM.currValPrev->type &= ~VALUE;
			break;
		}
		case ',':
		{
			JSONParseCreateNumber(&createNumberFSM, traversalFSM.currValPrev);
			break;
		}
		case '[':
		{
			JSONParseItem* newItem = (JSONParseItem*)scratch->Allocate(sizeof(JSONParseItem), alignof(JSONParseItem));

			type = START_OF_ARRAY;

			if (traversalFSM.currValPrev->prev && traversalFSM.currValPrev->prev->type & KEY)
			{
				type |= VALUE;
			}

			JSONParseAddNewItem(&traversalFSM, newItem, type);

			break;
		}
		case ']':
		{
			JSONParseCreateNumber(&createNumberFSM, traversalFSM.currValPrev);

			JSONParseItem* newItem = (JSONParseItem*)scratch->Allocate(sizeof(JSONParseItem), alignof(JSONParseItem));

			type = END_OF_ARRAY;

			JSONParseAddNewItem(&traversalFSM, newItem, type);

			break;
		}
		case '\"':
		{
		
			JSONParseReadAndHashString(cursor, &hashcode, &view);

			JSONParseItem* newItem = (JSONParseItem*)scratch->Allocate(sizeof(JSONParseItem), alignof(JSONParseItem));

			newItem->hashCode = hashcode;

			type = VALUE;

			char* strData = (char*)scratch->Allocate(sizeof(char) * view.charLength + 1);

			memcpy(strData, view.text, view.charLength + 1);

			newItem->view.charCount = view.charLength;
			newItem->view.stringData = strData;

			JSONParseAddNewItem(&traversalFSM, newItem, type);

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
				JSONParseItem* newItem = (JSONParseItem*)scratch->Allocate(sizeof(JSONParseItem), alignof(JSONParseItem));

				newItem->numericType.f = 0.0;

				type = FLOAT_TYPE | VALUE;

				JSONParseAddNewItem(&traversalFSM, newItem, type);
			}
			else
			{
				traversalFSM.currValPrev->type &= ~INTEGER_TYPE;
				traversalFSM.currValPrev->type |= FLOAT_TYPE;
			}

			createNumberFSM.parsingNumber = true;

			break;
		}
		default:
		{
			if (isdigit((int)idiom))
			{
				if (!createNumberFSM.parsingNumber)
				{
					JSONParseItem* newItem = (JSONParseItem*)scratch->Allocate(sizeof(JSONParseItem), alignof(JSONParseItem));

					type = INTEGER_TYPE | VALUE;

					JSONParseAddNewItem(&traversalFSM, newItem, type);

					newItem->numericType.f = 0.0;
				}

				createNumberFSM.parsingNumber = true;

				if (traversalFSM.currValPrev->type & INTEGER_TYPE)
				{
					createNumberFSM.currentNumber = (createNumberFSM.currentNumber * 10) + (int32_t)(idiom - '0');
				}
				else if (traversalFSM.currValPrev->type & FLOAT_TYPE)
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

	JSONParseItem* next = traversalFSM.head.next;
	
	while (next)
	{
		if (next->view.stringData)
			printf("text: %s\n", next->view.stringData);
		printf("hash: %u\n", next->hashCode);
		JSONParsePrintType(next->type);

		if (next->type & INTEGER_TYPE)
		{
			printf("ui : %d\n", next->numericType.i);
		}
		else if (next->type & FLOAT_TYPE)
		{
			printf("float : %f\n", next->numericType.f);
		}

		printf("-----------\n");

		next = next->next;
	}
	
	return cursorReadErr;
}

int BinaryParseGLB(GLBCursor* cursor, uint32_t chunkSize, Allocator* scratch)
{
	return 0;
}
/*
int ReadGLBScenes(GLBCursor* cursor, GLTFRoot* root)
{
	char openArrayForParsingState = 1;
	int err = 0;
	int currentScene = 0;
	while (openArrayForParsingState && err == 0)
	{
		char idiom;

		err = GLBCursorRead(cursor, sizeof(char), &idiom);

		if (err < 0)
		{
			return -1;
		}

		switch (idiom)
		{
		case '}':
		{
			currentScene++;
			break;
		}
		case ']':
		{
			openArrayForParsingState = 0;
			break;
		}
		case '\"':
		{
			unsigned long hashcode = 0;
			
			JSONParseReadAndHashString(cursor, &hashcode);

			if (hashcode == hash("name"))
			{
				cursor->fetchIter++;

				ReadStringValue(cursor, &root->sceneNames[currentScene]);
			}
			else if (hashcode == hash("nodes"))
			{
				cursor->fetchIter++;

				ReadArrayValue(cursor, root->sceneNodes[currentScene], MAX_GLTF_SCENE_NODES);
			}
			

			break;
		}
		default:
			break;
		}
	}

	root->sceneCount = currentScene;

	return 0;
}

int ReadArrayValue(GLBCursor* cursor, int* arrayValues, int max)
{
	char openArrayForParsingState = 1;
	int err = 0;
	int currentArrayElement = 0;
	int currentNumber = 0;
	while (openArrayForParsingState)
	{
		char idiom;

		err = GLBCursorRead(cursor, sizeof(char), &idiom);

		if (err < 0)
		{
			return -1;
		}

		switch (idiom)
		{
		case ',':
		{
			if (currentArrayElement < max)
			{
				arrayValues[currentArrayElement] = currentNumber;
				currentArrayElement++;
			}
			currentNumber = 0;
			break;
		}
		case ']':
		{
			openArrayForParsingState = 0;
			break;
		}
		default:
			if (isdigit((int)idiom))
			{
				currentNumber = (currentNumber * 10) + (int)(idiom - '0');
			}
			break;
		}
	}

	return 0;
}

int ReadStringValue(GLBCursor* cursor, JSONStringView* stringView)
{
	int strCounter = 0;

	int err = 0;

	err = GLBCursorRead(cursor, sizeof(char), &stringView->text[strCounter]);

	if (stringView->text[strCounter] != '\"' || err != 0)
	{
		return -1;
	}

	do
	{
		err = GLBCursorRead(cursor, sizeof(char), &stringView->text[strCounter]);
	} 
	while (stringView->text[strCounter++] != '\"' && err == 0);

	if (err)
	{
		return -1;
	}

	stringView->charLength = strCounter - 1;

	return strCounter+1;
}

int ReadGLBNodes(GLBCursor* cursor, GLTFRoot* root)
{
	char openArrayForParsingState = 1;
	int err = 0;
	int currentNode = 0;
	while (openArrayForParsingState && err == 0)
	{
		char idiom;

		err = GLBCursorRead(cursor, sizeof(char), &idiom);

		if (err < 0)
		{
			break;
		}

		switch (idiom)
		{
		case '}':
		{
			currentNode++;
			break;
		}
		case ']':
		{
			openArrayForParsingState = 0;
			break;
		}
		case '\"':
		{
			unsigned long hashcode = 0;

			JSONParseReadAndHashString(cursor, &hashcode);

			if (hashcode == hash("mesh"))
			{
				root->nodeType[currentNode] = MESH;
			}
			else if (hashcode == hash("name"))
			{
				cursor->fetchIter++;

				ReadStringValue(cursor, &root->nodeNames[currentNode]);
			}

			break;
		}
		default:
			break;
		}
	}

	root->nodesCount = currentNode;

	return 0;
}

int ReadGLBMeshes(GLBCursor* cursor, uint32_t chunkEnd, GLTFRoot* root)
{
	int err = 0;
	int currentMesh = 0;
	int currentAttribute = 0;
	int currentAccesor = 0;
	int currentByteLen = 0;
	int currentByteOff = 0;
	while ((chunkEnd-1) >= (cursor->glbFile->filePointer - (cursor->fetchSize - cursor->fetchIter)) && err == 0)
	{
		char idiom;

		err = GLBCursorRead(cursor, sizeof(char), &idiom);

		if (err < 0)
		{
			return -1;
		}

		switch (idiom)
		{
		case '\"':
		{
			unsigned long hashcode = 0;

			JSONParseReadAndHashString(cursor, &hashcode);

			if (hashcode == hash("POSITION"))
			{
				root->meshes[currentMesh].inputUsages[root->meshes[currentMesh].attributeCount] = VertexUsage::POSITION;
				cursor->fetchIter++;
				root->meshes[currentMesh].accesors[root->meshes[currentMesh].attributeCount++] = ReadGLBUInt(cursor);
			}
			else if (hashcode == hash("NORMAL"))
			{
				root->meshes[currentMesh].inputUsages[root->meshes[currentMesh].attributeCount] = VertexUsage::NORMAL;
				cursor->fetchIter++;
				root->meshes[currentMesh].accesors[root->meshes[currentMesh].attributeCount++] = ReadGLBUInt(cursor);
			}
			else if (hashcode == hash("TEXCOORD_0"))
			{
				root->meshes[currentMesh].inputUsages[root->meshes[currentMesh].attributeCount] = VertexUsage::TEX0;
				cursor->fetchIter++;
				root->meshes[currentMesh].accesors[root->meshes[currentMesh].attributeCount++] = ReadGLBUInt(cursor);
			}
			else if (hashcode == hash("indices"))
			{
				cursor->fetchIter++;
				root->meshes[currentMesh].indexAccesor = ReadGLBUInt(cursor);
			}
			else if (hashcode == hash("bufferView"))
			{
				cursor->fetchIter++;

				currentAccesor = ReadGLBUInt(cursor);
			}
			else if (hashcode == hash("count"))
			{
				cursor->fetchIter++;

				uint32_t count = ReadGLBUInt(cursor);

				root->accessors[currentAccesor].count = count;
			}
			else if (hashcode == hash("type"))
			{
				cursor->fetchIter+=2;

				unsigned long typeHash = 0;

				JSONParseReadAndHashString(cursor, &typeHash);
	
				switch (typeHash)
				{
				case hash("VEC3"):
					root->accessors[currentAccesor].format = ComponentFormatType::R32G32B32_SFLOAT;
					break;
				case hash("VEC2"):
					root->accessors[currentAccesor].format = ComponentFormatType::R32G32_SFLOAT;
					break;
				case hash("SCALAR"):
					root->accessors[currentAccesor].format = ComponentFormatType::R32_UINT;
					break;
				default:
					break;
				}
			}
			else if (hashcode == hash("byteLength"))
			{
				cursor->fetchIter++;
				root->byteLength[currentByteLen++] = ReadGLBUInt(cursor);
			}
			else if (hashcode == hash("byteOffset"))
			{
				cursor->fetchIter++;
				root->byteLength[currentByteOff++] = ReadGLBUInt(cursor);
			}
			break;
		}
		default:
			break;
		}
	}

	root->meshCount = currentMesh+1;

	return 0;
}
*/

void JSONParseAddNewItem(JSONParseTraversalFSM* fsm, JSONParseItem* newItem, uint32_t type)
{
	newItem->type = type;

	*(fsm->currValPrevNext) = newItem;

	newItem->prev = fsm->currValPrev;

	fsm->currValPrev = newItem;

	fsm->currValPrevNext = &newItem->next;
}

void JSONParseCreateNumber(JSONParseCreateNumberFSM* fsm, JSONParseItem* element)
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
		else
		{
			element->numericType.f = (double)fsm->currentNumber + fsm->currentFloat;

			if (fsm->isNegative)
			{
				element->numericType.f *= -1.0;
			}
		}
	}

	*fsm = {};
}

void JSONParsePrintType(uint32_t type)
{
	if (type & START_OBJECT) printf("Start Object %s", (type & ~(END_OBJECT-1)) ? "| " : "\n");
	if (type & END_OBJECT) printf("End Object %s", (type & ~(START_OF_ARRAY-1)) ? "| " : "\n");
	if (type & START_OF_ARRAY) printf("Start Array %s", (type & ~(END_OF_ARRAY-1)) ? "| " : "\n");
	if (type & END_OF_ARRAY) printf("End Array %s", (type & ~(KEY-1)) ? "| " : "\n");
	if (type & KEY) printf("Key %s", (type & ~(VALUE-1)) ? "| " : "\n");
	if (type & VALUE) printf("Value %s", (type & ~(INTEGER_TYPE-1)) ? "| " : "\n");
	if (type & INTEGER_TYPE) printf("Integer\n");
	if (type & FLOAT_TYPE) printf("Float\n");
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

int JSONParseReadAndHashString(GLBCursor* cursor, unsigned long* hashCode, JSONStringView* strView)
{
	int strCounter = 0;

	int err = 0;

	do
	{
		err = GLBCursorRead(cursor, sizeof(char), &strView->text[strCounter]);
	} 
	while (strView->text[strCounter++] != '\"' && err == 0);

	if (err)
	{
		return -1;
	}

	strView->text[strCounter - 1] = '\0';

	*hashCode = hash(strView->text);

	strView->charLength = strCounter;

	return strCounter;
}