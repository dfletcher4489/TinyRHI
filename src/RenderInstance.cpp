#include "RenderInstance.h"

#include <string.h>
#include <assert.h>

#include "ShaderResourceSet.h"

namespace GlobalRenderer 
{
	RenderInstance gRenderInstance{};
}

#define RENDER_MIN(a, b) ((a) > (b) ? (b) : (a))
#define RENDER_MAX(a, b) ((a) < (b) ? (b) : (a))
#define RENDER_PWR2UP(size, align) (((size) + ((align)-1)) & ~((align)-1))

#ifdef _MSC_VER
#include <intrin.h>
#endif

static int findLSB(unsigned int input)
{
	if (!input) return -1;
#ifdef _MSC_VER
	unsigned long index;
	_BitScanForward(&index, input);
	return index;
#else
	return __builtin_ctz(input);
#endif
}

static int findMSB(unsigned int input)
{
	if (!input) return -1;

#ifdef _MSC_VER
	unsigned long index;
	_BitScanReverse(&index, input);
	return index;
#else
	return 31 - __builtin_clz(input);
#endif
}

static size_t GetTexelSizeRoundedUpToPowerOfTwo(ImageFormat vkFormat)
{
	size_t texelSize = 4;
	switch (vkFormat)
	{
	case ImageFormat::DXT1:
		texelSize = 16;
		break;
	case ImageFormat::DXT3:
		texelSize = 16;
		break;
	case ImageFormat::R8G8B8A8:
		texelSize = 4;
		break;
	case ImageFormat::R8G8B8A8_UNORM:
		texelSize = 4;
		break;
	case ImageFormat::D24UNORMS8STENCIL:
		texelSize = 4;
		break;
	case ImageFormat::D32FLOATS8STENCIL:
		texelSize = 8;
		break;
	case ImageFormat::D32FLOAT:
		texelSize = 4;
		break;
	case ImageFormat::B8G8R8A8:
		texelSize = 4;
		break;
	}
	return texelSize;
}

void GetAllocationDetails(RenderAllocation* alloc, size_t* requestedSize, size_t* offset, int* resourceIndex, int currentFrame)
{
	size_t rsize = alloc->requestedSize * alloc->structureCopies;
	size_t align = alloc->alignment;
	size_t iOffset = 0;
	int iResourceIndex = 0;
	rsize = RENDER_PWR2UP(rsize, align);

	if (alloc->allocType == AllocationType::PERFRAME)
	{
		iResourceIndex = currentFrame;
		iOffset = (currentFrame * rsize) + alloc->offset;
	}
	else if (alloc->allocType == AllocationType::STATIC)
	{
		iOffset = alloc->offset;
	}

	if (offset)
		*offset = iOffset;

	if (requestedSize)
		*requestedSize = rsize;

	if (resourceIndex)
		*resourceIndex = iResourceIndex;
}

void* RenderInstance::AllocateFromStorageAllocator(size_t size, size_t alignment)
{
	void* ret = storageAllocator->Allocate(size, alignment);
	return ret;
}

void* RenderInstance::AllocateFromStorageAllocator(size_t size)
{
	void* ret = storageAllocator->Allocate(size);
	return ret;
}

void RenderInstance::FreeFromStorageAllocator(void* address)
{
	storageAllocator->Free(address);
}

RHIDevice* RenderInstance::GetDeviceHandle(RenderDeviceIndex deviceSelection)
{
	RHIDevice* deviceContainer = &logicalDeviceIndices[deviceSelection.index];

	return deviceContainer;
}

void RenderInstance::CreateRenderInstance(RenderInstanceCreateInfo* info, Allocator* instanceStorageAllocator, RingAllocator* instanceCacheAllocator)
{
	cacheAllocator = instanceCacheAllocator;
	storageAllocator = instanceStorageAllocator;

	CreateDriverInstanceMemory(&mainRenderInstance, storageAllocator);

	internalRendererLogger = (Logger*)AllocateFromStorageAllocator(sizeof(Logger), alignof(Logger));
	internalRendererLogger->InitLogger((char*)AllocateFromStorageAllocator(info->internalLoggerRingSize, 64), info->internalLoggerRingSize);
	internalRendererLogger->fileHandle = info->internalRendererHandle;

	updateCommandsCache = (RingAllocator*)AllocateFromStorageAllocator(sizeof(RingAllocator), alignof(RingAllocator));

	StringView commandCacheName = STRING_VIEW_FROM_LITERAL("Commands Cache Allocator");

	updateCommandsCache = new (updateCommandsCache) RingAllocator(AllocateFromStorageAllocator(info->commandsCacheSize, 64), info->commandsCacheSize, commandCacheName, internalRendererLogger);

	for (uint32_t i = 0; i < 2; i++)
	{
		updateCommandBuffers[i] = (SlabAllocator*)AllocateFromStorageAllocator(sizeof(SlabAllocator));

		StringView updateName = STRING_VIEW_FROM_LITERAL("Commands Cache Allocator");

		updateCommandBuffers[i] = new (updateCommandBuffers[i]) SlabAllocator(AllocateFromStorageAllocator(info->commandBuffersSize, 32), info->commandBuffersSize, updateName, internalRendererLogger);
	}

	size_t driverHostLinkedSize = driverHostMemoryUpdater.GetSize(info->numberOfDriverHostAllocations);
	size_t commandLinkedSize = transferCommandPool.GetSize(info->numberOfTransferCommandAllocations);
	size_t resourceUpdateLinkedSize = descriptorUpdatePool.GetSize(info->numberOfResourceUpdateAllocations);
	size_t driverDeviceLinkedSize = driverDeviceMemoryUpdater.GetSize(info->numberOfDriverDeviceAllocations);
	size_t imageMemoryLinkedSize = imageMemoryUpdateManager.GetSize(info->numberOfImageMemoryAllocations);

	driverHostMemoryUpdater.AllocateList(AllocateFromStorageAllocator(driverHostLinkedSize, alignof(uintptr_t)), driverHostLinkedSize);
	transferCommandPool.AllocateList(AllocateFromStorageAllocator(commandLinkedSize, alignof(uintptr_t)), commandLinkedSize);
	driverDeviceMemoryUpdater.AllocateList(AllocateFromStorageAllocator(driverDeviceLinkedSize, alignof(uintptr_t)), driverDeviceLinkedSize);
	imageMemoryUpdateManager.AllocateList(AllocateFromStorageAllocator(imageMemoryLinkedSize, alignof(uintptr_t)), imageMemoryLinkedSize);
	descriptorUpdatePool.AllocateList(AllocateFromStorageAllocator(resourceUpdateLinkedSize, alignof(uintptr_t)), resourceUpdateLinkedSize);

	attachmentGraphsInstances.Create(storageAllocator, info->maxAttachmentGraphInstances, STRING_VIEW_FROM_LITERAL("Attachment Graph Instances Allocator"), internalRendererLogger);
	
	attachmentGraphs.Create(storageAllocator, info->maxAttachmentGraphTemplates, STRING_VIEW_FROM_LITERAL("Attachment Graph Templates Allocator"), internalRendererLogger);

	bufferHandles.Create(storageAllocator, info->maxBufferPoolsCount, STRING_VIEW_FROM_LITERAL("Buffer Handles Allocator"), internalRendererLogger);

	imagePools.Create(storageAllocator, info->maxImagePoolsCount, STRING_VIEW_FROM_LITERAL("Image Pools Allocator"), internalRendererLogger);

	pipelineHandles.Create(storageAllocator, info->maxPipelineHandles, STRING_VIEW_FROM_LITERAL("Pipeline Handles Allocator"), internalRendererLogger);

	gpuCommandStreams.Create(storageAllocator, info->maxGPUCommandsStreams, STRING_VIEW_FROM_LITERAL("GPU Command Streams Allocator"), internalRendererLogger);

	renderTargetQueues.Create(storageAllocator, info->maxRenderQueues, STRING_VIEW_FROM_LITERAL("Render Target Queues Allocator"), internalRendererLogger);

	computeQueues.Create(storageAllocator, info->maxComputeQueues, STRING_VIEW_FROM_LITERAL("Compute Queues Allocator"), internalRendererLogger);

	samplerResourceHandles.Create(storageAllocator, info->maxSamplerHandles, STRING_VIEW_FROM_LITERAL("Sampler Resource Handles Allocator"), internalRendererLogger);

	textureResourceHandles.Create(storageAllocator, info->maxTextureHandles, STRING_VIEW_FROM_LITERAL("Texture Resource Handles Allocator"), internalRendererLogger);

	textureViewsResourceHandles.Create(storageAllocator, info->maxTextureHandles, STRING_VIEW_FROM_LITERAL("Texture Views Resource Handles Allocator"), internalRendererLogger);

	resourceStatuses.Create(storageAllocator, info->maxResourceStatuses, STRING_VIEW_FROM_LITERAL("Resource Statuses Allocator"), internalRendererLogger);

	pipelineInfos.Create(storageAllocator, info->maxPipelineTemplates, STRING_VIEW_FROM_LITERAL("Pipeline Infos Allocator"), internalRendererLogger);

	mainRenderTargets.Create(storageAllocator, info->maxRenderTargets, STRING_VIEW_FROM_LITERAL("Main Render Targets Allocator"), internalRendererLogger);

	renderPasses.Create(storageAllocator, info->maxRenderTargets, STRING_VIEW_FROM_LITERAL("Render Passes Allocator"), internalRendererLogger);

	shaderResourceTemplates.Create(storageAllocator, info->maxShaderResourceTemplates, STRING_VIEW_FROM_LITERAL("Shader Resource Templates Allocator"), internalRendererLogger);

	allocations.Create(storageAllocator, info->maxAllocations, STRING_VIEW_FROM_LITERAL("Allocations Allocator"), internalRendererLogger);

	descriptorManagers.Create(storageAllocator, info->maxDescriptorManagers, STRING_VIEW_FROM_LITERAL("Descriptor Managers Allocator"), internalRendererLogger);

	shaderGraphs.Create(storageAllocator, info->maxShaderGraphs, info->maxShaderHandles, STRING_VIEW_FROM_LITERAL("Shader Graphs Allocator"), STRING_VIEW_FROM_LITERAL("Shader Handles Allocator"), internalRendererLogger);

	windowsSurfaces.Create(storageAllocator, info->maxWindows, STRING_VIEW_FROM_LITERAL("Windows Surfaces Allocator"), internalRendererLogger);

	swapChains.Create(storageAllocator, info->maxSwapChains, STRING_VIEW_FROM_LITERAL("Swap Chains Allocator"), internalRendererLogger);

	graphPipelineDescriptions.Create(storageAllocator, info->maxPipelineInstances, STRING_VIEW_FROM_LITERAL("Pipeline Graph Instance Allocator"), internalRendererLogger);

	physicalDeviceIndices = (RenderPhysicalDeviceContainer*)AllocateFromStorageAllocator(sizeof(RenderPhysicalDeviceContainer) * info->maxGPUS, alignof(RenderPhysicalDeviceContainer));

	logicalDeviceIndices = (RHIDevice*)AllocateFromStorageAllocator(sizeof(RHIDevice) * info->maxLogicalDevices, alignof(RHIDevice));

	maxLogicalDevices = info->maxLogicalDevices;
	maxPhysicalDevices = info->maxGPUS;

	return;
}

void RenderInstance::CreateDriverSpecificBarrierArenas(BarrierAccumulator* barrierAccumulator, int maxTextures, int maxAllocations)
{
	barrierAccumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].allocator = (SlabAllocator*)AllocateFromStorageAllocator(sizeof(SlabAllocator), alignof(SlabAllocator));
	barrierAccumulator->accumulators[IMAGE_BARRIER_ACCUMULATOR].allocator = (SlabAllocator*)AllocateFromStorageAllocator(sizeof(SlabAllocator), alignof(SlabAllocator));
	barrierAccumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].driverAllocator = (SlabAllocator*)AllocateFromStorageAllocator(sizeof(SlabAllocator), alignof(SlabAllocator));
	barrierAccumulator->accumulators[IMAGE_BARRIER_ACCUMULATOR].driverAllocator = (SlabAllocator*)AllocateFromStorageAllocator(sizeof(SlabAllocator), alignof(SlabAllocator));

	int imageSize = ((sizeof(AgnosticImageMemoryBarrier)) * MAX_ARRAYS_FOR_BARRIER * MAX_MIPS_FOR_BARRIER * maxTextures) + sizeof(PipelineStage) * 2;

	int bufferSize = ((sizeof(AgnosticBufferMemoryBarrier)) * maxAllocations) + sizeof(PipelineStage) * 2;

	int dImageSize = ((GetDriverImageMemoryBarrierSize()) * MAX_ARRAYS_FOR_BARRIER * MAX_MIPS_FOR_BARRIER * maxTextures) + sizeof(PipelineStage) * 2;

	int dBufferSize = ((GetDriverBufferMemoryBarrierSize()) * maxAllocations) + sizeof(PipelineStage) * 2;

	barrierAccumulator->intraPassCount = 0;
	barrierAccumulator->intraPassTop = 0;

	StringView imgBarrierName = STRING_VIEW_FROM_LITERAL("Image Barrier Allocator");
	StringView bufBarrierName = STRING_VIEW_FROM_LITERAL("Buffer Barrier Allocator");
	StringView intraBarrierName = STRING_VIEW_FROM_LITERAL("Intra Pass Barrier Allocator");

	barrierAccumulator->accumulators[IMAGE_BARRIER_ACCUMULATOR].driverAllocator = new (barrierAccumulator->accumulators[IMAGE_BARRIER_ACCUMULATOR].driverAllocator) SlabAllocator(AllocateFromStorageAllocator(dImageSize, GetDriverImageMemoryBarrierAlign()), dImageSize, imgBarrierName, internalRendererLogger);
	barrierAccumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].driverAllocator = new (barrierAccumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].driverAllocator) SlabAllocator(AllocateFromStorageAllocator(dBufferSize, GetDriverBufferMemoryBarrierAlign()), dBufferSize, bufBarrierName, internalRendererLogger);

	barrierAccumulator->accumulators[IMAGE_BARRIER_ACCUMULATOR].allocator = new (barrierAccumulator->accumulators[IMAGE_BARRIER_ACCUMULATOR].allocator) SlabAllocator(AllocateFromStorageAllocator(imageSize, alignof(AgnosticImageMemoryBarrier)), imageSize, imgBarrierName, internalRendererLogger);
	barrierAccumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].allocator = new (barrierAccumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].allocator) SlabAllocator(AllocateFromStorageAllocator(bufferSize, alignof(AgnosticBufferMemoryBarrier)), bufferSize, bufBarrierName, internalRendererLogger);
	
	new (&barrierAccumulator->intraPassBarrierAllocator) SlabAllocator(AllocateFromStorageAllocator(12 * KiB, alignof(AgnosticBufferMemoryBarrier)), 12 * KiB, intraBarrierName, internalRendererLogger);

	for (int i = 0; i < MAX_INTRA_PASS_BARRIERS; i++)
	{
		barrierAccumulator->intraPassBarriers[i].pipelineInst = -1;
		barrierAccumulator->intraPassBarriers[i].barrierType = BarrierType::NULL_BARRIER;
		barrierAccumulator->intraPassBarriers[i].barrierCount = 0;
	}

	barrierAccumulator->intraPassCount = 0;
	barrierAccumulator->intraPassTop = 0;
	barrierAccumulator->intraPassBarrierAllocator.Reset();
}

uint32_t RenderInstance::PopBarrierAccumulator(RHIDevice* rhiDevice)
{
	if (rhiDevice->container.currentBarrierAccumulationTop == rhiDevice->container.maxBarrierAccumulationCount)
		return (uint32_t)~0;

	uint32_t barrierAccumIndex = rhiDevice->container.barriersQueue[rhiDevice->container.currentBarrierAccumulationTop++];

	BarrierAccumulator* barrierAccumulator = &rhiDevice->container.barrierAccumulators[barrierAccumIndex];

	ResetIntraBarrierAccumulator(barrierAccumulator);

	return barrierAccumIndex;
}

void RenderInstance::ResetIntraBarrierAccumulator(BarrierAccumulator* accumulator)
{
	for (int i = 0; i < accumulator->intraPassCount; i++)
	{
		accumulator->intraPassBarriers[i].pipelineInst = -1;
		accumulator->intraPassBarriers[i].barrierType = BarrierType::NULL_BARRIER;
		accumulator->intraPassBarriers[i].barrierCount = 0;
	}

	accumulator->intraPassCount = 0;
	accumulator->intraPassTop = 0;
	accumulator->intraPassBarrierAllocator.Reset();
}

void RenderInstance::ReturnBarrierAccumulator(RHIDevice* rhiDevice, uint32_t returnIndex)
{
	if (!rhiDevice->container.currentBarrierAccumulationTop)
		return;

	rhiDevice->container.barriersQueue[--rhiDevice->container.currentBarrierAccumulationTop] = returnIndex;
}

RenderInstance::~RenderInstance()
{
	//DestroyDriverInstance(&mainRenderInstance);
};

void RenderInstance::DestroyRenderInstance()
{
	DestroyDriverInstance(&mainRenderInstance);
}

void RenderInstance::DestroySwapChainAttachments()
{
	for (int a = 0; a < attachmentGraphs.count; a++) 
	{
		AttachmentGraphLayoutIndex index = a;

		AttachmentGraphsDescriptorInstance* graph = attachmentGraphs.Get(index);

		RHIDevice* rhiDevice = GetDeviceHandle(graph->deviceIndex);

		AttachmentResourceInstance* rescs = graph->resourceInstances;

		AttachmentResource* rescDescs = graph->graphsDescriptor.resources;

		for (uint32_t c = 0; c < graph->graphsDescriptor.resourceCount; c++)
		{
			AttachmentResourceInstance* inst = &rescs[c];
			AttachmentResource* desc = &rescDescs[c];

			if (desc->viewType == AttachmentViewType::SWAPCHAIN)
				continue;

			int sampLo = inst->sampLo;
			int sampHi = inst->sampHi;

			int sampIndex = 0;

			while (sampLo <= sampHi)
			{
				for (uint32_t d = 0; d < inst->imageCount; d++)
				{
					RenderTextureDescription* texDesc = textureResourceHandles.Get(inst->textureIds[sampIndex][d]);

					for (int viewIndex = 0; viewIndex < texDesc->viewCount; viewIndex++)
					{
						RenderImageViewDescription* imageViewDesc = textureViewsResourceHandles.Get(texDesc->viewIndex[viewIndex]);
						
						DestroyDriverImageView(rhiDevice, imageViewDesc->viewIndex);
						
						textureViewsResourceHandles.Free(texDesc->viewIndex[viewIndex]);
					}

					DestroyDriverImage(rhiDevice, texDesc->textureIndex);
					
					resourceStatuses.Free(texDesc->resourceStatusIndex);

					textureResourceHandles.Free(inst->textureIds[sampIndex][d]);
				}

				sampLo <<= 1;

				sampIndex++;
			}
		}
	}
}

int RenderInstance::RecreateSwapChain(SwapChainIndex swapChainIndex, uint32_t width, uint32_t height)
{
	int ret = 0;

	RenderSwapchainData* data = swapChains.Get(swapChainIndex);

	if (!data)
	{
		return ret;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(data->deviceIndex);

	if (width && height) 
	{
		WaitOnSwapChain(rhiDevice, data->swapChainIdx);

		DestroySwapChainAttachments();

		int createRet = CreateDriverSwapChainData(rhiDevice, data->swapChainIdx, width, height, true);

		if (createRet)
		{
			GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("RecreateSwapChain: Failed"));

			return ret;
		}

		for (uint32_t i = 0; i < data->imageCount; i++)
		{
			RenderTextureDescription* desc = textureResourceHandles.Get(data->textureIds[i]);

			RenderImageViewDescription* viewDesc = textureViewsResourceHandles.Get(desc->viewIndex[0]);

			viewDesc->viewIndex = GetSwapChainViewHandles(rhiDevice, data->swapChainIdx, i);
		}

		data->width = width;

		data->height = height;

		ret = 1;
	}

	return ret;
}

int RenderInstance::CreateAttachmentGraphsDescriptorResourceDesc(RenderDeviceIndex deviceSelection, AttachmentGraphsDescriptorInstance* descriptor)
{
	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	for (int i = 0; i < descriptor->graphsDescriptor.resourceCount; i++)
	{
		AttachmentResource* resDesc = &descriptor->graphsDescriptor.resources[i];

		AttachmentResourceInstance* currResource = &descriptor->resourceInstances[i];

		ImageUsageFlags usage = 0;

		for (int j = 0; j < descriptor->graphsDescriptor.attachmentGraphsCount; j++)
		{
			AttachmentGraph* graph = &descriptor->graphsDescriptor.graphs[j];

			for (int g = 0; g < graph->passesCount; g++)
			{
				for (int sp = 0; sp < graph->holders[g].subPassesCount; sp++)
				{
					for (int d = 0; d < graph->holders[g].subPasses[sp].attachmentCount; d++)
					{
						AttachmentDescription* desc = &graph->holders[g].subPasses[sp].descs[d];

						if (desc->resourceIndex == i)
						{
							usage |= desc->attachType;

							if (desc->dstLayout == ImageLayout::SHADERREADABLE)
							{
								usage |= ImageUsageFlagBits::SAMPLED;
							}
							else
							{
								usage |= ImageUsageFlagBits::TRANSIENT_ATTACHMENT;
							}
						}
					}
				}
			}
		}

		int sampleCountLo = (resDesc->msaa ? 2 : 1);

		int sampleCountHi = (resDesc->msaa ? (1 << (rhiDevice->container.relatedPhysDeviceInfo->maxMSAALevels)) : 1);

		sampleCountHi = RENDER_MIN(sampleCountHi, MAX_SAMPLE_COUNT);

		currResource->usage = usage;
		currResource->sampLo = sampleCountLo;
		currResource->sampHi = sampleCountHi;
	}

	return 0;
}

AttachmentGraphInstanceIndex RenderInstance::CreateAttachmentGraphInstance(RenderDeviceIndex deviceSelection, AttachmentGraph* graph)
{
	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	int totalAttachmentCount = 0;

	int totalRenderTargetsCreated = 0;

	for (int b = 0; b < graph->passesCount; b++)
	{
		AttachmentRenderPass* currentPassDesc = &graph->holders[b];

		for (int sp = 0; sp < currentPassDesc->subPassesCount; sp++)
		{
			AttachmentRenderSubPass* subPass = &currentPassDesc->subPasses[sp];

			int attachmentCount = subPass->attachmentCount;

			int sampHi = 1;

			for (int c = 0; c < attachmentCount; c++)
			{
				AttachmentDescription* desc = &subPass->descs[c];

				AttachmentResource* resDesc = &graph->descriptor->resources[desc->resourceIndex];

				int sampleCountHi = (resDesc->msaa ? (1 << (rhiDevice->container.relatedPhysDeviceInfo->maxMSAALevels)) : 1);

				sampHi = RENDER_MIN(RENDER_MAX(sampleCountHi, sampHi), MAX_SAMPLE_COUNT);
			}

			int renderPassSampleCount = RENDER_MAX(findMSB(sampHi), 1);

			totalRenderTargetsCreated += renderPassSampleCount;
		}
	}

	bool renderTargetBaseAddress = mainRenderTargets.DoIHaveNFreeElements(totalRenderTargetsCreated);

	if (!renderTargetBaseAddress)
	{
		return {};
	}

	AttachmentGraphInstanceIndex attachmentInstanceIndex = attachmentGraphsInstances.Allocate();

	if (AttachmentGraphInstanceIndex() == attachmentInstanceIndex)
	{
		return {};
	}

	AttachmentGraphInstance* graphInstance = attachmentGraphsInstances.Get(attachmentInstanceIndex);

	CleanInitializeAttachmentGraphsInstance(graphInstance);

	graphInstance->graphLayout = graph;

	graphInstance->deviceIndex = deviceSelection;

	totalRenderTargetsCreated = 0;

	for (int b = 0; b < graph->passesCount; b++)
	{
		AttachmentRenderPass* currentPassDesc = &graph->holders[b];

		graphInstance->passes[b].subPassesCount = currentPassDesc->subPassesCount;

		AttachmentRenderPassInstance* rpInst = &graphInstance->passes[b];

		totalAttachmentCount = 0;

		for (int sp = 0; sp < currentPassDesc->subPassesCount; sp++)
		{
			AttachmentRenderSubPass* subPass = &currentPassDesc->subPasses[sp];

			int attachmentCount = subPass->attachmentCount;

			totalAttachmentCount += attachmentCount;

			int sampLo = 1, sampHi = 1;

			for (int c = 0; c < attachmentCount; c++)
			{
				AttachmentDescription* desc = &subPass->descs[c];

				AttachmentResource* resDesc = &graph->descriptor->resources[desc->resourceIndex];

				int sampleCountLo = (resDesc->msaa ? 2 : 1);

				int sampleCountHi = (resDesc->msaa ? (1 << (rhiDevice->container.relatedPhysDeviceInfo->maxMSAALevels)) : 1);

				sampHi = RENDER_MIN(RENDER_MAX(sampleCountHi, sampHi), MAX_SAMPLE_COUNT);
			}

			int renderPassSampleCount = RENDER_MAX(findMSB(sampHi), 1);

			rpInst->maxSampleCount = renderPassSampleCount;
		}

		rpInst->attachInstCount = totalAttachmentCount;
	}

	return attachmentInstanceIndex;
}

void RenderInstance::WaitOnRender(RenderDeviceIndex deviceSelection)
{
	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	WaitOnDevice(rhiDevice, UINT64_MAX);
}

int RenderInstance::CreateResourceStatusActions(ResourceStatus* status, int numberOfCurrentActions, int numberOfCurrentStages, int numberOfCurrentLayouts)
{
	status->currAction = (BarrierAction*)AllocateFromStorageAllocator(sizeof(BarrierAction) * numberOfCurrentActions);

	if (status->currAction)
	{
		status->currStage = (PipelineStage*)AllocateFromStorageAllocator(sizeof(PipelineStage) * numberOfCurrentStages);

		if (status->currStage)
		{
			status->currentLayout = (ImageLayout*)AllocateFromStorageAllocator(sizeof(ImageLayout) * numberOfCurrentLayouts);

			if (status->currentLayout)
			{
				return 0;
			}
		}
	}

	internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateResourceStatusAction: out of memory for trackings"));
	
	storageAllocator->Free(status->currAction);
	storageAllocator->Free(status->currStage);
	storageAllocator->Free(status->currentLayout);

	status->currAction = nullptr;
	status->currStage = nullptr;
	status->currentLayout = nullptr;

	return -1;
}

void RenderInstance::InitializeResourceStatus(ResourceStatus* status, int numberOfCurrentActions, int numberOfCurrentStages, int numberOfCurrentLayouts, BarrierAction action, PipelineStage stage, ImageLayout imageLayout)
{
	for (int i = 0; i < numberOfCurrentActions; i++)
		status->currAction[i] = action;

	for (int i = 0; i < numberOfCurrentStages; i++)
		status->currStage[i] = stage;

	for (int i = 0; i < numberOfCurrentLayouts; i++)
		status->currentLayout[i] = imageLayout;
}

TextureIndex RenderInstance::CreateAttachmentImage
(
	uint32_t width, uint32_t height, 
	uint32_t arrayLayers, uint32_t mipCount,
	ImageType imageType, int sampleCount, 
	ImageFormat format, ImageUsageFlags usageFlags, 
	DeviceSlabAllocator* attachmentAllocator, ImageLayout initialLayout,
	RenderDeviceIndex devSelection, ImageMemoryIndex imageMemoryPoolIndex, ResourceStatusType resourceType)
{
	RHIDevice* dev = GetDeviceHandle(devSelection);

	TextureIndex textureIndex = textureResourceHandles.Allocate();

	ResourceIndex resourceStatus = resourceStatuses.Allocate();

	if (TextureIndex() == textureIndex || ResourceIndex() == resourceStatus)
	{
		resourceStatuses.Free(resourceStatus);
		textureResourceHandles.Free(textureIndex);
		return {};
	}

	uint32_t totalResourceCount = mipCount * arrayLayers;

	ResourceStatus* status = resourceStatuses.Get(resourceStatus);

	CleanInitializeResourceStatus(status);

	RenderTextureDescription* desc = textureResourceHandles.Get(textureIndex);

	CleanInitializeTextureResourceHandle(desc);
	
	desc->resourceStatusIndex = resourceStatus;

	TextureIndex indexRet(textureIndex);

	int createdResourceStatus = CreateResourceStatusActions(status, totalResourceCount, totalResourceCount, totalResourceCount);

	if (createdResourceStatus < 0)
	{
		DestroyTextureResourceHandle(indexRet);
		return {};
	}

	DriverImageCreationInfo info{};

	info.imageWidth = width;
	info.imageHeight = height;
	info.format = format;
	info.imageType = imageType;
	info.initialLayout = initialLayout;
	info.layerCount = arrayLayers;
	info.mipCount = mipCount;
	info.usageFlags = usageFlags;
	info.sampleCount = sampleCount;
	info.imagePoolHandle = imagePools[imageMemoryPoolIndex].imagePoolHandle;

	int retCode = GetImageMemorySizeAndAlignment(dev, &info);

	if (retCode)
	{
		GetLastDeviceDriverError(dev, STRING_VIEW_FROM_LITERAL("CreateAttachmentImage: GetImageMemorySizeAndAlignment failed"));
		DestroyTextureResourceHandle(indexRet);
		return {};
	}

	int actualMemAddr = attachmentAllocator->Allocate(info.imageSize, info.imageAlignment);

	if (actualMemAddr < 0)
	{
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Create Attachment Image: Allocator Failed"));
		DestroyTextureResourceHandle(indexRet);
		return {};
	}

	info.imageAddress = actualMemAddr;

	EntryHandle imageHandle = CreateDriverImageHandle(dev, &info);

	if (EntryHandle() == imageHandle)
	{
		GetLastDeviceDriverError(dev, STRING_VIEW_FROM_LITERAL("CreateAttachmentImage: CreateImage failed"));
		DestroyTextureResourceHandle(indexRet);
		return {};
	}

	desc->arrayLayers = arrayLayers;
	desc->mipLayers = mipCount;
	desc->imageHeight = height;
	desc->imageWidth = width;
	desc->format = format;
	desc->textureIndex = imageHandle;
	desc->imageType = imageType;
	desc->viewCount = 0;
	desc->deviceIndex = devSelection;

	status->resourceType = resourceType;

	InitializeResourceStatus(status, totalResourceCount, totalResourceCount, totalResourceCount, 0, BEGINNING_OF_PIPE, initialLayout);

	return indexRet;
}

int RenderInstance::CreateAttachmentImageView(TextureIndex textureIndex, uint32_t firstMip, uint32_t mipCount, uint32_t firstArrayLayer, uint32_t arrayLayerCount, ImageViewAspectMask mask, ImageLayout desiredLayout)
{
	TextureViewIndex viewIndex;

	RenderTextureDescription* desc = textureResourceHandles.Get(textureIndex);

	if (!desc)
	{
		return -1;
	}

	if (desc->viewCount == MAX_VIEWS_ATTACHED_TO_TEXTURE)
	{
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Create Attachment View -- Too Many Textures Views"));
		return -1;
	}

	viewIndex =  textureViewsResourceHandles.Allocate();

	if (TextureViewIndex() == viewIndex)
	{
		return -1;
	}

	RHIDevice* dev = GetDeviceHandle(desc->deviceIndex);

	DriverImageViewCreationInfo info{};

	info.firstLayer = firstArrayLayer;
	info.firstMip = firstMip;
	info.layerCount = arrayLayerCount;
	info.mipCount = mipCount;
	info.aspectMask = mask;
	info.format = desc->format;
	info.textureIndex = desc->textureIndex;
	info.imageType = desc->imageType;

	EntryHandle imageViewHandle = CreateDriverImageViewHandle(dev, &info);

	if (EntryHandle() == imageViewHandle)
	{
		GetLastDeviceDriverError(dev, STRING_VIEW_FROM_LITERAL("Create Attachment View -- Image View Created Failed"));
		textureViewsResourceHandles.Free(viewIndex);
		return -1;
	}

	int texViewCount = desc->viewCount++;

	desc->viewIndex[texViewCount] = viewIndex;

	RenderImageViewDescription* imageViewDesc = textureViewsResourceHandles.Get(viewIndex);

	CleanInitializeTextureViewsResourceHandle(imageViewDesc);

	imageViewDesc->firstLayer = firstArrayLayer;
	imageViewDesc->firstMipLevel = firstMip;
	imageViewDesc->layerCount = arrayLayerCount;
	imageViewDesc->mipLevelCount = mipCount;
	imageViewDesc->mask = mask;
	imageViewDesc->viewIndex = imageViewHandle;
	imageViewDesc->desiredLayoutForView = desiredLayout;

	return texViewCount;
}

int RenderInstance::CreateAttachmentImageView(AttachmentGraphInstanceIndex attachmentGraphInstance, int attachmentResourceIndex, uint32_t firstMip, uint32_t mipCount, uint32_t firstArrayLayer, uint32_t arrayLayerCount, ImageViewAspectMask mask, ImageLayout desiredLayout)
{
	AttachmentGraphInstance* graphInstance = attachmentGraphsInstances.Get(attachmentGraphInstance);

	if (!graphInstance)
	{
		return -1;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(graphInstance->deviceIndex);

	AttachmentResourceInstance* resource = &graphInstance->graphResourceInstances[attachmentResourceIndex];

	int imageCount = resource->imageCount;

	int sampleCount = RENDER_MAX(findMSB(resource->sampHi), 1);

	int texViewIndex = -1;

	if (!textureViewsResourceHandles.DoIHaveNFreeElements(sampleCount * imageCount))
	{
		return texViewIndex;
	}

	for (int currSampleCount = 0; currSampleCount < sampleCount; currSampleCount++)
	{
		for (int i = 0; i < imageCount; i++)
		{
			TextureIndex textureHandle = resource->textureIds[currSampleCount][i];

			texViewIndex = CreateAttachmentImageView(textureHandle, firstMip, mipCount, firstArrayLayer, arrayLayerCount, mask, desiredLayout);

			if (texViewIndex < 0)
			{
				internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateAttachmentImageView : creating image view failed"));
				return -1;
			}
		}
	}

	return texViewIndex;
}

int RenderInstance::CreatePerFrameAttachment(AttachmentGraphLayoutIndex graphIndex, int resourceIndex, int imageCount, uint32_t width, uint32_t height, DeviceSlabAllocator* imageAllocator, ImageMemoryIndex imageMemoryPoolIndex)
{
	AttachmentGraphsDescriptorInstance* graphInstance = attachmentGraphs.Get(graphIndex);

	if (!graphInstance)
	{
		return -1;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(graphInstance->deviceIndex);

	AttachmentResourceInstance* resourceInst = &graphInstance->resourceInstances[resourceIndex];

	AttachmentResource* resourceTempl = &graphInstance->graphsDescriptor.resources[resourceIndex];

	int sampHi = resourceInst->sampHi;
	int sampLo = resourceInst->sampLo;

	int sampleCount = RENDER_MAX(findMSB(sampHi), 1);

	int imageWidth = width;
	int imageHeight = height;

	resourceInst->imageCount = imageCount;
	resourceInst->height = imageHeight;
	resourceInst->width = imageWidth;

	ImageUsageFlags usage = resourceInst->usage;

	ImageViewAspectMask mask = 0;

	ImageLayout imageViewLayout = ImageLayout::UNDEFINED;

	if (usage & (ImageUsageFlagBits::DEPTH_ATTACHMENT | ImageUsageFlagBits::STENCIL_ATTACHMENT))
	{
		if (usage & ImageUsageFlagBits::DEPTH_ATTACHMENT)
		{
			mask |= DEPTH_IMAGE_ASPECT;
			imageViewLayout = ImageLayout::DEPTHATTACHMENT;
		}

		if (usage & ImageUsageFlagBits::STENCIL_ATTACHMENT)
		{
			mask |= STENCIL_IMAGE_ASPECT;
			imageViewLayout = ImageLayout::STENCILATTACHMENT;
		}

		if ((usage & (ImageUsageFlagBits::DEPTH_ATTACHMENT | ImageUsageFlagBits::STENCIL_ATTACHMENT)) == (ImageUsageFlagBits::DEPTH_ATTACHMENT | ImageUsageFlagBits::STENCIL_ATTACHMENT))
		{
			imageViewLayout = ImageLayout::DEPTHSTENCILATTACHMENT;
		}
	}
	else
	{
		mask = COLOR_IMAGE_ASPECT;
	}

	int success = 0;

	for (int v = 0; v < sampleCount&&success==0; v++)
	{
		for (int g = 0; g < imageCount; g++)
		{
			TextureIndex textureIndex = resourceInst->textureIds[v][g] = CreateAttachmentImage(imageWidth, imageHeight, 1, 1,
				ImageType::IMAGE_2D, sampLo, resourceTempl->format,
				usage, imageAllocator, ImageLayout::UNDEFINED, graphInstance->deviceIndex, imageMemoryPoolIndex, MANAGED_IMAGE_RESOURCE);

			int viewSuccess = CreateAttachmentImageView(textureIndex, 0, 1, 0, 1, mask, imageViewLayout);

			if (viewSuccess < 0)
			{
				success = -1;
				break;
			}
		}

		sampLo <<= 1;
	}

	return success;
}

int RenderInstance::CreateSwapChainAttachment(AttachmentGraphLayoutIndex graphIndex, int resourceIndex, SwapChainIndex swapChainIndex, DeviceSlabAllocator* imageAllocator, ImageMemoryIndex imageMemoryPoolIndex)
{
	AttachmentGraphsDescriptorInstance* graphInstance = attachmentGraphs.Get(graphIndex);

	if (!graphInstance)
	{
		return -1;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(graphInstance->deviceIndex);

	RenderSwapchainData* swcData = swapChains.Get(swapChainIndex);

	if (!swcData)
	{
		return -1;
	}

	AttachmentResourceInstance* resourceInst = &graphInstance->resourceInstances[resourceIndex];

	AttachmentResource* resourceTempl = &graphInstance->graphsDescriptor.resources[resourceIndex];

	int success = 0;

	int sampHi = resourceInst->sampHi;
	int sampLo = resourceInst->sampLo;

	int sampleCount = RENDER_MAX(findMSB(sampHi), 1);

	int imageWidth = swcData->width;
	int imageHeight = swcData->height;

	int imageCount = swcData->imageCount;

	resourceInst->imageCount = imageCount;
	resourceInst->height = imageHeight;
	resourceInst->width = imageWidth;

	if (resourceTempl->viewType == AttachmentViewType::SWAPCHAIN)
	{
		for (int i = 0; i < swcData->imageCount; i++)
		{
			resourceInst->textureIds[0][i] = swcData->textureIds[i];
		}
	}
	else
	{
		ImageUsageFlags usage = resourceInst->usage;

		ImageViewAspectMask mask = 0;

		ImageLayout imageViewLayout = ImageLayout::UNDEFINED;

		if (usage & (ImageUsageFlagBits::DEPTH_ATTACHMENT | ImageUsageFlagBits::STENCIL_ATTACHMENT))
		{
			if (usage & ImageUsageFlagBits::DEPTH_ATTACHMENT)
			{
				mask |= DEPTH_IMAGE_ASPECT;
				imageViewLayout = ImageLayout::DEPTHATTACHMENT;
			}

			if (usage & ImageUsageFlagBits::STENCIL_ATTACHMENT)
			{
				mask |= STENCIL_IMAGE_ASPECT;
				imageViewLayout = ImageLayout::STENCILATTACHMENT;
			}

			if ((usage & (ImageUsageFlagBits::DEPTH_ATTACHMENT | ImageUsageFlagBits::STENCIL_ATTACHMENT)) == (ImageUsageFlagBits::DEPTH_ATTACHMENT | ImageUsageFlagBits::STENCIL_ATTACHMENT))
			{
				imageViewLayout = ImageLayout::DEPTHSTENCILATTACHMENT;
			}
		}
		else
		{
			mask = COLOR_IMAGE_ASPECT;
		}

		for (int v = 0; v < sampleCount && success == 0; v++)
		{
			for (int g = 0; g < imageCount; g++)
			{
				TextureIndex textureIndex = resourceInst->textureIds[v][g] = CreateAttachmentImage(imageWidth, imageHeight, 1, 1,
					ImageType::IMAGE_2D, sampLo, resourceTempl->format,
					usage, imageAllocator, ImageLayout::UNDEFINED, graphInstance->deviceIndex, imageMemoryPoolIndex, MANAGED_IMAGE_RESOURCE);

				int viewSuccess = CreateAttachmentImageView(textureIndex, 0, 1, 0, 1, mask, imageViewLayout);

				if (viewSuccess < 0)
				{
					success = -1;
					break;
				}
			}

			sampLo <<= 1;
		}
	}

	return success;
}

int RenderInstance::BindResourceToAttachmnent(AttachmentGraphInstanceIndex graphIndex, int renderPassIndex, int resourceIndex, AttachmentClear clear)
{
	AttachmentGraphInstance* graphInstance = attachmentGraphsInstances.Get(graphIndex);

	if (!graphInstance)
	{
		return -1;
	}

	AttachmentRenderPassInstance* currentRenderPass = &graphInstance->passes[renderPassIndex];

	AttachmentInstance* attachInsts = currentRenderPass->attachInst;

	for (int i = 0; i < currentRenderPass->attachInstCount; i++)
	{
		AttachmentInstance* attachDesc = &attachInsts[i];

		if (attachDesc->attachmentResource == resourceIndex)
		{
			attachDesc->clear = clear;
			break;
		}
	}

	return 0;
}

int RenderInstance::CreateFrameBuffer(AttachmentGraphInstanceIndex graphIndex, int renderPassIndex, RenderPassType rpType)
{
	AttachmentGraphInstance* graphInstance = attachmentGraphsInstances.Get(graphIndex);

	if (!graphInstance)
	{
		return -1;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(graphInstance->deviceIndex);

	AttachmentRenderPassInstance* currentRenderPass = &graphInstance->passes[renderPassIndex];

	int attachmentCount = currentRenderPass->attachInstCount;

	EntryHandle* attachmentViews = (EntryHandle*)cacheAllocator->Allocate(sizeof(EntryHandle) * attachmentCount);

	currentRenderPass->rpType = rpType;
	
	int success = 0;

	AttachmentInstance* attachInsts = currentRenderPass->attachInst;

	int imageCount = graphInstance->graphResourceInstances[attachInsts[0].attachmentResource].imageCount;

	int width = graphInstance->graphResourceInstances[attachInsts[0].attachmentResource].width;

	int height = graphInstance->graphResourceInstances[attachInsts[0].attachmentResource].height;

	for (int sampleCount = 0; sampleCount < currentRenderPass->maxSampleCount; sampleCount++)
	{
		DriverRenderTargetIndex rtIndex = currentRenderPass->baseRenderTarget[sampleCount];

		OldStyleRenderPassIndex rpIndex = currentRenderPass->baseRenderPass[sampleCount];

		if (DriverRenderTargetIndex() == rtIndex)
		{
			rtIndex = mainRenderTargets.Allocate();
			currentRenderPass->baseRenderTarget[sampleCount] = rtIndex;
			RenderTargetInfo* lrtInfo = mainRenderTargets.Get(rtIndex);
			CleanInitializeRenderTargetInfo(lrtInfo);
		}

		RenderTargetInfo* rtInfo = mainRenderTargets.Get(rtIndex);

		RenderOldStyleVulkanRenderPassInfo* rpInfo = renderPasses.Get(rpIndex);

		if (EntryHandle() != rtInfo->driverRenderTargetInfo)
		{
			DestroyDriverMainRenderTarget(rhiDevice, rtInfo->driverRenderTargetInfo);
		}

		rtInfo->driverRenderTargetInfo = CreateDriverRenderTarget(rhiDevice, rpInfo->renderPassHandle, imageCount, width, height, 0, 0);

		rtInfo->deviceIndex = graphInstance->deviceIndex;

		for (int d = 0; d < imageCount; d++)
		{
			for (int e = 0; e < attachmentCount; e++)
			{
				AttachmentInstance* attachInst = &attachInsts[e];

				AttachmentResourceInstance* resourceInst = &graphInstance->graphResourceInstances[attachInst->attachmentResource];

				int sampleIndex = sampleCount;

				if (resourceInst->sampHi == 1)
				{
					sampleIndex = 0;
				}

				TextureIndex textureIndex = resourceInst->textureIds[sampleIndex][d];

				RenderTextureDescription* texDesc = textureResourceHandles.Get(textureIndex);

				RenderImageViewDescription* imageViewDesc = textureViewsResourceHandles.Get(texDesc->viewIndex[0]);

				attachmentViews[e] = imageViewDesc->viewIndex;
			}
			
			CreateDriverRenderTargetFrameBuffer(
				rhiDevice,
				rtInfo->driverRenderTargetInfo,
				attachmentViews,
				attachmentCount,
				d,
				width, height
			);
		}
	}

	return success;
}

RenderShaderGraphIndex RenderInstance::CreateShaderGraphInstance(RenderDeviceIndex deviceSelection, StringView shaderGraphLayout)
{
	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	int totalDetailSize = 0;

	ShaderDetails cachedDetails[5];

	int success = 0;

	int createdShaderGraph = 0;

	int detailsSize = 0;

	RenderShaderGraphIndex shaderGraphIndex = shaderGraphs.shaderGraphPtrs.Allocate();

	if (RenderShaderGraphIndex() == shaderGraphIndex)
	{
		return shaderGraphIndex;
	}

	ShaderGraph* graph = shaderGraphs.shaderGraphPtrs.Get(shaderGraphIndex);

	CleanInitializeShaderGraph(graph);

	int sgCode = CreateShaderGraph
	(
		shaderGraphLayout,
		cacheAllocator,
		graph,
		cachedDetails,
		&detailsSize, 
		internalRendererLogger
	);

	success = -1;

	if (!sgCode)
	{
		graph->deviceIndex = deviceSelection;

		sgCode = CreateShaderResourceMap(rhiDevice, graph);

		if (!sgCode)
		{
			success = 0;

			totalDetailSize += detailsSize;

			for (int i = 0; i < detailsSize; i++)
			{
				ShaderMap* map = &graph->shaderMaps[i];

				int detailsIndex = shaderGraphs.shaderDetails.Allocate();

				map->shaderReference = detailsIndex;

				memcpy(shaderGraphs.shaderDetails.Get(detailsIndex), &cachedDetails[i], sizeof(ShaderDetails));
			}

			int mapCount = graph->shaderMapCount;

			for (int j = 0; j < mapCount; j++)
			{
				ShaderMap* map = &graph->shaderMaps[j];

				ShaderDetails* details = shaderGraphs.shaderDetails.Get(map->shaderReference);

				char* str = details->glslShaderName;

				int shaderNameLength = details->glslShaderNameSize;

				char* shaderData;

				OSFileHandle handle;

				int shaderLength = 0;

				char* stringBuffer = (char*)cacheAllocator->Allocate(shaderNameLength + 4);

				memcpy(stringBuffer, str, shaderNameLength);

				memcpy(stringBuffer + (shaderNameLength - 1), ".spv", 5);

				StringView nameView{ stringBuffer, shaderNameLength + 3 };

				int64_t fileRet = 0;

				if (OSFileExist(nameView.stringData, nameView.charCount, OSFileFlagsTypes::READ))
				{
					nameView.charCount -= 4;
				}

				fileRet = OSOpenFile(nameView.stringData, nameView.charCount, READ, &handle);

				if (!fileRet)
				{
					shaderLength = handle.fileLength;

					shaderData = (char*)cacheAllocator->CAllocate(shaderLength + 1);

					fileRet = OSReadFile(&handle, shaderLength, shaderData);

					if (fileRet > 0)
					{
						if (shaderData[shaderLength - 1] != '\0')
						{
							shaderData[shaderLength] = '\0';
							shaderLength++;
						}

						OSCloseFile(&handle);

						EntryHandle shaderHandle = details->shaderHandle = CreateShaderCode(rhiDevice, shaderData, shaderLength, map->type);

						if (EntryHandle() != shaderHandle)
						{
							continue;
						}

						GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("CreateShaderGraph : Shader Creation Failed"));

						success = -1;
					}
				}

				if (!success)
				{
					internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateShaderGraph : File Handling"));
					internalRendererLogger->AddLogMessage(LOGERROR, nameView);
				}

				success = -1;
				break;
			}
		}
	}	

	if (success)
	{
		DestroyShaderGraph(shaderGraphIndex);
		return {};
	}

	return shaderGraphIndex;
}

GeneratedPipelineInstanceIndex RenderInstance::CreateGraphicRenderStateObject(
	RenderShaderGraphIndex shaderGraphIndex, GenericRenderPipelineInfoIndex pipelineDescriptionIndex,
	AttachmentGraphInstanceIndex* frameGraphAttachments, int* perFrameRenderPassSelection, 
	int* perFramePerRenderPassSubPassSelection, int frameGraphCount
)
{
	GeneratedPipelineInstanceIndex pipelineInstIndex{};

	ShaderGraph* graph = shaderGraphs.shaderGraphPtrs.Get(shaderGraphIndex);

	if (!graph)
	{
		return pipelineInstIndex;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(graph->deviceIndex);

	ShaderMap* map = &graph->shaderMaps[0];

	if (map->type != COMPUTESHADERSTAGE)
	{
		uint32_t pipelineVariationsCounter = 0;

		uint32_t totalPiplineVariations = 0;

		int success = 0;

		pipelineInstIndex = graphPipelineDescriptions.Allocate();

		if (GeneratedPipelineInstanceIndex() != pipelineInstIndex)
		{
			GraphPipelineDescription* desc = graphPipelineDescriptions.Get(pipelineInstIndex);

			CleanInitializeGraphPipeline(desc);

			PipelineInstanceData* instData = &desc->instanceData;

			instData->frameGraphCount = frameGraphCount;

			for (int i = 0; i < frameGraphCount; i++)
			{
				totalPiplineVariations += attachmentGraphsInstances[frameGraphAttachments[i]].passes[perFrameRenderPassSelection[i]].maxSampleCount;
				instData->frameGraphIndices[i] = frameGraphAttachments[i];
				instData->frameGraphRenderPasses[i] = perFrameRenderPassSelection[i];
				instData->frameGraphRenderPassesSubPasses[i] = perFramePerRenderPassSubPassSelection[i];
			}

			int shaderCount = graph->shaderMapCount;
			int layoutCount = graph->resourceSetCount;
			uint32_t templateCount = graph->resourceCount;
			uint32_t pushRangeCount = 0;

			EntryHandle* layoutHandles = (EntryHandle*)cacheAllocator->Allocate(sizeof(EntryHandle) * layoutCount);
			EntryHandle* shaderHandles = (EntryHandle*)cacheAllocator->Allocate(sizeof(EntryHandle) * shaderCount);

			for (int i = 0; i < shaderCount; i++)
			{
				ShaderMap* map = &graph->shaderMaps[i];
				shaderHandles[i] = shaderGraphs.shaderDetails.Get(map->shaderReference)->shaderHandle;
			}

			for (int i = 0; i < layoutCount; i++)
			{
				ShaderResourceSetTemplate* resourceSet = &graph->shaderResourceSetTemplates[i];
				layoutHandles[i] = shaderResourceTemplates[resourceSet->vulkanDescLayout].resourceTemplateInstanceHandle;
				pushRangeCount += resourceSet->constantStageCount;
			}

			EntryHandle renderPassHandles[MAX_SAMPLE_COUNT_LEVEL];

			GenericPipelineStateInfo* info = pipelineInfos.Get(pipelineDescriptionIndex);

			GraphicsPipelineCreationInfo argInfo{};

			argInfo.layoutCount = layoutCount;
			argInfo.shaderCount = shaderCount;
			argInfo.templateCount = templateCount;
			argInfo.constantRangeCount = pushRangeCount;
			argInfo.layoutHandles = layoutHandles;
			argInfo.shaderHandles = shaderHandles;
			argInfo.templates = graph->shaderResources;
			argInfo.stateInfo = info;
			argInfo.renderPasses = renderPassHandles;
			argInfo.tempAllocator = cacheAllocator;

			EntryHandle* pipelineHandles = &desc->pipelineIndices[0];

			instData->pipelineCount = 0;

			desc->instanceData.deviceIndex = graph->deviceIndex;

			for (int i = 0; i < frameGraphCount; i++)
			{
				instData->frameGraphPipelineIndices[i] = pipelineVariationsCounter;

				AttachmentGraphInstance* inst = attachmentGraphsInstances.Get(frameGraphAttachments[i]);

				argInfo.renderPassMaxSampleCount = inst->passes[perFrameRenderPassSelection[i]].maxSampleCount;

				for (int j = 0; j < argInfo.renderPassMaxSampleCount; j++)
				{
					argInfo.renderPasses[j] = renderPasses[inst->passes[perFrameRenderPassSelection[i]].baseRenderPass[j]].renderPassHandle;
				}

				argInfo.subPassIndex = perFramePerRenderPassSubPassSelection[i];

				int count = CreateDriverGraphicsPipeline(
					rhiDevice,
					&argInfo,
					pipelineHandles, pipelineVariationsCounter
				);

				if (count <= 0)
				{
					GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("CreateGraphicsPipeline : CreatedGraphicsPipeline failed"));
					success = -1;
					break;
				}

				pipelineVariationsCounter += count;

				instData->pipelineCount += count;
			}

			if (success)
			{
				DestroyGraphPipelineDescription(pipelineInstIndex);

				return {};
			}
		}
	}
	else
	{
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateGraphicRenderStateObject : Passed Compute Shader Graph"));
	}

	return pipelineInstIndex;
}

GeneratedPipelineInstanceIndex RenderInstance::CreateComputePipelineStateObject(RenderShaderGraphIndex shaderGraphIndex)
{
	GeneratedPipelineInstanceIndex pipelineInstIndex;

	ShaderGraph* graph = shaderGraphs.shaderGraphPtrs.Get(shaderGraphIndex);

	if (!graph)
	{
		return pipelineInstIndex;
	}
	
	RHIDevice* device = GetDeviceHandle(graph->deviceIndex);

	ShaderMap* map = &graph->shaderMaps[0];
	
	if (map->type == COMPUTESHADERSTAGE)
	{
		pipelineInstIndex = graphPipelineDescriptions.Allocate();

		if (GeneratedPipelineInstanceIndex() != pipelineInstIndex)
		{
			GraphPipelineDescription* desc = graphPipelineDescriptions.Get(pipelineInstIndex);

			CleanInitializeGraphPipeline(desc);

			int pushRangeSize = 0;

			for (int a = 0; a < graph->resourceSetCount; a++)
			{
				ShaderResourceSetTemplate* setLayout = &graph->shaderResourceSetTemplates[a];

				pushRangeSize += setLayout->constantStageCount;
			}

			uint32_t* pushConstantSize = (uint32_t*)cacheAllocator->CAllocate(sizeof(uint32_t) * pushRangeSize);

			for (int g = 0; g < graph->resourceCount; g++)
			{
				ShaderResourceTemplate* resource = &graph->shaderResources[g];

				if (resource->type == ShaderResourceType::CONSTANT_BUFFER)
				{
					int pushRangeIndex = resource->rangeIndex;

					pushConstantSize[pushRangeIndex] += resource->size;
				}
			}

			EntryHandle* layoutHandles = (EntryHandle*)cacheAllocator->Allocate(sizeof(EntryHandle) * (graph->resourceSetCount));

			for (int i = 0; i < graph->resourceSetCount; i++)
			{
				ShaderResourceSetTemplate* resourceSet = &graph->shaderResourceSetTemplates[i];

				layoutHandles[i] = shaderResourceTemplates[resourceSet->vulkanDescLayout].resourceTemplateInstanceHandle;
			}

			ComputePipelineCreationInfo argInfo{};

			argInfo.layouts = layoutHandles;
			argInfo.layoutsCount = graph->resourceSetCount;
			argInfo.pushRangeCount = pushRangeSize;
			argInfo.pushRangeSize = pushConstantSize;
			argInfo.shaderHandle = shaderGraphs.shaderDetails.Get(map->shaderReference)->shaderHandle;

			EntryHandle pipelineID = CreateDriverComputePipeline(device, &argInfo);

			if (EntryHandle() == pipelineID)
			{
				DestroyGraphPipelineDescription(pipelineInstIndex);
				return {};
			}

			desc->pipelineIndices[0] = pipelineID;

			desc->instanceData.pipelineCount = 1;

			desc->instanceData.deviceIndex = graph->deviceIndex;
		}
	}
	else
	{
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateComputeStateObject : Passed Render Shader Graph"));
	}

	return pipelineInstIndex;
}

GenericRenderPipelineInfoIndex RenderInstance::CreateGenericRenderPipelineDescription(StringView pipelineDescriptionFileName)
{
	GenericRenderPipelineInfoIndex infoIndex;

	infoIndex = pipelineInfos.Allocate();

	if (GenericRenderPipelineInfoIndex() != infoIndex)
	{
		GenericPipelineStateInfo* stateInfo = pipelineInfos.Get(infoIndex);

		CleanInitializePipelineInfo(stateInfo);

		int fileRet = CreatePipelineDescription(pipelineDescriptionFileName, stateInfo, cacheAllocator, internalRendererLogger);

		if (fileRet)
		{
			DestroyPipelineInfo(infoIndex);
			return GenericRenderPipelineInfoIndex();
		}
	}
	
	return infoIndex;
}

int RenderInstance::CreateShaderResourceMap(RHIDevice* device, ShaderGraph* graph)
{
	int setCount = graph->resourceSetCount;

	int resourceCount = graph->resourceCount;

	ShaderResourceTemplate* resources = graph->shaderResources;

	int descriptorLayoutEnough = shaderResourceTemplates.DoIHaveNFreeElements(setCount);

	if (!descriptorLayoutEnough)
	{
		return -1;
	}

	int success = 0;

	for (int i = 0; i < setCount; i++)
	{
		ShaderResourceSetTemplateCreator creator{};

		creator.bindingCount = graph->shaderResourceSetTemplates[i].bindingCount;

		for (int j = 0; j < resourceCount; j++)
		{
			ShaderResourceTemplate* resource = &resources[j];

			if (resource->set != i) continue;

			if (resource->type == ShaderResourceType::CONSTANT_BUFFER) continue;

			int bindingIndex = resource->binding;

			int arrayCount = resource->arrayCount;

			ShaderResourceAction action = resource->action;

			ShaderResourceType resourceType = resource->type;

			ShaderStageType stageType = resource->stages;

			creator.info[bindingIndex].action = action;
			creator.info[bindingIndex].arrayCount = arrayCount;
			creator.info[bindingIndex].stageType = stageType;
			creator.info[bindingIndex].action = action;
			creator.info[bindingIndex].resourceType = resourceType;
		}

		ShaderResourceSetTemplate* set = &graph->shaderResourceSetTemplates[i];

		ShaderResourceTemplateInstanceIndex currDescriptorLayout = shaderResourceTemplates.Allocate();

		RenderShaderResourceTemplateInfo* info = shaderResourceTemplates.Get(currDescriptorLayout);

		CleanInitializeShaderTemplateInfo(info);

		EntryHandle descHandle = CreateDriverShaderResourceLayout(device, &creator);

		if (EntryHandle() == descHandle)
		{
			GetLastDeviceDriverError(device, STRING_VIEW_FROM_LITERAL("CreateShaderResourceMap: layout creation failed"));

			success = -1;

			break;
		}

		info->resourceTemplateInstanceHandle = descHandle;

		info->deviceIndex = graph->deviceIndex;

		set->vulkanDescLayout = currDescriptorLayout;
	}

	return success;
}

void RenderInstance::UploadHostTransfers(CommandRecorder* recorder)
{
	uint32_t memCount = driverHostMemoryUpdater.linkCount;

	if (!memCount) return;

	BufferMemoryTransferRegion region;
	int link = driverHostMemoryUpdater.linkHead;
	int* linkprev = &driverHostMemoryUpdater.linkHead;
	
	EntryHandle previousBuffer = EntryHandle();
	size_t previousMin = 0;
	size_t previousMax = 0;
	size_t batchCounter = 0;

	void** batchAddresses = (void**)cacheAllocator->Allocate(sizeof(void*) * memCount);
	size_t* batchSizes = (size_t*)cacheAllocator->Allocate(sizeof(size_t) * memCount);
	size_t* batchOffsets = (size_t*)cacheAllocator->Allocate(sizeof(size_t) * memCount);

	while (link >= 0)
	{
		link = driverHostMemoryUpdater.PopLink(&region, link, &linkprev);

		size_t intSize = region.size;

		size_t rsize = 0, intOffset = 0;

		RenderAllocation* alloc = allocations.Get(region.allocationIndex);

		GetAllocationDetails(alloc, &rsize, &intOffset, nullptr, recorder->device->container.currentFrame);

		intOffset += region.allocoffset;
		
		EntryHandle index = bufferHandles[alloc->memIndex].bufferHandle;

		void* data = region.data;

		if (index != previousBuffer)
		{
			if (EntryHandle() != previousBuffer)
			{
				void* hostBufferMapped;
				int mappedHostRet = GetDriverMemoryMappedPointer(recorder->device, index, 0, previousMin + (previousMax - previousMin), &hostBufferMapped);

				if (!mappedHostRet)
				{
					char* memPtr = (char*)hostBufferMapped;
					for (size_t batchIter = 0; batchIter < batchCounter; batchIter++)
					{
						memcpy(memPtr + batchOffsets[batchIter], batchAddresses[batchIter], batchSizes[batchIter]);
					}

					UnmapDriverMemoryMappedPointer(recorder->device, index);
				}
				else
				{
					internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot map pointer of host buffer for host transfers"));
				}
			}

			previousBuffer = index;
			batchCounter = 0;
			previousMin = 0;
			previousMax = 0;
		}

		batchAddresses[batchCounter] = data;
		batchOffsets[batchCounter] = intOffset;
		batchSizes[batchCounter] = intSize;

		batchCounter++;

		previousMin = RENDER_MIN(intOffset, previousMin);
		previousMax = RENDER_MAX(intOffset + intSize, previousMax);
	}

	void* hostBufferMapped;
	int mappedHostRet = GetDriverMemoryMappedPointer(recorder->device, previousBuffer, 0, previousMin + (previousMax - previousMin) , &hostBufferMapped);

	if (!mappedHostRet)
	{
		char* memPtr = (char*)hostBufferMapped;
		for (size_t batchIter = 0; batchIter < batchCounter; batchIter++)
		{
			memcpy(memPtr + batchOffsets[batchIter], batchAddresses[batchIter], batchSizes[batchIter]);
		}

		UnmapDriverMemoryMappedPointer(recorder->device, previousBuffer);
	}
	else
	{
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot map pointer of host buffer for host transfers"));
	}
}

void RenderInstance::UploadDescriptorsUpdates(CommandRecorder* recorder)
{
	uint32_t memCount = descriptorUpdatePool.linkCount;

	if (!memCount) return;

	int link = descriptorUpdatePool.linkHead;
	int* linkprev = &descriptorUpdatePool.linkHead;
	ShaderResourceUpdate region;

	EntryHandle previousBuffer = EntryHandle();

	ShaderResourceSetInstanceCreator* creator = (ShaderResourceSetInstanceCreator*)AllocateFromStorageAllocator(sizeof(ShaderResourceSetInstanceCreator));

	if (!creator) return;

	creator->updateCount = 0;

	ShaderResourceSet* set = nullptr;

	uint32_t framesInFlight = recorder->device->container.maxFramesInFlight;

	while (link >= 0)
	{
		link = descriptorUpdatePool.PopLink(&region, link, &linkprev);

		ShaderResourceManager* manager = descriptorManagers.Get(region.descriptorManagerIndex);

		ShaderResourceDescriptorSetInfo* info = manager->descriptorSetHandles.Get(region.descriptorSet);

		EntryHandle index = info->descriptorSetHandles;

		void* data = region.data;

		if (index != previousBuffer)
		{
			if (EntryHandle() != previousBuffer)
			{
				UpdateDriverShaderResourceSet(recorder->device, creator, previousBuffer);
			}

			creator->updateCount = 0;
			
			previousBuffer = index;

			set = &info->shaderResourceSetInfo;
		}

		switch (region.type)
		{
		case ShaderResourceType::SAMPLERSTATE:
		{
			DeviceHandleArrayUpdate* update = (DeviceHandleArrayUpdate*)region.data;

			ShaderResourceSampler* samplerHeader = (ShaderResourceSampler*)&set->resourceBindings[region.bindingIndex].resourceArray.samplers;

			SamplerIndex* samplerHandlesFromUpdate = (SamplerIndex*)update->resourceHandles;

			for (int iter = 0; iter < update->resourceCount; iter++)
			{
				EntryHandle handle = samplerResourceHandles[samplerHandlesFromUpdate[iter]];

				if (EntryHandle() == handle)
				{
					internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Sampler State Update : Invalid sampler handle"));
					continue;
				}

				int currentUpdateIndex = creator->updateCount++;

				creator->info[currentUpdateIndex].destArraySlot = update->resourceDstBegin + iter;
				creator->info[currentUpdateIndex].descriptorCopies = 1;
				creator->info[currentUpdateIndex].bindingIndex = region.bindingIndex;
				creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = recorder->device->container.currentFrame;
				creator->info[currentUpdateIndex].resourceType = region.type;
				creator->info[currentUpdateIndex].driverResourceHandle[0] = handle;

				if (region.copyCount == (framesInFlight))
				{
					samplerHeader->samplerHandles[iter + update->resourceDstBegin] = samplerHandlesFromUpdate[iter];
					samplerHeader->samplerCount = RENDER_MAX(samplerHeader->samplerCount, (iter + update->resourceDstBegin) + 1);
				}
			}
			break;
		}
		case ShaderResourceType::IMAGE2D:
		{
			DeviceHandleArrayUpdate* update = (DeviceHandleArrayUpdate*)region.data;

			ShaderResourceImage* imageResource = &set->resourceBindings[region.bindingIndex].resourceArray.images;

			DeviceHandleArrayUpdateTextureView* texViews = (DeviceHandleArrayUpdateTextureView*)update->resourceHandles;

			for (int iter = 0; iter < update->resourceCount; iter++)
			{
				RenderTextureDescription* desc = textureResourceHandles.Get(texViews[iter].imageHandle);

				if (!desc) 
				{
					internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Image 2D Update : Invalid image handler"));
					continue;
				}

				RenderImageViewDescription* imageViewDesc = textureViewsResourceHandles.Get(desc->viewIndex[texViews[iter].viewIndex]);

				if (!imageViewDesc) 
				{
					internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Image 2D Update : Invalid image view handler"));
					continue;
				}

				int currentUpdateIndex = creator->updateCount++;

				creator->info[currentUpdateIndex].destArraySlot = update->resourceDstBegin + iter;
				creator->info[currentUpdateIndex].descriptorCopies = 1;
				creator->info[currentUpdateIndex].bindingIndex = region.bindingIndex;
				creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = recorder->device->container.currentFrame;
				creator->info[currentUpdateIndex].resourceType = region.type;
				creator->info[currentUpdateIndex].destinationLayout = imageViewDesc->desiredLayoutForView;
				creator->info[currentUpdateIndex].driverResourceHandle[0] = imageViewDesc->viewIndex;

				if (region.copyCount == (framesInFlight))
				{
					imageResource->textureDetails[iter + update->resourceDstBegin].textureHandle = texViews[iter].imageHandle;
					imageResource->textureDetails[iter + update->resourceDstBegin].viewIndex = texViews[iter].viewIndex;
					imageResource->textureCount = RENDER_MAX(imageResource->textureCount, (iter + update->resourceDstBegin) + 1);
				}
			}
			break;
		}
		case ShaderResourceType::SAMPLER3D:
		case ShaderResourceType::SAMPLER2D:
		case ShaderResourceType::SAMPLERCUBE:
		{
			DeviceHandleArrayUpdate* update = (DeviceHandleArrayUpdate*)region.data;

			ShaderResourceCombinedImage* imageResource = &set->resourceBindings[region.bindingIndex].resourceArray.combinedImages;

			DeviceHandleArrayUpdateTextureViewSampler* texViews = (DeviceHandleArrayUpdateTextureViewSampler*)update->resourceHandles;

			for (int iter = 0; iter < update->resourceCount; iter++)
			{
				RenderTextureDescription* desc = textureResourceHandles.Get(texViews[iter].imageHandle);

				if (!desc)
				{
					internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Combined Sampler Update : Invalid image handler"));
					continue;
				}

				RenderImageViewDescription* imageViewDesc = textureViewsResourceHandles.Get(desc->viewIndex[texViews[iter].viewIndex]);

				if (!imageViewDesc)
				{
					internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Combined Sampler Update: Invalid image view handler"));
					continue;
				}

				EntryHandle* samplerHandle = samplerResourceHandles.Get(texViews[iter].samplerHandle);

				if (!samplerHandle)
				{
					internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Combined Sampler Update : Invalid sampler handle"));
					continue;
				}

				int currentUpdateIndex = creator->updateCount++;

				creator->info[currentUpdateIndex].destArraySlot = update->resourceDstBegin + iter;
				creator->info[currentUpdateIndex].descriptorCopies = 1;
				creator->info[currentUpdateIndex].bindingIndex = region.bindingIndex;
				creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = recorder->device->container.currentFrame;
				creator->info[currentUpdateIndex].resourceType = region.type;
				creator->info[currentUpdateIndex].destinationLayout = imageViewDesc->desiredLayoutForView;
				creator->info[currentUpdateIndex].driverResourceHandle[0] = imageViewDesc->viewIndex;
				creator->info[currentUpdateIndex].driverResourceHandle[1] = *samplerHandle;

				if (region.copyCount == (framesInFlight))
				{
					imageResource->textureDetails[iter + update->resourceDstBegin].textureHandle = texViews[iter].imageHandle;
					imageResource->textureDetails[iter + update->resourceDstBegin].viewIndex = texViews[iter].viewIndex;
					imageResource->textureDetails[iter + update->resourceDstBegin].samplerHandle = texViews[iter].samplerHandle;
					imageResource->textureCount = RENDER_MAX(imageResource->textureCount, (iter + update->resourceDstBegin) + 1);
				}
			}
			break;
		}
		case ShaderResourceType::STORAGE_BUFFER:
		{
			BufferArrayUpdate* update = (BufferArrayUpdate*)region.data;

			ShaderResourceBuffer* bufferResource = (ShaderResourceBuffer*)&set->resourceBindings[region.bindingIndex].resourceArray.buffers;
	
			int arrayCount = update->allocationCount;
			int firstBuffer = update->resourceDstBegin;

			for (int j = 0; j < arrayCount; j++)
			{
				RenderAllocation* alloc = allocations.Get(update->allocationIndices[j]);

				if (!alloc) 
				{
					internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Storage Update: Invalid Buffer handle"));
					continue;
				}

				int currentUpdateIndex = creator->updateCount++;

				creator->info[currentUpdateIndex].destArraySlot = firstBuffer + j;
				creator->info[currentUpdateIndex].descriptorCopies = 1;
				creator->info[currentUpdateIndex].bindingIndex = region.bindingIndex;
				creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = recorder->device->container.currentFrame;
				creator->info[currentUpdateIndex].resourceType = region.type;
				creator->info[currentUpdateIndex].driverResourceHandle[0] = bufferHandles[alloc->memIndex].bufferHandle;
				creator->info[currentUpdateIndex].allocOffset = alloc->offset;

				if (alloc->allocType == AllocationType::PERFRAME)
				{
					creator->info[currentUpdateIndex].allocSize = alloc->deviceAllocSize / framesInFlight;
					creator->info[currentUpdateIndex].allocCopies = framesInFlight;
				}
				else
				{
					creator->info[currentUpdateIndex].allocSize = alloc->deviceAllocSize;
					creator->info[currentUpdateIndex].allocCopies = 1;
				}

				if (region.copyCount == (framesInFlight))
				{
					bufferResource->allocationIndex[j + update->resourceDstBegin] = update->allocationIndices[j];
					bufferResource->bufferCount = RENDER_MAX(bufferResource->bufferCount, (j + update->resourceDstBegin) + 1);
				}
			}
			break;
		}
		case ShaderResourceType::UNIFORM_BUFFER:
		{
			BufferArrayUpdate* update = (BufferArrayUpdate*)region.data;
			
			ShaderResourceBuffer* bufferResource = (ShaderResourceBuffer*)&set->resourceBindings[region.bindingIndex].resourceArray.buffers;

			int arrayCount = update->allocationCount;
			int firstBuffer = update->resourceDstBegin;

			for (int j = 0; j < arrayCount; j++)
			{
				RenderAllocation* alloc = allocations.Get(update->allocationIndices[j]);

				if (!alloc)
				{
					internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Uniform Update: Invalid Buffer handle"));
					continue;
				}

				int currentUpdateIndex = creator->updateCount++;

				creator->info[currentUpdateIndex].destArraySlot = firstBuffer + j;
				creator->info[currentUpdateIndex].descriptorCopies = 1;
				creator->info[currentUpdateIndex].bindingIndex = region.bindingIndex;
				creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = recorder->device->container.currentFrame;
				creator->info[currentUpdateIndex].resourceType = region.type;
				creator->info[currentUpdateIndex].driverResourceHandle[0] = bufferHandles[alloc->memIndex].bufferHandle;
				creator->info[currentUpdateIndex].allocOffset = alloc->offset;

				if (alloc->allocType == AllocationType::PERFRAME)
				{
					creator->info[currentUpdateIndex].allocSize = alloc->deviceAllocSize / framesInFlight;
					creator->info[currentUpdateIndex].allocCopies = framesInFlight;
				}
				else
				{
					creator->info[currentUpdateIndex].allocSize = alloc->deviceAllocSize;
					creator->info[currentUpdateIndex].allocCopies = 1;
				}
			
				if (region.copyCount == (framesInFlight))
				{
					bufferResource->allocationIndex[j + update->resourceDstBegin] = update->allocationIndices[j];
					bufferResource->bufferCount = RENDER_MAX(bufferResource->bufferCount, (j + update->resourceDstBegin) + 1);
				}
			}
			break;
		}
		case ShaderResourceType::BUFFER_VIEW:
		{
			BufferArrayUpdate* update = (BufferArrayUpdate*)region.data;
			
			ShaderResourceBuffer* bufferResource = (ShaderResourceBuffer*)&set->resourceBindings[region.bindingIndex].resourceArray.views;

			int arrayCount = update->allocationCount;
			int firstBuffer = update->resourceDstBegin;

			for (int j = 0; j < arrayCount; j++)
			{
				RenderAllocation* alloc = allocations.Get(update->allocationIndices[j]);

				if (!alloc)
				{
					internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Buffer View Update: Invalid Buffer handle"));
					continue;
				}

				ShaderResourceHeader* resource = (ShaderResourceHeader*)&set->resourceBindings[region.bindingIndex];

				int frameCount = (alloc->allocType == AllocationType::PERFRAME) ? framesInFlight : 1;

				int currentUpdateIndex = creator->updateCount++;

				creator->info[currentUpdateIndex].destArraySlot = firstBuffer + j;
				creator->info[currentUpdateIndex].descriptorCopies = 1;
				creator->info[currentUpdateIndex].bindingIndex = region.bindingIndex;
				creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = recorder->device->container.currentFrame;
				creator->info[currentUpdateIndex].resourceType = region.type;
				creator->info[currentUpdateIndex].action = resource->action;
				creator->info[currentUpdateIndex].driverResourceHandle[0] = alloc->viewIndex;
				creator->info[currentUpdateIndex].allocCopies = frameCount;
				
				if (region.copyCount == (framesInFlight))
				{
					bufferResource->allocationIndex[j + update->resourceDstBegin] = update->allocationIndices[j];
					bufferResource->bufferCount = RENDER_MAX(bufferResource->bufferCount, (j + update->resourceDstBegin) + 1);
				}
			}
			break;
		}
		}
	}

	UpdateDriverShaderResourceSet(recorder->device, creator, previousBuffer);

	FreeFromStorageAllocator(creator);
}

void RenderInstance::UploadImageMemoryTransfers(CommandRecorder* recorder)
{
	uint32_t memCount = imageMemoryUpdateManager.linkCount;

	if (!memCount) return;

	int link = imageMemoryUpdateManager.linkHead;

	DeviceSlabAllocator* stagingAlloc = &recorder->device->container.stagingBufferAllocators[recorder->device->container.currentFrame];

	TextureMemoryRegion* regions = (TextureMemoryRegion*)cacheAllocator->Allocate(sizeof(TextureMemoryRegion) * memCount, alignof(TextureMemoryRegion));

	int regionCount = 0;

	while (link >= 0)
	{
		link = imageMemoryUpdateManager.PopLink(&regions[regionCount++], link, nullptr);
	}

	for (int i = 0; i < regionCount; i++)
	{
		TextureMemoryRegion* region = &regions[i];

		RenderTextureDescription* desc = textureResourceHandles.Get(region->textureIndex);

		EntryHandle handle = desc->textureIndex;

		ResourceIndex resourceIndex = textureResourceHandles[region->textureIndex].resourceStatusIndex;

		ResourceStatus* resourceStatus = resourceStatuses.Get(resourceIndex);

		PipelineHandleIndex fakeIndex = PipelineHandleIndex();

		TransitionImageLayout(handle, region->mipStart, region->mipLevels,
			desc->mipLayers, region->layerStart, region->layerCount,
			region->transferMask, ImageLayout::TRANSFER_DEST_OPTIMAL,
			resourceStatus, TRANSFER_BARRIER, TRANSFER_WRITE_DATA_RESOURCE, recorder->accumulator, fakeIndex);
	}

	MakeAndBindDriverAccumulatedBarriers(recorder);

	void* stagingDataBuffer; 

	int mappedRet = GetDriverMemoryMappedPointer(recorder->device,
		recorder->device->container.stagingBuffers[recorder->device->container.currentFrame],
		0, stagingAlloc->dataSize, &stagingDataBuffer);

	if (mappedRet)
	{
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot mapped staging buffer pointer in image memory transfer"));
	}

	char* memPtr = (char*)stagingDataBuffer;

	for (int i = 0; i < regionCount; i++)
	{
		TextureMemoryRegion* region = &regions[i];

		RenderTextureDescription* desc = textureResourceHandles.Get(region->textureIndex);

		EntryHandle handle = desc->textureIndex;

		size_t totalUploadSize = 0;

		size_t currentImageOffsetInUploadArena = 0;

		if (region->textureMemoryHandlingFlags & TEXTURE_RAW_MEMORY_TYPE)
		{
			totalUploadSize = region->uploaderContext.imageMemory.totalSize;

			currentImageOffsetInUploadArena = stagingAlloc->Allocate(totalUploadSize, GetTexelSizeRoundedUpToPowerOfTwo(desc->format));

			if (currentImageOffsetInUploadArena == (size_t)-1)
			{
				continue;
			}

			memcpy(memPtr + currentImageOffsetInUploadArena, region->uploaderContext.imageMemory.data, totalUploadSize);
		}
		else if (region->textureMemoryHandlingFlags & TEXTURE_FILE_MEMORY_TYPE)
		{
			totalUploadSize = region->uploaderContext.imageFile.fileHandle.fileLength - region->uploaderContext.imageFile.fileHandle.filePointer;

			currentImageOffsetInUploadArena = stagingAlloc->Allocate(totalUploadSize, GetTexelSizeRoundedUpToPowerOfTwo(desc->format));

			if (currentImageOffsetInUploadArena == (size_t)-1)
			{
				continue;
			}

			OSReadFile(
				&region->uploaderContext.imageFile.fileHandle, 
				totalUploadSize, 
				memPtr + currentImageOffsetInUploadArena);

			OSCloseFile(&region->uploaderContext.imageFile.fileHandle);
		}

		UploadImageDataToDeviceMemory(
			recorder,
			handle, recorder->device->container.stagingBuffers[recorder->device->container.currentFrame],
			totalUploadSize,
			currentImageOffsetInUploadArena,
			region->width, region->height,
			region->mipLevels, region->layerCount,
			desc->format, region->transferMask
		);
	}

	UnmapDriverMemoryMappedPointer(recorder->device, recorder->device->container.stagingBuffers[recorder->device->container.currentFrame]);

	imageMemoryUpdateManager.linkHead = -1;
}


void RenderInstance::UploadDeviceLocalTransfers(CommandRecorder* recorder)
{
	uint32_t memCount = driverDeviceMemoryUpdater.linkCount;

	if (!memCount) return;

	BufferMemoryTransferRegion region;
	int link = driverDeviceMemoryUpdater.linkHead;
	int* linkprev = &driverDeviceMemoryUpdater.linkHead;

	size_t* batchSizes = (size_t*)cacheAllocator->Allocate(sizeof(size_t) * (memCount));
	size_t* batchOffsets = (size_t*)cacheAllocator->Allocate(sizeof(size_t) * (memCount));
	void** batchData = (void**)cacheAllocator->Allocate(sizeof(void*) * (memCount));
	size_t* uploadArenaOffset = (size_t*)cacheAllocator->Allocate(sizeof(size_t) * (memCount));

	size_t batchCounter = 0;
	size_t cumulativeSize = 0;

	EntryHandle previousBuffer = EntryHandle();

	DeviceSlabAllocator* stagingAlloc = &recorder->device->container.stagingBufferAllocators[recorder->device->container.currentFrame];

	void* hostBufferMapped;
	int mappedHostRet = GetDriverMemoryMappedPointer(recorder->device, recorder->device->container.stagingBuffers[recorder->device->container.currentFrame], 0, stagingAlloc->dataSize, &hostBufferMapped);

	if (mappedHostRet)
	{
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("Cannot map pointer of host buffer for host transfers"));
		return;
	}

	char* memPtr = (char*)hostBufferMapped;

	while (link >= 0)
	{
		link = driverDeviceMemoryUpdater.PopLink(&region, link, &linkprev);

		size_t rsize = 0, intOffset = 0, intSize = 0;

		RenderAllocation* alloc = allocations.Get(region.allocationIndex);

		GetAllocationDetails(alloc, &rsize, &intOffset, nullptr, recorder->device->container.currentFrame);

		intOffset += region.allocoffset;

		intSize = region.size;

		EntryHandle index = bufferHandles[alloc->memIndex].bufferHandle;

		InsertDrawCommandBufferBarrier(region.allocationIndex, StageBits::TRANSFER_BARRIER, BarrierActionBits::TRANSFER_WRITE_DATA_RESOURCE, recorder->accumulator, recorder->device->container.currentFrame);
	
		if (index != previousBuffer)
		{
			if (previousBuffer != EntryHandle())
			{
				MakeAndBindDriverAccumulatedBarriers(recorder);
				
				for (size_t batchIter = 0; batchIter < batchCounter; batchIter++)
				{
					memcpy(memPtr + uploadArenaOffset[batchIter], batchData[batchIter], batchSizes[batchIter]);
				}

				WriteDeviceBufferBatch(recorder, previousBuffer, recorder->device->container.stagingBuffers[recorder->device->container.currentFrame], batchSizes, uploadArenaOffset, batchOffsets, batchCounter);
			}

			previousBuffer = index;
			batchCounter = 0;
			cumulativeSize = 0;
		}

		uploadArenaOffset[batchCounter] = stagingAlloc->Allocate(intSize, recorder->device->container.relatedPhysDeviceInfo->optimalImageCopyOffsetAlignment);
		batchSizes[batchCounter] = intSize;
		batchOffsets[batchCounter] = intOffset;
		batchData[batchCounter] = region.data;
	
		batchCounter++;
	}

	MakeAndBindDriverAccumulatedBarriers(recorder);

	for (size_t batchIter = 0; batchIter < batchCounter; batchIter++)
	{
		memcpy(memPtr + uploadArenaOffset[batchIter], batchData[batchIter], batchSizes[batchIter]);
	}

	UnmapDriverMemoryMappedPointer(recorder->device, recorder->device->container.stagingBuffers[recorder->device->container.currentFrame]);

	WriteDeviceBufferBatch(recorder, previousBuffer, recorder->device->container.stagingBuffers[recorder->device->container.currentFrame], batchSizes, uploadArenaOffset, batchOffsets, batchCounter);
}

void RenderInstance::InvokeTransferCommands(CommandRecorder* recorder)
{
	uint32_t memCount = transferCommandPool.linkCount;

	if (!memCount) return;
	
	TransferCommand region;
	int link = transferCommandPool.linkHead;
	int* linkprev = &transferCommandPool.linkHead;

	while (link >= 0)
	{
		link = transferCommandPool.PopLink(&region, link, &linkprev);

		size_t rsize = 0, intOffset = 0;

		int resourceIndex = 0;

		RenderAllocation* alloc = allocations.Get(region.allocationIndex);

		if (!alloc) {
			continue;
		}

		memCount--;

		GetAllocationDetails(alloc, &rsize, &intOffset, &resourceIndex, recorder->device->container.currentFrame);

		intOffset += region.offset;
		
		ResourceStatus* status = resourceStatuses.Get(alloc->resourceStatus);

		EntryHandle index = bufferHandles[alloc->memIndex].bufferHandle;

		FillBuffer(recorder, index, region.size, intOffset, region.fillVal);

		status->currAction[resourceIndex] = TRANSFER_WRITE_DATA_RESOURCE;
		status->currStage[resourceIndex] = TRANSFER_BARRIER;
	}
}

AllocationInstanceIndex RenderInstance::GetAllocFromBuffer(BufferMemoryIndex bufferHandle, size_t structureSize, size_t copiesOfStructure, size_t alignment, AllocationType allocType, ComponentFormatType formatType, BufferAlignmentType bufferAlignmentType, AllocationInstanceIndex parentIndex, DeviceSlabAllocator* allocator)
{
	RenderBufferDescription* bufferDesc = bufferHandles.Get(bufferHandle);

	if (!bufferDesc)
	{
		return -1;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(bufferDesc->deviceIndex);

	switch (bufferAlignmentType)
	{
	case BufferAlignmentType::UNIFORM_BUFFER_ALIGNMENT:
		alignment = RENDER_PWR2UP(alignment, rhiDevice->container.relatedPhysDeviceInfo->minUniformAlignment);
		break;
	case BufferAlignmentType::STORAGE_BUFFER_ALIGNMENT:
		alignment = RENDER_PWR2UP(alignment, rhiDevice->container.relatedPhysDeviceInfo->minStorageAlignment);
		break;
	}

	size_t allocSize = RENDER_PWR2UP((copiesOfStructure * structureSize), alignment);

	size_t copies = 1;

	switch (allocType)
	{
	case AllocationType::STATIC:
		break;
	case AllocationType::PERFRAME:
		copies = rhiDevice->container.maxFramesInFlight;
		break;
	case AllocationType::PERDRAW:
		break;
	}

	ResourceIndex resourceIndex = resourceStatuses.Allocate();

	if (ResourceIndex() == resourceIndex)
	{
		return -1;
	}

	AllocationInstanceIndex allocIndex = allocations.Allocate();

	if (AllocationInstanceIndex() == allocIndex)
	{
		resourceStatuses.Free(resourceIndex);
		return allocIndex;
	}

	RenderAllocation* alloc = allocations.Get(allocIndex);

	ResourceStatus* resourceStatus = resourceStatuses.Get(resourceIndex);

	CleanInitializeAllocation(alloc);

	alloc->deviceIndex = bufferDesc->deviceIndex;

	CleanInitializeResourceStatus(resourceStatus);

	resourceStatus->resourceType = BUFFER_RESOURCE;

	alloc->resourceStatus = resourceIndex;

	int createRet = CreateResourceStatusActions(resourceStatus, copies, copies, 0);

	if (createRet < 0)
	{
		DestroyAllocation(allocIndex);
		return createRet;
	}
	
	size_t parentOffset = 0;

	if (AllocationInstanceIndex() != parentIndex)
	{
		RenderAllocation* alloc = allocations.Get(parentIndex);
		if (alloc) parentOffset = alloc->offset;
	}

	int location = allocator->Allocate(allocSize * copies, alignment);

	if (location < 0)
	{
		DestroyAllocation(allocIndex);
		return location;
	}

	alloc->memIndex = bufferHandle.index;
	alloc->offset = location + parentOffset;
	alloc->deviceAllocSize = allocSize * copies;
	alloc->requestedSize = structureSize;
	alloc->alignment = alignment;
	alloc->allocType = allocType;
	alloc->formatType = formatType;
	alloc->structureCopies = copiesOfStructure;
	alloc->parentAllocation = parentIndex;
	
	if (ComponentFormatType::NO_BUFFER_FORMAT != formatType  && ComponentFormatType::RAW_8BIT_BUFFER != formatType)
	{
		alloc->viewIndex = CreateDriverBufferView(rhiDevice, bufferDesc->bufferHandle, formatType, allocSize, location + parentOffset, copies);

		if (EntryHandle() == alloc->viewIndex)
		{
			GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("GetAllocFromBuffer : CreateBufferView failed"));
			DestroyAllocation(allocIndex);
			return -1;
		}
	}

	InitializeResourceStatus(resourceStatus, copies, copies, 0, 0, BEGINNING_OF_PIPE, ImageLayout::UNDEFINED);

	return allocIndex;
}

TextureIndex RenderInstance::CreateImageHandle(
	RenderDeviceIndex deviceSelection,
	size_t gpuMemAddress,
	uint32_t width, uint32_t height,
	uint32_t mipLevels, uint32_t arrayLayers, ImageFormat format, ImageType imageType, ImageUsageFlags usageFlags, ImageMemoryIndex poolIndex)
{
	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	ResourceIndex resourceIndex = resourceStatuses.Allocate();

	if (ResourceIndex() == resourceIndex)
	{
		return {};
	}

	TextureIndex textureIndex = textureResourceHandles.Allocate();

	if (TextureIndex() == textureIndex)
	{
		resourceStatuses.Free(resourceIndex);
		return textureIndex;
	}

	ResourceStatus* textureStatus = resourceStatuses.Get(resourceIndex);

	CleanInitializeResourceStatus(textureStatus);

	RenderTextureDescription* renderTexDesc = textureResourceHandles.Get(textureIndex);

	CleanInitializeTextureResourceHandle(renderTexDesc);

	int totalTrackingLayers = mipLevels * arrayLayers;

	int createRet = CreateResourceStatusActions(textureStatus, totalTrackingLayers, totalTrackingLayers, totalTrackingLayers);

	if (createRet < 0)
	{
		resourceStatuses.Free(resourceIndex);
		textureResourceHandles.Free(textureIndex);
		return -1;
	}

	renderTexDesc->resourceStatusIndex = resourceIndex;

	DriverImageCreationInfo info{};

	info.flags = (imageType == ImageType::IMAGE_CUBE);
	info.imageWidth = width;
	info.imageHeight = height;
	info.format = format;
	info.imageType = imageType;
	info.initialLayout = ImageLayout::UNDEFINED;
	info.layerCount = arrayLayers;
	info.mipCount = mipLevels;
	info.usageFlags = usageFlags;
	info.sampleCount = 1;
	info.imagePoolHandle = imagePools[poolIndex].imagePoolHandle;
	info.imageAddress = gpuMemAddress;

	EntryHandle textureHandle = CreateDriverImageHandle(rhiDevice, &info);

	TextureIndex indexRet(textureIndex);

	if (EntryHandle() == textureHandle)
	{
		DestroyTextureResourceHandle(indexRet);
		GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("CreateImageHandle : Driver Image Creation Failed:"));
		return -1;
	}

	renderTexDesc->arrayLayers = arrayLayers;
	renderTexDesc->mipLayers = mipLevels;
	renderTexDesc->imageWidth = width;
	renderTexDesc->imageHeight = height;
	renderTexDesc->format = format;
	renderTexDesc->textureIndex = textureHandle;
	renderTexDesc->imageType = imageType;
	renderTexDesc->viewCount = 0;
	renderTexDesc->deviceIndex = deviceSelection;

	InitializeResourceStatus(textureStatus, totalTrackingLayers, totalTrackingLayers, totalTrackingLayers, 0, BEGINNING_OF_PIPE, ImageLayout::UNDEFINED);

	return indexRet;
}

int RenderInstance::CreateImageView(TextureIndex imageHandle, int firstMip, int mipCount, int firstLayer, int layerCount, ImageViewAspectMask imageAspect, ImageLayout desiredImageLayoutUsage)
{
	TextureViewIndex viewIndex;

	RenderTextureDescription* renderTexDesc = textureResourceHandles.Get(imageHandle);

	if (!renderTexDesc)
	{
		return -1;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(renderTexDesc->deviceIndex);

	if (renderTexDesc->viewCount == MAX_VIEWS_ATTACHED_TO_TEXTURE)
	{
		return -1;
	}

	viewIndex = textureViewsResourceHandles.Allocate();

	if (TextureViewIndex() == viewIndex)
	{
		return -1;
	}

	DriverImageViewCreationInfo info{};

	info.firstLayer = firstLayer;
	info.firstMip = firstMip;
	info.layerCount = layerCount;
	info.mipCount = mipCount;
	info.aspectMask = imageAspect;
	info.format = renderTexDesc->format;
	info.textureIndex = renderTexDesc->textureIndex;
	info.imageType = renderTexDesc->imageType;

	EntryHandle viewHandle = CreateDriverImageViewHandle(rhiDevice, &info);

	if (EntryHandle() == viewHandle)
	{
		textureViewsResourceHandles.Free(viewIndex);
		GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("CreateImageView: Driver Image View Failed"));
		return -1;
	}

	renderTexDesc->viewIndex[renderTexDesc->viewCount] = viewIndex;

	int retIndex = renderTexDesc->viewCount++;

	RenderImageViewDescription* imageViewDesc = textureViewsResourceHandles.Get(viewIndex);

	CleanInitializeTextureViewsResourceHandle(imageViewDesc);

	imageViewDesc->firstLayer = firstLayer;
	imageViewDesc->firstMipLevel = firstMip;
	imageViewDesc->mask = imageAspect;
	imageViewDesc->layerCount = ((layerCount == IMAGE_VIEW_ALL_LAYERS) ? renderTexDesc->arrayLayers : layerCount);
	imageViewDesc->mipLevelCount = ((mipCount == IMAGE_VIEW_ALL_MIPS) ? renderTexDesc->mipLayers : mipCount);
	imageViewDesc->desiredLayoutForView = desiredImageLayoutUsage;
	imageViewDesc->viewIndex = viewHandle;

	return retIndex;
}

int RenderInstance::GetGPURequestedImageSizeAndAlignment(RenderDeviceIndex deviceSelection, uint32_t width, uint32_t height, uint32_t mipLevels, uint32_t layers, ImageFormat type, ImageUsageFlags usageFlags, size_t* actualImageSize, size_t* actualAlignment)
{
	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	DriverImageCreationInfo info{};

	info.flags = 0;
	info.imageWidth = width;
	info.imageHeight = height;
	info.format = type;
	info.imageType = ImageType::IMAGE_2D;
	info.initialLayout = ImageLayout::UNDEFINED;
	info.layerCount = layers;
	info.mipCount = mipLevels;
	info.usageFlags = usageFlags;
	info.sampleCount = 1;

	int retCode = GetImageMemorySizeAndAlignment(rhiDevice, &info);

	if (!info.imageSize || !info.imageAlignment)
	{
		GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("GetGPURequestedImageSizeAndAlignment : call failed"));
		return -1;
	}

	*actualImageSize = info.imageSize;
	*actualAlignment = info.imageAlignment;

	return 0;
}

ImageMemoryIndex RenderInstance::CreateImagePool(RenderDeviceIndex deviceSelection, size_t size, ImageFormat format, int maxWidth, int maxHeight, ImageUsageFlags usageFlags, MemoryType memType)
{
	ImageMemoryIndex poolIndex = imagePools.Allocate();

	if (ImageMemoryIndex() == poolIndex)
	{
		return poolIndex;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	DriverImageMemoryPoolCreationInfo info{};

	info.maxWidth = maxWidth;
	info.maxHeight = maxHeight;
	info.maxArrayLayers = MAX_ARRAYS_FOR_BARRIER;
	info.memoryType = memType;
	info.usageFlags = usageFlags;
	info.format = format;
	info.poolSize = size;

	ImagePoolDescription* poolDesc = imagePools.Get(poolIndex);

	if (!poolDesc)
	{
		return {};
	}

	CleanInitializeImagePool(poolDesc);

	EntryHandle index = poolDesc->imagePoolHandle = CreateDriverImageMemoryPool(rhiDevice, &info);

	if (EntryHandle() == index)
	{
		GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("CreateImagePool : finding memory pool index failed"));
		imagePools.Free(poolIndex);
		return {};
	}

	poolDesc->imagePoolSize = size;
	poolDesc->imagePoolType = memType;
	poolDesc->deviceIndex = deviceSelection;

	return poolIndex;
}

ShaderResourceSetBuilder RenderInstance::AllocateShaderResourceSet(ShaderResourceManagerIndex descriptorManagerIndex, RenderShaderGraphIndex shaderGraphIndex, int targetSet, int setCount)
{ 
	ShaderResourceManager* manager = descriptorManagers.Get(descriptorManagerIndex);

	ShaderGraph* graph = shaderGraphs.shaderGraphPtrs.Get(shaderGraphIndex);

	DescriptorSetInstanceIndex descriptorSetIndex = manager->descriptorSetHandles.Allocate();

	if (DescriptorSetInstanceIndex() == descriptorSetIndex)
	{
		return { ShaderResourceManagerIndex(), descriptorSetIndex, nullptr };
	}

	ShaderResourceDescriptorSetInfo* info = manager->descriptorSetHandles.Get(descriptorSetIndex);

	CleanInitializeShaderResourceSet(info);

	ShaderResourceSet* set = &info->shaderResourceSetInfo;

    ShaderResourceSetTemplate* resourceSet = &graph->shaderResourceSetTemplates[targetSet];

    set->setCount = setCount;
	set->templateMetaData = resourceSet;

	int constantIndex = 0, resourceViewsBinding = 0;

	int success = 0;

	for (int h = 0; h < resourceSet->totalResourceCount&&!success; h++)
	{
		ShaderResourceTemplate* resource = &graph->shaderResources[resourceSet->resourceStart+h];

		if (resource->set != targetSet) continue;

		ShaderResourceHeader* desc = (ShaderResourceHeader*)&set->resourceBindings[resourceViewsBinding];

		ShaderResourceArray* descArray = (ShaderResourceArray*)desc;

		int actualRequestedArraySize = (DESCRIPTOR_COUNT_MASK & resource->arrayCount);

		switch (resource->type)
		{
		case ShaderResourceType::SAMPLERSTATE:
		{
			descArray->resourceArray.samplers.samplerHandles = (SamplerIndex*)AllocateFromStorageAllocator(sizeof(SamplerIndex) * actualRequestedArraySize, alignof(SamplerIndex));
			
			if (!descArray->resourceArray.samplers.samplerHandles)
			{
				success = -1;
			}
			
			descArray->resourceArray.samplers.samplerCount = 0;
			resourceViewsBinding++;
			break;
		}
		case ShaderResourceType::IMAGE2D:
		case ShaderResourceType::IMAGESTORE2D:
		{
			descArray->resourceArray.images.textureDetails = (ShaderResourceImageContainer*)AllocateFromStorageAllocator(sizeof(ShaderResourceImageContainer) * actualRequestedArraySize, alignof(ShaderResourceImageContainer));
			
			if (!descArray->resourceArray.images.textureDetails)
			{
				success = -1;
			}
			
			descArray->resourceArray.images.textureCount = 0;
			resourceViewsBinding++;
			break;
		}
		case ShaderResourceType::SAMPLER3D:
		case ShaderResourceType::SAMPLER2D:
		case ShaderResourceType::SAMPLERCUBE:
		{
			descArray->resourceArray.combinedImages.textureDetails = (ShaderResourceCombinedImageContainer*)AllocateFromStorageAllocator(
				sizeof(ShaderResourceCombinedImageContainer) * actualRequestedArraySize, alignof(ShaderResourceCombinedImageContainer));

			if (!descArray->resourceArray.combinedImages.textureDetails)
			{
				success = -1;
			}

			descArray->resourceArray.combinedImages.textureCount = 0;
			resourceViewsBinding++;
			break;
		}
		case ShaderResourceType::CONSTANT_BUFFER:
		{
			ShaderResourceConstantBuffer* constants = &set->constantBuffers[constantIndex++];

			desc = (ShaderResourceHeader*)constants;

			constants->size = resource->size;
			constants->offset = resource->offset;
			constants->stage = resource->stages;
			constants->rangeindex = resource->rangeIndex;

			break;
		}
		case ShaderResourceType::STORAGE_BUFFER:
		case ShaderResourceType::UNIFORM_BUFFER:
		{
			descArray->resourceArray.buffers.allocationIndex = (AllocationInstanceIndex*)AllocateFromStorageAllocator(sizeof(AllocationInstanceIndex) * actualRequestedArraySize, alignof(AllocationInstanceIndex));

			if (!descArray->resourceArray.buffers.allocationIndex)
			{
				success = -1;
			}

			descArray->resourceArray.buffers.bufferCount = 0;
			resourceViewsBinding++;
			break;
		}
		case ShaderResourceType::BUFFER_VIEW:
		{
			descArray->resourceArray.views.bufferCount = 0;
			descArray->resourceArray.views.allocationIndex = (AllocationInstanceIndex*)AllocateFromStorageAllocator(sizeof(AllocationInstanceIndex) * actualRequestedArraySize, alignof(AllocationInstanceIndex));

			if (!descArray->resourceArray.views.allocationIndex)
			{
				success = -1;
			}

			resourceViewsBinding++;
			break;
		}
		}

		desc->binding = resource->binding;
		desc->type = resource->type;
		desc->action = resource->action;
		desc->arrayCount = resource->arrayCount;
		desc->stage = resource->stages;
    }

	if (success)
	{	
		DestroyShaderResourceSet({ descriptorManagerIndex, descriptorSetIndex });

		return { ShaderResourceManagerIndex(), DescriptorSetInstanceIndex(), nullptr};
	}

	return { descriptorManagerIndex, descriptorSetIndex, set };
}

AttachmentGraphLayoutIndex RenderInstance::CreateAttachmentGraph(RenderDeviceIndex deviceSelection, StringView attachmentLayout)
{
	AttachmentGraphLayoutIndex attachmentGraphTemplateIndex = attachmentGraphs.Allocate();

	if (AttachmentGraphLayoutIndex() == attachmentGraphTemplateIndex)
	{
		return attachmentGraphTemplateIndex;
	}

	AttachmentGraphsDescriptorInstance* graph = attachmentGraphs.Get(attachmentGraphTemplateIndex);

	CleanInitializeAttachmentGraph(graph);

	int createRet = CreateAttachmentGraphFromFile(attachmentLayout, &graph->graphsDescriptor, cacheAllocator, internalRendererLogger);

	if (createRet)
	{
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateAttachmentGraphFailed : \n"));
		DestroyAttachmentGraph(attachmentGraphTemplateIndex);
		return {};
	}

	graph->deviceIndex = deviceSelection;

	CreateAttachmentGraphsDescriptorResourceDesc(deviceSelection, graph);
	
	return attachmentGraphTemplateIndex;
}

AttachmentGraphInstanceIndex RenderInstance::CreateAttachmentGraphInstance(RenderDeviceIndex deviceSelection, AttachmentGraphLayoutIndex attachmentLayout, int graphIndex)
{
	AttachmentGraphsDescriptorInstance* graph = attachmentGraphs.Get(attachmentLayout);

	if (!graph)
	{
		return {};
	}

	AttachmentGraphInstanceIndex currentGraphInstance = CreateAttachmentGraphInstance(deviceSelection, &graph->graphsDescriptor.graphs[graphIndex]);

	if (AttachmentGraphInstanceIndex() != currentGraphInstance)
	{
		AttachmentGraphInstance* graphInstance = attachmentGraphsInstances.Get(currentGraphInstance);

		graphInstance->graphIndex = graphIndex;

		graphInstance->graphResourceInstances = graph->resourceInstances;

		int currentRenderPassCount = CreateRenderPass(graphInstance);

		if (currentRenderPassCount < 0)
		{
			DestroyAttachmentGraphInstance(currentGraphInstance);
			return {};
		}
	}

	return currentGraphInstance;
}

int RenderInstance::CreatePerFrameStagingBuffers(RenderDeviceIndex deviceSelection, uint32_t bufferSize)
{
	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	for (int i = 0; i < rhiDevice->container.maxFramesInFlight; i++)
	{
		EntryHandle handle = rhiDevice->container.stagingBuffers[i] = CreateDriverBufferMemoryPool(rhiDevice, bufferSize, BUFFER_USAGE_TRANSFER_SRC_BIT, MemoryTypeBits::HOST_MEMORY_COHERENT_TYPE);
		
		if (EntryHandle() == handle)
		{
			for (int j = 0; j < i; j++)
				DestroyDriverBufferHandle(rhiDevice, rhiDevice->container.stagingBuffers[j]);

			GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("CreatePerFrameStagingBuffers failed:"));
			return -1;
		}

		rhiDevice->container.stagingBufferAllocators[i].dataSize = bufferSize;
		rhiDevice->container.stagingBufferAllocators[i].dataAllocator = 0;
	}

	return 0;
}

SwapChainIndex RenderInstance::CreateSwapChainHandle(RenderDeviceIndex deviceSelection, WindowIndex surfaceIndex, ImageFormat mainBackBufferColorFormat, uint32_t _width, uint32_t _height)
{
	SwapChainIndex swapChainInternalIndex{};

	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	RenderWindowSpecificData* winData = windowsSurfaces.Get(surfaceIndex);

	if (!winData)
	{
		return {};
	}

	swapChainInternalIndex = swapChains.Allocate();

	if (SwapChainIndex() == swapChainInternalIndex)
	{
		return {};
	}

	EntryHandle swapChainIndex = CreateDriverSwapChain(rhiDevice, rhiDevice->container.maxFramesInFlight, rhiDevice->container.maxFramesInFlight, mainBackBufferColorFormat, winData->vkRenderSurface);

	if (EntryHandle() == swapChainIndex)
	{
		swapChains.Free(swapChainInternalIndex);
		GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("CreateSwapChain: failed to create driver swapchain handle"));
		return {};
	}

	int createRet = CreateDriverSwapChainData(rhiDevice, swapChainIndex, _width, _height, false);

	if (createRet)
	{
		GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("CreateDriverSwapChainData: Failed"));
		DestroyDriverSwapChain(rhiDevice, swapChainIndex);
		swapChains.Free(swapChainInternalIndex);
		return {};
	}

	RenderSwapchainData* swcData = swapChains.Get(swapChainInternalIndex);

	CleanInitializeSwapChain(swcData);

	swcData->swapChainIdx = swapChainIndex;
	swcData->height = _height;
	swcData->width = _width;

	uint32_t imageCount = swcData->imageCount = GetSwapChainImageCount(rhiDevice, swapChainIndex);

	EntryHandle* renderWait = CreateDriverSemaphores(rhiDevice, rhiDevice->container.maxFramesInFlight);

	if (!renderWait)
	{
		DestroySwapChain(swapChainInternalIndex);
		return {};
	}

	for (uint32_t i = 0; i < rhiDevice->container.maxFramesInFlight; i++)
	{
		swcData->rendererWaitSemaphores[i] = renderWait[i];
	}

	EntryHandle* renderFinished = CreateDriverSemaphores(rhiDevice, imageCount);

	if (!renderFinished)
	{
		DestroySwapChain(swapChainInternalIndex);
		return {};
	}
	
	for (uint32_t i = 0; i < imageCount; i++)
	{
		swcData->rendererFinishedSemaphores[i] = renderFinished[i];
	}

	swcData->deviceIndex = deviceSelection;

	bool texturesAvailable = textureResourceHandles.DoIHaveNFreeElements(imageCount);
	bool resourcesAvailable = resourceStatuses.DoIHaveNFreeElements(imageCount);
	bool viewsAvailable = textureViewsResourceHandles.DoIHaveNFreeElements(imageCount);

	int success = -1;

	if (texturesAvailable && resourcesAvailable && viewsAvailable)
	{
		success = 0;

		for (uint32_t i = 0; i < imageCount; i++)
		{
			TextureIndex textureID = textureResourceHandles.Allocate();

			RenderTextureDescription* desc = textureResourceHandles.Get(textureID);

			ResourceIndex resourceIndex = resourceStatuses.Allocate();

			ResourceStatus* status = resourceStatuses.Get(resourceIndex);

			CleanInitializeResourceStatus(status);

			CleanInitializeTextureResourceHandle(desc);

			status->resourceType = ResourceStatusType::MANAGED_IMAGE_RESOURCE;

			desc->resourceStatusIndex = resourceIndex;

			swcData->textureIds[i] = textureID;

			TextureViewIndex viewIndex = textureViewsResourceHandles.Allocate();

			RenderImageViewDescription* viewDesc = textureViewsResourceHandles.Get(viewIndex);

			CleanInitializeTextureViewsResourceHandle(viewDesc);

			desc->arrayLayers = 1;
			desc->mipLayers = 1;
			desc->imageHeight = _height;
			desc->imageWidth = _width;
			desc->format = mainBackBufferColorFormat;
			desc->viewCount = 1;
			desc->viewIndex[0] = viewIndex;
			desc->deviceIndex = deviceSelection;

			viewDesc->viewIndex = GetSwapChainViewHandles(rhiDevice, swapChainIndex, i);
			viewDesc->mask = COLOR_IMAGE_ASPECT;
			viewDesc->firstLayer = viewDesc->firstMipLevel = 0;
			viewDesc->layerCount = viewDesc->mipLevelCount = 1;
			viewDesc->desiredLayoutForView = ImageLayout::COLORATTACHMENT;
		}
	}

	if (success)
	{
		DestroySwapChain(swapChainInternalIndex);

		return {};
	}

	return  swapChainInternalIndex;
}

ImageFormat RenderInstance::FindSupportedBackBufferColorFormat(RenderPhysicalDeviceIndex physicalDeviceIndex, WindowIndex surfaceIndex, ImageFormat* requestedFormats, uint32_t requestSize)
{
	EntryHandle physicalIndex = physicalDeviceIndices[physicalDeviceIndex.index].physicalDeviceIndex;

	for (uint32_t i = 0; i < requestSize; i++)
	{
		int ret = FindDriverSupportBackbufferFormat(&mainRenderInstance, physicalIndex, windowsSurfaces[surfaceIndex](), requestedFormats[i]);

		if (ret)
		{
			return requestedFormats[i];
		}
	}

	GetLastInstanceDriverError(STRING_VIEW_FROM_LITERAL("FindSupportedBackBufferColorFormat: could not find supported swc format from request"));
	
	return ImageFormat::IMAGE_UNKNOWN;
}

ImageFormat RenderInstance::FindSupportedDepthFormat(RenderDeviceIndex deviceSelection, ImageFormat* requestedFormats, uint32_t requestSize)
{
	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	for (uint32_t i = 0; i < requestSize; i++)
	{
		if (FindDriverSupportedDepthFormat(&mainRenderInstance, physicalDeviceIndices[rhiDevice->container.gpuIndex.index].physicalDeviceIndex, requestedFormats[i]))
		{
			return requestedFormats[i];
		}
	}

	internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("FindSupportedDepthFormat: could not find supported depth format from request"));

	return ImageFormat::IMAGE_UNKNOWN;
}

SamplerIndex RenderInstance::CreateSampler(RenderDeviceIndex deviceSelection, 
	uint32_t baseLod, uint32_t maxLod, SamplerFilterMode minFilter, 
	SamplerFilterMode magFilter, SamplerAddressMode addressMode, 
	SamplerMipmapMode mipmapMode, CompareOp compareOp, bool useAnisotropy)
{
	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	SamplerIndex samplerIndex = samplerResourceHandles.Allocate();

	if (SamplerIndex() == samplerIndex)
	{
		return {};
	}

	DriverSamplerCreationInfo info{};

	info.baseLod = baseLod;
	info.maxLod = maxLod;
	info.minFilter = minFilter;
	info.magFilter = magFilter;
	info.addressMode = addressMode;
	info.compareOp = compareOp;
	info.mipmapMode = mipmapMode;
	info.useAnistropy = useAnisotropy;

	EntryHandle samplerHandle = CreateDriverSampler(rhiDevice, &info);

	if (EntryHandle() == samplerHandle)
	{
		GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("CreateSampler: file driver creation"));
		DestroySamplerResourceHandle(deviceSelection, samplerIndex);
		return -1;
	}
	
	samplerResourceHandles.pool[samplerIndex.index] = samplerHandle;

	return SamplerIndex(samplerIndex);
}

uint32_t RenderInstance::GetSwapChainHeight(SwapChainIndex swapChainIndex)
{
	RenderSwapchainData* data = swapChains.Get(swapChainIndex);

	if (!data) return (uint32_t)~0;

	return data->height;
}

uint32_t RenderInstance::GetSwapChainWidth(SwapChainIndex swapChainIndex)
{
	RenderSwapchainData* data = swapChains.Get(swapChainIndex);

	if (!data) return (uint32_t)~0;

	return data->width;
}

int RenderInstance::CreateShaderResourceSet(ShaderResourceManager* descriptorManager, DescriptorSetInstanceIndex descriptorSet)
{
	ShaderResourceDescriptorSetInfo* info = descriptorManager->descriptorSetHandles.Get(descriptorSet);

	if (!info)
	{
		return -1;
	}

	if (EntryHandle() != info->descriptorSetHandles)
	{
		return 0;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(descriptorManager->deviceIndex);

	ShaderResourceSet* set = &info->shaderResourceSetInfo;

	int frames = set->setCount;	

	uint32_t varCountRequested = 0;

	int bindingCount = set->templateMetaData->bindingCount;

	ShaderResourceTemplateInstanceIndex layoutHandle = set->templateMetaData->vulkanDescLayout;

	int lastBinding = bindingCount - 1;

	ShaderResourceHeader* lastheader = (ShaderResourceHeader*)&set->resourceBindings[lastBinding];

	if (lastheader->arrayCount & UNBOUNDED_DESCRIPTOR_ARRAY)
	{
		varCountRequested = (lastheader->arrayCount & DESCRIPTOR_COUNT_MASK);
	}

	ShaderResourceSetInstanceCreator* creator = (ShaderResourceSetInstanceCreator*)AllocateFromStorageAllocator(sizeof(ShaderResourceSetInstanceCreator));

	if (!creator) return -1;

	creator->updateCount = 0;

	int success = 0;

	for (int i = 0; i < bindingCount&&!success; i++)
	{
		ShaderResourceArray* header = (ShaderResourceArray*)&set->resourceBindings[i];

		switch (header->type)
		{
			case ShaderResourceType::SAMPLERSTATE:
			{
				ShaderResourceSampler* samplers = &header->resourceArray.samplers;
	
				for (int sampler = 0; sampler < samplers->samplerCount; sampler++)
				{
					EntryHandle samplerHandle = samplerResourceHandles[samplers->samplerHandles[sampler]];

					if (EntryHandle() == samplerHandle)
					{
						internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateShaderResourceSet : Invalid sampler handle"));
						success = -1;
						continue;
					}

					int currentUpdateIndex = creator->updateCount++;

					creator->info[currentUpdateIndex].destArraySlot = sampler;
					creator->info[currentUpdateIndex].descriptorCopies = frames;
					creator->info[currentUpdateIndex].bindingIndex = i;
					creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = 0;
					creator->info[currentUpdateIndex].resourceType = header->type;
					creator->info[currentUpdateIndex].driverResourceHandle[0] = samplerHandle;
				}

				break;
			}
			case ShaderResourceType::IMAGE2D:
			{
				ShaderResourceImage* image = &header->resourceArray.images;
				
				for (int imageIndex = 0; imageIndex < image->textureCount; imageIndex++)
				{
					RenderTextureDescription* desc = textureResourceHandles.Get(image->textureDetails[imageIndex].textureHandle);

					if (!desc)
					{
						internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateShaderResourceSet : Invalid texture handle"));
						success = -1;
						continue;
					}

					RenderImageViewDescription* imageViewDesc = textureViewsResourceHandles.Get(desc->viewIndex[image->textureDetails[imageIndex].viewIndex]);

					if (!imageViewDesc)
					{
						internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateShaderResourceSet : Invalid image view handle"));
						success = -1;
						continue;
					}

					int currentUpdateIndex = creator->updateCount++;

					creator->info[currentUpdateIndex].destArraySlot = imageIndex;
					creator->info[currentUpdateIndex].descriptorCopies = frames;
					creator->info[currentUpdateIndex].bindingIndex = i;
					creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = 0;
					creator->info[currentUpdateIndex].resourceType = header->type;
					creator->info[currentUpdateIndex].destinationLayout = imageViewDesc->desiredLayoutForView;
					creator->info[currentUpdateIndex].driverResourceHandle[0] = imageViewDesc->viewIndex;
				}
				break;
			}
			case ShaderResourceType::IMAGESTORE2D:
			{
				ShaderResourceImage* image = &header->resourceArray.images;

				for (int imageIndex = 0; imageIndex < image->textureCount; imageIndex++)
				{
					RenderTextureDescription* desc = textureResourceHandles.Get(image->textureDetails[imageIndex].textureHandle);

					if (!desc)
					{
						internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateShaderResourceSet : Invalid storage texture handle"));
						success = -1;
						continue;
					}

					RenderImageViewDescription* imageViewDesc = textureViewsResourceHandles.Get(desc->viewIndex[image->textureDetails[imageIndex].viewIndex]);

					if (!imageViewDesc)
					{
						internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateShaderResourceSet : Invalid storage image view handle"));
						success = -1;
						continue;
					}

					int currentUpdateIndex = creator->updateCount++;

					creator->info[currentUpdateIndex].destArraySlot = imageIndex;
					creator->info[currentUpdateIndex].descriptorCopies = frames;
					creator->info[currentUpdateIndex].bindingIndex = i;
					creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = 0;
					creator->info[currentUpdateIndex].resourceType = header->type;
					creator->info[currentUpdateIndex].destinationLayout = imageViewDesc->desiredLayoutForView;
					creator->info[currentUpdateIndex].driverResourceHandle[0] = imageViewDesc->viewIndex;
				}
				break;
			}
			case ShaderResourceType::SAMPLER3D:
			case ShaderResourceType::SAMPLER2D:
			case ShaderResourceType::SAMPLERCUBE:
			{
				ShaderResourceCombinedImage* image = &header->resourceArray.combinedImages;
			
				for (int imageIndex = 0; imageIndex < image->textureCount; imageIndex++)
				{
					RenderTextureDescription* desc = textureResourceHandles.Get(image->textureDetails[imageIndex].textureHandle);

					if (!desc)
					{
						internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateShaderResourceSet : Invalid combined image texture handle"));
						success = -1;
						continue;
					}

					RenderImageViewDescription* imageViewDesc = textureViewsResourceHandles.Get(desc->viewIndex[image->textureDetails[imageIndex].viewIndex]);

					if (!imageViewDesc)
					{
						internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateShaderResourceSet : Invalid combined image view handle"));
						success = -1;
						continue;
					}

					EntryHandle samplerHandle = samplerResourceHandles[image->textureDetails[imageIndex].samplerHandle];

					if (EntryHandle() == samplerHandle)
					{
						internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateShaderResourceSet : Invalid combined image sampler handle"));
						success = -1;
						continue;
					}

					int currentUpdateIndex = creator->updateCount++;

					creator->info[currentUpdateIndex].destArraySlot = imageIndex;
					creator->info[currentUpdateIndex].descriptorCopies = frames;
					creator->info[currentUpdateIndex].bindingIndex = i;
					creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = 0;
					creator->info[currentUpdateIndex].resourceType = header->type;
					creator->info[currentUpdateIndex].destinationLayout = imageViewDesc->desiredLayoutForView;
					creator->info[currentUpdateIndex].driverResourceHandle[0] = imageViewDesc->viewIndex;
					creator->info[currentUpdateIndex].driverResourceHandle[1] = samplerHandle;
				}
				break;
			}
			case ShaderResourceType::STORAGE_BUFFER:
			{
				ShaderResourceBuffer* buffer = &header->resourceArray.buffers;
				
				int arrayCount = buffer->bufferCount;

				for (int j = 0; j < arrayCount; j++)
				{
					RenderAllocation* alloc = allocations.Get(buffer->allocationIndex[j]);

					if (!alloc)
					{
						internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateShaderResourceSet : Invalid storage allocation handle"));
						success = -1;
						continue;
					}

					int currentUpdateIndex = creator->updateCount++;

					creator->info[currentUpdateIndex].destArraySlot = j;
					creator->info[currentUpdateIndex].descriptorCopies = frames;
					creator->info[currentUpdateIndex].bindingIndex = i;
					creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = 0;
					creator->info[currentUpdateIndex].resourceType = header->type;
					creator->info[currentUpdateIndex].driverResourceHandle[0] = bufferHandles[alloc->memIndex].bufferHandle;
					creator->info[currentUpdateIndex].allocOffset = alloc->offset;

					if (alloc->allocType == AllocationType::PERFRAME)
					{
						creator->info[currentUpdateIndex].allocSize = alloc->deviceAllocSize / frames;
						creator->info[currentUpdateIndex].allocCopies = rhiDevice->container.maxFramesInFlight;
					}
					else
					{
						creator->info[currentUpdateIndex].allocSize = alloc->deviceAllocSize;
						creator->info[currentUpdateIndex].allocCopies = 1;
					}
				}
				break;
			}
			case ShaderResourceType::UNIFORM_BUFFER:
			{
				ShaderResourceBuffer* buffer = &header->resourceArray.buffers;

				int arrayCount = buffer->bufferCount;

				for (int j = 0; j < arrayCount; j++)
				{
					RenderAllocation* alloc = allocations.Get(buffer->allocationIndex[j]);

					if (!alloc)
					{
						internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateShaderResourceSet : Invalid uniform allocation handle"));
						success = -1;
						continue;
					}

					int currentUpdateIndex = creator->updateCount++;

					creator->info[currentUpdateIndex].destArraySlot = j;
					creator->info[currentUpdateIndex].descriptorCopies = frames;
					creator->info[currentUpdateIndex].bindingIndex = i;
					creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = 0;
					creator->info[currentUpdateIndex].resourceType = header->type;
					creator->info[currentUpdateIndex].driverResourceHandle[0] = bufferHandles[alloc->memIndex].bufferHandle;
					creator->info[currentUpdateIndex].allocOffset = alloc->offset;

					if (alloc->allocType == AllocationType::PERFRAME)
					{
						creator->info[currentUpdateIndex].allocSize = alloc->deviceAllocSize / frames;
						creator->info[currentUpdateIndex].allocCopies = rhiDevice->container.maxFramesInFlight;
					}
					else
					{
						creator->info[currentUpdateIndex].allocSize = alloc->deviceAllocSize;
						creator->info[currentUpdateIndex].allocCopies = 1;
					}
				}
				break;
			}
			case ShaderResourceType::BUFFER_VIEW:
			{
				ShaderResourceBuffer* buffer = &header->resourceArray.views;

				int arrayCount = buffer->bufferCount;

				for (int j = 0; j < arrayCount; j++)
				{
					RenderAllocation* alloc = allocations.Get(buffer->allocationIndex[j]);

					if (!alloc)
					{
						internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("CreateShaderResourceSet : Invalid buffer view allocation handle"));
						success = -1;
						continue;
					}

					int frameCount = (alloc->allocType == AllocationType::PERFRAME) ? rhiDevice->container.maxFramesInFlight : 1;

					int currentUpdateIndex = creator->updateCount++;

					creator->info[currentUpdateIndex].destArraySlot = j;
					creator->info[currentUpdateIndex].descriptorCopies = frames;
					creator->info[currentUpdateIndex].bindingIndex = i;
					creator->info[currentUpdateIndex].perResourceDescriptorSlotStart = 0;
					creator->info[currentUpdateIndex].resourceType = header->type;
					creator->info[currentUpdateIndex].action = header->action;
					creator->info[currentUpdateIndex].driverResourceHandle[0] = alloc->viewIndex;
					creator->info[currentUpdateIndex].allocCopies = frameCount;
				}
				break;
			}
		}
	}

	if (!success)
	{
		EntryHandle handle = CreateDriverShaderResourceSet(rhiDevice, creator, descriptorManager->deviceResourceHeap, shaderResourceTemplates[layoutHandle].resourceTemplateInstanceHandle, frames, varCountRequested);

		info->descriptorSetHandles = handle;
	}

	FreeFromStorageAllocator(creator);

	return success;
}

void RenderInstance::CompilePipelineData(PipelineHandle* handle)
{
	if (handle->group == GRAPHICSO)
	{
		if (AllocationInstanceIndex() != handle->indirectBufferHandle)
		{
			if (AllocationInstanceIndex() != handle->indirectCountBufferHandle)
			{
				if (AllocationInstanceIndex() != handle->indexBufferHandle)
				{
					if (AllocationInstanceIndex() != handle->vertexBufferHandle)
					{
						handle->compiledPipelineType = INDIRECT_COUNT_VERTEX_INDEX;
					}
					else
					{
						handle->compiledPipelineType = INDIRECT_COUNT_INDEX;
					}
				}
				else
				{
					if (AllocationInstanceIndex() != handle->vertexBufferHandle)
					{
						handle->compiledPipelineType = INDIRECT_COUNT_VERTEX;
					}
					else
					{
						handle->compiledPipelineType = INDIRECT_COUNT;
					}
				}
			}
			else
			{
				if (AllocationInstanceIndex() != handle->indexBufferHandle)
				{
					if (AllocationInstanceIndex() != handle->vertexBufferHandle)
					{
						handle->compiledPipelineType = INDIRECT_VERTEX_INDEX;
					}
					else
					{
						handle->compiledPipelineType = INDIRECT_INDEX;
					}
				}
				else
				{
					if (AllocationInstanceIndex() != handle->vertexBufferHandle)
					{
						handle->compiledPipelineType = INDIRECT_VERTEX;
					}
					else
					{
						handle->compiledPipelineType = INDIRECT;
					}
				}
			}
		}
		else
		{
			if (AllocationInstanceIndex() != handle->indexBufferHandle)
			{
				if (AllocationInstanceIndex() != handle->vertexBufferHandle)
				{
					handle->compiledPipelineType = INDEX_VERTEX;
				}
				else
				{
					handle->compiledPipelineType = INDEX_ONLY;
				}
			}
			else
			{
				if (AllocationInstanceIndex() != handle->vertexBufferHandle)
				{
					handle->compiledPipelineType = VERTEX_ONLY;
				}
				else
				{
					handle->compiledPipelineType = DRAW_ONLY;
				}
			}
		}
	}
	else if (COMPUTESO == handle->group)
	{
		if (AllocationInstanceIndex() != handle->indirectDispatchCommandHandle)
		{
			handle->compiledPipelineType = INDIRECT_DISPATCH;
		}
		else
		{
			handle->compiledPipelineType = DISPATCH;
		}
	}
}

PipelineHandleIndex RenderInstance::CreateGraphicsPipelineObject(GraphicsIntermediaryPipelineInfo* info)
{
	GraphPipelineDescription* graph = graphPipelineDescriptions.Get(info->pipelinename);

	PipelineHandleIndex pipelineInstHandle = -1;

	if (!graph)
	{
		return pipelineInstHandle;
	}

	pipelineInstHandle = pipelineHandles.Allocate();

	if (PipelineHandleIndex() == pipelineInstHandle)
	{
		return pipelineInstHandle;
	}

	PipelineInstanceData* pid = &graph->instanceData;

	PipelineHandle* posStruct = pipelineHandles.Get(pipelineInstHandle);

	CleanInitializePipelineHandle(posStruct);
	
	posStruct->group = GRAPHICSO;
	posStruct->pipelineIdentifierGroup = info->pipelinename;
	posStruct->resourceSetCount = info->descCount;

	uint32_t pushRangeCount = 0;

	int success = 0;

	for (uint32_t i = 0; i < info->descCount; i++)
	{
		ShaderResourceManager* descriptorManager = descriptorManagers.Get(info->descriptorsetid[i].descriptorManagerIndex);

		success = CreateShaderResourceSet(descriptorManager, info->descriptorsetid[i].descriptorSetIndex);

		if (success)
			break;

		posStruct->resourceSets[i] = info->descriptorsetid[i];
		pushRangeCount += descriptorManager->GetConstantBufferCount(info->descriptorsetid[i].descriptorSetIndex);
	}

	if (!success)
	{
		posStruct->pushRangeCount = pushRangeCount;
		posStruct->indexBufferHandle = info->indexBufferHandle;
		posStruct->indexCount = info->indexCount;
		posStruct->vertexBufferHandle = info->vertexBufferHandle;
		posStruct->vertexCount = info->vertexCount;
		posStruct->indirectBufferHandle = info->indirectAllocation;
		posStruct->indirectCountBufferHandle = info->indirectCountAllocation;
		posStruct->instanceCount = info->instanceCount;
		posStruct->indexSize = info->indexSize;
		posStruct->indirectDrawCount = info->indirectDrawCount;

		int renderStateCount = 0;

		for (uint32_t a = 0; a < pid->frameGraphCount; a++)
		{
			AttachmentGraphInstance* graphInstance = attachmentGraphsInstances.Get(pid->frameGraphIndices[a]);

			AttachmentRenderPassInstance* renderPassInstance = &graphInstance->passes[pid->frameGraphRenderPasses[a]];

			renderStateCount += renderPassInstance->maxSampleCount;
		}

		posStruct->numHandles = renderStateCount;
	}
	else
	{
		DestroyPipelineHandle(pipelineInstHandle);
		pipelineInstHandle = -1;
	}

	CompilePipelineData(posStruct);

	return pipelineInstHandle;
}

ShaderComputeLayout* RenderInstance::GetComputeLayout(RenderShaderGraphIndex shaderGraphIndex)
{
	ShaderGraph* graph = shaderGraphs.shaderGraphPtrs.Get(shaderGraphIndex);

	if (!graph)
	{
		return nullptr;
	}

	ShaderMap* map = &graph->shaderMaps[0];

	ShaderDetails* details = shaderGraphs.shaderDetails.Get(map->shaderReference);

	return &details->computeLayout;
}

PipelineHandleIndex RenderInstance::CreateComputePipelineObject(ComputeIntermediaryPipelineInfo* info)
{
	GraphPipelineDescription* graph = graphPipelineDescriptions.Get(info->pipelinename);

	PipelineHandleIndex pipelineInstHandle;

	if (!graph)
	{
		return pipelineInstHandle;
	}

	pipelineInstHandle = pipelineHandles.Allocate();

	if (PipelineHandleIndex() == pipelineInstHandle)
	{
		return pipelineInstHandle;
	}

	PipelineHandle* posStruct = pipelineHandles.Get(pipelineInstHandle);

	CleanInitializePipelineHandle(posStruct);
	
	posStruct->numHandles = 1;
	posStruct->group = COMPUTESO;
	posStruct->pipelineIdentifierGroup = info->pipelinename;
	posStruct->resourceSetCount = info->descCount;
	posStruct->x = info->x;
	posStruct->y = info->y;
	posStruct->z = info->z;
	posStruct->indirectDispatchCommandHandle = info->indirectDispatchAllocation;
	
	uint32_t pushRangeCount = 0;

	int success = 0;

	for (uint32_t i = 0; i < info->descCount; i++)
	{
		ShaderResourceManager* descriptorManager = descriptorManagers.Get(info->descriptorsetid[i].descriptorManagerIndex);
		success = CreateShaderResourceSet(descriptorManager, info->descriptorsetid[i].descriptorSetIndex);

		if (success)
			break;

		posStruct->resourceSets[i] = info->descriptorsetid[i];
		pushRangeCount += descriptorManager->GetConstantBufferCount(info->descriptorsetid[i].descriptorSetIndex);
	}

	posStruct->pushRangeCount = pushRangeCount;

	if (success)
	{
		DestroyPipelineHandle(pipelineInstHandle);
		pipelineInstHandle = -1;
	}

	CompilePipelineData(posStruct);

	return pipelineInstHandle;
}

void RenderInstance::DrawScene(RenderDeviceIndex deviceSelection, GPUCommandStreamIndex commandStreamIndex, uint32_t imageIndex)
{
	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	rhiDevice->container.stagingBufferAllocators[rhiDevice->container.currentFrame].dataAllocator = 0;

	CommandRecorder recorder{};

	uint32_t accumulatorIndex = PopBarrierAccumulator(rhiDevice);

	if (~0ul == accumulatorIndex)
	{
		return;
	}

	BarrierAccumulator* accumulator = &rhiDevice->container.barrierAccumulators[accumulatorIndex];
	
	recorder.accumulator = accumulator;
	recorder.device = rhiDevice;

	GetDriverCommandBufferObject(&recorder, rhiDevice->container.currentCommandBufferIndex[rhiDevice->container.currentFrame]);

	ResetCommandPool(rhiDevice, rhiDevice->container.currentCommandPool[rhiDevice->container.currentFrame]);

	SwapUpdateCommands();

	UploadHostTransfers(&recorder);

	UploadDescriptorsUpdates(&recorder);

	BeginCommandRecording(&recorder);

	if (rhiDevice->container.queriesAreActive)
	{
		ResetDeviceQueries(&recorder, rhiDevice->container.queryPoolIndex, rhiDevice->container.maxQueryResults * rhiDevice->container.currentFrame, rhiDevice->container.maxQueryResults);
	}

	UploadDeviceLocalTransfers(&recorder);

	InvokeTransferCommands(&recorder);

	UploadImageMemoryTransfers(&recorder);

	int commandCountIter = 0;

	GPUCommandStreamAllocator* stream = gpuCommandStreams.Get(commandStreamIndex);

	while (commandCountIter < stream->commandCount)
	{
		GPUCommand* command = &stream->commands[commandCountIter];

		if (command->streamType == GPUCommandStreamType::COMPUTE_QUEUE_COMMANDS)
		{
			WriteDeviceQuery(&recorder, StageBits::COMPUTE_BARRIER, rhiDevice->container.currentFrame);
			
			ComputeQueue* queue = computeQueues.Get(command->commandIndex.indexForComputeQueue);

			for (uint32_t pipeInst = 0; pipeInst < queue->queueCount; pipeInst++)
			{
				PipelineHandleIndex pipelineIndex = queue->pipelines[pipeInst];

				PipelineHandle* handle = pipelineHandles.Get(pipelineIndex);

				GeneratePipelineDescriptorBarriers(&recorder, handle->resourceSets, handle->resourceSetCount, pipelineIndex, rhiDevice->container.currentFrame);

				GenerateComputeDispatchBindingsBarriers(&recorder, handle, pipelineIndex, rhiDevice->container.currentFrame);
			}

			MakeAndBindDriverAccumulatedBarriers(&recorder);

			for (uint32_t pipeInst = 0; pipeInst < queue->queueCount; pipeInst++)
			{
				PipelineHandleIndex pipelineIndex = queue->pipelines[pipeInst];

				PipelineHandle* handle = pipelineHandles.Get(pipelineIndex);

				EntryHandle pipelineTemp = graphPipelineDescriptions.Get(handle->pipelineIdentifierGroup)->pipelineIndices[0];

				BindComputePipelineCmd(&recorder, pipelineTemp);

				for (uint32_t ii = 0; ii < handle->resourceSetCount; ii++)
				{
					ShaderResourceManager* descriptorManager = descriptorManagers.Get(handle->resourceSets[ii].descriptorManagerIndex);

					ShaderResourceDescriptorSetInfo* info = descriptorManager->descriptorSetHandles.Get(handle->resourceSets[ii].descriptorSetIndex);

					BindComputeDescriptorSetsCmd(&recorder, info->descriptorSetHandles, rhiDevice->container.currentFrame, 1, ii, 0, nullptr);
				}

				for (uint32_t ii = 0, jj = 0, constantBufferPerSet = 0; ii < handle->pushRangeCount && jj < handle->resourceSetCount;)
				{
					ShaderResourceManager* descriptorManager = descriptorManagers.Get(handle->resourceSets[jj].descriptorManagerIndex);

					ShaderResourceConstantBuffer* pushArgs = (ShaderResourceConstantBuffer*)descriptorManager->GetConstantBuffer(handle->resourceSets[jj].descriptorSetIndex, constantBufferPerSet++);
					
					if (!pushArgs)
					{
						jj++;
						constantBufferPerSet = 0;
						continue;
					}

					PushConstantsCmd(&recorder, pushArgs->offset, pushArgs->size, pushArgs->stage, pushArgs->data);

					ii++;
				}

				MakeAndBindDriverIntraPassBarriers(&recorder, pipelineIndex);

				switch (handle->compiledPipelineType)
				{
				case INDIRECT_DISPATCH:
				{
					RenderAllocation* indirectBufferAlloc = allocations.Get(handle->indirectDispatchCommandHandle);

					size_t indirectBufferBaseOffset = 0;

					GetAllocationDetails(indirectBufferAlloc, nullptr, &indirectBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

					DispatchIndirectCmd(&recorder, bufferHandles[indirectBufferAlloc->memIndex].bufferHandle, indirectBufferBaseOffset);

					break;
				}
				case DISPATCH:
				{
					DispatchCmd(&recorder, handle->x, handle->y, handle->z);
					break;
				}
				default:
					break;
				}
			}

			ResetIntraBarrierAccumulator(accumulator);
			
			WriteDeviceQuery(&recorder, StageBits::COMPUTE_BARRIER, rhiDevice->container.currentFrame);
		}
		else if (command->streamType == GPUCommandStreamType::ATTACHMENT_COMMANDS)
		{
			AttachmentGraphInstance* currentGraphInstance = attachmentGraphsInstances.Get(command->commandIndex.attachmentGraphIndex);

			for (int i = 0; i < currentGraphInstance->graphLayout->passesCount; i++)
			{
				WriteDeviceQuery(&recorder, StageBits::BEGINNING_OF_PIPE, rhiDevice->container.currentFrame);

				AttachmentRenderPassInstance* rpInst = &currentGraphInstance->passes[i];

				int targetSelection = rpInst->rpType == RenderPassType::SWAPCHAIN_IMAGE_COUNT ? imageIndex : rhiDevice->container.currentFrame;

				int sampleLevelForRenderPass = rpInst->currentSampleCount;

				for (int sp = 0; sp < rpInst->subPassesCount; sp++)
				{
					PipelineQueueIndex possibleQueueIndex = rpInst->graphicsOTQIndex[sp];

					if (PipelineQueueIndex() != possibleQueueIndex)
					{
						RenderQueue* queue = renderTargetQueues.Get(possibleQueueIndex);

						for (uint32_t pipeInst = 0; pipeInst < queue->queueCount; pipeInst++)
						{
							PipelineHandleIndex pipelineIndex = queue->pipelines[pipeInst];

							PipelineHandle* handle = pipelineHandles.Get(pipelineIndex);

							GeneratePipelineDescriptorBarriers(&recorder, handle->resourceSets, handle->resourceSetCount, pipelineIndex, rhiDevice->container.currentFrame);

							GenerateDrawBindingsBarriers(&recorder, handle, rhiDevice->container.currentFrame);
						}

						MakeAndBindDriverAccumulatedBarriers(&recorder);
					}
				}

				RenderTargetInfo* rtInfo = mainRenderTargets.Get(rpInst->baseRenderTarget[sampleLevelForRenderPass]);

				AttachmentInstance* instances = rpInst->attachInst;

				uint32_t clearCount = rpInst->attachInstCount;

				BeginRenderPassCmd(&recorder, rtInfo->driverRenderTargetInfo, targetSelection, instances, clearCount, cacheAllocator);

				SetViewportCmd(&recorder, rtInfo->driverRenderTargetInfo, 0.0f, 1.0f);

				SetScissorCmd(&recorder, rtInfo->driverRenderTargetInfo);

				for (int sp = 0; sp < rpInst->subPassesCount; sp++)
				{
					PipelineQueueIndex possibleQueueIndex = rpInst->graphicsOTQIndex[sp];

					if (PipelineQueueIndex() != possibleQueueIndex)
					{
						RenderQueue* queue = renderTargetQueues.Get(possibleQueueIndex);

						for (uint32_t pipeInst = 0; pipeInst < queue->queueCount; pipeInst++)
						{
							PipelineHandleIndex pipelineIndex = queue->pipelines[pipeInst];

							PipelineHandle* handle = pipelineHandles.Get(pipelineIndex);

							GraphPipelineDescription* pipeDesc = graphPipelineDescriptions.Get(handle->pipelineIdentifierGroup);

							PipelineInstanceData* pid = &pipeDesc->instanceData;

							uint32_t pipelineOffset = 0;

							for (int i = 0; i < pid->frameGraphCount; i++)
							{
								if (command->commandIndex.attachmentGraphIndex == pid->frameGraphIndices[i].index)
								{
									pipelineOffset = pid->frameGraphPipelineIndices[i];
									break;
								}
							}

							EntryHandle pipelineTemp = pipeDesc->pipelineIndices[pipelineOffset + sampleLevelForRenderPass];

							BindGraphicsPipelineCmd(&recorder, pipelineTemp);

							for (uint32_t ii = 0; ii < handle->resourceSetCount; ii++)
							{
								ShaderResourceManager* descriptorManager = descriptorManagers.Get(handle->resourceSets[ii].descriptorManagerIndex);

								ShaderResourceDescriptorSetInfo* info = descriptorManager->descriptorSetHandles.Get(handle->resourceSets[ii].descriptorSetIndex);

								BindGraphicsDescriptorSetsCmd(&recorder, info->descriptorSetHandles, rhiDevice->container.currentFrame, 1, ii, 0, nullptr);
							}


							for (uint32_t ii = 0, jj = 0, constantBufferPerSet = 0; ii < handle->pushRangeCount && jj < handle->resourceSetCount;)
							{
								ShaderResourceManager* descriptorManager = descriptorManagers.Get(handle->resourceSets[ii].descriptorManagerIndex);

								ShaderResourceConstantBuffer* pushArgs = (ShaderResourceConstantBuffer*)descriptorManager->GetConstantBuffer(handle->resourceSets[jj].descriptorSetIndex, constantBufferPerSet++);

								if (!pushArgs)
								{
									jj++;
									constantBufferPerSet = 0;
									continue;
								}

								PushConstantsCmd(&recorder, pushArgs->offset, pushArgs->size, pushArgs->stage, pushArgs->data);

								ii++;
							}

							switch (handle->compiledPipelineType)
							{
							case DRAW_ONLY:
							{
								DrawCmd(&recorder, 0, handle->vertexCount, 0, handle->instanceCount);
								break;
							}
							case VERTEX_ONLY:
							{
								BufferMemoryIndex vertexMemIndex{};
								size_t vertexOffset;

								RenderAllocation* vertexAlloc = allocations.Get(handle->vertexBufferHandle);

								GetAllocationDetails(vertexAlloc, nullptr, &vertexOffset, nullptr, rhiDevice->container.currentFrame);

								BindVertexBufferCmd(&recorder, bufferHandles[vertexMemIndex].bufferHandle, 0, 1, &vertexOffset);

								DrawCmd(&recorder, 0, handle->vertexCount, 0, handle->instanceCount);
								break;
							}
							case INDEX_ONLY:
							{
								BufferMemoryIndex indexMemIndex{};

								size_t indexOffset;

								RenderAllocation* indexAlloc = allocations.Get(handle->indexBufferHandle);

								indexMemIndex = indexAlloc->memIndex;

								GetAllocationDetails(indexAlloc, nullptr, &indexOffset, nullptr, rhiDevice->container.currentFrame);

								BindIndexBufferCmd(&recorder, bufferHandles[indexMemIndex].bufferHandle, indexOffset, handle->indexSize);

								DrawIndexedCmd(&recorder, handle->indexCount, handle->instanceCount, 0, 0, 0);

								break;
							}
							case INDEX_VERTEX:
							{
								size_t indexOffset, vertexOffset;

								RenderAllocation* indexAlloc = allocations.Get(handle->indexBufferHandle);

								GetAllocationDetails(indexAlloc, nullptr, &indexOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* vertexAlloc = allocations.Get(handle->vertexBufferHandle);

								GetAllocationDetails(vertexAlloc, nullptr, &vertexOffset, nullptr, rhiDevice->container.currentFrame);

								BindVertexBufferCmd(&recorder, bufferHandles[vertexAlloc->memIndex].bufferHandle, 0, 1, &vertexOffset);

								BindIndexBufferCmd(&recorder, bufferHandles[indexAlloc->memIndex].bufferHandle, indexOffset, handle->indexSize);

								DrawIndexedCmd(&recorder, handle->indexCount, handle->instanceCount, 0, 0, 0);

								break;
							}
							case INDIRECT:
							{
								size_t indirectBufferBaseOffset;

								RenderAllocation* indirectBufferAlloc = allocations.Get(handle->indirectBufferHandle);

								GetAllocationDetails(indirectBufferAlloc, nullptr, &indirectBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

								DrawIndirectCmd(&recorder, bufferHandles[indirectBufferAlloc->memIndex].bufferHandle, handle->indirectDrawCount, indirectBufferBaseOffset);

								break;
							}
							case INDIRECT_VERTEX:
							{
								size_t indirectBufferBaseOffset, vertexOffset;

								RenderAllocation* indirectBufferAlloc = allocations.Get(handle->indirectBufferHandle);

								GetAllocationDetails(indirectBufferAlloc, nullptr, &indirectBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* vertexAlloc = allocations.Get(handle->vertexBufferHandle);

								GetAllocationDetails(vertexAlloc, nullptr, &vertexOffset, nullptr, rhiDevice->container.currentFrame);

								BindVertexBufferCmd(&recorder, bufferHandles[vertexAlloc->memIndex].bufferHandle, 0, 1, &vertexOffset);

								DrawIndirectCmd(&recorder, bufferHandles[indirectBufferAlloc->memIndex].bufferHandle, handle->indirectDrawCount, indirectBufferBaseOffset);

								break;
							}
							case INDIRECT_INDEX:
							{
								size_t indirectBufferBaseOffset, indexOffset;

								RenderAllocation* indirectBufferAlloc = allocations.Get(handle->indirectBufferHandle);

								GetAllocationDetails(indirectBufferAlloc, nullptr, &indirectBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* indexAlloc = allocations.Get(handle->indexBufferHandle);

								GetAllocationDetails(indexAlloc, nullptr, &indexOffset, nullptr, rhiDevice->container.currentFrame);

								BindIndexBufferCmd(&recorder, bufferHandles[indexAlloc->memIndex].bufferHandle, indexOffset, handle->indexSize);

								DrawIndexedIndirectCmd(&recorder, bufferHandles[indirectBufferAlloc->memIndex].bufferHandle, handle->indirectDrawCount, indirectBufferBaseOffset);

								break;
							}
							case INDIRECT_VERTEX_INDEX:
							{
								size_t indirectBufferBaseOffset, vertexOffset, indexOffset;

								RenderAllocation* indirectBufferAlloc = allocations.Get(handle->indirectBufferHandle);

								GetAllocationDetails(indirectBufferAlloc, nullptr, &indirectBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* vertexAlloc = allocations.Get(handle->vertexBufferHandle);

								GetAllocationDetails(vertexAlloc, nullptr, &vertexOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* indexAlloc = allocations.Get(handle->indexBufferHandle);

								GetAllocationDetails(indexAlloc, nullptr, &indexOffset, nullptr, rhiDevice->container.currentFrame);

								BindVertexBufferCmd(&recorder, bufferHandles[vertexAlloc->memIndex].bufferHandle, 0, 1, &vertexOffset);

								BindIndexBufferCmd(&recorder, bufferHandles[indexAlloc->memIndex].bufferHandle, indexOffset, handle->indexSize);

								DrawIndexedIndirectCmd(&recorder, bufferHandles[indirectBufferAlloc->memIndex].bufferHandle, handle->indirectDrawCount, indirectBufferBaseOffset);

								break;
							}
							case INDIRECT_COUNT:
							{
								size_t indirectBufferBaseOffset, indirectCountBufferBaseOffset;

								RenderAllocation* indirectBufferAlloc = allocations.Get(handle->indirectBufferHandle);

								GetAllocationDetails(indirectBufferAlloc, nullptr, &indirectBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* indirectCountBufferAlloc = allocations.Get(handle->indirectCountBufferHandle);

								GetAllocationDetails(indirectCountBufferAlloc, nullptr, &indirectCountBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

								DrawIndirectCountCmd(&recorder,
									bufferHandles[indirectBufferAlloc->memIndex].bufferHandle,
									bufferHandles[indirectCountBufferAlloc->memIndex].bufferHandle,
									indirectBufferBaseOffset,
									indirectCountBufferBaseOffset,
									handle->indirectDrawCount);

								break;
							}
							case INDIRECT_COUNT_VERTEX:
							{
								size_t indirectBufferBaseOffset, indirectCountBufferBaseOffset, vertexOffset;

								RenderAllocation* indirectBufferAlloc = allocations.Get(handle->indirectBufferHandle);

								GetAllocationDetails(indirectBufferAlloc, nullptr, &indirectBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* indirectCountBufferAlloc = allocations.Get(handle->indirectCountBufferHandle);

								GetAllocationDetails(indirectCountBufferAlloc, nullptr, &indirectCountBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* vertexAlloc = allocations.Get(handle->vertexBufferHandle);

								GetAllocationDetails(vertexAlloc, nullptr, &vertexOffset, nullptr, rhiDevice->container.currentFrame);

								BindVertexBufferCmd(&recorder, bufferHandles[vertexAlloc->memIndex].bufferHandle, 0, 1, &vertexOffset);

								DrawIndirectCountCmd(&recorder,
									bufferHandles[indirectBufferAlloc->memIndex].bufferHandle,
									bufferHandles[indirectCountBufferAlloc->memIndex].bufferHandle,
									indirectBufferBaseOffset,
									indirectCountBufferBaseOffset,
									handle->indirectDrawCount);

								break;
							}
							case INDIRECT_COUNT_INDEX:
							{
								size_t indirectBufferBaseOffset, indirectCountBufferBaseOffset, indexOffset;

								RenderAllocation* indirectBufferAlloc = allocations.Get(handle->indirectBufferHandle);

								GetAllocationDetails(indirectBufferAlloc, nullptr, &indirectBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* indirectCountBufferAlloc = allocations.Get(handle->indirectCountBufferHandle);

								GetAllocationDetails(indirectCountBufferAlloc, nullptr, &indirectCountBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* indexAlloc = allocations.Get(handle->indexBufferHandle);

								GetAllocationDetails(indexAlloc, nullptr, &indexOffset, nullptr, rhiDevice->container.currentFrame);

								BindIndexBufferCmd(&recorder, bufferHandles[indexAlloc->memIndex].bufferHandle, indexOffset, handle->indexSize);

								DrawIndexedIndirectCountCmd(&recorder,
									bufferHandles[indirectBufferAlloc->memIndex].bufferHandle,
									bufferHandles[indirectCountBufferAlloc->memIndex].bufferHandle,
									indirectBufferBaseOffset,
									indirectCountBufferBaseOffset,
									handle->indirectDrawCount);

								break;
							}
							case INDIRECT_COUNT_VERTEX_INDEX:
							{
								size_t indirectBufferBaseOffset, indirectCountBufferBaseOffset, indexOffset, vertexOffset;

								RenderAllocation* indirectBufferAlloc = allocations.Get(handle->indirectBufferHandle);

								GetAllocationDetails(indirectBufferAlloc, nullptr, &indirectBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* indirectCountBufferAlloc = allocations.Get(handle->indirectCountBufferHandle);

								GetAllocationDetails(indirectCountBufferAlloc, nullptr, &indirectCountBufferBaseOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* indexAlloc = allocations.Get(handle->indexBufferHandle);

								GetAllocationDetails(indexAlloc, nullptr, &indexOffset, nullptr, rhiDevice->container.currentFrame);

								RenderAllocation* vertexAlloc = allocations.Get(handle->vertexBufferHandle);

								GetAllocationDetails(vertexAlloc, nullptr, &vertexOffset, nullptr, rhiDevice->container.currentFrame);

								BindVertexBufferCmd(&recorder, bufferHandles[vertexAlloc->memIndex].bufferHandle, 0, 1, &vertexOffset);

								BindIndexBufferCmd(&recorder, bufferHandles[indexAlloc->memIndex].bufferHandle, indexOffset, handle->indexSize);

								DrawIndexedIndirectCountCmd(&recorder,
									bufferHandles[indirectBufferAlloc->memIndex].bufferHandle,
									bufferHandles[indirectCountBufferAlloc->memIndex].bufferHandle,
									indirectBufferBaseOffset,
									indirectCountBufferBaseOffset,
									handle->indirectDrawCount);

								break;
							}
							default:
							{
								break;
							}
							}

							
						}
					}

					if (sp + 1 < rpInst->subPassesCount)
					{
						NextSubPass(&recorder);
					}
				}

				EndRenderPassCmd(&recorder);

				WriteDeviceQuery(&recorder, StageBits::END_OF_PIPE, rhiDevice->container.currentFrame);
			}
		}

		commandCountIter++;
	}

	ReturnBarrierAccumulator(rhiDevice, accumulatorIndex);

	EndCommandRecording(&recorder);
}

void RenderInstance::IncreaseMSAA(AttachmentGraphInstanceIndex frameGraph, int renderPassIndex)
{
	AttachmentGraphInstance* graphInstance = attachmentGraphsInstances.Get(frameGraph);

	if (graphInstance)
	{
		if (renderPassIndex < graphInstance->graphLayout->passesCount)
		{
			AttachmentRenderPassInstance* passInstance = &graphInstance->passes[renderPassIndex];

			int next = passInstance->currentSampleCount + 1;

			if (next < passInstance->maxSampleCount)
				passInstance->currentSampleCount = next;
		}
	}
}

void RenderInstance::DecreaseMSAA(AttachmentGraphInstanceIndex frameGraph, int renderPassIndex)
{
	AttachmentGraphInstance* graphInstance = attachmentGraphsInstances.Get(frameGraph);

	if (graphInstance)
	{
		if (renderPassIndex < graphInstance->graphLayout->passesCount)
		{
			AttachmentRenderPassInstance* passInstance = &graphInstance->passes[renderPassIndex];

			int next = passInstance->currentSampleCount - 1;

			if (next >= 0)
				passInstance->currentSampleCount = next;
		}
	}
}

void RenderInstance::ResetCommandList(GPUCommandStreamIndex commandStreamIndex)
{
	GPUCommandStreamAllocator* stream = gpuCommandStreams.Get(commandStreamIndex);

	if (stream)
	{
		stream->commandCount = 0;
		return;
	}

	internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("ResetCommandList: invalid command stream index"));
}

void RenderInstance::CreateGraphicsQueueForAttachments(AttachmentGraphInstanceIndex frameGraphIndex, int renderPassIndex, int subPassIndex)
{
	AttachmentGraphInstance* graphInstance = attachmentGraphsInstances.Get(frameGraphIndex);

	AttachmentRenderPassInstance* passInstance = &graphInstance->passes[renderPassIndex];

	passInstance->graphicsOTQIndex[subPassIndex] = renderTargetQueues.Allocate();

	if (PipelineQueueIndex() != passInstance->graphicsOTQIndex[subPassIndex])
	{
		return;
	}

	CleanInitializeRenderTargetQueue(renderTargetQueues.Get(passInstance->graphicsOTQIndex[subPassIndex]));
}

PipelineQueueIndex RenderInstance::CreateComputeQueue()
{
	PipelineQueueIndex computeQueue = computeQueues.Allocate();

	if (PipelineQueueIndex() != computeQueue)
	{
		CleanInitializeComputeQueue(computeQueues.Get(computeQueue));
	}

	return computeQueue;
}

void RenderInstance::AddComputeCommandQueue(GPUCommandStreamIndex commandStreamIndex, PipelineQueueIndex handleIndex)
{
	GPUCommandStreamAllocator* stream = gpuCommandStreams.Get(commandStreamIndex);

	if (stream)
	{
		if (stream->commandCount == stream->maxCommandCount)
		{
			internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("AddCommandQueue: current count is at max"));
			return;
		}

		GPUCommand* command = &stream->commands[stream->commandCount++];

		command->commandIndex.indexForComputeQueue = handleIndex;
		command->streamType = GPUCommandStreamType::COMPUTE_QUEUE_COMMANDS;

		return;
	}

	internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("AddCommandQueue: invalid command stream index"));
}

void RenderInstance::AddAttachmentCommandQueue(GPUCommandStreamIndex commandStreamIndex, AttachmentGraphInstanceIndex handleIndex)
{
	GPUCommandStreamAllocator* stream = gpuCommandStreams.Get(commandStreamIndex);

	if (stream)
	{
		if (stream->commandCount == stream->maxCommandCount)
		{
			internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("AddCommandQueue: current count is at max"));
			return;
		}

		GPUCommand* command = &stream->commands[stream->commandCount++];

		command->commandIndex.attachmentGraphIndex = handleIndex;
		command->streamType = GPUCommandStreamType::ATTACHMENT_COMMANDS;

		return;
	}

	internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("AddCommandQueue: invalid command stream index"));
}

GPUCommandStreamIndex RenderInstance::CreateGPUCommandStream(int maxGPUCommandCount)
{
	GPUCommandStreamIndex gpuCommandsIndex = gpuCommandStreams.Allocate();

	if (GPUCommandStreamIndex() == gpuCommandsIndex)
	{
		return gpuCommandsIndex;
	}

	GPUCommandStreamAllocator* stream = gpuCommandStreams.Get(gpuCommandsIndex);

	CleanInitializeGpuCommandStream(stream);

	stream->maxCommandCount = maxGPUCommandCount;
	stream->commands = (GPUCommand*)AllocateFromStorageAllocator(sizeof(GPUCommand) * maxGPUCommandCount);

	if (!stream->commands)
	{
		DestroyGpuCommandStream(gpuCommandsIndex);
		return {};
	}

	return gpuCommandsIndex;
}

void RenderInstance::EndFrame(RenderDeviceIndex deviceSelection, GPUCommandStreamIndex commandStreamIndex)
{
	char StringBuffer[512];

	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	int commandCountIter = 0;

	GPUCommandStreamAllocator* stream = gpuCommandStreams.Get(commandStreamIndex);

	if (rhiDevice->container.queriesAreActive)
	{
		int queryOffset = 0;

		while (commandCountIter < stream->commandCount)
		{
			GPUCommand* command = &stream->commands[commandCountIter];

			const char* passDesc = "Undefined pass : ";

			int queryCount = 0;

			if (command->streamType == GPUCommandStreamType::COMPUTE_QUEUE_COMMANDS)
			{
				passDesc = "Compute Pass : ";

				queryCount = 2;
			}
			else if (command->streamType == GPUCommandStreamType::ATTACHMENT_COMMANDS)
			{
				AttachmentGraphInstance* currentGraphInstance = attachmentGraphsInstances.Get(command->commandIndex.attachmentGraphIndex);

				queryCount = (2 * currentGraphInstance->graphLayout->passesCount);

				passDesc = "Render Pass : ";
			}

			if (rhiDevice->container.previousFrame < rhiDevice->container.maxFramesInFlight && (rhiDevice->container.queryCounts[rhiDevice->container.previousFrame] >= queryOffset + queryCount))
			{
				ReadBackQueryResults(
					rhiDevice,
					rhiDevice->container.queryPoolIndex,
					(rhiDevice->container.maxQueryResults * rhiDevice->container.previousFrame) + queryOffset,
					queryCount,
					rhiDevice->container.queryResults,
					sizeof(uint32_t) * rhiDevice->container.maxQueryResults,
					sizeof(uint32_t),
					1
				);

				for (uint32_t i = 0; i < queryCount; i += 2)
				{
					double timeNs = (rhiDevice->container.queryResults[i + 1] - rhiDevice->container.queryResults[i]) * rhiDevice->container.relatedPhysDeviceInfo->deviceTimeStampPeriodNS;

					double timeMs = timeNs / 1e6;

					int actualSize = snprintf(StringBuffer, 512, "%s Time to run pass: %lf", passDesc, timeMs);

					internalRendererLogger->AddLogMessage(LOGINFO, StringBuffer, actualSize);
				}
			}

			queryOffset += queryCount;

			commandCountIter++;
		}

		if (rhiDevice->container.previousFrame < rhiDevice->container.maxFramesInFlight)
		{
			rhiDevice->container.queryCounts[rhiDevice->container.previousFrame] = 0;
		}

		commandCountIter = 0;
	}

	while (commandCountIter < stream->commandCount)
	{
		GPUCommand* command = &stream->commands[commandCountIter++];

		if (command->streamType == GPUCommandStreamType::COMPUTE_QUEUE_COMMANDS)
		{
			ComputeQueue* computeQueue = computeQueues.Get(command->commandIndex.indexForComputeQueue);

			computeQueue->queueCount = 0;
		}
		else if (command->streamType == GPUCommandStreamType::ATTACHMENT_COMMANDS)
		{
			AttachmentGraphInstance* currentGraphInstance = attachmentGraphsInstances.Get(command->commandIndex.attachmentGraphIndex);

			for (int i = 0; i < currentGraphInstance->graphLayout->passesCount; i++)
			{
				for (int sp = 0; sp < currentGraphInstance->passes[i].subPassesCount; sp++)
				{
					if (PipelineQueueIndex() != currentGraphInstance->passes[i].graphicsOTQIndex[sp])
					{
						RenderQueue* queue = renderTargetQueues.Get(currentGraphInstance->passes[i].graphicsOTQIndex[sp]);

						queue->queueCount = 0;
					}
				}
			}
		}
	}

	cacheAllocator->Reset();

	rhiDevice->container.previousFrame = rhiDevice->container.currentFrame;
	rhiDevice->container.currentFrame = (rhiDevice->container.currentFrame + 1) % rhiDevice->container.maxFramesInFlight;
}

void RenderInstance::WriteDeviceQuery(CommandRecorder* recorder, PipelineStage stage, uint32_t currentFrame)
{
	if (recorder->device->container.queriesAreActive)
	{
		int queryBase = recorder->device->container.maxQueryResults * currentFrame;

		WriteTimeStamp(recorder, recorder->device->container.queryPoolIndex, recorder->device->container.queryCounts[currentFrame] + queryBase, stage);

		recorder->device->container.queryCounts[currentFrame] += 1;
	}
}

void RenderInstance::ToggleDeviceQueries(RenderDeviceIndex mainDeviceSelection)
{
	RHIDevice* device = GetDeviceHandle(mainDeviceSelection);

	device->container.queriesAreActive ^= 1;
}

int RenderInstance::AddPipelineToRPGraphicsQueue(PipelineHandleIndex psoIndex, AttachmentGraphInstanceIndex frameGraphIndex, int renderPass, int subPassIndex)
{
	AttachmentGraphInstance* currentGraphInstance = attachmentGraphsInstances.Get(frameGraphIndex);

	if (currentGraphInstance)
	{
		if (renderPass < currentGraphInstance->graphLayout->passesCount)
		{
			AttachmentRenderPassInstance* rendPassInst = &currentGraphInstance->passes[renderPass];

			if (PipelineQueueIndex() != rendPassInst->graphicsOTQIndex[subPassIndex])
			{
				RenderQueue* queue = renderTargetQueues.Get(rendPassInst->graphicsOTQIndex[subPassIndex]);

				if (queue->queueCount < MAX_QUEUE_ENTRIES)
				{
					queue->pipelines[queue->queueCount++] = psoIndex;

					return 0;
				}
			}
			else
			{
				internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("AddPipelineToRPGraphicsQueue : no graphics queue created for this render pass"));
			}
		}
	}

	internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("AddPipelineToRPGraphicsQueue : incorrect parameter passed to function"));

	return -1;
}

int RenderInstance::AddPipelineToComputeQueue(PipelineQueueIndex queueIndex, PipelineHandleIndex psoIndex)
{
	ComputeQueue* queue = computeQueues.Get(queueIndex);

	if (queue)
	{
		if (queue->queueCount < MAX_QUEUE_ENTRIES)
		{
			queue->pipelines[queue->queueCount++] = psoIndex;
			return 0;
		}
	}

	internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("AddPipelineToComputeQueue : incorrect parameter passed to function"));

	return -1;
}

int RenderInstance::ReadData(AllocationInstanceIndex handle, void* dest, int size, int offset)
{
	RenderAllocation* allocation = allocations.Get(handle);

	if (!allocation)
	{
		return -1;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(allocation->deviceIndex);

	size_t allocOffset = 0;

	MemoryType type = HOST_MEMORY_TYPE;

	type = bufferHandles[allocation->memIndex].type;

	if (!(type & (MemoryTypeBits::HOST_MEMORY_TYPE | MemoryTypeBits::HOST_MEMORY_COHERENT_TYPE)))
	{
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("ReadData: Non readable memory from CPU"));
		return -1;
	}

	allocOffset = allocation->offset;

	EntryHandle index = bufferHandles[allocation->memIndex].bufferHandle;

	int readRet = ReadDriverHostData(rhiDevice, index,  dest, size, allocOffset+offset);

	if (readRet)
	{
		GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("ReadData: driver read failed"));
	}

	return readRet;
}

int RenderInstance::UpdateDriverMemory(void* data, AllocationInstanceIndex allocationIndex, int size, int allocOffset, TransferType transferType)
{
	RenderAllocation* alloc = allocations.Get(allocationIndex);

	if (!alloc)
	{
		return -1;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(alloc->deviceIndex);

	int oneStrideSize = alloc->requestedSize * alloc->structureCopies;

	if (
		allocOffset < 0 ||
		size < 0 ||
		oneStrideSize <= allocOffset  || 
		oneStrideSize < size || 
		oneStrideSize < (allocOffset + size))
	{
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("UpdateDriverMemory : Bad arguments to function"));
		return -1;
	}

	void* outData = data;

	int copies = 1;

	RenderDriverUpdateCommandMemory* rducm = (RenderDriverUpdateCommandMemory*)updateCommandBuffers[currentUpdateCommandBuffer]->Allocate(sizeof(RenderDriverUpdateCommandMemory));

	if (!rducm)
	{
		return -1;
	}

	if (transferType == TransferType::CACHED)
	{
		outData = updateCommandsCache->Allocate(size, 16);
		memcpy(outData, data, size);
	}

	if (alloc->allocType == AllocationType::PERFRAME)
	{
		copies = rhiDevice->container.maxFramesInFlight;
	}

	rducm->allocationIndex = allocationIndex;
	rducm->allocOffset = allocOffset;
	rducm->copiesWithin = copies;
	rducm->size = size;
	rducm->data = outData;
	rducm->updateType = DriverUpdateType::MEMORYUPDATE;

	return 0;
}

int RenderInstance::UpdateImageMemory(void* data, TextureIndex textureIndex, size_t totalSize, int width, int height, int mipLevels, int mipStart, int layerCount, int layerStart, ImageViewAspectMask mask)
{
	if (!textureResourceHandles.Get(textureIndex))
	{
		return -1;
	}

	RenderDriverUpdateCommandImage* rduci = (RenderDriverUpdateCommandImage*)updateCommandBuffers[currentUpdateCommandBuffer]->Allocate(sizeof(RenderDriverUpdateCommandImage));

	if (!rduci)
	{
		return -1;
	}

	rduci->imageDataContext.cmdMemory.pad1 = COMMAND_IMAGE_FILE_TYPE;
	rduci->imageDataContext.cmdMemory.data = data;
	rduci->height = height;
	rduci->mipLevels = mipLevels;
	rduci->width = width;
	rduci->layersCount = layerCount;
	rduci->textureIndex = textureIndex;
	rduci->updateType = DriverUpdateType::IMAGEMEMORYUPDATE;
	rduci->imageDataContext.cmdMemory.totalSize = totalSize;
	rduci->mask = mask;
	rduci->mipStart = mipStart;
	rduci->layerStart = layerStart;

	return 0;
}

int RenderInstance::UpdateImageMemory(TextureIndex textureIndex, OSFileHandle fileHandle, int width, int height, int mipLevels, int mipStart, int layerCount, int layerStart, ImageViewAspectMask mask)
{
	if (!textureResourceHandles.Get(textureIndex))
	{
		return -1;
	}

	RenderDriverUpdateCommandImage* rduci = (RenderDriverUpdateCommandImage*)updateCommandBuffers[currentUpdateCommandBuffer]->Allocate(sizeof(RenderDriverUpdateCommandImage));

	if (!rduci)
	{
		return -1;
	}

	
	rduci->imageDataContext.cmdFile.fileHandle = fileHandle;
	rduci->height = height;
	rduci->mipLevels = mipLevels;
	rduci->width = width;
	rduci->layersCount = layerCount;
	rduci->textureIndex = textureIndex;
	rduci->updateType = DriverUpdateType::IMAGEMEMORYUPDATE;
	rduci->mask = mask;
	rduci->mipStart = mipStart;
	rduci->layerStart = layerStart;

	return 0;
}

int RenderInstance::InsertTransferCommand(AllocationInstanceIndex allocationIndex, int size, int allocOffset, uint32_t fillValue)
{
	RenderAllocation* alloc = allocations.Get(allocationIndex);

	if (!alloc)
	{
		return -1;
	}

	RHIDevice* rhiDevice = GetDeviceHandle(alloc->deviceIndex);

	int oneStrideSize = alloc->requestedSize * alloc->structureCopies;

	if (oneStrideSize <= allocOffset || oneStrideSize < size)
	{
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("UpdateDriverMemory : Bad arguments to function"));
		return -1;
	}

	RenderDriverUpdateCommandFill* rducf = (RenderDriverUpdateCommandFill*)updateCommandBuffers[currentUpdateCommandBuffer]->Allocate(sizeof(RenderDriverUpdateCommandFill));

	if (!rducf)
	{
		return -1;
	}

	int copies = 1;

	if (alloc->allocType == AllocationType::PERFRAME)
	{
		copies = rhiDevice->container.maxFramesInFlight;
	}

	rducf->allocationIndex = allocationIndex;
	rducf->allocOffset = allocOffset;
	rducf->fillValue = fillValue;
	rducf->size = size;
	rducf->updateType = DriverUpdateType::TRANSFERCOMMAND;
	rducf->copiesWithin = copies;

	return 0;
}

int RenderInstance::UpdateShaderResourceArray(ShaderResourceSetHandle handle, int bindingindex, ShaderResourceType type, DeviceHandleArrayUpdate* resourceArrayData)
{
	ShaderResourceManager* descriptorManager = descriptorManagers.Get(handle.descriptorManagerIndex);

	if (!descriptorManager)
	{
		return -1;
	}

	ShaderResourceDescriptorSetInfo* info = descriptorManager->descriptorSetHandles.Get(handle.descriptorSetIndex);

	ShaderResourceSet* set = &info->shaderResourceSetInfo;

	int argSize = 0;

	void* argData = nullptr;

	int resCount = resourceArrayData->resourceCount;

	switch (type)
	{
	case ShaderResourceType::SAMPLER3D:
	case ShaderResourceType::SAMPLER2D:
	case ShaderResourceType::SAMPLERSTATE:
	case ShaderResourceType::IMAGE2D:
	case ShaderResourceType::SAMPLERCUBE:
	{
		DeviceHandleArrayUpdate* cachedUpdate = (DeviceHandleArrayUpdate*)(updateCommandsCache->Allocate(sizeof(DeviceHandleArrayUpdate)));

		int sizeOfUnderLyingStruct = sizeof(int);

		switch (resourceArrayData->updateType)
		{
		case DeviceHandleArrayUpdateType::TEXTURE_VIEW_UPDATE:
			sizeOfUnderLyingStruct = sizeof(DeviceHandleArrayUpdateTextureView);
			break;
		case DeviceHandleArrayUpdateType::TEXTURE_VIEW_SAMPLER_UPDATE:
			sizeOfUnderLyingStruct = sizeof(DeviceHandleArrayUpdateTextureViewSampler);
			break;
		case DeviceHandleArrayUpdateType::SAMPLER_UPDATE:
		default:
			break;
		}
		
		cachedUpdate->updateType = resourceArrayData->updateType;
		cachedUpdate->resourceDstBegin = resourceArrayData->resourceDstBegin;
		cachedUpdate->resourceCount = resCount;
		cachedUpdate->resourceHandles = updateCommandsCache->Allocate(sizeOfUnderLyingStruct * resCount);
		
		memcpy(cachedUpdate->resourceHandles, resourceArrayData->resourceHandles, sizeOfUnderLyingStruct * resCount);
		
		argData = cachedUpdate;
		argSize = (sizeOfUnderLyingStruct * resCount) + sizeof(DeviceHandleArrayUpdate);
		break;
	}
	default:
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("UpdateShaderResourceArray : Invalid Descriptor type passed"));
		return -1;
	}

	RenderDriverUpdateCommandResource* rducr = (RenderDriverUpdateCommandResource*)updateCommandBuffers[currentUpdateCommandBuffer]->Allocate(sizeof(RenderDriverUpdateCommandResource));

	if (!rducr)
	{
		return -1;
	}

	rducr->bindingindex = bindingindex;
	rducr->updateType = DriverUpdateType::RESOURCEUPDATE;
	rducr->descriptorIdManagerIndex = PACK_DESCRIPTOR_MANAGER_INDEX(handle.descriptorManagerIndex.index) | PACK_DESCRIPTOR_SET_INDEX(handle.descriptorSetIndex.index);
	rducr->type = type;
	rducr->cachedDataSize = argSize;
	rducr->data = argData;
	rducr->copies = set->setCount;

	return 0;
}


int RenderInstance::UpdateBufferResourceArray(ShaderResourceSetHandle handle, int bindingindex, ShaderResourceType type, BufferArrayUpdate* resourceArrayData)
{
	ShaderResourceManager* descriptorManager = descriptorManagers.Get(handle.descriptorManagerIndex);

	if (!descriptorManager)
	{
		return -1;
	}
	ShaderResourceDescriptorSetInfo* info = descriptorManager->descriptorSetHandles.Get(handle.descriptorSetIndex);

	ShaderResourceSet* set = &info->shaderResourceSetInfo;

	int argSize = 0;

	void* argData = nullptr;

	int resCount = resourceArrayData->allocationCount;

	switch (type)
	{
	case ShaderResourceType::STORAGE_BUFFER:
	case ShaderResourceType::UNIFORM_BUFFER:
	case ShaderResourceType::BUFFER_VIEW:
	{
		BufferArrayUpdate* cachedUpdate = (BufferArrayUpdate*)(updateCommandsCache->Allocate(sizeof(BufferArrayUpdate)));

		cachedUpdate->resourceDstBegin = resourceArrayData->resourceDstBegin;
		cachedUpdate->allocationCount = resCount;
		cachedUpdate->allocationIndices = (AllocationInstanceIndex*)(updateCommandsCache->Allocate(sizeof(AllocationInstanceIndex) * resCount));

		memcpy(cachedUpdate->allocationIndices, resourceArrayData->allocationIndices, sizeof(int) * resCount);

		argData = cachedUpdate;
		argSize = (sizeof(int) * resCount) + sizeof(BufferArrayUpdate);
		break;
	}
	default:
		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("UpdateBufferResourceArray : Invalid Descriptor type passed"));
		return -1;
	}

	RenderDriverUpdateCommandResource* rducr = (RenderDriverUpdateCommandResource*)updateCommandBuffers[currentUpdateCommandBuffer]->Allocate(sizeof(RenderDriverUpdateCommandResource));

	if (!rducr)
	{
		return -1;
	}

	rducr->bindingindex = bindingindex;
	rducr->updateType = DriverUpdateType::RESOURCEUPDATE;
	rducr->descriptorIdManagerIndex = PACK_DESCRIPTOR_MANAGER_INDEX(handle.descriptorManagerIndex.index) | PACK_DESCRIPTOR_SET_INDEX(handle.descriptorSetIndex.index);
	rducr->type = type;
	rducr->cachedDataSize = argSize;
	rducr->data = argData;
	rducr->copies = set->setCount;

	return 0;
}

void RenderInstance::SwapUpdateCommands()
{
	int drainBuffer = currentUpdateCommandBuffer;

	currentUpdateCommandBuffer = (currentUpdateCommandBuffer ^ 1);

	RenderDriverUpdateCommandHeader* header = (RenderDriverUpdateCommandHeader*)updateCommandBuffers[drainBuffer]->dataHead;

	size_t currentSize = updateCommandBuffers[drainBuffer]->dataAllocator.load();

	while (currentSize)
	{
		switch (header->updateType)
		{
		case DriverUpdateType::RESOURCEUPDATE:
		{
			RenderDriverUpdateCommandResource* rducr = (RenderDriverUpdateCommandResource*)header;

			int descriptorManager = UNPACK_DESCRIPTOR_MANAGER_INDEX(rducr->descriptorIdManagerIndex);

			int descriptorId = UNPACK_DESCRIPTOR_SET_INDEX(rducr->descriptorIdManagerIndex);

			descriptorUpdatePool.Create(descriptorManager, descriptorId, rducr->bindingindex, rducr->type, rducr->data, rducr->cachedDataSize, rducr->copies);
			header = rducr->GetNext();
			currentSize -= sizeof(RenderDriverUpdateCommandResource);
			break;
		}
		case DriverUpdateType::TRANSFERCOMMAND:
		{
			RenderDriverUpdateCommandFill* rducf = (RenderDriverUpdateCommandFill*)header;
			transferCommandPool.Create(rducf->allocationIndex,  rducf->size, rducf->allocOffset, rducf->fillValue, rducf->copiesWithin);
			header = rducf->GetNext();
			currentSize -= sizeof(RenderDriverUpdateCommandFill);
			break;
		}
		case DriverUpdateType::IMAGEMEMORYUPDATE:
		{
			RenderDriverUpdateCommandImage* rduci = (RenderDriverUpdateCommandImage*)header;

			if (rduci->imageDataContext.cmdMemory.pad1 == COMMAND_IMAGE_FILE_TYPE)
			{
				imageMemoryUpdateManager.Create(rduci->imageDataContext.cmdMemory.data, rduci->textureIndex, rduci->imageDataContext.cmdMemory.totalSize, rduci->width, rduci->height, rduci->mipLevels, rduci->layersCount, rduci->mipStart, rduci->layerStart, rduci->mask);
			}
			else
			{
				imageMemoryUpdateManager.Create(rduci->textureIndex, rduci->imageDataContext.cmdFile.fileHandle, rduci->width, rduci->height, rduci->mipLevels, rduci->layersCount, rduci->mipStart, rduci->layerStart, rduci->mask);
			}

			header = rduci->GetNext();
			currentSize -= sizeof(RenderDriverUpdateCommandImage);
			break;
		}
		case DriverUpdateType::MEMORYUPDATE:
		{
			RenderDriverUpdateCommandMemory* rducm = (RenderDriverUpdateCommandMemory*)header;

			RenderAllocation* alloc = allocations.Get(rducm->allocationIndex);

			MemoryType bufType = bufferHandles[alloc->memIndex].type;

			if (bufType & (MemoryTypeBits::HOST_MEMORY_TYPE | MemoryTypeBits::HOST_MEMORY_COHERENT_TYPE))
			{
				driverHostMemoryUpdater.Create(rducm->data, rducm->size, rducm->allocationIndex, rducm->allocOffset, rducm->copiesWithin);
			}
			else if (bufType & MemoryTypeBits::DEVICE_MEMORY_TYPE)
			{
				driverDeviceMemoryUpdater.Create(rducm->data, rducm->size, rducm->allocationIndex, rducm->allocOffset, rducm->copiesWithin);
			}

			header = rducm->GetNext();
			currentSize -= sizeof(RenderDriverUpdateCommandMemory);

			break;
		}
		}
	}

	updateCommandBuffers[drainBuffer]->Reset();
}


int RenderInstance::UploadFrameAttachmentResource(AttachmentGraphInstanceIndex frameGraph, int resourceIndex, int perTextureViewIndex, ShaderResourceSetHandle handle, int bindingIndex, int textureStart)
{
	AttachmentGraphInstance* currentGraphInstance = attachmentGraphsInstances.Get(frameGraph);

	if (currentGraphInstance)
	{
		if (resourceIndex < currentGraphInstance->graphLayout->perGraphResourceCount)
		{
			int imageCount = currentGraphInstance->graphResourceInstances[resourceIndex].imageCount;

			DeviceHandleArrayUpdateTextureView* textureIds = (DeviceHandleArrayUpdateTextureView*)cacheAllocator->Allocate(sizeof(DeviceHandleArrayUpdateTextureView) * imageCount);

			for (int i = 0; i < imageCount; i++)
			{
				TextureIndex textureIndex = currentGraphInstance->graphResourceInstances[resourceIndex].textureIds[0][i];
				textureIds[i].imageHandle = textureIndex;
				textureIds[i].viewIndex = perTextureViewIndex;
			}

			DeviceHandleArrayUpdate update;

			update.updateType = DeviceHandleArrayUpdateType::TEXTURE_VIEW_UPDATE;
			update.resourceCount = imageCount;
			update.resourceDstBegin = textureStart;
			update.resourceHandles = textureIds;

			UpdateShaderResourceArray(handle, bindingIndex, ShaderResourceType::IMAGE2D, &update);

			return 0;
		}

		internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("UploadFrameAttachmentResource : resource index exceed graph resource count"));
	}

	return -1;
}

void RenderInstance::PipelineUpdateIndirectCommandBuffer(PipelineHandleIndex pipelineIndex, AllocationInstanceIndex allocationIndex)
{
	PipelineHandle* handle = pipelineHandles.Get(pipelineIndex);

	if (handle)
	{
		if (handle->group == GRAPHICSO)
		{
			handle->indirectBufferHandle = allocationIndex;
		}
	}
}

void RenderInstance::PipelineUpdateVertexBuffer(PipelineHandleIndex pipelineIndex, AllocationInstanceIndex allocationIndex, uint32_t vertexCount)
{
	PipelineHandle* handle = pipelineHandles.Get(pipelineIndex);

	if (handle)
	{
		if (handle->group == GRAPHICSO)
		{
			handle->vertexBufferHandle = allocationIndex;
			handle->vertexCount = vertexCount;
		}
	}
}

void RenderInstance::PipelineUpdateIndexBuffer(PipelineHandleIndex pipelineIndex, AllocationInstanceIndex allocationIndex, uint32_t indexCount, uint32_t indexStride)
{
	PipelineHandle* handle = pipelineHandles.Get(pipelineIndex);

	if (handle)
	{
		if (handle->group == GRAPHICSO)
		{
			handle->indexBufferHandle = allocationIndex;
			handle->indexSize = indexStride;
			handle->indexCount = indexCount;
		}
	}
}

void RenderInstance::PipelineUpdateIndirectCountBuffer(PipelineHandleIndex pipelineIndex, AllocationInstanceIndex allocationIndex)
{
	PipelineHandle* handle = pipelineHandles.Get(pipelineIndex);

	if (handle)
	{
		if (handle->group == GRAPHICSO)
		{
			handle->indirectCountBufferHandle = allocationIndex;
		}
	}
}

void RenderInstance::PipelineUpdateDispatchCommands(PipelineHandleIndex pipelineIndex, uint32_t x, uint32_t y, uint32_t z)
{
	PipelineHandle* handle = pipelineHandles.Get(pipelineIndex);

	if (handle)
	{
		if (handle->group == COMPUTESO)
		{
			handle->x = x;
			handle->y = y;
			handle->z = z;
		}
	}
}

BufferMemoryIndex RenderInstance::CreateUniversalBuffer(RenderDeviceIndex deviceSelection, size_t size, MemoryType bufferMemoryType)
{
	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	BufferMemoryIndex bufferIndex = bufferHandles.Allocate();

	if (BufferMemoryIndex() == bufferIndex)
	{
		return {};
	}

	EntryHandle bufferHandle = CreateDriverBufferMemoryPool(
		rhiDevice, 
		size, 
		BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT |
		BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT |
		BUFFER_USAGE_UNIFORM_BUFFER_BIT |
		BUFFER_USAGE_VERTEX_BUFFER_BIT |
		BUFFER_USAGE_INDEX_BUFFER_BIT |
		BUFFER_USAGE_STORAGE_BUFFER_BIT |
		BUFFER_USAGE_INDIRECT_BUFFER_BIT |
		BUFFER_USAGE_TRANSFER_DST_BIT |
		BUFFER_USAGE_TRANSFER_SRC_BIT, 
		bufferMemoryType
	);

	if (EntryHandle() == bufferHandle)
	{
		GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("CreateUniversalBuffer : Driver buffer creation error"));
		DestroyBufferHandle(bufferIndex);
		return {};
	}

	RenderBufferDescription* desc = bufferHandles.Get(bufferIndex);

	CleanInitializeBufferHandle(desc);

	desc->bufferHandle = bufferHandle;
	desc->type = bufferMemoryType;
	desc->deviceIndex = deviceSelection;

	return bufferIndex;
}

int RenderInstance::CreateHighLevelInstance(uint32_t vkDriverSpecificMemory, uint32_t vkDriverCacheSize, uint32_t instancePermanentSpecificMemory, uint32_t instanceCacheMemory, bool useDebugCallbacks)
{
	WindowManagementType winType = WindowManagementType::WINDOWS32;

#ifdef WINDOW_USE_WAYLAND
	winType = WindowManagementType::WAYLAND;
#endif

	int ret = CreateDriverInstance(&mainRenderInstance, winType, vkDriverSpecificMemory, vkDriverCacheSize, instancePermanentSpecificMemory, instanceCacheMemory, useDebugCallbacks, internalRendererLogger, storageAllocator);

	if (ret)
	{
		GetLastInstanceDriverError(STRING_VIEW_FROM_LITERAL("CreateHighLevelInstance: driver instance creation failed"));
	}

	return ret;
}

WindowIndex RenderInstance::CreateWindowedSurface(OSWindowInternalData* windowData)
{
	WindowIndex windowAllocIndex = windowsSurfaces.Allocate();

	if (WindowIndex() == windowAllocIndex)
	{
		return {};
	}

	EntryHandle renderSurfaceIndex = CreateDriverWindowSurface(&mainRenderInstance, windowData);

	if (EntryHandle() == renderSurfaceIndex)
	{
		windowsSurfaces.Free(windowAllocIndex);
		GetLastInstanceDriverError(STRING_VIEW_FROM_LITERAL("CreateWindowedSurface: driver window creation failed"));
		return {};
	}

	RenderWindowSpecificData* winData = windowsSurfaces.Get(windowAllocIndex);

	winData->vkRenderSurface = renderSurfaceIndex;

	return windowAllocIndex;
}

ShaderResourceManagerIndex RenderInstance::CreateDescriptorHeap(RenderDeviceIndex deviceSelection, DescriptorTypes* types, uint32_t* descriptorCountPerFrame, uint32_t numDescriptorTypesCount, uint32_t maxDescriptorSets, uint32_t maxShaderResourceSets)
{
	RHIDevice* rhiDevice = GetDeviceHandle(deviceSelection);

	ShaderResourceManagerIndex descriptorManagerIndex = descriptorManagers.Allocate();

	if (ShaderResourceManagerIndex() == descriptorManagerIndex)
	{
		return descriptorManagerIndex;
	}

	ShaderResourceManager* manager = descriptorManagers.Get(descriptorManagerIndex);

	CleanInitializeDescriptorManager(manager);

	manager->Create(storageAllocator, maxShaderResourceSets, STRING_VIEW_FROM_LITERAL("Descriptor Manager"), internalRendererLogger);

	EntryHandle handle = CreateDriverDescriptorHeap(rhiDevice, types, descriptorCountPerFrame, numDescriptorTypesCount, maxDescriptorSets, rhiDevice->container.maxFramesInFlight);

	if (EntryHandle() == handle)
	{
		GetLastDeviceDriverError(rhiDevice, STRING_VIEW_FROM_LITERAL("CreateDescriptorHeap : driver of heap creation failed"));
		DestroyDescriptorManager(descriptorManagerIndex);
		return {};
	}

	manager->deviceIndex = deviceSelection;
	manager->deviceResourceHeap = handle;

	return descriptorManagerIndex;
}

void RenderInstance::GeneratePipelineDescriptorBarriers(CommandRecorder* recorder, ShaderResourceSetHandle* descriptorid, int descriptorcount, PipelineHandleIndex pipelineIndex, uint32_t currentFrame)
{
	for (int i = 0; i < descriptorcount; i++)
	{
		ShaderResourceManager* manager = descriptorManagers.Get(descriptorid[i].descriptorManagerIndex);

		ShaderResourceDescriptorSetInfo* info = manager->descriptorSetHandles.Get(descriptorid[i].descriptorSetIndex);

		ShaderResourceSet* set = &info->shaderResourceSetInfo;

		int counter = 0;

		int totalBindingCount = set->templateMetaData->bindingCount;

		while (counter < totalBindingCount)
		{
			ShaderResourceArray* header = (ShaderResourceArray*)&set->resourceBindings[counter++];
			switch (header->type)
			{
			case ShaderResourceType::SAMPLERCUBE:
			case ShaderResourceType::SAMPLER2D:
			case ShaderResourceType::SAMPLER3D:
			{
				ShaderResourceCombinedImage* imageBarrier = &header->resourceArray.combinedImages;

				int arrayCount = imageBarrier->textureCount;

				for (int imageIndex = 0; imageIndex < arrayCount; imageIndex++)
				{
					TextureIndex currImageIndex = imageBarrier->textureDetails[imageIndex].textureHandle;

					int viewIndex = imageBarrier->textureDetails[imageIndex].viewIndex;

					TransitionImageLayout(currImageIndex, viewIndex, ConvertShaderStageToBarrierStage(header->stage), READ_SHADER_RESOURCE, recorder->accumulator, pipelineIndex);
				}
				break;
			}
			case ShaderResourceType::IMAGE2D:
			{
				ShaderResourceImage* imageBarrier = &header->resourceArray.images;

				int arrayCount = imageBarrier->textureCount;

				for (int imageIndex = 0; imageIndex < arrayCount; imageIndex++)
				{
					TextureIndex currImageIndex = imageBarrier->textureDetails[imageIndex].textureHandle;

					int viewIndex = imageBarrier->textureDetails[imageIndex].viewIndex;

					TransitionImageLayout(currImageIndex, viewIndex, ConvertShaderStageToBarrierStage(header->stage), READ_SHADER_RESOURCE, recorder->accumulator, pipelineIndex);
				}
				break;
			}
			case ShaderResourceType::IMAGESTORE2D:
			{
				ShaderResourceImage* imageBarrier = &header->resourceArray.images;

				int arrayCount = imageBarrier->textureCount;

				for (int imageIndex = 0; imageIndex < arrayCount; imageIndex++)
				{
					TextureIndex currImageIndex = imageBarrier->textureDetails[imageIndex].textureHandle;

					int viewIndex = imageBarrier->textureDetails[imageIndex].viewIndex;

					TransitionImageLayout(currImageIndex, viewIndex, COMPUTE_BARRIER, WRITE_SHADER_RESOURCE, recorder->accumulator, pipelineIndex);
				}
				break;
			}
			case ShaderResourceType::BUFFER_VIEW:
			case ShaderResourceType::STORAGE_BUFFER:
			case ShaderResourceType::UNIFORM_BUFFER:
			{
				ShaderResourceBuffer* bufferBarrier = (header->type == ShaderResourceType::BUFFER_VIEW) ? (ShaderResourceBuffer*)&header->resourceArray.views : (ShaderResourceBuffer*)&header->resourceArray.buffers;

				int arrayCount = bufferBarrier->bufferCount;

				for (int g = 0; g < arrayCount; g++)
				{
					AllocationInstanceIndex allocationIndex = bufferBarrier->allocationIndex[g];

					InsertBufferBarrier(allocationIndex, ConvertShaderStageToBarrierStage(header->stage), header, pipelineIndex, recorder->accumulator, currentFrame);
				}
				break;
			}
			}
		}
	}
}

void RenderInstance::GenerateDrawBindingsBarriers(CommandRecorder* recorder, PipelineHandle* handle, uint32_t currentFrame)
{
	if (AllocationInstanceIndex() != handle->vertexBufferHandle)
	{
		InsertDrawCommandBufferBarrier(handle->vertexBufferHandle, StageBits::VERTEX_INPUT_BARRIER, BarrierActionBits::READ_VERTEX_INPUT, recorder->accumulator, currentFrame);
	}

	if (AllocationInstanceIndex() != handle->indirectBufferHandle)
	{
		InsertDrawCommandBufferBarrier(handle->indirectBufferHandle, StageBits::INDIRECT_DRAW_BARRIER, BarrierActionBits::READ_INDIRECT_COMMAND, recorder->accumulator, currentFrame);
	}

	if (AllocationInstanceIndex() != handle->indirectCountBufferHandle)
	{
		InsertDrawCommandBufferBarrier(handle->indirectCountBufferHandle, StageBits::INDIRECT_DRAW_BARRIER, BarrierActionBits::READ_INDIRECT_COMMAND, recorder->accumulator, currentFrame);
	}
}

void RenderInstance::GenerateComputeDispatchBindingsBarriers(CommandRecorder* recorder, PipelineHandle* handle, PipelineHandleIndex pipelineIndex, uint32_t currentFrame)
{
	if (AllocationInstanceIndex() != handle->indirectDispatchCommandHandle)
	{
		size_t size = 0, offset = 0, align = 0;

		int bufferLastAccessFrame = 0;

		AgnosticBufferMemoryBarrier* barrier = nullptr;

		RenderAllocation* alloc = allocations.Get(handle->indirectDispatchCommandHandle);

		GetAllocationDetails(alloc, &size, &offset, &bufferLastAccessFrame, currentFrame);

		ResourceStatus* status = resourceStatuses.Get(alloc->resourceStatus);

		if (StageBits::INDIRECT_DRAW_BARRIER & status->currStage[bufferLastAccessFrame] && BarrierActionBits::READ_INDIRECT_COMMAND & status->currAction[bufferLastAccessFrame])
			return;

		barrier = (AgnosticBufferMemoryBarrier*)recorder->accumulator->intraPassBarrierAllocator.Allocate(sizeof(AgnosticBufferMemoryBarrier));

		IntraPassBarrier* intraBarrier = GetIntraPassBarrier(recorder->accumulator, BarrierType::BUFFER_BARRIER, pipelineIndex, barrier);

		intraBarrier->destStage |= StageBits::INDIRECT_DRAW_BARRIER;
		intraBarrier->srcStage |= status->currStage[bufferLastAccessFrame];
		intraBarrier->barrierCount++;

		BarrierAction newAction = BarrierActionBits::READ_INDIRECT_COMMAND;

		barrier->srcAccess = status->currAction[bufferLastAccessFrame];
		barrier->dstAccess = newAction;
		barrier->srcQueueFamily = QUEUE_FAMILY_IGNORED;
		barrier->dstQueueFamily = QUEUE_FAMILY_IGNORED;
		barrier->bufferHandle = bufferHandles[alloc->memIndex].bufferHandle;
		barrier->offset = offset;
		barrier->size = size;

		status->currStage[bufferLastAccessFrame] = StageBits::INDIRECT_DRAW_BARRIER;
		status->currAction[bufferLastAccessFrame] = newAction;
	}
}

void RenderInstance::TransitionImageLayout(TextureIndex imageIndex, int perImageViewIndex, PipelineStage destBarrierStage, BarrierAction destBarrierAction, BarrierAccumulator* accumulator, PipelineHandleIndex pipelineIndex)
{
	RenderTextureDescription* desc = textureResourceHandles.Get(imageIndex);

	ResourceStatus* status = resourceStatuses.Get(desc->resourceStatusIndex);

	RenderImageViewDescription* viewDesc = textureViewsResourceHandles.Get(desc->viewIndex[perImageViewIndex]);

	if (status->resourceType == ResourceStatusType::MANAGED_IMAGE_RESOURCE)
		return;

	int viewMipStart = viewDesc->firstMipLevel;
	int viewMipCount = viewDesc->mipLevelCount;
	int totalMipCount = desc->mipLayers;

	int viewLayerStart = viewDesc->firstLayer;
	int viewLayerCount = viewDesc->layerCount;
	int totalLayerCount = desc->arrayLayers;

	TransitionImageLayout(desc->textureIndex, viewMipStart, viewMipCount, totalMipCount, viewLayerStart, viewLayerCount, viewDesc->mask, viewDesc->desiredLayoutForView, status, destBarrierStage, destBarrierAction, accumulator, pipelineIndex);
}

void RenderInstance::TransitionImageLayout(EntryHandle imageIndex, int mipStart, int mipCount, int totalMipCount, int layerStart, int layerCount,
	ImageViewAspectMask mask, ImageLayout requestedLayout, ResourceStatus* status,
	PipelineStage destBarrierStage, BarrierAction destBarrierAction, BarrierAccumulator* accumulator, PipelineHandleIndex pipelineIndex)
{
	AgnosticImageMemoryBarrier barrier{};

	barrier.aspectMask = mask;
	barrier.dstAccess = destBarrierAction;
	barrier.newLayout = requestedLayout;
	barrier.textureIndex = imageIndex;
	barrier.srcQueueFamily = QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamily = QUEUE_FAMILY_IGNORED;

	struct MipArrayLevel
	{
		int trackedMipStart;
		int trackedMipCount;
		BarrierAction actions;
		PipelineStage stages;
		ImageLayout layout;
		int coalesced;
		struct MipArrayLevel* nextInLevel;
	};

	MipArrayLevel* arrayLevels = (MipArrayLevel*)cacheAllocator->CAllocate(sizeof(MipArrayLevel) * (mipCount * layerCount));

	MipArrayLevel** linkedListPtr = (MipArrayLevel**)cacheAllocator->CAllocate(sizeof(MipArrayLevel*) * layerCount);

	int nodeCount = 0;

	for (int j = layerStart; j < layerStart + layerCount; j++)
	{
		MipArrayLevel* curr = nullptr;

		MipArrayLevel** next = &linkedListPtr[j - layerStart];

		for (int i = mipStart; i < mipStart + mipCount; i++)
		{
			int currentMipArrayIndex = (j * totalMipCount) + i;

			BarrierAction currAction = status->currAction[currentMipArrayIndex];
			PipelineStage currStage = status->currStage[currentMipArrayIndex];
			ImageLayout currLayout = status->currentLayout[currentMipArrayIndex];

			bool transition = false;

			if (currLayout != requestedLayout)
			{
				transition = true;
			}

			if (currStage != destBarrierStage)
			{
				transition = true;
			}
			
			if (currAction != destBarrierAction)
			{
				transition = true;
			}
			
			if (transition)
			{
				if (!curr || currLayout != curr->layout)
				{
					if (curr && curr->trackedMipCount)
					{
						*next = curr;
						next = &curr->nextInLevel;
					}

					MipArrayLevel* newLevel = &arrayLevels[nodeCount++];

					newLevel->trackedMipStart = i;
					newLevel->layout = currLayout;
					newLevel->trackedMipCount = 1;
					newLevel->nextInLevel = nullptr;
					newLevel->actions = currAction;
					newLevel->stages = currStage;
					newLevel->coalesced = 0;

					curr = newLevel;
				}
				else
				{
					curr->actions |= currAction;
					curr->stages |= currStage;
					curr->trackedMipCount++;
				}

				status->currentLayout[currentMipArrayIndex] = requestedLayout;
				status->currAction[currentMipArrayIndex] = destBarrierAction;
				status->currStage[currentMipArrayIndex] = destBarrierStage;
			}
			else
			{
				if (curr && curr->trackedMipCount)
				{
					*next = curr;
					next = &curr->nextInLevel;
				}

				curr = nullptr;
			}
		}

		if (curr && curr->trackedMipCount)
		{
			*next = curr;
		}
	}

	//attempt to merge square rectangles with same layout and mip start/count, no splitting

	for (int i = 0; i < layerCount; i++)
	{
		MipArrayLevel* curr = linkedListPtr[i];

		while (curr)
		{
			if (curr->coalesced)
			{
				curr = curr->nextInLevel;
				continue;
			}

			int trackedMipStart = curr->trackedMipStart;
			int trackedMipCount = curr->trackedMipCount;
			int trackedLayerCount = 1;
			int trackedLayerStart = i + layerStart;

			for (int j = i + 1; j < layerCount; j++)
			{
				MipArrayLevel* candidate = linkedListPtr[j];
				int extended = 0;
				while (candidate)
				{
					if (!candidate->coalesced)
					{
						if (candidate->trackedMipStart == trackedMipStart &&
							candidate->trackedMipCount == trackedMipCount &&
							candidate->layout == curr->layout)
						{
							trackedLayerCount++;
							extended = 1;
							candidate->coalesced = 1;

							curr->stages |= candidate->stages;
							curr->actions |= candidate->actions;

							break;
						}
					}
					candidate = candidate->nextInLevel;
				}
				if (!extended)
					break;
			}

			AgnosticImageMemoryBarrier* currentBarrier = nullptr;
			
			if (destBarrierStage & curr->stages && destBarrierStage == StageBits::COMPUTE_BARRIER)
			{
				currentBarrier = (AgnosticImageMemoryBarrier*)accumulator->intraPassBarrierAllocator.Allocate(sizeof(AgnosticImageMemoryBarrier));
				
				IntraPassBarrier* intraBarrier = GetIntraPassBarrier(accumulator, BarrierType::IMAGE_BARRIER, pipelineIndex, currentBarrier);

				intraBarrier->destStage |= destBarrierStage;
				intraBarrier->srcStage |= curr->stages;
				intraBarrier->barrierCount++;
			}
			else
			{
				currentBarrier = (AgnosticImageMemoryBarrier*)accumulator->accumulators[IMAGE_BARRIER_ACCUMULATOR].allocator->Allocate(sizeof(AgnosticImageMemoryBarrier));

				accumulator->accumulators[IMAGE_BARRIER_ACCUMULATOR].srcStage |= curr->stages;
				accumulator->accumulators[IMAGE_BARRIER_ACCUMULATOR].dstStage |= destBarrierStage;
				accumulator->accumulators[IMAGE_BARRIER_ACCUMULATOR].barrierCount++;
			}

			*currentBarrier = barrier;

			currentBarrier->oldLayout = curr->layout;
			currentBarrier->srcAccess = curr->actions;
			currentBarrier->startMip = trackedMipStart;
			currentBarrier->mipCount = trackedMipCount;
			currentBarrier->startLevel = trackedLayerStart;
			currentBarrier->levelCount = trackedLayerCount;

			curr = curr->nextInLevel;
		}
	}
}

IntraPassBarrier* RenderInstance::GetIntraPassBarrier(BarrierAccumulator* accum, BarrierType type, PipelineHandleIndex pipelineIndex, void* driverBarrierData)
{
	int topIndex = RENDER_MAX(accum->intraPassCount - 1, 0);

	IntraPassBarrier* intraPassBarrier = &accum->intraPassBarriers[topIndex];

	if (intraPassBarrier->pipelineInst != pipelineIndex || intraPassBarrier->barrierType != type)
	{
		int intraIndex = accum->intraPassCount;

		if (intraIndex == MAX_INTRA_PASS_BARRIERS)
		{
			internalRendererLogger->AddLogMessage(LOGERROR, STRING_VIEW_FROM_LITERAL("GetIntraPassBarrier: reached limit of intra pass barrier count"));
			intraIndex = MAX_INTRA_PASS_BARRIERS - 1;
		}
		else
		{
			accum->intraPassCount++;
		}

		intraPassBarrier = &accum->intraPassBarriers[intraIndex];
		intraPassBarrier->pipelineInst = pipelineIndex;
		intraPassBarrier->barrierType = type;
		intraPassBarrier->barrierCount = 0;
		intraPassBarrier->driverSpecificBarriers = driverBarrierData;
		intraPassBarrier->destStage = 0;
		intraPassBarrier->srcStage = 0;
	}

	return intraPassBarrier;
}

void RenderInstance::InsertBufferBarrier(AllocationInstanceIndex allocationIndex, PipelineStage destBarrierStage, ShaderResourceHeader* header, PipelineHandleIndex pipelineIndex, BarrierAccumulator* accumulator, uint32_t currentFrame)
{
	size_t size = 0, offset = 0, align = 0;

	int bufferLastAccessFrame = 0;

	AllocationType allocType;

	AgnosticBufferMemoryBarrier* barrier = nullptr;

	RenderAllocation* alloc = allocations.Get(allocationIndex);

	GetAllocationDetails(alloc, &size, &offset, &bufferLastAccessFrame, currentFrame);

	ResourceStatus* status = resourceStatuses.Get(alloc->resourceStatus);

	if (status->currAction[bufferLastAccessFrame] & (BarrierActionBits::READ_SHADER_RESOURCE | BarrierActionBits::READ_UNIFORM_BUFFER))
	{
		if (!(status->currAction[bufferLastAccessFrame] & BarrierActionBits::WRITE_SHADER_RESOURCE))
		{
			if (header->action == ShaderResourceAction::SHADERREAD)
			{
				if (status->currStage[bufferLastAccessFrame] & destBarrierStage)
				{
					return;
				}
			}
		}
	}

	if (destBarrierStage & status->currStage[bufferLastAccessFrame] && destBarrierStage == StageBits::COMPUTE_BARRIER)
	{
		barrier = (AgnosticBufferMemoryBarrier*)accumulator->intraPassBarrierAllocator.Allocate(sizeof(AgnosticBufferMemoryBarrier));

		IntraPassBarrier* intraBarrier = GetIntraPassBarrier(accumulator, BarrierType::BUFFER_BARRIER, pipelineIndex, barrier);

		intraBarrier->srcStage |= status->currStage[bufferLastAccessFrame];
		intraBarrier->destStage |= destBarrierStage;
		intraBarrier->barrierCount++;
	}
	else
	{
		barrier = (AgnosticBufferMemoryBarrier*)accumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].allocator->Allocate(sizeof(AgnosticBufferMemoryBarrier));

		accumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].srcStage |= status->currStage[bufferLastAccessFrame];
		accumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].dstStage |= destBarrierStage;
		accumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].barrierCount++;
	}

	BarrierAction newAction = 0;

	if (header->type == ShaderResourceType::UNIFORM_BUFFER)
		newAction = BarrierActionBits::READ_UNIFORM_BUFFER;
	else
	{
		if (header->action == ShaderResourceAction::SHADERWRITE)
			newAction = BarrierActionBits::WRITE_SHADER_RESOURCE;
		else if (header->action == ShaderResourceAction::SHADERREADWRITE)
			newAction = BarrierActionBits::READ_SHADER_RESOURCE | BarrierActionBits::WRITE_SHADER_RESOURCE;
		else
			newAction = BarrierActionBits::READ_SHADER_RESOURCE;
	}

	barrier->srcAccess = status->currAction[bufferLastAccessFrame];
	barrier->dstAccess = newAction;
	barrier->srcQueueFamily = QUEUE_FAMILY_IGNORED;
	barrier->dstQueueFamily = QUEUE_FAMILY_IGNORED;
	barrier->bufferHandle = bufferHandles[alloc->memIndex].bufferHandle;
	barrier->offset = offset;
	barrier->size = size;

	status->currStage[bufferLastAccessFrame] = destBarrierStage;
	status->currAction[bufferLastAccessFrame] = newAction;
}

void RenderInstance::InsertDrawCommandBufferBarrier(AllocationInstanceIndex allocationIndex, PipelineStage destBarrierStage, BarrierAction destBarrierAction, BarrierAccumulator* accumulator, uint32_t currentFrame)
{
	RenderAllocation* bufferAlloc = allocations.Get(allocationIndex);

	ResourceStatus* status = resourceStatuses.Get(bufferAlloc->resourceStatus);

	size_t bufferSize = 0, bufferBaseOffset = 0;

	int resourceIndexToUpdate = 0;

	GetAllocationDetails(bufferAlloc, &bufferSize, &bufferBaseOffset, &resourceIndexToUpdate, currentFrame);

	if (status->currStage[resourceIndexToUpdate] != destBarrierStage ||
		status->currAction[resourceIndexToUpdate] != destBarrierAction)
	{
		AgnosticBufferMemoryBarrier* barrier = (AgnosticBufferMemoryBarrier*)accumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].allocator->Allocate(sizeof(AgnosticBufferMemoryBarrier));

		barrier->srcAccess = status->currAction[resourceIndexToUpdate];
		barrier->dstAccess = destBarrierAction;
		barrier->srcQueueFamily = QUEUE_FAMILY_IGNORED;
		barrier->dstQueueFamily = QUEUE_FAMILY_IGNORED;
		barrier->bufferHandle = bufferHandles[bufferAlloc->memIndex].bufferHandle;
		barrier->offset = bufferBaseOffset;
		barrier->size = bufferSize;

		accumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].srcStage |= status->currStage[resourceIndexToUpdate];
		accumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].dstStage |= destBarrierStage;
		accumulator->accumulators[BUFFER_BARRIER_ACCUMULATOR].barrierCount++;

		status->currAction[resourceIndexToUpdate] = destBarrierAction;
		status->currStage[resourceIndexToUpdate] = destBarrierStage;
	}
}

void RenderInstance::DumpLogger()
{
	internalRendererLogger->ProcessMessage();
}

void RenderInstance::DestroyPhysicalDeviceIndices(RenderPhysicalDeviceIndex handle)
{
	if (handle.index >= maxPhysicalDevices || handle.index >= physicalDeviceCounter)
	{
		return;
	}

	RenderPhysicalDeviceContainer* container = &physicalDeviceIndices[handle.index];

	DestroyDriverPhysicalDevice(&mainRenderInstance, container->physicalDeviceIndex);

	CleanInitializePhysicalDeviceIndices(container);

	physicalDeviceCounter--;
}

void RenderInstance::DestroyLogicalDeviceIndices(RenderDeviceIndex handle)
{
	if (handle.index >= maxLogicalDevices || handle.index >= logicalDeviceCounter)
	{
		return;
	}

	RHIDevice* container = GetDeviceHandle(handle);

	DestroyDriverLogicalDevice(&mainRenderInstance, container->container.logicalDeviceIndex);

	CleanInitializeRHIDevice(container);

	logicalDeviceCounter--;
}

void RenderInstance::DestroyWindowsSurfaces(WindowIndex handle)
{
	RenderWindowSpecificData* data = windowsSurfaces.Get(handle);

	if (!data)
	{
		return;
	}

	DestroyDriverWindowsSurface(&mainRenderInstance, data->vkRenderSurface);

	CleanInitializeWindowsSurface(data);

	windowsSurfaces.Free(handle);
}

void RenderInstance::DestroySwapChain(SwapChainIndex handle)
{
	RenderSwapchainData* swcData = swapChains.Get(handle);

	if (!swcData)
	{
		return;
	}

	if (swcData->deviceIndex.index >= 0)
	{
		RHIDevice* container = GetDeviceHandle(swcData->deviceIndex);

		for (int i = 0; i < swcData->imageCount; i++)
		{
			if (TextureIndex() != swcData->textureIds[i])
			{
				RenderTextureDescription* texDesc = textureResourceHandles.Get(swcData->textureIds[i]);

				for (int j = 0; j < texDesc->viewCount; j++)
				{
					TextureViewIndex viewHandle = texDesc->viewIndex[j];

					RenderImageViewDescription* viewDesc = textureViewsResourceHandles.Get(viewHandle);

					CleanInitializeTextureViewsResourceHandle(viewDesc);

					textureViewsResourceHandles.Free(viewHandle);
				}

				CleanInitializeResourceStatus(resourceStatuses.Get(texDesc->resourceStatusIndex));

				resourceStatuses.Free(texDesc->resourceStatusIndex);

				CleanInitializeTextureResourceHandle(texDesc);

				textureResourceHandles.Free(swcData->textureIds[i]);
			}

			DestroyDriverSemaphore(container, swcData->rendererFinishedSemaphores[i]);
		}

		for (int i = 0; i < container->container.maxFramesInFlight; i++)
		{
			DestroyDriverSemaphore(container, swcData->rendererWaitSemaphores[i]);
		}

		DestroyDriverSwapChain(container, swcData->swapChainIdx);
	}

	CleanInitializeSwapChain(swcData);

	swapChains.Free(handle);
}

void RenderInstance::DestroyBufferHandle(BufferMemoryIndex handle)
{
	RenderBufferDescription* bufferHandle = bufferHandles.Get(handle);

	if (!bufferHandle)
	{
		return;
	}

	if (bufferHandle->deviceIndex.index >= 0)
	{
		RHIDevice* container = GetDeviceHandle(bufferHandle->deviceIndex);

		DestroyDriverBufferHandle(container, bufferHandle->bufferHandle);
	}

	CleanInitializeBufferHandle(bufferHandle);

	bufferHandles.Free(handle);
}

void RenderInstance::DestroyImagePool(ImageMemoryIndex handle)
{
	ImagePoolDescription* imagePool = imagePools.Get(handle);
	
	if (!imagePool)
	{
		return;
	}

	if (imagePool->deviceIndex.index >= 0)
	{
		RHIDevice* container = GetDeviceHandle(imagePool->deviceIndex);

		DestroyDriverImagePool(container, imagePool->imagePoolHandle);
	}
	
	CleanInitializeImagePool(imagePool);

	imagePools.Free(handle);
}

void RenderInstance::DestroyPipelineHandle(PipelineHandleIndex handle)
{
	PipelineHandle* pipelineHandle = pipelineHandles.Get(handle);
	
	if (!pipelineHandle)
	{
		return;
	}

	CleanInitializePipelineHandle(pipelineHandle);

	pipelineHandles.Free(handle);
}

void RenderInstance::DestroyAttachmentGraph(AttachmentGraphLayoutIndex handle)
{
	AttachmentGraphsDescriptorInstance* attachmentGraph = attachmentGraphs.Get(handle);
	
	if (!attachmentGraph)
	{
		return;
	}

	int resourceCount = attachmentGraph->graphsDescriptor.resourceCount;

	for (int i = 0; i < resourceCount; i++)
	{
		int sampleCount = RENDER_MAX(findMSB(attachmentGraph->resourceInstances[i].sampHi), 1);

		for (int j = 0; j < sampleCount; j++)
		{
			for (int g = 0; g < attachmentGraph->resourceInstances[i].imageCount; g++)
			{
				if (TextureIndex() != attachmentGraph->resourceInstances[i].textureIds[j][g])
				{
					DestroyTextureResourceHandle(attachmentGraph->resourceInstances[i].textureIds[j][g]);
				}
			}
		}
	}

	CleanInitializeAttachmentGraph(attachmentGraph);

	attachmentGraphs.Free(handle);
}

void RenderInstance::DestroyAttachmentGraphInstance(AttachmentGraphInstanceIndex handle)
{

	AttachmentGraphInstance* attachmentGraphInstance = attachmentGraphsInstances.Get(handle);
	
	if (!attachmentGraphInstance)
	{
		return;
	}

	RHIDevice* container = GetDeviceHandle(attachmentGraphInstance->deviceIndex);

	

	int passesCount = attachmentGraphInstance->graphLayout->passesCount;

	for (int i = 0; i < passesCount; i++)
	{
		int sampleCount = attachmentGraphInstance->passes[i].maxSampleCount;

		for (int h = 0; h < sampleCount; h++)
		{
			if (OldStyleRenderPassIndex() != attachmentGraphInstance->passes[i].baseRenderPass[h])
			{
				DestroyRenderPass(attachmentGraphInstance->passes[i].baseRenderPass[h]);
			}
		}
		
		for (int h = 0; h < sampleCount; h++)
		{
			if (DriverRenderTargetIndex() != attachmentGraphInstance->passes[i].baseRenderTarget[h])
			{
				DestroyRenderTarget(attachmentGraphInstance->passes[i].baseRenderTarget[h]);
			}
		}
	}

	CleanInitializeAttachmentGraphsInstance(attachmentGraphInstance);
	
	attachmentGraphsInstances.Free(handle);
}

void RenderInstance::DestroyRenderTargetQueue(PipelineQueueIndex handle)
{
	RenderQueue* renderTargetQueue = renderTargetQueues.Get(handle);
	
	if (!renderTargetQueue)
	{
		return;
	}

	CleanInitializeRenderTargetQueue(renderTargetQueue);

	renderTargetQueues.Free(handle);
}

void RenderInstance::DestroyComputeQueue(PipelineQueueIndex handle)
{
	ComputeQueue* computeQueue = computeQueues.Get(handle);
	
	if (!computeQueue)
	{
		return;
	}

	CleanInitializeComputeQueue(computeQueue);

	computeQueues.Free(handle);
}

void RenderInstance::DestroyTextureResourceHandle(TextureIndex handle)
{
	RenderTextureDescription* textureResourceHandle = textureResourceHandles.Get(handle);
	
	if (!textureResourceHandle)
	{
		return;
	}

	if (textureResourceHandle->deviceIndex.index >= 0)
	{
		RHIDevice* container = GetDeviceHandle(textureResourceHandle->deviceIndex);

		for (int i = 0; i < textureResourceHandle->viewCount; i++)
		{
			DestroyTextureViewsResourceHandle(textureResourceHandle->deviceIndex, textureResourceHandle->viewIndex[i]);
		}

		DestroyResourceStatus(textureResourceHandle->resourceStatusIndex);

		DestroyDriverImage(container, textureResourceHandle->textureIndex);
	}

	CleanInitializeTextureResourceHandle(textureResourceHandle);

	textureResourceHandles.Free(handle);
}

void RenderInstance::DestroyTextureViewsResourceHandle(RenderDeviceIndex mainLogicalDevice, TextureViewIndex handle)
{
	RHIDevice* container = GetDeviceHandle(mainLogicalDevice);
	
	RenderImageViewDescription* textureViewsResourceHandle = textureViewsResourceHandles.Get(handle);
	
	if (!textureViewsResourceHandle)
	{
		return;
	}

	DestroyDriverImageView(container, textureViewsResourceHandle->viewIndex);

	CleanInitializeTextureViewsResourceHandle(textureViewsResourceHandle);

	textureViewsResourceHandles.Free(handle);
}

void RenderInstance::DestroySamplerResourceHandle(RenderDeviceIndex mainLogicalDevice, SamplerIndex handle)
{
	RHIDevice* container = GetDeviceHandle(mainLogicalDevice);
	
	EntryHandle samplerResourceHandle = samplerResourceHandles[handle];
	
	if (EntryHandle() == samplerResourceHandle)
	{
		return;
	}

	DestroyDriverSamplerResourceHandle(container, samplerResourceHandle);

	samplerResourceHandles.pool[handle.index] = EntryHandle();
	samplerResourceHandles.Free(handle);
}

void RenderInstance::DestroyResourceStatus(ResourceIndex handle)
{	
	ResourceStatus* resourceStatus = resourceStatuses.Get(handle);
	
	if (!resourceStatus)
	{
		return;
	}

	storageAllocator->Free(resourceStatus->currAction);
	storageAllocator->Free(resourceStatus->currentLayout);
	storageAllocator->Free(resourceStatus->currStage);

	CleanInitializeResourceStatus(resourceStatus);
	
	resourceStatuses.Free(handle);
}

void RenderInstance::DestroyPipelineInfo(GenericRenderPipelineInfoIndex handle)
{	
	GenericPipelineStateInfo* pipelineInfo = pipelineInfos.Get(handle);
	
	if (!pipelineInfo)
	{
		return;
	}

	CleanInitializePipelineInfo(pipelineInfo);

	pipelineInfos.Free(handle);
}

void RenderInstance::DestroyRenderPass(OldStyleRenderPassIndex handle)
{
	RenderOldStyleVulkanRenderPassInfo* info = renderPasses.Get(handle);
	
	if (!info)
	{
		return;
	}

	RHIDevice* container = GetDeviceHandle(info->deviceIndex);

	if (EntryHandle() != info->renderPassHandle)
	{
		DestroyOldStyleRenderPass(container, info->renderPassHandle);
	}
	
	CleanInitializeRenderPass(info);

	renderPasses.Free(handle);
}

void RenderInstance::DestroyRenderTarget(DriverRenderTargetIndex handle)
{
	RenderTargetInfo* info = mainRenderTargets.Get(handle);
	
	if (!info)
	{
		return;
	}

	RHIDevice* container = GetDeviceHandle(info->deviceIndex);

	if (EntryHandle() != info->driverRenderTargetInfo)
	{
		DestroyDriverMainRenderTarget(container, info->driverRenderTargetInfo);
	}

	CleanInitializeRenderTargetInfo(info);

	mainRenderTargets.Free(handle);
}

void RenderInstance::DestroyShaderResourceTemplate(ShaderResourceTemplateInstanceIndex handle)
{
	RenderShaderResourceTemplateInfo* shaderResourceTemplate = shaderResourceTemplates.Get(handle);
	
	if (!shaderResourceTemplate)
	{
		return;
	}

	RHIDevice* container = GetDeviceHandle(shaderResourceTemplate->deviceIndex);

	DestroyDriverShaderResourceLayout(container, shaderResourceTemplate->resourceTemplateInstanceHandle);
	
	CleanInitializeShaderTemplateInfo(shaderResourceTemplate);
	
	shaderResourceTemplates.Free(handle);
}

void RenderInstance::DestroyAllocation(AllocationInstanceIndex handle)
{
	RenderAllocation* allocation = allocations.Get(handle);
	
	if (!allocation)
	{
		return;
	}

	RHIDevice* container = GetDeviceHandle(allocation->deviceIndex);

	DestroyResourceStatus(allocation->resourceStatus);

	DestoryDriverBufferView(container, allocation->viewIndex);

	CleanInitializeAllocation(allocation);

	allocations.Free(handle);
}

void RenderInstance::DestroyDescriptorManager(ShaderResourceManagerIndex handle)
{
	ShaderResourceManager* descriptorManager = descriptorManagers.Get(handle);

	if (!descriptorManager)
	{
		return;
	}

	storageAllocator->Free(descriptorManager->descriptorSetHandles.freeList);
	storageAllocator->Free(descriptorManager->descriptorSetHandles.pool);

	if (descriptorManager->deviceIndex.index >= 0)
	{
		RHIDevice* container = GetDeviceHandle(descriptorManager->deviceIndex);

		DestroyDriverDescriptorHeap(container, descriptorManager->deviceResourceHeap);
	}

	CleanInitializeDescriptorManager(descriptorManager);

	descriptorManagers.Free(handle);
}

void RenderInstance::DestroyGpuCommandStream(GPUCommandStreamIndex handle)
{	
	GPUCommandStreamAllocator* gpuCommandStream = gpuCommandStreams.Get(handle);

	if (!gpuCommandStream)
	{
		return;
	}

	storageAllocator->Free(gpuCommandStream->commands);

	CleanInitializeGpuCommandStream(gpuCommandStream);

	gpuCommandStreams.Free(handle);
}

void RenderInstance::DestroyShaderGraph(RenderShaderGraphIndex handle)
{	
	ShaderGraph* graph = shaderGraphs.shaderGraphPtrs.Get(handle);
	
	if (!graph)
	{
		return;
	}

	RHIDevice* container = GetDeviceHandle(graph->deviceIndex);

	int shaderCount = graph->shaderMapCount;

	for (int i = 0; i < shaderCount; i++)
	{
		int index = -1;

		if ((index = graph->shaderMaps[i].shaderReference) >= 0)
		{
			EntryHandle handle = shaderGraphs.shaderDetails.Get(index)->shaderHandle;

			if (EntryHandle() != handle)
			{
				DestroyDriverShader(container, handle);
			}

			shaderGraphs.shaderDetails.Free(index);
		}
	}

	int resourceCount = graph->resourceSetCount;

	for (int i = 0; i < resourceCount; i++)
	{
		ShaderResourceSetTemplate* set = &graph->shaderResourceSetTemplates[i];

		if (ShaderResourceTemplateInstanceIndex() != set->vulkanDescLayout)
		{
			DestroyShaderResourceTemplate(set->vulkanDescLayout);
		}
	}

	CleanInitializeShaderGraph(graph);

	shaderGraphs.shaderGraphPtrs.Free(handle);
}

void RenderInstance::DestroyGraphPipelineDescription(GeneratedPipelineInstanceIndex handle)
{
	GraphPipelineDescription* desc = graphPipelineDescriptions.Get(handle);

	if (!desc)
	{
		return;
	}

	if (RenderDeviceIndex() != desc->instanceData.deviceIndex)
	{
		RHIDevice* container = GetDeviceHandle(desc->instanceData.deviceIndex);

		for (int i = 0; i < desc->instanceData.pipelineCount; i++)
		{
			DestroyDriverPipelineHandle(container, desc->pipelineIndices[i]);
		}
	}

	CleanInitializeGraphPipeline(desc);

	graphPipelineDescriptions.Free(handle);
}

void RenderInstance::DestroyShaderResourceSet(ShaderResourceSetHandle handle)
{
	ShaderResourceManager* manager = descriptorManagers.Get(handle.descriptorManagerIndex);

	if (manager)
	{
		RHIDevice* container = GetDeviceHandle(manager->deviceIndex);

		ShaderResourceDescriptorSetInfo* info = manager->descriptorSetHandles.Get(handle.descriptorSetIndex);

		if (info)
		{
			DestroyDescriptorSet(container, info->descriptorSetHandles);

			for (int i = 0; i < info->shaderResourceSetInfo.templateMetaData->totalResourceCount; i++)
			{
				ShaderResourceHeader* desc = (ShaderResourceHeader*)&info->shaderResourceSetInfo.resourceBindings[i];

				ShaderResourceArray* descArray = (ShaderResourceArray*)desc;

				switch (desc->type)
				{
				case ShaderResourceType::SAMPLERSTATE:
				{
					storageAllocator->Free(descArray->resourceArray.samplers.samplerHandles);
					break;
				}
				case ShaderResourceType::IMAGE2D:
				case ShaderResourceType::IMAGESTORE2D:
				{
					storageAllocator->Free(descArray->resourceArray.images.textureDetails);
					break;
				}
				case ShaderResourceType::SAMPLER3D:
				case ShaderResourceType::SAMPLER2D:
				case ShaderResourceType::SAMPLERCUBE:
				{
					storageAllocator->Free(descArray->resourceArray.combinedImages.textureDetails);
					break;
				}
				case ShaderResourceType::STORAGE_BUFFER:
				case ShaderResourceType::UNIFORM_BUFFER:
				{
					storageAllocator->Free(descArray->resourceArray.buffers.allocationIndex);
					break;
				}
				case ShaderResourceType::BUFFER_VIEW:
				{
					storageAllocator->Free(descArray->resourceArray.views.allocationIndex);
					break;
				}
				}
			}

			CleanInitializeShaderResourceSet(info);

			manager->descriptorSetHandles.Free(handle.descriptorSetIndex);
		}
	}
}

void RenderInstance::CleanInitializePhysicalDeviceIndices(RenderPhysicalDeviceContainer* physicalDevice)
{
	physicalDevice->physicalDeviceIndex = EntryHandle();
	physicalDevice->internalDriverDeviceListIdentifier = -1;
	physicalDevice->information = {};
}

void RenderInstance::CleanInitializeRHIDevice(RHIDevice* logicalDevice)
{
	logicalDevice->device = nullptr;

	for (int i = 0; i < MAX_INSTANCE_FRAME_IN_FLIGHT; i++)
	{
		logicalDevice->container.currentCommandBufferIndex[i] = EntryHandle();
		logicalDevice->container.stagingBuffers[i] = EntryHandle();
		logicalDevice->container.stagingBufferAllocators[i].dataSize = 0;
		logicalDevice->container.stagingBufferAllocators[i].dataAllocator = 0;
	}

	logicalDevice->container.logicalDeviceIndex = EntryHandle();
	logicalDevice->container.presentQueue = EntryHandle();
	logicalDevice->container.queryPoolIndex = EntryHandle();
	logicalDevice->container.graphicsComputeTransfer = EntryHandle();
	logicalDevice->container.deviceTimelineSyncObject.currentValue = 0;
	logicalDevice->container.deviceTimelineSyncObject.driverTimelineObject = EntryHandle();
	logicalDevice->container.relatedPhysDeviceInfo = nullptr;
	logicalDevice->container.maxQueryResults = 0;
	logicalDevice->container.queriesAreActive = 0;
	logicalDevice->container.currentFrame = 0;
	logicalDevice->container.previousFrame = ~0U;
	logicalDevice->container.barrierAccumulators = nullptr;
	logicalDevice->container.barriersQueue = nullptr;
	logicalDevice->container.currentBarrierAccumulationTop = 0;
	logicalDevice->container.maxBarrierAccumulationCount = 0;
}

void RenderInstance::CleanInitializeWindowsSurface(RenderWindowSpecificData* windowSurface)
{
	*windowSurface = {};
}

void RenderInstance::CleanInitializeSwapChain(RenderSwapchainData* swapChain)
{
	swapChain->swapChainIdx = EntryHandle();
	swapChain->width = 0;
	swapChain->height = 0;
	swapChain->imageCount = 0;
	swapChain->deviceIndex = -1;

	for (int i = 0; i < MAX_INSTANCE_FRAME_IN_FLIGHT; i++)
	{
		swapChain->rendererFinishedSemaphores[i] = EntryHandle();
	}

	for (int i = 0; i < MAX_SWC_IMAGE_COUNT; i++)
	{
		swapChain->rendererWaitSemaphores[i] = EntryHandle();
		swapChain->textureIds[i] = -1;
	}
}

void RenderInstance::CleanInitializeBufferHandle(RenderBufferDescription* bufferHandle)
{
	bufferHandle->bufferHandle = EntryHandle();
	bufferHandle->type = 0;
	bufferHandle->deviceIndex = -1;
}

void RenderInstance::CleanInitializeImagePool(ImagePoolDescription* imagePool)
{
	imagePool->deviceIndex = -1;
	imagePool->imagePoolType = 0;
	imagePool->imagePoolHandle = EntryHandle();
	imagePool->imagePoolSize = 0;
}

void RenderInstance::CleanInitializePipelineHandle(PipelineHandle* pipelineHandle)
{
	*pipelineHandle = {};
	pipelineHandle->pipelineIdentifierGroup = -1;
	pipelineHandle->vertexBufferHandle = -1;
	pipelineHandle->indexBufferHandle = -1;
	pipelineHandle->indirectBufferHandle = -1;
	pipelineHandle->indirectCountBufferHandle = -1;
	pipelineHandle->indirectDispatchCommandHandle = -1;
	pipelineHandle->indirectBufferHandle = -1;

	for (int i = 0; i < 16; i++)
	{
		pipelineHandle->resourceSets[i].descriptorManagerIndex = -1;
		pipelineHandle->resourceSets[i].descriptorSetIndex = -1;
	}
}

void RenderInstance::CleanInitializeAttachmentGraph(AttachmentGraphsDescriptorInstance* attachmentGraph)
{
	attachmentGraph->graphsDescriptor.attachmentGraphsCount = 0;
	attachmentGraph->graphsDescriptor.resourceCount = 0;

	for (int i = 0; i < MAX_GRAPH_RESOURCES; i++)
	{
		attachmentGraph->graphsDescriptor.resources[i].format = ImageFormat::IMAGE_UNKNOWN;
		attachmentGraph->graphsDescriptor.resources[i].msaa = 0;
		attachmentGraph->graphsDescriptor.resources[i].viewType = AttachmentViewType::STATIC;
	}

	for (int i = 0; i < MAX_GRAPH_RESOURCES; i++)
	{
		for (int g = 0; g < MAX_SAMPLE_COUNT_LEVEL; g++)
		{
			for (int k = 0; k < MAX_RESOURCE_IMAGES; k++)
			{
				attachmentGraph->resourceInstances[i].textureIds[g][k] = -1;
			}
		}

		attachmentGraph->resourceInstances[i].imageCount = 0;
		attachmentGraph->resourceInstances[i].sampHi = 0;
		attachmentGraph->resourceInstances[i].sampLo = 0;
		attachmentGraph->resourceInstances[i].usage = 0;
	}

	for (int g = 0; g < MAX_ATTACHMENT_GRAPHS; g++)
	{
		for (int i = 0; i < MAX_GRAPH_RENDER_PASSES; i++)
		{
			for (int sp = 0; sp < attachmentGraph->graphsDescriptor.graphs[g].holders[i].subPassesCount; sp++)
			{
				attachmentGraph->graphsDescriptor.graphs[g].holders[i].subPasses[sp].attachmentCount = 0;
				attachmentGraph->graphsDescriptor.graphs[g].holders[i].subPasses[sp].colorCount = 0;
				attachmentGraph->graphsDescriptor.graphs[g].holders[i].subPasses[sp].depthStencilCount = 0;
				attachmentGraph->graphsDescriptor.graphs[g].holders[i].subPasses[sp].resolveCount = 0;

				for (int j = 0; j < MAX_RENDER_PASS_DESCRIPTIONS; j++)
				{
					attachmentGraph->graphsDescriptor.graphs[g].holders[i].subPasses[sp].descs[j].attachType = 0;
					attachmentGraph->graphsDescriptor.graphs[g].holders[i].subPasses[sp].descs[j].dstLayout = ImageLayout::UNDEFINED;
					attachmentGraph->graphsDescriptor.graphs[g].holders[i].subPasses[sp].descs[j].srcLayout = ImageLayout::UNDEFINED;
					attachmentGraph->graphsDescriptor.graphs[g].holders[i].subPasses[sp].descs[j].resourceIndex = -1;
					attachmentGraph->graphsDescriptor.graphs[g].holders[i].subPasses[sp].descs[j].loadOp = AttachmentLoadUsage::ATTACHNOCARE;
					attachmentGraph->graphsDescriptor.graphs[g].holders[i].subPasses[sp].descs[j].storeOp = AttachmentStoreUsage::ATTACHDISCARD;
				}
			}
		}
	}
}

void RenderInstance::CleanInitializeAttachmentGraphsInstance(AttachmentGraphInstance* attachmentGraphInstance)
{
	attachmentGraphInstance->graphLayout = nullptr;
	attachmentGraphInstance->deviceIndex = -1;

	for (int i = 0; i < MAX_GRAPH_RENDER_PASSES; i++)
	{
		attachmentGraphInstance->passes[i].attachInstCount = 0;

		for (int j = 0; j < MAX_SAMPLE_COUNT_LEVEL; j++)
		{
			attachmentGraphInstance->passes[i].baseRenderPass[j] = -1;
			attachmentGraphInstance->passes[i].baseRenderTarget[j] = -1;
		}
		attachmentGraphInstance->passes[i].maxSampleCount = 0;

		for (int sp = 0; sp < MAX_RENDER_SUBPASSES; sp++)
		{
			attachmentGraphInstance->passes[i].graphicsOTQIndex[sp] = -1;
		}

		attachmentGraphInstance->passes[i].rpType = RenderPassType::SWAPCHAIN_IMAGE_COUNT;
		attachmentGraphInstance->passes[i].currentSampleCount = 0;
		attachmentGraphInstance->passes[i].subPassesCount = 0;

		
		for (int j = 0; j < MAX_RENDER_PASS_DESCRIPTIONS; j++)
		{
			attachmentGraphInstance->passes[i].attachInst[j].attachmentResource = -1;
			attachmentGraphInstance->passes[i].attachInst[j].clear = {};
			attachmentGraphInstance->passes[i].attachInst[j].descLayout = nullptr;
		}
		
	}
}

void RenderInstance::CleanInitializeRenderTargetQueue(RenderQueue* renderTargetQueue)
{
	renderTargetQueue->queueCount = 0;
	memset(renderTargetQueue->pipelines, -1, sizeof(int) * 63);
}

void RenderInstance::CleanInitializeComputeQueue(ComputeQueue* computeQueue)
{
	computeQueue->queueCount = 0;
	memset(computeQueue->pipelines, -1, sizeof(int) * 63);
}

void RenderInstance::CleanInitializeTextureResourceHandle(RenderTextureDescription* textureResourceHandle)
{
	*textureResourceHandle = {};
	
	textureResourceHandle->textureIndex = EntryHandle();
	
	textureResourceHandle->resourceStatusIndex = -1;

	textureResourceHandle->deviceIndex = -1;

	textureResourceHandle->format = ImageFormat::IMAGE_UNKNOWN;

	textureResourceHandle->deviceIndex = -1;
	
	for (int i = 0; i<MAX_VIEWS_ATTACHED_TO_TEXTURE; i++)
		textureResourceHandle->viewIndex[i] = -1;
}

void RenderInstance::CleanInitializeTextureViewsResourceHandle(RenderImageViewDescription* textureViewsResourceHandle)
{
	*textureViewsResourceHandle = {};
	textureViewsResourceHandle->desiredLayoutForView = ImageLayout::UNDEFINED;
	textureViewsResourceHandle->viewIndex = EntryHandle();
}

void RenderInstance::CleanInitializeResourceStatus(ResourceStatus* resourceStatus)
{
	*resourceStatus = {};
}

void RenderInstance::CleanInitializePipelineInfo(GenericPipelineStateInfo* pipelineInfo)
{
	*pipelineInfo = {};
	pipelineInfo->depthFormat = ImageFormat::IMAGE_UNKNOWN;
	pipelineInfo->colorFormat = ImageFormat::IMAGE_UNKNOWN;
}

void RenderInstance::CleanInitializeAllocation(RenderAllocation* allocation)
{
	*allocation = {};
	allocation->viewIndex = EntryHandle();
	allocation->memIndex = -1;
	allocation->parentAllocation = -1;
	allocation->resourceStatus = -1;
	allocation->formatType = ComponentFormatType::NO_BUFFER_FORMAT;
	allocation->deviceIndex = -1;
}

void RenderInstance::CleanInitializeDescriptorManager(ShaderResourceManager* descriptorManager)
{
	*descriptorManager = {};
	descriptorManager->deviceResourceHeap = EntryHandle();
	descriptorManager->deviceIndex = -1;
}

void RenderInstance::CleanInitializeGpuCommandStream(GPUCommandStreamAllocator* gpuCommandStream)
{
	*gpuCommandStream = {};
}

void RenderInstance::CleanInitializeShaderGraph(ShaderGraph* shaderGraph)
{
	*shaderGraph = {};

	shaderGraph->deviceIndex = -1;

	for (int i = 0; i < MAX_SHADER_MAPS; ++i)
	{
		shaderGraph->shaderMaps[i].shaderReference = -1;
	}

	for (int i = 0; i < MAX_SHADER_RESOURCES; ++i)
	{
		shaderGraph->shaderResources[i].rangeIndex = -1;
	}

	for (int i = 0; i < MAX_SHADER_RESOURCE_SET_TEMPLATES; ++i)
	{
		shaderGraph->shaderResourceSetTemplates[i].vulkanDescLayout = -1;
		shaderGraph->shaderResourceSetTemplates[i].dx12DescriptorTable = -1;
		shaderGraph->shaderResourceSetTemplates[i].resourceStart = -1;
	}
}

void RenderInstance::CleanInitializeGraphPipeline(GraphPipelineDescription* desc)
{
	desc->instanceData.frameGraphCount = 0;
	desc->instanceData.pipelineCount = 0;

	memset(desc->instanceData.frameGraphIndices, -1, sizeof(int) * MAX_FRAME_GRAPHS_RENDER_PASS_COMBOS);
	memset(desc->instanceData.frameGraphRenderPasses, -1, sizeof(int) * MAX_FRAME_GRAPHS_RENDER_PASS_COMBOS);
	memset(desc->instanceData.frameGraphPipelineIndices, -1, sizeof(int) * MAX_FRAME_GRAPHS_RENDER_PASS_COMBOS);
}

void RenderInstance::CleanInitializeShaderResourceSet(ShaderResourceDescriptorSetInfo* info)
{
	*info = {};
}

void RenderInstance::CleanInitializeShaderTemplateInfo(RenderShaderResourceTemplateInfo* info)
{
	*info = {};
}

void RenderInstance::CleanInitializeRenderTargetInfo(RenderTargetInfo* info)
{
	*info = {};
}
void RenderInstance::CleanInitializeRenderPass(RenderOldStyleVulkanRenderPassInfo* info)
{
	*info = {};
}

int MemoryDriverTransferPool::Create(void* data, int size, AllocationInstanceIndex& allocationIndex, int allocOffset, int copies)
{
	int link = Find(allocationIndex, allocOffset);

	BufferMemoryTransferRegion* region = nullptr;

	if (link < 0)
	{
		int regionAlloc = AllocSlot();

		if (regionAlloc < 0) return -1;

		region = &transferRegions[regionAlloc];

		regionLinks[regionAlloc] = -1;

		region->allocationIndex = allocationIndex;
		region->allocoffset = allocOffset;
		region->size = size;
		region->data = data;

		Insert(regionAlloc);
	}
	else
	{
		region = &transferRegions[link];
		region->data = data;
		region->allocoffset = allocOffset;
		region->size = size;
	}

	region->copyCount = copies;

	return 0;
}

void MemoryDriverTransferPool::Insert(int newlink)
{
	int* test = &linkHead;
	
	while ((*test >= 0) && (transferRegions[(*test)].allocationIndex <= transferRegions[newlink].allocationIndex))
	{
		test = &(regionLinks[(*test)]);
	}
	
	regionLinks[newlink] = *test;
	*test = newlink;
}

int MemoryDriverTransferPool::Find(AllocationInstanceIndex& allocationIndex, int offset)
{
	int link = linkHead;
	
	while (link >= 0 && (transferRegions[link].allocationIndex != allocationIndex || transferRegions[link].allocoffset != offset))
	{
		link = regionLinks[link];
	}

	return (link);
}

int MemoryDriverTransferPool::PopLink(BufferMemoryTransferRegion* outputRegion, int link, int** popprev)
{
	if (link < 0 || link >= ddsRegionSize) return -1;
	outputRegion->allocationIndex = transferRegions[link].allocationIndex;
	outputRegion->size = transferRegions[link].size;
	outputRegion->copyCount = transferRegions[link].copyCount;
	outputRegion->data = transferRegions[link].data;
	outputRegion->allocoffset = transferRegions[link].allocoffset;
	
	int linkRet = regionLinks[link];
	
	if (transferRegions[link].copyCount > 1)
	{
		transferRegions[link].copyCount--;
		*popprev = &regionLinks[link];
	}
	else
	{
		*(*popprev) = linkRet;
		FreeSlot(link);
		transferRegions[link].allocationIndex = -1;
		transferRegions[link].size = 0;
		transferRegions[link].copyCount = -1;
		transferRegions[link].allocoffset = -1;
		transferRegions[link].data = nullptr;
	}

	return linkRet;
}

int TransferCommandsPool::Create(AllocationInstanceIndex& allocationIndex, int size, int allocOffset, uint32_t fillValue, int copies)
{
	int link = Find(allocationIndex, allocOffset);
	TransferCommand* region = nullptr;

	if (link < 0)
	{
		int slot = AllocSlot();
		if (slot < 0) return -1;

		region = &transferRegions[slot];

		region->allocationIndex = allocationIndex;
		region->offset = allocOffset;
		region->size = size;
		region->fillVal = fillValue;

		Insert(slot);
	}
	else
	{
		region = &transferRegions[link];
		region->fillVal = fillValue;
		region->offset = allocOffset;
		region->size = size;
	}

	region->copycount = copies;

	return 0;
}

void TransferCommandsPool::Insert(int newlink)
{
	int* test = &linkHead;

	while (*test >= 0)
	{
		test = &(regionLinks[*test]);
	}

	regionLinks[newlink] = *test;
	*test = newlink;
}

int TransferCommandsPool::Find(AllocationInstanceIndex& allocationIndex, int offset)
{
	int link = linkHead;
	
	while ((link >= 0) && (transferRegions[link].allocationIndex != allocationIndex || transferRegions[link].offset != offset))
	{
		link = regionLinks[link];
	}

	return link;
}

int TransferCommandsPool::PopLink(TransferCommand* outputRegion, int link, int** popprev)
{
	if (link < 0 || link >= ddsRegionSize) return -1;

	outputRegion->allocationIndex = transferRegions[link].allocationIndex;
	outputRegion->size = transferRegions[link].size;
	outputRegion->copycount = transferRegions[link].copycount;
	outputRegion->fillVal = transferRegions[link].fillVal;
	outputRegion->offset = transferRegions[link].offset;

	int linkRet = regionLinks[link];

	if (transferRegions[link].copycount > 1)
	{
		transferRegions[link].copycount--;
		*popprev = &regionLinks[link];
	}
	else
	{
		*(*popprev) = linkRet;

		FreeSlot(link);

		TransferCommand* region = &transferRegions[link];

		region->allocationIndex = -1;
		region->size = 0;
		region->copycount = -1;
		region->offset = -1;
		region->fillVal = 0;
	}

	return linkRet;
}

int ImageMemoryUpdateManager::Create(void* data, TextureIndex textureIndex, size_t totalSize, int width, int height, int mipLevels, int layerCount, int mipStart, int layerStart, ImageViewAspectMask mask)
{
	int link = Find(textureIndex);
	TextureMemoryRegion* region = nullptr;

	if (link >= 0) return -1;

	int regionAlloc = AllocSlot();

	if (regionAlloc < 0) return -1;

	region = &transferRegions[regionAlloc];

	regionLinks[regionAlloc] = -1;

	region->textureMemoryHandlingFlags = TEXTURE_RAW_MEMORY_TYPE;
	region->uploaderContext.imageMemory.data = data;
	region->height = height;
	region->width = width;
	region->uploaderContext.imageMemory.totalSize = totalSize;
	region->mipLevels = mipLevels;
	region->textureIndex = textureIndex;
	region->uploaderContext.imageMemory.currentPointerUpdate = 0;
	region->layerCount = layerCount;
	region->mipStart = mipStart;
	region->layerStart = layerStart;
	region->transferMask = mask;

	Insert(regionAlloc);

	return 0;
}

int ImageMemoryUpdateManager::Create(TextureIndex textureIndex, OSFileHandle fileHandle, int width, int height, int mipLevels, int layerCount, int mipStart, int layerStart, ImageViewAspectMask mask)
{
	int link = Find(textureIndex);
	TextureMemoryRegion* region = nullptr;

	if (link >= 0) return -1;

	int regionAlloc = AllocSlot();

	if (regionAlloc < 0) return -1;

	region = &transferRegions[regionAlloc];

	regionLinks[regionAlloc] = -1;

	region->textureMemoryHandlingFlags = TEXTURE_FILE_MEMORY_TYPE;
	region->uploaderContext.imageFile.fileHandle = fileHandle;
	region->height = height;
	region->width = width;
	region->mipLevels = mipLevels;
	region->textureIndex = textureIndex;
	region->layerCount = layerCount;
	region->mipStart = mipStart;
	region->layerStart = layerStart;
	region->transferMask = mask;

	Insert(regionAlloc);

	return 0;
}

void ImageMemoryUpdateManager::Insert(int newlink)
{
	regionLinks[newlink] = linkHead;
	linkHead = newlink;
}

int ImageMemoryUpdateManager::Find(TextureIndex textureIndex)
{
	return (-1);
}

int ImageMemoryUpdateManager::PopLink(TextureMemoryRegion* outputRegion, int link, int** popprev)
{
	if (link < 0 || link >= ddsRegionSize)
		return -1;

	int regionIndex = link;
	TextureMemoryRegion* src = &transferRegions[regionIndex];

	if (src->textureMemoryHandlingFlags & TEXTURE_RAW_MEMORY_TYPE)
	{
		outputRegion->uploaderContext.imageMemory.data = src->uploaderContext.imageMemory.data;
		outputRegion->uploaderContext.imageMemory.totalSize = src->uploaderContext.imageMemory.totalSize;
		outputRegion->uploaderContext.imageMemory.currentPointerUpdate = src->uploaderContext.imageMemory.currentPointerUpdate;
	}
	else if (src->textureMemoryHandlingFlags & TEXTURE_FILE_MEMORY_TYPE)
	{
		outputRegion->uploaderContext.imageFile.fileHandle = src->uploaderContext.imageFile.fileHandle;
	}

	outputRegion->textureMemoryHandlingFlags = src->textureMemoryHandlingFlags;
	outputRegion->textureIndex = src->textureIndex;
	outputRegion->width = src->width;
	outputRegion->height = src->height;
	outputRegion->mipLevels = src->mipLevels;

	outputRegion->layerCount = src->layerCount;
	outputRegion->transferMask = src->transferMask;
	outputRegion->mipStart = src->mipStart;
	outputRegion->layerStart = src->layerStart;

	int linkRet = regionLinks[link];

	FreeSlot(link);

	src->uploaderContext.imageMemory.data = nullptr;
	src->uploaderContext.imageMemory.totalSize = 0;
	src->uploaderContext.imageMemory.currentPointerUpdate = 0;
	src->textureIndex = 0;
	src->width = 0;
	src->height = 0;
	src->mipLevels = 0;
	src->layerCount = -1;
	src->layerStart = -1;
	src->mipStart = -1;
	src->transferMask = 0;

	return linkRet;
}

int ShaderResourceUpdatePool::Create(ShaderResourceManagerIndex descriptorManagerIndex, DescriptorSetInstanceIndex descriptorid, int bindingindex, ShaderResourceType type, void* data, int cachedDataSize, int copies)
{
	ShaderResourceUpdate* region = nullptr;

	int regionAlloc = AllocSlot();

	if (regionAlloc < 0) return -1;

	region = &transferRegions[regionAlloc];

	region->descriptorManagerIndex = descriptorManagerIndex;
	region->data = data;
	region->dataSize = cachedDataSize;
	region->descriptorSet = descriptorid;
	region->bindingIndex = bindingindex;
	region->type = type;
	region->copyCount = copies;

	regionLinks[regionAlloc] = -1;

	Insert(regionAlloc);

	return 0;
}

void ShaderResourceUpdatePool::Insert(int index)
{
	DescriptorSetInstanceIndex newid = transferRegions[index].descriptorSet;
	int newbindingindex = transferRegions[index].bindingIndex;
	int* test = &linkHead;

	while ((*test >= 0) && (transferRegions[(*test)].descriptorSet <= newid))
	{
		if (transferRegions[(*test)].bindingIndex < newbindingindex)
			break;
		test = &(regionLinks[(*test)]);
	}

	regionLinks[index] = *test;
	*test = index;
}

int ShaderResourceUpdatePool::Find(DescriptorSetInstanceIndex descriptor, int bindingindex)
{
	int link = linkHead;

	while ((link >= 0) && ((transferRegions[link].descriptorSet != descriptor) || (transferRegions[link].bindingIndex != bindingindex)))
	{
		link = regionLinks[link];
	}

	return (link);
}

int ShaderResourceUpdatePool::PopLink(ShaderResourceUpdate* outputRegion, int link, int** popprev)
{
	if (link < 0 || link >= ddsRegionSize) return -1;

	ShaderResourceUpdate* region = &transferRegions[link];

	outputRegion->type = region->type;
	outputRegion->descriptorSet = region->descriptorSet;
	outputRegion->bindingIndex = region->bindingIndex;
	outputRegion->copyCount = region->copyCount;
	outputRegion->dataSize = region->dataSize;
	outputRegion->data = region->data;
	outputRegion->descriptorManagerIndex = region->descriptorManagerIndex;

	int linkRet = regionLinks[link];

	if (region->copyCount > 1)
	{
		region->copyCount--;
		*popprev = &regionLinks[link];
	}
	else
	{
		*(*popprev) = linkRet;

		FreeSlot(link);
		
		region->bindingIndex = -1;
		region->copyCount = -1;
		region->data = nullptr;
		region->descriptorSet = -1;
		region->type = ShaderResourceType::INVALID_SHADER_RESOURCE;
		region->dataSize = -1;
		region->descriptorManagerIndex = -1;
	}

	return linkRet;
}