// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAnimNodeAnalyzer.h"

#include "HAL/LowLevelMemTracker.h"
#include "Serialization/MemoryReader.h"
#include "TraceServices/Model/AnalysisSession.h"
#include "Common/ProviderLock.h"
#include "UAFAnimNodeProvider.h"
#include "TraceServices/Utils.h"
#include "StructUtils/PropertyBag.h"
#include "Serialization/ObjectReader.h"

FUAFAnimNodeAnalyzer::FUAFAnimNodeAnalyzer(TraceServices::IAnalysisSession& InSession, FUAFAnimNodeProvider& InProvider)
	: Session(InSession)
	, Provider(InProvider)
{
}

void FUAFAnimNodeAnalyzer::OnAnalysisBegin(const FOnAnalysisContext& Context)
{
	auto& Builder = Context.InterfaceBuilder;

	Builder.RouteEvent(RouteId_AnimOpList, "UAFAnimNode", "AnimOpList");
	Builder.RouteEvent(RouteId_AnimNodeUpdate, "UAFAnimNode", "AnimNodeUpdate");
	Builder.RouteEvent(RouteId_AnimNodeValue, "UAFAnimNode", "AnimNodeValue");
	Builder.RouteEvent(RouteId_AssetInfo, "UAFAnimNode", "AssetInfo");
}

bool FUAFAnimNodeAnalyzer::OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context)
{
	LLM_SCOPE_BYNAME(TEXT("Insights/FUAFAnimNodeAnalyzer"));

	TraceServices::FProviderEditScopeLock ProviderEditScope(Provider);

	const auto& EventData = Context.EventData;
	switch (RouteId)
	{
		case RouteId_AnimOpList:
		{
			uint64 OuterObjectId = EventData.GetValue<uint64>("OuterObjectId");
			uint64 GraphInstanceId = EventData.GetValue<uint64>("InstanceId");
			uint64 Cycle = EventData.GetValue<uint64>("Cycle");
			double RecordingTime = EventData.GetValue<double>("RecordingTime");

			TArrayView<const uint64> OpList = EventData.GetArrayView<uint64>("OpList");

			Provider.AppendAnimOpList(Context.EventTime.AsSeconds(Cycle), RecordingTime, OuterObjectId, GraphInstanceId, OpList);
			break;
		}
		case RouteId_AnimNodeUpdate:
		{
			uint64 Cycle = EventData.GetValue<uint64>("Cycle");
			double RecordingTime = EventData.GetValue<double>("RecordingTime");
			uint64 RootGraphId = EventData.GetValue<uint64>("RootGraphId");
			uint64 NodeId = EventData.GetValue<uint64>("NodeId");
			uint64 ParentNodeId = EventData.GetValue<uint64>("ParentNodeId");

			Provider.AppendAnimNodeUpdate(Context.EventTime.AsSeconds(Cycle), RecordingTime, RootGraphId, NodeId, ParentNodeId);
			break;
		}
		case RouteId_AnimNodeValue:
		{
			uint64 Cycle = EventData.GetValue<uint64>("Cycle");
			double RecordingTime = EventData.GetValue<double>("RecordingTime");
			uint64 RootGraphId = EventData.GetValue<uint64>("RootGraphId");
			uint64 NodeId = EventData.GetValue<uint64>("NodeId");
			uint32 NameId = EventData.GetValue<uint32>("NameId");
			uint8 Type = EventData.GetValue<uint8>("Type");
			uint64 StructType = EventData.GetValue<uint64>("StructType");
			TArrayView<const uint8> Value = EventData.GetArrayView<uint8>("Value");
			Provider.AppendAnimNodeValue(Context.EventTime.AsSeconds(Cycle), RecordingTime, RootGraphId, NodeId, Type, StructType, NameId, Value);
			break;
		}
		
		case RouteId_AssetInfo:
		{
			uint64 Cycle = EventData.GetValue<uint64>("Cycle");
			double RecordingTime = EventData.GetValue<double>("RecordingTime");
			uint64 RootGraphId = EventData.GetValue<uint64>("RootGraphId");
			uint64 InstanceId = EventData.GetValue<uint64>("InstanceId");
			uint64 AssetId = EventData.GetValue<uint64>("AssetId");
			uint32 PropertyNameId = EventData.GetValue<uint32>("PropertyNameId");
			float Weight = EventData.GetValue<float>("Weight");
			Provider.AppendAssetInfo(Context.EventTime.AsSeconds(Cycle), RecordingTime, RootGraphId, InstanceId, AssetId, Weight, PropertyNameId);
			break;
		}

	}

	return true;
}
