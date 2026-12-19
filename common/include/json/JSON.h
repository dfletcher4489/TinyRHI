#pragma once

#include "allocator/AppAllocator.h"
#include "StringUtils.h"

#include "OSFile.h"

#include <cmath>

#include <limits.h>
#include <float.h>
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
	bool boolean;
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

enum IteratorType
{
	IS_OBJECT = 1,
	IS_ARRAY = 2,
	IS_KEY = 3,
	IS_NULL = 4
};

#define CHECK_JSON_FLOAT(val) ((((val) >= 0.0) && ((val) <= minAbsRange)) || \
									(((val) >= maxAbsRange) && ((val) <= DBL_MAX)) || \
									(((val) >= -minAbsRange) && ((val) <= 0.0)) || \
									(((val) <= -maxAbsRange) && ((val) >= DBL_MIN))) || \
									std::isnan(val)	

struct JSONIterator
{
	JSONObject* head;
	JSONObject* current;
	int headChildCount;
	int currentChildId;
	uint8_t isArrayOrObject;

	static JSONIterator CreateJSONIterator(JSONObject* _head);

	JSONIterator CreateJSONIteratorChild() const;
	JSONIterator CreateJSONIteratorArrayChild() const;
	JSONIterator CreateJSONIteratorObjectChild() const;

	bool AdvanceIterator();

	uint64_t GetIntegerType() const;
	double GetFloatType() const;
	double GetFloatType(double minAbsRange, double maxAbsRange) const;
	StringView* GetStringViewType() const;

	uint32_t GetCurrentHashCode() const;
	uint32_t GetCurrentFirstChildHashCode() const;
};

JSONToken* JSONParseFile(FileCursor* cursor, uint32_t jsonSize, Allocator* scratch, int* errorCode);
JSONObject* JSONFromTokenToObjects(JSONToken* tokenHead, Allocator* scratch, int* errorCode, int stackDepth);

int FileCursorRead(FileCursor* cursor, uint32_t cursorReadSize, char* buffer);
int FileCursorSeek(FileCursor* cursor, uint64_t cursorSeekPosition);
int FileCursorCheckIfInRange(FileCursor* cursor, uint64_t position);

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