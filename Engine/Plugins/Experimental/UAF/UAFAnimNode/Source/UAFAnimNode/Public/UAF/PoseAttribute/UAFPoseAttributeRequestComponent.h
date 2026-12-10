// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Module/UAFModuleInstanceComponent.h"
#include "StructUtils/InstancedStruct.h"

#include "UAFPoseAttributeRequestComponent.generated.h"

#define UE_API UAFANIMNODE_API

struct FUAFPoseAttributeRequestComponent;

namespace UE::UAF
{
	class FUAFAnimNode;

	// View into array of requests that some subset of nodes may process.
	struct FUAFPoseAttributeRequestsView
	{
		// View acess methods. These exist since at the moment we don't want to expose the TSharedPtr.
		[[nodiscard]] int32 Num() const { return Requests.Num(); }
		[[nodiscard]] const FInstancedStruct& GetRequest(int32 InIndex) const { return *Requests[InIndex]; }
		[[nodiscard]] bool IsEmpty() const { return Requests.IsEmpty(); }

	private:
		// Requests shared with the registering handles - parameter updates are visible here without any copy.
		TArray<TSharedPtr<const FInstancedStruct>> Requests;

	private:
		friend struct ::FUAFPoseAttributeRequestComponent;
	};
}

/**
 * Storage for persistent pose-attribute requests that some nodes may chose to fulfill into value bundle.
 *
 * We maintain N arrays of requests, then give nodes a ptr to the appropriate array to process.
 * The idea is that all nodes that need to satisfy requests from say {A, B, C} reuse the same view.
 * Ptrs / arrays only update when a new request is made or old removed. Similar to a COW strategy.
 */
USTRUCT()
struct FUAFPoseAttributeRequestComponent : public FUAFModuleInstanceComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

public:

	//~ Begin FUAFModuleInstanceComponent interface
	UE_API virtual void OnEndExecution(float InDeltaTime) override;
	//~ End FUAFModuleInstanceComponent interface

public:

	// Registers a request  for downstream ops to process. Returns handle, INDEX_NONE implues invalid.
	UE_API int64 AddRequest(const UE::UAF::FUAFAnimNode* InRequestingNode, FInstancedStruct&& InRequest);

	// Removes one registered request. Safe on invalid/stale handles.
	UE_API void RemoveRequest(int64 InHandle);

	// Updates an existing request's sample offset. Returns false on rejection (zero offset, stale handle).
	UE_API bool UpdateRequestSampleOffset(int64 InHandle, float InSampleOffsetTime);

	// Bumped on any add/remove. Bound sources re-resolve their view only on a mismatch.
	[[nodiscard]] int32 GetRegistrationRevision() const { return RegistrationRevision; }

	// Returns request view this node should handle or nullptr if none. Views remain valid until RegistrationRevision bumps.
	UE_API const UE::UAF::FUAFPoseAttributeRequestsView* ResolveView(const UE::UAF::FUAFAnimNode& InSource);

private:

	// Storage for requst handle info. Shared request payload and the node that requested it.
	struct FRequestHandleData
	{
		TSharedPtr<FInstancedStruct> RequestPayload;
		const UE::UAF::FUAFAnimNode* RequestingNode = nullptr;
	};

	// Returns the shared request already publishing under InRequestName, null if the name is free.
	[[nodiscard]] TSharedPtr<FInstancedStruct> FindRequestByName(FName InRequestName) const;

	// Retires all views and bumps the revision. Retired views stay readable until OnEndExecution.
	void RetireViews();

	// Every live handle to what it references, Handles are never reused, so stale handles simply miss.
	TMap<int64, FRequestHandleData> RequestHandleMap;

	// Requesting node to the shared requests it registered.
	TMap<const UE::UAF::FUAFAnimNode*, TArray<TSharedPtr<FInstancedStruct>>> RequestsByNode;

	// Request views keyed by their requesting-node set, ordered nearest-first along the parent chain.
	// This is what allows us to reuse views across nodes that need to fufill the same set of requests.
	TMap<TArray<const UE::UAF::FUAFAnimNode*>, TSharedPtr<UE::UAF::FUAFPoseAttributeRequestsView>> Views;

	// Views invalidated this execution, kept alive till end of frame so they can be used till then.
	TArray<TSharedPtr<UE::UAF::FUAFPoseAttributeRequestsView>> RetiredViews;

	// Revision number. Bumped on any add/remove so bound sources know to re-resolve.
	int32 RegistrationRevision = 0;

	// Next handle id to give out. monotonic 64-bit, never reused.
	int64 NextRequestHandleId = 0;
};

namespace UE::UAF
{
	// RAII holder for a requester's registered requests: removes everything it added on destruction.
	struct FUAFPoseAttributeRequestOwner
	{
		UE_NONCOPYABLE(FUAFPoseAttributeRequestOwner);

		FUAFPoseAttributeRequestOwner() = default;
		UE_API ~FUAFPoseAttributeRequestOwner();

		// Adds through the component and tracks the handle on success.
		UE_API int64 AddRequest(FUAFPoseAttributeRequestComponent& InComponent, const FUAFAnimNode* InRequestingNode, FInstancedStruct&& InRequest);

		// Removes every request this owner added.
		UE_API void RemoveAll();

		// Whether any requests are currently registered through this owner.
		[[nodiscard]] bool HasRequests() const { return !Handles.IsEmpty(); }

	private:
		// Component the requests live in; set on first successful add.
		FUAFPoseAttributeRequestComponent* Component = nullptr;

		// Handles for every request this owner added.
		TArray<int64, TInlineAllocator<2>> Handles;
	};
}

#undef UE_API
