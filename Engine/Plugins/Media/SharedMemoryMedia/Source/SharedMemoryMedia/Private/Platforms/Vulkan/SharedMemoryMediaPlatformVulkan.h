// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "Containers/Map.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformMemory.h"
#include "Misc/Guid.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

#include "SharedMemoryMediaCapture.h"
#include "SharedMemoryMediaPlatform.h"

namespace UE::SharedMemoryMediaVulkan::Private
{
	class FFdBroker;
	struct FSharedTextureInfo;
	struct FCrossGpuTexture;
}

/**
 * Vulkan RHI implementation of FSharedMemoryMediaPlatform. It shares textures between processes on the same machine.
 *
 * In same-GPU mode, the sender creates each shared image itself, with dedicated exportable memory, and publishes what a receiver needs to
 * create an identical image and import that memory in a small named shared memory region derived from the texture Guid.
 * The memory handle travels separately:
 *   - Windows: a named NT handle, "Global\SharedMemoryMediaVulkan_{Guid}", that the receiver imports by name.
 *   - Linux: an opaque fd, which cannot be opened by name. The sender hands it out over an abstract unix socket named
 *     after the texture Guid, to processes of the same user.
 * The rest of the protocol is unchanged. These names never match the D3D12 platform's, so a D3D12 receiver of a Vulkan
 * sender, or the reverse, fails to find the texture instead of opening a handle it cannot use.
 *
 * Every process acquires the image from VK_QUEUE_FAMILY_EXTERNAL before its copy and releases it back after, always in
 * the layout of SRVMask access. The sender releases a new image once, so that its first acquire matches a release too.
 *
 * With bCrossGpu, each process instead owns a local image and imports a shared host allocation as a Vulkan buffer.
 * Windows opens it by name; Linux receives an anonymous memory fd through the same broker as opaque images.
 * GPU copies transfer tightly packed pixels through that allocation; the CPU only coordinates frame readiness.
 * This requires VK_EXT_external_memory_host and a coherent host-visible import memory type on every participating GPU.
 */
class FSharedMemoryMediaPlatformVulkan : public FSharedMemoryMediaPlatform
{
public:

	//~ Begin FSharedMemoryMediaPlatform interface
	virtual FTextureRHIRef CreateSharedTexture(EPixelFormat Format, bool bSrgb, int32 Width, int32 Height, const FGuid& Guid, uint32 BufferIdx, bool bCrossGpu) override;
	virtual void ReleaseSharedTexture(uint32 BufferIdx) override;
	virtual FTextureRHIRef OpenSharedTextureByGuid(const FGuid& Guid, FSharedMemoryMediaTextureDescription& OutTextureDescription) override;
	virtual void BeginSharedAccess(FRHICommandList& RHICmdList, FRHITexture* SharedTexture) override;
	virtual void EndSharedAccess(FRHICommandList& RHICmdList, FRHITexture* SharedTexture) override;
	virtual bool NeedsSharedAccess() const override;
	//~ End FSharedMemoryMediaPlatform interface

	FSharedMemoryMediaPlatformVulkan();
	virtual ~FSharedMemoryMediaPlatformVulkan();

private:
	friend class FSharedMemoryMediaVulkanTextureLifetimeTest;

	/** Logs why a texture could not be opened, once per texture, since the player retries every frame. */
	void LogOpenFailure(const FGuid& Guid, const FString& Reason);

	/** Creates/opens a local image backed by the cross-GPU buffer transport. Render thread only. */
	FTextureRHIRef CreateCrossGpuTexture(const FGuid& Guid, UE::SharedMemoryMediaVulkan::Private::FSharedTextureInfo& Info, bool bSender);

	/** Returns true for a cross-GPU texture, including the side of access which does not need a copy. */
	bool CrossGpuAccess(FRHICommandList& RHICmdList, FRHITexture* Texture, bool bBegin);

	/** Registrations expire when the RHI texture is deleted, before its GPU resources are retired. */
	TMap<FRHITexture*, TWeakPtr<UE::SharedMemoryMediaVulkan::Private::FCrossGpuTexture, ESPMode::ThreadSafe>> CrossGpuTextures;
	FCriticalSection CrossGpuTexturesCriticalSection;

	/** Dummy bool to get the registration call made */
	static bool bRegistered;

	/** Factory function to create this rhi platform instance. It is registered with and called by FSharedMemoryMediaPlatformFactory */
	static TSharedPtr<FSharedMemoryMediaPlatform> CreateInstance();

	/** Guids of the textures this sender shares, by buffer index */
	FGuid SharedTextureGuids[UE::SharedMemoryMedia::SenderNumBuffers];

	/** Regions where this sender publishes how to open each texture, by buffer index */
	FPlatformMemory::FSharedMemoryRegion* TextureInfoRegions[UE::SharedMemoryMedia::SenderNumBuffers] = {};

#if PLATFORM_WINDOWS
	/** Named NT handles of the exported memory, by buffer index. The name only exists while its handle is open. */
	void* SharedHandles[UE::SharedMemoryMedia::SenderNumBuffers] = {};
#elif PLATFORM_LINUX
	/** Hands out the exported memory fds to receivers */
	TUniquePtr<UE::SharedMemoryMediaVulkan::Private::FFdBroker> FdBroker;
#endif

	/** Textures already reported as failing to open */
	TSet<FGuid> ReportedOpenFailures;
};
