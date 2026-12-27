#include "ApplicationLoop.h"
#include "allocator/AppAllocator.h"
#include "Camera.h"
#include "CommonRenderTypes.h"
#include "logger/Logger.h"
#include "ModelLoader.h"
#include "RenderInstance.h"
#include "OSMemory.h"
#include "OSTime.h"
#include "SMBExporter.h"
#include "SMBFile.h"
#include "SMBTexture.h"
#include "StringUtils.h"
#include "TextureDictionary.h"
#include "ThreadManager.h"
#include "WindowManager.h"

#if defined(_WIN32)
#include "WinOSFile.h"
#endif

#include "Lights.iglsl"
#include "Mesh.iglsl"
#include "UI.iglsl"

#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <queue>
#include <string>

#define MAX_MESH_TEXTURES 8192
#define MAX_IMAGE_DIM 4096

#define MAX_GPU_MATERIALS 8
#define DEFAULT_GPU_ITEM_ARRAY_INDEX 0
#define MAX_JOINT_VISUALIZERS 10
#define MAX_SMB_ARENAS 10

enum DIRS 
{
	RIGHT = 0,
	LEFT = 1,
	FORWARD = 2,
	BACK = 3,
	ROTATEYRIGHT = 4,
	PITCHUP = 5,
	ROTATEYLEFT = 6,
	PITCHDOWN = 7,
	MAXDIRS
};

enum ShaderResourceLayoutIdentifiers
{
	GENERIC = 0,
	RENDEROBJCULL,
	DEBUGDRAW,
	DEBUGCULL,
	PREFIXSUM,
	PREFIXADD,
	WORLDORGANIZE,
	WORLDASSIGN,
	SKYBOX, 
	FULLSCREEN, 
	SHADOWMAPDRAW,
	JOINTVISUAL,
	UICULLING,
	UIDRAWING,
	UIDEPTHCOUNT,
	UICHILDDEPTHADD,
	UIINDEXASSIGNMENT, 
	UILAYOUTSIZES,
	UIABSOLUTEPOSITION,
	UIOBJECTDRAWING,
	UICURSORPOSITION,
	UITEXTCOUNT,
	UITEXTGENERATION,
	UITEXTRENDERING,
	LIGHTDIRECTASSIGN,
	LIGHTDIRECTCOUNT,
	LIGHTPOINTCOUNT,
	LIGHTPOINTASSIGN,
	LIGHTSPOTCOUNT,
	LIGHTSPOTASSIGN,
	LIGHTTYPECOUNTASSIGN,
	LIGHTGRIDPREFIX,
	DEBUGCLASSIFICATION,
	LIGHTSHADOWMAPWORLDDIRECTCNT,
	LIGHTSHADOWMAPWORLDPOINTCNT,
	LIGHTSHADOWMAPWORLDSPOTCNT,
	SHADOWMAPREDUCEANDCOMMAND,
	LIGHTSHADOWMAPWORLDDIRECTASSIGN,
	LIGHTSHADOWMAPWORLDPOINTASSIGN,
	LIGHTSHADOWMAPWORLDSPOTASSIGN,
	SHADOWMAPGRIDCULLING,
	SHADERRESOURCECOUNT,
	GENERICTRIS,
	SHADOWMAPDRAWTRIS,
	TOTALSHADERGRAPHVARIATIONS,
};

static std::array<GeneratedPipelineInstanceIndex, TOTALSHADERGRAPHVARIATIONS> pipelineHandles{};
static std::array<RenderShaderGraphIndex, SHADERRESOURCECOUNT> shaderGraphHandles{};

static std::array<StringView, 11> plds = 
{
	STRING_VIEW_FROM_LITERAL_INIT_LIST("GenericPipeline.pld"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("DebugPipeline.pld"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("SkyboxPipeline.pld"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("FullscreenPipeline.pld"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("ShadowMap.pld"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("JointVisualPipeline.pld"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UIPipeline.pld"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UIObjectPipeline.pld"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UITextPipeline.pld"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("GenericTrisPipeline.pld"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("ShadowMapTris.pld"),
};

static std::array<GenericRenderPipelineInfoIndex, plds.size()> pldsHandles{};

static std::array<StringView, SHADERRESOURCECOUNT> layouts = 
{
	STRING_VIEW_FROM_LITERAL_INIT_LIST("3DTexturedLayout.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("IndirectCull.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("DebugDraw.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("IndirectDebug.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("PrefixSum.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("PrefixSumAdd.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("MeshWorldCount.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("MeshWorldAssignments.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("Skybox.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("FullscreenLayout.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("ShadowMapLayout.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("JointVisualSL.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UICulling.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UIDrawing.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UIDepthCount.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UIChildDepthAdd.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UIIndexAssignments.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UILayoutsSizes.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UIAbsolutePositioning.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UIObjectDrawID.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UICursorSelection.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UIContainerTextCount.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UITextVertGeneration.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("UITextShader.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("LightDirectionalWorldAssign.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("LightDirectionalWorldCount.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("LightPointWorldCount.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("LightPointWorldAssign.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("LightSpotWorldCount.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("LightSpotWorldAssign.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("LightTypeCountAssign.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("LightGridPrefixSum.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("3dDebugClassification.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("ShadowMapCullDirectCount.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("ShadowMapCullPointCount.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("ShadowMapCullSpotCount.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("ShadowMapCullReduceAndCommand.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("ShadowMapCullDirectAssign.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("ShadowMapCullPointAssign.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("ShadowMapCullSpotAssign.sgr"),
	STRING_VIEW_FROM_LITERAL_INIT_LIST("ShadowMapGridCulling.sgr"),
};

static std::array<StringView, 1> mainLayoutAttachments =
{
	STRING_VIEW_FROM_LITERAL_INIT_LIST("ShadowAtlasUse.adf")
};

struct IndirectDrawData
{
	int commandBufferCount;
	int commandBufferSize;
	AllocationInstanceIndex commandBufferAlloc;
	AllocationInstanceIndex commandBufferAllocTris;
	AllocationInstanceIndex commandBufferCountAlloc;
	AllocationInstanceIndex commandBufferCountAllocTris;
	ShaderResourceSetHandle indirectDrawDescriptor;
	ShaderResourceSetHandle indirectDrawDescriptorTris;
	PipelineHandleIndex indirectDrawPipeline;
	PipelineHandleIndex indirectDrawPipelineTris;
	ShaderResourceSetHandle indirectCullDescriptor;
	PipelineHandleIndex indirectCullPipeline;
	AllocationInstanceIndex indirectGlobalIDsAlloc;
	AllocationInstanceIndex indirectGlobalIDsAllocTris;
};

struct WorldSpaceGPUPartition
{
	int totalElementsCount; //total subdivisions
	int totalSumsNeeded;
	AllocationInstanceIndex deviceOffsetsAlloc;
	AllocationInstanceIndex deviceSumsAlloc;
	AllocationInstanceIndex deviceCountsAlloc;
	ShaderResourceSetHandle prefixSumDescriptors;
	PipelineHandleIndex prefixSumPipeline;
	ShaderResourceSetHandle sumAfterDescriptors;
	PipelineHandleIndex sumAfterPipeline;
	ShaderResourceSetHandle sumAppliedToBinDescriptors;
	PipelineHandleIndex sumAppliedToBinPipeline;
	ShaderResourceSetHandle preWorldSpaceDivisionDescriptor; //for getting all the counts
	PipelineHandleIndex preWorldSpaceDivisionPipeline;
	ShaderResourceSetHandle postWorldSpaceDivisionDescriptor; //for assigning all the slots
	PipelineHandleIndex postWorldSpaceDivisionPipeline;
	AllocationInstanceIndex worldSpaceDivisionAlloc; //where all the assignments go 
};

struct GPULightPartition
{
	PipelineHandleIndex lightTypeCountPipeline;
	AllocationInstanceIndex typeCountAlloc; //number of that types
	AllocationInstanceIndex directLightOffset; //indices of that type
	AllocationInstanceIndex pointLightOffset;
	AllocationInstanceIndex spotLightOffset;
	AllocationInstanceIndex gridCountsAlloc;
	AllocationInstanceIndex gridOffsetsAlloc;
	AllocationInstanceIndex worldSpaceDivisionAlloc;
	PipelineHandleIndex directTypeCountPipeline;
	PipelineHandleIndex directTypeAssignPipeline;
	PipelineHandleIndex spotTypeCountPipeline;
	PipelineHandleIndex spotTypeAssignPipeline;
	PipelineHandleIndex pointTypeCountPipeline;
	PipelineHandleIndex pointTypeAssignPipeline;
	PipelineHandleIndex worldSpacePrefixSumPipeline;
};

struct ShadowMapBase
{
	AttachmentGraphInstanceIndex frameGraphIndex;
	int atlasWidth;
	int atlasHeight;
	int avgShadowWidth;
	int avgShadowHeight;
	int totalShadowMaps;
	int zoneAlloc;

	AllocationInstanceIndex shadowMapCountsAlloc;
	int shadowMapCountsAllocSize;
	AllocationInstanceIndex shadowMapOffsetsAlloc;
	int shadowMapOffsetsAllocSize;
	AllocationInstanceIndex shadowMapAssignmentsAlloc;
	int shadowMapAssignmentsAllocSize;
	AllocationInstanceIndex shadowMapAtlasViewsAlloc;
	int shadowMapAtlasViewsAllocSize;
	AllocationInstanceIndex shadowMapViewProjAlloc;
	int shadowMapViewProjAllocSize;
	AllocationInstanceIndex shadowMapObjectIDsAlloc;
	AllocationInstanceIndex shadowMapObjectIDsAllocTris;
	int shadowMapObjectIDsAllocSize;
	AllocationInstanceIndex shadowMapObjectCountAlloc;
	AllocationInstanceIndex shadowMapObjectCountAllocTris;
	AllocationInstanceIndex shadowMapIndirectBufferAlloc;
	AllocationInstanceIndex shadowMapIndirectBufferAllocTris;
	int shadowMapIndirectBufferAllocSize;

	AllocationInstanceIndex shadowMapCullPointLightCount;
	AllocationInstanceIndex shadowMapCullDirectLightCount;
	AllocationInstanceIndex shadowMapCullSpotLightCount;
	AllocationInstanceIndex shadowMapCullMeshWriteOffsets;
	AllocationInstanceIndex shadowMapCullGridIdentifiers;
	AllocationInstanceIndex shadowMapCullIndirectArgs;

	PipelineHandleIndex shadowClippingDirectCountPipeline;
	PipelineHandleIndex shadowClippingPointCountPipeline;
	PipelineHandleIndex shadowClippingSpotCountPipeline;
	PipelineHandleIndex shadowClippingDirectAssignPipeline;
	PipelineHandleIndex shadowClippingPointAssignPipeline;
	PipelineHandleIndex shadowClippingSpotAssignPipeline;
	PipelineHandleIndex shadowClippingReduceCommandPipeline;
	PipelineHandleIndex shadowClippingGridPipeline;
};

struct ShadowMapDebugPipelineData
{
	PipelineHandleIndex fullScreenPipeline;
	ShaderResourceSetHandle fullScreenDescriptorSet;
	PipelineHandleIndex shadowMapPipeline;
	PipelineHandleIndex shadowMapTrisPipeline;
	ShaderResourceSetHandle shadowMapDescriptorSet;
	ShaderResourceSetHandle shadowMapTrisDescriptorSet;
};

struct GeometryCPUData
{
	int meshCount;
	int meshStart;
};

struct MeshCPUData
{
	int vertexFlags;
	int verticesCount;
	int vertexSize;
	int indicesCount;
	int indexSize;
	int deviceIndices;
	int deviceVertices;
	int cpuVertices;
	int cpuIndices;
	int meshDeviceIndex;
};

struct RenderableGeomCPUData
{
	int geomIndex;
	int geomInstanceLocalMemoryCount;
	int geomInstanceLocalMemoryStart;
	int renderableMeshCount; 
	int renderableMeshStart;
};

struct RenderableMeshCPUData
{
	int meshIndex;
	int meshInstanceLocalMemoryCount;
	int meshInstanceLocalMemoryStart;
	int renderableIndex;
	int meshMaterialRangeIndex;
	int meshMaterialCount;
	int meshBlendRangeIndex;
	int meshBlendRangeCount;
	int instanceCount;
};

struct UniformGrid
{
	Vector4f max;
	Vector4f min;
	int numberOfDivision;
};

struct GPUCursorInfo
{
	uint32_t currentElementSelected;
	uint32_t currentButtonClicked;
};

struct CPUFontDataStruct
{
	uint32_t pictureHeight, pictureWidth;
	uint32_t cellWidth, cellHeight;
	uint32_t startingChar;
	uint32_t widthSize;
	uint32_t lettersPerRow;
	uint32_t fontHeight;
	uint32_t globalHeightModifier;
	uint32_t globalWidthModifier;
	uint32_t fontWidthsOffset;
	int fontWidths[256];
};

static Logger mainAppLogger{};

static RenderPhysicalDeviceIndex mainGPU{};
static constexpr uint32_t MAX_FRAMES_IN_FLIGHT = 3;
static RenderDeviceIndex mainLogicalDevice{};
static SwapChainIndex mainPresentationSwapChain{};
static WindowIndex mainPresentationWindow{};
static BufferMemoryIndex mainHostBuffer{};
static BufferMemoryIndex mainDeviceBuffer{};
static ShaderResourceManagerIndex mainDescriptorManagerIndex{};
static GPUCommandStreamIndex mainCommandStreamIndex{};

static size_t mainHostSize = 128 * MiB;
static size_t mainDeviceSize = 64 * MiB;

static DeviceSlabAllocator mainHostAllocator(mainHostSize, STRING_VIEW_FROM_LITERAL("Main GPU Host Driver Buffer"), &mainAppLogger);
static DeviceSlabAllocator mainDeviceAllocator(mainDeviceSize, STRING_VIEW_FROM_LITERAL("Main GPU Device Driver Buffer"), &mainAppLogger);

static IndirectDrawData mainIndirectDrawData;
static IndirectDrawData debugIndirectDrawData;

static WorldSpaceGPUPartition worldSpaceAssignment;

static AllocationInstanceIndex globalIndexBuffer;
static int globalIndexBufferSize = 1024 * KiB;
static AllocationInstanceIndex globalVertexBuffer;
static int globalVertexBufferSize = 1024 * KiB;

static int globalLightBufferSize = 16 * KiB;
static int globalLightMax = globalLightBufferSize / sizeof(LightSource);
static int globalLightTypesBufferSize = globalLightMax * sizeof(uint32_t);

static AllocationInstanceIndex globalLightTypesBuffer;
static AllocationInstanceIndex globalLightBuffer;
static int globalLightCount = 0;

static AllocationInstanceIndex normalDebugAlloc;

static AllocationInstanceIndex globalDebugStructAlloc;
static const int globalDebugStructAllocSize = 10 * KiB;
static AllocationInstanceIndex globalDebugTypesAlloc;

static AllocationInstanceIndex globalBufferLocation;
static ShaderResourceSetHandle globalBufferDescriptor;
static ShaderResourceSetHandle globalTexturesDescriptor;

static const int globalTextureRangeSize = 4 * KiB;
static int globalTextureRangeMaxCount = globalTextureRangeSize / sizeof(uint32_t);
static AllocationInstanceIndex globalTextureRangeAlloc;
static std::atomic<int> textureRangeAllocator = 0;

static AllocationInstanceIndex globalMeshLocation;
static const int globalMeshSize = 24 * KiB;

static AllocationInstanceIndex globalGeometryDescriptionsLocation;
static const int globalGeometryDescriptionsSize = 1 * KiB;

static AllocationInstanceIndex globalGeometryRenderableLocation;
static const int globalGeometryRenderableSize = 1 * KiB;

static AllocationInstanceIndex globalRenderableLocation;
static const int globalRenderableSize = 24 * KiB;

static AllocationInstanceIndex globalMaterialIndicesLocation;
static const int globalMaterialIndicesSize = 4 * KiB;

static AllocationInstanceIndex globalMaterialsLocation;
static const int globalMaterialsSize = 4 * KiB;

static AllocationInstanceIndex globalBlendDetailsLocation;
static AllocationInstanceIndex globalBlendRangesLocation;
static const int globalBlendDetailsSize = 1 * KiB;
static const int globalBlendRangesSize = 1 * KiB;

static std::atomic<int> globalRenderableCount = 0;
static std::atomic<int> globalBlendDetailCount = 0;
static std::atomic<int> globalBlendRangeCount = 0;
static std::atomic<int> globalMaterialsIndex = 0;
static std::atomic<int> globalGeometryRenderableCount = 0;
static std::atomic<int> globalGeometryDescriptionsCount = 0;
static std::atomic<int> globalMeshCount = 0;
static std::atomic<int> globalDebugStructCount = 0;
static std::atomic<int> globalMaterialRangeCount = 0;

static const int globalMaterialsMax = globalMaterialsSize / sizeof(Material);
static const int globalBlendDetailMax = globalBlendDetailsSize / sizeof(BlendDetails);
static const int globalBlendRangeMax = globalBlendRangesSize / sizeof(uint32_t);
static const int globalMaterialRangeMax = globalMaterialIndicesSize / sizeof(uint32_t);
static const int globalRenderableMax = globalRenderableSize / sizeof(MeshRenderable);
static const int globalDebugStructMaxCount = globalDebugStructAllocSize / sizeof(DebugDrawStruct);
static const int globalMeshCountMax = globalMeshSize / sizeof(MeshDetails);
static const int globalGeometryDescriptionsCountMax = globalGeometryDescriptionsSize / sizeof(GeometryDetails);
static const int globalGeometryRenderableCountMax = globalGeometryRenderableSize / sizeof(GeometryRenderable);

static AllocationInstanceIndex globalMeshRenderableTransforms{};
static AllocationInstanceIndex globalMeshRenderableAdjoints{};
static AllocationInstanceIndex globalGeometryRenderableTransforms{};

static const int globalMeshRenderableTransformsAdjointSize = globalRenderableMax * sizeof(Matrix4f);
static const int globalGeometryRenderableTransformsSize = globalGeometryRenderableCountMax * sizeof(Matrix4f);

static bool showJoints = false;

static DeviceSlabAllocator indexBufferAlloc(globalIndexBufferSize, STRING_VIEW_FROM_LITERAL("Global Index Buffer"), &mainAppLogger);

static DeviceSlabAllocator vertexBufferAlloc(globalVertexBufferSize, STRING_VIEW_FROM_LITERAL("Global Vertex Buffer"), &mainAppLogger);

static TextureDictionary mainDictionary;

static OSThreadHandle threadHandle;

static AttachmentGraphInstanceIndex currentFrameGraphIndex{};
static PipelineQueueIndex mainComputeQueueIndex;

static PipelineHandleIndex jointMeshPipelines[MAX_JOINT_VISUALIZERS];
static uint32_t jointMeshStaringLocations[MAX_JOINT_VISUALIZERS];
static int jointMeshPipelinesCount = 0;

static AllocationInstanceIndex jointMeshVertexAlloc;
static AllocationInstanceIndex jointMeshIndexAlloc;

static int jointMeshWorldMatrixMaxCount = 164;
static int jointMeshWorldMatrixCount = 0;

static AllocationInstanceIndex jointMeshWorldMatrix;
static AllocationInstanceIndex jointMeshParentIndices;

static AllocationInstanceIndex debugSphereIndices;
static AllocationInstanceIndex debugBoxIndices;
static AllocationInstanceIndex debugTypesCounts;
static PipelineHandleIndex debugClassificationHandle;
static PipelineHandleIndex debugSphereHandle;

static LightSource mainPointLight = { 
	.color = Vector4f(229, 211, 191, 15.0), 
	.pos = Vector4f(-1.0f, 2.0f, 1.0f, 20.5f),
	.direction = Vector4f(0.54,0.75,0.38,0.0), 
	.ancillary = Vector4f(0.0,0.0,0.0,DegToRad(90))
};

static LightSource mainDirectionalLight =
{
	.color = Vector4f(229.0, 211.0, 191.0, 2.0),
	.pos = Vector4f(0.0,0.0,0.0,0.0),
	.direction = Vector4f(.75, -0.33, -.25, 0.0),
	.ancillary = Vector4f(0.001,0.0018,0.0012,0.0),
};

static LightSource mainSpotLight =
{
	.color = Vector4f(229.0, 211.0, 191.0, 50.5),
	.pos = Vector4f(-10.0,5.0, 5.0,50.0),
	.direction = Vector4f(0.0, 0.0, -1.0, 0.0),
	.ancillary = Vector4f(DegToRad(0.0),DegToRad(10.0),0.0,0.0),
};

static PoolAllocator<MeshCPUData> meshCPUData{};
static PoolAllocator<GeometryCPUData> geometryCPUData{};
static PoolAllocator<RenderableGeomCPUData> renderablesGeomObjects{};
static PoolAllocator<RenderableMeshCPUData> renderablesMeshObjects{};

static UniformGrid mainGrid = {	
	.max = Vector4f(100.0f, 50.0f, 100.0f, 0.0),
	.min = Vector4f(-100.0f, -50.0f, -100.0f, 0.0),
	.numberOfDivision = 5,
};

static GPULightPartition lightPartition;

static PipelineHandleIndex skyboxPipeline = -1;
static TextureIndex skyboxCubeImage = -1;

static char DebugAllocQueueMemory[512];
static char RenderableAllocQueueMemory[512];

static CircularMessageQueueMPSC DebugAllocQueue{ DebugAllocQueueMemory, sizeof(DebugAllocQueueMemory) };
static CircularMessageQueueMPSC RenderableAllocQueue{ RenderableAllocQueueMemory, sizeof(RenderableAllocQueueMemory) };

static SamplerIndex mainLinearSampler = -1;
static SamplerIndex mainNearestSampler = -1;
static SamplerIndex mainShadowMapSampler = -1;

static uint32_t swcImageIndex = 0;

static ImageMemoryIndex mainRTVIndex;
static ImageMemoryIndex mainDSVIndex;

size_t mainRTVSize = 800 * MiB, mainDSVSize = 800 * MiB;

static DeviceSlabAllocator mainRTVSlab(mainRTVSize, STRING_VIEW_FROM_LITERAL("Main RTV Slab Allocator"), &mainAppLogger);
static DeviceSlabAllocator mainDSVSlab(mainDSVSize, STRING_VIEW_FROM_LITERAL("Main DSV Slab Allocator"), &mainAppLogger);

static AttachmentGraphLayoutIndex mssaShadowLay{};
static AttachmentGraphInstanceIndex BasicShadow{};
static AttachmentGraphInstanceIndex MSAAShadowMapping{};
static int frameGraphsCount = 0;

static ShadowMapBase mainShadowMapManager{};

static ShadowMapDebugPipelineData smdpd{};

static int mainShadowWidth = 4096;
static int mainShadowHeight = 4096;

static bool stopThreadServer = false;

static WindowManager mainWindow;

std::array<bool, MAXDIRS> camMovements;

static Semaphore queueSema;
static std::queue<int> wordCounts;

static Camera c;

static char RenderInstanceMemoryPool[128 * MiB];
static char RenderInstanceTemporaryPool[64 * KiB];
static char AppInstanceTempMemory[64 * KiB];
static char GlobalInputScratchMemory[128 * MiB];
static char PollingThreadSharedCmdMemory[4 * KiB];
static char PollingThreadStringViewMemory[4 * KiB];
static char LoggerMessageMemory[64 * KiB];
static char MainWindowEventBuffer[KiB];

static TLSFAllocator RenderInstanceMemoryAllocator{ RenderInstanceMemoryPool, sizeof(RenderInstanceMemoryPool), STRING_VIEW_FROM_LITERAL("Global Render Instance Storage Buffer"), &mainAppLogger };
static RingAllocator RenderInstanceTemporaryAllocator{ RenderInstanceTemporaryPool, sizeof(RenderInstanceTemporaryPool), STRING_VIEW_FROM_LITERAL("Global Render Instance Frame Buffer"), &mainAppLogger };
static RingAllocator AppInstanceTempAllocator{ AppInstanceTempMemory, sizeof(AppInstanceTempMemory), STRING_VIEW_FROM_LITERAL("Global App Instance Temporary Buffer"), &mainAppLogger };
static SlabAllocator GlobaScratchAllocator{ GlobalInputScratchMemory, sizeof(GlobalInputScratchMemory), STRING_VIEW_FROM_LITERAL("Global App Instance Storage Buffer"), &mainAppLogger };
static MessageQueue ThreadSharedMessageQueue{ PollingThreadSharedCmdMemory, sizeof(PollingThreadSharedCmdMemory) };
static RingAllocator ThreadSharedStringViewAllocator{ PollingThreadStringViewMemory, sizeof(PollingThreadStringViewMemory), STRING_VIEW_FROM_LITERAL("Polling Threaded Share Buffer"), &mainAppLogger };

static char SMBThreadedFileInputMemory[48 * MiB];
static char SMBThreadedFileScratchMemory[60 * KiB];

static const int SMBArenasSize[MAX_SMB_ARENAS] =
{
	1 * MiB,
	1 * MiB,
	1 * MiB,
	1 * MiB,
	4 * MiB,
	4 * MiB,
	4 * MiB,
	4 * MiB,
	12 * MiB,
	16 * MiB
};

static const int SMBArenasOffset[MAX_SMB_ARENAS] =
{
	0,
	1 * MiB,
	2 * MiB,
	3 * MiB,
	4 * MiB,
	8 * MiB,
	12 * MiB,
	16 * MiB,
	20 * MiB,
	32 * MiB
};

static SlabAllocator SMBThreadedFileInputAllocators[MAX_SMB_ARENAS] =
{
	{SMBThreadedFileInputMemory					    , SMBArenasSize[0], STRING_VIEW_FROM_LITERAL("SMB Threaded File Input Memory #1"), &mainAppLogger },
	{SMBThreadedFileInputMemory + SMBArenasOffset[1], SMBArenasSize[1], STRING_VIEW_FROM_LITERAL("SMB Threaded File Input Memory #2"), &mainAppLogger },
	{SMBThreadedFileInputMemory + SMBArenasOffset[2], SMBArenasSize[2], STRING_VIEW_FROM_LITERAL("SMB Threaded File Input Memory #3"), &mainAppLogger },
	{SMBThreadedFileInputMemory + SMBArenasOffset[3], SMBArenasSize[3], STRING_VIEW_FROM_LITERAL("SMB Threaded File Input Memory #4"), &mainAppLogger },
	{SMBThreadedFileInputMemory + SMBArenasOffset[4], SMBArenasSize[4], STRING_VIEW_FROM_LITERAL("SMB Threaded File Input Memory #5"), &mainAppLogger },
	{SMBThreadedFileInputMemory + SMBArenasOffset[5], SMBArenasSize[5], STRING_VIEW_FROM_LITERAL("SMB Threaded File Input Memory #6"), &mainAppLogger },
	{SMBThreadedFileInputMemory + SMBArenasOffset[6], SMBArenasSize[6], STRING_VIEW_FROM_LITERAL("SMB Threaded File Input Memory #7"), &mainAppLogger },
	{SMBThreadedFileInputMemory + SMBArenasOffset[7], SMBArenasSize[7], STRING_VIEW_FROM_LITERAL("SMB Threaded File Input Memory #8"), &mainAppLogger },
	{SMBThreadedFileInputMemory + SMBArenasOffset[8], SMBArenasSize[8], STRING_VIEW_FROM_LITERAL("SMB Threaded File Input Memory #9"), &mainAppLogger },
	{SMBThreadedFileInputMemory + SMBArenasOffset[9], SMBArenasSize[9], STRING_VIEW_FROM_LITERAL("SMB Threaded File Input Memory #10"), &mainAppLogger },
};

static SlabAllocator SMBThreadedFileScratchAllocators[MAX_SMB_ARENAS] =
{
	{SMBThreadedFileScratchMemory + (6 * KiB * 0), 6 * KiB, STRING_VIEW_FROM_LITERAL("SMB Threaded File Temp Memory #1"), &mainAppLogger   },
	{SMBThreadedFileScratchMemory + (6 * KiB * 1), 6 * KiB, STRING_VIEW_FROM_LITERAL("SMB Threaded File Temp Memory #2"), &mainAppLogger   },
	{SMBThreadedFileScratchMemory + (6 * KiB * 2), 6 * KiB, STRING_VIEW_FROM_LITERAL("SMB Threaded File Temp Memory #3"), &mainAppLogger   },
	{SMBThreadedFileScratchMemory + (6 * KiB * 3), 6 * KiB, STRING_VIEW_FROM_LITERAL("SMB Threaded File Temp Memory #4"), &mainAppLogger   },
	{SMBThreadedFileScratchMemory + (6 * KiB * 4), 6 * KiB, STRING_VIEW_FROM_LITERAL("SMB Threaded File Temp Memory #5"), &mainAppLogger   },
	{SMBThreadedFileScratchMemory + (6 * KiB * 5), 6 * KiB, STRING_VIEW_FROM_LITERAL("SMB Threaded File Temp Memory #6"), &mainAppLogger   },
	{SMBThreadedFileScratchMemory + (6 * KiB * 6), 6 * KiB, STRING_VIEW_FROM_LITERAL("SMB Threaded File Temp Memory #7"), &mainAppLogger   },
	{SMBThreadedFileScratchMemory + (6 * KiB * 7), 6 * KiB, STRING_VIEW_FROM_LITERAL("SMB Threaded File Temp Memory #8"), &mainAppLogger   },
	{SMBThreadedFileScratchMemory + (6 * KiB * 8), 6 * KiB, STRING_VIEW_FROM_LITERAL("SMB Threaded File Temp Memory #9"), &mainAppLogger   },
	{SMBThreadedFileScratchMemory + (6 * KiB * 9), 6 * KiB, STRING_VIEW_FROM_LITERAL("SMB Threaded File Temp Memory #10"), &mainAppLogger  },
};

static std::atomic_bool arenasUsed[MAX_SMB_ARENAS];

static char vertexAndIndicesMemory[16 * MiB];
static char geometryObjectSpecificMemory[4 * KiB];
static char mainTextureCacheMemory[128 * MiB];
static char mainOSDataManagement[32 * KiB];

static SlabAllocator osAllocator(mainOSDataManagement, sizeof(mainOSDataManagement), STRING_VIEW_FROM_LITERAL("OS Data Allocator"), &mainAppLogger);
static SlabAllocator vertexAndIndicesAlloc(vertexAndIndicesMemory, sizeof(vertexAndIndicesMemory), STRING_VIEW_FROM_LITERAL("CPU Vertex and Index Data Allocator"), &mainAppLogger);
static SlabAllocator geometryObjectSpecificAlloc(geometryObjectSpecificMemory, sizeof(geometryObjectSpecificMemory), STRING_VIEW_FROM_LITERAL("Geomerty Specific Data Allocator"), &mainAppLogger);

static ShaderResourceSetHandle mainFullScreen;

static AllocationInstanceIndex globalUIContainerData;
static AllocationInstanceIndex globalUIElementsOffsets;
static AllocationInstanceIndex globalUIElementsData;
static AllocationInstanceIndex globalUIElementsIndirectCountBuffer;
static AllocationInstanceIndex globalUIElementsIndirectBuffer;
static PipelineHandleIndex globalUICullPipelineIndex;
static PipelineHandleIndex globalUIDrawingPipelineIndex;
static AllocationInstanceIndex globalDepthCounts;
static AllocationInstanceIndex globalDepthOffsets;
static AllocationInstanceIndex globalChildrenPrefixSumCount;
static AllocationInstanceIndex globalChildrenOffsets;
static AllocationInstanceIndex globalUIIndirectionHandleBuffer;
static AllocationInstanceIndex globalUIIndirectionPositionalHandleBuffer;
static PipelineHandleIndex globalUICountPipeline;
static PipelineHandleIndex globalUIPrefixSumPipeline;
static PipelineHandleIndex globalUIChildDepthAddPipeline;
static PipelineHandleIndex globalUIIndexAssignmentPipeline;
static PipelineHandleIndex globalUIGlobalIDPipeline;
static PipelineHandleIndex globalUICursorPosition;
static AllocationInstanceIndex globalUIRetainedContainerData;
static AllocationInstanceIndex globalUICursorDetailData;
static AllocationInstanceIndex globalUITextDataPool;
static AllocationInstanceIndex globalUITextToUIIDs;
static AllocationInstanceIndex globalUITextVertexData;
static AllocationInstanceIndex globalUITextElementsCount;
static AllocationInstanceIndex globalUIFontData;
static AllocationInstanceIndex globalUITextIndirectCommands;
static PipelineHandleIndex globalUITextCountPipeline;
static PipelineHandleIndex globalUITextGenerationPipeline;
static PipelineHandleIndex globalUITextRenderingPipeline;
static int globalUITextDataPoolSize = 4 * KiB;
static AllocationInstanceIndex globalUITextIndirectDispatchCommands;
static AllocationInstanceIndex globalUIFontWidthsBuffer;
static int globalUIFontWidthsBufferSize = 16 * KiB;

static DeviceSlabAllocator globalUITextAllocator(4*KiB, STRING_VIEW_FROM_LITERAL("Global Device UI Text Data"), &mainAppLogger);

static const char* globalUITestText = "Test";
static const char* globalUITestText2 = "Test2";

static PipelineHandleIndex globalContainerPositionCalculationPipeline[3] = { -1, -1, -1 };
static PipelineHandleIndex globalContainerSizeCalculationPipeline[3] = { -1, -1, -1 };

static ShaderResourceSetHandle globalUIIDResourceHandle;

static int globalUICount = 0;
static int globalUIMaxDepth = 3;
static Vector2i tempCursorPos = { 200, 200 };

static CPUFontDataStruct mainFontData[16];
static int mainFontImage[16];
static int globalUIFontAllocIndex = 0;
static DeviceSlabAllocator globalUIFontWidths{ 16 * KiB, STRING_VIEW_FROM_LITERAL("Global Device UI Font Widths Data"), &mainAppLogger };
static ShaderResourceSetHandle globalFontImageDescriptor;

static std::array<int, DEPTH_MAX+2> depths = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };

static UIContainer mainContainer =
{
	.bitfields = { MAKE_ORIENTATION(VERTICAL_ORIENTATION) |MAKE_TYPE_SPECIFIC_DATA(INVISIBLE_CONTAINER) | MAKE_TYPE(0) | MAKE_DEPTH(0), PACK_PARENT_CHILD_INFO(NO_PARENT, NOT_A_CHILD, 1), 0, 0},
	.color = { 0.0, 0.0, 0.0, 0.0},
	.padding = {0, 0.0, 0.0, 0.0 },
	.relativeContainerSize = {1.0f, 1.0f},
};

static UIContainer mainLeftContainer =
{
	.bitfields = {MAKE_TYPE_SPECIFIC_DATA(ROUNDED_CORNERS | BORDERED_CONTAINER) | MAKE_ORIENTATION(VERTICAL_ORIENTATION) | MAKE_TYPE(0) | MAKE_DEPTH(1), PACK_PARENT_CHILD_INFO(0, 1, 2), 0, 0},
	.color = MAKE_COLOR(45.0, 48.0, 56.0, 1.0),
	.padding = {0.05, 0.05, 1.0 / 60.0, 1.0 / 60.0 },
	.relativeContainerSize = {0.30f, .9f},
	.structPad = {0.0, 0.0},
	.packedData = {PACK_COLOR_10_11_10_1(0x45, 0x4A, 0x55, 1.0), PACK_COLOR_10_11_10_1(126, 132, 148, 1), 0, 0}
};

static UIContainer mainRightContainer =
{
	.bitfields = {MAKE_TYPE_SPECIFIC_DATA(0) | MAKE_TYPE(0) | MAKE_DEPTH(2), PACK_PARENT_CHILD_INFO(1, 2, 0), 0, PACK_TEXT_INFO(TEXT_INFO_JUSTIFICATION_LEFT, 0, 48, 0.05, 0.01)},
	.color = MAKE_COLOR(54.0, 58.0, 67.0, 1.0),
	.padding = {0.025, 0.0, 0.1, 0.1},
	.relativeContainerSize = {0.8f, 0.05f},
	.structPad = {0.0, 0.0},
	.packedData = {PACK_COLOR_10_11_10_1(0x54, 0x5A, 0x67, 1.0), PACK_COLOR_10_11_10_1(118, 130, 156, 1), PACK_COLOR_10_11_10_1(0, 0, 0, 1), 0}
};

static UIContainer mainCenterContainer =
{
	.bitfields = {MAKE_TYPE_SPECIFIC_DATA(0) | MAKE_TYPE(0) | MAKE_DEPTH(2), PACK_PARENT_CHILD_INFO(1, 1, 0), 0, PACK_TEXT_INFO(TEXT_INFO_JUSTIFICATION_LEFT, 1, 64, 0.05, 0.01)},
	.color = MAKE_COLOR(65.0, 70.0, 80.0, 1.0),
	.padding = {0.1, 0.000, 0.1, .1 },
	.relativeContainerSize = {0.8f, 0.05f},
	.structPad = {0.0, 0.0},
	.packedData = {PACK_COLOR_10_11_10_1(255.0, 255.0, 255.0, 1.0), PACK_COLOR_10_11_10_1(115, 155, 235, 1), PACK_COLOR_10_11_10_1(0, 0, 0, 1), 0}
};

struct WindowSize
{
	float width;
	float height;
	float aspect; 
} 
windowSize
{	
	.width = 800.0, 
	.height = 600.0, 
	.aspect = 800.0/600.0 
};

static int globalJointCreated = 0;

static bool ExecuteCommands(const StringView& command, int argCount);
static void SetPositionOfGeometry(int geomIndex, const Vector3f& pos);
static void CreateCrateObject();
static void ScanSTDIN(void*);
static int AddLight(LightSource lightDesc, int type);
static void UpdateLight(LightSource& lightDesc, int lightIndex);
static int CreateBlendRange(int gpuBlendRangeID, int* blendIDs, int blendCount);
static int CreateBlendDetails(int gpuBlendDescID, int type, float constantAlpha);
static int CreateBlendDetails(int gpuBlendDescID, int type, int mapID, int texCoordsIndex);
static TextureIndex ReadCubeImage(StringView* name, int textureCount, TextureIOType ioType);
static TextureIndex ReadCubeImageUploadByFile(StringView* name, int textureCount, TextureIOType ioType);
static int Read2DImage(StringView* name, int mipCounts, TextureIOType ioType);
static int Read2DImageFromFile(StringView name, TextureIOType ioType);
static void CreateUniformGrid();
static SMBImageFormat ConvertAppImageFormatToSMBFormat(ImageFormat format);
static ImageFormat ConvertSMBImageToAppImage(SMBImageFormat fmt);
static void LoadObjectThreaded(void* data);;
static void PrintDebugMemoryAllocation();
static void CreateBitTangentFromNormalTristrips(Vector4f* pos, Vector2f* uvs, uint16_t* indices, int totalIndexCount, int totalVertCount, Vector4f* tangents, Vector3f* outNormals, RingAllocator* tempAllocator);
static ImageMemoryIndex GetPoolIndexByFormat(ImageFormat format, DeviceSlabAllocator** allocator);
static int FindSMBArenaForUse(int requestedSize);
static int ReturnSMBArena(int arenaIndex);
static void LoadObject(const StringView& file);
static void LoadGLB(const StringView& file);
static void LoadPreprocessedMesh(const StringView& file);
static void ProcessModelData(ModelData* data, ModelInstanceData* instData, int meshCount, int nodeCount);
static void LoadThreadedWrapper(StringView& file);
static int FindWords(const char* words, int charCount);
static int CreateTexturePools();
static void ProcessSMBFile(SMBFile* file, int arenaIndex);
static void SMBGeometricalObject(SMBGeoChunk* geoDef, SMBFile* file, int textureBase, int arenaIndex);
static bool ProcessCommands();
static void AddCommandTS(int wordCount);
static int ReadDeferredMessageQueue(CircularMessageQueueMPSC* queue);
static void ProcessKeys(GenericKeyAction keyActions[KC_COUNT]);

static int CreateMaterial(
	int gpuMaterialID,
	int flags,
	int texturesIDs,
	int textureCount,
	const Vector4f& color
);

static int CreateMaterial(
	int gpuMaterialID,
	int flags,
	int texturesIDs,
	int textureCount,
	const Vector4f& diffuseColor,
	const Vector4f& specularColor,
	float shininess,
	const Vector4f& emissiveColor
);

static int CreateSphereDebugStruct(const Sphere& sphere, uint32_t count, const Vector4f& scale, const Vector4f& color);
static int CreateSphereDebugStruct(const Vector4f& minExtent, const Vector4f& maxExtent, uint32_t count, const Vector4f& scale, const Vector4f& color);
static int CreateSphereDebugStruct(const AxisBox& box, uint32_t count, const Vector4f& scale, const Vector4f& color);

static int CreateSphereDebugStruct(const Vector3f& center, float r, uint32_t count, const Vector4f& scale, const Vector4f& color);

static int CreateAABBDebugStruct(const AxisBox& box, const Vector4f& scale, const Vector4f& color);
static int CreateAABBDebugStruct(const Vector4f& boxMin, const Vector4f& boxMax, const Vector4f& scale, const Vector4f& color);
static int CreateAABBDebugStruct(const Vector3f& center, const Vector4f& halfExtents, const Vector4f& scale, const Vector4f& color);

static int CreateMaterialRange(int gpuMaterialRangeID, int count, int* ids);
static int CreateRenderable(
	int meshCPURenderableIndex, int meshGPURenderableIndex, 
	const Matrix4f& mat, int geomIndex, 
	int materialStart, int materialCount, 
	int blendStart, int meshIndex, 
	int instanceCount);

static void CreateCornerWall(float width, float height, float xDiv, float yDiv);

static int CreateSkyBox();

static void RecreateFrameGraphAttachments(uint32_t width, uint32_t height);

static int CreateMeshHandle(
	int meshCPUDataIndex, int meshGPUDataIndex,
	int vertexFlags, int vertexCount, int vertexStride,
	int indexStride, int indexCount, PrimitiveType topology,
	Sphere& sphere,
	int gpuVertexAlloc, int gpuIndexAlloc,
	int cpuVertexAlloc, int cpuIndexAlloc
);

static int CreateGPUGeometryDetails(int geometryDetailsIndex, const AxisBox& minMaxBox);
static int CreateGPUGeometryRenderable(int geomGPURenderableIndex, const Matrix4f& matrix, int geomDesc, int renderableStart, int renderableCount);
static int AllocateCPUGeometryDetails(int numberOfDetails);
static int AllocateGPUGeometryDetails(int numberOfDetails);
static int AllocateCPUMeshDetails(int numberOfDetails);
static int AllocateGPUMeshDetails(int numberOfDetails);
static int AllocateCPUMeshRenderable(int numberOfRenderables);
static int AllocateGPUMeshRenderable(int numberOfRenderables);
static int AllocateCPUGeometryInstances(int numberOfInstances);
static int AllocateGPUGeometryInstances(int numberOfInstances);
static int AllocateGPUMaterialData(int numberOfMaterials);
static int AllocateGPUMaterialRanges(int numberOfRanges);
static int AllocateGPUBlendDescriptions(int numberOfDescs);
static int AllocateGPUBlendRanges(int numberOfRanges);
static void CreateJointVisualData();
static void CreateJointVisualObject(int numberOfJoints, uint32_t startingLocation);
static void UpdateCameraMatrix();
static bool MoveCamera(double fps);
static void CreateGPUGenericObjects();

static int CreateUITools(int maxUIContainers);
static int CreateFontTexture(StringView* fontName, StringView* fontDataName, uint32_t fontHeight, uint32_t globalHeightModifier, uint32_t globalWidthModifier);
static void CreateUIText(UIContainer* container, const char* text, int textLength);
static void CreateFontWidths(CPUFontDataStruct* font, char* fontData, uint32_t fontHeight, uint32_t globalHeightModifier, uint32_t globalWidthModifier);

static int AllocateTextureRange(int rangeCount);
static int CreateTextureRange(int textureRangeStart, int* textureIndices, int* textureCoordsIndices, int textureCount);

ApplicationLoop::ApplicationLoop(ProgramArgs& _args) :
	args(_args),
	running(true),
	cleaned(true)
{
	Execute();
}

ApplicationLoop::~ApplicationLoop() { 
	if (!cleaned) 
	{ 
		CleanupRuntime(); 
	} 

	ReleaseAllMemoryAllocations();
	CloseAllFiles();
	CloseAllSyncObject();
	CloseAllThreads();
	CloseAllWindows();
}

void ApplicationLoop::Execute()
{
	OSSyncMemoryRequirements syncMemReq = OSGetSyncMemoryRequirements(10);
	OSWindowMemoryRequirements winMemReq = OSGetWindowMemoryRequirements(1);
	OSFileMemoryRequirements fileMemReq = OSGetFileMemoryRequirements(30);
	OSThreadMemoryRequirements threadMemReq = OSGetThreadMemoryRequirements(5);
	OSMemoryRequirements osMemRequiresMents = OSGetMemoryRequirements(5);

	OSSeedFileMemory(
		osAllocator.Allocate(fileMemReq.dataSize, fileMemReq.alignment),
		fileMemReq.dataSize,
		30
	);

	OSSeedSyncMemory(
		osAllocator.Allocate(syncMemReq.dataSize, syncMemReq.alignment),
		syncMemReq.dataSize,
		10
	);

	OSSeedThreadMemory(
		osAllocator.Allocate(threadMemReq.dataSize, threadMemReq.alignment),
		threadMemReq.dataSize,
		5
	);

	OSSeedWindowMemory(
		osAllocator.Allocate(winMemReq.dataSize, winMemReq.alignment),
		winMemReq.dataSize,
		1
	);

	OSSeedMemory(
		osAllocator.Allocate(osMemRequiresMents.dataSize, osMemRequiresMents.alignment),
		osMemRequiresMents.dataSize,
		5
	);

	OSTimeInitialize();

	mainAppLogger.InitLogger(LoggerMessageMemory, sizeof(LoggerMessageMemory));

	OSGetSTDOutput(&mainAppLogger.fileHandle);

	StringView mainInputString = args.inputFile;

	if (args.justexport)
	{
		SMBFile mainSMB{};

		int fileSize = mainSMB.OpenFile(mainInputString);

		if (fileSize <= 0)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot open SMB file for export"));
			mainAppLogger.ProcessMessage();
			return;
		}

		int arenaIndex = FindSMBArenaForUse(fileSize);

		int loadSMBRet = mainSMB.LoadFile(&SMBThreadedFileInputAllocators[arenaIndex], &mainAppLogger);

		if (loadSMBRet)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot read SMB file for export"));
			mainAppLogger.ProcessMessage();
			return;
		}

		char* currentDirectory;

		int currentDirectoryLength = OSGetCurrentDirectorySize();

		currentDirectory = (char*)SMBThreadedFileScratchAllocators[arenaIndex].Allocate(currentDirectoryLength + mainInputString.charCount + 5);

		OSGetCurrentDirectory(currentDirectoryLength, currentDirectory);

		char* strBuf = (char*)SMBThreadedFileScratchAllocators[arenaIndex].Allocate(mainInputString.charCount);

		int fileNameLength = OSExtractFileName(mainInputString.stringData, mainInputString.charCount, strBuf);

		int newCurrentDirectoryLen = snprintf(currentDirectory, currentDirectoryLength + fileNameLength + 5, "%s%c%s", currentDirectory, OSGetSystemFileTerminator(), strBuf);

		OSCreateDirectory(currentDirectory, newCurrentDirectoryLen, PUBLIC_DIR);

		OSSetCurrentDirectory(currentDirectory, newCurrentDirectoryLen);

		ExportChunksFromFile(&mainSMB, &GlobaScratchAllocator);

		ReturnSMBArena(arenaIndex);
	}
	else
	{
		int initRet = InitializeRuntime();

		if (initRet)
		{
			mainAppLogger.ProcessMessage();
			GlobalRenderer::gRenderInstance.DumpLogger();
			return;
		}

		meshCPUData.Create(&GlobaScratchAllocator, globalMeshCountMax, STRING_VIEW_FROM_LITERAL("Mesh CPU Data Pool Allocator"), &mainAppLogger);

		geometryCPUData.Create(&GlobaScratchAllocator, globalGeometryDescriptionsCountMax, STRING_VIEW_FROM_LITERAL("Geometry CPU Data Pool Allocator"), &mainAppLogger);

		renderablesGeomObjects.Create(&GlobaScratchAllocator, globalGeometryRenderableCountMax, STRING_VIEW_FROM_LITERAL("Geometry GPU Data Pool Allocator"), &mainAppLogger);

		renderablesMeshObjects.Create(&GlobaScratchAllocator, globalRenderableMax, STRING_VIEW_FROM_LITERAL("Mesh GPU Data Pool Allocator"), &mainAppLogger);

		cleaned = false;

		CreateGPUGenericObjects();

		CreateCrateObject();

		CreateCornerWall(10.0f, 10.0f, 2.0f, 1.0f);

		CreateJointVisualData();
		
		//LoadGLB(STRING_VIEW_FROM_LITERAL("scene4.glb"));

		LoadPreprocessedMesh(STRING_VIEW_FROM_LITERAL("testscene.mesh"));

		LoadObject(mainInputString);

		CreateUniformGrid();

		double startTime = OSGetCurrentTimeSeconds();
		double currentTime = 0.0;
		uint64_t frameCounter = 0;
		double FPS = 60.0f;

		char windowText[32];

		StringView view { windowText, 0 };

		auto fps = [&frameCounter, &currentTime, &startTime, &FPS, &windowText, &view, this]()
			{
				currentTime = OSGetCurrentTimeSeconds();

				double elapsed = currentTime - startTime;

				if (elapsed >= 1.0) 
				{
					FPS = static_cast<double>(frameCounter) / elapsed;
			
					view.charCount = snprintf(windowText, sizeof(windowText), "FPS : %.2f", FPS);

					mainWindow.SetWindowTitle(view);
				
					frameCounter = 0;
					startTime = OSGetCurrentTimeSeconds();
					return 1;
				}

				return 0;
			};

		uint32_t framesInFlight = MAX_FRAMES_IN_FLIGHT;

		int updateMainDrawCommand = 0, updateMainDebugCommand = 0, updateLights = framesInFlight, updateShadowMap = 0, updateUI = 0;

		int mainDrawRenderableCount = mainIndirectDrawData.commandBufferCount;

		int mainDebugDrawRenderableCount = debugIndirectDrawData.commandBufferCount;

		int previousGlobalLightCount = globalLightCount;

		int localUICount = 0;

		GlobalRenderer::gRenderInstance.AddComputeCommandQueue(mainCommandStreamIndex, mainComputeQueueIndex);
		GlobalRenderer::gRenderInstance.AddAttachmentCommandQueue(mainCommandStreamIndex, currentFrameGraphIndex);

		DeviceHandleArrayUpdate samplerUpdate;

		samplerUpdate.updateType = DeviceHandleArrayUpdateType::SAMPLER_UPDATE;
		samplerUpdate.resourceCount = 1;
		samplerUpdate.resourceDstBegin = 0;
		samplerUpdate.resourceHandles = &mainLinearSampler;

		GlobalRenderer::gRenderInstance.UpdateShaderResourceArray(globalTexturesDescriptor, 0, ShaderResourceType::SAMPLERSTATE, &samplerUpdate);

		samplerUpdate.updateType = DeviceHandleArrayUpdateType::SAMPLER_UPDATE;
		samplerUpdate.resourceCount = 1;
		samplerUpdate.resourceDstBegin = 0;
		samplerUpdate.resourceHandles = &mainShadowMapSampler;

		GlobalRenderer::gRenderInstance.UpdateShaderResourceArray(globalTexturesDescriptor, 4, ShaderResourceType::SAMPLERSTATE, &samplerUpdate);

		bool checkCursor = false;

		OSWindowShow(&mainWindow.windowData);

		while (running)
		{
			mainWindow.PollEvents();

			if (mainWindow.ShouldCloseWindow()) break;

			if (mainWindow.windowKeyData.minimized) continue;

			ProcessKeys(mainWindow.windowKeyData.actions);

			tempCursorPos.x = mainWindow.windowKeyData.currentCursorX;
			tempCursorPos.y = mainWindow.windowKeyData.currentCursorY;

			if (mainWindow.windowKeyData.HandleResizeRequested())
			{
				int width = 0, height = 0;

				mainWindow.GetWindowSize(&width, &height);

				windowSize.height = (float)height;
				windowSize.width = (float)width;

				windowSize.aspect = windowSize.width / windowSize.height;

				updateUI = framesInFlight;

				checkCursor = false;

				GlobalRenderer::gRenderInstance.RecreateSwapChain(mainPresentationSwapChain, (uint32_t)width, (uint32_t)height);
				c.CreateProjectionMatrix(GlobalRenderer::gRenderInstance.GetSwapChainWidth(mainPresentationSwapChain) / (float)GlobalRenderer::gRenderInstance.GetSwapChainHeight(mainPresentationSwapChain), 1.0f, 10000.0f, DegToRad(45.0f));
				UpdateCameraMatrix();
				RecreateFrameGraphAttachments(GlobalRenderer::gRenderInstance.GetSwapChainWidth(mainPresentationSwapChain), GlobalRenderer::gRenderInstance.GetSwapChainHeight(mainPresentationSwapChain));
				continue;
			}

			mainIndirectDrawData.commandBufferCount += ReadDeferredMessageQueue(&RenderableAllocQueue);

			debugIndirectDrawData.commandBufferCount += ReadDeferredMessageQueue(&DebugAllocQueue);

			bool cameraMove = MoveCamera(FPS);

			{
				if (!updateLights)
				{
					updateLights = framesInFlight;
					
					GlobalRenderer::gRenderInstance.InsertTransferCommand(lightPartition.typeCountAlloc, sizeof(uint32_t) * 3, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(lightPartition.directLightOffset, sizeof(uint32_t) * 1, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(lightPartition.pointLightOffset, sizeof(uint32_t) * 1, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(lightPartition.spotLightOffset, sizeof(uint32_t) * 1, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(lightPartition.gridCountsAlloc, sizeof(uint32_t) * mainGrid.numberOfDivision * mainGrid.numberOfDivision * mainGrid.numberOfDivision, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(lightPartition.gridOffsetsAlloc, sizeof(uint32_t) * mainGrid.numberOfDivision * mainGrid.numberOfDivision * mainGrid.numberOfDivision, 0, 0);
				}

				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, lightPartition.lightTypeCountPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, lightPartition.directTypeCountPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, lightPartition.spotTypeCountPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, lightPartition.pointTypeCountPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, lightPartition.worldSpacePrefixSumPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, lightPartition.directTypeAssignPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, lightPartition.spotTypeAssignPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, lightPartition.pointTypeAssignPipeline);

				updateLights--;
			}

			{
				if (!updateMainDebugCommand)
				{
					GlobalRenderer::gRenderInstance.InsertTransferCommand(debugIndirectDrawData.commandBufferCountAlloc, sizeof(uint32_t) * 2, 0, 0);
					updateMainDebugCommand = framesInFlight;
				}

				if (debugIndirectDrawData.commandBufferCount != mainDebugDrawRenderableCount)
				{
					if (updateMainDebugCommand == framesInFlight)
					{
						GlobalRenderer::gRenderInstance.InsertTransferCommand(debugTypesCounts, sizeof(uint32_t) * 2, 0, 0);
					}

					GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, debugClassificationHandle);

					if (updateMainDebugCommand == 1)
					{
						mainDebugDrawRenderableCount = debugIndirectDrawData.commandBufferCount;
					}
				}

				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, debugIndirectDrawData.indirectCullPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, debugSphereHandle);

				updateMainDebugCommand--;
			}

			{
				if (!updateMainDrawCommand) 
				{
					updateMainDrawCommand = framesInFlight;
					GlobalRenderer::gRenderInstance.InsertTransferCommand(mainIndirectDrawData.commandBufferCountAlloc, sizeof(uint32_t) * 2, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(mainIndirectDrawData.commandBufferCountAllocTris, sizeof(uint32_t) * 2, 0, 0);
				}

				if (mainDrawRenderableCount != mainIndirectDrawData.commandBufferCount)
				{
					if (updateMainDrawCommand == framesInFlight)
						GlobalRenderer::gRenderInstance.InsertTransferCommand(worldSpaceAssignment.deviceCountsAlloc, worldSpaceAssignment.totalElementsCount * sizeof(uint32_t), 0, 0);

					GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, worldSpaceAssignment.preWorldSpaceDivisionPipeline);

					GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, worldSpaceAssignment.prefixSumPipeline);

					GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, worldSpaceAssignment.postWorldSpaceDivisionPipeline);

					if (updateMainDrawCommand == 1)
						mainDrawRenderableCount = mainIndirectDrawData.commandBufferCount;
				}

				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, mainIndirectDrawData.indirectCullPipeline);

				updateMainDrawCommand--;
			}

			{
				if (!updateShadowMap)
				{
					updateShadowMap = framesInFlight;
					GlobalRenderer::gRenderInstance.InsertTransferCommand(mainShadowMapManager.shadowMapObjectCountAlloc, sizeof(uint32_t) * 3, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(mainShadowMapManager.shadowMapObjectCountAllocTris, sizeof(uint32_t) * 3, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(mainShadowMapManager.shadowMapCullMeshWriteOffsets, sizeof(uint32_t) * mainIndirectDrawData.commandBufferCount, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(mainShadowMapManager.shadowMapCullDirectLightCount, sizeof(uint32_t) * mainIndirectDrawData.commandBufferCount, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(mainShadowMapManager.shadowMapCullPointLightCount, sizeof(uint32_t) * mainIndirectDrawData.commandBufferCount, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(mainShadowMapManager.shadowMapCullSpotLightCount, sizeof(uint32_t) * mainIndirectDrawData.commandBufferCount, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(mainShadowMapManager.shadowMapCullIndirectArgs, sizeof(uint32_t) * 3, 0, 0);
					GlobalRenderer::gRenderInstance.InsertTransferCommand(mainShadowMapManager.shadowMapCullGridIdentifiers, sizeof(uint32_t) * (mainGrid.numberOfDivision * mainGrid.numberOfDivision * mainGrid.numberOfDivision), 0, 0);
				}

				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, mainShadowMapManager.shadowClippingGridPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, mainShadowMapManager.shadowClippingDirectCountPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, mainShadowMapManager.shadowClippingPointCountPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, mainShadowMapManager.shadowClippingSpotCountPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, mainShadowMapManager.shadowClippingReduceCommandPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, mainShadowMapManager.shadowClippingDirectAssignPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, mainShadowMapManager.shadowClippingPointAssignPipeline);
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, mainShadowMapManager.shadowClippingSpotAssignPipeline);

				updateShadowMap--;
			}

			{
				if (!updateUI)
					updateUI = framesInFlight;

				if (updateUI == framesInFlight)
					GlobalRenderer::gRenderInstance.InsertTransferCommand(globalUIElementsIndirectCountBuffer, sizeof(uint32_t)*2, 0, 0);

				if (localUICount != globalUICount)
				{
					if (updateUI == framesInFlight)
					{
						GlobalRenderer::gRenderInstance.InsertTransferCommand(globalDepthCounts, (DEPTH_MAX + 1) * sizeof(uint32_t), 0, 0);
						GlobalRenderer::gRenderInstance.InsertTransferCommand(globalDepthOffsets, (DEPTH_MAX + 1) * sizeof(uint32_t), 0, 0);
						GlobalRenderer::gRenderInstance.InsertTransferCommand(globalUITextElementsCount, sizeof(uint32_t), 0, 0);
					}

					GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, globalUICountPipeline);

					GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, globalUIPrefixSumPipeline);

					GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, globalUIChildDepthAddPipeline);

					GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, globalUIIndexAssignmentPipeline);

					GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, globalUITextCountPipeline);

					for (int i = 0; i < globalUIMaxDepth; i++)
						GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, globalContainerSizeCalculationPipeline[i]);

					for (int i = 0; i < 2; i++)
						GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, globalContainerPositionCalculationPipeline[i + 1]);

					GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, globalUITextGenerationPipeline);

					if (updateUI == 1)
					{
						localUICount = globalUICount;
					}
				}

				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, globalUICullPipelineIndex);

				updateUI--;
			}

			if (checkCursor)
			{
				GlobalRenderer::gRenderInstance.AddPipelineToComputeQueue(mainComputeQueueIndex, globalUICursorPosition);
			}

			checkCursor = true;

			swcImageIndex = GlobalRenderer::gRenderInstance.BeginFrame(mainPresentationSwapChain);

			if (swcImageIndex != ~0UL)
			{
				if (currentFrameGraphIndex == MSAAShadowMapping)
				{
					GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(smdpd.shadowMapPipeline, currentFrameGraphIndex, 0, 0);

					GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(smdpd.shadowMapTrisPipeline, currentFrameGraphIndex, 0, 0);

					GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(skyboxPipeline, currentFrameGraphIndex, 1, 1);

					GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(debugIndirectDrawData.indirectDrawPipeline, currentFrameGraphIndex, 1, 1);

					GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(mainIndirectDrawData.indirectDrawPipeline, currentFrameGraphIndex, 1, 1);

					GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(mainIndirectDrawData.indirectDrawPipelineTris, currentFrameGraphIndex, 1, 1);

					if (showJoints)
					{
						for (int jointPipeline = 0; jointPipeline < jointMeshPipelinesCount; jointPipeline++)
						{
							GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(jointMeshPipelines[jointPipeline], currentFrameGraphIndex, 1, 1);
						}
					}

					GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(globalUIGlobalIDPipeline, currentFrameGraphIndex, 1, 0);

					GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(globalUIDrawingPipelineIndex, currentFrameGraphIndex, 1, 1);

					GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(globalUITextRenderingPipeline, currentFrameGraphIndex, 1, 1);
				}
				else if (currentFrameGraphIndex == BasicShadow)
				{
					GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(smdpd.shadowMapPipeline, currentFrameGraphIndex, 0, 0);

					GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(smdpd.shadowMapTrisPipeline, currentFrameGraphIndex, 0, 0);

					GlobalRenderer::gRenderInstance.AddPipelineToRPGraphicsQueue(smdpd.fullScreenPipeline, currentFrameGraphIndex, 1, 0);
				}

				GlobalRenderer::gRenderInstance.DrawScene(mainLogicalDevice, mainCommandStreamIndex, swcImageIndex);

				GlobalRenderer::gRenderInstance.SubmitFrame(mainPresentationSwapChain, swcImageIndex);

				GlobalRenderer::gRenderInstance.EndFrame(mainLogicalDevice, mainCommandStreamIndex);

				running = ProcessCommands();

				GlobalRenderer::gRenderInstance.DumpLogger();

			}
			else
			{
				mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Missed image handle during drawing, closing app"));
				running = false;
			}	

			fps();

			frameCounter++;

			mainAppLogger.ProcessMessage();
		}
	}
}

int CreateTexturePools()
{
	std::array<ImageFormat, 4> formats = {
		ImageFormat::DXT1,
		ImageFormat::DXT3,
		ImageFormat::B8G8R8A8,
		ImageFormat::B8G8R8A8_UNORM
	};

	constexpr size_t requestedSize = 128 * MiB;

	for (int i = 0; i < 4; i++)
	{
		ImageMemoryIndex texturePoolHandle = 
			GlobalRenderer::gRenderInstance.CreateImagePool(mainLogicalDevice,
			requestedSize,
			formats[i], MAX_IMAGE_DIM, MAX_IMAGE_DIM, 
				ImageUsageFlagBits::TRANSFER_SRC | ImageUsageFlagBits::TRANSFER_DEST
				| ImageUsageFlagBits::SAMPLED | (i > 2 ? ImageUsageFlagBits::STORAGE : 0),
				MemoryTypeBits::DEVICE_MEMORY_TYPE
		);

		if (ImageMemoryIndex() == texturePoolHandle)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Failed to create a texture image pool"));
			return -1;
		}

		mainDictionary.texturePoolsFormat[i] = formats[i];

		mainDictionary.CreatePoolAllocator(i, requestedSize);

		mainDictionary.texturePoolHandle[i] = texturePoolHandle;
	}

	return 0;
}

bool MoveCamera(double fps)
{
	bool moved = false;

	float stepfactor = 15.0f / static_cast<float>(fps);

	double angleFactor = 15.0 / fps;

	if (camMovements[RIGHT])
	{
		c.ltm.MoveRight(stepfactor);
		moved = true;
	}

	if (camMovements[LEFT])
	{
		c.ltm.MoveRight(-stepfactor);
		moved = true;
	}

	if (camMovements[FORWARD])
	{
		c.ltm.MoveForward(-stepfactor);
		moved = true;
	}

	if (camMovements[BACK])
	{
		c.ltm.MoveForward(stepfactor);
		moved = true;
	}

	if (camMovements[PITCHDOWN])
	{
		c.ltm.PitchLTM(-angleFactor);
		moved = true;
	}

	if (camMovements[PITCHUP])
	{
		c.ltm.PitchLTM(angleFactor);
		moved = true;
	}

	if (camMovements[ROTATEYLEFT])
	{
		c.ltm.RotateAroundUp(angleFactor);
		moved = true;
	}

	if (camMovements[ROTATEYRIGHT])
	{
		c.ltm.RotateAroundUp(-angleFactor);
		moved = true;
	}

	if (moved) UpdateCameraMatrix();

	return moved;
}

void UpdateCameraMatrix()
{
	c.UpdateCamera();

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&c.View, globalBufferLocation, (sizeof(Matrix4f) * 3), 0, TransferType::MEMORY);

	Frustum updatedFrustum = c.camFrustum;

	Vector4f tNormalUnPacked = Vector4f(updatedFrustum.planes[0].planeEquation.x, updatedFrustum.planes[0].planeEquation.y, updatedFrustum.planes[0].planeEquation.z, 0.0);

	Vector4f tNormal4 = Normalize(c.World * tNormalUnPacked);

	Vector4f tPip = c.World * updatedFrustum.planes[0].pointInPlane;

	updatedFrustum.planes[0].ComputePlane(tPip, tNormal4);

	tNormalUnPacked = Vector4f(updatedFrustum.planes[1].planeEquation.x, updatedFrustum.planes[1].planeEquation.y, updatedFrustum.planes[1].planeEquation.z, 0.0);

	tNormal4 = Normalize(c.World * tNormalUnPacked);

	tPip = c.World * updatedFrustum.planes[1].pointInPlane;

	updatedFrustum.planes[1].ComputePlane(tPip, tNormal4);

	tNormalUnPacked = Vector4f(updatedFrustum.planes[2].planeEquation.x, updatedFrustum.planes[2].planeEquation.y, updatedFrustum.planes[2].planeEquation.z, 0.0);

	tNormal4 = Normalize(c.World * tNormalUnPacked);

	tPip = c.World * updatedFrustum.planes[2].pointInPlane;

	updatedFrustum.planes[2].ComputePlane(tPip, tNormal4);

	tNormalUnPacked = Vector4f(updatedFrustum.planes[3].planeEquation.x, updatedFrustum.planes[3].planeEquation.y, updatedFrustum.planes[3].planeEquation.z, 0.0);

	tNormal4 = Normalize(c.World * tNormalUnPacked);

	tPip = c.World * updatedFrustum.planes[3].pointInPlane;

	updatedFrustum.planes[3].ComputePlane(tPip, tNormal4);

	tNormalUnPacked = Vector4f(updatedFrustum.planes[4].planeEquation.x, updatedFrustum.planes[4].planeEquation.y, updatedFrustum.planes[4].planeEquation.z, 0.0);

	tNormal4 = Normalize(c.World * tNormalUnPacked);

	tPip = c.World * updatedFrustum.planes[4].pointInPlane;

	updatedFrustum.planes[4].ComputePlane(tPip, tNormal4);

	tNormalUnPacked = Vector4f(updatedFrustum.planes[5].planeEquation.x, updatedFrustum.planes[5].planeEquation.y, updatedFrustum.planes[5].planeEquation.z, 0.0);

	tNormal4 = Normalize(c.World * tNormalUnPacked);

	tPip = c.World * updatedFrustum.planes[5].pointInPlane;

	updatedFrustum.planes[5].ComputePlane(tPip, tNormal4);

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&updatedFrustum, globalBufferLocation, sizeof(Frustum), (sizeof(Matrix4f) * 3), TransferType::CACHED);
}

ImageMemoryIndex GetPoolIndexByFormat(ImageFormat format, DeviceSlabAllocator** allocator)
{
	ImageMemoryIndex ret{};
	switch (format)
	{
	case ImageFormat::DXT1:
		ret = mainDictionary.texturePoolHandle[0];
		*allocator = &mainDictionary.texturePoolAllocators[0];
		break;
	case ImageFormat::DXT3:
		ret = mainDictionary.texturePoolHandle[1];
		*allocator = &mainDictionary.texturePoolAllocators[1];
		break;
	case ImageFormat::B8G8R8A8:
		ret = mainDictionary.texturePoolHandle[2];
		*allocator = &mainDictionary.texturePoolAllocators[2];
		break;
	case ImageFormat::B8G8R8A8_UNORM:
		ret = mainDictionary.texturePoolHandle[3];
		*allocator = &mainDictionary.texturePoolAllocators[3];
		break;
	default:
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("unhandled texture format"));
		break;
	}
	return ret;
}

void ProcessModelData(ModelData* data, ModelInstanceData* instData, int meshCount, int nodeCount)
{
	struct InternalGeometryMeshAllocation
	{
		int geomDetailsIndex;
		int meshGPUIndex;
		int materialRangeIndices[MAX_SUB_RENDERABLE_TYPES];
		int blendRangeIndices[MAX_SUB_RENDERABLE_TYPES];
	};

	InternalGeometryMeshAllocation* allocatedMeshes = (InternalGeometryMeshAllocation*)GlobaScratchAllocator.Allocate(sizeof(InternalGeometryMeshAllocation) * meshCount);

	for (int i = 0; i < meshCount; i++)
	{
		int geomDetailsIndex = AllocateGPUGeometryDetails(1);

		int meshGPUIndex = AllocateGPUMeshDetails(data[i].renderbaleCount);

		int meshCPUIndex = AllocateCPUMeshDetails(data[i].renderbaleCount);

		if (geomDetailsIndex < 0 ||
			meshGPUIndex < 0 ||
			meshCPUIndex < 0
			)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot Create Geometry and Mesh descriptor indices"));
			mainAppLogger.ProcessMessage();
			return;
		}

		CreateGPUGeometryDetails(geomDetailsIndex, data[i].aabb);

		allocatedMeshes[i].geomDetailsIndex = geomDetailsIndex;
		allocatedMeshes[i].meshGPUIndex = meshGPUIndex;

		for (int j = 0; j < data[i].renderbaleCount; j++)
		{
			int materialHandleIndex = AllocateGPUMaterialData(data[i].materialCount[j]);

			int materialRangeIndex = AllocateGPUMaterialRanges(1);

			int vertexAlloc = vertexBufferAlloc.Allocate(data[i].vertexCount[j] * data[i].vertexSize[j], 16);

			int indexAlloc = indexBufferAlloc.Allocate(data[i].indexCount[j] * data[i].indexType[j], 16);

			if (
				materialHandleIndex < 0 ||
				materialRangeIndex < 0 ||
				indexAlloc < 0 ||
				vertexAlloc < 0
				)
			{
				mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot material and vertex/index data for renderable"));
				mainAppLogger.ProcessMessage();
				return;
			}

			Sphere sphere;

			sphere.sphere = Vector4f(0.0, 0.0, 0.0, 1.0f);

			GlobalRenderer::gRenderInstance.UpdateDriverMemory(data[i].vertices[j], globalVertexBuffer, data[i].vertexCount[j] * data[i].vertexSize[j], vertexAlloc, TransferType::MEMORY);
			GlobalRenderer::gRenderInstance.UpdateDriverMemory(data[i].indices[j], globalIndexBuffer, data[i].indexCount[j] * data[i].indexType[j], indexAlloc, TransferType::MEMORY);

			CreateMeshHandle(
				meshCPUIndex + j, meshGPUIndex + j,
				data[i].modelComponentFlags[j], data[i].vertexCount[j], data[i].vertexSize[j],
				data[i].indexType[j], data[i].indexCount[j], TRIANGLES,
				sphere,
				vertexAlloc, indexAlloc,
				-1, -1
			);

			int textureIter = 0;

			int blendRangesIndex = DEFAULT_GPU_ITEM_ARRAY_INDEX;

			std::array<int, MAX_MATERIALS> materialIndices{};
			std::array<int, MAX_MATERIALS> blendDetails{};

			int blendDetailCount = 0;

			for (int mat = 0; mat < data[i].materialCount[j]; mat++)
			{
				int materialFlag = 0, textureCount = 0, textureStart = -1;

				std::array<int, 5> textureCoordinates{};
				std::array<int, 5> textureImageIndices{};

				if (data[i].materialComponentFlags[mat] & HAS_ALBEDO_MAP)
				{
					materialFlag |= ALBEDOMAPPED;

					int texture = Read2DImageFromFile(data[i].textures[textureIter], data[i].textureTypes[textureIter]);

					int currTex = textureCount++;

					textureImageIndices[currTex] = texture;

					textureCoordinates[currTex] = 0;

					textureIter++;
				}

				if (data[i].materialComponentFlags[mat] & HAS_NORMAL_MAP)
				{
					materialFlag |= TANGENTNORMALMAPPED;

					int texture = Read2DImageFromFile(data[i].textures[textureIter], data[i].textureTypes[textureIter]);

					int currTex = textureCount++;

					textureImageIndices[currTex] = texture;

					textureCoordinates[currTex] = 0;

					textureIter++;
				}
				else if (data[i].hasVertexNormal)
				{
					materialFlag |= VERTEXNORMAL;
				}

				if (textureCount)
				{
					textureStart = AllocateTextureRange(textureCount);

					CreateTextureRange(textureStart, textureImageIndices.data(), textureCoordinates.data(), textureCount);

					int currBlendDetail = blendDetailCount++;

					blendDetails[currBlendDetail] = AllocateGPUBlendDescriptions(1);

					CreateBlendDetails(blendDetails[currBlendDetail], ConstantAlpha, 1.0f);
				}

				CreateMaterial(materialHandleIndex + mat, materialFlag, textureStart, textureCount, data[i].albedoColor[j][mat], data[i].specularColor[j][mat], 1.0, data[i].emissiveColor[j][mat]);
			
				materialIndices[mat] = materialHandleIndex + mat;
			}

			if (blendDetailCount)
			{
				blendRangesIndex = AllocateGPUBlendRanges(1);

				CreateBlendRange(blendRangesIndex, blendDetails.data(), blendDetailCount);
			}
			
			allocatedMeshes[i].blendRangeIndices[j] = blendRangesIndex;

			allocatedMeshes[i].materialRangeIndices[j] = materialRangeIndex;

			CreateMaterialRange(materialRangeIndex, data[i].materialCount[j], materialIndices.data());
		}
	}

	for (int i = 0; i < nodeCount; i++)
	{
		Matrix4f meshTranslate = Identity4f();

		int meshIndex = instData[i].meshInstanceIndex;

		meshTranslate.axes.translate = { instData[i].translation.x, instData[i].translation.y, instData[i].translation.z, 1.0 };

		int geomRenderableCPUDataIndex = AllocateCPUGeometryInstances(1);

		int gpuGeomRenderable = AllocateGPUGeometryInstances(1);

		int gpuMeshRendrables = AllocateGPUMeshRenderable(data[meshIndex].renderbaleCount);

		int cpuMeshRenderable = AllocateCPUMeshRenderable(data[meshIndex].renderbaleCount);

		if (geomRenderableCPUDataIndex < 0 ||
			gpuGeomRenderable < 0 ||
			gpuMeshRendrables < 0 ||
			cpuMeshRenderable < 0)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot Create Geometry and Mesh Renderable indices"));
			mainAppLogger.ProcessMessage();
			return;
		}

		RenderableGeomCPUData* geomRendCPUData = renderablesGeomObjects.Get(geomRenderableCPUDataIndex);

		geomRendCPUData->renderableMeshStart = gpuMeshRendrables;

		geomRendCPUData->renderableMeshCount = data[meshIndex].renderbaleCount;

		geomRendCPUData->geomIndex = gpuGeomRenderable;

		for (int j = 0; j < data[meshIndex].renderbaleCount; j++)
		{
			CreateRenderable(cpuMeshRenderable + j, gpuMeshRendrables + j, Identity4f(), gpuGeomRenderable, 
				allocatedMeshes[meshIndex].materialRangeIndices[j], 1, allocatedMeshes[i].blendRangeIndices[j], allocatedMeshes[meshIndex].meshGPUIndex + j, 1);
		}

		CreateGPUGeometryRenderable(gpuGeomRenderable, meshTranslate, allocatedMeshes[meshIndex].geomDetailsIndex, geomRendCPUData->renderableMeshStart, geomRendCPUData->renderableMeshCount);
	}
}

void LoadPreprocessedMesh(const StringView& file)
{
	ModelData* data;

	ModelInstanceData* instData;

	int meshCount = 0, nodeCount = 0;

	int ret = LoadModelDataFile(file, &GlobaScratchAllocator, &data, &meshCount, &instData, &nodeCount);

	if (!ret && meshCount > 0)
	{
		ProcessModelData(data, instData, meshCount, nodeCount);

		mainAppLogger.AddLogMessage(LOGINFO, STRING_VIEW_FROM_LITERAL("Created Preprocessed Mesh Objects"));
	}
}

void LoadGLB(const StringView& file)
{
	ModelData* data;

	ModelInstanceData* instData;

	int meshCount = 0, nodeCount = 0;

	int ret = LoadGLBModel(file, nullptr, &GlobaScratchAllocator, &data, &meshCount, &instData, &nodeCount);

	if (!ret && meshCount > 0)
	{
		ProcessModelData(data, instData, meshCount, nodeCount);

		mainAppLogger.AddLogMessage(LOGINFO, STRING_VIEW_FROM_LITERAL("Created GLB Objects"));
	}
}

void CreateCornerWall(float width, float height, float xDiv, float yDiv)
{
	Sphere sphere;

	sphere.sphere = Vector4f(0.0, 0.0, 0.0, width);

	VertexInputDescription inputDescription[2];

	inputDescription[0].byteoffset = 12;
	inputDescription[0].format = ComponentFormatType::R32G32B32A32_SFLOAT;
	inputDescription[0].vertexusage = VertexUsage::POSITION;

	inputDescription[1].byteoffset = 0;
	inputDescription[1].format = ComponentFormatType::R32G32B32_SFLOAT;
	inputDescription[1].vertexusage = VertexUsage::NORMAL;

	AxisBox box;

	xDiv = MAX(xDiv, 1.0f);
	yDiv = MAX(yDiv, 1.0f);

	int vertexCount = (int)(xDiv+1.0f) * (int)(yDiv+1.0f);

	float xStart = -width / 2.0f;
	float xEnd = width / 2.0f;
	float zStart = -height / 2.0f;
	float zEnd = height / 2.0f;

	struct GridVertex
	{
		Vector3f normal;
		Vector4f pos;
	};

	int vertexTotalSize = vertexCount * sizeof(GridVertex);

	GridVertex* poses = (GridVertex*)AppInstanceTempAllocator.CAllocate(vertexTotalSize, 16);

	box.min = Vector4f(xStart, 0.0f, zStart, 1.0);
	box.max = Vector4f(xEnd, 1.0f, zEnd, 1.0);

	Vector3f xstep = Vector3f(width / xDiv, 0.0, 0.0);
	Vector3f ystep = Vector3f(0.0, 0.0, height / yDiv);

	Vector3f base = Vector3f(xStart, 0.0f, zStart);

	int index = 0;

	int totalRow = (int)(yDiv + 1.0f);
	int totalColumn = (int)(xDiv + 1.0f);

	for (float i = 0; i < (float)totalRow; i++)
	{
		for (float j = 0; j < (float)totalColumn; j++)
		{
			Vector3f where = base + (xstep * j);
			poses[index].pos = Vector4f(where.x, where.y, where.z, 1.0);
			poses[index++].normal = Vector3f(0.0, 1.0, 0.0);
		}

		base =  base + (ystep);
	}

	int16_t indexCount = (totalRow * totalColumn) + ((totalColumn - 2) * 2);

	int16_t* indices = (int16_t*)AppInstanceTempAllocator.CAllocate(indexCount * 2, 2);

	int indicesAlloc = 0;

	for (int j = 0; j < (int)xDiv; j++)
	{
		int16_t topleft = (j);
		int16_t topright = (j + 1);
		int16_t bottomleft = j + totalColumn;
		int16_t bottomright = (j + 1) + totalColumn;

		indices[indicesAlloc++] = topleft;
		indices[indicesAlloc++] = topright;
		indices[indicesAlloc++] = bottomleft;
		indices[indicesAlloc++] = bottomright;
	}

	for (int i = 1; i < (int)yDiv; i++)
	{
		int16_t stitch1 = (totalColumn - 1) + (totalColumn * i);
		int16_t stitch2 = (totalColumn * i);

		indices[indicesAlloc++] = stitch1;
		indices[indicesAlloc++] = stitch2;

		for (int j = 0; j < (int)xDiv; j++)
		{

			int16_t topleft = (j) + (totalColumn * i);
			int16_t topright = (j + 1) + (totalColumn * i);
			int16_t bottomleft = j + (totalColumn * i+1);
			int16_t bottomright = (j + 1) + (totalColumn*i+1);

			indices[indicesAlloc++] = topleft;
			indices[indicesAlloc++] = topright;
			indices[indicesAlloc++] = bottomleft;
			indices[indicesAlloc++] = bottomright;
		}
	}

	int compressedSize = sizeof(GridVertex), vertexFlags = POSITION4 | NORMAL;

	//void* compPoses = (void*)AppInstanceTempAllocator.CAllocate(vertexCount * compressedSize, 16);

	//int totalDataSize = CompressMeshFromVertexStream(inputDescription, 2, sizeof(GridVertex), vertexCount, box, poses, compPoses, &compressedSize, &vertexFlags);

	Matrix4f sideFrontPanel = CreateRotationMatrixMat4(Vector3f(0.0f, 0.0f, 1.0), DegToRad(-90.0f));

	sideFrontPanel.axes.translate = Vector4f(10.0f, 3.0, -5.0, 1.0);

	Matrix4f backPanel = CreateRotationMatrixMat4(Vector3f(1.0f, 0.0f, 0.0), DegToRad(-90.0f));

	backPanel.axes.translate = Vector4f(5.0f, 3.0, -10.0, 1.0);

	Matrix4f floorPanel = Identity4f();

	floorPanel.axes.translate = { 5.0f, -2.0, -5.0, 1.0 };

	auto& rendInst = GlobalRenderer::gRenderInstance;

	int geomDetailsIndex = -1, meshGPUIndex = -1, meshCPUIndex = -1;

	geomDetailsIndex = AllocateGPUGeometryDetails(1);

	meshGPUIndex = AllocateGPUMeshDetails(1);

	meshCPUIndex = AllocateCPUMeshDetails(1);

	int geomRenderableCPUDataIndex = AllocateCPUGeometryInstances(1);

	int gpuGeomRenderable = AllocateGPUGeometryInstances(1);

	int gpuMeshRendrables = AllocateGPUMeshRenderable(3);

	int cpuMeshRenderable = AllocateCPUMeshRenderable(3);

	int materialHandleIndex = AllocateGPUMaterialData(1);

	int materialRangeIndex = AllocateGPUMaterialRanges(1);

	int vertexAlloc = vertexBufferAlloc.Allocate(compressedSize * vertexCount, 16);

	int indexAlloc = indexBufferAlloc.Allocate(indexCount * sizeof(uint16_t), 16);

	if (geomDetailsIndex < 0 || 
		meshGPUIndex < 0 || 
		meshCPUIndex < 0 || 
		geomRenderableCPUDataIndex < 0 || 
		gpuGeomRenderable < 0 || 
		gpuMeshRendrables < 0 || 
		cpuMeshRenderable < 0 ||
		materialHandleIndex < 0 ||
		materialRangeIndex < 0 ||
		indexAlloc < 0 ||
		vertexAlloc < 0
	)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot create corner object"));
		mainAppLogger.ProcessMessage();
		return;
	}

	CreateGPUGeometryDetails(geomDetailsIndex, box);

	CreateMeshHandle(
		meshCPUIndex, meshGPUIndex, 
		vertexFlags, vertexCount, compressedSize, 
		2, indexCount, TRISTRIPS,
		sphere, 
		vertexAlloc, indexAlloc,
		-1, -1
	);

	rendInst.UpdateDriverMemory(poses, globalVertexBuffer, vertexCount * compressedSize, vertexAlloc, TransferType::CACHED);
	rendInst.UpdateDriverMemory(indices, globalIndexBuffer, indexCount * 2, indexAlloc, TransferType::CACHED);

	CreateMaterial(materialHandleIndex, VERTEXNORMAL, -1, 0, Vector4f(1.0, 0.0, 0.0, 1.0), Vector4f(.025, .025, .025, 1.0), 1.0, Vector4f(.04, .06, 0.08, 1.0));

	CreateMaterialRange(materialRangeIndex, 1, &materialHandleIndex);

	RenderableGeomCPUData* geomRendCPUData = renderablesGeomObjects.Get(geomRenderableCPUDataIndex);

	geomRendCPUData->renderableMeshStart = gpuMeshRendrables;

	geomRendCPUData->renderableMeshCount = 3;

	geomRendCPUData->geomIndex = gpuGeomRenderable;

	CreateGPUGeometryRenderable(gpuGeomRenderable, Identity4f(), geomDetailsIndex, geomRendCPUData->renderableMeshStart, geomRendCPUData->renderableMeshCount);

	CreateRenderable(cpuMeshRenderable, gpuMeshRendrables, floorPanel, gpuGeomRenderable, materialRangeIndex, 1, DEFAULT_GPU_ITEM_ARRAY_INDEX, meshGPUIndex, 1);

	CreateRenderable(cpuMeshRenderable + 1, gpuMeshRendrables + 1, sideFrontPanel, gpuGeomRenderable, materialRangeIndex, 1, DEFAULT_GPU_ITEM_ARRAY_INDEX, meshGPUIndex, 1);
	
	CreateRenderable(cpuMeshRenderable + 2, gpuMeshRendrables +2, backPanel, gpuGeomRenderable, materialRangeIndex, 1, DEFAULT_GPU_ITEM_ARRAY_INDEX, meshGPUIndex, 1);

	mainAppLogger.AddLogMessage(LOGINFO, STRING_VIEW_FROM_LITERAL("Created Corner Object"));

	return;
}

void CreateJointVisualData()
{
	uint16_t Indices[24] = {
		// bottom pyramid (root to base)
		0, 1, 2,
		0, 2, 3,
		0, 3, 4,
		0, 4, 1,
		// top pyramid (base to tip)
		5, 2, 1,
		5, 3, 2,
		5, 4, 3,
		5, 1, 4,
	};

	struct MyVertex
	{
		Vector4f pos;
		Vector4f color;
	};

	MyVertex Verts[6] =
	{
		{ Vector4f(0.0f, 0.0f, 0.0f, 1.0f), Vector4f(1.0f, 0.0f, 1.0f, 1.0f) },
		{ Vector4f(0.1f, 0.2f, 0.1f, 1.0f), Vector4f(1.0f, 0.0f, 1.0f, 1.0f) },
		{ Vector4f(-0.1f, 0.2f, 0.1f, 1.0f), Vector4f(1.0f, 0.0f, 1.0f, 1.0f) },
		{ Vector4f(-0.1f, 0.2f, -0.1f, 1.0f), Vector4f(1.0f, 0.0f, 1.0f, 1.0f) },
		{ Vector4f(0.1f, 0.2f, -0.1f, 1.0f), Vector4f(1.0f, 1.0f, 0.0f, 1.0f) },
		{ Vector4f(0.0f, 1.0f,  0.0f, 1.0f), Vector4f(1.0f, 1.0f, 0.0f, 1.0f) },
	};


	auto& rendInst = GlobalRenderer::gRenderInstance;

	jointMeshVertexAlloc = rendInst.GetAllocFromBuffer(mainDeviceBuffer, sizeof(Verts), 1, 64, AllocationType::STATIC, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, globalVertexBuffer, &vertexBufferAlloc);
	jointMeshIndexAlloc = rendInst.GetAllocFromBuffer(mainDeviceBuffer, sizeof(Indices), 1, 64, AllocationType::STATIC, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, globalIndexBuffer, &indexBufferAlloc);

	rendInst.UpdateDriverMemory(Verts, jointMeshVertexAlloc, sizeof(Verts), 0, TransferType::CACHED);
	rendInst.UpdateDriverMemory(Indices, jointMeshIndexAlloc, sizeof(Indices), 0, TransferType::CACHED);

	mainAppLogger.AddLogMessage(LOGINFO, STRING_VIEW_FROM_LITERAL("Created Joint Object"));

	globalJointCreated = 1;
}

void CreateJointVisualObject(int numberOfJoints, uint32_t startingLocation)
{
	if (!globalJointCreated)
		return;

	if (jointMeshPipelinesCount >= MAX_JOINT_VISUALIZERS)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many joint visualizer objects"));
		return;
	}

	ShaderResourceSetContext lContext{ &mainAppLogger, false };

	int jointIndex = jointMeshPipelinesCount++;

	jointMeshStaringLocations[jointIndex] = startingLocation;

	ShaderResourceSetBuilder camJointData = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[JOINTVISUAL], 0, MAX_FRAMES_IN_FLIGHT);
	ShaderResourceSetBuilder JointDesc = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[JOINTVISUAL], 1, MAX_FRAMES_IN_FLIGHT);

	camJointData.BindBufferToShaderResource(&lContext, &globalBufferLocation, 0, 1, 0);
	JointDesc.UploadConstant(&lContext, &jointMeshStaringLocations[jointIndex], 0);
	JointDesc.BindBufferToShaderResource(&lContext,  &jointMeshWorldMatrix, 0, 1, 0);
	JointDesc.BindBufferView(&lContext, &jointMeshParentIndices, 0, 1, 1);

	if (lContext.contextFailed)
	{
		lContext.contextLogger->ProcessMessage();
		return;
	}

	std::array<ShaderResourceSetHandle, 2> Descs = { camJointData(),
													JointDesc() };

	GraphicsIntermediaryPipelineInfo jointInfo = {
		
		.vertexBufferHandle = jointMeshVertexAlloc,
		.vertexCount = 6,
		.pipelinename = pipelineHandles[JOINTVISUAL],
		.descCount = 2,
		.descriptorsetid = Descs.data(),
		.indexBufferHandle = jointMeshIndexAlloc,
		.indexCount = 32,
		.instanceCount = (uint32_t)numberOfJoints,
		.indexSize = 2,
		.indirectAllocation = ~0,
		.indirectDrawCount = 0,
		.indirectCountAllocation = ~0
	};

	jointMeshPipelines[jointIndex] = GlobalRenderer::gRenderInstance.CreateGraphicsPipelineObject(&jointInfo);
}


void CreateCrateObject()
{
	VertexInputDescription inputDescription[7];

	inputDescription[0].byteoffset = 52;
	inputDescription[0].format = ComponentFormatType::R32G32B32A32_SFLOAT;
	inputDescription[0].vertexusage = VertexUsage::POSITION;

	inputDescription[1].byteoffset = 36;
	inputDescription[1].format = ComponentFormatType::R32G32B32A32_SFLOAT;
	inputDescription[1].vertexusage = VertexUsage::COLOR0;

	inputDescription[2].byteoffset = 8;
	inputDescription[2].format = ComponentFormatType::R32G32B32_SFLOAT;
	inputDescription[2].vertexusage = VertexUsage::NORMAL;

	inputDescription[3].byteoffset = 0;
	inputDescription[3].format = ComponentFormatType::R32G32_SFLOAT;
	inputDescription[3].vertexusage = VertexUsage::TEX0;

	inputDescription[4].byteoffset = 20;
	inputDescription[4].format = ComponentFormatType::R32G32B32A32_SFLOAT;
	inputDescription[4].vertexusage = VertexUsage::TANGENTS;

	uint16_t BoxIndices[52] = {
		2,  1,  0, 1, 
		1,  2,  3, 3, 4,
		4,  5,  6, 6,
		7,  6,  5, 5, 8,
		8,  9,  10, 10,
		11, 10, 9, 9, 14,
	   14, 13, 12, 13,
	   13, 14, 15, 15, 18,
	   18, 17, 16, 17,
	   17, 18, 19, 19, 20,
	   20, 21, 22, 22,
	   23, 22, 21
	};

	Vector4f BoxVerts[24] =
	{
		Vector4f(1.0,  1.0,  1.0, 1.0),
		Vector4f(1.0,  1.0, -1.0, 1.0),
		Vector4f(1.0, -1.0,  1.0, 1.0),
		Vector4f(1.0, -1.0, -1.0, 1.0),
		Vector4f(-1.0,  1.0,  1.0, 1.0),
		Vector4f(-1.0,  1.0, -1.0, 1.0),
		Vector4f(-1.0, -1.0,  1.0, 1.0),
		Vector4f(-1.0, -1.0, -1.0, 1.0),
		Vector4f(-1.0,  1.0,  1.0, 1.0),
		Vector4f(1.0,  1.0,  1.0, 1.0),
		Vector4f(-1.0,  1.0, -1.0, 1.0),
		Vector4f(1.0,  1.0, -1.0, 1.0),
		Vector4f(-1.0, -1.0,  1.0, 1.0),
		Vector4f(1.0, -1.0,  1.0, 1.0),
		Vector4f(-1.0, -1.0, -1.0, 1.0),
		Vector4f(1.0, -1.0, -1.0, 1.0),
		Vector4f(-1.0,  1.0,  1.0, 1.0),
		Vector4f(1.0,  1.0,  1.0, 1.0),
		Vector4f(-1.0, -1.0,  1.0, 1.0),
		Vector4f(1.0, -1.0,  1.0, 1.0),
		Vector4f(-1.0,  1.0, -1.0, 1.0),
		Vector4f(1.0,  1.0, -1.0, 1.0),
		Vector4f(-1.0, -1.0, -1.0, 1.0),
		Vector4f(1.0, -1.0, -1.0, 1.0)
	};


	Vector4f BoxColors[24] =
	{
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),

	
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),

		
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),

		
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),

		
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),

		
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1),
		Vector4f(1,1,1,1)
	};


	Vector2f texturesCoordinate[24] = {
		Vector2f(1.0, 0.0),
		Vector2f(0.0, 0.0),
		Vector2f(1.0, 1.0),
		Vector2f(0.0, 1.0),
		Vector2f(1.0, 0.0),
		Vector2f(0.0, 0.0),
		Vector2f(1.0, 1.0),
		Vector2f(0.0, 1.0),
		Vector2f(1.0, 0.0),
		Vector2f(0.0, 0.0),
		Vector2f(1.0, 1.0),
		Vector2f(0.0, 1.0),
		Vector2f(1.0, 0.0),
		Vector2f(0.0, 0.0),
		Vector2f(1.0, 1.0),
		Vector2f(0.0, 1.0),
		Vector2f(1.0, 0.0),
		Vector2f(0.0, 0.0),
		Vector2f(1.0, 1.0),
		Vector2f(0.0, 1.0),
		Vector2f(1.0, 0.0),
		Vector2f(0.0, 0.0),
		Vector2f(1.0, 1.0),
		Vector2f(0.0, 1.0),
	};

	Vector3f totalNormals[24];
	Vector4f tangents[24];

	CreateBitTangentFromNormalTristrips(BoxVerts, texturesCoordinate, BoxIndices, 52, 24, tangents, totalNormals, &AppInstanceTempAllocator);

	struct MyVertex
	{
		Vector2f texCoords;
		Vector3f normal;
		Vector4f tangent;
		Vector4f color;
		Vector4f pos;
	};

	MyVertex compVerts[24];

	AxisBox BOX =
	{
		.min = Vector4f(-1.0, -1.0, -1.0, 0.0),
		.max = Vector4f(1.0, 1.0, 1.0, 0.0),
	};

	for (int i = 0; i < 24; i++)
	{
		compVerts[i].pos = BoxVerts[i];
		compVerts[i].color = BoxColors[i];
		compVerts[i].normal = totalNormals[i];
		compVerts[i].texCoords = texturesCoordinate[i];
		compVerts[i].tangent = tangents[i];
	}

	int compressedSize = GetCompressedSize(inputDescription, 5), vertexFlags = COMPRESSED | POSITION4 | COLOR | NORMAL | TEXTURE0 | TANGENT;

	void* compressedVertexData = AppInstanceTempAllocator.Allocate(compressedSize * 24, 16);

	int totalDataSize = CompressMeshFromVertexStream(inputDescription, 5, sizeof(MyVertex), 24, BOX, compVerts, compressedVertexData, &compressedSize, &vertexFlags);

	auto& rendInst = GlobalRenderer::gRenderInstance;

	Matrix4f crateMatrix = Identity4f();

	crateMatrix.axes.translate = Vector4f(-10.0, 5.0, 0.0f, 1.0f);

	Sphere sphere;

	sphere.sphere = Vector4f(0.0, 0.0, 0.0, 1.5f);

	StringView blendname = STRING_VIEW_FROM_LITERAL("blendmap.dds");

	StringView skyname = STRING_VIEW_FROM_LITERAL("sky.dds");

	StringView normalmapname = STRING_VIEW_FROM_LITERAL("wnn2.dds");

	StringView albedomapname = STRING_VIEW_FROM_LITERAL("WNN.dds");

	int albedoMapped = Read2DImageFromFile(albedomapname, DDS);
	int normalMapped = Read2DImageFromFile(normalmapname, DDS);
	int blendMapped = Read2DImageFromFile(blendname, DDS);
	int skymapped = Read2DImageFromFile(skyname, DDS);

	if (-1 == skymapped || -1 == albedoMapped || -1 == normalMapped  || -1 == blendMapped)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot create crate object"));
		mainAppLogger.ProcessMessage();
		return;
	}

	int materialRangeCount = 2;

	int geomDetailsIndex = -1, meshGPUIndex = -1, meshCPUIndex = -1;

	geomDetailsIndex = AllocateGPUGeometryDetails(1);

	meshGPUIndex = AllocateGPUMeshDetails(1);

	meshCPUIndex = AllocateCPUMeshDetails(1);

	int cpuGeomRenderable = AllocateCPUGeometryInstances(1);

	int gpuGeomRenderable = AllocateGPUGeometryInstances(1);

	int gpuMeshRenderable = AllocateGPUMeshRenderable(1);

	int cpuMeshRenderable = AllocateCPUMeshRenderable(1);

	int materialHandleIndex = AllocateGPUMaterialData(materialRangeCount);

	int materialRangeIndex = AllocateGPUMaterialRanges(materialRangeCount);

	int blendDetailsIndex = AllocateGPUBlendDescriptions(2);

	int blendRangesIndex = AllocateGPUBlendRanges(2);

	int vertexAlloc = vertexBufferAlloc.Allocate(compressedSize * 24, 16);
	int indexAlloc = indexBufferAlloc.Allocate(sizeof(BoxIndices), 64);

	if (geomDetailsIndex < 0 || 
		meshGPUIndex < 0 || 
		meshCPUIndex < 0 || 
		cpuGeomRenderable < 0 || 
		gpuGeomRenderable < 0 || 
		gpuMeshRenderable < 0 || 
		cpuMeshRenderable < 0 || 
		materialHandleIndex < 0 ||
		materialRangeIndex < 0 ||
		blendDetailsIndex < 0 ||
		blendRangesIndex < 0 ||
		vertexAlloc < 0 ||
		indexAlloc < 0)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot create crate object"));
		mainAppLogger.ProcessMessage();
		return;
	}

	CreateBlendDetails(blendDetailsIndex, ConstantAlpha, 1.0f);
	CreateBlendDetails(blendDetailsIndex + 1, BlendMap, blendMapped, 0);

	std::array blendIndices = { blendDetailsIndex, blendDetailsIndex + 1 };

	CreateBlendRange(blendRangesIndex, blendIndices.data(), 2);

	std::array textureHandles = { albedoMapped, normalMapped, skymapped };

	std::array textureCoordIndices = { 0, 0, 0 };

	int albedoNormalTRange = AllocateTextureRange(2);

	int skyMappedRange = AllocateTextureRange(1);

	CreateTextureRange(albedoNormalTRange, textureHandles.data(), textureCoordIndices.data(), 2);
	CreateTextureRange(skyMappedRange, textureHandles.data()+2, textureCoordIndices.data()+2, 1);

	CreateMaterial(materialHandleIndex, ALBEDOMAPPED | TANGENTNORMALMAPPED, albedoNormalTRange, 2, Vector4f(1.0, 1.0, 1.0, 1.0), Vector4f(.025, .025, .025, 1.0), 3.0, Vector4f(.04, .06, 0.08, 1.0));

	CreateMaterial(materialHandleIndex + 1, ALBEDOMAPPED, skyMappedRange, 1, Vector4f(1.0, 1.0, 1.0, 1.0), Vector4f(.180, .180, .180, 1.0), 256.0, Vector4f(.04, .06, 0.08, 1.0));

	std::array<int, 2> materialIDs = { materialHandleIndex, materialHandleIndex + 1 };

	CreateMaterialRange(materialRangeIndex, materialRangeCount, materialIDs.data());

	CreateGPUGeometryDetails(geomDetailsIndex, BOX);
	
	CreateMeshHandle(
		meshCPUIndex, meshGPUIndex,
		vertexFlags, 24, 
		compressedSize, 
		2, 52, TRISTRIPS,
		sphere, 
		vertexAlloc, indexAlloc,
		-1, -1
	);

	RenderableGeomCPUData* rendGeomCPUData = renderablesGeomObjects.Get(cpuGeomRenderable);

	rendGeomCPUData->renderableMeshStart = gpuMeshRenderable;

	rendGeomCPUData->renderableMeshCount = 1;

	rendGeomCPUData->geomIndex = gpuGeomRenderable;

	CreateGPUGeometryRenderable(gpuGeomRenderable, crateMatrix, geomDetailsIndex, rendGeomCPUData->renderableMeshStart, rendGeomCPUData->renderableMeshCount);

	CreateRenderable(cpuMeshRenderable, gpuMeshRenderable, Identity4f(), gpuGeomRenderable, materialRangeIndex, materialRangeCount, blendRangesIndex, meshGPUIndex, 1);
	
	rendInst.UpdateDriverMemory(compressedVertexData, globalVertexBuffer, compressedSize * 24,  vertexAlloc, TransferType::CACHED);
	rendInst.UpdateDriverMemory(BoxIndices, globalIndexBuffer,  sizeof(BoxIndices),  indexAlloc, TransferType::CACHED);

	mainAppLogger.AddLogMessage(LOGINFO, STRING_VIEW_FROM_LITERAL("Created Crate Object"));
}

void SMBGeometricalObject(SMBGeoChunk* geoDef, SMBFile* file, int textureBase, int arenaIndex)
{
	auto& rendInst = GlobalRenderer::gRenderInstance;

	uint32_t frames = MAX_FRAMES_IN_FLIGHT;

	int meshCount = geoDef->numRenderables;

	int geomDetailsIndex = -1, meshGPUIndex = -1, meshCPUIndex = -1;

	geomDetailsIndex = AllocateGPUGeometryDetails(1);

	meshGPUIndex = AllocateGPUMeshDetails(meshCount);

	meshCPUIndex = AllocateCPUMeshDetails(meshCount);

	int cpuGeomRenderable = AllocateCPUGeometryInstances(1);

	int gpuGeomRenderable = AllocateGPUGeometryInstances(1);

	int gpuMeshRenderable = AllocateGPUMeshRenderable(meshCount);

	int cpuMeshRenderable = AllocateCPUMeshRenderable(meshCount);

	int materialHandleIndex = AllocateGPUMaterialData(meshCount);

	int materialRangeIndex = AllocateGPUMaterialRanges(meshCount);

	int blendDetailsIndex = AllocateGPUBlendDescriptions(1);

	int blendRangesIndex = AllocateGPUBlendRanges(1);

	if (geomDetailsIndex < 0 || 
		meshGPUIndex < 0 || 
		meshCPUIndex < 0 || 
		cpuGeomRenderable < 0 || 
		gpuGeomRenderable < 0 || 
		gpuMeshRenderable < 0 || 
		cpuMeshRenderable < 0 ||
		materialHandleIndex < 0 ||
		materialRangeIndex < 0 ||
		blendDetailsIndex < 0 ||
		blendRangesIndex < 0)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot smb object"));
		mainAppLogger.ProcessMessage();
		return;
	}

	CreateBlendDetails(blendDetailsIndex, ConstantAlpha, 1.0f);

	CreateBlendRange(blendRangesIndex, &blendDetailsIndex, 1);

	CreateGPUGeometryDetails(geomDetailsIndex, geoDef->axialBox);

	RenderableGeomCPUData* rendGeomCPUData = renderablesGeomObjects.Get(cpuGeomRenderable);

	rendGeomCPUData->renderableMeshStart = gpuMeshRenderable;
	
	rendGeomCPUData->renderableMeshCount = meshCount;

	rendGeomCPUData->geomIndex = gpuGeomRenderable;

	int base = textureBase;

	Matrix4f geomSpecificData;

	geomSpecificData = Identity4f();

	geomSpecificData.axes.translate = Vector4f(0.f, 0.f, 0.f, 1.0f);

	Matrix4f rotation = CreateRotationMatrixMat4(Vector3f(1.0f, 0.0f, 0.0f), DegToRad(90.0f));

	geomSpecificData = geomSpecificData * rotation;

	CreateGPUGeometryRenderable(gpuGeomRenderable, geomSpecificData, geomDetailsIndex, gpuMeshRenderable, meshCount);

	for (int i = 0; i < meshCount; i++)
	{
		SMBVertexTypes type = geoDef->vertexTypes[i];

		int vertexCount = geoDef->verticesCount[i];

		int indexCount = geoDef->indicesCount[i];

		size_t vertexSize = 0;
		
		void* vertexData = nullptr;

		int decompressed = 0;

		switch (type)
		{
		case PosPack6_CNorm_C16Tex1_Bone2:
			if (decompressed)
				vertexSize = sizeof(Vertex_PosPack6_CNorm_C16Tex1_Bone2);
			else
				vertexSize = sizeof(CVertex_PosPack6_CNorm_C16Tex1_Bone2);
			break;
		case PosPack6_C16Tex2_Bone2:
			if (decompressed)
				vertexSize = sizeof(Vertex_PosPack6_C16Tex2_Bone2);
			else
				vertexSize = sizeof(CVertex_PosPack6_C16Tex2_Bone2);
			break;
		case PosPack6_C16Tex1_Bone2:
			if (decompressed)
				vertexSize = sizeof(Vertex_PosPack6_C16Tex1_Bone2);
			else
				vertexSize = sizeof(CVertex_PosPack6_C16Tex1_Bone2);
			break;
		default:
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Unhandled vertex type"));
			break;
		}

		vertexData = (void*)vertexAndIndicesAlloc.Allocate(vertexSize * vertexCount, 4);

		SMBCopyVertexData(geoDef, i, file, vertexData, decompressed, &SMBThreadedFileInputAllocators[arenaIndex]);

		int vertexFlags = 0;

		switch (type)
		{
		case PosPack6_CNorm_C16Tex1_Bone2:
		{
			vertexFlags = POSITION4 | TEXTURE0 | NORMAL | BONES2;
			break;
		}
		case PosPack6_C16Tex2_Bone2:
		{
			vertexFlags = POSITION4 | TEXTURE0 | TEXTURE1 | BONES2;
			break;
		}
		case PosPack6_C16Tex1_Bone2:
		{
			vertexFlags = POSITION4 | TEXTURE0 | BONES2;
			break;
		}
		}

		if (!decompressed)
		{
			vertexFlags |= COMPRESSED;
		}
		
		uint16_t* indices = (uint16_t*)vertexAndIndicesAlloc.Allocate(sizeof(uint16_t) * indexCount);

		SMBCopyIndices(geoDef, i, file, indices);

		int vertexAlloc = vertexBufferAlloc.Allocate(vertexSize * vertexCount, 16);

		int indexAlloc = indexBufferAlloc.Allocate(sizeof(uint16_t) * indexCount, 2);
		
		rendInst.UpdateDriverMemory(indices, globalIndexBuffer, sizeof(uint16_t) * indexCount,  indexAlloc, TransferType::MEMORY);

		rendInst.UpdateDriverMemory(vertexData, globalVertexBuffer, vertexSize * vertexCount,  vertexAlloc, TransferType::MEMORY);
		
		int textureStart = base;
		int textureCount = geoDef->materialsCount[i];

		base += textureCount;

		std::array<int, 5> textureHandles{}, textureCoords{};

		for (int tex = 0; tex < textureCount; tex++)
		{
			textureHandles[tex] = textureStart + tex;
			textureCoords[tex] = tex;
		}

		int textureRange = AllocateTextureRange(textureCount);

		CreateTextureRange(textureRange, textureHandles.data(), textureCoords.data(), textureCount);

		CreateMaterial(
			materialHandleIndex + i,
			ALBEDOMAPPED | ((textureCount > 1) ? WORLDNORMALMAPPED : type == PosPack6_C16Tex1_Bone2 ? 0 : VERTEXNORMAL), 
			textureRange,
			textureCount, 
			Vector4f(1.0, 1.0, 1.0, 1.0), 
			Vector4f(.01, .01, .01, 1.0), 1.5, 
			Vector4f(0.0, 0.0, 0.0, 1.0)
		);

		int outMaterialHandle = materialHandleIndex + i;
		int materialRangeCount = 1;
		
		CreateMaterialRange(materialRangeIndex + i, materialRangeCount, &outMaterialHandle);
		
		CreateMeshHandle(
			meshCPUIndex + i, meshGPUIndex + i,
			vertexFlags, vertexCount, 
			vertexSize, 2, 
			indexCount, TRISTRIPS,
			geoDef->spheres[i], 
			vertexAlloc, indexAlloc,
			vertexAndIndicesAlloc.OffsetInAllocator(vertexData), vertexAndIndicesAlloc.OffsetInAllocator(indices)
		);

		CreateRenderable(cpuMeshRenderable + i, gpuMeshRenderable + i, Identity4f(), gpuGeomRenderable, materialRangeIndex + i, materialRangeCount, blendRangesIndex, meshGPUIndex + i, 1);
	}

	CreateSphereDebugStruct(geoDef->axialBox, 24, Vector4f(1.0, 1.0, 1.0, 1.0), Vector4f(0.0, 1.0, 0.0, 0.0));

	CreateAABBDebugStruct(geoDef->axialBox, Vector4f(1.0, 1.0, 1.0, 1.0), Vector4f(1.5, 0.5, 1.0, 0.0));

	mainAppLogger.AddLogMessage(LOGINFO, STRING_VIEW_FROM_LITERAL("Created SMB Object"));
}


int CreateSphereDebugStruct(const Sphere& sphere, uint32_t count, const Vector4f& scale, const Vector4f& color)
{
	return CreateSphereDebugStruct(Vector3f(sphere.sphere.x, sphere.sphere.y, sphere.sphere.z), sphere.sphere.w, count, scale, color);
}

int CreateSphereDebugStruct(const AxisBox& box, uint32_t count, const Vector4f& scale, const Vector4f& color)
{
	return CreateSphereDebugStruct(box.min, box.max, count, scale, color);
}

int CreateSphereDebugStruct(const Vector4f& minExtent, const Vector4f& maxExtent, uint32_t count, const Vector4f& scale, const Vector4f& color)
{
	Vector4f center = ((maxExtent - minExtent) * 0.5 + (minExtent));

	Vector4f half = ((maxExtent - minExtent) * 0.5);
	Vector3f half3 = Vector3f(half.x, half.y, half.z);
	float r = Length(half3);

	return CreateSphereDebugStruct(Vector3f(center.x, center.y, center.z), r, count, scale, color);
}

int CreateSphereDebugStruct(const Vector3f& center, float r, uint32_t count, const Vector4f& scale, const Vector4f& color)
{
	DebugDrawStruct drawStruct;
	uint32_t type = DEBUG_DRAW_TYPE_SPHERE;

	int debugStructLocation = -1;

	if (((debugStructLocation = globalDebugStructCount.fetch_add(1)) + 1) >= globalDebugStructMaxCount)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many debug structs created"));
		return -1;
	}

	int* allocQueueWrite = (int*)DebugAllocQueue.AcquireWrite(sizeof(int));

	*allocQueueWrite = 1;

	drawStruct.center = Vector4f(center.x, center.y, center.z, 1.0f);

	drawStruct.scale = scale;
	drawStruct.color = color;

	drawStruct.halfExtents = Vector4f(r, std::bit_cast<float, uint32_t>(count), 1.0, 1.0);

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&drawStruct, globalDebugStructAlloc, sizeof(DebugDrawStruct), sizeof(DebugDrawStruct) * debugStructLocation, TransferType::CACHED);
	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&type,  globalDebugTypesAlloc, sizeof(uint32_t), sizeof(uint32_t) * debugStructLocation, TransferType::CACHED);

	return debugStructLocation;
}

int CreateAABBDebugStruct(const AxisBox& box, const Vector4f& scale, const Vector4f& color)
{
	Vector4f half = ((box.max - box.min) * 0.5);

	Vector4f center = ((box.max - box.min) * 0.5 + (box.min));

	return CreateAABBDebugStruct(Vector3f(center.x, center.y, center.z), half, scale, color);
}

int CreateAABBDebugStruct(const Vector4f& boxMin, const Vector4f& boxMax, const Vector4f& scale, const Vector4f& color)
{
	Vector4f half = ((boxMax - boxMin) * 0.5);;

	Vector4f center = ((boxMax - boxMin) * 0.5 + (boxMin));
	
	return CreateAABBDebugStruct(Vector3f(center.x, center.y, center.z), half, scale, color);
}

int CreateAABBDebugStruct(const Vector3f& center, const Vector4f& halfExtents, const Vector4f& scale, const Vector4f& color)
{
	uint32_t type = DEBUG_DRAW_TYPE_BOX;
	DebugDrawStruct drawStruct;

	int debugStructLocation = -1;

	if (((debugStructLocation = globalDebugStructCount.fetch_add(1)) + 1) >= globalDebugStructMaxCount)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many debug structs created"));
		return -1;
	}


	int* allocQueueWrite = (int*)DebugAllocQueue.AcquireWrite(sizeof(int));

	*allocQueueWrite = 1;
	
	drawStruct.center = Vector4f(center.x , center.y, center.z, 1.0f);
	drawStruct.scale = scale;
	drawStruct.color = color;
	drawStruct.halfExtents = halfExtents;

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&drawStruct, globalDebugStructAlloc, sizeof(DebugDrawStruct), sizeof(DebugDrawStruct) * debugStructLocation, TransferType::CACHED);
	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&type, globalDebugTypesAlloc, sizeof(uint32_t), sizeof(uint32_t) * debugStructLocation, TransferType::CACHED);

	return debugStructLocation;
}

void ProcessSMBFile(SMBFile *file, int arenaIndex)
{
	const int MAX_GEO_FILES = 2;
	const int MAX_TEXTURES = 10;

	int totalTextureCount = 0, totalMeshCount = 0, totalSkeletonCount = 0;

	auto& chunk = file->chunks;

	SMBTexture* textures = (SMBTexture*)SMBThreadedFileInputAllocators[arenaIndex].CAllocate(sizeof(SMBTexture) * MAX_TEXTURES);

	SMBGeoChunk* geoDefs = (SMBGeoChunk*)SMBThreadedFileInputAllocators[arenaIndex].Allocate(sizeof(SMBGeoChunk) * MAX_GEO_FILES);

	SMBSkeleton* skels = (SMBSkeleton*)SMBThreadedFileInputAllocators[arenaIndex].Allocate(sizeof(SMBSkeleton) * MAX_GEO_FILES);;

	for (size_t i = 0; i<file->numResources; i++)
	{
		switch (chunk[i].chunkType)
		{
		case GEO:
		{
			SMBGeoChunk* geoDef = &geoDefs[totalMeshCount];

			size_t seekpos = chunk[i].offsetInHeader;

			OSSeekFile(&file->fileHandle, seekpos, BEGIN);

			char* geomHeader = (char*)SMBThreadedFileInputAllocators[arenaIndex].Allocate(chunk[i].headerSize);

			OSReadFile(&file->fileHandle, chunk[i].headerSize, geomHeader);

		    int geometryPorcessRet = ProcessGeometryClass(geomHeader, totalTextureCount, geoDef, chunk[i].contigOffset + file->fileOffset, chunk[i].fileOffset + file->numContiguousBytes + file->fileOffset, &mainAppLogger, &SMBThreadedFileInputAllocators[arenaIndex]);

			if (geometryPorcessRet < 0)
			{
				mainAppLogger.AddLogMessage(LogMessageType::LOGERROR, STRING_VIEW_FROM_LITERAL("Geometry failed from SMB failed loading"));
				break;
			}

			totalMeshCount++;

			break;
		}
		case TEXTURE:
		{
			int texErrorRet = textures[totalTextureCount].CreateTextureDetails(file, chunk[i]);	
			if (texErrorRet < 0)
			{
				mainAppLogger.AddLogMessage(LogMessageType::LOGERROR, STRING_VIEW_FROM_LITERAL("Texture from SMB failed loading"));
				break;
			}
			totalTextureCount++;
			break;
		}
		
		case Joints:
		{
			SMBSkeleton* skel = &skels[totalSkeletonCount];

			char* jointStrData = GetJointNames(&SMBThreadedFileInputAllocators[arenaIndex], file, &chunk[i]);

			int skelCode = GetBoneData(&SMBThreadedFileInputAllocators[arenaIndex], skel, file);

			int successStringOffset = GetStringOffset(file, skel);

			int startingJointLocation = jointMeshWorldMatrixCount;

			Matrix4f* worldMats = (Matrix4f*)SMBThreadedFileInputAllocators[arenaIndex].Allocate(sizeof(Matrix4f) * skel->jointCount);

			Matrix4f geomRotation = CreateRotationMatrixMat4(Vector3f(1.0f, 0.0f, 0.0f), DegToRad(90.0f));
			
			for (int joint = 0; joint < skel->jointCount; joint++)
			{
				Matrix4f jointRot = CreateRotationMatFromQuat(skel->joints[joint].granny_orientation);
				
				Matrix4f scale = CreateScaleMatrix(skel->joints[joint].granny_scale);

				Matrix4f translation = Identity4f();

				translation.axes.translate.x = skel->joints[joint].granny_position.x;
				translation.axes.translate.y = skel->joints[joint].granny_position.y;
				translation.axes.translate.z = skel->joints[joint].granny_position.z;

				uint32_t parentIdx = skel->joints[joint].granny_parentIndex;

				Matrix4f worldMat;

				if (parentIdx == 0xFFFFFFFF) {
					worldMat = geomRotation * translation *  jointRot * scale; // root joint

					worldMats[joint] = worldMat;
				}
				else 
				{
					worldMat = worldMats[parentIdx] * translation * jointRot * scale;

					worldMats[joint] = worldMat;
					
					Vector3f parentPos = Vector3f(worldMats[parentIdx].axes.translate.x, worldMats[parentIdx].axes.translate.y, worldMats[parentIdx].axes.translate.z);

					Vector3f childPos = Vector3f(worldMat.axes.translate.x, worldMat.axes.translate.y, worldMat.axes.translate.z);

					Vector3f boneDir =  parentPos - childPos;

					float boneScale = Length(boneDir);

					boneDir = Normalize(boneDir);

					Vector3f from = { 0.0f, 1.0f, 0.0f };
					Vector3f axis = Cross(from, boneDir);
					float axisLen = Length(axis);
					float angle = atan2f(axisLen, Dot(from, boneDir));

					if (axisLen < 0.0001f && Dot(from, boneDir) > 0.0f)
					{
						worldMat = Identity4f();
					}
					else if (Dot(from, boneDir) < -0.9999f)
					{
						worldMat = CreateRotationMatrixMat4({ 1,0,0 }, PI);
					}
					else
					{
						worldMat = CreateRotationMatrixMat4(Normalize(axis), angle);
					}

					worldMat.axes.right.x *= boneScale;
					worldMat.axes.right.y *= boneScale;
					worldMat.axes.right.z *= boneScale;
					worldMat.axes.up.x *= boneScale;
					worldMat.axes.up.y *= boneScale;
					worldMat.axes.up.z *= boneScale;
					worldMat.axes.forward.x *= boneScale;
					worldMat.axes.forward.y *= boneScale;
					worldMat.axes.forward.z *= boneScale;

					worldMat.axes.translate = Vector4f(parentPos.x, parentPos.y, parentPos.z, 1.0f);
					
				}

				GlobalRenderer::gRenderInstance.UpdateDriverMemory(&worldMat, jointMeshWorldMatrix, sizeof(Matrix4f), (startingJointLocation + joint) * sizeof(Matrix4f), TransferType::CACHED);
				GlobalRenderer::gRenderInstance.UpdateDriverMemory(&skel->joints[joint].granny_parentIndex, jointMeshParentIndices, sizeof(uint32_t), (startingJointLocation + joint) * sizeof(uint32_t), TransferType::CACHED);
			}


			jointMeshWorldMatrixCount += skel->jointCount;

			CreateJointVisualObject(skel->jointCount, startingJointLocation);

			totalSkeletonCount++;

			break;
		}
		case GR2:
		default:
			mainAppLogger.AddLogMessage(LogMessageType::LOGINFO, STRING_VIEW_FROM_LITERAL("Unhandled SMB Chunk"));
			break;
		}
	}

	int globalTextureStartIndex = 0;


	for (int i = 0; i < totalMeshCount; i++) 
	{
		SMBGeoChunk* geoDef = &geoDefs[i];

		int* flattenMatHandles = (int*)SMBThreadedFileScratchAllocators[arenaIndex].Allocate(sizeof(int) * geoDef->numMaterials);

		int uploadedTextureCount = 0;

		for (int jj = 0; jj < geoDef->numRenderables; jj++)
		{
			int count = geoDef->materialsCount[jj];
			for (int hh = 0; hh < count; hh++)
			{
				uint32_t id = geoDef->materialsId[hh + uploadedTextureCount];
				int gg = 0;
				for (; gg < totalTextureCount; gg++)
				{
					if (id == textures[gg].id)
					{
						flattenMatHandles[hh + uploadedTextureCount] = gg;
						break;
					}
				}

				if (gg == totalTextureCount)
				{
					flattenMatHandles[hh + uploadedTextureCount] = 0;
					mainAppLogger.AddLogMessage(LogMessageType::LOGERROR, STRING_VIEW_FROM_LITERAL("Unhandled Mesh Material Image"));
				}
			}
			uploadedTextureCount += count;
		}


		if (uploadedTextureCount)
		{
			TextureDetails** details = (TextureDetails**)SMBThreadedFileScratchAllocators[arenaIndex].Allocate(sizeof(TextureDetails*) * uploadedTextureCount);

			globalTextureStartIndex = mainDictionary.AllocateNTextureHandles(uploadedTextureCount, details);

			for (int ii = 0; ii < uploadedTextureCount; ii++)
			{
				SMBTexture& texture = textures[flattenMatHandles[ii]];

				ImageFormat format = ConvertSMBImageToAppImage(texture.type);

				texture.data = (char*)mainDictionary.AllocateImageCache(texture.cumulativeSize);

				texture.ReadTextureData(file);

				DeviceSlabAllocator* perFormatAllocator = nullptr;

				ImageMemoryIndex poolIndex = GetPoolIndexByFormat(format, &perFormatAllocator);

				size_t actualMemorySize = 0, actualMemoryAlignment = 0, actualMemoryAddress = 0;

				GlobalRenderer::gRenderInstance.GetGPURequestedImageSizeAndAlignment(mainLogicalDevice,
					texture.width, texture.height, texture.miplevels, 1, format, ImageUsageFlagBits::SAMPLED | ImageUsageFlagBits::TRANSFER_DEST, &actualMemorySize, &actualMemoryAlignment
				);

				actualMemoryAddress = perFormatAllocator->Allocate(actualMemorySize, actualMemoryAlignment);

				TextureIndex smbImageIndex = mainDictionary.textureHandles[ii + globalTextureStartIndex] =
					GlobalRenderer::gRenderInstance.CreateImageHandle(mainLogicalDevice,
						actualMemoryAddress,
						texture.width,
						texture.height,
						texture.miplevels,
						1,
						format,
						ImageType::IMAGE_2D,
						ImageUsageFlagBits::SAMPLED | ImageUsageFlagBits::TRANSFER_DEST,
						poolIndex
					);

				int viewIndex = GlobalRenderer::gRenderInstance.CreateImageView(smbImageIndex, 0, IMAGE_VIEW_ALL_MIPS, 0, IMAGE_VIEW_ALL_LAYERS, COLOR_IMAGE_ASPECT, ImageLayout::SHADERREADABLE);

				GlobalRenderer::gRenderInstance.UpdateImageMemory(
					texture.data,
					mainDictionary.textureHandles[ii + globalTextureStartIndex],
					texture.cumulativeSize,
					texture.width,
					texture.height,
					texture.miplevels,
					0,
					1,
					0,
					COLOR_IMAGE_ASPECT
				);
			}

			DeviceHandleArrayUpdateTextureView* texViews = (DeviceHandleArrayUpdateTextureView*)SMBThreadedFileScratchAllocators[arenaIndex].Allocate(sizeof(DeviceHandleArrayUpdateTextureView) * uploadedTextureCount);

			for (int imageIndex = 0; imageIndex < uploadedTextureCount; imageIndex++)
			{
				texViews[imageIndex].imageHandle = mainDictionary.textureHandles[globalTextureStartIndex + imageIndex];
				texViews[imageIndex].viewIndex = 0;
			}

			DeviceHandleArrayUpdate update;

			update.updateType = DeviceHandleArrayUpdateType::TEXTURE_VIEW_UPDATE;
			update.resourceCount = uploadedTextureCount;
			update.resourceDstBegin = globalTextureStartIndex;
			update.resourceHandles = texViews;

			GlobalRenderer::gRenderInstance.UpdateShaderResourceArray(globalTexturesDescriptor, 6, ShaderResourceType::IMAGE2D, &update);
		}

		SMBGeometricalObject(geoDef, file, globalTextureStartIndex, arenaIndex);
	}

	SMBThreadedFileInputAllocators[arenaIndex].Reset();
	SMBThreadedFileScratchAllocators[arenaIndex].Reset();

	mainAppLogger.ProcessMessage();
}

int CreateDebugCommandBuffers(int count)
{
	static uint32_t boxType = DEBUG_DRAW_TYPE_BOX;
	static uint32_t sphereType = DEBUG_DRAW_TYPE_SPHERE;

	debugIndirectDrawData.commandBufferCount = 0;
	debugIndirectDrawData.commandBufferSize = count;

	ShaderResourceSetContext debugRSContext{ &mainAppLogger, false };

	debugIndirectDrawData.commandBufferAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, GetDriverIndirectDrawCommandSize(),  debugIndirectDrawData.commandBufferSize, GetDriverIndirectDrawCommandAlign(), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);

	debugIndirectDrawData.indirectGlobalIDsAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), debugIndirectDrawData.commandBufferSize, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);

	debugIndirectDrawData.commandBufferCountAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), 2, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);

	debugSphereIndices = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), debugIndirectDrawData.commandBufferSize, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);
	debugBoxIndices = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), debugIndirectDrawData.commandBufferSize, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);
	debugTypesCounts = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), 2, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);

	ShaderResourceSetBuilder indirectClassBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[DEBUGCLASSIFICATION], 0, MAX_FRAMES_IN_FLIGHT);

	debugIndirectDrawData.indirectCullDescriptor = indirectClassBuilder();

	std::array upload = { debugBoxIndices, debugSphereIndices };

	indirectClassBuilder.BindBufferView(&debugRSContext, &globalDebugTypesAlloc, 0, 1, 0);
	indirectClassBuilder.BindBufferView(&debugRSContext, upload.data(), 0, 1, 1);
	indirectClassBuilder.BindBufferView(&debugRSContext, upload.data()+1, 0, 1, 2);
	indirectClassBuilder.BindBufferToShaderResource(&debugRSContext, &debugTypesCounts, 0, 1, 3);

	indirectClassBuilder.UploadConstant(&debugRSContext, &debugIndirectDrawData.commandBufferCount, 0);

	if (debugRSContext.contextFailed)
	{
		debugRSContext.contextLogger->ProcessMessage();
		return -1;
	}

	std::array<ShaderResourceSetHandle, 1> debugClassDescriptors = { debugIndirectDrawData.indirectCullDescriptor };

	ShaderComputeLayout* debugClassDescriptorLayout = GlobalRenderer::gRenderInstance.GetComputeLayout(shaderGraphHandles[DEBUGCLASSIFICATION]);

	ComputeIntermediaryPipelineInfo debugClassPipelineCreate = {
			.x = COUNTHOWMANYSTRIDESNEEDED(count, debugClassDescriptorLayout->x),
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[DEBUGCLASSIFICATION],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = debugClassDescriptors.data()
	};

	debugClassificationHandle = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&debugClassPipelineCreate);

	if (PipelineHandleIndex() == debugClassificationHandle)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Class pipeline failed creation"));
		return -1;
	}

	ShaderResourceSetBuilder indirectCullBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[DEBUGCULL], 0, MAX_FRAMES_IN_FLIGHT);
	 
	indirectCullBuilder.BindBufferToShaderResource(&debugRSContext, &debugIndirectDrawData.commandBufferAlloc, 0, 1, 0);

	indirectCullBuilder.BindBufferView(&debugRSContext, &debugIndirectDrawData.indirectGlobalIDsAlloc, 0, 1, 1);

	indirectCullBuilder.BindBufferView(&debugRSContext, upload.data(), 0, 1, 2);

	indirectCullBuilder.BindBufferToShaderResource(&debugRSContext, &globalBufferLocation,  0, 1, 3);

	indirectCullBuilder.BindBufferToShaderResource(&debugRSContext, &globalDebugStructAlloc, 0, 1, 4);

	indirectCullBuilder.BindBufferToShaderResource(&debugRSContext, &debugIndirectDrawData.commandBufferCountAlloc, 0, 1, 5);

	indirectCullBuilder.BindBufferToShaderResource(&debugRSContext, &debugTypesCounts, 0, 1, 6);

	indirectCullBuilder.UploadConstant(&debugRSContext, &boxType, 0);
	indirectCullBuilder.UploadConstant(&debugRSContext, &debugIndirectDrawData.commandBufferSize, 1);

	if (debugRSContext.contextFailed)
	{
		debugRSContext.contextLogger->ProcessMessage();
		return -1;
	}

	debugIndirectDrawData.indirectCullDescriptor = indirectCullBuilder();

	std::array<ShaderResourceSetHandle, 1> debugCullDescriptors = { debugIndirectDrawData.indirectCullDescriptor };

	ShaderComputeLayout* debugCullDescriptorLayout = GlobalRenderer::gRenderInstance.GetComputeLayout(shaderGraphHandles[DEBUGCULL]);

	ComputeIntermediaryPipelineInfo debugCullPipelineCreate = {
			.x = COUNTHOWMANYSTRIDESNEEDED(count, debugClassDescriptorLayout->x),
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[DEBUGCULL],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = debugCullDescriptors.data()
	};


	debugIndirectDrawData.indirectCullPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&debugCullPipelineCreate);

	if (PipelineHandleIndex() == debugIndirectDrawData.indirectCullPipeline)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Indirect cull pipeline failed creation"));
		return -1;
	}

	ShaderResourceSetBuilder indirectCullBuilder2 = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[DEBUGCULL], 0, MAX_FRAMES_IN_FLIGHT);

	ShaderResourceSetHandle indirectCullDescriptor2 = indirectCullBuilder2();

	indirectCullBuilder2.BindBufferToShaderResource(&debugRSContext, &debugIndirectDrawData.commandBufferAlloc, 0, 1, 0);

	indirectCullBuilder2.BindBufferView(&debugRSContext, &debugIndirectDrawData.indirectGlobalIDsAlloc, 0, 1, 1);

	indirectCullBuilder2.BindBufferView(&debugRSContext, upload.data()+1, 0, 1, 2);

	indirectCullBuilder2.BindBufferToShaderResource(&debugRSContext, &globalBufferLocation, 0, 1, 3);

	indirectCullBuilder2.BindBufferToShaderResource(&debugRSContext, &globalDebugStructAlloc, 0, 1, 4);

	indirectCullBuilder2.BindBufferToShaderResource(&debugRSContext, &debugIndirectDrawData.commandBufferCountAlloc, 0, 1, 5);

	indirectCullBuilder2.BindBufferToShaderResource(&debugRSContext, &debugTypesCounts, 0, 1, 6);

	

	indirectCullBuilder2.UploadConstant(&debugRSContext, &sphereType, 0);
	indirectCullBuilder2.UploadConstant(&debugRSContext, &debugIndirectDrawData.commandBufferSize, 1);

	if (debugRSContext.contextFailed)
	{
		debugRSContext.contextLogger->ProcessMessage();
		return -1;
	}

	debugCullDescriptors = { indirectCullDescriptor2 };

	ComputeIntermediaryPipelineInfo debugCullPipelineCreate2 = {
			.x = COUNTHOWMANYSTRIDESNEEDED(count, debugClassDescriptorLayout->x),
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[DEBUGCULL],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = debugCullDescriptors.data()
	};

	debugSphereHandle = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&debugCullPipelineCreate2);

	if (PipelineHandleIndex() == debugSphereHandle)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Indirect cull pipeline failed creation"));
		return -1;
	}

	ShaderResourceSetBuilder indirectDrawBuilder =  GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[DEBUGDRAW], 1, MAX_FRAMES_IN_FLIGHT);

	debugIndirectDrawData.indirectDrawDescriptor = indirectDrawBuilder();

	indirectDrawBuilder.BindBufferToShaderResource(&debugRSContext, &globalDebugStructAlloc, 0, 1, 0);

	indirectDrawBuilder.BindBufferView(&debugRSContext, &debugIndirectDrawData.indirectGlobalIDsAlloc, 0, 1, 1);

	indirectDrawBuilder.BindBufferView(&debugRSContext, &globalDebugTypesAlloc, 0, 1, 2);

	std::array<ShaderResourceSetHandle, 2> indirectDebugDrawDescriptors = {
		globalBufferDescriptor,
		debugIndirectDrawData.indirectDrawDescriptor
	};

	if (debugRSContext.contextFailed)
	{
		debugRSContext.contextLogger->ProcessMessage();
		return -1;
	}

	GraphicsIntermediaryPipelineInfo indirectDebugDrawPipelineCreate = {
		
		.vertexBufferHandle = ~0,
		.vertexCount = 0,
		.pipelinename = pipelineHandles[DEBUGDRAW],
		.descCount = 2,
		.descriptorsetid = indirectDebugDrawDescriptors.data(),
		.indexBufferHandle = ~0,
		.indexSize = 0,
		.indirectAllocation = debugIndirectDrawData.commandBufferAlloc,
		.indirectDrawCount = debugIndirectDrawData.commandBufferSize,
		.indirectCountAllocation = debugIndirectDrawData.commandBufferCountAlloc
	};

	debugIndirectDrawData.indirectDrawPipeline = GlobalRenderer::gRenderInstance.CreateGraphicsPipelineObject(&indirectDebugDrawPipelineCreate);

	if (PipelineHandleIndex() == debugIndirectDrawData.indirectDrawPipeline)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("indirect draw pipeline failed creation"));
		return -1;
	}

	return 0;
}

int CreateGenericMeshCommandBuffers(int count)
{
	mainIndirectDrawData.commandBufferSize = count;
	mainIndirectDrawData.commandBufferCount = 0;

	ShaderResourceSetContext genericMeshRSContext{ &mainAppLogger, false };

	mainIndirectDrawData.commandBufferAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, GetDriverIndexedIndirectDrawCommandSize(), count, GetDriverIndexedIndirectDrawCommandAlign(), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);
	mainIndirectDrawData.commandBufferAllocTris = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, GetDriverIndexedIndirectDrawCommandSize(), count, GetDriverIndexedIndirectDrawCommandAlign(), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);

	mainIndirectDrawData.commandBufferCountAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), 2, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);
	mainIndirectDrawData.commandBufferCountAllocTris = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), 2, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);

	ShaderResourceSetBuilder indirectCullBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[RENDEROBJCULL], 0, MAX_FRAMES_IN_FLIGHT);
	
	mainIndirectDrawData.indirectCullDescriptor = indirectCullBuilder();

	mainIndirectDrawData.indirectGlobalIDsAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), mainIndirectDrawData.commandBufferSize, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);
	mainIndirectDrawData.indirectGlobalIDsAllocTris = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), mainIndirectDrawData.commandBufferSize, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);

	indirectCullBuilder.BindBufferToShaderResource(&genericMeshRSContext, &mainIndirectDrawData.commandBufferAlloc, 0, 1, 0);
	indirectCullBuilder.BindBufferToShaderResource(&genericMeshRSContext, &mainIndirectDrawData.commandBufferAllocTris, 1, 1, 0);
	indirectCullBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalMeshLocation, 0, 1, 1);
	indirectCullBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalBufferLocation, 0, 1, 2);
	indirectCullBuilder.BindBufferView(&genericMeshRSContext, &mainIndirectDrawData.indirectGlobalIDsAlloc, 0, 1, 3);
	indirectCullBuilder.BindBufferView(&genericMeshRSContext, &mainIndirectDrawData.indirectGlobalIDsAllocTris, 1, 1, 3);
	indirectCullBuilder.BindBufferToShaderResource(&genericMeshRSContext, &mainIndirectDrawData.commandBufferCountAlloc, 0, 1, 4);
	indirectCullBuilder.BindBufferToShaderResource(&genericMeshRSContext, &mainIndirectDrawData.commandBufferCountAllocTris, 1, 1, 4);
	indirectCullBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalRenderableLocation, 0, 1, 5);
	indirectCullBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalGeometryDescriptionsLocation, 0, 1, 6);
	indirectCullBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalGeometryRenderableLocation, 0, 1, 7);
	indirectCullBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalMeshRenderableTransforms, 0, 1, 8);
	indirectCullBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalMeshRenderableAdjoints, 1, 1, 8);
	indirectCullBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalGeometryRenderableTransforms, 2, 1, 8);

	indirectCullBuilder.UploadConstant(&genericMeshRSContext, &mainGrid, 0);
	indirectCullBuilder.UploadConstant(&genericMeshRSContext, &mainIndirectDrawData.commandBufferCount, 1);

	ShaderResourceSetBuilder indirectDrawBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[GENERIC], 2, MAX_FRAMES_IN_FLIGHT);
	
	mainIndirectDrawData.indirectDrawDescriptor = indirectDrawBuilder();
	
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalMeshLocation, 0, 1, 0);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalVertexBuffer, 0, 1, 1);
	indirectDrawBuilder.BindBufferView(&genericMeshRSContext, &mainIndirectDrawData.indirectGlobalIDsAlloc, 0, 1, 2);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalLightBuffer, 0, 1, 3);
	indirectDrawBuilder.BindBufferView(&genericMeshRSContext, &globalLightTypesBuffer,  0, 1, 4);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalMaterialsLocation, 0, 1, 5);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalRenderableLocation, 0, 1, 6);
	indirectDrawBuilder.BindBufferView(&genericMeshRSContext, &globalMaterialIndicesLocation, 0, 1, 7);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalBlendDetailsLocation, 0, 1, 8);
	indirectDrawBuilder.BindBufferView(&genericMeshRSContext, &globalBlendRangesLocation, 0, 1, 9);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalGeometryDescriptionsLocation, 0, 1, 10);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalGeometryRenderableLocation, 0, 1, 11);
	indirectDrawBuilder.BindBufferView(&genericMeshRSContext, &lightPartition.gridOffsetsAlloc, 0, 1, 12);
	indirectDrawBuilder.BindBufferView(&genericMeshRSContext, &lightPartition.gridCountsAlloc, 0, 1, 13);
	indirectDrawBuilder.BindBufferView(&genericMeshRSContext, &lightPartition.worldSpaceDivisionAlloc, 0, 1, 14);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalMeshRenderableTransforms, 0, 1, 15);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalMeshRenderableAdjoints, 1, 1, 15);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalGeometryRenderableTransforms, 2, 1, 15);

	std::array<ShaderResourceSetHandle, 3> indirectDrawDescriptors = {
		globalBufferDescriptor,
		globalTexturesDescriptor,
		mainIndirectDrawData.indirectDrawDescriptor,
	};

	int viewIndex = GlobalRenderer::gRenderInstance.CreateAttachmentImageView(MSAAShadowMapping, 1, 0, 1, 0, 1, DEPTH_IMAGE_ASPECT, ImageLayout::SHADERREADABLE);

	GlobalRenderer::gRenderInstance.UploadFrameAttachmentResource(MSAAShadowMapping, 1, viewIndex, globalTexturesDescriptor, 5, 0);

	indirectDrawBuilder.UploadConstant(&genericMeshRSContext, &mainGrid, 0);
	indirectDrawBuilder.UploadConstant(&genericMeshRSContext, &GlobalRenderer::gRenderInstance.GetDeviceHandle(mainLogicalDevice)->container.currentFrame, 1);

	if (genericMeshRSContext.contextFailed)
	{
		genericMeshRSContext.contextLogger->ProcessMessage();
		return -1;
	}

	GraphicsIntermediaryPipelineInfo indirectDrawCreate = {
		
		.vertexBufferHandle = ~0,
		.vertexCount = 0,
		.pipelinename = pipelineHandles[GENERIC],
		.descCount = 3,
		.descriptorsetid = indirectDrawDescriptors.data(),
		.indexBufferHandle = globalIndexBuffer,
		.indexSize = 2,
		.indirectAllocation = mainIndirectDrawData.commandBufferAlloc,
		.indirectDrawCount = mainIndirectDrawData.commandBufferSize,
		.indirectCountAllocation = mainIndirectDrawData.commandBufferCountAlloc
	};

	mainIndirectDrawData.indirectDrawPipeline = GlobalRenderer::gRenderInstance.CreateGraphicsPipelineObject(&indirectDrawCreate);

	if (PipelineHandleIndex() == mainIndirectDrawData.indirectDrawPipeline)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("indirect draw pipeline failed creation"));
		return -1;
	}


	ShaderComputeLayout* layout = GlobalRenderer::gRenderInstance.GetComputeLayout(shaderGraphHandles[RENDEROBJCULL]);

	std::array<ShaderResourceSetHandle, 2> computeDescriptors = { mainIndirectDrawData.indirectCullDescriptor };

	ComputeIntermediaryPipelineInfo mainCullComputeSetup = {
			.x = COUNTHOWMANYSTRIDESNEEDED(count, layout->x),
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[RENDEROBJCULL],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = computeDescriptors.data()
	};

	mainIndirectDrawData.indirectCullPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&mainCullComputeSetup);

	if (PipelineHandleIndex() == mainIndirectDrawData.indirectCullPipeline)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("indirect draw cull pipeline failed creation"));
		return -1;
	}

	ShaderResourceSetContext genericMeshTriListRSontext{ &mainAppLogger, false };

	indirectDrawBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[GENERIC], 2, MAX_FRAMES_IN_FLIGHT);

	mainIndirectDrawData.indirectDrawDescriptorTris = indirectDrawBuilder();

	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshTriListRSontext, &globalMeshLocation, 0, 1, 0);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshTriListRSontext, &globalVertexBuffer, 0, 1, 1);
	indirectDrawBuilder.BindBufferView(&genericMeshTriListRSontext, &mainIndirectDrawData.indirectGlobalIDsAllocTris, 0, 1, 2);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshTriListRSontext, &globalLightBuffer, 0, 1, 3);
	indirectDrawBuilder.BindBufferView(&genericMeshTriListRSontext, &globalLightTypesBuffer, 0, 1, 4);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshTriListRSontext, &globalMaterialsLocation, 0, 1, 5);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshTriListRSontext, &globalRenderableLocation, 0, 1, 6);
	indirectDrawBuilder.BindBufferView(&genericMeshTriListRSontext, &globalMaterialIndicesLocation, 0, 1, 7);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshTriListRSontext, &globalBlendDetailsLocation, 0, 1, 8);
	indirectDrawBuilder.BindBufferView(&genericMeshTriListRSontext, &globalBlendRangesLocation, 0, 1, 9);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshTriListRSontext, &globalGeometryDescriptionsLocation, 0, 1, 10);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshTriListRSontext, &globalGeometryRenderableLocation, 0, 1, 11);
	indirectDrawBuilder.BindBufferView(&genericMeshTriListRSontext, &lightPartition.gridOffsetsAlloc, 0, 1, 12);
	indirectDrawBuilder.BindBufferView(&genericMeshTriListRSontext, &lightPartition.gridCountsAlloc, 0, 1, 13);
	indirectDrawBuilder.BindBufferView(&genericMeshTriListRSontext, &lightPartition.worldSpaceDivisionAlloc, 0, 1, 14);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshTriListRSontext, &globalMeshRenderableTransforms, 0, 1, 15);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshTriListRSontext, &globalMeshRenderableAdjoints, 1, 1, 15);
	indirectDrawBuilder.BindBufferToShaderResource(&genericMeshRSContext, &globalGeometryRenderableTransforms, 2, 1, 15);

	std::array<ShaderResourceSetHandle, 3> indirectDrawDescriptors2 = {
		globalBufferDescriptor,
		globalTexturesDescriptor,
		mainIndirectDrawData.indirectDrawDescriptorTris,
	};

	indirectDrawBuilder.UploadConstant(&genericMeshTriListRSontext, &mainGrid, 0);
	indirectDrawBuilder.UploadConstant(&genericMeshTriListRSontext, &GlobalRenderer::gRenderInstance.GetDeviceHandle(mainLogicalDevice)->container.currentFrame, 1);

	GraphicsIntermediaryPipelineInfo indirectDrawCreate2 =
	{
		.vertexBufferHandle = ~0,
		.vertexCount = 0,
		.pipelinename = pipelineHandles[GENERICTRIS],
		.descCount = 3,
		.descriptorsetid = indirectDrawDescriptors2.data(),
		.indexBufferHandle = globalIndexBuffer,
		.indexSize = 2,
		.indirectAllocation = mainIndirectDrawData.commandBufferAllocTris,
		.indirectDrawCount = mainIndirectDrawData.commandBufferSize,
		.indirectCountAllocation = mainIndirectDrawData.commandBufferCountAllocTris
	};

	mainIndirectDrawData.indirectDrawPipelineTris = GlobalRenderer::gRenderInstance.CreateGraphicsPipelineObject(&indirectDrawCreate2);

	if (PipelineHandleIndex() == mainIndirectDrawData.indirectDrawPipeline)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Global TriList Pipeline failed creation"));
		return -1;
	}

	/*
	ShaderResourceSetBuilder outlineDescriptor = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[OUTLINE], 2, 3);

	outlineDescriptor.BindBufferToShaderResource(&genericMeshRSContext, &globalMeshLocation, 0, 1, 0);

	outlineDescriptor.BindBufferToShaderResource(&genericMeshRSContext, &globalVertexBuffer, 0, 1, 1);

	outlineDescriptor.BindBufferView(&genericMeshRSContext, &mainIndirectDrawData.indirectGlobalIDsAlloc, 0, 1, 2);
	outlineDescriptor.BindBufferToShaderResource(&genericMeshRSContext, &globalRenderableLocation, 0, 1, 3);
	outlineDescriptor.BindBufferToShaderResource(&genericMeshRSContext, &globalGeometryDescriptionsLocation, 0, 1, 4);
	outlineDescriptor.BindBufferToShaderResource(&genericMeshRSContext, &globalGeometryRenderableLocation, 0, 1, 5);

	static Vector4f black = { 0.0, 0.0, 0.0, 1.0 };

	static float outlineLength = 1.025;

	outlineDescriptor.UploadConstant(&genericMeshRSContext, &black, 0);

	outlineDescriptor.UploadConstant(&genericMeshRSContext, &outlineLength, 1);

	std::array<ShaderResourceSetHandle, 1> indirectOutline = { outlineDescriptor()};

	if (genericMeshRSContext.contextFailed)
	{
		genericMeshRSContext.contextLogger->ProcessMessage();
		return -1;
	}

	GraphicsIntermediaryPipelineInfo outlineDrawCreate = {
		
		.vertexBufferHandle = ~0,
		.vertexCount = 0,
		.pipelinename = pipelineHandles[OUTLINE],
		.descCount = 1,
		.descriptorsetid = indirectOutline.data(),
		.indexBufferHandle = globalIndexBuffer,
		.indexSize = 2,
		.indirectAllocation = mainIndirectDrawData.commandBufferAlloc,
		.indirectDrawCount = mainIndirectDrawData.commandBufferSize,
		.indirectCountAllocation = mainIndirectDrawData.commandBufferCountAlloc
	};

	//int outlinePipeline = GlobalRenderer::gRenderInstance.CreateGraphicsPipelineObject(&outlineDrawCreate, true);

	/*
	
	if (outlinePipeline < 0)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Outline pipeline failed creation"));
		return -1;
	}
	
	*/

	return 0;
}

int CreateMeshWorldAssignment(int count)
{
	ShaderResourceSetContext genericMeshWorldRSContext{ &mainAppLogger, false };

	ShaderComputeLayout* prefixLayout = GlobalRenderer::gRenderInstance.GetComputeLayout(shaderGraphHandles[PREFIXSUM]);

	worldSpaceAssignment.totalElementsCount = count;
	worldSpaceAssignment.totalSumsNeeded = (int)(worldSpaceAssignment.totalElementsCount / (float)prefixLayout->x);

	uint32_t prefixCount = COUNTHOWMANYSTRIDESNEEDED(worldSpaceAssignment.totalElementsCount, prefixLayout->x); 

	ShaderResourceSetBuilder prefixSumBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[PREFIXSUM], 0, MAX_FRAMES_IN_FLIGHT);

	worldSpaceAssignment.prefixSumDescriptors = prefixSumBuilder();
	 
	worldSpaceAssignment.deviceOffsetsAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), worldSpaceAssignment.totalElementsCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	worldSpaceAssignment.deviceCountsAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), worldSpaceAssignment.totalElementsCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	if (worldSpaceAssignment.totalSumsNeeded)
	{
		worldSpaceAssignment.deviceSumsAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), worldSpaceAssignment.totalSumsNeeded, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
		
		prefixSumBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &worldSpaceAssignment.deviceSumsAlloc, 0, 1, 2);
	}
	else 
	{
		prefixSumBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, nullptr, 0, 0, 2);
	}

	prefixSumBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &worldSpaceAssignment.deviceCountsAlloc, 0, 1, 0);
	prefixSumBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &worldSpaceAssignment.deviceOffsetsAlloc, 0, 1, 1);

	prefixSumBuilder.UploadConstant(&genericMeshWorldRSContext, &worldSpaceAssignment.totalElementsCount, 0);

	std::array<ShaderResourceSetHandle, 1> prefixSumDescriptor = { worldSpaceAssignment.prefixSumDescriptors };

	if (genericMeshWorldRSContext.contextFailed)
	{
		genericMeshWorldRSContext.contextLogger->ProcessMessage();
		return -1;
	}

	ComputeIntermediaryPipelineInfo worldAssignmentPrefix = {
			.x = prefixCount,
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[PREFIXSUM],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = prefixSumDescriptor.data()
	};

	worldSpaceAssignment.prefixSumPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&worldAssignmentPrefix);

	if (PipelineHandleIndex() == worldSpaceAssignment.prefixSumPipeline)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("World Space sum after failed creation"));
		return -1;
	}
	
	if (worldSpaceAssignment.totalSumsNeeded)
	{
		ShaderResourceSetBuilder sumAfterBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[PREFIXSUM], 0, MAX_FRAMES_IN_FLIGHT);
		
		worldSpaceAssignment.sumAfterDescriptors = sumAfterBuilder();

		sumAfterBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &worldSpaceAssignment.deviceCountsAlloc, 0, 1, 0);
		sumAfterBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &worldSpaceAssignment.deviceOffsetsAlloc, 0, 1, 1);
		sumAfterBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &worldSpaceAssignment.deviceSumsAlloc, 0, 1, 2);
		sumAfterBuilder.UploadConstant(&genericMeshWorldRSContext, &worldSpaceAssignment.totalSumsNeeded, 0);

		std::array<ShaderResourceSetHandle, 1> prefixSumOverflowDescriptor = { worldSpaceAssignment.sumAfterDescriptors, };

		if (genericMeshWorldRSContext.contextFailed)
		{
			genericMeshWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ComputeIntermediaryPipelineInfo prefixSumComputePipeline = {
				.x = (uint32_t)worldSpaceAssignment.totalSumsNeeded,
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[PREFIXSUM],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = prefixSumOverflowDescriptor.data()
		};

		worldSpaceAssignment.sumAfterPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&prefixSumComputePipeline);

		if (PipelineHandleIndex() == worldSpaceAssignment.sumAfterPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("World Space sum after failed creation"));
			return -1;
		}

		ShaderResourceSetBuilder sumAppliedToBin = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[PREFIXADD], 0, MAX_FRAMES_IN_FLIGHT);

		worldSpaceAssignment.sumAppliedToBinDescriptors = sumAppliedToBin();

		sumAppliedToBin.BindBufferToShaderResource(&genericMeshWorldRSContext, &worldSpaceAssignment.deviceOffsetsAlloc, 0, 1, 0);
		sumAppliedToBin.BindBufferToShaderResource(&genericMeshWorldRSContext, &worldSpaceAssignment.deviceSumsAlloc, 0, 1, 1);
		sumAppliedToBin.UploadConstant(&genericMeshWorldRSContext, &worldSpaceAssignment.totalElementsCount, 0);

		std::array<ShaderResourceSetHandle, 1> incrementSumsDescriptor = { worldSpaceAssignment.sumAppliedToBinDescriptors, };

		if (genericMeshWorldRSContext.contextFailed)
		{
			genericMeshWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ComputeIntermediaryPipelineInfo incrementSumsComputePipeline = {
				.x = (uint32_t)worldSpaceAssignment.totalSumsNeeded,
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[PREFIXADD],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = incrementSumsDescriptor.data()
		};

		worldSpaceAssignment.sumAppliedToBinPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&incrementSumsComputePipeline);

		if (PipelineHandleIndex() == worldSpaceAssignment.sumAppliedToBinPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("World Space sum applied failed creation"));
			return -1;
		}
	}

	ShaderResourceSetBuilder worldSpaceDivisionBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[WORLDORGANIZE], 0, MAX_FRAMES_IN_FLIGHT);

	worldSpaceAssignment.worldSpaceDivisionAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), worldSpaceAssignment.totalElementsCount * 2, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	worldSpaceAssignment.preWorldSpaceDivisionDescriptor = worldSpaceDivisionBuilder();

	worldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &worldSpaceAssignment.deviceCountsAlloc, 0, 1, 0);
	worldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &globalMeshLocation, 0, 1, 1);
	worldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &globalRenderableLocation, 0, 1, 2);
	worldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &globalGeometryDescriptionsLocation, 0, 1, 3);
	worldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &globalGeometryRenderableLocation, 0, 1, 4);
	worldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &globalMeshRenderableTransforms, 0, 1, 5);
	worldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &globalGeometryRenderableTransforms, 1, 1, 5);
	worldSpaceDivisionBuilder.UploadConstant(&genericMeshWorldRSContext, &mainGrid, 0);
	worldSpaceDivisionBuilder.UploadConstant(&genericMeshWorldRSContext, &mainIndirectDrawData.commandBufferCount, 1);

	std::array<ShaderResourceSetHandle, 1> preWorldDivDescriptor = { worldSpaceAssignment.preWorldSpaceDivisionDescriptor };

	if (genericMeshWorldRSContext.contextFailed)
	{
		genericMeshWorldRSContext.contextLogger->ProcessMessage();
		return -1;
	}

	ComputeIntermediaryPipelineInfo preWorldDivComputePipeline = {
			.x = (uint32_t)COUNTHOWMANYSTRIDESNEEDED(count, 32),
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[WORLDORGANIZE],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = preWorldDivDescriptor.data()
	};

	worldSpaceAssignment.preWorldSpaceDivisionPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&preWorldDivComputePipeline);

	if (PipelineHandleIndex() == worldSpaceAssignment.preWorldSpaceDivisionPipeline)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("World Space pre division failed creation"));
		return -1;
	}

	ShaderResourceSetBuilder postWorldSpaceDivisionBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[WORLDASSIGN], 0, MAX_FRAMES_IN_FLIGHT);
	
	worldSpaceAssignment.postWorldSpaceDivisionDescriptor = postWorldSpaceDivisionBuilder();

	postWorldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &worldSpaceAssignment.deviceOffsetsAlloc, 0, 1, 0);
	postWorldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &globalMeshLocation, 0, 1, 1);
	postWorldSpaceDivisionBuilder.BindBufferView(&genericMeshWorldRSContext, &worldSpaceAssignment.worldSpaceDivisionAlloc, 0, 1, 2);
	postWorldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &globalRenderableLocation, 0, 1, 3);
	postWorldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &globalGeometryDescriptionsLocation, 0, 1, 4);
	postWorldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &globalGeometryRenderableLocation, 0, 1, 5);
	postWorldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &globalMeshRenderableTransforms, 0, 1, 6);
	postWorldSpaceDivisionBuilder.BindBufferToShaderResource(&genericMeshWorldRSContext, &globalGeometryRenderableTransforms, 1, 1, 6);
	postWorldSpaceDivisionBuilder.UploadConstant(&genericMeshWorldRSContext, &mainGrid, 0);
	postWorldSpaceDivisionBuilder.UploadConstant(&genericMeshWorldRSContext, &mainIndirectDrawData.commandBufferCount, 1);

	std::array<ShaderResourceSetHandle, 1> postWorldDivDescriptor = {  worldSpaceAssignment.postWorldSpaceDivisionDescriptor, };

	if (genericMeshWorldRSContext.contextFailed)
	{
		genericMeshWorldRSContext.contextLogger->ProcessMessage();
		return -1;
	}

	ComputeIntermediaryPipelineInfo postWorldDivComputePipeline = {
			.x = (uint32_t)COUNTHOWMANYSTRIDESNEEDED(count, 32),
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[WORLDASSIGN],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = postWorldDivDescriptor.data()
	};

	worldSpaceAssignment.postWorldSpaceDivisionPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&postWorldDivComputePipeline);

	if (PipelineHandleIndex() == worldSpaceAssignment.postWorldSpaceDivisionPipeline)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("World Space assign failed creation"));
		return -1;
	}

	return 0;
}


int CreateLightsAndShadowMapManager(
	int maxShadowMapAssignment, int maxObjCount, int gridCount, 
	int lightCount, int shadowMapHeight, int shadowMapWidth, 
	int shadowMapAtlasHeight, int shadowMapAtlasWidth
)
{
	ShaderResourceSetContext genericMainShadowMapRSContext{ &mainAppLogger, false };
	ShaderResourceSetContext genericLightWorldRSContext{ &mainAppLogger, false };

	static uint32_t partitionCount = gridCount;

	mainShadowMapManager.atlasHeight = shadowMapAtlasHeight;
	mainShadowMapManager.atlasWidth = shadowMapAtlasWidth;
	mainShadowMapManager.avgShadowHeight = shadowMapHeight;
	mainShadowMapManager.avgShadowWidth = shadowMapWidth;
	mainShadowMapManager.frameGraphIndex = MSAAShadowMapping;
	mainShadowMapManager.totalShadowMaps = (shadowMapAtlasHeight * shadowMapAtlasWidth) / (shadowMapWidth * shadowMapHeight);
	mainShadowMapManager.zoneAlloc = 0;

	mainShadowMapManager.shadowMapCountsAllocSize =  maxObjCount;
	mainShadowMapManager.shadowMapCountsAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), mainShadowMapManager.shadowMapCountsAllocSize, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);
	mainShadowMapManager.shadowMapOffsetsAllocSize =  maxObjCount;
	mainShadowMapManager.shadowMapOffsetsAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), mainShadowMapManager.shadowMapOffsetsAllocSize, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);
	mainShadowMapManager.shadowMapAssignmentsAllocSize = maxShadowMapAssignment * maxObjCount;
	mainShadowMapManager.shadowMapAssignmentsAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), mainShadowMapManager.shadowMapAssignmentsAllocSize, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	mainShadowMapManager.shadowMapObjectIDsAllocSize = maxObjCount;
	mainShadowMapManager.shadowMapObjectIDsAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), mainShadowMapManager.shadowMapObjectIDsAllocSize, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	mainShadowMapManager.shadowMapObjectIDsAllocTris = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), mainShadowMapManager.shadowMapObjectIDsAllocSize, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	mainShadowMapManager.shadowMapObjectCountAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), 3, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);
	mainShadowMapManager.shadowMapObjectCountAllocTris = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(uint32_t), 3, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);
	mainShadowMapManager.shadowMapIndirectBufferAllocSize = maxObjCount;
	mainShadowMapManager.shadowMapIndirectBufferAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, GetDriverIndexedIndirectDrawCommandSize(), mainShadowMapManager.shadowMapIndirectBufferAllocSize, GetDriverIndexedIndirectDrawCommandAlign(), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator); ;
	mainShadowMapManager.shadowMapIndirectBufferAllocTris = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, GetDriverIndexedIndirectDrawCommandSize(), mainShadowMapManager.shadowMapIndirectBufferAllocSize, GetDriverIndexedIndirectDrawCommandAlign(), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator); ;
	
	mainShadowMapManager.shadowMapViewProjAllocSize = maxObjCount;
	mainShadowMapManager.shadowMapViewProjAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(Matrix4f), mainShadowMapManager.shadowMapViewProjAllocSize, alignof(Matrix4f), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	mainShadowMapManager.shadowMapAtlasViewsAllocSize = maxObjCount;
	mainShadowMapManager.shadowMapAtlasViewsAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(ShadowMapView), mainShadowMapManager.shadowMapAtlasViewsAllocSize, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::UNIFORM_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	mainShadowMapManager.shadowMapCullMeshWriteOffsets = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), maxObjCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	mainShadowMapManager.shadowMapCullDirectLightCount = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), lightCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	mainShadowMapManager.shadowMapCullPointLightCount = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), lightCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	mainShadowMapManager.shadowMapCullSpotLightCount = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), lightCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	mainShadowMapManager.shadowMapCullGridIdentifiers = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), gridCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	mainShadowMapManager.shadowMapCullIndirectArgs = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), 3, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	lightPartition.typeCountAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), 3, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	lightPartition.directLightOffset = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), lightCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	lightPartition.pointLightOffset = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), lightCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	lightPartition.spotLightOffset = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), lightCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	lightPartition.worldSpaceDivisionAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), gridCount * 2, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	lightPartition.gridCountsAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), gridCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	lightPartition.gridOffsetsAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), gridCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	BufferArrayUpdate shadowViewProjUp{};
	BufferArrayUpdate shadowAtlasViews{};

	shadowViewProjUp.allocationCount = 1;
	shadowViewProjUp.resourceDstBegin = 0;
	shadowViewProjUp.allocationIndices = &mainShadowMapManager.shadowMapViewProjAlloc;
	
	shadowAtlasViews.allocationCount = 1;
	shadowAtlasViews.resourceDstBegin = 0;
	shadowAtlasViews.allocationIndices = &mainShadowMapManager.shadowMapAtlasViewsAlloc;

	GlobalRenderer::gRenderInstance.UpdateBufferResourceArray(globalTexturesDescriptor, 1, ShaderResourceType::STORAGE_BUFFER, &shadowViewProjUp);
	GlobalRenderer::gRenderInstance.UpdateBufferResourceArray(globalTexturesDescriptor, 2, ShaderResourceType::STORAGE_BUFFER, &shadowAtlasViews);

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[SHADOWMAPDRAW], 0, MAX_FRAMES_IN_FLIGHT);

		smdpd.shadowMapDescriptorSet = builder();

		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalMeshLocation, 0, 1, 0);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalVertexBuffer, 0, 1, 1);
		builder.BindBufferView(&genericMainShadowMapRSContext, &mainShadowMapManager.shadowMapObjectIDsAlloc, 0, 1, 2);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalRenderableLocation, 0, 1, 3);
		builder.BindBufferView(&genericMainShadowMapRSContext, &mainShadowMapManager.shadowMapOffsetsAlloc, 0, 1, 4);
		builder.BindBufferView(&genericMainShadowMapRSContext, &mainShadowMapManager.shadowMapAssignmentsAlloc, 0, 1, 5);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &mainShadowMapManager.shadowMapViewProjAlloc, 0, 1, 6);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &mainShadowMapManager.shadowMapAtlasViewsAlloc, 0, 1, 7);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalGeometryDescriptionsLocation, 0, 1, 8);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalGeometryRenderableLocation, 0, 1, 9);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalLightBuffer, 0, 1, 10);
		builder.BindBufferView(&genericMainShadowMapRSContext, &globalLightTypesBuffer, 0, 1, 11);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalMeshRenderableTransforms, 0, 1, 12);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalGeometryRenderableTransforms, 1, 1, 12);

		if (genericMainShadowMapRSContext.contextFailed)
		{
			genericMainShadowMapRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> descriptor = { smdpd.shadowMapDescriptorSet };

		GraphicsIntermediaryPipelineInfo pipeInfo = {

			.vertexBufferHandle = ~0,
			.vertexCount = 0,
			.pipelinename = pipelineHandles[SHADOWMAPDRAW],
			.descCount = 1,
			.descriptorsetid = descriptor.data(),
			.indexBufferHandle = globalIndexBuffer,
			.indexSize = 2,
			.indirectAllocation = mainShadowMapManager.shadowMapIndirectBufferAlloc,
			.indirectDrawCount = mainShadowMapManager.shadowMapIndirectBufferAllocSize,
			.indirectCountAllocation = mainShadowMapManager.shadowMapObjectCountAlloc
		};


		smdpd.shadowMapPipeline = GlobalRenderer::gRenderInstance.CreateGraphicsPipelineObject(&pipeInfo);

		if (PipelineHandleIndex() == smdpd.shadowMapPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Shadow Map Pipeline failed creation"));
			return -1;
		}
	}


	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[SHADOWMAPDRAW], 0, MAX_FRAMES_IN_FLIGHT);

		smdpd.shadowMapTrisDescriptorSet = builder();

		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalMeshLocation, 0, 1, 0);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalVertexBuffer, 0, 1, 1);
		builder.BindBufferView(&genericMainShadowMapRSContext, &mainShadowMapManager.shadowMapObjectIDsAllocTris, 0, 1, 2);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalRenderableLocation, 0, 1, 3);
		builder.BindBufferView(&genericMainShadowMapRSContext, &mainShadowMapManager.shadowMapOffsetsAlloc, 0, 1, 4);
		builder.BindBufferView(&genericMainShadowMapRSContext, &mainShadowMapManager.shadowMapAssignmentsAlloc, 0, 1, 5);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &mainShadowMapManager.shadowMapViewProjAlloc, 0, 1, 6);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &mainShadowMapManager.shadowMapAtlasViewsAlloc, 0, 1, 7);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalGeometryDescriptionsLocation, 0, 1, 8);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalGeometryRenderableLocation, 0, 1, 9);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalLightBuffer, 0, 1, 10);
		builder.BindBufferView(&genericMainShadowMapRSContext, &globalLightTypesBuffer, 0, 1, 11);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalMeshRenderableTransforms, 0, 1, 12);
		builder.BindBufferToShaderResource(&genericMainShadowMapRSContext, &globalGeometryRenderableTransforms, 1, 1, 12);

		if (genericMainShadowMapRSContext.contextFailed)
		{
			genericMainShadowMapRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> descriptor = { smdpd.shadowMapTrisDescriptorSet };

		GraphicsIntermediaryPipelineInfo pipeInfo = {

			.vertexBufferHandle = ~0,
			.vertexCount = 0,
			.pipelinename = pipelineHandles[SHADOWMAPDRAWTRIS],
			.descCount = 1,
			.descriptorsetid = descriptor.data(),
			.indexBufferHandle = globalIndexBuffer,
			.indexSize = 2,
			.indirectAllocation = mainShadowMapManager.shadowMapIndirectBufferAllocTris,
			.indirectDrawCount = mainShadowMapManager.shadowMapIndirectBufferAllocSize,
			.indirectCountAllocation = mainShadowMapManager.shadowMapObjectCountAllocTris
		};


		smdpd.shadowMapTrisPipeline = GlobalRenderer::gRenderInstance.CreateGraphicsPipelineObject(&pipeInfo);

		if (PipelineHandleIndex() == smdpd.shadowMapTrisPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Shadow Map Tri Pipeline failed creation"));
			return -1;
		}
	}

	{
		DeviceHandleArrayUpdate samplerUpdate;

		samplerUpdate.updateType = DeviceHandleArrayUpdateType::SAMPLER_UPDATE;
		samplerUpdate.resourceCount = 1;
		samplerUpdate.resourceDstBegin = 0;
		samplerUpdate.resourceHandles = &mainLinearSampler;

		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[FULLSCREEN], 0, MAX_FRAMES_IN_FLIGHT);

		smdpd.fullScreenDescriptorSet = builder();

		int viewIndex = GlobalRenderer::gRenderInstance.CreateAttachmentImageView(BasicShadow, 1, 0, 1, 0, 1, DEPTH_IMAGE_ASPECT, ImageLayout::SHADERREADABLE);

		GlobalRenderer::gRenderInstance.UploadFrameAttachmentResource(BasicShadow, 1, viewIndex, smdpd.fullScreenDescriptorSet, 0, 0);
		GlobalRenderer::gRenderInstance.UpdateShaderResourceArray(smdpd.fullScreenDescriptorSet, 1, ShaderResourceType::SAMPLERSTATE, &samplerUpdate);

		builder.UploadConstant(&genericMainShadowMapRSContext, &GlobalRenderer::gRenderInstance.GetDeviceHandle(mainLogicalDevice)->container.currentFrame, 0);

		std::array<ShaderResourceSetHandle, 1> descriptor = { smdpd.fullScreenDescriptorSet };

		if (genericMainShadowMapRSContext.contextFailed)
		{
			genericMainShadowMapRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		GraphicsIntermediaryPipelineInfo pipeInfo = {

			.vertexBufferHandle = ~0,
			.vertexCount = 4,
			.pipelinename = pipelineHandles[FULLSCREEN],
			.descCount = 1,
			.descriptorsetid = descriptor.data(),
			.indexBufferHandle = ~0,
			.indexCount = 0,
			.instanceCount = 1,
			.indexSize = 0,
			.indirectAllocation = ~0,
			.indirectDrawCount = 0,
			.indirectCountAllocation = ~0
		};

		smdpd.fullScreenPipeline = GlobalRenderer::gRenderInstance.CreateGraphicsPipelineObject(&pipeInfo);

		if (PipelineHandleIndex() == smdpd.fullScreenPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Shadow Full Screen Pipeline failed creation"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTTYPECOUNTASSIGN], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.typeCountAlloc, 0, 1, 0);
		builder.BindBufferView(&genericLightWorldRSContext, &globalLightTypesBuffer, 0, 1, 1);

		std::array offsetIndices = { lightPartition.directLightOffset, lightPartition.pointLightOffset, lightPartition.spotLightOffset };

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, offsetIndices.data(), 0, 3, 2);
		builder.UploadConstant(&genericLightWorldRSContext, &mainGrid, 0);
		builder.UploadConstant(&genericLightWorldRSContext, &globalLightCount, 1);

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ShaderResourceSetHandle descriptorHandle = builder();

		ComputeIntermediaryPipelineInfo pipeinfo = {
				.x = 1,
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTTYPECOUNTASSIGN],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = &descriptorHandle
		};

		lightPartition.lightTypeCountPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeinfo);

		if (PipelineHandleIndex() == lightPartition.lightTypeCountPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Type Count failed"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTGRIDPREFIX], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 0);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.gridOffsetsAlloc, 0, 1, 1);
		builder.UploadConstant(&genericLightWorldRSContext, &partitionCount, 0);

		std::array<ShaderResourceSetHandle, 1> descriptor = { builder() };

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ComputeIntermediaryPipelineInfo worldAssignmentPrefix = {
				.x = 1,
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTGRIDPREFIX],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = descriptor.data()
		};

		lightPartition.worldSpacePrefixSumPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&worldAssignmentPrefix);

		if (PipelineHandleIndex() == lightPartition.worldSpacePrefixSumPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Prefix Sum After failed creation"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTDIRECTCOUNT], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.typeCountAlloc, 0, 1, 0);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 1);
		builder.UploadConstant(&genericLightWorldRSContext, &mainGrid, 0);

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ShaderResourceSetHandle descriptorHandle = builder();

		ComputeIntermediaryPipelineInfo pipeinfo = {
				.x = COUNTHOWMANYSTRIDESNEEDED(partitionCount, 32),
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTDIRECTCOUNT],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = &descriptorHandle
		};

		lightPartition.directTypeCountPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeinfo);

		if (PipelineHandleIndex() == lightPartition.directTypeCountPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Direct Grid Count failed"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTDIRECTASSIGN], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.typeCountAlloc, 0, 1, 0);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalLightBuffer, 0, 1, 1);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.gridOffsetsAlloc, 0, 1, 2);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.worldSpaceDivisionAlloc, 0, 1, 3);

		std::array offsetIndices = { lightPartition.directLightOffset, lightPartition.pointLightOffset, lightPartition.spotLightOffset };

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, offsetIndices.data(), 0, 3, 4);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 5);

		builder.UploadConstant(&genericLightWorldRSContext, &mainGrid, 0);

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ShaderResourceSetHandle descriptorHandle = builder();

		ComputeIntermediaryPipelineInfo pipeinfo = {
				.x = COUNTHOWMANYSTRIDESNEEDED(partitionCount, 32),
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTDIRECTASSIGN],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = &descriptorHandle
		};

		lightPartition.directTypeAssignPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeinfo);

		if (PipelineHandleIndex() == lightPartition.directTypeAssignPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Direct Grid Assign failed"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTSPOTCOUNT], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.typeCountAlloc, 0, 1, 0);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalLightBuffer, 0, 1, 1);

		std::array offsetIndices = { lightPartition.directLightOffset, lightPartition.pointLightOffset, lightPartition.spotLightOffset };

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, offsetIndices.data(), 0, 3, 2);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 3);

		builder.UploadConstant(&genericLightWorldRSContext, &mainGrid, 0);

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ShaderResourceSetHandle descriptorHandle = builder();

		ComputeIntermediaryPipelineInfo pipeinfo = {
				.x = COUNTHOWMANYSTRIDESNEEDED(partitionCount, 32),
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTSPOTCOUNT],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = &descriptorHandle
		};

		lightPartition.spotTypeCountPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeinfo);

		if (PipelineHandleIndex() == lightPartition.spotTypeCountPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Spot Grid Count failed"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTSPOTASSIGN], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.typeCountAlloc, 0, 1, 0);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalLightBuffer, 0, 1, 1);
		std::array offsetIndices = { lightPartition.directLightOffset, lightPartition.pointLightOffset, lightPartition.spotLightOffset };
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, offsetIndices.data(), 0, 3, 2);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.gridOffsetsAlloc, 0, 1, 3);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.worldSpaceDivisionAlloc, 0, 1, 4);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 5);

		builder.UploadConstant(&genericLightWorldRSContext, &mainGrid, 0);

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ShaderResourceSetHandle descriptorHandle = builder();

		ComputeIntermediaryPipelineInfo pipeinfo = {
				.x = COUNTHOWMANYSTRIDESNEEDED(partitionCount, 32),
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTSPOTASSIGN],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = &descriptorHandle
		};

		lightPartition.spotTypeAssignPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeinfo);

		if (PipelineHandleIndex() == lightPartition.spotTypeAssignPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Spot Grid Assign failed"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTPOINTCOUNT], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.typeCountAlloc, 0, 1, 0);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalLightBuffer, 0, 1, 1);

		std::array offsetIndices = { lightPartition.directLightOffset, lightPartition.pointLightOffset, lightPartition.spotLightOffset };

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, offsetIndices.data(), 0, 3, 2);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 3);

		builder.UploadConstant(&genericLightWorldRSContext, &mainGrid, 0);

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ShaderResourceSetHandle descriptorHandle = builder();

		ComputeIntermediaryPipelineInfo pipeinfo = {
				.x = COUNTHOWMANYSTRIDESNEEDED(partitionCount, 32),
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTPOINTCOUNT],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = &descriptorHandle
		};

		lightPartition.pointTypeCountPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeinfo);

		if (PipelineHandleIndex() == lightPartition.pointTypeCountPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Point Grid Count failed"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTPOINTASSIGN], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.typeCountAlloc, 0, 1, 0);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalLightBuffer, 0, 1, 1);
		std::array offsetIndices = { lightPartition.directLightOffset, lightPartition.pointLightOffset, lightPartition.spotLightOffset };
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, offsetIndices.data(), 0, 3, 2);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.gridOffsetsAlloc, 0, 1, 3);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.worldSpaceDivisionAlloc, 0, 1, 4);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 5);

		builder.UploadConstant(&genericLightWorldRSContext, &mainGrid, 0);

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ShaderResourceSetHandle descriptorHandle = builder();

		ComputeIntermediaryPipelineInfo pipeinfo = {
				.x = COUNTHOWMANYSTRIDESNEEDED(partitionCount, 32),
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTPOINTASSIGN],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = &descriptorHandle
		};

		lightPartition.pointTypeAssignPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeinfo);

		if (PipelineHandleIndex() == lightPartition.pointTypeAssignPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Point Grid Assign failed"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTSHADOWMAPWORLDPOINTCNT], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.gridOffsetsAlloc, 0, 1, 0);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 1);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.worldSpaceDivisionAlloc, 0, 1, 2);

		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.deviceCountsAlloc, 0, 1, 3);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.deviceOffsetsAlloc, 0, 1, 4);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.worldSpaceDivisionAlloc, 0, 1, 5);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalRenderableLocation, 0, 1, 6);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalMeshLocation, 0, 1, 7);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalGeometryRenderableLocation, 0, 1, 8);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalLightBuffer, 0, 1, 9);

		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullPointLightCount, 0, 1, 10);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullGridIdentifiers, 0, 1, 11);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalMeshRenderableTransforms, 0, 1, 12);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalGeometryRenderableTransforms, 1, 1, 12);


		builder.UploadConstant(&genericLightWorldRSContext, &mainIndirectDrawData.commandBufferCount, 0);
		builder.UploadConstant(&genericLightWorldRSContext, &globalLightCount, 1);

		std::array<ShaderResourceSetHandle, 1> descriptor = { builder() };

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ComputeIntermediaryPipelineInfo pipeInfo = {
				.x = partitionCount,
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTSHADOWMAPWORLDPOINTCNT],
				.descCount = 1,
				.indirectDispatchAllocation = mainShadowMapManager.shadowMapCullIndirectArgs,
				.descriptorsetid = descriptor.data()
		};

		mainShadowMapManager.shadowClippingPointCountPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeInfo);

		if (PipelineHandleIndex() == mainShadowMapManager.shadowClippingPointCountPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Point Count Shadow Map failed creation"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTSHADOWMAPWORLDPOINTASSIGN], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.gridOffsetsAlloc, 0, 1, 0);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 1);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.worldSpaceDivisionAlloc, 0, 1, 2);

		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.deviceCountsAlloc, 0, 1, 3);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.deviceOffsetsAlloc, 0, 1, 4);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.worldSpaceDivisionAlloc, 0, 1, 5);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalRenderableLocation, 0, 1, 6);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalMeshLocation, 0, 1, 7);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalGeometryRenderableLocation, 0, 1, 8);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalLightBuffer, 0, 1, 9);

		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapOffsetsAlloc, 0, 1, 10);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapAssignmentsAlloc, 0, 1, 11);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullMeshWriteOffsets, 0, 1, 12);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullGridIdentifiers, 0, 1, 13);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalMeshRenderableTransforms, 0, 1, 14);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalGeometryRenderableTransforms, 1, 1, 14);

		builder.UploadConstant(&genericLightWorldRSContext, &mainIndirectDrawData.commandBufferCount, 0);
		builder.UploadConstant(&genericLightWorldRSContext, &globalLightCount, 1);

		std::array<ShaderResourceSetHandle, 1> descriptor = { builder() };

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ComputeIntermediaryPipelineInfo pipeInfo = {
				.x = partitionCount,
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTSHADOWMAPWORLDPOINTASSIGN],
				.descCount = 1,
				.indirectDispatchAllocation = mainShadowMapManager.shadowMapCullIndirectArgs,
				.descriptorsetid = descriptor.data()
		};

		mainShadowMapManager.shadowClippingPointAssignPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeInfo);

		if (PipelineHandleIndex() == mainShadowMapManager.shadowClippingPointAssignPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Point Assign Shadow Map failed creation"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTSHADOWMAPWORLDSPOTCNT], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.gridOffsetsAlloc, 0, 1, 0);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 1);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.worldSpaceDivisionAlloc, 0, 1, 2);

		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.deviceCountsAlloc, 0, 1, 3);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.deviceOffsetsAlloc, 0, 1, 4);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.worldSpaceDivisionAlloc, 0, 1, 5);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalRenderableLocation, 0, 1, 6);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalMeshLocation, 0, 1, 7);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalGeometryRenderableLocation, 0, 1, 8);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalLightBuffer, 0, 1, 9);

		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullSpotLightCount, 0, 1, 10);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullGridIdentifiers, 0, 1, 11);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalMeshRenderableTransforms, 0, 1, 12);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalGeometryRenderableTransforms, 1, 1, 12);

		builder.UploadConstant(&genericLightWorldRSContext, &mainIndirectDrawData.commandBufferCount, 0);
		builder.UploadConstant(&genericLightWorldRSContext, &globalLightCount, 1);

		std::array<ShaderResourceSetHandle, 1> descriptor = { builder() };

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ComputeIntermediaryPipelineInfo pipeInfo = {
				.x = partitionCount,
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTSHADOWMAPWORLDSPOTCNT],
				.descCount = 1,
				.indirectDispatchAllocation = mainShadowMapManager.shadowMapCullIndirectArgs,
				.descriptorsetid = descriptor.data()
		};

		mainShadowMapManager.shadowClippingSpotCountPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeInfo);

		if (PipelineHandleIndex() == mainShadowMapManager.shadowClippingSpotCountPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Spot Count Shadow Map failed creation"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTSHADOWMAPWORLDSPOTASSIGN], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.gridOffsetsAlloc, 0, 1, 0);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 1);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.worldSpaceDivisionAlloc, 0, 1, 2);

		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.deviceCountsAlloc, 0, 1, 3);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.deviceOffsetsAlloc, 0, 1, 4);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.worldSpaceDivisionAlloc, 0, 1, 5);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalRenderableLocation, 0, 1, 6);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalMeshLocation, 0, 1, 7);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalGeometryRenderableLocation, 0, 1, 8);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalLightBuffer, 0, 1, 9);

		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapOffsetsAlloc, 0, 1, 10);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapAssignmentsAlloc, 0, 1, 11);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullMeshWriteOffsets, 0, 1, 12);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullGridIdentifiers, 0, 1, 13);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalMeshRenderableTransforms, 0, 1, 14);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalGeometryRenderableTransforms, 1, 1, 14);

		builder.UploadConstant(&genericLightWorldRSContext, &mainIndirectDrawData.commandBufferCount, 0);
		builder.UploadConstant(&genericLightWorldRSContext, &globalLightCount, 1);

		std::array<ShaderResourceSetHandle, 1> descriptor = { builder() };

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ComputeIntermediaryPipelineInfo pipeInfo = {
				.x = partitionCount,
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTSHADOWMAPWORLDSPOTASSIGN],
				.descCount = 1,
				.indirectDispatchAllocation = mainShadowMapManager.shadowMapCullIndirectArgs,
				.descriptorsetid = descriptor.data()
		};

		mainShadowMapManager.shadowClippingSpotAssignPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeInfo);

		if (PipelineHandleIndex() == mainShadowMapManager.shadowClippingSpotAssignPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Spot Assign Shadow Map failed creation"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTSHADOWMAPWORLDDIRECTCNT], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 0);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.deviceCountsAlloc, 0, 1, 1);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.deviceOffsetsAlloc, 0, 1, 2);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.worldSpaceDivisionAlloc, 0, 1, 3);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullDirectLightCount, 0, 1, 4);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullGridIdentifiers, 0, 1, 5);

		builder.UploadConstant(&genericLightWorldRSContext, &mainIndirectDrawData.commandBufferCount, 0);
		builder.UploadConstant(&genericLightWorldRSContext, &globalLightCount, 1);

		std::array<ShaderResourceSetHandle, 1> descriptor = { builder() };

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ComputeIntermediaryPipelineInfo pipeInfo = {
				.x = partitionCount,
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTSHADOWMAPWORLDDIRECTCNT],
				.descCount = 1,
				.indirectDispatchAllocation = mainShadowMapManager.shadowMapCullIndirectArgs,
				.descriptorsetid = descriptor.data()
		};

		mainShadowMapManager.shadowClippingDirectCountPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeInfo);

		if (PipelineHandleIndex() == mainShadowMapManager.shadowClippingDirectCountPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Direct Count Shadow Map failed creation"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[LIGHTSHADOWMAPWORLDDIRECTASSIGN], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.gridOffsetsAlloc, 0, 1, 0);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.gridCountsAlloc, 0, 1, 1);
		builder.BindBufferView(&genericLightWorldRSContext, &lightPartition.worldSpaceDivisionAlloc, 0, 1, 2);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.deviceCountsAlloc, 0, 1, 3);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.deviceOffsetsAlloc, 0, 1, 4);
		builder.BindBufferView(&genericLightWorldRSContext, &worldSpaceAssignment.worldSpaceDivisionAlloc, 0, 1, 5);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapOffsetsAlloc, 0, 1, 6);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapAssignmentsAlloc, 0, 1, 7);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullMeshWriteOffsets, 0, 1, 8);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullGridIdentifiers, 0, 1, 9);

		builder.UploadConstant(&genericLightWorldRSContext, &mainIndirectDrawData.commandBufferCount, 0);
		builder.UploadConstant(&genericLightWorldRSContext, &globalLightCount, 1);

		std::array<ShaderResourceSetHandle, 1> descriptor = { builder() };

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ComputeIntermediaryPipelineInfo pipeInfo = {
				.x = partitionCount,
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[LIGHTSHADOWMAPWORLDDIRECTASSIGN],
				.descCount = 1,
				.indirectDispatchAllocation = mainShadowMapManager.shadowMapCullIndirectArgs,
				.descriptorsetid = descriptor.data()
		};

		mainShadowMapManager.shadowClippingDirectAssignPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeInfo);

		if (PipelineHandleIndex() == mainShadowMapManager.shadowClippingDirectAssignPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Direct Assign Shadow Map failed creation"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[SHADOWMAPREDUCEANDCOMMAND], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullDirectLightCount, 0, 1, 0);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullPointLightCount, 0, 1, 1);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullSpotLightCount, 0, 1, 2);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapOffsetsAlloc, 0, 1, 3);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCountsAlloc, 0, 1, 4);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapObjectIDsAlloc, 0, 1, 5);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapObjectIDsAllocTris, 1, 1, 5);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapObjectCountAlloc, 0, 1, 6);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapIndirectBufferAlloc, 0, 1, 7);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapObjectCountAllocTris, 1, 1, 6);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapIndirectBufferAllocTris, 1, 1, 7);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalRenderableLocation, 0, 1, 8);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalMeshLocation, 0, 1, 9);

		builder.UploadConstant(&genericLightWorldRSContext, &mainIndirectDrawData.commandBufferCount, 0);
		builder.UploadConstant(&genericLightWorldRSContext, &globalLightCount, 1);

		std::array<ShaderResourceSetHandle, 1> descriptor = { builder() };

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ComputeIntermediaryPipelineInfo pipeInfo = {
				.x = 1, //COUNTHOWMANYSTRIDESNEEDED(maxObjCount, 32)
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[SHADOWMAPREDUCEANDCOMMAND],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = descriptor.data()
		};

		mainShadowMapManager.shadowClippingReduceCommandPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeInfo);

		if (PipelineHandleIndex() == mainShadowMapManager.shadowClippingReduceCommandPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Light Reduce and Command Shadow Map failed creation"));
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder builder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[SHADOWMAPGRIDCULLING], 0, MAX_FRAMES_IN_FLIGHT);

		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &globalBufferLocation, 0, 1, 0);
		builder.BindBufferView(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullGridIdentifiers, 0, 1, 1);
		builder.BindBufferToShaderResource(&genericLightWorldRSContext, &mainShadowMapManager.shadowMapCullIndirectArgs, 0, 1, 2);

		builder.UploadConstant(&genericLightWorldRSContext, &mainGrid, 0);

		std::array<ShaderResourceSetHandle, 1> descriptor = { builder() };

		if (genericLightWorldRSContext.contextFailed)
		{
			genericLightWorldRSContext.contextLogger->ProcessMessage();
			return -1;
		}

		ComputeIntermediaryPipelineInfo pipeInfo = {
				.x = COUNTHOWMANYSTRIDESNEEDED(partitionCount, 32),
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[SHADOWMAPGRIDCULLING],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = descriptor.data()
		};

		mainShadowMapManager.shadowClippingGridPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipeInfo);

		if (PipelineHandleIndex() == mainShadowMapManager.shadowClippingGridPipeline)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Shadow Map Grid Culling failed creation"));
			return -1;
		}
	}

	return 0;
}

void RecreateFrameGraphAttachments(uint32_t width, uint32_t height)
{
	mainRTVSlab.dataAllocator = 0;
	mainDSVSlab.dataAllocator = 0;

	GlobalRenderer::gRenderInstance.CreateSwapChainAttachment(mssaShadowLay, 0, mainPresentationSwapChain, nullptr, ImageMemoryIndex());

	GlobalRenderer::gRenderInstance.CreatePerFrameAttachment(mssaShadowLay, 1, MAX_FRAMES_IN_FLIGHT, mainShadowWidth, mainShadowHeight, &mainDSVSlab, mainDSVIndex);

	GlobalRenderer::gRenderInstance.CreateSwapChainAttachment(mssaShadowLay, 2, mainPresentationSwapChain, &mainRTVSlab, mainRTVIndex);

	GlobalRenderer::gRenderInstance.CreateSwapChainAttachment(mssaShadowLay, 3, mainPresentationSwapChain, &mainDSVSlab, mainDSVIndex);

	GlobalRenderer::gRenderInstance.CreatePerFrameAttachment(mssaShadowLay, 4, MAX_FRAMES_IN_FLIGHT, width, height, &mainRTVSlab, mainRTVIndex);

	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(BasicShadow, 0, 1, { CLEARDEPTH, {1.0, 0} });
	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(BasicShadow, 1, 0, { CLEARCOLOR, {0.0, 0.0, 0.0, 0.0} });

	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(MSAAShadowMapping, 0, 1, { CLEARDEPTH, {1.0, 0} });
	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(MSAAShadowMapping, 1, 4, { CLEARCOLOR, {0.0, 0.0, 0.0, 0.0} });
	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(MSAAShadowMapping, 1, 0, { CLEARCOLOR, {0.0, 0.0, 0.0, 0.0} });
	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(MSAAShadowMapping, 1, 2, { CLEARCOLOR, {0.0, 0.0, 0.0, 0.0} });
	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(MSAAShadowMapping, 1, 3, { CLEARDEPTH, {1.0, 0} });

	GlobalRenderer::gRenderInstance.CreateFrameBuffer(BasicShadow, 0, RenderPassType::PER_FRAME_IMAGE_COUNT);
	GlobalRenderer::gRenderInstance.CreateFrameBuffer(BasicShadow, 1, RenderPassType::SWAPCHAIN_IMAGE_COUNT);

	GlobalRenderer::gRenderInstance.CreateFrameBuffer(MSAAShadowMapping, 0, RenderPassType::PER_FRAME_IMAGE_COUNT);
	GlobalRenderer::gRenderInstance.CreateFrameBuffer(MSAAShadowMapping, 1, RenderPassType::SWAPCHAIN_IMAGE_COUNT);

	int viewIndex = GlobalRenderer::gRenderInstance.CreateAttachmentImageView(BasicShadow, 1, 0, 1, 0, 1, DEPTH_IMAGE_ASPECT, ImageLayout::SHADERREADABLE);

	GlobalRenderer::gRenderInstance.UploadFrameAttachmentResource(BasicShadow, 1, viewIndex, smdpd.fullScreenDescriptorSet, 0, 0);
	
	viewIndex = GlobalRenderer::gRenderInstance.CreateAttachmentImageView(MSAAShadowMapping, 4, 0, 1, 0, 1, COLOR_IMAGE_ASPECT, ImageLayout::SHADERREADABLE);
	
	GlobalRenderer::gRenderInstance.UploadFrameAttachmentResource(MSAAShadowMapping, 4, viewIndex, globalUIIDResourceHandle, 2, 0);

	viewIndex = GlobalRenderer::gRenderInstance.CreateAttachmentImageView(MSAAShadowMapping, 1, 0, 1, 0, 1, DEPTH_IMAGE_ASPECT, ImageLayout::SHADERREADABLE);

	GlobalRenderer::gRenderInstance.UploadFrameAttachmentResource(MSAAShadowMapping, 1, viewIndex, globalTexturesDescriptor, 5, 0);
		
	GlobalRenderer::gRenderInstance.ResetCommandList(mainCommandStreamIndex);
	GlobalRenderer::gRenderInstance.AddComputeCommandQueue(mainCommandStreamIndex, mainComputeQueueIndex);
	GlobalRenderer::gRenderInstance.AddAttachmentCommandQueue(mainCommandStreamIndex, currentFrameGraphIndex);
}

int CreateSkyBox()
{
	uint16_t BoxIndices[36] = {
		2,  1,  0,
		1,  2,  3,
		4,  5,  6,
		7,  6,  5,
		8,  9,  10,
		11, 10, 9,
	   14, 13, 12,
	   13, 14, 15,
	   18, 17, 16,
	   17, 18, 19,
	   20, 21, 22,
	   23, 22, 21
	};

	Vector4f BoxVerts[24] =
	{
		Vector4f(1.0,  1.0,  1.0, 1.0),
		Vector4f(1.0,  1.0, -1.0, 1.0),
		Vector4f(1.0, -1.0,  1.0, 1.0),
		Vector4f(1.0, -1.0, -1.0, 1.0),
		Vector4f(-1.0,  1.0,  1.0, 1.0),
		Vector4f(-1.0,  1.0, -1.0, 1.0),
		Vector4f(-1.0, -1.0,  1.0, 1.0),
		Vector4f(-1.0, -1.0, -1.0, 1.0),
		Vector4f(-1.0,  1.0,  1.0, 1.0),
		Vector4f(1.0,  1.0,  1.0, 1.0),
		Vector4f(-1.0,  1.0, -1.0, 1.0),
		Vector4f(1.0,  1.0, -1.0, 1.0),
		Vector4f(-1.0, -1.0,  1.0, 1.0),
		Vector4f(1.0, -1.0,  1.0, 1.0),
		Vector4f(-1.0, -1.0, -1.0, 1.0),
		Vector4f(1.0, -1.0, -1.0, 1.0),
		Vector4f(-1.0,  1.0,  1.0, 1.0),
		Vector4f(1.0,  1.0,  1.0, 1.0),
		Vector4f(-1.0, -1.0,  1.0, 1.0),
		Vector4f(1.0, -1.0,  1.0, 1.0),
		Vector4f(-1.0,  1.0, -1.0, 1.0),
		Vector4f(1.0,  1.0, -1.0, 1.0),
		Vector4f(-1.0, -1.0, -1.0, 1.0),
		Vector4f(1.0, -1.0, -1.0, 1.0)
	};


	AllocationInstanceIndex vertexAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(BoxVerts), 1, 64, AllocationType::STATIC, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::NO_BUFFER_ALIGNMENT,  globalVertexBuffer, &vertexBufferAlloc);
	AllocationInstanceIndex indexAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, sizeof(BoxIndices), 1, 64, AllocationType::STATIC, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, globalIndexBuffer, &indexBufferAlloc);

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(BoxVerts, vertexAlloc, sizeof(BoxVerts), 0, TransferType::CACHED);
	GlobalRenderer::gRenderInstance.UpdateDriverMemory(BoxIndices, indexAlloc, sizeof(BoxIndices), 0, TransferType::CACHED);

	StringView name = STRING_VIEW_FROM_LITERAL("skybox.dds");

	skyboxCubeImage = ReadCubeImageUploadByFile(&name, 1, DDS);

	static Matrix4f matrix = Identity4f();

	matrix.axes.translate = Vector4f(-30.0, 0.0, 0.0, 1.0f);

	ShaderResourceSetContext genericSkyBoxRSontext{ &mainAppLogger, false };

	ShaderResourceSetBuilder camSkyboxData = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[SKYBOX], 0, MAX_FRAMES_IN_FLIGHT);
	ShaderResourceSetBuilder skyboxDesc = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[SKYBOX], 1, MAX_FRAMES_IN_FLIGHT);

	int viewIndex = 0;

	camSkyboxData.BindBufferToShaderResource(&genericSkyBoxRSontext, &globalBufferLocation, 0, 1, 0);
	skyboxDesc.BindSampledImageToShaderResource(&genericSkyBoxRSontext, &skyboxCubeImage, &viewIndex, &mainLinearSampler, 1, 0, 0);
	skyboxDesc.UploadConstant(&genericSkyBoxRSontext, &matrix, 0);

	if (genericSkyBoxRSontext.contextFailed)
	{
		genericSkyBoxRSontext.contextLogger->ProcessMessage();
		return -1;
	}

	std::array<ShaderResourceSetHandle, 2> skyboxDescs = {  camSkyboxData(), skyboxDesc() };

	GraphicsIntermediaryPipelineInfo skyboxInfo = {
		
		.vertexBufferHandle = vertexAlloc,
		.vertexCount = 24,
		.pipelinename = pipelineHandles[SKYBOX],
		.descCount = 2,
		.descriptorsetid = skyboxDescs.data(),
		.indexBufferHandle = indexAlloc,
		.indexCount = 36,
		.instanceCount = 1,
		.indexSize = 2,
		.indirectAllocation = ~0,
		.indirectDrawCount = 0,
		.indirectCountAllocation = ~0
	};

	skyboxPipeline = GlobalRenderer::gRenderInstance.CreateGraphicsPipelineObject(&skyboxInfo);

	if (PipelineHandleIndex() == skyboxPipeline)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Skybox Pipeline failed creation"));
		return -1;
	}

	return 0;
}

int ApplicationLoop::InitializeRuntime()
{
	queueSema.Create();

	threadHandle = ThreadManager::LaunchOSBackgroundThread(ScanSTDIN, &stopThreadServer);

	mainDictionary.textureCache = (uintptr_t)mainTextureCacheMemory;
	
	mainDictionary.textureSize = sizeof(mainTextureCacheMemory);

	OSWindowSeedEventBuffer(&mainWindow.windowData, MainWindowEventBuffer, sizeof(MainWindowEventBuffer));

	mainWindow.CreateMainWindow(800, 600, "SMB Reader");

	RenderInstanceCreateInfo riCreateInfo{};
	riCreateInfo.maxAttachmentGraphTemplates = mainLayoutAttachments.size();
	riCreateInfo.maxAttachmentGraphInstances = 2;
	riCreateInfo.maxImagePoolsCount = 10;
	riCreateInfo.maxBufferPoolsCount = 10;
	riCreateInfo.maxRenderTargets = 20;
	riCreateInfo.maxShaderGraphs = 70;
	riCreateInfo.maxShaderHandles = 60;
	riCreateInfo.maxDescriptorManagers = 1;
	riCreateInfo.maxShaderResourceTemplates = 60;
	riCreateInfo.maxComputeQueues = 10;
	riCreateInfo.maxRenderQueues = 10;
	riCreateInfo.maxPipelineTemplates = 15;
	riCreateInfo.maxPipelineInstances = 55;
	riCreateInfo.maxPipelineHandles = 60;
	riCreateInfo.maxAllocations = 150;
	riCreateInfo.maxGPUCommandsStreams = 1;
	riCreateInfo.maxTextureHandles = 100;
	riCreateInfo.maxSamplerHandles = 5;
	riCreateInfo.maxResourceStatuses = 200;
	riCreateInfo.commandBuffersSize = 32 * KiB;
	riCreateInfo.commandsCacheSize = 64 * KiB;
	riCreateInfo.internalLoggerRingSize = 8 * KiB;
	riCreateInfo.numberOfDriverHostAllocations = 800;
	riCreateInfo.numberOfTransferCommandAllocations = 30;
	riCreateInfo.numberOfResourceUpdateAllocations = 30;
	riCreateInfo.numberOfDriverDeviceAllocations = 60;
	riCreateInfo.numberOfImageMemoryAllocations = 30;
	riCreateInfo.maxWindows = 1;
	riCreateInfo.maxSwapChains = 1;
	riCreateInfo.maxGPUS = 1;
	riCreateInfo.maxLogicalDevices = 1;

	OSGetSTDOutput(&riCreateInfo.internalRendererHandle);

	GPUFeatureRequest request{};

	request.desiredMaxImageWidth = 4096;
	request.desiredMaxImageHeight = 4096;
	request.deviceType = DISCRETE | INTEGRATED;
	request.requireDescriptorBindingPartiallyBound = true;
	request.requireDescriptorBindingSampledImageUpdateAfterBind = true;
	request.requireDescriptorBindingUpdateUnusedWhilePending = true;
	request.requireDescriptorBindingVariableDescriptorCount = true;
	request.requireShaderSampledImageArrayNonUniformIndexing = true;
	request.requireStorageBuffer8BitAccess = true;
	request.requireDrawIndirectCount = true;
	request.requireRuntimeDescriptorArray = true;
	request.requireGeometryShader = false;
	request.requireTextureCompressionBC = true;
	request.requireTessellationShader = false;
	request.requireSamplerAnisotropy = true;
	request.requireMultiDrawIndirect = true;
	request.requireWideLines = true;
	request.requireTimelineSemaphores = true;
	request.shaderStorageTexelBufferArrayDynamicIndexing = true;
	request.shaderUniformTexelBufferArrayDynamicIndexing = true;
	request.clipDistance = true;

	LogicalDeviceFeatures deviceFeatures{};

	deviceFeatures.useSPVDebugInfo = true;
	deviceFeatures.useSPVDrawParameters = true;
	deviceFeatures.useSwapChain = true;
	deviceFeatures.useSwapChainMaintenance = true;

	GlobalRenderer::gRenderInstance.CreateRenderInstance(&riCreateInfo, &RenderInstanceMemoryAllocator, &RenderInstanceTemporaryAllocator);

	int rendererRetCode = GlobalRenderer::gRenderInstance.CreateHighLevelInstance(800 * KiB, 128 * KiB, 4 * KiB, 96 * KiB, true);

	if (rendererRetCode)
	{
		return -1;
	}

	OSWindowInternalData internalWindowData;
	
	mainWindow.GetInternalData(&internalWindowData);

	mainPresentationWindow = GlobalRenderer::gRenderInstance.CreateWindowedSurface(&internalWindowData);

	if (mainPresentationWindow == WindowIndex())
	{
		return -1;
	}

	int foundPhysicalDevice = GlobalRenderer::gRenderInstance.OpenPhysicalDevicePicker();

	if (foundPhysicalDevice)
	{
		
		return -1;
	}

	mainGPU = GlobalRenderer::gRenderInstance.CreatePhysicalDeviceAdapterWithQuerying(&request, &deviceFeatures);

	if (RenderPhysicalDeviceIndex() == mainGPU)
	{
		return -1;
	}

	GlobalRenderer::gRenderInstance.ClosePhysicalDevicePicker();

	LogicalDeviceCreateInfo lDeviceCreateInfo{};

	lDeviceCreateInfo.maxQueries = 10;
	lDeviceCreateInfo.physicalDeviceIndex = mainGPU;
	lDeviceCreateInfo.surfaceIndexForPresent = mainPresentationWindow;
	lDeviceCreateInfo.requestedDeviceFeatures = &deviceFeatures;
	lDeviceCreateInfo.requestedPhysicalFeatures = &request;
	lDeviceCreateInfo.deviceInstCacheSize = 96 * KiB;
	lDeviceCreateInfo.deviceInstHandleSize = 16 * KiB;
	lDeviceCreateInfo.deviceInstPermanentSize = 32 * KiB;
	lDeviceCreateInfo.driverCacheSize = 16 * KiB;
	lDeviceCreateInfo.driverPermanentSize = 4 * MiB;
	lDeviceCreateInfo.maxFramesInFlight = MAX_FRAMES_IN_FLIGHT;
	lDeviceCreateInfo.maxConcurrentRecordings = 1;
	lDeviceCreateInfo.maxAllocations = 150;
	lDeviceCreateInfo.maxTextureHandles = 100;
	lDeviceCreateInfo.separateQueues = false;

	mainLogicalDevice = GlobalRenderer::gRenderInstance.CreateLogicalDevice(&lDeviceCreateInfo);

	if (RenderDeviceIndex() == mainLogicalDevice)
	{
		return -1;
	}

	rendererRetCode = GlobalRenderer::gRenderInstance.CreatePerFrameStagingBuffers(mainLogicalDevice, 128 * MiB);

	if (rendererRetCode)
	{
		return -1;
	}

	std::array<DescriptorTypes, 4> descriptorTypes =
	{
		DescriptorTypes::UNIFORM_DESCRIPTOR,
		DescriptorTypes::UNORDERED_ACCESS_DESCRIPTOR,
		DescriptorTypes::SAMPLER_DESCRIPTOR,
		DescriptorTypes::SAMPLED_IMAGE_DESCRIPTOR,
	};

	std::array<uint32_t, 4> descriptorCounts =
	{
		50,
		50,
		10,
		50,
	};

	mainDescriptorManagerIndex = GlobalRenderer::gRenderInstance.CreateDescriptorHeap(mainLogicalDevice, descriptorTypes.data(), descriptorCounts.data(), 4, 100, 75);

	if (ShaderResourceManagerIndex() == mainDescriptorManagerIndex)
	{
		return -1;
	}

	mainDeviceBuffer = GlobalRenderer::gRenderInstance.CreateUniversalBuffer(mainLogicalDevice, mainDeviceSize, MemoryTypeBits::DEVICE_MEMORY_TYPE);

	if (BufferMemoryIndex() == mainDeviceBuffer)
	{
		return -1;
	}

	mainHostBuffer = GlobalRenderer::gRenderInstance.CreateUniversalBuffer(mainLogicalDevice, mainHostSize, MemoryTypeBits::HOST_MEMORY_COHERENT_TYPE);

	if (BufferMemoryIndex() == mainHostBuffer)
	{
		return -1;
	}

	ImageFormat requestedColorFormats = ImageFormat::B8G8R8A8;

	ImageFormat mainColorFormat = GlobalRenderer::gRenderInstance.FindSupportedBackBufferColorFormat(mainGPU, mainPresentationWindow, &requestedColorFormats, 1);

	if (ImageFormat::IMAGE_UNKNOWN == mainColorFormat)
	{
		return -1;
	}

	ImageFormat requestedDSVFormats = ImageFormat::D24UNORMS8STENCIL;

	ImageFormat mainDepthFormat = GlobalRenderer::gRenderInstance.FindSupportedDepthFormat(mainLogicalDevice, &requestedDSVFormats, 1);

	if (ImageFormat::IMAGE_UNKNOWN == mainDepthFormat)
	{
		return -1;
	}

	mainRTVIndex = GlobalRenderer::gRenderInstance.CreateImagePool(
		mainLogicalDevice, mainRTVSize, mainColorFormat, 4096, 4096,
		ImageUsageFlagBits::TRANSFER_SRC | ImageUsageFlagBits::TRANSFER_DEST
		| ImageUsageFlagBits::COLOR_ATTACHMENT,
		MemoryTypeBits::DEVICE_MEMORY_TYPE
		);

	if (ImageMemoryIndex() == mainRTVIndex)
	{
		return -1;
	}

	mainDSVIndex = GlobalRenderer::gRenderInstance.CreateImagePool(
		mainLogicalDevice, mainDSVSize, mainDepthFormat, 4096, 4096,
		ImageUsageFlagBits::TRANSFER_SRC | ImageUsageFlagBits::TRANSFER_DEST|
		ImageUsageFlagBits::SAMPLED | ImageUsageFlagBits::DEPTH_ATTACHMENT | 
		ImageUsageFlagBits::STENCIL_ATTACHMENT,
		MemoryTypeBits::DEVICE_MEMORY_TYPE);

	if (ImageMemoryIndex() == mainDSVIndex)
	{
		return -1;
	}

	mssaShadowLay = GlobalRenderer::gRenderInstance.CreateAttachmentGraph(mainLogicalDevice, mainLayoutAttachments[0]);

	if (AttachmentGraphLayoutIndex() == mssaShadowLay)
	{
		return -1;
	}

	BasicShadow = GlobalRenderer::gRenderInstance.CreateAttachmentGraphInstance(mainLogicalDevice, mssaShadowLay, 1);
	MSAAShadowMapping = GlobalRenderer::gRenderInstance.CreateAttachmentGraphInstance(mainLogicalDevice, mssaShadowLay, 0);

	if (AttachmentGraphInstanceIndex() == BasicShadow || AttachmentGraphInstanceIndex() == MSAAShadowMapping)
	{
		return -1;
	}

	currentFrameGraphIndex = MSAAShadowMapping;

	frameGraphsCount = 2;

	mainPresentationSwapChain = GlobalRenderer::gRenderInstance.CreateSwapChainHandle(mainLogicalDevice, mainPresentationWindow, mainColorFormat, 800, 600);

	if (SwapChainIndex() == mainPresentationSwapChain)
	{
		return -1;
	}

	rendererRetCode = GlobalRenderer::gRenderInstance.CreateSwapChainAttachment(mssaShadowLay, 0, mainPresentationSwapChain, nullptr, ImageMemoryIndex());

	if (rendererRetCode)
	{
		return -1;
	}

	rendererRetCode = GlobalRenderer::gRenderInstance.CreatePerFrameAttachment(mssaShadowLay, 1, MAX_FRAMES_IN_FLIGHT, mainShadowWidth, mainShadowHeight, &mainDSVSlab, mainDSVIndex);

	if (rendererRetCode)
	{
		return -1;
	}

	rendererRetCode = GlobalRenderer::gRenderInstance.CreateSwapChainAttachment(mssaShadowLay, 2, mainPresentationSwapChain, &mainRTVSlab, mainRTVIndex);

	if (rendererRetCode)
	{
		return -1;
	}

	rendererRetCode = GlobalRenderer::gRenderInstance.CreateSwapChainAttachment(mssaShadowLay, 3, mainPresentationSwapChain, &mainDSVSlab, mainDSVIndex);

	if (rendererRetCode)
	{
		return -1;
	}

	rendererRetCode = GlobalRenderer::gRenderInstance.CreatePerFrameAttachment(mssaShadowLay, 4, MAX_FRAMES_IN_FLIGHT, 800, 600, &mainRTVSlab, mainRTVIndex);

	if (rendererRetCode)
	{
		return -1;
	}

	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(BasicShadow, 0, 1, { CLEARDEPTH, {1.0, 0} });
	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(BasicShadow, 1, 0, { CLEARCOLOR, {0.0, 0.0, 0.0, 0.0} });

	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(MSAAShadowMapping, 0, 1, { CLEARDEPTH, {1.0, 0} });
	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(MSAAShadowMapping, 1, 4, { CLEARCOLOR, {0.0, 0.0, 0.0, 0.0} });
	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(MSAAShadowMapping, 1, 0, { CLEARCOLOR, {0.0, 0.0, 0.0, 0.0} });
	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(MSAAShadowMapping, 1, 2, { CLEARCOLOR, {0.0, 0.0, 0.0, 0.0} });
	GlobalRenderer::gRenderInstance.BindResourceToAttachmnent(MSAAShadowMapping, 1, 3, { CLEARDEPTH, {1.0, 0} });

	GlobalRenderer::gRenderInstance.CreateFrameBuffer(BasicShadow, 0, RenderPassType::PER_FRAME_IMAGE_COUNT);
	GlobalRenderer::gRenderInstance.CreateFrameBuffer(BasicShadow, 1, RenderPassType::SWAPCHAIN_IMAGE_COUNT);

	GlobalRenderer::gRenderInstance.CreateFrameBuffer(MSAAShadowMapping, 0, RenderPassType::PER_FRAME_IMAGE_COUNT);
	GlobalRenderer::gRenderInstance.CreateFrameBuffer(MSAAShadowMapping, 1, RenderPassType::SWAPCHAIN_IMAGE_COUNT);

	GlobalRenderer::gRenderInstance.CreateGraphicsQueueForAttachments(MSAAShadowMapping, 0, 0);
	GlobalRenderer::gRenderInstance.CreateGraphicsQueueForAttachments(MSAAShadowMapping, 1, 0);
	GlobalRenderer::gRenderInstance.CreateGraphicsQueueForAttachments(MSAAShadowMapping, 1, 1);
	GlobalRenderer::gRenderInstance.CreateGraphicsQueueForAttachments(BasicShadow, 0, 0);
	GlobalRenderer::gRenderInstance.CreateGraphicsQueueForAttachments(BasicShadow, 1, 0);

	for (int i = 0; i < plds.size(); i++)
	{
		pldsHandles[i] = GlobalRenderer::gRenderInstance.CreateGenericRenderPipelineDescription(plds[i]);

		if (GenericRenderPipelineInfoIndex() == pldsHandles[i])
		{
			return -1;
		}
	}

	for (int i = 0; i < layouts.size(); i++)
	{
		shaderGraphHandles[i] = GlobalRenderer::gRenderInstance.CreateShaderGraphInstance(mainLogicalDevice, layouts[i]);

		if (RenderShaderGraphIndex() == shaderGraphHandles[i])
		{
			return -1;
		}
	}

	mainLinearSampler = GlobalRenderer::gRenderInstance.CreateSampler(mainLogicalDevice, 
		0, 7, 
		SamplerFilterMode::FILTER_LINEAR, SamplerFilterMode::FILTER_LINEAR, 
		SamplerAddressMode::ADDRESS_REPEAT, SamplerMipmapMode::MIPMAP_MODE_LINEAR,
		CompareOp::NONE, true
	);

	mainNearestSampler = GlobalRenderer::gRenderInstance.CreateSampler(mainLogicalDevice, 
		0, 7, 
		SamplerFilterMode::FILTER_NEAREST, SamplerFilterMode::FILTER_NEAREST, 
		SamplerAddressMode::ADDRESS_REPEAT, SamplerMipmapMode::MIPMAP_MODE_NEAREST,
		CompareOp::NONE, true
	);

	mainShadowMapSampler = GlobalRenderer::gRenderInstance.CreateSampler(mainLogicalDevice,
		0, 0,
		SamplerFilterMode::FILTER_LINEAR, SamplerFilterMode::FILTER_LINEAR,
		SamplerAddressMode::ADDRESS_CLAMP_TO_BORDER, SamplerMipmapMode::MIPMAP_MODE_NEAREST,
		CompareOp::LESSEQUAL, false
	);

	std::array frameGraphs = { MSAAShadowMapping, BasicShadow };
	std::array frameRenderPassSelection = { 0, 1, 1 };
	std::array subPassSelection = { 0, 1 };

	std::array fullScreenFrameGraphs = { BasicShadow };

	std::array shadowMapFrameGraphs = { MSAAShadowMapping, BasicShadow };
	std::array shadowMapFrameRenderPassSelection = { 0, 0 };
	std::array shadowMapFrameSubRenderPassSelection = { 0, 0 };

	pipelineHandles[GENERIC] = GlobalRenderer::gRenderInstance.CreateGraphicRenderStateObject(shaderGraphHandles[GENERIC], pldsHandles[0], frameGraphs.data(), frameRenderPassSelection.data() + 1, subPassSelection.data() + 1, 1);
	pipelineHandles[DEBUGDRAW] = GlobalRenderer::gRenderInstance.CreateGraphicRenderStateObject(shaderGraphHandles[DEBUGDRAW], pldsHandles[1], frameGraphs.data(), frameRenderPassSelection.data() + 1, subPassSelection.data() + 1, 1);
	pipelineHandles[SKYBOX] = GlobalRenderer::gRenderInstance.CreateGraphicRenderStateObject(shaderGraphHandles[SKYBOX], pldsHandles[2], frameGraphs.data(), frameRenderPassSelection.data() + 1, subPassSelection.data() + 1, 1);
	pipelineHandles[FULLSCREEN] = GlobalRenderer::gRenderInstance.CreateGraphicRenderStateObject(shaderGraphHandles[FULLSCREEN], pldsHandles[3], fullScreenFrameGraphs.data(), frameRenderPassSelection.data() + 2, subPassSelection.data(), 1);
	pipelineHandles[SHADOWMAPDRAW] = GlobalRenderer::gRenderInstance.CreateGraphicRenderStateObject(shaderGraphHandles[SHADOWMAPDRAW], pldsHandles[4], shadowMapFrameGraphs.data(), shadowMapFrameRenderPassSelection.data(), shadowMapFrameSubRenderPassSelection.data(), 2);
	pipelineHandles[JOINTVISUAL] = GlobalRenderer::gRenderInstance.CreateGraphicRenderStateObject(shaderGraphHandles[JOINTVISUAL], pldsHandles[5], frameGraphs.data(), frameRenderPassSelection.data() + 1, subPassSelection.data() + 1, 1);
	pipelineHandles[UIDRAWING] = GlobalRenderer::gRenderInstance.CreateGraphicRenderStateObject(shaderGraphHandles[UIDRAWING], pldsHandles[6], frameGraphs.data(), frameRenderPassSelection.data() + 1, subPassSelection.data() + 1, 1);
	pipelineHandles[UIOBJECTDRAWING] = GlobalRenderer::gRenderInstance.CreateGraphicRenderStateObject(shaderGraphHandles[UIOBJECTDRAWING], pldsHandles[7], frameGraphs.data(), frameRenderPassSelection.data() + 2, subPassSelection.data(), 1);
	pipelineHandles[UITEXTRENDERING] = GlobalRenderer::gRenderInstance.CreateGraphicRenderStateObject(shaderGraphHandles[UITEXTRENDERING], pldsHandles[8], frameGraphs.data(), frameRenderPassSelection.data() + 1, subPassSelection.data() + 1, 1);
	pipelineHandles[GENERICTRIS] = GlobalRenderer::gRenderInstance.CreateGraphicRenderStateObject(shaderGraphHandles[GENERIC], pldsHandles[9], frameGraphs.data(), frameRenderPassSelection.data() + 1, subPassSelection.data() + 1, 1);
	pipelineHandles[SHADOWMAPDRAWTRIS] = GlobalRenderer::gRenderInstance.CreateGraphicRenderStateObject(shaderGraphHandles[SHADOWMAPDRAW], pldsHandles[10], shadowMapFrameGraphs.data(), shadowMapFrameRenderPassSelection.data(), shadowMapFrameSubRenderPassSelection.data(), 2);

	pipelineHandles[RENDEROBJCULL] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[RENDEROBJCULL]);
	pipelineHandles[DEBUGCULL] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[DEBUGCULL]);
	pipelineHandles[PREFIXSUM] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[PREFIXSUM]);
	pipelineHandles[PREFIXADD] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[PREFIXADD]);
	pipelineHandles[WORLDORGANIZE] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[WORLDORGANIZE]);
	pipelineHandles[WORLDASSIGN] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[WORLDASSIGN]);
	pipelineHandles[UICULLING] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[UICULLING]);
	pipelineHandles[UIDEPTHCOUNT] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[UIDEPTHCOUNT]);
	pipelineHandles[UICHILDDEPTHADD] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[UICHILDDEPTHADD]);
	pipelineHandles[UIINDEXASSIGNMENT] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[UIINDEXASSIGNMENT]);
	pipelineHandles[UILAYOUTSIZES] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[UILAYOUTSIZES]);
	pipelineHandles[UIABSOLUTEPOSITION] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[UIABSOLUTEPOSITION]);
	pipelineHandles[UICURSORPOSITION] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[UICURSORPOSITION]);
	pipelineHandles[UITEXTCOUNT] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[UITEXTCOUNT]);
	pipelineHandles[UITEXTGENERATION] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[UITEXTGENERATION]);
	pipelineHandles[LIGHTDIRECTCOUNT] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTDIRECTCOUNT]);
	pipelineHandles[LIGHTDIRECTASSIGN] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTDIRECTASSIGN]);
	pipelineHandles[LIGHTPOINTCOUNT] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTPOINTCOUNT]);
	pipelineHandles[LIGHTPOINTASSIGN] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTPOINTASSIGN]);
	pipelineHandles[LIGHTSPOTCOUNT] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTSPOTCOUNT]);
	pipelineHandles[LIGHTSPOTASSIGN] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTSPOTASSIGN]);
	pipelineHandles[LIGHTTYPECOUNTASSIGN] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTTYPECOUNTASSIGN]);
	pipelineHandles[LIGHTGRIDPREFIX] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTGRIDPREFIX]);
	pipelineHandles[DEBUGCLASSIFICATION] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[DEBUGCLASSIFICATION]);
	pipelineHandles[LIGHTSHADOWMAPWORLDDIRECTCNT] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTSHADOWMAPWORLDDIRECTCNT]);
	pipelineHandles[LIGHTSHADOWMAPWORLDPOINTCNT] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTSHADOWMAPWORLDPOINTCNT]);
	pipelineHandles[LIGHTSHADOWMAPWORLDSPOTCNT] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTSHADOWMAPWORLDSPOTCNT]);
	pipelineHandles[SHADOWMAPREDUCEANDCOMMAND] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[SHADOWMAPREDUCEANDCOMMAND]);
	pipelineHandles[LIGHTSHADOWMAPWORLDDIRECTASSIGN] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTSHADOWMAPWORLDDIRECTASSIGN]);
	pipelineHandles[LIGHTSHADOWMAPWORLDPOINTASSIGN] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTSHADOWMAPWORLDPOINTASSIGN]);
	pipelineHandles[LIGHTSHADOWMAPWORLDSPOTASSIGN] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[LIGHTSHADOWMAPWORLDSPOTASSIGN]);
	pipelineHandles[SHADOWMAPGRIDCULLING] = GlobalRenderer::gRenderInstance.CreateComputePipelineStateObject(shaderGraphHandles[SHADOWMAPGRIDCULLING]);

	for (int i = 0; i < pipelineHandles.size(); i++)
	{
		if (SHADERRESOURCECOUNT != i && GeneratedPipelineInstanceIndex() == pipelineHandles[i])
		{
			return -1;
		}
	}

	mainComputeQueueIndex = GlobalRenderer::gRenderInstance.CreateComputeQueue();

	int texPoolRet = CreateTexturePools();

	if (texPoolRet)
	{
		return -1;
	}

	mainCommandStreamIndex = GlobalRenderer::gRenderInstance.CreateGPUCommandStream(10);

	if (GPUCommandStreamIndex() == mainCommandStreamIndex)
	{
		return -1;
	}

	globalBufferLocation = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, (sizeof(Matrix4f) * 3) + sizeof(Frustum), 1, alignof(Matrix4f), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::UNIFORM_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalIndexBuffer = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, globalIndexBufferSize, 1, 16, AllocationType::STATIC, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);
	globalVertexBuffer = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, globalVertexBufferSize, 1, 16, AllocationType::STATIC, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);
	globalTextureRangeAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), globalTextureRangeMaxCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::UNIFORM_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	globalMeshRenderableTransforms = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalMeshRenderableTransformsAdjointSize, 1, alignof(Matrix4f), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalMeshRenderableAdjoints = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainDeviceBuffer, globalMeshRenderableTransformsAdjointSize, 1, alignof(Matrix4f), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainDeviceAllocator);
	globalGeometryRenderableTransforms = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalGeometryRenderableTransformsSize, 1, alignof(Matrix4f), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);


	ShaderResourceSetBuilder globalBufferDescriptorB = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[GENERIC], 0, MAX_FRAMES_IN_FLIGHT);
	ShaderResourceSetBuilder globalTexturesDescriptorB = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[GENERIC], 1, MAX_FRAMES_IN_FLIGHT);

	globalBufferDescriptor = globalBufferDescriptorB();
	globalTexturesDescriptor = globalTexturesDescriptorB();

	globalMeshLocation = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalMeshSize, 1, alignof(Matrix4f), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalMaterialsLocation = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalMaterialsSize, 1, alignof(Matrix4f), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	globalLightBuffer = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalLightBufferSize, 1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalLightTypesBuffer = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalLightTypesBufferSize, 1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	globalDebugStructAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalDebugStructAllocSize, 1, alignof(Matrix4f), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalDebugTypesAlloc = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), globalDebugStructMaxCount, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	globalMaterialIndicesLocation = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalMaterialIndicesSize, 1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalRenderableLocation = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalRenderableSize, 1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	globalBlendDetailsLocation = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalBlendDetailsSize, 1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalBlendRangesLocation = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalBlendRangesSize, 1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::NO_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	globalGeometryDescriptionsLocation = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalGeometryDescriptionsSize, 1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalGeometryRenderableLocation = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalGeometryRenderableSize, 1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	jointMeshWorldMatrix = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, jointMeshWorldMatrixMaxCount * sizeof(Matrix4f), 1, 64, AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	jointMeshParentIndices = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, jointMeshWorldMatrixMaxCount * sizeof(uint32_t), 1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	ShaderResourceSetContext globalDescriptorBuilder{ &mainAppLogger, false };

	globalBufferDescriptorB.BindBufferToShaderResource(&globalDescriptorBuilder, &globalBufferLocation, 0, 1, 0);

	globalTexturesDescriptorB.BindBufferToShaderResource(&globalDescriptorBuilder, &globalTextureRangeAlloc, 0, 1, 3);

	globalTexturesDescriptorB.SetVariableArrayCount(&globalDescriptorBuilder, 6, 512);

	if (globalDescriptorBuilder.contextFailed)
	{
		return -1;
	}

	int creationRetSB = CreateSkyBox();
	int creationRetDB = CreateDebugCommandBuffers(globalDebugStructMaxCount);
	int creationRetMW = CreateMeshWorldAssignment(mainGrid.numberOfDivision * mainGrid.numberOfDivision * mainGrid.numberOfDivision);
	int creationRetSM = CreateLightsAndShadowMapManager(4, globalMeshCountMax, mainGrid.numberOfDivision * mainGrid.numberOfDivision * mainGrid.numberOfDivision, globalLightMax, 1024, 1024, mainShadowWidth, mainShadowHeight);
	int creationRetGMB = CreateGenericMeshCommandBuffers(globalMeshCountMax);
	int creationRetUI = CreateUITools(25);

	if (
		creationRetSB < 0 ||
		creationRetDB < 0 ||
		creationRetMW < 0 ||
		creationRetGMB < 0 ||
		creationRetSM < 0 ||
		creationRetUI < 0)
	{
		return -1;
	}

	StringView fontName = STRING_VIEW_FROM_LITERAL("Font.bmp");
	StringView fontDataName = STRING_VIEW_FROM_LITERAL("FontData.dat");
	StringView font2Name = STRING_VIEW_FROM_LITERAL("Font2.bmp");
	StringView font2DataName = STRING_VIEW_FROM_LITERAL("Font2Data.dat");

	CreateFontTexture(&font2Name, &fontDataName, 20, 4, 0);
	CreateFontTexture(&fontName, &fontDataName, 20, 5, 0);

	CreateUIText(&mainCenterContainer, globalUITestText, sizeof(globalUITestText) - 1);
	CreateUIText(&mainRightContainer, globalUITestText2, sizeof(globalUITestText2) - 1);

	AddLight(mainSpotLight, LIGHT_TYPE_SPOT);
	//AddLight(mainDirectionalLight, LIGHT_TYPE_DIRECTIONAL);
	AddLight(mainPointLight, LIGHT_TYPE_POINT);
	
	c.CamLookAt(Vector3f(25.0 * -mainDirectionalLight.direction.x, 25.0 * -mainDirectionalLight.direction.y,  25.0 * -mainDirectionalLight.direction.z), Vector3f(0.0f, 0.0f, 0.0f), Vector3f(0.0f, 1.0f, 0.0f));

	c.CreateProjectionMatrix(GlobalRenderer::gRenderInstance.GetSwapChainWidth(mainPresentationSwapChain) / (float)GlobalRenderer::gRenderInstance.GetSwapChainHeight(mainPresentationSwapChain), 1.0f, 10000.0f, DegToRad(45.0f));

	UpdateCameraMatrix();

	return 0;
}

void ApplicationLoop::CleanupRuntime()
{
	stopThreadServer = true;

	GlobalRenderer::gRenderInstance.WaitOnRender(mainLogicalDevice);

	cleaned = true;
}

bool ProcessCommands()
{
	queueSema.Wait();
	if (!wordCounts.size()) {
		queueSema.Notify();
		return true;
	}
	int wordCount = wordCounts.front();

	wordCounts.pop();
	queueSema.Notify();

	StringView* commandType = (StringView*)(ThreadSharedMessageQueue.bufferLocation);

	return ExecuteCommands(*commandType, wordCount);
}

void AddCommandTS(int wordCount)
{
	SemaphoreGuard lock(queueSema);
	wordCounts.push(wordCount);
}

void LoadObject(const StringView& file)
{
	SMBFile SMB{};

	int fileSize = SMB.OpenFile(file);

	if (fileSize <= 0)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot open SMB file for viewing"));
		return;
	}

	int arenaIndex = FindSMBArenaForUse(fileSize);

	if (arenaIndex < 0)
	{
		mainAppLogger.AddLogMessage(LOGWARNING, STRING_VIEW_FROM_LITERAL("Cannot find arena for loading mesh"));
		return;
	}

	int loadSmbRet = SMB.LoadFile(&SMBThreadedFileInputAllocators[arenaIndex], &mainAppLogger);

	if (loadSmbRet)
	{	
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("SMB Load Failed"));
	}
	else 
	{
		ProcessSMBFile(&SMB, arenaIndex);
	}

	ReturnSMBArena(arenaIndex);
}

void LoadThreadedWrapper(StringView& file)
{
	ThreadManager::LaunchOSASyncThread(LoadObjectThreaded, &file);
}

int FindWords(const char* words, int charCount)
{
	int wordCount = 0;
	size_t size = charCount;
	int i = 0, j = 1;
	int wordSize = 0; 
	while (j < size) {

		if (words[j] == 0x20)
		{
			wordSize = j - i;
			if (wordSize > 1) {
				StringView* out = (StringView*)ThreadSharedMessageQueue.AcquireWrite(sizeof(StringView));
				char* stringData = (char*)ThreadSharedStringViewAllocator.Allocate(wordSize);
				out->stringData = stringData;
				out->charCount = wordSize;
				memcpy(stringData, words + i, wordSize);
				wordCount++;
			}
			j++;
			i = j;
		}
		else if (words[j] == 0x22) //capture quote
		{
			j++;
			while (j <= size - 1 && words[j++] != 0x22);

			wordSize = j - i;
			StringView* out = (StringView*)ThreadSharedMessageQueue.AcquireWrite(sizeof(StringView));
			char* stringData = (char*)ThreadSharedStringViewAllocator.Allocate(wordSize);
			out->stringData = stringData;
			out->charCount = wordSize;
			memcpy(stringData, words + i, wordSize);
			wordCount++;
			i = j;
		}
		else 
		{
			j++;
		}
	}

	wordSize = j - i;

	if (wordSize)
	{ 
		StringView* out = (StringView*)ThreadSharedMessageQueue.AcquireWrite(sizeof(StringView));
		char* stringData = (char*)ThreadSharedStringViewAllocator.Allocate(wordSize);
		out->stringData = stringData;
		out->charCount = wordSize;
		memcpy(stringData, words + i, wordSize);
	}

	return wordCount;
}

int CreateMaterialRange(int gpuMaterialRangeID, int count, int* ids)
{
	GlobalRenderer::gRenderInstance.UpdateDriverMemory(ids, globalMaterialIndicesLocation, sizeof(uint32_t) * count, sizeof(uint32_t) * gpuMaterialRangeID, TransferType::CACHED);

	return 0;
}

int CreateRenderable(int meshCPURenderableIndex, int meshGPURenderableIndex, const Matrix4f& mat, int geomIndex,  int materialStart, int materialCount, int blendStart, int meshIndex, int instanceCount)
{
	RenderableMeshCPUData* meshCpuRenderable = nullptr;

	meshCpuRenderable = renderablesMeshObjects.Get(meshCPURenderableIndex);

	if (materialStart < 0 ||
		materialCount < 0 || materialCount > MAX_GPU_MATERIALS ||
		blendStart < 0 ||
		meshIndex < 0 ||
		instanceCount < 1)
	{
		mainAppLogger.AddLogMessage(LOGWARNING, STRING_VIEW_FROM_LITERAL("Data validation for GPU Renderable incorrect"));
	}

	MeshRenderable renderable{};

	meshCpuRenderable->instanceCount = renderable.instanceCount = instanceCount;
	meshCpuRenderable->meshIndex = renderable.meshIndex = meshIndex;
	meshCpuRenderable->meshBlendRangeIndex = blendStart;
	meshCpuRenderable->meshMaterialRangeIndex = materialStart;
	meshCpuRenderable->meshBlendRangeCount = meshCpuRenderable->meshMaterialCount = materialCount;
	meshCpuRenderable->renderableIndex = meshGPURenderableIndex;

	PACK_MESH_RENDERABLE_MATERIAL_START(renderable.meshMaterialStartBlendLayerStartMaterialCount, materialStart);
	PACK_MESH_RENDERABLE_MATERIAL_COUNT(renderable.meshMaterialStartBlendLayerStartMaterialCount, materialCount);
	PACK_MESH_RENDERABLE_BLEND_LAYERS_START(renderable.meshMaterialStartBlendLayerStartMaterialCount, blendStart);

	renderable.geomInstIndex = geomIndex;

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&renderable, globalRenderableLocation, sizeof(MeshRenderable), sizeof(MeshRenderable) * meshGPURenderableIndex, TransferType::CACHED);

	GlobalRenderer::gRenderInstance.UpdateDriverMemory((void*)&mat, globalMeshRenderableTransforms, sizeof(Matrix4f), sizeof(Matrix4f) * meshGPURenderableIndex, TransferType::CACHED);

	return 0;
}

int CreateMaterial(
	int gpuMaterialID,
	int flags,
	int texturesIDs,
	int textureCount,
	const Vector4f& color
)
{	
	Material material{};

	material.albedoColor = color;

	uint32_t packedMaterialFlagsTextureCountAndStart = 0;

	PACK_MATERIAL_FLAGS(packedMaterialFlagsTextureCountAndStart, flags);
	PACK_MATERIAL_TEXTURE_COUNT(packedMaterialFlagsTextureCountAndStart, textureCount);
	PACK_MATERIAL_TEXTURE_OFFSET(packedMaterialFlagsTextureCountAndStart, texturesIDs);

	material.albedoColor.w = std::bit_cast<float, uint32_t>(packedMaterialFlagsTextureCountAndStart);

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&material, globalMaterialsLocation, sizeof(Material), sizeof(Material) * gpuMaterialID, TransferType::CACHED);

	return 0;
}

int CreateMaterial(
	int gpuMaterialID,
	int flags,
	int texturesIDs,
	int textureCount,
	const Vector4f& diffuseColor,
	const Vector4f& specularColor,
	float shininess,
	const Vector4f& emissiveColor
)
{
	Material material{};

	material.albedoColor = diffuseColor;
	material.emissive = emissiveColor;
	material.specular = specularColor;
	material.specular.w = shininess;

	uint32_t packedMaterialFlagsTextureCountAndStart = 0;

	PACK_MATERIAL_FLAGS(packedMaterialFlagsTextureCountAndStart, flags);
	PACK_MATERIAL_TEXTURE_COUNT(packedMaterialFlagsTextureCountAndStart, textureCount);
	PACK_MATERIAL_TEXTURE_OFFSET(packedMaterialFlagsTextureCountAndStart, texturesIDs);

	material.albedoColor.w = std::bit_cast<float, uint32_t>(packedMaterialFlagsTextureCountAndStart);

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&material, globalMaterialsLocation, sizeof(Material), sizeof(Material) * gpuMaterialID, TransferType::CACHED);

	return 0;
}


int CreateMeshHandle(
	int meshCPUDataIndex, int meshGPUDataIndex,
	int vertexFlags, int vertexCount, int vertexStride,
	int indexStride, int indexCount, PrimitiveType topology,
	Sphere& sphere,
	int gpuVertexAlloc, int gpuIndexAlloc,
	int cpuVertexAlloc, int cpuIndexAlloc
)
{
	MeshCPUData* mesh = nullptr;

	mesh = meshCPUData.Get(meshCPUDataIndex);

	if (indexCount <= 0 || 
		vertexCount <= 0 || 
		vertexStride <= 0 || 
		vertexFlags == 0 || 
		indexStride <= 0 || 
		gpuIndexAlloc < 0 || 
		gpuVertexAlloc < 0
		)
	{
		mainAppLogger.AddLogMessage(LOGWARNING, STRING_VIEW_FROM_LITERAL("Data validation is incorrect for GPU Mesh Handle"));
	}

	mesh->indicesCount = indexCount;

	mesh->verticesCount = vertexCount;

	mesh->vertexSize = vertexStride;

	mesh->indexSize = indexStride;

	mesh->meshDeviceIndex = meshGPUDataIndex;

	mesh->vertexFlags = vertexFlags;

	mesh->deviceIndices = gpuIndexAlloc;

	mesh->deviceVertices = gpuVertexAlloc;

	mesh->cpuVertices = cpuVertexAlloc;

	mesh->cpuIndices = cpuIndexAlloc;

	MeshDetails handles{};

	PACK_MESH_DETAILS_VERTEX_COMPONENTS(handles.vertexComponentsVertexStrideMeshTopologyType, vertexFlags);
	PACK_MESH_DETAILS_VERTEX_STRIDE(handles.vertexComponentsVertexStrideMeshTopologyType, vertexStride);

	handles.indexCount = mesh->indicesCount;
	handles.firstIndex = gpuIndexAlloc / mesh->indexSize;
	handles.vertexByteOffset = gpuVertexAlloc;

	switch (topology)
	{
	case TRIANGLES:
		PACK_MESH_DETAILS_MESH_TOPOLOGY(handles.vertexComponentsVertexStrideMeshTopologyType, TriLists);
		break;
	case TRISTRIPS:
		PACK_MESH_DETAILS_MESH_TOPOLOGY(handles.vertexComponentsVertexStrideMeshTopologyType, TriStrips);
		break;
	default:
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Invalid topology submitted for binning"));
		break;
	}

	memcpy(&handles.sphere, &sphere, sizeof(Vector4f));

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&handles, globalMeshLocation, sizeof(MeshDetails), meshGPUDataIndex * sizeof(MeshDetails), TransferType::CACHED);

	return 0;
}

void SetPositionOfGeometry(int geomIndex, const Vector3f& pos)
{
	auto& rendInst = GlobalRenderer::gRenderInstance;
	
	RenderableGeomCPUData* geom = nullptr;

	if (geomIndex >= renderablesGeomObjects.count)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Incorrect Geometry Location"));
		return;
	}

	geom = renderablesGeomObjects.Get(geomIndex);

	int geomRenderable = geom->geomIndex;

	Matrix4f transform = Identity4f();

	transform.axes.translate = Vector4f(pos.x, pos.y, pos.z, 1.0f);

	rendInst.UpdateDriverMemory(&transform, globalGeometryRenderableTransforms, sizeof(Matrix4f), sizeof(Matrix4f) * geomRenderable, TransferType::CACHED);
}

bool ExecuteCommands(const StringView& command, int wordCount)
{
	bool stillRunning = true;

	StringView* args = (StringView*)(ThreadSharedMessageQueue.bufferLocation);
	if (strncmp(command.stringData, "load", 4) == 0)
	{
		for (int i = 1; i<wordCount; i++)
			LoadThreadedWrapper(args[i]);
	}
	else if (strncmp(command.stringData, "end", 4) == 0)
	{
		stillRunning = false;
	}
	else if (strncmp(command.stringData, "positiong", 9) == 0)
	{
		if (wordCount != 5)
			return stillRunning;

		int geomIndex = std::stoi(std::string(args[1].stringData, args[1].charCount));
		float x1 = std::stof(std::string(args[2].stringData, args[2].charCount));
		float y1 = std::stof(std::string(args[3].stringData, args[3].charCount));
		float z1 = std::stof(std::string(args[4].stringData, args[4].charCount));
		SetPositionOfGeometry(geomIndex, Vector3f(x1, y1, z1));
	}
	else if (strncmp(command.stringData, "debugscreen", 12) == 0)
	{
		PrintDebugMemoryAllocation();
	}
	else {
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Unprocessed command entered"));
	}

	ThreadSharedMessageQueue.Read();

	return stillRunning;
}

int CreateGPUGeometryDetails(int geometryDetailsIndex, const AxisBox& minMaxBox)
{
	auto& rendInst = GlobalRenderer::gRenderInstance;

	GeometryDetails details{};

	details.minMaxBox = minMaxBox;

	rendInst.UpdateDriverMemory(&details, globalGeometryDescriptionsLocation, sizeof(GeometryDetails), sizeof(GeometryDetails) * geometryDetailsIndex, TransferType::CACHED);

	return 0;
}

int CreateGPUGeometryRenderable(int geomGPURenderableIndex, const Matrix4f& matrix, int geomDesc, int renderableStart, int renderableCount)
{
	auto& rendInst = GlobalRenderer::gRenderInstance;

	GeometryRenderable renderable{};

	renderable.geomDescIndex = geomDesc;
	renderable.renderableStart = renderableStart;
	renderable.renderableCount = renderableCount;

	rendInst.UpdateDriverMemory(&renderable, globalGeometryRenderableLocation, sizeof(GeometryRenderable), sizeof(GeometryRenderable) * geomGPURenderableIndex, TransferType::CACHED);

	rendInst.UpdateDriverMemory((void*)&matrix, globalGeometryRenderableTransforms, sizeof(Matrix4f), sizeof(Matrix4f) * geomGPURenderableIndex, TransferType::CACHED);

	return 0;
}

void ScanSTDIN(void* data)
{
	OSFileHandle stdIn;

	OSGetSTDInput(&stdIn);
	int64_t readReturn = 0;

	char inputBuffer[1024];

	mainAppLogger.AddLogMessage(LOGINFO, STRING_VIEW_FROM_LITERAL("Ready for commands... \nHit enter and then write command > "));

	volatile bool* stopToken = (volatile bool*)data;

	while (!*stopToken)
	{
		int ret = OSPollFile(&stdIn, 500);

		if (ret < 0) continue;

		int inputCharMakeUp = 1;

#ifdef WIN32
		int success = OSPollWindowsCommandLine();

		if (success < 0)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot get read console input"));
			return;
		}

		if (!success) continue;

		inputCharMakeUp = 2;
#endif
		readReturn = OSReadFile(&stdIn, 1024, inputBuffer);

		if (readReturn < 0)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot get ReadFile from stdinput\n"));
			break;
		}

		if (readReturn <= inputCharMakeUp)
			continue;

		int wordCount = FindWords(inputBuffer, readReturn - inputCharMakeUp);

		AddCommandTS(wordCount);

		mainAppLogger.AddLogMessage(LOGINFO, STRING_VIEW_FROM_LITERAL("Hit enter and then write command > "));
	}

	return;
}

int CreateBlendRange(int gpuBlendRangeID, int* blendIDs, int blendCount)
{
	GlobalRenderer::gRenderInstance.UpdateDriverMemory(blendIDs, globalBlendRangesLocation, sizeof(int) * blendCount, sizeof(int) * gpuBlendRangeID, TransferType::CACHED);

	return 0;
}

int CreateBlendDetails(int gpuBlendDescID, int type, float constantAlpha)
{
	BlendDetails details{};

	PACK_BLEND_DETAILS_TYPE(details.typeAlphaMapHandleBlendFactor, type);
	PACK_BLEND_DETAILS_HANDLE_OR_FACTOR(details.typeAlphaMapHandleBlendFactor, (uint32_t)(BLEND_DETAILS_HANDLE_OR_FACTOR_MAX * constantAlpha));

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&details, globalBlendDetailsLocation, sizeof(BlendDetails),  sizeof(BlendDetails) * gpuBlendDescID, TransferType::CACHED);

	return 0;
}

int CreateBlendDetails(int gpuBlendDescID, int type, int mapID, int texCoordsIndex)
{
	BlendDetails details{};

	PACK_BLEND_DETAILS_TYPE(details.typeAlphaMapHandleBlendFactor, type);
	PACK_BLEND_DETAILS_HANDLE_OR_FACTOR(details.typeAlphaMapHandleBlendFactor, mapID);
	PACK_BLEND_DETAILS_HANDLE_TEX_COORDS(details.typeAlphaMapHandleBlendFactor, texCoordsIndex);

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&details, globalBlendDetailsLocation, sizeof(BlendDetails), sizeof(BlendDetails) * gpuBlendDescID, TransferType::CACHED);

	return 0;
}

void CreateUniformGrid()
{
	float div = (float)(mainGrid.numberOfDivision);

	int count = mainGrid.numberOfDivision;

	Vector4f extent = (mainGrid.max - mainGrid.min) / div;

	float xMove = extent.x;
	float yMove = extent.y;
	float zMove = extent.z;

	Vector4f maxHalf = mainGrid.max - (extent * 0.5);

	Vector4f half = extent / 2.0;

	for (int i = 0; i < count; i++)
	{
		for (int j = 0; j < count; j++)
		{
			for (int g = 0; g < count; g++)
			{
				Vector3f center = Vector3f(maxHalf.x - (i * xMove), maxHalf.y - (j * yMove), maxHalf.z - (g * zMove));

				CreateAABBDebugStruct(center, half, Vector4f(1.0, 1.0, 1.0, 1.0), Vector4f(1.0, 0.0, 0.0, 0.0));
			}
		}
	}
}

SMBImageFormat ConvertAppImageFormatToSMBFormat(ImageFormat format)
{
	switch (format)
	{
	case X8L8U8V8:         return SMB_X8L8U8V8;
	case DXT1:             return SMB_DXT1;
	case DXT3:             return SMB_DXT3;
	case R8G8B8A8_UNORM:        return SMB_R8G8B8A8_UNORM;
	case B8G8R8A8_UNORM:        return SMB_B8G8R8A8_UNORM;

		// Formats that have no SMB equivalent:
	case B8G8R8A8:
	case D24UNORMS8STENCIL:
	case D32FLOATS8STENCIL:
	case D32FLOAT:
	case R8G8B8A8:
	case R8G8B8:
	case IMAGE_UNKNOWN:
	default:
		return SMB_IMAGEUNKNOWN;
	}
}

ImageFormat ConvertSMBImageToAppImage(SMBImageFormat fmt)
{
	switch (fmt)
	{
	case SMB_X8L8U8V8:     return X8L8U8V8;
	case SMB_DXT1:         return DXT1;
	case SMB_DXT3:         return DXT3;
	case SMB_R8G8B8A8_UNORM:    return R8G8B8A8_UNORM;
	case SMB_B8G8R8A8_UNORM:    return B8G8R8A8_UNORM;

	case SMB_IMAGEUNKNOWN:
	default:
		return IMAGE_UNKNOWN;
	}
}

void LoadObjectThreaded(void* data)
{
	StringView* file = (StringView*)data;

	int charCount = file->charCount;
	int offset = 0;

	if (file->stringData[0] == 0x22)
	{
		offset++;
		charCount--;
	}
	
	if (file->stringData[file->charCount - 1] == 0x22)
	{
		charCount--;
	}

	char fileName[125];

	memcpy(fileName, file->stringData + offset, charCount);

	StringView truncatedView{ fileName, charCount };

	LoadObject(truncatedView);
}

void ProcessKeys(GenericKeyAction keyActions[KC_COUNT])
{
	camMovements[RIGHT] = (keyActions[KC_D].GetCurrentState() == HELD || keyActions[KC_D].GetCurrentState() == PRESSED);

	camMovements[LEFT] = (keyActions[KC_A].GetCurrentState() == HELD || keyActions[KC_A].GetCurrentState() == PRESSED);

	camMovements[FORWARD] = (keyActions[KC_W].GetCurrentState() == HELD || keyActions[KC_W].GetCurrentState() == PRESSED);

	camMovements[BACK] = (keyActions[KC_S].GetCurrentState() == HELD || keyActions[KC_S].GetCurrentState() == PRESSED);

	camMovements[PITCHUP] = (keyActions[KC_UP].GetCurrentState() == HELD || keyActions[KC_UP].GetCurrentState() == PRESSED);

	camMovements[PITCHDOWN] = (keyActions[KC_DOWN].GetCurrentState() == HELD || keyActions[KC_DOWN].GetCurrentState() == PRESSED);

	camMovements[ROTATEYRIGHT] = (keyActions[KC_RIGHT].GetCurrentState() == HELD || keyActions[KC_RIGHT].GetCurrentState() == PRESSED);

	camMovements[ROTATEYLEFT] = (keyActions[KC_LEFT].GetCurrentState() == HELD || keyActions[KC_LEFT].GetCurrentState() == PRESSED);

	static bool jointClamped = false;

	if (keyActions[KC_J].GetCurrentState() == PRESSED && !jointClamped)
	{
		showJoints ^= true;
		jointClamped = true;
	}
	else if (keyActions[KC_J].GetCurrentState() == RELEASED && jointClamped)
	{
		jointClamped = false;
	}

	static int dir = -1;

	static bool clamped = false;

	if (keyActions[KC_Q].GetCurrentState() == PRESSED && !clamped)
	{
		int next = currentFrameGraphIndex.index + dir;

		if (next < 0)
		{
			dir = 1;
			next = currentFrameGraphIndex.index + 1;
		}
		
		if (next >= frameGraphsCount)
		{
			dir = -1;
			next = (currentFrameGraphIndex.index - 1 < 0 ? 0 : currentFrameGraphIndex.index -1);
		}

		currentFrameGraphIndex = next;

		GlobalRenderer::gRenderInstance.ResetCommandList(mainCommandStreamIndex);
		GlobalRenderer::gRenderInstance.AddComputeCommandQueue(mainCommandStreamIndex, mainComputeQueueIndex);
		GlobalRenderer::gRenderInstance.AddAttachmentCommandQueue(mainCommandStreamIndex, currentFrameGraphIndex);

		clamped = true;
	}
	else if (keyActions[KC_Q].GetCurrentState() == RELEASED && clamped)
	{
		clamped = false;
	}
}

void UpdateLight(LightSource& lightDesc, int lightIndex)
{
	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&lightDesc, globalLightBuffer, sizeof(LightSource), sizeof(LightSource) * lightIndex, TransferType::CACHED);
}

TextureIndex ReadCubeImage(StringView* name, int textureCount, TextureIOType ioType)
{
	TextureDetails details{};

	OSFileHandle outHandle{};

	int nRet = OSOpenFile(name->stringData, name->charCount, READ, &outHandle);

	if (nRet)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot open cube image file"));
		return -1;
	}

	int size = outHandle.fileLength;

	void* fileData = GlobaScratchAllocator.Allocate(size);

	int64_t nRead = OSReadFile(&outHandle, size, (char*)fileData);

	OSCloseFile(&outHandle);

	if (nRead < 0)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot read cube image file"));
		return -1;
	}

	if (ioType == TextureIOType::BMP)
	{
		int filePointer = ReadBMPDetails((char*)fileData, &details);

		details.data = (char*)mainDictionary.AllocateImageCache(details.dataSize);

		details.currPointer = details.data;

		for (int i = 1; i < textureCount; i++)
		{
			ReadBMPData((char*)fileData, filePointer, &details);

			nRet = OSOpenFile(name[i].stringData, name[i].charCount, READ, &outHandle);

			if (nRet)
			{
				mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot open cube image file"));
				return -1;
			}

			size = outHandle.fileLength;

			fileData = GlobaScratchAllocator.Allocate(size);

			nRead = OSReadFile(&outHandle, size, (char*)fileData);

			OSCloseFile(&outHandle);

			if (nRead < 0)
			{
				mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot read cube image file"));
				return -1;
			}

			TextureDetails stubDetails{};

			filePointer = ReadBMPDetails((char*)fileData, &stubDetails);

			if (stubDetails.width != details.width || stubDetails.height != details.height) {
				mainAppLogger.AddLogMessage(LOGWARNING, STRING_VIEW_FROM_LITERAL("Cube Image Dimension mismatch"));
			}

			details.currPointer = (char*)mainDictionary.AllocateImageCache(details.dataSize);
		}

		ReadBMPData((char*)fileData, filePointer, &details);
	}
	else if (ioType == TextureIOType::DDS)
	{
		int filePointer = ReadDDSDetails((char*)fileData, &details);

		details.data = (char*)mainDictionary.AllocateImageCache(details.dataSize);

		details.currPointer = details.data;

		ReadDDSData((char*)fileData, filePointer, &details);
	}

	details.arrayLayers = (details.arrayLayers == 0 ? textureCount : details.arrayLayers);

	DeviceSlabAllocator* perFormatAllocator = nullptr;

	ImageMemoryIndex poolIndex = GetPoolIndexByFormat(details.type, &perFormatAllocator);

	size_t actualMemorySize = 0, actualMemoryAlignment = 0, actualMemoryAddress = 0;

	GlobalRenderer::gRenderInstance.GetGPURequestedImageSizeAndAlignment(mainLogicalDevice,
		details.width, details.height, details.miplevels, details.arrayLayers, details.type, ImageUsageFlagBits::SAMPLED | ImageUsageFlagBits::TRANSFER_DEST, &actualMemorySize, &actualMemoryAlignment
	);

	actualMemoryAddress = perFormatAllocator->Allocate(actualMemorySize, actualMemoryAlignment);

	TextureIndex cubeImageIndex = 
		GlobalRenderer::gRenderInstance.CreateImageHandle(
			mainLogicalDevice,
			actualMemoryAddress,
			details.width,
			details.height,
			details.miplevels,
			6,
			details.type,
			ImageType::IMAGE_CUBE,
			ImageUsageFlagBits::SAMPLED | ImageUsageFlagBits::TRANSFER_DEST,
			poolIndex
		);


	if (TextureIndex() != cubeImageIndex)
	{
		int viewIndex = GlobalRenderer::gRenderInstance.CreateImageView(cubeImageIndex, 0, IMAGE_VIEW_ALL_MIPS, 0, IMAGE_VIEW_ALL_LAYERS, COLOR_IMAGE_ASPECT, ImageLayout::SHADERREADABLE);

		GlobalRenderer::gRenderInstance.UpdateImageMemory(
			details.data,
			cubeImageIndex,
			textureCount * details.dataSize,
			details.width,
			details.height,
			details.miplevels,
			0,
			details.arrayLayers,
			0,
			COLOR_IMAGE_ASPECT
		);
	}
	else
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Failed to register image to renderer"));
	}

	return cubeImageIndex;
}

TextureIndex ReadCubeImageUploadByFile(StringView* name, int textureCount, TextureIOType ioType)
{
	TextureDetails details{};

	OSFileHandle outHandle{};

	int nRet = OSOpenFile(name->stringData, name->charCount, READ, &outHandle);

	if (nRet)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot open cube image file"));
		return -1;
	}

	if (ioType == TextureIOType::BMP)
	{
		return -1;
	}
	else if (ioType == TextureIOType::DDS)
	{
		int filePointer = ReadDDSDetailsFromFile(&outHandle, &details);
	}

	details.arrayLayers = (details.arrayLayers == 0 ? textureCount : details.arrayLayers);

	DeviceSlabAllocator* perFormatAllocator = nullptr;

	ImageMemoryIndex poolIndex = GetPoolIndexByFormat(details.type, &perFormatAllocator);

	size_t actualMemorySize = 0, actualMemoryAlignment = 0, actualMemoryAddress = 0;

	GlobalRenderer::gRenderInstance.GetGPURequestedImageSizeAndAlignment(mainLogicalDevice,
		details.width, details.height, details.miplevels, details.arrayLayers, details.type, ImageUsageFlagBits::SAMPLED | ImageUsageFlagBits::TRANSFER_DEST, &actualMemorySize, &actualMemoryAlignment
	);

	actualMemoryAddress = perFormatAllocator->Allocate(actualMemorySize, actualMemoryAlignment);

	TextureIndex cubeImageIndex =
		GlobalRenderer::gRenderInstance.CreateImageHandle(
			mainLogicalDevice,
			actualMemoryAddress,
			details.width,
			details.height,
			details.miplevels,
			details.arrayLayers,
			details.type,
			ImageType::IMAGE_CUBE,
			ImageUsageFlagBits::SAMPLED | ImageUsageFlagBits::TRANSFER_DEST,
			poolIndex
		);


	if (TextureIndex() != cubeImageIndex)
	{
		int viewIndex = GlobalRenderer::gRenderInstance.CreateImageView(cubeImageIndex, 0, IMAGE_VIEW_ALL_MIPS, 0, IMAGE_VIEW_ALL_LAYERS, COLOR_IMAGE_ASPECT, ImageLayout::SHADERREADABLE);

		GlobalRenderer::gRenderInstance.UpdateImageMemory(
			cubeImageIndex,
			outHandle,
			details.width,
			details.height,
			details.miplevels,
			0,
			details.arrayLayers,
			0,
			COLOR_IMAGE_ASPECT
		);
	}
	else
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Failed to register image to renderer"));
	}

	return cubeImageIndex;
}

int Read2DImage(StringView* name, int mipCounts, TextureIOType ioType)
{
	TextureDetails* details;

	int textureStart = mainDictionary.AllocateNTextureHandles(1, &details);

	int totalBlobSize = 0;

	TextureIndex twoDimageIndex{};

	for (int i = 0; i < mipCounts; i++)
	{
		TextureDetails stubDetails{};

		OSFileHandle outHandle{};

		int nRet = OSOpenFile(name[i].stringData, name[i].charCount, READ, &outHandle);

		if (nRet)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot open 2d image file"));
			return -1;
		}

		int size = outHandle.fileLength;

		void* fileData = GlobaScratchAllocator.Allocate(size);
		
		int64_t nRead = OSReadFile(&outHandle, size, (char*)fileData);

		OSCloseFile(&outHandle);

		if (nRead < 0)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot read 2d image file"));
			return -1;
		}

		TextureDetails* currDetailPtr = (!i) ? details : &stubDetails;

		if (ioType == TextureIOType::BMP)
		{
			int filePointer = ReadBMPDetails((char*)fileData, currDetailPtr);

			currDetailPtr->data = (char*)mainDictionary.AllocateImageCache(currDetailPtr->dataSize);

			currDetailPtr->currPointer = currDetailPtr->data;

			totalBlobSize += currDetailPtr->dataSize;

			ReadBMPData((char*)fileData, filePointer, currDetailPtr);
		}
		else if (ioType == TextureIOType::DDS)
		{
			int filePointer = ReadDDSDetails((char*)fileData, currDetailPtr);

			currDetailPtr->data = (char*)mainDictionary.AllocateImageCache(currDetailPtr->dataSize);

			currDetailPtr->currPointer = currDetailPtr->data;

			totalBlobSize += currDetailPtr->dataSize;

			ReadDDSData((char*)fileData, filePointer, currDetailPtr);
		}
	}

	details->miplevels = (details->miplevels == 0 ? mipCounts : details->miplevels);
	details->arrayLayers = 1;

	DeviceSlabAllocator* perFormatAllocator = nullptr;

	ImageMemoryIndex poolIndex = GetPoolIndexByFormat(details->type, &perFormatAllocator);

	size_t actualMemorySize = 0, actualMemoryAlignment = 0, actualMemoryAddress = 0;

	GlobalRenderer::gRenderInstance.GetGPURequestedImageSizeAndAlignment(mainLogicalDevice,
		details->width, details->height, details->miplevels, details->arrayLayers, details->type, ImageUsageFlagBits::SAMPLED | ImageUsageFlagBits::TRANSFER_DEST, &actualMemorySize, &actualMemoryAlignment
	);

	actualMemoryAddress = perFormatAllocator->Allocate(actualMemorySize, actualMemoryAlignment);

	twoDimageIndex = GlobalRenderer::gRenderInstance.CreateImageHandle(mainLogicalDevice,
			actualMemoryAddress,
			details->width,
			details->height,
			details->miplevels,
			details->arrayLayers,
			details->type,
			ImageType::IMAGE_2D,
			ImageUsageFlagBits::SAMPLED | ImageUsageFlagBits::TRANSFER_DEST,
			poolIndex
		);

	if (TextureIndex() != twoDimageIndex)
	{
		int viewIndex = GlobalRenderer::gRenderInstance.CreateImageView(twoDimageIndex, 0, IMAGE_VIEW_ALL_MIPS, 0, IMAGE_VIEW_ALL_LAYERS, COLOR_IMAGE_ASPECT, ImageLayout::SHADERREADABLE);

		GlobalRenderer::gRenderInstance.UpdateImageMemory(
			details->data,
			twoDimageIndex,
			totalBlobSize,
			details->width,
			details->height,
			details->miplevels,
			0,
			details->arrayLayers,
			0,
			COLOR_IMAGE_ASPECT
		);

		DeviceHandleArrayUpdateTextureView arrayUpdateStruct{};

		arrayUpdateStruct.imageHandle = twoDimageIndex;
		arrayUpdateStruct.viewIndex = viewIndex;

		mainDictionary.textureHandles[textureStart] = twoDimageIndex;

		DeviceHandleArrayUpdate update;

		update.updateType = DeviceHandleArrayUpdateType::TEXTURE_VIEW_UPDATE;
		update.resourceCount = 1;
		update.resourceDstBegin = textureStart;
		update.resourceHandles = &arrayUpdateStruct;

		GlobalRenderer::gRenderInstance.UpdateShaderResourceArray(globalTexturesDescriptor, 6, ShaderResourceType::IMAGE2D, &update);
	}
	else
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Failed to register 2d image to renderer"));

		return -1;
	}

	return textureStart;
}

int Read2DImageFromFile(StringView name, TextureIOType ioType)
{
	TextureDetails* details;

	int textureStart = mainDictionary.AllocateNTextureHandles(1, &details);

	int totalBlobSize = 0;

	TextureIndex twoDimageIndex{};

	OSFileHandle outHandle{};

	int nRet = OSOpenFile(name.stringData, name.charCount, READ, &outHandle);

	if (nRet)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot open 2d image file"));
		return -1;
	}

	if (ioType == TextureIOType::BMP)
	{
		return -1;
	}
	else if (ioType == TextureIOType::DDS)
	{
		int filePointer = ReadDDSDetailsFromFile(&outHandle, details);
	}
	
	details->miplevels = (details->miplevels == 0 ? 1 : details->miplevels);
	details->arrayLayers = 1;

	DeviceSlabAllocator* perFormatAllocator = nullptr;

	ImageMemoryIndex poolIndex = GetPoolIndexByFormat(details->type, &perFormatAllocator);

	size_t actualMemorySize = 0, actualMemoryAlignment = 0, actualMemoryAddress = 0;

	GlobalRenderer::gRenderInstance.GetGPURequestedImageSizeAndAlignment(mainLogicalDevice,
		details->width, details->height, details->miplevels, details->arrayLayers, details->type, ImageUsageFlagBits::SAMPLED | ImageUsageFlagBits::TRANSFER_DEST, &actualMemorySize, &actualMemoryAlignment
	);

	actualMemoryAddress = perFormatAllocator->Allocate(actualMemorySize, actualMemoryAlignment);

	twoDimageIndex = GlobalRenderer::gRenderInstance.CreateImageHandle(mainLogicalDevice,
		actualMemoryAddress,
		details->width,
		details->height,
		details->miplevels,
		details->arrayLayers,
		details->type,
		ImageType::IMAGE_2D,
		ImageUsageFlagBits::SAMPLED | ImageUsageFlagBits::TRANSFER_DEST,
		poolIndex
	);

	if (TextureIndex() != twoDimageIndex)
	{
		int viewIndex = GlobalRenderer::gRenderInstance.CreateImageView(twoDimageIndex, 0, IMAGE_VIEW_ALL_MIPS, 0, IMAGE_VIEW_ALL_LAYERS, COLOR_IMAGE_ASPECT, ImageLayout::SHADERREADABLE);

		GlobalRenderer::gRenderInstance.UpdateImageMemory(
			twoDimageIndex,
			outHandle,
			details->width,
			details->height,
			details->miplevels,
			0,
			details->arrayLayers,
			0,
			COLOR_IMAGE_ASPECT
		);

		DeviceHandleArrayUpdateTextureView arrayUpdateStruct{};

		arrayUpdateStruct.imageHandle = twoDimageIndex;
		arrayUpdateStruct.viewIndex = viewIndex;

		mainDictionary.textureHandles[textureStart] = twoDimageIndex;

		DeviceHandleArrayUpdate update;

		update.updateType = DeviceHandleArrayUpdateType::TEXTURE_VIEW_UPDATE;
		update.resourceCount = 1;
		update.resourceDstBegin = textureStart;
		update.resourceHandles = &arrayUpdateStruct;

		GlobalRenderer::gRenderInstance.UpdateShaderResourceArray(globalTexturesDescriptor, 6, ShaderResourceType::IMAGE2D, &update);
	}
	else
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Failed to register 2d image to renderer"));

		return -1;
	}

	return textureStart;
}

int AddLight(LightSource lightDesc, int type)
{
	if (globalLightCount == globalLightMax)
	{
		return -1;
	}

	int lightLocation = globalLightCount++;

	uint32_t lightZone = ~0;

	int shadowXScale = mainShadowMapManager.atlasWidth / mainShadowMapManager.avgShadowWidth;
	int shadowYScale = mainShadowMapManager.atlasHeight / mainShadowMapManager.avgShadowHeight;

	if (type == LIGHT_TYPE_DIRECTIONAL)
	{
		Vector3f pos;

		const float distance = 25.0f;

		pos = Vector3f(-lightDesc.direction.x, -lightDesc.direction.y, -lightDesc.direction.z);

		pos = pos * distance;

		LTM ltm{};

		LookAt(&ltm, pos, Vector3f(0.0, 0.0, 0.0), Vector3f(0.0, 1.0, 0.0));

		Matrix4f viewM = CreateViewMatrix(&ltm);
		Matrix4f projM = CreateOrthographicMatrix(-10.0, 10.0f, -10.0f, 10.0f, 1.0f, distance*4.0f);
	
		Matrix4f viewProj = projM * viewM;

		ShadowMapView view{};

		lightZone = mainShadowMapManager.zoneAlloc;

		mainShadowMapManager.zoneAlloc++;

		view.xOff = (float)(mainShadowMapManager.avgShadowWidth) * (lightZone % shadowXScale);
		view.xOff /= (float)mainShadowMapManager.atlasWidth;

		view.yOff = (float)(mainShadowMapManager.avgShadowHeight) * (lightZone / shadowXScale);
		view.yOff /= (float)mainShadowMapManager.atlasHeight;

		view.xScale = 1.0f / (float)shadowXScale;
		view.yScale = 1.0f / (float)shadowYScale;

		GlobalRenderer::gRenderInstance.UpdateDriverMemory(&view, mainShadowMapManager.shadowMapAtlasViewsAlloc, sizeof(view), sizeof(view) * lightZone, TransferType::CACHED);

		GlobalRenderer::gRenderInstance.UpdateDriverMemory(&viewProj, mainShadowMapManager.shadowMapViewProjAlloc, sizeof(viewProj), sizeof(viewProj) * lightZone, TransferType::CACHED);
	}

	else if (type == LIGHT_TYPE_SPOT)
	{
		lightDesc.ancillary.z = cosf(lightDesc.ancillary.x);
		lightDesc.ancillary.w = cosf(lightDesc.ancillary.y);

		Vector3f pos, dir;

		float distance = lightDesc.pos.w;

		pos = Vector3f(lightDesc.pos.x, lightDesc.pos.y, lightDesc.pos.z);

		dir = Vector3f(lightDesc.direction.x, lightDesc.direction.y, lightDesc.direction.z);

		LTM ltm{};

		float outer = lightDesc.ancillary.y;           
		outer = MIN(outer, DegToRad(80.0f));     
		float fov = 2.0f * outer;

		Vector3f up = fabsf(dir.y) > 0.99f ? Vector3f(1, 0, 0) : Vector3f(0, 1, 0);

		LookAt(&ltm, pos, pos + dir, up);

		Matrix4f viewM = CreateViewMatrix(&ltm);
		Matrix4f projM = CreateProjectionMatrix(1.0f, 1.0, distance, fov);

		Matrix4f viewProj = projM * viewM;

		ShadowMapView view{};

		lightZone = mainShadowMapManager.zoneAlloc;

		mainShadowMapManager.zoneAlloc++;

		view.xOff = (float)(mainShadowMapManager.avgShadowWidth) * (lightZone % shadowXScale);
		view.xOff /= (float)mainShadowMapManager.atlasWidth;

		view.yOff = (float)(mainShadowMapManager.avgShadowHeight) * (lightZone / shadowXScale);
		view.yOff /= (float)mainShadowMapManager.atlasHeight;

		view.xScale = 1.0f / (float)shadowXScale;
		view.yScale = 1.0f / (float)shadowYScale;

		GlobalRenderer::gRenderInstance.UpdateDriverMemory(&view, mainShadowMapManager.shadowMapAtlasViewsAlloc, sizeof(view), sizeof(view) * lightZone, TransferType::CACHED);

		GlobalRenderer::gRenderInstance.UpdateDriverMemory(&viewProj, mainShadowMapManager.shadowMapViewProjAlloc, sizeof(viewProj), sizeof(viewProj) * lightZone, TransferType::CACHED);
	}
	else if (type == LIGHT_TYPE_POINT)
	{
		Vector3f pos;

		float distance = lightDesc.pos.w;

		pos = Vector3f(lightDesc.pos.x, lightDesc.pos.y, lightDesc.pos.z);

		float fov = MAX(lightDesc.ancillary.w, 2.0f * atanf((float)(mainShadowMapManager.avgShadowWidth) / (float)(mainShadowMapManager.avgShadowWidth - 8)));

		Matrix4f projM = CreateProjectionMatrix(1.0f, 1.0, distance, fov);

		ShadowMapView view{};

		view.xScale = 1.0f / (float)shadowXScale;
		view.yScale = 1.0f / (float)shadowYScale;

		lightZone = mainShadowMapManager.zoneAlloc;

		mainShadowMapManager.zoneAlloc += 6;

		Vector3f dirs[6] =
		{
			Vector3f(1.0, 0.0, 0.0),
			Vector3f(-1.0, 0.0, 0.0),
			Vector3f(0.0, 1.0, 0.0),
			Vector3f(0.0, -1.0, 0.0),
			Vector3f(0.0, 0.0, 1.0),
			Vector3f(0.0, 0.0, -1.0),
		};

		Vector3f ups[6] =
		{
			Vector3f(0.0, 1.0, 0.0),
			Vector3f(0.0, 1.0, 0.0),
			Vector3f(1.0, 0.0, 0.0),
			Vector3f(1.0, 0.0, 0.0),
			Vector3f(0.0, 1.0, 0.0),
			Vector3f(0.0, 1.0, 0.0),
		};

		for (int i = 0; i < 6; i++)
		{
			view.xOff = (float)(mainShadowMapManager.avgShadowWidth) * ((lightZone+i) % shadowXScale);
			view.xOff /= (float)mainShadowMapManager.atlasWidth;

			view.yOff = (float)(mainShadowMapManager.avgShadowHeight) * ((lightZone + i) / shadowXScale);
			view.yOff /= (float)mainShadowMapManager.atlasHeight;

			LTM ltm{};

			LookAt(&ltm, pos, pos + dirs[i], ups[i]);

			Matrix4f viewM = CreateViewMatrix(&ltm);

			Matrix4f viewProj = projM * viewM;

			GlobalRenderer::gRenderInstance.UpdateDriverMemory(&view, mainShadowMapManager.shadowMapAtlasViewsAlloc, sizeof(view), sizeof(view) * (lightZone + i), TransferType::CACHED);

			GlobalRenderer::gRenderInstance.UpdateDriverMemory(&viewProj, mainShadowMapManager.shadowMapViewProjAlloc, sizeof(viewProj), sizeof(viewProj) * (lightZone + i), TransferType::CACHED);
		}
	}

	lightDesc.direction.w = std::bit_cast<float, uint32_t>(lightZone);

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&lightDesc, globalLightBuffer, sizeof(LightSource), sizeof(LightSource) * lightLocation, TransferType::CACHED);

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&type, globalLightTypesBuffer, sizeof(uint32_t), sizeof(uint32_t) * lightLocation, TransferType::CACHED);

	return lightLocation;
}

void PrintDebugMemoryAllocation()
{
	char StringBuffer[512];

	std::pair<int, int> allocDetails{};

	int actualSize = 0;

	//allocDetails = RenderInstanceMemoryAllocator.GetUsageAndCapacity();

	actualSize = snprintf(StringBuffer, 512, "Render Instance memory allocation %d/%d", allocDetails.first, allocDetails.second);

	mainAppLogger.AddLogMessage(LOGINFO, StringBuffer, actualSize);

	allocDetails = GlobaScratchAllocator.GetUsageAndCapacity();

	actualSize = snprintf(StringBuffer, 512, "Global Input memory allocation %d/%d", allocDetails.first, allocDetails.second);

	mainAppLogger.AddLogMessage(LOGINFO, StringBuffer, actualSize);

	allocDetails = osAllocator.GetUsageAndCapacity();

	actualSize = snprintf(StringBuffer, 512, "OS Memory allocation %d/%d", allocDetails.first, allocDetails.second);

	mainAppLogger.AddLogMessage(LOGINFO, StringBuffer, actualSize);

	allocDetails = vertexAndIndicesAlloc.GetUsageAndCapacity();

	actualSize = snprintf(StringBuffer, 512, "Main Memory vertex and indices memory allocation %d/%d", allocDetails.first, allocDetails.second);

	mainAppLogger.AddLogMessage(LOGINFO, StringBuffer, actualSize);

	allocDetails = geometryObjectSpecificAlloc.GetUsageAndCapacity();

	actualSize = snprintf(StringBuffer, 512, "Geometry memory allocation %d/%d", allocDetails.first, allocDetails.second);

	mainAppLogger.AddLogMessage(LOGINFO, StringBuffer, actualSize);

	allocDetails = indexBufferAlloc.GetUsageAndCapacity();

	actualSize = snprintf(StringBuffer, 512, "Main Index memory allocation %d/%d", allocDetails.first, allocDetails.second);

	mainAppLogger.AddLogMessage(LOGINFO, StringBuffer, actualSize);

	allocDetails = vertexBufferAlloc.GetUsageAndCapacity();

	actualSize = snprintf(StringBuffer, 512, "Main Vertex memory allocation %d/%d", allocDetails.first, allocDetails.second);

	mainAppLogger.AddLogMessage(LOGINFO, StringBuffer, actualSize);

	allocDetails = mainDictionary.GetCacheUsageAndCapacity();

	actualSize = snprintf(StringBuffer, 512, "Main texture memory allocation %d/%d", allocDetails.first, allocDetails.second);

	mainAppLogger.AddLogMessage(LOGINFO, StringBuffer, actualSize);
}

int AllocateCPUGeometryDetails(int numberOfDetails) 
{
	mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("AllocateCPUGeometryDetails : unimplemented"));
	return -1;
}

int AllocateGPUGeometryDetails(int numberOfDetails) 
{
	int geomDescriptionsIndex = -1;

	if (((geomDescriptionsIndex = globalGeometryDescriptionsCount.fetch_add(numberOfDetails)) + numberOfDetails) > globalGeometryDescriptionsCountMax)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many geometry details created"));
		return -1;
	}

	return geomDescriptionsIndex;
}

int AllocateCPUMeshDetails(int numberOfDetails) 
{	
	int meshIndex = -1;

	meshIndex = meshCPUData.Allocate(numberOfDetails);

	if (meshIndex < 0)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many CPU meshes created"));
	}

	return meshIndex;
}

int AllocateGPUMeshDetails(int numberOfDetails) 
{	
	int meshIndex = -1;

	if (((meshIndex = globalMeshCount.fetch_add(numberOfDetails)) + numberOfDetails) > globalMeshCountMax)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many GPU meshes created"));
		return -1;
	}

	return meshIndex;
}

int AllocateCPUMeshRenderable(int numberOfRenderables) 
{
	int meshRenderableIndex = -1;

	meshRenderableIndex = renderablesMeshObjects.Allocate(numberOfRenderables);

	if (meshRenderableIndex < 0)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many CPU Mesh renderables created"));
	}

	return meshRenderableIndex;
}

int AllocateGPUMeshRenderable(int numberOfRenderables) 
{
	int meshRenderableIndex = -1;

	if (((meshRenderableIndex = globalRenderableCount.fetch_add(numberOfRenderables)) + numberOfRenderables) > globalRenderableMax)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many GPU Mesh renderables created"));
		return -1;
	}

	int* allocQueueWrite = (int*)RenderableAllocQueue.AcquireWrite(sizeof(int));

	*allocQueueWrite = numberOfRenderables;

	return meshRenderableIndex;
}

int AllocateCPUGeometryInstances(int numberOfInstances) 
{	
	int geomRendCPUCode = 0;

	geomRendCPUCode = renderablesGeomObjects.Allocate(numberOfInstances);

	if (geomRendCPUCode < 0)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many CPU geometry renderables created"));
	}

	return geomRendCPUCode;
}

int AllocateGPUGeometryInstances(int numberOfInstances) 
{	
	int geomRenderableIndex = -1;

	if (((geomRenderableIndex = globalGeometryRenderableCount.fetch_add(numberOfInstances)) + numberOfInstances) > globalGeometryRenderableCountMax)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many GPU geometry renderables created"));
		return -1;
	}

	return geomRenderableIndex;
}

int AllocateGPUMaterialData(int numberOfMaterials)
{
	int materialIndexReturn = -1;

	if (((materialIndexReturn = globalMaterialsIndex.fetch_add(numberOfMaterials)) + numberOfMaterials) > globalMaterialsMax)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many materials created"));
		return -1;
	}

	return materialIndexReturn;
}

int AllocateGPUMaterialRanges(int numberOfRanges)
{
	int materialRangeIndex = -1;

	if (((materialRangeIndex = globalMaterialRangeCount.fetch_add(numberOfRanges)) + numberOfRanges) > globalMaterialRangeMax)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many material ranges created"));
		return -1;
	}

	return materialRangeIndex;
}

int AllocateGPUBlendDescriptions(int numberOfDescs)
{
	int blendDescIndex = -1;

	if (((blendDescIndex = globalBlendDetailCount.fetch_add(numberOfDescs)) + numberOfDescs) > globalBlendDetailMax)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many blend details allocated"));
		return -1;
	}

	return blendDescIndex;
}

int AllocateGPUBlendRanges(int numberOfRanges)
{
	int blendRangeReturn = -1;

	if (((blendRangeReturn = globalBlendRangeCount.fetch_add(numberOfRanges)) + numberOfRanges) > globalBlendRangeMax)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many blend ranges allocated"));
		return -1;;
	}

	return blendRangeReturn;
}

void CreateBitTangentFromNormalTristrips(Vector4f* pos, Vector2f* uvs, uint16_t* indices, int totalIndexCount, int totalVertCount, Vector4f* tangents, Vector3f* outNormals, RingAllocator* tempAllocator)
{

	Vector3f* totalTangents = (Vector3f*)tempAllocator->CAllocate(sizeof(Vector3f) * totalVertCount, 16);
	float* signBitTangents = (float*)tempAllocator->CAllocate(sizeof(float) * totalVertCount, 4);
	Vector3f* normals = (Vector3f*)tempAllocator->CAllocate(sizeof(Vector3f) * totalVertCount, 16);

	for (int lead = 0; lead < totalIndexCount - 2; lead++)
	{
		uint16_t index1 = indices[lead];
		uint16_t index2 = indices[lead + 1];
		uint16_t index3 = indices[lead + 2];

		Vector3f vert1 = Vector3f(pos[index1].x, pos[index1].y, pos[index1].z);
		Vector3f vert2 = Vector3f(pos[index2].x, pos[index2].y, pos[index2].z);
		Vector3f vert3 = Vector3f(pos[index3].x, pos[index3].y, pos[index3].z);


		Vector3f e1 = vert2 - vert1;
		Vector3f e2 = vert3 - vert1;

		Vector3f normal = Cross(e1, e2);

		float area2 = Dot(normal, normal);

		if (area2 <= 0.0f) {
			continue;
		}

		Vector2f uv1 = uvs[index1];
		Vector2f uv2 = uvs[index2];
		Vector2f uv3 = uvs[index3];

		Vector2f duv1 = uv2 - uv1;
		Vector2f duv2 = uv3 - uv1;

		float f_det = (duv1.x * duv2.y - duv2.x * duv1.y);

		if (f_det == 0.0f)
		{
			continue;
		}

		float f = 1.0f / f_det;

		Vector3f tangent;
		tangent = Normalize((e1 * duv2.y - e2 * duv1.y) * f);

		Vector3f bitangent = Normalize((e2 * duv1.x - e1 * duv2.x) * f);

		Vector3f n = Normalize(normal);
		float sign = (Dot(Cross(n, tangent), bitangent) < 0.0f) ? -1.0f : 1.0f;

		totalTangents[index1] = totalTangents[index1] + tangent;
		totalTangents[index2] = totalTangents[index2] + tangent;
		totalTangents[index3] = totalTangents[index3] + tangent;

		normals[index1] = normals[index1] + normal;
		normals[index2] = normals[index2] + normal;
		normals[index3] = normals[index3] + normal;

		signBitTangents[index1] += sign;
		signBitTangents[index2] += sign;
		signBitTangents[index3] += sign;
	}


	for (int lead = 0; lead < totalVertCount; lead++)
	{
		Vector3f normal = normals[lead];

		normal = Normalize(normal);

		Vector3f tangent = totalTangents[lead];

		tangent = Normalize(tangent - (normal * Dot(normal, tangent)));

		float handedness = signBitTangents[lead] < 0.0f ? -1.0f : 1.0f;

		Vector4f outTangent = Vector4f(tangent.x, tangent.y, tangent.z, handedness);

		tangents[lead] = outTangent;

		outNormals[lead] = normal;
	}
}

int FindSMBArenaForUse(int requestedSize)
{
	int smbArenaIndex = -1;

	for (int i = 0; i < MAX_SMB_ARENAS; i++)
	{
		if (requestedSize > SMBArenasSize[i])
			continue;

		bool expectedCase = false;

		if (arenasUsed[i].compare_exchange_weak(expectedCase, true, std::memory_order_acquire, std::memory_order_relaxed))
		{
			smbArenaIndex = i;
			break;
		}
	}

	return smbArenaIndex;
}

int ReturnSMBArena(int arenaIndex)
{
	arenasUsed[arenaIndex].store(false, std::memory_order_release);
	return 0;
}

int ReadDeferredMessageQueue(CircularMessageQueueMPSC* queue)
{
	int intCount = 0;

	uint64_t totalInts = queue->BytesUnread() / sizeof(int);

	while (totalInts--)
	{
		int newCount = *(int*)queue->Pop(sizeof(int));
		intCount += newCount;
	}

	return intCount;
}

void CreateGPUGenericObjects()
{
#define MAX_OBJECT_DISTANCE 100000.0f

	int geomDetailsIndex = AllocateGPUGeometryDetails(1);

	int meshGPUIndex = AllocateGPUMeshDetails(1);

	int meshCPUIndex = AllocateCPUMeshDetails(1);

	int gpuGeomRenderable = AllocateGPUGeometryInstances(1);

	int gpuMeshRendrables = AllocateGPUMeshRenderable(1);

	int cpuMeshRenderable = AllocateCPUMeshRenderable(1);

	int materialHandleIndex = AllocateGPUMaterialData(1);

	int materialRangeIndex = AllocateGPUMaterialRanges(1);

	int blendDetailsIndex = AllocateGPUBlendDescriptions(1);

	int blendRangesIndex = AllocateGPUBlendRanges(1);
	
	AxisBox box{
		.min = Vector4f(MAX_OBJECT_DISTANCE, MAX_OBJECT_DISTANCE, MAX_OBJECT_DISTANCE, 1.0f),
		.max = Vector4f(MAX_OBJECT_DISTANCE, MAX_OBJECT_DISTANCE, MAX_OBJECT_DISTANCE, 1.0f),
	};

	Sphere sphere{ Vector4f(MAX_OBJECT_DISTANCE, MAX_OBJECT_DISTANCE, MAX_OBJECT_DISTANCE, 0.0f) };

	CreateGPUGeometryDetails(geomDetailsIndex, box);

	CreateMeshHandle(
		meshCPUIndex, meshGPUIndex,
		0, 0, 0,
		1, 0, TRISTRIPS,
		sphere,
		0, 0,
		-1, -1
	);

	CreateBlendDetails(blendDetailsIndex, ConstantAlpha, 1.0f);

	CreateBlendRange(blendRangesIndex, &blendDetailsIndex, 1);

	CreateMaterial(materialHandleIndex, 0, -1, 0, Vector4f(1.0, 1.0, 1.0, 1.0), Vector4f(1.0, 1.0, 1.0, 1.0), 1.0, Vector4f(1.0, 1.0, 1.0, 1.0));

	CreateMaterialRange(materialRangeIndex, 1, &materialHandleIndex);

	CreateGPUGeometryRenderable(gpuGeomRenderable, Identity4f(), geomDetailsIndex, gpuMeshRendrables, 1);

	CreateRenderable(cpuMeshRenderable, gpuMeshRendrables, Identity4f(), gpuGeomRenderable, materialRangeIndex, 1, blendRangesIndex, meshGPUIndex, 1);
}

int CreateUITools(int maxUIContainers)
{
	globalUIContainerData = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(UIContainer), maxUIContainers, alignof(UIContainer), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUIElementsIndirectBuffer = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, GetDriverIndirectDrawCommandSize(), maxUIContainers, GetDriverIndirectDrawCommandAlign(), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUITextIndirectCommands = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, GetDriverIndirectDrawCommandSize(), maxUIContainers, GetDriverIndirectDrawCommandAlign(), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUIElementsIndirectCountBuffer = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), 2, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalDepthCounts = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), DEPTH_MAX+1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalDepthOffsets = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), DEPTH_MAX+1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalChildrenOffsets = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), maxUIContainers, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUIIndirectionHandleBuffer = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), maxUIContainers, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUIIndirectionPositionalHandleBuffer = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), maxUIContainers, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUIRetainedContainerData = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(UIRetainedContainer), maxUIContainers, alignof(UIRetainedContainer), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUICursorDetailData = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(GPUCursorInfo), 1, alignof(GPUCursorInfo), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUITextIndirectDispatchCommands = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, GetDriverIndirectDispatchCommandSize(), 1, GetDriverIndirectDispatchCommandAlign(), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUIFontWidthsBuffer = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalUIFontWidthsBufferSize, 1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	globalUIFontData = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t) * 12, 16, alignof(CPUFontDataStruct), AllocationType::STATIC, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::UNIFORM_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUITextDataPool = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, globalUITextDataPoolSize, 1, alignof(uint32_t), AllocationType::STATIC, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUITextToUIIDs = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), maxUIContainers, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::R32_UINT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUITextVertexData = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(UITextVertex), 256, alignof(UITextVertex), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);
	globalUITextElementsCount = GlobalRenderer::gRenderInstance.GetAllocFromBuffer(mainHostBuffer, sizeof(uint32_t), 1, alignof(uint32_t), AllocationType::PERFRAME, ComponentFormatType::NO_BUFFER_FORMAT, BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT, -1, &mainHostAllocator);

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&mainContainer, globalUIContainerData, sizeof(UIContainer), sizeof(UIContainer) * globalUICount++, TransferType::MEMORY);
	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&mainLeftContainer, globalUIContainerData, sizeof(UIContainer), sizeof(UIContainer) * globalUICount++, TransferType::MEMORY);
	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&mainRightContainer, globalUIContainerData, sizeof(UIContainer), sizeof(UIContainer) * globalUICount++, TransferType::MEMORY);
	GlobalRenderer::gRenderInstance.UpdateDriverMemory(&mainCenterContainer, globalUIContainerData, sizeof(UIContainer), sizeof(UIContainer) * globalUICount++, TransferType::MEMORY);
	
	uint32_t commands[3] = { 0, 1, 1 };

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(commands, globalUITextIndirectDispatchCommands, sizeof(commands), 0, TransferType::CACHED);

	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[UICULLING], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIElementsIndirectCountBuffer, 0, 1, 1);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIElementsIndirectBuffer, 0, 1, 0);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIContainerData, 0, 1, 2);
		descriptorBuilder.BindBufferView(&descriptorContext, &globalUIIndirectionHandleBuffer, 0, 1, 3);
		descriptorBuilder.UploadConstant(&descriptorContext, &globalUICount, 0);

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> descriptors = { descriptorBuilder() };

		ShaderComputeLayout* computeLayout = GlobalRenderer::gRenderInstance.GetComputeLayout(shaderGraphHandles[UICULLING]);

		ComputeIntermediaryPipelineInfo pipelineCreateInfo = {
				.x = COUNTHOWMANYSTRIDESNEEDED(globalUICount, computeLayout->x),
				.y = 1,
				.z = 1,
				.pipelinename = pipelineHandles[UICULLING],
				.descCount = 1,
				.indirectDispatchAllocation = -1,
				.descriptorsetid = descriptors.data()
		};

		globalUICullPipelineIndex = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipelineCreateInfo);

		if (PipelineHandleIndex() == globalUICullPipelineIndex)
		{
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[UIDRAWING], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIContainerData, 0, 1, 0);
		descriptorBuilder.BindBufferView(&descriptorContext, &globalUIIndirectionHandleBuffer, 0, 1, 1);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIRetainedContainerData, 0, 1, 2);
		descriptorBuilder.UploadConstant(&descriptorContext, &windowSize.aspect, 0);

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> descriptors = { descriptorBuilder() };

		GraphicsIntermediaryPipelineInfo pipelineCreateInfo = {
			
			.vertexBufferHandle = -1,
			.vertexCount = 0,
			.pipelinename = pipelineHandles[UIDRAWING],
			.descCount = 1,
			.descriptorsetid = descriptors.data(),
			.indexBufferHandle = -1,
			.indexSize = 2,
			.indirectAllocation = globalUIElementsIndirectBuffer,
			.indirectDrawCount = maxUIContainers,
			.indirectCountAllocation = globalUIElementsIndirectCountBuffer
		};

		globalUIDrawingPipelineIndex = GlobalRenderer::gRenderInstance.CreateGraphicsPipelineObject(&pipelineCreateInfo);

		if (PipelineHandleIndex() == globalUIDrawingPipelineIndex)
		{
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[UIDEPTHCOUNT], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIContainerData, 0, 1, 0);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalDepthCounts, 0, 1, 1);
		descriptorBuilder.UploadConstant(&descriptorContext, &globalUICount, 0);

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		ShaderComputeLayout* computeLayout = GlobalRenderer::gRenderInstance.GetComputeLayout(shaderGraphHandles[UIDEPTHCOUNT]);

		std::array<ShaderResourceSetHandle, 1> descriptors = { descriptorBuilder() };

		ComputeIntermediaryPipelineInfo pipelineCreateInfo = {
			.x = COUNTHOWMANYSTRIDESNEEDED(globalUICount, computeLayout->x),
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[UIDEPTHCOUNT],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = descriptors.data()
		};

		globalUICountPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipelineCreateInfo);

		if (PipelineHandleIndex() == globalUICountPipeline)
		{
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[PREFIXSUM], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalDepthCounts, 0, 1, 0);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalDepthOffsets, 0, 1, 1);
		descriptorBuilder.UploadConstant(&descriptorContext, &depths[DEPTH_MAX+1], 0);

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> descriptors = { descriptorBuilder() };

		ComputeIntermediaryPipelineInfo pipelineCreateInfo = {
			.x = 1,
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[PREFIXSUM],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = descriptors.data()
		};

		globalUIPrefixSumPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipelineCreateInfo);

		if (PipelineHandleIndex() == globalUIPrefixSumPipeline)
		{
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[UICHILDDEPTHADD], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIContainerData, 0, 1, 0);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalDepthOffsets, 0, 1, 1);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalChildrenOffsets, 0, 1, 2);
		descriptorBuilder.UploadConstant(&descriptorContext, &globalUICount, 0);

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> uiChildDepthDescriptors = { descriptorBuilder() };

		ComputeIntermediaryPipelineInfo pipelineCreateInfo = {
			.x = 1,
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[UICHILDDEPTHADD],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = uiChildDepthDescriptors.data()
		};


		globalUIChildDepthAddPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipelineCreateInfo);

		if (PipelineHandleIndex() == globalUIChildDepthAddPipeline)
		{
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[UIINDEXASSIGNMENT], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIContainerData, 0, 1, 0);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalChildrenOffsets, 0, 1, 1);
		descriptorBuilder.BindBufferView(&descriptorContext, &globalUIIndirectionPositionalHandleBuffer, 0, 1, 2);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalDepthOffsets, 0, 1, 3);
		descriptorBuilder.UploadConstant(&descriptorContext, &globalUICount, 0);

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> descriptors = { descriptorBuilder() };

		ComputeIntermediaryPipelineInfo pipelineCreateInfo = {
			.x = 1,
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[UIINDEXASSIGNMENT],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = descriptors.data()
		};


		globalUIIndexAssignmentPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipelineCreateInfo);

		if (PipelineHandleIndex() == globalUIIndexAssignmentPipeline)
		{
			return -1;
		}
	}

	for (int i = 0; i < 3; i++)
	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[UILAYOUTSIZES], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIContainerData, 0, 1, 0);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalDepthCounts, 0, 1, 2);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalDepthOffsets, 0, 1, 1);
		descriptorBuilder.BindBufferView(&descriptorContext, &globalUIIndirectionPositionalHandleBuffer, 0, 1, 3);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIRetainedContainerData, 0, 1, 4);
		descriptorBuilder.UploadConstant(&descriptorContext, &depths[i], 0);

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> descriptors = { descriptorBuilder() };

		ComputeIntermediaryPipelineInfo pipelineCreateInfo = {
			.x = 1,
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[UILAYOUTSIZES],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = descriptors.data()
		};

		globalContainerSizeCalculationPipeline[i] = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipelineCreateInfo);

		if (PipelineHandleIndex() == globalContainerSizeCalculationPipeline[i])
		{
			return -1;
		}
	}

	for (int i = 0; i < 2; i++)
	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[UIABSOLUTEPOSITION], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIContainerData, 0, 1, 0);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalDepthCounts, 0, 1, 2);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalDepthOffsets, 0, 1, 1);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalChildrenOffsets, 0, 1, 3);
		descriptorBuilder.BindBufferView(&descriptorContext, &globalUIIndirectionPositionalHandleBuffer, 0, 1, 4);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIRetainedContainerData, 0, 1, 5);
		descriptorBuilder.UploadConstant(&descriptorContext, &depths[i+1], 0);

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> descriptors = { descriptorBuilder() };

		ComputeIntermediaryPipelineInfo pipelineCreateInfo = {
			.x = 1,
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[UIABSOLUTEPOSITION],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = descriptors.data()
		};

		globalContainerPositionCalculationPipeline[i+1] = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipelineCreateInfo);

		if (PipelineHandleIndex() == globalContainerPositionCalculationPipeline[i + 1])
		{
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[UIOBJECTDRAWING], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIContainerData, 0, 1, 0);
		descriptorBuilder.BindBufferView(&descriptorContext, &globalUIIndirectionHandleBuffer, 0, 1, 1);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIRetainedContainerData, 0, 1, 2);
		descriptorBuilder.UploadConstant(&descriptorContext, &windowSize.aspect, 0);

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> uiDrawDescriptors = { descriptorBuilder() };

		GraphicsIntermediaryPipelineInfo uiDrawPipelineCreate = {
			
			.vertexBufferHandle = -1,
			.vertexCount = 0,
			.pipelinename = pipelineHandles[UIOBJECTDRAWING],
			.descCount = 1,
			.descriptorsetid = uiDrawDescriptors.data(),
			.indexBufferHandle = -1,
			.indexSize = 2,
			.indirectAllocation = globalUIElementsIndirectBuffer,
			.indirectDrawCount = maxUIContainers,
			.indirectCountAllocation = globalUIElementsIndirectCountBuffer
		};

		globalUIGlobalIDPipeline = GlobalRenderer::gRenderInstance.CreateGraphicsPipelineObject(&uiDrawPipelineCreate);

		if (PipelineHandleIndex() == globalUIGlobalIDPipeline)
		{
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[UICURSORPOSITION], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		globalUIIDResourceHandle = descriptorBuilder();

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIContainerData, 0, 1, 0);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIRetainedContainerData, 0, 1, 1);

		int viewIndex = GlobalRenderer::gRenderInstance.CreateAttachmentImageView(MSAAShadowMapping, 4, 0, 1, 0, 1, COLOR_IMAGE_ASPECT, ImageLayout::SHADERREADABLE);

		GlobalRenderer::gRenderInstance.UploadFrameAttachmentResource(MSAAShadowMapping, 4, viewIndex, globalUIIDResourceHandle, 2, 0);

		descriptorBuilder.BindSamplerResourceToShaderResource(&descriptorContext, &mainLinearSampler, 1, 0, 3);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUICursorDetailData, 0, 1, 4);
		descriptorBuilder.UploadConstant(&descriptorContext, &tempCursorPos, 0);
		descriptorBuilder.UploadConstant(&descriptorContext, &GlobalRenderer::gRenderInstance.GetDeviceHandle(mainLogicalDevice)->container.previousFrame, 1);
		descriptorBuilder.UploadConstant(&descriptorContext, &mainWindow.windowKeyData.clicked, 2);

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> descriptors = { descriptorBuilder() };

		ComputeIntermediaryPipelineInfo pipelineCreateInfo = {
			.x = 1,
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[UICURSORPOSITION],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = descriptors.data()
		};

		globalUICursorPosition = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipelineCreateInfo);

		if (PipelineHandleIndex() == globalUICursorPosition)
		{
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[UITEXTCOUNT], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIContainerData, 0, 1, 0);
		descriptorBuilder.BindBufferView(&descriptorContext, &globalUITextToUIIDs, 0, 1, 1);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUITextElementsCount, 0, 1, 2);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUITextIndirectDispatchCommands, 0, 1, 3);
		descriptorBuilder.UploadConstant(&descriptorContext, &globalUICount, 0);

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> descriptors = { descriptorBuilder() };

		ComputeIntermediaryPipelineInfo pipelineCreateInfo = {
			.x = 1,
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[UITEXTCOUNT],
			.descCount = 1,
			.indirectDispatchAllocation = -1,
			.descriptorsetid = descriptors.data()
		};

		globalUITextCountPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipelineCreateInfo);

		if (PipelineHandleIndex() == globalUITextCountPipeline)
		{
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[UITEXTGENERATION], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIContainerData, 0, 1, 0);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIRetainedContainerData, 0, 1, 1);
		descriptorBuilder.BindBufferView(&descriptorContext, &globalUITextToUIIDs, 0, 1, 2);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUITextDataPool, 0, 1, 3);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIFontData, 0, 1, 4);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUITextVertexData, 0, 1, 5);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUITextIndirectCommands, 0, 1, 6);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIFontWidthsBuffer, 0, 1, 7);

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> descriptors = { descriptorBuilder() };

		ComputeIntermediaryPipelineInfo pipelineCreateInfo = {
			.x = 1,
			.y = 1,
			.z = 1,
			.pipelinename = pipelineHandles[UITEXTGENERATION],
			.descCount = 1,
			.indirectDispatchAllocation = globalUITextIndirectDispatchCommands,
			.descriptorsetid = descriptors.data()
		};

		globalUITextGenerationPipeline = GlobalRenderer::gRenderInstance.CreateComputePipelineObject(&pipelineCreateInfo);

		if (PipelineHandleIndex() == globalUITextGenerationPipeline)
		{
			return -1;
		}
	}

	{
		ShaderResourceSetBuilder descriptorBuilder = GlobalRenderer::gRenderInstance.AllocateShaderResourceSet(mainDescriptorManagerIndex, shaderGraphHandles[UITEXTRENDERING], 0, MAX_FRAMES_IN_FLIGHT);
		ShaderResourceSetContext descriptorContext{ &mainAppLogger, false };

		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUIContainerData, 0, 1, 0);
		descriptorBuilder.BindBufferToShaderResource(&descriptorContext, &globalUITextVertexData, 0, 1, 1);

		descriptorBuilder.BindSamplerResourceToShaderResource(&descriptorContext, &mainNearestSampler, 1, 0, 3);
		descriptorBuilder.BindBufferView(&descriptorContext, &globalUITextToUIIDs, 0, 1, 4);
		
		globalFontImageDescriptor = descriptorBuilder();

		if (descriptorContext.contextFailed)
		{
			mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("failed binding for UI descriptor"));
			return -1;
		}

		std::array<ShaderResourceSetHandle, 1> descriptors = { descriptorBuilder() };

		GraphicsIntermediaryPipelineInfo pipelineCreate = {
			
			.vertexBufferHandle = -1,
			.vertexCount = 0,
			.pipelinename = pipelineHandles[UITEXTRENDERING],
			.descCount = 1,
			.descriptorsetid = descriptors.data(),
			.indexBufferHandle = -1,
			.instanceCount = 1,
			.indexSize = 2,
			.indirectAllocation = globalUITextIndirectCommands,
			.indirectDrawCount = maxUIContainers,
			.indirectCountAllocation = globalUITextElementsCount
		};

		globalUITextRenderingPipeline = GlobalRenderer::gRenderInstance.CreateGraphicsPipelineObject(&pipelineCreate);

		if (PipelineHandleIndex() == globalUITextRenderingPipeline)
		{
			return -1;
		}
	}

	return 0;
}

int CreateFontTexture(StringView* fontName, StringView* fontDataName, uint32_t fontHeight, uint32_t globalHeightModifier, uint32_t globalWidthModifier)
{
	OSFileHandle fileHandle{};

	int texture = Read2DImage(fontName, 1, TextureIOType::BMP);

	if (texture < 0)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot create font image"));
		return texture;
	}

	int openFileRet = OSOpenFile(fontDataName->stringData, fontDataName->charCount, OSFileFlagsTypes::READ, &fileHandle);

	if (openFileRet < 0)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot open font data"));
		return openFileRet;
	}

	CPUFontDataStruct cpuFontDataStruct{};

	OSReadFile(&fileHandle, fileHandle.fileLength, (char*)&cpuFontDataStruct);

	OSCloseFile(&fileHandle);

	CreateFontWidths(&mainFontData[globalUIFontAllocIndex], (char*)&cpuFontDataStruct, fontHeight, globalHeightModifier, globalWidthModifier);

	DeviceHandleArrayUpdateTextureView arrayUpdateStruct{};

	arrayUpdateStruct.imageHandle = mainDictionary.textureHandles[texture];
	arrayUpdateStruct.viewIndex = 0;

	DeviceHandleArrayUpdate update;

	update.updateType = DeviceHandleArrayUpdateType::TEXTURE_VIEW_UPDATE;
	update.resourceCount = 1;
	update.resourceDstBegin = globalUIFontAllocIndex;
	update.resourceHandles = &arrayUpdateStruct;

	GlobalRenderer::gRenderInstance.UpdateShaderResourceArray(globalFontImageDescriptor, 2, ShaderResourceType::IMAGE2D, &update);

	mainFontImage[globalUIFontAllocIndex++] = texture;

	return texture;
}

void CreateFontWidths(CPUFontDataStruct* font, char* fontData, uint32_t fontHeight, uint32_t globalHeightModifier, uint32_t globalWidthModifier)
{
	char* iter = fontData;
	std::copy(iter, iter + 16, reinterpret_cast<char*>(font));

	char start = *(iter + 16);

	font->startingChar = start;

	iter += 17;

	font->widthSize = (font->pictureWidth / font->cellWidth) * (font->pictureHeight / font->cellHeight);;

	for (int i = 0; i < font->widthSize; i++)
	{
		char width = *(iter + i);
		font->fontWidths[i] = width;
	}

	font->lettersPerRow = font->pictureWidth / font->cellWidth;
	font->fontHeight = fontHeight;
	font->globalHeightModifier = globalHeightModifier;
	font->globalWidthModifier = globalWidthModifier;

	uint32_t fontWidthPosition = (uint32_t)globalUIFontWidths.Allocate(sizeof(uint32_t) * font->widthSize, 1);

	font->fontWidthsOffset = fontWidthPosition / sizeof(uint32_t);

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(font, globalUIFontData, sizeof(uint32_t) * 11, globalUIFontAllocIndex * (sizeof(uint32_t) * 12), TransferType::MEMORY);
	GlobalRenderer::gRenderInstance.UpdateDriverMemory(font->fontWidths, globalUIFontWidthsBuffer, sizeof(uint32_t) * font->widthSize, fontWidthPosition, TransferType::MEMORY);
}

void CreateUIText(UIContainer* container, const char* text, int textLength)
{
	int textOffset = globalUITextAllocator.Allocate(textLength, 1);

	if (text)
	{
		GlobalRenderer::gRenderInstance.UpdateDriverMemory((void*)text, globalUITextDataPool, sizeof(char) * textLength, textOffset, TransferType::MEMORY);
	}

	container->bitfields.z = PACK_TEXT_DATA(textOffset, textLength);
}

int AllocateTextureRange(int rangeCount)
{
	int texRangeIndex = -1;

	if (((texRangeIndex = textureRangeAllocator.fetch_add(rangeCount)) + rangeCount) > globalTextureRangeMaxCount)
	{
		mainAppLogger.AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Too many texture ranges created"));
		return -1;
	}

	return texRangeIndex;
}

int CreateTextureRange(int textureRangeStart, int* textureIndices, int* textureCoordsIndices, int textureCount)
{
	std::array<uint32_t, 8> textureRangesAndIndices{};

	for (int i = 0; i < textureCount; i++)
	{
		textureRangesAndIndices[i] = PACK_TEXTURE_RANGE(textureIndices[i], textureCoordsIndices[i]);
	}

	GlobalRenderer::gRenderInstance.UpdateDriverMemory(
		textureRangesAndIndices.data(), 
		globalTextureRangeAlloc, 
		sizeof(uint32_t) * textureCount, 
		sizeof(uint32_t) * textureRangeStart, 
		TransferType::CACHED
	);

	return 0;
}