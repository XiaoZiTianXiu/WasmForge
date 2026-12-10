// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/PoseAttribute/UAFPoseAttributeRequestComponent.h"

#include "Logging/StructuredLog.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequest.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFPoseAttributeRequestComponent)


int64 FUAFPoseAttributeRequestComponent::AddRequest(const UE::UAF::FUAFAnimNode* InRequestingNode, FInstancedStruct&& InRequest)
{
	using namespace UE::UAF;

	const FUAFPoseAttributeRequest* Request = InRequest.GetPtr<FUAFPoseAttributeRequest>();
	if (!ensureMsgf(Request != nullptr, TEXT("Pose attribute requests must derive from FUAFPoseAttributeRequest.")))
	{
		return INDEX_NONE;
	}

	if (!ensureMsgf(InRequestingNode != nullptr, TEXT("Pose attribute requests require a requesting node.")))
	{
		return INDEX_NONE;
	}

	if (!ensureMsgf(!Request->RequestName.IsNone(), TEXT("Pose attribute requests require an output name.")))
	{
		return INDEX_NONE;
	}

	if (!ensureMsgf(Request->SampleOffsetTime > 0.0f,
		TEXT("Pose attribute request '%s' requires a sample offset greater than zero. Sample the current pose instead for a 0 sample offset."),
		*Request->RequestName.ToString()))
	{
		return INDEX_NONE;
	}

	// Resolved names are a module-wide contract. A free name adds, an identical GetOrAdd coalesces, anything else collides.
	TSharedPtr<FInstancedStruct> Payload = FindRequestByName(Request->RequestName);
	if (!Payload.IsValid())
	{
		Payload = MakeShared<FInstancedStruct>(MoveTemp(InRequest));
	}
	else if (Request->Mode != EUAFPoseAttributeRequestMode::GetOrAdd || !(*Payload == InRequest))
	{
		ensureMsgf(false,
			TEXT("Pose attribute request output '%ls' is already taken. Use GetOrAdd instead if intentional."),
			*Request->RequestName.ToString());

		return INDEX_NONE;
	}

	RequestsByNode.FindOrAdd(InRequestingNode).Add(Payload);

	const int64 Handle = NextRequestHandleId++;
	RequestHandleMap.Add(Handle, FRequestHandleData{ Payload, InRequestingNode });

	RetireViews();

	return Handle;
}

void FUAFPoseAttributeRequestComponent::RemoveRequest(int64 InHandle)
{
	FRequestHandleData HandleData;
	if (!RequestHandleMap.RemoveAndCopyValue(InHandle, HandleData))
	{
		return;
	}

	// Drop this holder's payload from its node; the payload itself lives on until every handle and view release it.
	if (TArray<TSharedPtr<FInstancedStruct>>* NodeRequests = RequestsByNode.Find(HandleData.RequestingNode))
	{
		// Node no longer requesting payload, remove payload
		NodeRequests->RemoveSingleSwap(HandleData.RequestPayload, EAllowShrinking::No);

		// Node no longer has any requests, don't track the node itself
		if (NodeRequests->IsEmpty())
		{
			RequestsByNode.Remove(HandleData.RequestingNode);
		}
	}

	RetireViews();
}

bool FUAFPoseAttributeRequestComponent::UpdateRequestSampleOffset(int64 InHandle, float InSampleOffsetTime)
{
	// @TODO: Consider adding a target time API. So users don't have to continously 
	// update to target as time increases per tick. Let the child nodes handle that.

	using namespace UE::UAF;

	const FRequestHandleData* HandleData = RequestHandleMap.Find(InHandle);
	if (HandleData == nullptr)
	{
		return false;
	}

	if (!ensureMsgf(InSampleOffsetTime > 0.0f,
		TEXT("Invalid pose attribute request sample offset %.3f. Sample the current pose instead for a 0 sample offset."), InSampleOffsetTime))
	{
		return false;
	}

	// Views share the request payload, so bound sources see the new offset without any rebind.
	HandleData->RequestPayload->GetMutable<FUAFPoseAttributeRequest>().SampleOffsetTime = InSampleOffsetTime;

	return true;
}

const UE::UAF::FUAFPoseAttributeRequestsView* FUAFPoseAttributeRequestComponent::ResolveView(const UE::UAF::FUAFAnimNode& InSource)
{
	// @TODO: Currently revision based diff means global recalc on any add / remove.
	// Isolate this to affected nodes using stale flags and possibly update scopes.

	using namespace UE::UAF;

	if (RequestsByNode.IsEmpty())
	{
		return nullptr;
	}

	// Collect parent nodes with requests, nearest-first; the ordered list keys the view reuse map.
	TArray<const FUAFAnimNode*> RequestingParentNodes;

	for (const FUAFAnimNode* Node = InSource.GetParent(); Node != nullptr; Node = Node->GetParent())
	{
		if (RequestsByNode.Contains(Node))
		{
			RequestingParentNodes.Add(Node);
		}
	}

	if (RequestingParentNodes.IsEmpty())
	{
		return nullptr;
	}

	// Existing request view found, use it
	if (const TSharedPtr<FUAFPoseAttributeRequestsView>* ExistingView = Views.Find(RequestingParentNodes))
	{
		return ExistingView->Get();
	}

	// First time seeing this combination of node requests, create a new view
	TSharedPtr<FUAFPoseAttributeRequestsView> NewView = MakeShared<FUAFPoseAttributeRequestsView>();
	for (const FUAFAnimNode* RequestingParentNode : RequestingParentNodes)
	{
		for (const TSharedPtr<FInstancedStruct>& Payload : RequestsByNode.FindChecked(RequestingParentNode))
		{
			if (!NewView->Requests.Contains(Payload))
			{
				NewView->Requests.Add(Payload);
			}
		}
	}

	Views.Add(MoveTemp(RequestingParentNodes), NewView);
	return NewView.Get();
}

void FUAFPoseAttributeRequestComponent::OnEndExecution(float InDeltaTime)
{
	// Release old views end of frame so they last past any processing
	RetiredViews.Reset();
}

TSharedPtr<FInstancedStruct> FUAFPoseAttributeRequestComponent::FindRequestByName(FName InRequestName) const
{
	using namespace UE::UAF;

	for (const TPair<int64, FRequestHandleData>& HandlePair : RequestHandleMap)
	{
		const FRequestHandleData& RequestHandleData = HandlePair.Value;
		if (RequestHandleData.RequestPayload->Get<FUAFPoseAttributeRequest>().RequestName == InRequestName)
		{
			return RequestHandleData.RequestPayload;
		}
	}

	return nullptr;
}

void FUAFPoseAttributeRequestComponent::RetireViews()
{
	++RegistrationRevision;

	for (TPair<TArray<const UE::UAF::FUAFAnimNode*>, TSharedPtr<UE::UAF::FUAFPoseAttributeRequestsView>>& ViewPair : Views)
	{
		RetiredViews.Add(MoveTemp(ViewPair.Value));
	}
	Views.Reset();
}

namespace UE::UAF
{
	FUAFPoseAttributeRequestOwner::~FUAFPoseAttributeRequestOwner()
	{
		RemoveAll();
	}

	int64 FUAFPoseAttributeRequestOwner::AddRequest(FUAFPoseAttributeRequestComponent& InComponent, const FUAFAnimNode* InRequestingNode, FInstancedStruct&& InRequest)
	{
		checkf(Component == nullptr || Component == &InComponent, TEXT("A pose attribute request owner cannot span components."));

		const int64 Handle = InComponent.AddRequest(InRequestingNode, MoveTemp(InRequest));
		if (Handle != INDEX_NONE)
		{
			Component = &InComponent;
			Handles.Add(Handle);
		}

		return Handle;
	}

	void FUAFPoseAttributeRequestOwner::RemoveAll()
	{
		if (Component != nullptr)
		{
			for (const int64 Handle : Handles)
			{
				Component->RemoveRequest(Handle);
			}
		}

		Component = nullptr;
		Handles.Reset();
	}
}
