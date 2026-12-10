// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "HAL/PlatformMemory.h"
#include "Misc/Guid.h"
#include "Templates/SharedPointer.h"

#include "SharedMemoryMediaCapture.h"
#include "SharedMemoryMediaPlatform.h"

/**
 * Metal RHI implementation of FSharedMemoryMediaPlatform. It shares textures between processes of the same user.
 *
 * Each shared texture is an IOSurface that the sender and its receivers wrap in identical Metal textures. The sender
 * publishes what a receiver needs to wrap it in a small named shared memory region derived from the texture Guid. The
 * IOSurface itself travels as a Mach send right (IOSurfaceCreateMachPort): each sending process checks in one bootstrap
 * service, named after its process id, that answers requests for the textures it shares, only from processes of the
 * same user. Surfaces are not looked up by global id, which macOS deprecated because any process could read them.
 *
 * The rest of the protocol is unchanged: as with D3D12, the processes take turns with a texture through the capture's
 * fences and the receivers' frame acks. A receiver of a sender that uses another RHI fails to find the texture.
 *
 * bCrossGpu has no effect.
 */
class FSharedMemoryMediaPlatformMetal : public FSharedMemoryMediaPlatform
{
public:

	//~ Begin FSharedMemoryMediaPlatform interface
	virtual FTextureRHIRef CreateSharedTexture(EPixelFormat Format, bool bSrgb, int32 Width, int32 Height, const FGuid& Guid, uint32 BufferIdx, bool bCrossGpu) override;
	virtual void ReleaseSharedTexture(uint32 BufferIdx) override;
	virtual FTextureRHIRef OpenSharedTextureByGuid(const FGuid& Guid, FSharedMemoryMediaTextureDescription& OutTextureDescription) override;
	//~ End FSharedMemoryMediaPlatform interface

	virtual ~FSharedMemoryMediaPlatformMetal();

private:

	/** Logs why a texture could not be opened, once per texture, since the player retries every frame. */
	void LogOpenFailure(const FGuid& Guid, const FString& Reason);

	/** Dummy bool to get the registration call made */
	static bool bRegistered;

	/** Factory function to create this rhi platform instance. It is registered with and called by FSharedMemoryMediaPlatformFactory */
	static TSharedPtr<FSharedMemoryMediaPlatform> CreateInstance();

	/** Guids of the textures this sender shares, by buffer index */
	FGuid SharedTextureGuids[UE::SharedMemoryMedia::SenderNumBuffers];

	/** Regions where this sender publishes how to open each texture, by buffer index */
	FPlatformMemory::FSharedMemoryRegion* TextureInfoRegions[UE::SharedMemoryMedia::SenderNumBuffers] = {};

	/** Textures already reported as failing to open */
	TSet<FGuid> ReportedOpenFailures;

	/** When to ask again the senders of textures they did not hand out */
	TMap<FGuid, double> SurfaceRequestRetrySeconds;
};
