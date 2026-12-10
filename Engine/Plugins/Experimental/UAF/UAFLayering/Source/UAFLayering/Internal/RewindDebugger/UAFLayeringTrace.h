// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RewindDebugger/UAFTrace.h"

#if UAF_TRACE_ENABLED
namespace UE::UAF::Layering
{
	struct FLayerStateEntry
	{
		bool bEnabled = false;
		uint8 BlendOption = 0;
		int32 LayerIndex = INDEX_NONE;
		double RecordingTime = 0;
		FString CustomCurvePath = FString();
		FString BlendMaskPath = FString();
		FString LayerStackAssetPath = FString();
		FName LayerName = NAME_None;
		float DesiredWeight = 0.0f;
		float EffectiveWeight = 0.0f;
		float BlendInTime = 0.0f;
		float BlendOutTime = 0.0f;
		float BlendAlpha = 0.0f;
		float BlendTimeRemaining = 0.0f;
	};
	
	struct FLayeringTrace
	{
		static void OutputLayerState(uint64 LayerStackInstanceID, const FLayerStateEntry& NewEntry, const UObject* OuterObject);
	};
}


	#define TRACE_UAF_LAYER(StackID, LayerState, Outer) UE::UAF::Layering::FLayeringTrace::OutputLayerState(StackID, LayerState, Outer);
#else 
	#define TRACE_UAF_LAYER(...)
#endif // UAF_TRACE_ENABLED



