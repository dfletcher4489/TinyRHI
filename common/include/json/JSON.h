#pragma once

#include "allocator/AppAllocator.h"
#include "StringUtils.h"

#include "OSFile.h"

#include <stdint.h>

#define JSON_MAX_STRING_INPUT 260

struct FileCursor
{
	char fetchedData[512];
	OSFileHandle* file;
	int fetchIter;
	int fetchSize;
};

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

#define JSON_OBJECT_IS_OBJECT(val) ((val) |= (1u<<31u))
#define JSON_OBJECT_IS_ARRAY(val) ((val) |= (1u<<30u))
#define GET_JSON_OBJECT_IS_OBJECT(val) (((val) & (1u<<31u)) >> 31u)
#define GET_JSON_OBJECT_IS_ARRAY(val) (((val) & (1u<<30u)) >> 30u)
#define GET_JSON_OBJECT_CHILD_COUNT(val) ((val) & ~(3u<<30u))

struct JSONObject
{
	uint32_t childrenCountJSONType;
	uint32_t hashCode;
	StringView view;
	JSONParseNumericType numericType;
	JSONObject* children;
	JSONObject* nextSibling;
};

static constexpr uint32_t jsonhash(const char* str)
{
	uint32_t hash = 5381;
	int c;

	while (c = *str++) {
		if (((c - 'A') >= 0 && (c - 'Z') <= 0) || ((c - 'a') >= 0 && (c - 'z') <= 0) || ((c - '0') >= 0 && (c - '9') <= 0))
			hash = ((hash << 5) + hash) + c; /* hash * 33 + c */
	}

	return hash;
}

JSONToken* JSONParseFile(FileCursor* cursor, uint32_t jsonSize, Allocator* scratch, int* errorCode);
JSONObject* JSONFromTokenToObjects(JSONToken* tokenHead, Allocator* scratch, int* errorCode, int stackDepth);

int FileCursorRead(FileCursor* cursor, uint32_t cursorReadSize, char* buffer);
int FileCursorSeek(FileCursor* cursor, uint64_t cursorSeekPosition);
int FileCursorCheckIfInRange(FileCursor* cursor, uint64_t position);