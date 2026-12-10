// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AlphaBlend.h"
#include "BindableValue/UAFBindableTypes.h"
#include "Curves/CurveFloat.h"
#include "Misc/Optional.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimOps/UAFBlendRotationSpace.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"

#include "UAFLayeringCommonTypes.generated.h"

// Determines how a layer's output is combined with the result from previous layers in the stack.
UENUM(BlueprintType)
enum class EUAFLayerBlendMode : uint8
{
	Blend		UMETA(DisplayName= "Blend", ToolTip = "Behaves like a regular blend and will blend together based on layer weight. Weight 0 == Full Source Value, 1 == Full Layer Value"),
	Additive	UMETA(DisplayName = "Additive", ToolTip = "The layer will get applied as a additive with the weight of the layer"),
	CacheOnly	UMETA(DisplayName = "Cache Only", ToolTip = "The layer will not get applied at all, but will produce a cached output pose if bound"),
	MAX			UMETA(Hidden)
};

// Bindable properties that control a layer's blend behavior at runtime.
// These are evaluated per-frame against the owning asset instance, allowing
// external variables to drive layer weight, activation, blend timing, and masking.
USTRUCT(BlueprintType)
struct FUAFLayerProperties
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Layering")
	FBindableBool LayerEnabled = true;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Layering")
	FBindableFloat DesiredLayerWeight = 1.0f;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Layering")
	FBindableFloat BlendInTime = 0.0f;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Layering")
	FBindableFloat BlendOutTime = 0.0f;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Layering")
	FBindableObject BlendMask = FBindableObject(UUAFSkeletonBlendMask::StaticClass());
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Layering")
	FBindableObject BlendCurve = FBindableObject(UCurveFloat::StaticClass());
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Layering")
	FBindableEnum BlendOption = FBindableEnum(EAlphaBlendOption::Linear);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Layering")
	FBindableEnum BlendRotationSpace = FBindableEnum(EUAFBlendRotationSpace::Auto);
};

namespace UE::UAF::Layering
{
	// Per-instance runtime state for a layer's blend. Tracks the current effective weight,
	// target weight, blend timing, and the discrete alpha blend driving transitions between them.
	struct FUAFLayerBlendData
	{
		// If the layer is currently enabled or not.
		bool bLayerEnabled = true;

		// LayerEnabled is true but the layer's content suspends it. Suspended layers are never pruned.
		bool bLayerSuspended = false;

		// Set by the layer from its content before each blend update, see IUAFNodeContentState.
		// The content has nothing to play and asks to suspend the layer. Only takes effect while LayerEnabled is true.
		bool bContentRequestsSuspension = false;

		// Blend time for activation changes caused by the content. Unset uses the layer's blend times.
		TOptional<float> ContentBlendTime;

		// The current blend uses a time from the content, so changes to the BlendInTime or BlendOutTime bindings
		// do not retime it.
		bool bIsBlendTimedByContent = false;

		// Set by the layer after its first update. Until then UpdateLayerBlendData snaps to the state the content
		// reports, instead of blending to it.
		bool bHasUpdated = false;

		// The cached effective layer weight - the actual weight used when applying this layer based on the target weight and any active blends
		float EffectiveLayerWeight = 1.0f;
			
		// The target weight of this layer. This is the desired weight to apply for this layer, however if the layer is currently blending in/out 
		// this might not be the weight that gets applied - see EffectiveLayerWeight. 
		float TargetLayerWeight = 1.0f;
			
		// The blend in time used when blending this layer in
		float LayerBlendInTime = 0.0f;
			
		// The blend out time used when blending this layer out 
		float LayerBlendOutTime = 0.0f;
		
		// This updates the discrete blend when a layer blends in or out 
		FAlphaBlend AlphaBlend;
	};
}



