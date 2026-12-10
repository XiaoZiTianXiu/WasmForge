// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Module/UAFModuleInstanceComponent.h"
#include "MoverSimulationTypes.h"
#include "MoverTypes.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"

#include "UAFMoverOutputCache.generated.h"

#define UE_API MOVERANIMNEXT_API

class UMoverComponent;

namespace UE::UAF::Mover
{
	// Where the cache gets the most recent Mover frame from: called with a reader, runs the reader once on the frame's
	// time step and additional output data and returns true, or returns false when there is no frame.
	// UMoverComponent::ReadAdditionalSimulationOutputFrame has this shape.
	using FOutputFrameSource = TFunctionRef<bool(TFunctionRef<void(const FMoverTimeStep&, const FMoverDataCollection&)>)>;

	/**
	 * Cache for one frame's Mover additional output entries. The first Get after Invalidate reads the frame once
	 * and copies all subscribed types out of it, so every read in one execution sees the same frame. A type
	 * subscribes on its first Get; subsequent reads are included in the single fill.
	 */
	struct FOutputCache
	{
		// Forgets the frame, keeps the subscriptions. The next Get reads again.
		UE_API void Invalidate();

		// Returns the DataType entry from the cached frame, reading and filling the cache on the first call after Invalidate.
		// Returns null when there is no frame or the frame has no such entry.
		// A null DataType fills the cache without asking for a specific entry.
		UE_API const FMoverDataStructBase* Get(const UScriptStruct* DataType, FOutputFrameSource Source);

		template <typename T>
		const T* Get(FOutputFrameSource Source)
		{
			return static_cast<const T*>(Get(T::StaticStruct(), Source));
		}

		// True once a Get since the last Invalidate found a frame
		bool HasFrame() const { return bHasFrame; }

		// The time step of the cached frame; meaningful when HasFrame()
		const FMoverTimeStep& GetFrameTimeStep() const { return FrameTimeStep; }

		int32 NumSubscribedTypes() const { return SubscribedTypes.Num(); }

	private:
		// Types asked for so far, copied out together on each fill
		TArray<TObjectKey<UScriptStruct>> SubscribedTypes;
		// Copies of the subscribed entries present in the current frame.
		FMoverDataCollection Entries;
		FMoverTimeStep FrameTimeStep;
		// A fill has run since the last Invalidate
		bool bFilled = false;
		// That fill found a frame
		bool bHasFrame = false;
	};
}

/**
 * Module instance component that holds an FOutputCache reading from the Mover component on the same actor. Invalidates
 * the cache at the start of every execution, so each execution reads the Mover frame once on the first Get.
 * Code running inside a Mover step should read the step context instead of this cache.
 */
USTRUCT()
struct FUAFMoverOutputCacheComponent : public FUAFModuleInstanceComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

	// The entry of DataType from this execution's Mover frame, null when there is none. Valid until the next execution.
	UE_API const FMoverDataStructBase* Get(const UScriptStruct* DataType);

	template <typename T>
	const T* Get()
	{
		return static_cast<const T*>(Get(T::StaticStruct()));
	}

	// The time step of this execution's Mover frame. Returns null when there is no frame. Reads the frame on the first call.
	UE_API const FMoverTimeStep* GetFrameTimeStep();

private:
	UE_API virtual void OnBeginExecution(float InDeltaTime) override;

	// The actor's Mover component is a game thread object. Looked up once on the first read, then cached. Pinned on each read.
	UE_API const UMoverComponent* ResolveMoverComponent();

	UE::UAF::Mover::FOutputCache Cache;
	TWeakObjectPtr<const UMoverComponent> MoverComponent;
	bool bLookedUpMoverComponent = false;
};

#undef UE_API
