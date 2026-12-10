// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceId.h"
#include "UAF/AnimNodeCore/UAFAnimNodeTrace.h"
#include "IUAFAnimNodeTimeline.generated.h"

namespace UE::UAF
{
	class FUAFAnimNode;
	class FUAFAnimGraphUpdateContext;

	enum class EUAFAnimNodeTimelineInitType : uint8
	{
		// don't apply any initial start time
		None,
		// specify start time offset by absolute time in seconds
		Time,
		// specify start time offset by phase
		Phase,
	};
	
	struct FUAFAnimNodeTimelineInitParams
	{
		// Offset Type
		EUAFAnimNodeTimelineInitType Type = EUAFAnimNodeTimelineInitType::None;
		
		// Offset value (either seconds or phase, depending on type)
		float Offset = 0;
	};
	
	USTRUCT(BlueprintType)
	struct FPhaseValue
	{
		GENERATED_BODY()

	public:
		FPhaseValue() = default;
		FPhaseValue(float InValue) :
			Value(InValue),
			bIsValid(true)
		{
		}
		
		float GetValue() const
		{
			if (ensure(bIsValid))
			{
				return Value;
			}
			return 0.0f;
		}
		
		void SetValue(float NewValue)
		{
			Value = NewValue;
			bIsValid = true;
		}
		
		bool IsValid() const
		{
			return bIsValid;
		}

		UAFANIMNODE_API	static FPhaseValue Lerp(FPhaseValue PhaseValueA, FPhaseValue PhaseValueB, float AlphaValue);

		// Reads or writes the value and its validity together, which is what keeps the invariant that
		// SetValue maintains intact across a state snapshot
		friend FArchive& operator<<(FArchive& Ar, FPhaseValue& PhaseValue)
		{
			Ar << PhaseValue.Value;
			Ar << PhaseValue.bIsValid;
			return Ar;
		}

	private:
		// Reflected only for pin plumbing and serialization: authoring these directly would let a
		// user break the value/validity invariant that SetValue maintains
		UPROPERTY()
		float Value = 0.f;

		UPROPERTY()
		bool bIsValid = false;
	};

	USTRUCT(BlueprintType)
	struct FUAFAnimNodeTimelineState
	{
		GENERATED_BODY()

		// todo: all these properties should be private with public getter/setters to enable property deprecation in future

		// Current Absolute time in Seconds
		UPROPERTY(EditAnywhere, Category="Timeline")
		float CurrentTime = 0;

		// Length of Timeline in Seconds
		UPROPERTY(EditAnywhere, Category="Timeline")
		float Duration = 0;

		// Current Phase in Cycles
		// One unit of phase is one logical loop cycle of animation - where a fractional part of a cycle is expected to roughly match that same ration through another cycle.
		//     For example, Phase = 0.3 matches Phase = 2.3 for synchronization purposes
		UPROPERTY(EditAnywhere, Category="Timeline")
		FPhaseValue CurrentPhase;

		// Rate of change of Phase / Second around the current time in this timeline
		UPROPERTY(EditAnywhere, Category="Timeline")
		FPhaseValue PhaseVelocity;

		UPROPERTY(EditAnywhere, Category="Timeline")
		bool bIsLooping = false;

		UPROPERTY(EditAnywhere, Category="Timeline")
		bool bHasLooped = false;

		UPROPERTY(EditAnywhere, Category="Timeline")
		bool bHasFinished = false;

		// Combine two Timeline States using a float AlphaValue (0-1)
		// float values will be blended based on AlphaValue, bools will be combined with OR 
		UAFANIMNODE_API static void Combine(const FUAFAnimNodeTimelineState& TimelineStateA, const FUAFAnimNodeTimelineState& TimelineStateB, float AlphaValue, FUAFAnimNodeTimelineState& OutTimelineState);
		
		// Update CurrentPhase using PhaseVelocity and DeltaTime
		UAFANIMNODE_API bool AdvancePhase(float DeltaTime);
	};

	struct IUAFAnimNodeTimeline
	{
	public:
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("IUAFAnimNodeTimeline"));

		virtual ~IUAFAnimNodeTimeline() = default;
		
		// Update current state
		virtual FPhaseValue ComputePhaseVelocity(float DeltaTime) { return FPhaseValue(); }
		
		// Get current state
		virtual void GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const = 0;
		
		// Set initial state after creation (to potentially be moved to a more generic initialization params system)
		virtual void SetTimelineInitParams(const FUAFAnimNodeTimelineInitParams& InitParams) {};
		

	};
	
	// struct for tracing debug info 
	USTRUCT()
	struct FUAFTimelineDebugState
	{
		GENERATED_BODY()

		UPROPERTY(VisibleAnywhere, Category="Timeline")
		float CurrentTime = 0;
		UPROPERTY(VisibleAnywhere, Category="Timeline")
		float Duration = 0;
		UPROPERTY(VisibleAnywhere, Category="Timeline")
		TOptional<float> CurrentPhase;
		UPROPERTY(VisibleAnywhere, Category="Timeline")
		TOptional<float> PhaseVelocity;
		UPROPERTY(VisibleAnywhere, Category="Timeline")
		bool bIsLooping = false;
		UPROPERTY(VisibleAnywhere, Category="Timeline")
		bool bHasLooped = false;
		UPROPERTY(VisibleAnywhere, Category="Timeline")
		bool bHasFinished = false;
	};
	
	// Trace all timeline state as node values
	void TraceTimelineState(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode* Node);
	
#if UAF_TRACE_ENABLED
	#define UAF_TRACE_TIMELINE_STATE(Context, Node) TraceTimelineState(Context, Node);
#else
	#define UAF_TRACE_TIMELINE_STATE(Context, Node)
#endif
	
	
					

}
