// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Delegates/DelegateCombinations.h"

#include "FXCommon.generated.h"

class FPrimitiveDrawInterface;
class FSceneView;

/**
 * Engine-side delegates that FX implementations (Cascade, etc.) hook to receive engine events
 * without forcing the Engine module to depend on those plugins.
 */
struct FEngineFXDelegates
{
	/** Broadcast each tick (under STAT macro) so FX systems can refresh particle memory stats. */
	DECLARE_MULTICAST_DELEGATE(FOnUpdateParticleMemoryStats);
	static ENGINE_API FOnUpdateParticleMemoryStats OnUpdateParticleMemoryStats;

	/** Editor-only: broadcast from level editor draw so FX systems can draw debug helpers (bDrawParticleHelpers). */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnDrawFXSystemHelpers, const FSceneView*, FPrimitiveDrawInterface*);
	static ENGINE_API FOnDrawFXSystemHelpers OnDrawFXSystemHelpers;
};

enum class EModuleChangeReason;

/**
 * Engine-side soft lookups for Cascade-only UClasses
 */
struct FCascadeTypeLookup
{
	static ENGINE_API UClass* GetParticleSystemClass();
	static ENGINE_API UClass* GetParticleSystemComponentClass();
	static ENGINE_API UClass* GetParticleModuleClass();
	static ENGINE_API UClass* GetEmitterClass();
	static ENGINE_API UClass* GetParticleEventManagerClass();

	static ENGINE_API bool IsParticleSystem(const UObject* Object);
	static ENGINE_API bool IsParticleSystemComponent(const UObject* Object);
	static ENGINE_API bool IsParticleModule(const UObject* Object);
	static ENGINE_API bool IsEmitter(const UObject* Object);
	static ENGINE_API bool IsParticleEventManager(const UObject* Object);

private:
	static void InvalidateCache();

	static void OnModulesChanged(FName ModuleName, EModuleChangeReason Reason);
	friend struct FCascadeTypeLookupRegistration;
};

UENUM()
enum class EPSCPoolMethod : uint8
{
	/**
	* PSC is will be created fresh and not allocated from the pool.
	*/
	None,

	/**
	* PSC is allocated from the pool and will be automatically released back to it.
	* User need not handle this any more that other PSCs but interaction with the PSC after the tick it's spawned in are unsafe.
	* This method is useful for one-shot fx that you don't need to keep a reference to and can fire and forget.
	*/
	AutoRelease,

	/**
	* PSC is allocated from the pool but will NOT be automatically released back to it. User has ownership of the PSC and must call ReleaseToPool when finished with it otherwise the PSC will leak.
	* Interaction with the PSC after it has been released are unsafe.
	* This method is useful for persistent FX that you need to modify parameters upon etc over it's lifetime.
	*/
	ManualRelease,


	/**
	Special entry allowing manual release PSCs to be manually released but wait until completion to be returned to the pool.
	*/
	ManualRelease_OnComplete UMETA(Hidden),

	/**
	Special entry that marks a PSC as having been returned to the pool. All PSCs currently in the pool are marked this way.
	*/
	FreeInPool UMETA(Hidden),
};
