#include "json/JSON.h"

#include <ctype.h>
#include <stdio.h>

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

static int JSONParseReadAndHashString(FileCursor* cursor, uint32_t* hashCode, JSONStringView* strView);
static void JSONParseCreateNumber(JSONParseCreateNumberFSM* fsm, JSONToken* element);
static void JSONParseAddNewItem(JSONParseTraversalFSM* fsm, JSONToken* newItem, uint32_t type, uint32_t hash, JSONParseNumericType numeric);
static void JSONParsePrintType(uint32_t type);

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

	char scratchString[5]{};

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

		currPtr = (cursor->file->filePointer - (cursor->fetchSize - cursor->fetchIter));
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

	JSONFromTokenToObjects(traversalFSM.head.next, scratch, errorCode, 50);

	*errorCode = cursorReadErr;

	return traversalFSM.head.next;
}

JSONObject* AllocateEmptyJSONObject(Allocator* scratch)
{
	JSONObject* ret = (JSONObject*)scratch->Allocate(sizeof(JSONObject), alignof(JSONObject));

	*ret = {};

	return ret;
}

#define MAX_NESTED_ARRAY_DEPTH 5

struct ArrayElementIterator
{
	JSONObject** prevPointerToNext;
	uint32_t count;
};

struct StackLocationAndCount
{
	int location;
	int count;
};

JSONObject* JSONFromTokenToObjects(JSONToken* tokenHead, Allocator* scratch, int* errorCode, int stackDepth)
{
	JSONObject** prevChildStack = (JSONObject**)scratch->Allocate(sizeof(JSONObject*) * stackDepth);

	StackLocationAndCount* stackHead = (StackLocationAndCount*)scratch->Allocate(sizeof(StackLocationAndCount) * stackDepth);

	ArrayElementIterator* prevArrayElement = (ArrayElementIterator*)scratch->Allocate(sizeof(ArrayElementIterator) * MAX_NESTED_ARRAY_DEPTH);

	int stackCntAndObjPtr = 0;

	int childStackPointer = 0;

	int insideArray = 0;

	int objectInsideArray = 0;

	prevChildStack[0] = nullptr;

	JSONToken* traverse = tokenHead;

	while (traverse)
	{
		switch (traverse->type)
		{
		case START_OBJECT:
		{
			JSONObject* obj = AllocateEmptyJSONObject(scratch);

			prevChildStack[childStackPointer++] = obj;

			stackHead[stackCntAndObjPtr].count = 0;
			stackHead[stackCntAndObjPtr++].location = childStackPointer - 1;

			if (insideArray && insideArray >= objectInsideArray)
			{
				objectInsideArray++;
			}

			break;
		}
		default:
		{
			if (prevChildStack[0])
			{
				switch (traverse->type)
				{
				case KEY:
				{
					JSONObject* obj = AllocateEmptyJSONObject(scratch);

					if (stackCntAndObjPtr > 0 && !prevChildStack[stackHead[stackCntAndObjPtr - 1].location]->children)
					{
						prevChildStack[stackHead[stackCntAndObjPtr - 1].location]->children = obj;
						prevChildStack[childStackPointer++] = obj;
						stackHead[stackCntAndObjPtr - 1].count++;
					}
					else if (!prevChildStack[childStackPointer - 1]->nextSibling)
					{
						prevChildStack[childStackPointer - 1]->nextSibling = obj;
						prevChildStack[childStackPointer++] = obj;
						stackHead[stackCntAndObjPtr - 1].count++;
					}

					obj->view = traverse->view;
					obj->hashCode = traverse->hashCode;

					break;
				}
				case VALUE | INTEGER_TYPE:
				case VALUE | FLOAT_TYPE:
				case VALUE:
				{
					JSONObject* obj = AllocateEmptyJSONObject(scratch);

					obj->view = traverse->view;
					obj->hashCode = traverse->hashCode;
					obj->numericType = traverse->numericType;

					if (objectInsideArray < insideArray)
					{
						*prevArrayElement[insideArray - 1].prevPointerToNext = obj;
						prevArrayElement[insideArray - 1].prevPointerToNext = &obj->nextSibling;
						prevArrayElement[insideArray - 1].count++;
					}
					else
					{
						prevChildStack[childStackPointer - 1]->children = obj;
						prevChildStack[childStackPointer - 1]->childrenCount = 1;
					}

					break;
				}
				case START_OBJECT | VALUE:
				{
					stackHead[stackCntAndObjPtr].count = 0;
					stackHead[stackCntAndObjPtr++].location = childStackPointer - 1;

					if (insideArray)
					{
						objectInsideArray++;
					}

					break;
				}
				case END_OBJECT:
				{
					prevChildStack[stackHead[stackCntAndObjPtr - 1].location]->childrenCount = stackHead[stackCntAndObjPtr - 1].count;

					childStackPointer -= stackHead[stackCntAndObjPtr - 1].count;

					if (insideArray)
					{
						if (insideArray >= objectInsideArray)
						{
							*prevArrayElement[insideArray - 1].prevPointerToNext = prevChildStack[stackHead[stackCntAndObjPtr - 1].location];
							prevArrayElement[insideArray - 1].prevPointerToNext = &prevChildStack[stackHead[stackCntAndObjPtr - 1].location]->nextSibling;
							prevArrayElement[insideArray - 1].count++;
							childStackPointer--;
						}

						objectInsideArray--;
					}

					stackCntAndObjPtr--;

					break;
				}
				case START_OF_ARRAY | VALUE:
				{
					prevArrayElement[insideArray].prevPointerToNext = &prevChildStack[childStackPointer - 1]->children;
					prevArrayElement[insideArray].count = 0;
					stackHead[stackCntAndObjPtr].location = childStackPointer - 1;
					stackHead[stackCntAndObjPtr++].count = 0;
					insideArray++;
					break;
				}
				case END_OF_ARRAY:
				{
					prevChildStack[stackHead[stackCntAndObjPtr - 1].location]->childrenCount = prevArrayElement[insideArray - 1].count;
					stackCntAndObjPtr--;
					insideArray--;
					break;
				}
				}
			}
		}
		}

		traverse = traverse->next;
	}

	return prevChildStack[0];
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