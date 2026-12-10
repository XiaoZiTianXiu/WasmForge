// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RewindDebugger/UAFLayeringTrace.h"

#if UAF_TRACE_ENABLED
#include "ObjectTrace.h"

UE_TRACE_EVENT_BEGIN(UAFLayering, LayerState)
    UE_TRACE_EVENT_FIELD(uint64, Cycle)
	UE_TRACE_EVENT_FIELD(double, RecordingTime)
	UE_TRACE_EVENT_FIELD(uint64, LayerStackInstanceID)
	UE_TRACE_EVENT_FIELD(UE::Trace::AnsiString, LayerName)
	UE_TRACE_EVENT_FIELD(float, EffectiveWeight)
	UE_TRACE_EVENT_FIELD(float, DesiredWeight)
	UE_TRACE_EVENT_FIELD(float, BlendInTime)
	UE_TRACE_EVENT_FIELD(float, BlendOutTime)
	UE_TRACE_EVENT_FIELD(int32, LayerIndex)
	UE_TRACE_EVENT_FIELD(bool, bLayerEnabled)
	UE_TRACE_EVENT_FIELD(float, BlendAlpha)
	UE_TRACE_EVENT_FIELD(float, BlendTimeRemaining)
	UE_TRACE_EVENT_FIELD(uint8, BlendOption)
	UE_TRACE_EVENT_FIELD(UE::Trace::AnsiString, CustomCurvePath)
	UE_TRACE_EVENT_FIELD(UE::Trace::AnsiString, BlendMaskPath)
	UE_TRACE_EVENT_FIELD(UE::Trace::AnsiString, LayerStackAssetPath)
UE_TRACE_EVENT_END()

namespace UE::UAF::Layering
{
	void FLayeringTrace::OutputLayerState(uint64 LayerStackInstanceID, const FLayerStateEntry& NewEntry, const UObject* OuterObject)
	{
		if (!UE_TRACE_CHANNELEXPR_IS_ENABLED(UAFChannel) || CANNOT_TRACE_OBJECT(OuterObject))
		{
			return;
		}

		UE_TRACE_LOG(UAFLayering, LayerState, UAFChannel)
		<< LayerState.Cycle(FPlatformTime::Cycles64())
		<< LayerState.RecordingTime(FObjectTrace::GetWorldElapsedTime(OuterObject->GetWorld()))
		<< LayerState.LayerStackInstanceID(LayerStackInstanceID)
		<< LayerState.LayerName(*NewEntry.LayerName.ToString())
		<< LayerState.EffectiveWeight(NewEntry.EffectiveWeight)
		<< LayerState.DesiredWeight(NewEntry.DesiredWeight)
		<< LayerState.BlendInTime(NewEntry.BlendInTime)
		<< LayerState.BlendOutTime(NewEntry.BlendOutTime)
		<< LayerState.LayerIndex(NewEntry.LayerIndex)
		<< LayerState.bLayerEnabled(NewEntry.bEnabled)
		<< LayerState.BlendAlpha(NewEntry.BlendAlpha)
		<< LayerState.BlendTimeRemaining(NewEntry.BlendTimeRemaining)
		<< LayerState.BlendOption(NewEntry.BlendOption)
		<< LayerState.CustomCurvePath(*NewEntry.CustomCurvePath)
		<< LayerState.BlendMaskPath(*NewEntry.BlendMaskPath)
		<< LayerState.LayerStackAssetPath(*NewEntry.LayerStackAssetPath);
	}
}

#endif // UAF_TRACE_ENABLED
