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

struct JSONStringView
{
	char text[160];
	int charLength;
};

enum GLTFNodeType
{
	MESH = 1,
};

#define MAX_VERTEX_ATTRIBUTES 8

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
	VertexUsage inputUsages[MAX_VERTEX_ATTRIBUTES];
	int accesors[MAX_VERTEX_ATTRIBUTES];
	int attributeCount; 
	int indexType;
	int indexAccesor;
	uint32_t vertexCount;
	uint32_t indexCount;
};

#define MAX_GLTF_SCENES 4
#define MAX_GLTF_SCENE_NODES 4
#define MAX_GLTF_MESHES 4
#define MAX_ACCESSORS 16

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

static int GLBCursorReadString(GLBCursor* cursor, unsigned long* hashCode);
static int GLBCursorRead(GLBCursor* cursor, uint32_t cursorReadSize, char* buffer);
static int ParseGLBJSON(GLBCursor* cursor, uint32_t chunkSize, GLTFRoot* root, ModelData* modelData);
static int ParseGLBBinary(GLBCursor* cursor, uint32_t chunkSize, ModelData* modelData);
static int ReadGLBScenes(GLBCursor* cursor, GLTFRoot* root);
static int ReadStringValue(GLBCursor* cursor, JSONStringView* stringView);
static int ReadArrayValue(GLBCursor* cursor, int* arrayValues, int max);
static int ReadGLBNodes(GLBCursor* cursor, GLTFRoot* root);
static int ReadGLBMeshes(GLBCursor* cursor, uint32_t chunkEnd, GLTFRoot* root);
static uint32_t ReadGLBUInt(GLBCursor* cursor);

int LoadGLBModel(StringView fileName, Allocator* scratchAllocator, ModelData* modelData)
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
			returnCode = ParseGLBJSON(&cursor, currentHeader.chunkLength, &root, modelData);
			break;
		case GLB_BINARY_CHUNK:
			returnCode = ParseGLBBinary(&cursor, currentHeader.chunkLength, modelData);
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

int GLBCursorRead(GLBCursor* cursor, uint32_t cursorReadSize, char* buffer)
{
	if (cursor->fetchIter < cursor->fetchSize)
	{
		uint32_t currentReadSize = (cursorReadSize <= cursor->fetchSize - cursor->fetchIter) ? cursorReadSize : cursor->fetchSize - cursor->fetchIter;

		memcpy(buffer, &cursor->fetchedData[cursor->fetchIter], currentReadSize);

		cursorReadSize -= currentReadSize;

		cursor->fetchIter += currentReadSize;
	}

	if ((cursor->fetchIter + cursorReadSize)  > cursor->fetchSize)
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

		memcpy(buffer, &cursor->fetchedData[cursor->fetchIter], currentReadSize);

		cursor->fetchIter += currentReadSize;
	}

	return 0;
}

int ParseGLBJSON(GLBCursor* cursor, uint32_t chunkSize, GLTFRoot* root, ModelData* modelData)
{
	int bracesCounter = 0;
	int arrayCounter = 0;
	int hierarchyDescent = 0;

	int cursorReadErr = 0;

	unsigned long hashcode = 0;

	uint32_t start = cursor->glbFile->filePointer - (cursor->fetchSize - cursor->fetchIter);

	while (((start + chunkSize)-1) >= (cursor->glbFile->filePointer - (cursor->fetchSize - cursor->fetchIter)))
	{
		char openingBracket = 0;

		cursorReadErr = GLBCursorRead(cursor, sizeof(char), &openingBracket);

		if (cursorReadErr < 0)
		{
			break;
		}

		switch (openingBracket)
		{
		case '{':
		{
			bracesCounter++;
			hierarchyDescent++;
			break;
		}
		case '}':
		{
			bracesCounter--;
			hierarchyDescent--;
			break;
		}
		case ':':
		{
			break;
		}
		case ',':
		{
			break;
		}
		case '[':
		{
			arrayCounter++;

			break;
		}
		case ']':
		{
			arrayCounter--;

			break;
		}
		case '\"':
		{
			GLBCursorReadString(cursor, &hashcode);

			break;
		}
		default:
			break;
		}

		if (hashcode == hash("scenes"))
		{
			cursor->fetchIter += 2;

			ReadGLBScenes(cursor, root);
		}
		else if (hashcode == hash("nodes"))
		{
			cursor->fetchIter += 2;

		    ReadGLBNodes(cursor, root);
		}
		else if (hashcode == hash("meshes"))
		{
			cursor->fetchIter += 2;

			ReadGLBMeshes(cursor, (start + chunkSize), root);
		}

		hashcode = 0;
	}

	return cursorReadErr;
}

int GLBCursorReadString(GLBCursor* cursor, unsigned long* hashCode)
{
	char str[160]{};

	int strCounter = 0;

	int err = 0;

	do
	{
		err = GLBCursorRead(cursor, sizeof(char), &str[strCounter]);
	} 
	while (str[strCounter++] != '\"' && err == 0);

	if (err)
	{
		return -1;
	}

	str[strCounter - 1] = '\0';

	*hashCode = hash(str);

	printf("%s\n", str);

	return strCounter;
}

int ParseGLBBinary(GLBCursor* cursor, uint32_t chunkSize, ModelData* modelData)
{
	return 0;
}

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
			
			GLBCursorReadString(cursor, &hashcode);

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

			GLBCursorReadString(cursor, &hashcode);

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

			GLBCursorReadString(cursor, &hashcode);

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

				GLBCursorReadString(cursor, &typeHash);
	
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

uint32_t ReadGLBUInt(GLBCursor* cursor)
{
	int err = 0;

	uint32_t currentNumber = 0;

	while (err == 0)
	{
		char idiom;

		err = GLBCursorRead(cursor, sizeof(char), &idiom);

		if (isdigit((int)idiom))
		{
			currentNumber = (currentNumber * 10) + (int)(idiom - '0');
		}
		else
		{
			break;
		}
	}

	return currentNumber;
}