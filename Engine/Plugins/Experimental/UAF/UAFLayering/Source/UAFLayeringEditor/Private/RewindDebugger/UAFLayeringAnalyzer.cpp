// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFLayeringAnalyzer.h"

#if UAF_TRACE_ENABLED

#include "Common/ProviderLock.h"
#include "HAL/LowLevelMemTracker.h"
#include "Model/PointTimeline.h"
#include "RewindDebugger/UAFTrace.h"
#include "RewindDebugger/UAFLayeringTrace.h"

FUAFLayeringAnalyzer::FUAFLayeringAnalyzer(TraceServices::IAnalysisSession& InSession, FUAFLayeringProvider& InProvider)
	: Session(InSession)
	, Provider(InProvider)
{
}

void FUAFLayeringAnalyzer::OnAnalysisBegin(const FOnAnalysisContext& Context)
{
	auto& Builder = Context.InterfaceBuilder;

	Builder.RouteEvent(RouteId_LayerState, "UAFLayering", "LayerState");
}

bool FUAFLayeringAnalyzer::OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context)
{
	LLM_SCOPE_BYNAME(TEXT("Insights/FUAFLayeringAnalyzer"));

	TraceServices::FProviderEditScopeLock ProviderEditScope(Provider);

	const FEventData& EventData = Context.EventData;
	switch (RouteId)
	{
	case RouteId_LayerState:
		{
			UE::UAF::Layering::FLayerStateEntry NewStateEntry;
			
			const uint64 Cycle = EventData.GetValue<uint64>("Cycle");
			const uint64 LayerStackInstanceID = EventData.GetValue<uint64>("LayerStackInstanceID");
			const double RecordingTime = EventData.GetValue<double>("RecordingTime");
			const uint64 OuterObjectId = EventData.GetValue<uint64>("OuterObjectId");
			
			NewStateEntry.RecordingTime = RecordingTime;
			NewStateEntry.EffectiveWeight = EventData.GetValue<float>("EffectiveWeight");
			NewStateEntry.DesiredWeight = EventData.GetValue<float>("DesiredWeight");
			NewStateEntry.BlendInTime = EventData.GetValue<float>("BlendInTime");
			NewStateEntry.BlendOutTime  = EventData.GetValue<float>("BlendOutTime");
			NewStateEntry.bEnabled  = EventData.GetValue<bool>("bLayerEnabled");
			NewStateEntry.LayerIndex = EventData.GetValue<int32>("LayerIndex");
			NewStateEntry.BlendAlpha = EventData.GetValue<float>("BlendAlpha");
			NewStateEntry.BlendTimeRemaining = EventData.GetValue<float>("BlendTimeRemaining");
			NewStateEntry.BlendOption = EventData.GetValue<uint8>("BlendOption");
			
			if (EventData.GetString("CustomCurvePath", NewStateEntry.CustomCurvePath) == false)
			{
				NewStateEntry.CustomCurvePath = FString();
			}

			FString LayerName;
			if (EventData.GetString("LayerName", LayerName) == false)
			{
				LayerName = TEXT("Unknown Name");
			}
			NewStateEntry.LayerName = FName(LayerName);
			
			if (EventData.GetString("BlendMaskPath", NewStateEntry.BlendMaskPath) == false)
			{
				NewStateEntry.BlendMaskPath = FString();
			}

			EventData.GetString("LayerStackAssetPath", NewStateEntry.LayerStackAssetPath);
			
			Provider.AppendLayerState(LayerStackInstanceID, Context.EventTime.AsSeconds(Cycle), RecordingTime, NewStateEntry, OuterObjectId);
			break;
		}
	}

	return true;
}

#endif // UAF_TRACE_ENABLED
