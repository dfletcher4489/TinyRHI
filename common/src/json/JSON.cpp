#include "json/JSON.h"

#include <ctype.h>
#include <stdio.h>

struct JSONParseCreateNumberFSM
{
	int64_t currentNumber = 0;
	double currentMultiplicand = 0.1;
	double currentFloat = 0.0;
	uint32_t exponent = 0;
	bool parsingNumber = false;
	bool isNegative = false;
	bool parsingExponent = false;
	bool isNegativeExponent = false;
};

struct JSONParseTrueFalseNullFSM
{
	char scratchString[7]{};
	uint8_t scratchCount = 0;
};

struct JSONParseTraversalFSM
{
	JSONToken head{};
	JSONToken* traversalPrev = &head;
};

struct JSONFrame
{
	JSONObject* head;
	JSONObject** nextPtr;
	int childCount = 0;
	bool isArray = false;
	bool isKey = false;
	bool isObject = false;
};

static int JSONParseReadAndHashString(FileCursor* cursor, uint32_t* hashCode, JSONStringView* strView);
static void JSONParseCreateNumber(JSONParseCreateNumberFSM* fsm, JSONToken* element);
static void JSONParseAddNewItem(JSONParseTraversalFSM* fsm, JSONToken* newItem, uint32_t type, uint32_t hash, JSONParseNumericType numeric);
static void JSONParsePrintType(uint32_t type);
static void JSONPushScratchString(JSONParseTrueFalseNullFSM* fsm, char c);
static void JSONParseCreateBooleanNull(JSONParseTrueFalseNullFSM* fsm, JSONToken* element);
static void JSONDumpTokens(JSONToken* tokenHead);
static void AppendToStack(JSONFrame* stack, int stackPtr, JSONObject* obj);
static void PopConditionalKeyFromFrameStack(JSONFrame* stack, int& stackPtr);
static void PopConditionalArrayFromFrameStack(JSONFrame* stack, int& stackPtr);
static void PopFromFrameStack(JSONFrame* stack, int& stackPtr);
static void PushOnFrameStack(JSONFrame* stack, int& stackPtr, JSONObject* obj, bool isArray, bool isKey, bool isObject);
static JSONObject* AllocateEmptyJSONObject(Allocator* scratch);

JSONToken* JSONParseFile(FileCursor* cursor, uint32_t jsonSize, Allocator* scratch, int* errorCode)
{
	int cursorReadErr = 0;

	uint32_t start = cursor->file->filePointer - (cursor->fetchSize - cursor->fetchIter);

	uint32_t currPtr = start;

	uint32_t end = (start + jsonSize) - 1;

	uint32_t type = 0;

	uint32_t hashcode = 0;

	JSONParseCreateNumberFSM createNumberFSM{};

	JSONParseTraversalFSM traversalFSM{};

	JSONStringView view{};

	JSONParseTrueFalseNullFSM booleanNullFSM{};

	while (end >= currPtr)
	{
		char idiom = 0;

		cursorReadErr = FileCursorRead(cursor, sizeof(char), &idiom);

		if (cursorReadErr < 0)
		{
			break;
		}

		switch (idiom)
		{
		case '{':
		{
			JSONToken* newItem = (JSONToken*)scratch->CAllocate(sizeof(JSONToken), alignof(JSONToken));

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

			JSONParseCreateBooleanNull(&booleanNullFSM, traversalFSM.traversalPrev);

			JSONToken* newItem = (JSONToken*)scratch->CAllocate(sizeof(JSONToken), alignof(JSONToken));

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
			JSONParseCreateBooleanNull(&booleanNullFSM, traversalFSM.traversalPrev);
			break;
		}
		case '[':
		{
			JSONToken* newItem = (JSONToken*)scratch->CAllocate(sizeof(JSONToken), alignof(JSONToken));

			type = START_OF_ARRAY | VALUE;

			JSONParseAddNewItem(&traversalFSM, newItem, type, 0, JSONParseNumericType{ 0 });

			break;
		}
		case ']':
		{
			JSONParseCreateNumber(&createNumberFSM, traversalFSM.traversalPrev);

			JSONParseCreateBooleanNull(&booleanNullFSM, traversalFSM.traversalPrev);

			JSONToken* newItem = (JSONToken*)scratch->CAllocate(sizeof(JSONToken), alignof(JSONToken));

			type = END_OF_ARRAY;

			JSONParseAddNewItem(&traversalFSM, newItem, type, 0, JSONParseNumericType{ 0 });

			break;
		}
		case '\"':
		{
			JSONParseReadAndHashString(cursor, &hashcode, &view);

			JSONToken* newItem = (JSONToken*)scratch->CAllocate(sizeof(JSONToken), alignof(JSONToken));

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
			if (createNumberFSM.parsingExponent)
			{
				createNumberFSM.isNegativeExponent = true;
			}
			else
			{
				createNumberFSM.isNegative = true;
			}
			break;
		}
		case '+':
		{
			if (createNumberFSM.parsingExponent)
			{
				createNumberFSM.isNegativeExponent = false;
			}
			else
			{
				createNumberFSM.isNegative = false;
			}
			break;
		}
		case '.':
		{
			if (!createNumberFSM.parsingNumber)
			{
				JSONToken* newItem = (JSONToken*)scratch->CAllocate(sizeof(JSONToken), alignof(JSONToken));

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
		case 't':
		case 'f':
		case 'n':
		{
			JSONToken* newItem = (JSONToken*)scratch->CAllocate(sizeof(JSONToken), alignof(JSONToken));

			type = VALUE;

			JSONParseAddNewItem(&traversalFSM, newItem, type, 0, JSONParseNumericType{ 0 });

			JSONPushScratchString(&booleanNullFSM, idiom);

			break;
		}
		default:
		{
			if (isdigit((int)idiom))
			{
				if (!createNumberFSM.parsingNumber)
				{
					JSONToken* newItem = (JSONToken*)scratch->CAllocate(sizeof(JSONToken), alignof(JSONToken));

					type = INTEGER_TYPE | VALUE;

					JSONParseAddNewItem(&traversalFSM, newItem, type, 0, JSONParseNumericType{ 0 });
				}

				if (createNumberFSM.parsingExponent)
				{
					createNumberFSM.exponent *= 10;
					createNumberFSM.exponent += (uint32_t)(idiom - '0');
				}
				else
				{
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
			}
			else if (isalpha((int)idiom))
			{
				if (booleanNullFSM.scratchCount)
				{
					JSONPushScratchString(&booleanNullFSM, idiom);
				}
				else if (idiom == 'e')
				{
					if (createNumberFSM.parsingNumber)
					{
						createNumberFSM.parsingExponent = true;
					}
				}
			}
			break;
		}
		}

		currPtr = (cursor->file->filePointer - (cursor->fetchSize - cursor->fetchIter));
	}

	

	*errorCode = cursorReadErr;

	return traversalFSM.head.next;
}

JSONObject* JSONFromTokenToObjects(JSONToken* tokenHead, Allocator* scratch, int* errorCode, int stackDepth)
{
	if (stackDepth <= 0)
	{
		return nullptr;
	}

	JSONFrame* stack = (JSONFrame*)scratch->CAllocate(sizeof(JSONFrame) * stackDepth);

	int stackPointer = 0;

	JSONToken* traverse = tokenHead;

	while (traverse)
	{
		switch (traverse->type)
		{
		case START_OBJECT:
		{
			JSONObject* obj = AllocateEmptyJSONObject(scratch);

			AppendToStack(stack, stackPointer, obj);

			PushOnFrameStack(stack, stackPointer, obj, false, false, true);

			break;
		}
		case KEY:
		{
			JSONObject* obj = AllocateEmptyJSONObject(scratch);

			AppendToStack(stack, stackPointer, obj);

			PushOnFrameStack(stack, stackPointer, obj, false, true, false);

			obj->view = traverse->view;
			obj->hashCode = traverse->hashCode;

			break;
		}
		case VALUE | BOOLEAN_TRUE:
		case VALUE | BOOLEAN_FALSE:
		case VALUE | NULL_TYPE:
		case VALUE | INTEGER_TYPE:
		case VALUE | FLOAT_TYPE:
		case VALUE:
		{
			JSONObject* obj = AllocateEmptyJSONObject(scratch);

			AppendToStack(stack, stackPointer, obj);

			PopConditionalArrayFromFrameStack(stack, stackPointer);

			obj->view = traverse->view;
			obj->hashCode = traverse->hashCode;
			obj->numericType = traverse->numericType;

			if (traverse->type & BOOLEAN_TRUE)
			{
				obj->numericType.boolean = true;
			}
			else if (traverse->type & BOOLEAN_FALSE)
			{
				obj->numericType.boolean = false;
			}

			break;
		}
		case START_OBJECT | VALUE:
		{
			JSONObject* obj = AllocateEmptyJSONObject(scratch);

			AppendToStack(stack, stackPointer, obj);

			PushOnFrameStack(stack, stackPointer, obj, false, false, true);

			break;
		}
		case END_OBJECT:
		{
			PopFromFrameStack(stack, stackPointer);

			PopConditionalKeyFromFrameStack(stack, stackPointer);

			break;
		}
		case START_OF_ARRAY | VALUE:
		{
			JSONObject* obj = AllocateEmptyJSONObject(scratch);

			AppendToStack(stack, stackPointer, obj);

			PushOnFrameStack(stack, stackPointer, obj, true, false, false);

			break;
		}
		case END_OF_ARRAY:
		{
			PopFromFrameStack(stack, stackPointer);

			PopConditionalKeyFromFrameStack(stack, stackPointer);

			break;
		}
		}

		traverse = traverse->next;
	}

	return stack[0].head;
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

			if (fsm->parsingExponent)
			{
				element->type = FLOAT_TYPE;

				element->numericType.f = (double)element->numericType.i;

				if (fsm->isNegativeExponent)
				{
					element->numericType.f /= pow(10, (double)fsm->exponent);
				}
				else
				{
					element->numericType.f *= pow(10, (double)fsm->exponent);
				}
			}
		}
		else if (element->type & FLOAT_TYPE)
		{
			element->numericType.f = (double)fsm->currentNumber + fsm->currentFloat;

			if (fsm->isNegative)
			{
				element->numericType.f *= -1.0;
			}
			
			if (fsm->parsingExponent)
			{
				if (fsm->isNegativeExponent)
				{
					element->numericType.f /= pow(10, (double)fsm->exponent);
				}
				else
				{
					element->numericType.f *= pow(10, (double)fsm->exponent);
				}
			}
		}

		*fsm = {};
	}
}

#define MAX_CHECK_FOR_QUOTE 50

int JSONParseReadAndHashString(FileCursor* cursor, uint32_t* hashCode, JSONStringView* strView)
{
	int strCounter = 0;

	int err = 0;

	char c = 0;

	int possibleQuoteIter = 0;

	do
	{
		err = FileCursorRead(cursor, sizeof(char), &c);

		strView->text[strCounter] = c;
	} while (strView->text[strCounter++] != '\"' && !err && strCounter < JSON_MAX_STRING_INPUT - 1);


	while (c != '\"' && possibleQuoteIter < MAX_CHECK_FOR_QUOTE && !err)
	{
		err = FileCursorRead(cursor, sizeof(char), &c);
		possibleQuoteIter++;
	}

	if (err)
	{
		return -1;
	}

	strView->text[strCounter - 1] = '\0';

	*hashCode = jsonhash(strView->text);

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

void JSONPushScratchString(JSONParseTrueFalseNullFSM* fsm, char c)
{
	if (fsm->scratchCount < sizeof(fsm->scratchString))
	{
		fsm->scratchString[fsm->scratchCount++] = c;
	}
}

void JSONParseCreateBooleanNull(JSONParseTrueFalseNullFSM* fsm, JSONToken* element)
{
	if (fsm->scratchCount && fsm->scratchCount < sizeof(fsm->scratchString) && (element->type & VALUE))
	{
		if (strncmp(fsm->scratchString, "true", 5) == 0)
		{
			element->type |= BOOLEAN_TRUE;
		}
		else if (strncmp(fsm->scratchString, "false", 6) == 0)
		{
			element->type |= BOOLEAN_FALSE;
		}
		else if (strncmp(fsm->scratchString, "null", 5) == 0)
		{
			element->type |= NULL_TYPE;
		}

		*fsm = {};
	}
}

static void JSONDumpTokens(JSONToken* tokenHead)
{
	JSONToken* next = tokenHead;

	while (next)
	{
		if (next->view.stringData)
		{
			printf("text: %s\n", next->view.stringData);
		}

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
}

JSONObject* AllocateEmptyJSONObject(Allocator* scratch)
{
	JSONObject* ret = (JSONObject*)scratch->Allocate(sizeof(JSONObject), alignof(JSONObject));

	*ret = {};

	return ret;
}

void PushOnFrameStack(JSONFrame* stack, int& stackPtr, JSONObject* obj, bool isArray, bool isKey, bool isObject)
{
	stack[stackPtr].childCount = 0;
	stack[stackPtr].head = obj;
	stack[stackPtr].nextPtr = &obj->children;
	stack[stackPtr].isArray = isArray;
	stack[stackPtr].isKey = isKey;
	stack[stackPtr].isObject = isObject;
	stackPtr++;
}

void PopFromFrameStack(JSONFrame* stack, int& stackPtr)
{
	JSONObject* currObj = stack[stackPtr-1].head;
	currObj->childrenCountJSONType = stack[stackPtr-1].childCount;
	if (stack[stackPtr - 1].isObject)
		JSON_OBJECT_IS_OBJECT(currObj->childrenCountJSONType);
	else if (stack[stackPtr - 1].isArray)
		JSON_OBJECT_IS_ARRAY(currObj->childrenCountJSONType);
	stackPtr--;
}

void PopConditionalArrayFromFrameStack(JSONFrame* stack, int& stackPtr)
{
	if (stack[stackPtr - 1].isArray)
	{
		return;
	}

	PopFromFrameStack(stack, stackPtr);
}

void PopConditionalKeyFromFrameStack(JSONFrame* stack, int& stackPtr)
{
	if (!stack[stackPtr - 1].isKey)
	{
		return;
	}

	PopFromFrameStack(stack, stackPtr);
}

void AppendToStack(JSONFrame* stack, int stackPtr, JSONObject* obj)
{
	if (stackPtr <= 0)
	{
		return;
	}

	JSONFrame* curr = &stack[stackPtr-1];
	*(curr->nextPtr) = obj;
	curr->nextPtr = &obj->nextSibling;
	curr->childCount++;
}

int FileCursorRead(FileCursor* cursor, uint32_t cursorReadSize, char* buffer)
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
		int64_t readSize = OSReadFile(cursor->file, sizeof(cursor->fetchedData), cursor->fetchedData);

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

int FileCursorSeek(FileCursor* cursor, uint64_t cursorSeekPosition)
{
	int retCode = OSSeekFile(cursor->file, cursorSeekPosition, BEGIN);

	if (retCode)
	{
		return -1;
	}

	cursor->fetchSize = 0;
	cursor->fetchIter = 0;

	return 0;
}

int FileCursorCheckIfInRange(FileCursor* cursor, uint64_t position)
{
	uint64_t currentBegin = cursor->file->filePointer - (cursor->fetchSize - cursor->fetchIter);

	if (currentBegin > position || position >= cursor->file->filePointer)
	{
		return -1;
	}
	else if (currentBegin < position)
	{
		cursor->fetchIter += (position - currentBegin);
	}

	return 0;
}

JSONIterator JSONIterator::CreateJSONIterator(JSONObject* _head)
{
	if (!_head) return {};

	JSONIterator iteratorRet{};

	iteratorRet.head = _head;
	iteratorRet.current = _head->children;
	iteratorRet.currentChildId = 0;
	iteratorRet.headChildCount = GET_JSON_OBJECT_CHILD_COUNT(_head->childrenCountJSONType);
	iteratorRet.isArrayOrObject = GET_JSON_OBJECT_IS_OBJECT(_head->childrenCountJSONType) ? IS_OBJECT : GET_JSON_OBJECT_IS_ARRAY(_head->childrenCountJSONType) ? IS_ARRAY : IS_KEY;

	return iteratorRet;
}

JSONIterator JSONIterator::CreateJSONIteratorChild() const
{
	return CreateJSONIterator(current);
}

JSONIterator JSONIterator::CreateJSONIteratorArrayChild() const
{
	if (current)
	{
		if (current->children)
		{
			if (GET_JSON_OBJECT_IS_ARRAY(current->children->childrenCountJSONType))
			{
				return CreateJSONIterator(current->children);
			}
		}
	}

	return {};
}

JSONIterator JSONIterator::CreateJSONIteratorObjectChild() const
{
	if (current)
	{
		if (current->children)
		{
			if (GET_JSON_OBJECT_IS_OBJECT(current->children->childrenCountJSONType))
			{
				return CreateJSONIterator(current->children);
			}
		}
	}

	return {};
}

bool JSONIterator::AdvanceIterator()
{
	if (currentChildId < headChildCount)
	{
		current = current->nextSibling;
		currentChildId++;
	}

	return (current != nullptr);
}

int64_t JSONIterator::GetIntegerType() const
{
	if (current)
	{
		if (isArrayOrObject == IS_OBJECT)
		{
			if (current->children)
			{
				return current->children->numericType.i;
			}
		}
		else if (isArrayOrObject == IS_ARRAY)
		{
			return current->numericType.i;
		}
		else
		{
			return current->numericType.i;
		}
	}

	return (uint64_t)~0;
}

double JSONIterator::GetFloatType() const
{
	if (current)
	{
		if (isArrayOrObject == IS_OBJECT)
		{
			if (current->children)
			{
				return current->children->numericType.f;
			}
		}
		else if (isArrayOrObject == IS_ARRAY)
		{
			return current->numericType.f;
		}
	}

	return 0.0;
}

double JSONIterator::GetFloatType(double minAbsRange, double maxAbsRange) const
{
	JSONParseNumericType numeric{ 0 };

	if (current)
	{
		if (isArrayOrObject == IS_OBJECT)
		{
			if (current->children)
			{
				numeric = current->children->numericType;
			}
		}
		else if (isArrayOrObject == IS_ARRAY)
		{
			numeric = current->numericType;
		}
	}

	double elem = numeric.f;

	if (CHECK_JSON_FLOAT(elem))
	{
		elem = (double)numeric.i;
	}

	return elem;
}

StringView* JSONIterator::GetStringViewType() const
{
	if (current)
	{
		if (isArrayOrObject == IS_OBJECT)
		{
			if (current->children)
			{
				return &current->children->view;
			}
		}
		else if (isArrayOrObject == IS_ARRAY)
		{
			return &current->view;
		}
	}

	return nullptr;
}

uint32_t JSONIterator::GetCurrentHashCode() const
{
	if (!current) return (uint32_t)~0;
	return current->hashCode;
}

uint32_t JSONIterator::GetCurrentFirstChildHashCode() const
{
	if (!current || !current->children) return (uint32_t)~0;
	return current->children->hashCode;
}