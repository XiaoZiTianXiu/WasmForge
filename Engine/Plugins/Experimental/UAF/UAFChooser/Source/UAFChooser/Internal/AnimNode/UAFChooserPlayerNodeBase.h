// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChooserPlayerTraitData.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFBlendStackNode.h"

#include "UAFChooserPlayerNodeBase.generated.h"

namespace UE::UAF::Chooser
{

USTRUCT(BlueprintType)
struct FUAFChooserPlayerNodeSettings : public FUAFChooserPlayerSettings
{
	GENERATED_BODY()

	const FUAFAnimNodeDesc* AnimNodeData = nullptr;
};
	
struct FUAFChooserPlayerBaseDesc;

// Base class for Chooser Player and Proxy Player nodes
// Contains all the logic except the actual node selection logic which is overridden in ChooseNewObject
// The blend stack transitions between the selected animations
class FUAFChooserPlayerNodeBase : public FUAFBlendStackNode
{
public:
	UAFCHOOSER_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
	virtual UStruct* GetDebugStruct() const override;
#endif

protected:
	UAFCHOOSER_API FUAFChooserPlayerNodeBase(FUAFAnimGraphUpdateContext& Context, const FUAFChooserPlayerBaseDesc& InDesc);

	// Selects a new animation and transitions the blend stack towards it.
	void ChooseNewAnimation(FUAFAnimGraphUpdateContext& Context);

	// Child classes override this to select anim node desc / asset
	virtual bool ChooseNewObject(FUAFAnimGraphUpdateContext& AnimContext, FChooserEvaluationContext& ChooserContext, UObject* &OutObject) = 0;
	
	// helper for creating a node instance after selection from Context + Result Object
	static FUAFAnimNodePtr CreateChildInstance(FUAFAnimGraphUpdateContext& Context, UObject* Result,
										FUAFChooserPlayerNodeSettings& Settings, TObjectPtr<UMirrorDataTable> MirrorTable);

	// properties for determining if a new selection is actually new
	const FUAFAnimNodeDesc* CurrentSelectionNodeData = nullptr;
	const FUAFGraphFactoryAsset* CurrentSelectionAssetData = nullptr;
	const UObject* CurrentSelectionObject = nullptr;
	float CurrentStartTime = 0;
	bool CurrentMirror = false;
	uint32 CurrentCurveOverridesHash = 0;

	float CachedCurrentTime = 0;

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
	TUAFAnimNodeInterfaceCache<IUAFAnimNodeTimeline> CachedTimelineInterface;
#endif
	
private:
	const FUAFChooserPlayerBaseDesc& Desc;
};

// Base struct for chooser player node descriptors.
USTRUCT(meta = (Hidden))
struct FUAFChooserPlayerBaseDesc : public FUAFAnimNodeDesc
{
	GENERATED_BODY()

	// Mirror Data Table to use when mirrored playback is requested by Settings.Mirror
	UPROPERTY(EditAnywhere, Category = Properties)
	TObjectPtr<UMirrorDataTable> MirrorDataTable;

	// How often the chooser should be evaluated
	UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
	EChooserEvaluationFrequency EvaluationFrequency = EChooserEvaluationFrequency::OnBecomeRelevant;

	// How to transition between animations
	UPROPERTY(EditAnywhere, NoClear, Category = Properties)
	TInstancedStruct<FUAFTransitionDesc> Transition = MakeDefaultTransitionDesc();
};

}
