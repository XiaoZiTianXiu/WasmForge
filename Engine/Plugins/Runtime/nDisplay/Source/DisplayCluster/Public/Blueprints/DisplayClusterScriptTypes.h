// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Cluster/DisplayClusterClusterEvent.h"
#include "Cluster/IDisplayClusterClusterManager.h"
#include "UObject/Object.h"

#include "DisplayClusterScriptTypes.generated.h"


/** Render synchronization state of this cluster node, as returned by UDisplayClusterBlueprintLib::GetSyncStatus. */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTER_API FDisplayClusterSyncStatus
{
	GENERATED_BODY()

	/** Render sync policy in use on this node (e.g. "ethernet", "nvidia_pb", "none" when headless). Empty outside a cluster session. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	FString PolicyType;

	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	bool bIsVblankMonitoring = false;

	/** Time of the last V-blank, in seconds of FPlatformTime::Seconds(); 0 when unavailable. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	double LastVblankTime = 0.0;

	/**
	 * Whether the counters below are set. Only the NVIDIA present barrier policy provides them, once the barrier is joined.
	 * They are read at each present after the first GetSyncStatus call, so that call usually has none.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	bool bHasPresentBarrierStats = false;

	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	int64 PresentCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	int64 PresentInSyncCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	int64 FlipInSyncCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	int64 RefreshCount = 0;
};


/** Render state of one viewport, as returned by UDisplayClusterBlueprintLib::GetViewportRenderStates. */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTER_API FDisplayClusterViewportRenderState
{
	GENERATED_BODY()

	/** Unique viewport id (ICVFX viewports have generated ids). */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	FString ViewportId;

	/** Cluster node that renders the viewport. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	FString NodeId;

	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	bool bEnabled = false;

	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	bool bVisible = false;

	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	bool bSkipRendering = false;

	/** Rendering is frozen: the viewport shows its last rendered frame. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	bool bFrozen = false;

	/** Position and size in the node's backbuffer, in pixels. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	FIntRect Rect = FIntRect(0, 0, 0, 0);

	/** GPU that renders the viewport; -1 = the default GPU. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	int32 GPUIndex = -1;

	/** Render target size multiplier. */
	UPROPERTY(BlueprintReadOnly, Category = "NDisplay")
	float RenderTargetRatio = 1.f;
};


DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDisplayClusterClusterEventJsonDelegate, const FDisplayClusterClusterEventJson&, Event);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDisplayClusterClusterEventBinaryDelegate, const FDisplayClusterClusterEventBinary&, Event);

/**
 * Receives the cluster events of this node and broadcasts them to its delegates, for scripts that can't implement
 * IDisplayClusterClusterEventListener (Python). It listens from creation until it is garbage collected, so keep a
 * reference to it. Events arrive on the game thread at the cluster frame sync after they were emitted.
 *
 *     receiver = unreal.DisplayClusterClusterEventReceiver()
 *     receiver.on_cluster_event_json.add_callable(lambda event: print(event.name, event.parameters))
 */
UCLASS(BlueprintType, Transient)
class DISPLAYCLUSTER_API UDisplayClusterClusterEventReceiver
	: public UObject
{
	GENERATED_BODY()

public:
	/** Every JSON cluster event this node receives, system events included. */
	UPROPERTY(BlueprintAssignable, Category = "NDisplay|Cluster|Events")
	FDisplayClusterClusterEventJsonDelegate OnClusterEventJson;

	/** Every binary cluster event this node receives. */
	UPROPERTY(BlueprintAssignable, Category = "NDisplay|Cluster|Events")
	FDisplayClusterClusterEventBinaryDelegate OnClusterEventBinary;

public:
	//~ Begin UObject
	virtual void PostInitProperties() override;
	virtual void BeginDestroy() override;
	//~ End UObject

	/** Broadcasts a JSON event to OnClusterEventJson. Called by the cluster manager; on other threads it is deferred to the game thread. */
	void HandleClusterEventJson(const FDisplayClusterClusterEventJson& Event);

	/** Broadcasts a binary event to OnClusterEventBinary. Called by the cluster manager; on other threads it is deferred to the game thread. */
	void HandleClusterEventBinary(const FDisplayClusterClusterEventBinary& Event);

private:
	/** Listeners registered with the cluster manager */
	FOnClusterEventJsonListener JsonListener;
	FOnClusterEventBinaryListener BinaryListener;

	bool bListening = false;
};
