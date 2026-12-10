// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAnimNodeProvider.h"

#include "IGameplayProvider.h"
#include "ObjectTrace.h"

namespace TraceServices
{
thread_local FProviderLock::FThreadLocalState GUAFAnimNodeProviderLockState;
}

FName FUAFAnimNodeProvider::ProviderName("UAFAnimNodeProvider");

#define LOCTEXT_NAMESPACE "UAFAnimNodeProvider"

FUAFAnimNodeProvider::FUAFAnimNodeProvider(TraceServices::IAnalysisSession& InSession)
	: Session(InSession)
{
}

void FUAFAnimNodeProvider::AppendAnimOpList(double ProfileTime, double RecordingTime, uint64 OuterObjectId, uint64 GraphInstanceId, const TArrayView<const uint64>& OpList)
{
	EditAccessCheck();

	if (!EvaluationGraphs.FindPair(OuterObjectId, GraphInstanceId))
	{
		EvaluationGraphs.Add(OuterObjectId, GraphInstanceId);
	}

	const TSharedRef<FAnimOpData>* Data = AnimOpData.Find(GraphInstanceId);
	if (Data == nullptr)
	{
		TSharedRef<FAnimOpData> NewData = MakeShared<FAnimOpData>(Session);
		NewData->GraphInstanceId = GraphInstanceId;
		AnimOpData.Add(GraphInstanceId, NewData);
		Data = AnimOpData.Find(GraphInstanceId);
	}

	if (!OpList.IsEmpty())
	{
		(*Data)->AnimOpTimeline.AppendEvent(ProfileTime, TArray<uint64>(OpList));
	}
}

void FUAFAnimNodeProvider::AppendAnimNodeUpdate(double ProfileTime, double RecordingTime, uint64 RootGraphId, uint64 NodeId, uint64 ParentNodeId)
{
	EditAccessCheck();
    
	const TSharedRef<FAnimNodeUpdateTimelineData>* Data = AnimNodeUpdateTimelineData.Find(RootGraphId);
	if (Data == nullptr)
	{
		TSharedRef<FAnimNodeUpdateTimelineData> NewData = MakeShared<FAnimNodeUpdateTimelineData>(Session);
		NewData->GraphInstanceId = RootGraphId;
		AnimNodeUpdateTimelineData.Add(RootGraphId, NewData);
		Data = AnimNodeUpdateTimelineData.Find(RootGraphId);
	}

	(*Data)->NodeUpdateTimeline.AppendEvent(ProfileTime, { ProfileTime, RecordingTime, ParentNodeId, NodeId });
}


void FUAFAnimNodeProvider::AppendAnimNodeValue(double ProfileTime, double RecordingTime, uint64 RootGraphId, uint64 NodeId, uint8 Type, uint64 StructType, uint32 NameId, TConstArrayView<uint8> Value)
{
	EditAccessCheck();
    
	const TSharedRef<FAnimNodeValueTimelineData>* Data = AnimNodeValueTimelineData.Find(RootGraphId);
	if (Data == nullptr)
	{
		TSharedRef<FAnimNodeValueTimelineData> NewData = MakeShared<FAnimNodeValueTimelineData>(Session);
		NewData->GraphInstanceId = RootGraphId;
		AnimNodeValueTimelineData.Add(RootGraphId, NewData);
		Data = AnimNodeValueTimelineData.Find(RootGraphId);
	}

	FAnimNodeValueData ValueData;

	ValueData.ProfileTime = ProfileTime;
	ValueData.RecordingTime = RecordingTime;
	ValueData.NodeId = NodeId;
	ValueData.NameId = NameId;
	ValueData.Type = Type;
	ValueData.StructTypeId = StructType;

	ValueData.Value = Value;

	(*Data)->NodeValueTimeline.AppendEvent(ProfileTime, ValueData);
}

const FAnimOpData* FUAFAnimNodeProvider::GetAnimOpData(uint64 GraphInstanceId) const
{
	ReadAccessCheck();

	const TSharedRef<FAnimOpData>* Data = AnimOpData.Find(GraphInstanceId);
	if (Data)
	{
		return &**Data;
	}
	return nullptr;
}

const FAnimNodeUpdateTimelineData* FUAFAnimNodeProvider::GetAnimNodeTimelineData(uint64 GraphInstanceId) const
{
	ReadAccessCheck();
	
	const TSharedRef<FAnimNodeUpdateTimelineData>* Data = AnimNodeUpdateTimelineData.Find(GraphInstanceId);
	if (Data)
	{
		return &Data->Get();
	}

	return nullptr;
}

const FAnimNodeValueTimelineData* FUAFAnimNodeProvider::GetAnimNodeValueTimelineData(uint64 GraphInstanceId) const
{
	ReadAccessCheck();
	
	const TSharedRef<FAnimNodeValueTimelineData>* Data = AnimNodeValueTimelineData.Find(GraphInstanceId);
	if (Data)
	{
		return &Data->Get();
	}

	return nullptr;
}

const FAssetInfoTimelineData* FUAFAnimNodeProvider::GetAssetInfoTimelineData(uint64 GraphInstanceId) const
{
	ReadAccessCheck();
	
	const TSharedRef<FAssetInfoTimelineData>* Data = AssetInfoTimelineData.Find(GraphInstanceId);
	if (Data)
	{
		return &Data->Get();
	}

	return nullptr;
}

void FUAFAnimNodeProvider::EnumerateEvaluationGraphs(uint64 OuterObjectId, TFunctionRef<void(uint64 GraphInstanceId)> Callback) const
{
	ReadAccessCheck();

	TArray<uint64> GraphIds;
	EvaluationGraphs.MultiFind(OuterObjectId, GraphIds);
	
	for (uint64 GraphId : GraphIds)
	{
		Callback(GraphId);
	}
}

void FUAFAnimNodeProvider::AppendAssetInfo(double ProfileTime, double RecordingTime, uint64 RootGraphId, uint64 InstanceId, uint64 AssetId, float Weight, uint32 PropertyNameId)
{
	EditAccessCheck();
    
	const TSharedRef<FAssetInfoTimelineData>* Data = AssetInfoTimelineData.Find(RootGraphId);
	if (Data == nullptr)
	{
		TSharedRef<FAssetInfoTimelineData> NewData = MakeShared<FAssetInfoTimelineData>(Session);
		NewData->GraphInstanceId = RootGraphId;
		AssetInfoTimelineData.Add(RootGraphId, NewData);
		Data = AssetInfoTimelineData.Find(RootGraphId);
	}

	(*Data)->NodeUpdateTimeline.AppendEvent(ProfileTime, { ProfileTime, RecordingTime, RootGraphId, InstanceId, AssetId, PropertyNameId, Weight });
}

#undef LOCTEXT_NAMESPACE
