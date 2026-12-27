#include <string.h>

#include "allocator/AppAllocator.h"
#include "IndexTypes.h"
#include "ModelLoader.h"
#include "StringUtils.h"

#include "OSFile.h"
#include "OSMemory.h"

#define MAX_FILES_REQUESTED 128

static int currentDirectoryRequest = 0;
static int filesRequestedToConvert = 0;
static StringView currentDirectoryPath{};
static StringView filesRequested[MAX_FILES_REQUESTED];
static void* osFilesRequestedMemory = nullptr;
static GLTFRootLarge roots[MAX_FILES_REQUESTED];
static char OSStaticMemory[KiB>>2];
static char inputOutputMemory[32 * MiB];
static SlabAllocator inputOutputAllocator{ inputOutputMemory, sizeof(inputOutputMemory), STRING_VIEW_FROM_LITERAL("Main Mesh InputOutput Allocator"), nullptr };

static int CreateFileNameAndOpenIt(StringView inputFileName, OSFileHandle* handle);

int main(int argc, const char** argv)
{
    int mainRet = -1;

    if (argc <= 1)
    {
        return -1;
    }

    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "-od") == 0 || strcmp(argv[i], "--outputdir") == 0)
        {
            if ((i + 1) < argc)
            {
                i++;

                currentDirectoryPath.stringData = argv[i];
                currentDirectoryPath.charCount = strnlen(argv[i], OS_MAX_PATH);

                currentDirectoryRequest = 1;
            }
        }
        else
        {
            filesRequested[filesRequestedToConvert].stringData = argv[i];
            filesRequested[filesRequestedToConvert++].charCount = strnlen(argv[i], OS_MAX_PATH);
        }
    }

    if (currentDirectoryRequest)
    {
        OSSetCurrentDirectory(currentDirectoryPath.stringData, currentDirectoryPath.charCount);
    }

    if (filesRequestedToConvert)
    {
        mainRet = -1;

        OSMemoryRequirements memStorageReq = OSGetMemoryRequirements(1);

        OSFileMemoryRequirements fileStorageReq = OSGetFileMemoryRequirements(MAX_FILES_REQUESTED * 2);

        if (!OSSeedMemory(OSStaticMemory, sizeof(OSStaticMemory), 1))
        {
            osFilesRequestedMemory = OSMemoryAllocate(nullptr, fileStorageReq.dataSize, RESERVE | COMMIT, OSMemoryAllocationProtections::READWRITE);

            if (osFilesRequestedMemory)
            {
                if (!OSSeedFileMemory(osFilesRequestedMemory, fileStorageReq.dataSize, MAX_FILES_REQUESTED * 2))
                {
                    for (int i = 0; i < filesRequestedToConvert; i++)
                    {
                        ModelData* outPtr = nullptr;

                        ModelInstanceData* instData = nullptr;

                        int modelCount = 0, instDataCount = 0;

                        int ret = -1;

                        if (strcmp(filesRequested[i].stringData + (filesRequested[i].charCount - 3), "glb") == 0 || strcmp(filesRequested[i].stringData + (filesRequested[i].charCount - 3), "GLB") == 0)
                        {
                            ret = LoadGLBModel(filesRequested[i], &roots[i], &inputOutputAllocator, &outPtr, &modelCount, &instData, &instDataCount);
                        }

                        if (!ret)
                        {
                            OSFileHandle handle;

                            ret = CreateFileNameAndOpenIt(filesRequested[i], &handle);

                            if (!ret)
                            {
                                WriteOutModelDataHeader(&handle, modelCount, instDataCount);

                                for (int j = 0; j < instDataCount; j++)
                                {
                                    WriteOutModelInstanceData(&handle, &instData[j]);
                                }

                                for (int j = 0; j < modelCount; j++)
                                {
                                    WriteOutModelData(&handle, &outPtr[j]);
                                }
                            }
                        }

                        inputOutputAllocator.Reset();
                    }

                    mainRet = 0;

                    CloseAllFiles();
                }

                OSMemoryRelease(osFilesRequestedMemory, 0, RELEASE);
            }
        } 
    }
   
    return mainRet;
}

int CreateFileNameAndOpenIt(StringView inputFileName, OSFileHandle* handle)
{
    char outputFileName[OS_MAX_PATH];

    int ret = OSExtractFileName(inputFileName.stringData, inputFileName.charCount, outputFileName);

    if (ret > 0 && ret <= (OS_MAX_PATH - 5))
    {
        outputFileName[ret + 0] = '.';
        outputFileName[ret + 1] = 'm';
        outputFileName[ret + 2] = 'e';
        outputFileName[ret + 3] = 's';
        outputFileName[ret + 4] = 'h';

        ret = OSOpenFile(outputFileName, ret + 5, CREATE_IF_NOT_EXIST | WRITE, handle);
    }

    return ret;
}