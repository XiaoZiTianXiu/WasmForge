// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RewindDebugger/UAFTrace.h"

#if UAF_TRACE_ENABLED
#include "IRewindDebuggerTrackCreator.h"
#include "RewindDebuggerTrack.h"
#include "SEventTimelineView.h"
#include "IDetailsView.h"
#endif // UAF_TRACE_ENABLED
#include "CoreMinimal.h"
#include "AlphaBlend.h"
#include "UAFLayerTrack.generated.h"

// Rewind debugger details for a single layer in a layer stack
USTRUCT()
struct FUAFLayerDetails
{
	GENERATED_BODY()

	// Whether this layer is currently active
	UPROPERTY(VisibleAnywhere, Category = "Layer")
	bool bIsLayerEnabled = false;
	
	// Position of this layer within its owning layer stack
	UPROPERTY(VisibleAnywhere, Category = "Layer")
	int32 LayerIndex = INDEX_NONE;
	
	// Name identifier for this layer
	UPROPERTY(VisibleAnywhere, Category = "Layer")
	FName LayerName = NAME_None;
	
	// The current pose blend weight this layer uses to blend with the previous layer 
	UPROPERTY(VisibleAnywhere, Category = "Layer | PoseBlend")
	float EffectiveWeight = 0.0f;
	
	// The desired pose blend weight of this layer 
	UPROPERTY(VisibleAnywhere, Category = "Layer | PoseBlend")
	float DesiredWeight = 0.0f;
	
	// Duration in seconds for blending this layer in
	UPROPERTY(VisibleAnywhere, Category = "Layer | LayerBlend")
	float BlendInTime = 0.0f;
	
	// Duration in seconds for blending this layer out
	UPROPERTY(VisibleAnywhere, Category = "Layer | LayerBlend")
	float BlendOutTime = 0.0f;
	
	// The actual blend alpha of this layer if the layer itself blend in/out e.g. if the layer gets enabled/disabled
	UPROPERTY(VisibleAnywhere, Category = "Layer | LayerBlend")
	float BlendAlpha = 0.0f;

	// Seconds remaining until the layer blend completes 
	UPROPERTY(VisibleAnywhere, Category = "Layer | LayerBlend")
	float BlendTimeRemaining = 0.0f;
	
	// Interpolation type used for blending (Linear, Cubic, Custom, etc.)
	// Stored as text rather than EAlphaBlendOption so we can avoid having to force refres the details panel each frame
	UPROPERTY(VisibleAnywhere, Category = "Layer | LayerBlend")
	FText BlendOptionText = FText::GetEmpty();

	// Custom blend curve asset, only valid when BlendOption is Custom
	UPROPERTY(VisibleAnywhere, Category = "Layer | LayerBlend")
	FSoftObjectPath CustomCurve = FSoftObjectPath();
	
	// Bone blend mask applied to this layer's pose blend
	UPROPERTY(VisibleAnywhere, Category = "Layer | PoseBlend")
	FSoftObjectPath BlendMask = FSoftObjectPath();
};

// Details proxy for a single layer
UCLASS()
class UUAFLayerDetailsObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, Category = "Layer", meta =(ShowOnlyInnerProperties, FullyExpand="true"))
	FUAFLayerDetails Layer;
};

// Details proxy for a whole layer stack
UCLASS()
class UUAFLayerStackDetailsObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, Category = "Layers", meta = (TitleProperty = "LayerName", FullyExpand="true"))
	TArray<FUAFLayerDetails> Layers;
};

#if UAF_TRACE_ENABLED
namespace UE::UAF::LayeringEditor
{
	enum class ELayerVisualState
	{
		Disabled,
		Enabled,
		Blending
	};
	
	struct FLayerNameIndexPair
	{
		FLayerNameIndexPair(FName InLayerName, int32 InLayerIndex)
			: LayerName(InLayerName)
			, LayerIndex(InLayerIndex)
		{}
		FName LayerName = NAME_None;
		int32 LayerIndex = 0;
					
		bool operator==(const FLayerNameIndexPair& Other) const
		{
			return LayerName == Other.LayerName && LayerIndex == Other.LayerIndex;
		}

		inline friend uint32 GetTypeHash(const FLayerNameIndexPair& LayerNameIndexPair)
		{
			return HashCombine(GetTypeHash(LayerNameIndexPair.LayerName), GetTypeHash(LayerNameIndexPair.LayerIndex));
		}
	};
	
	class FUAFLayerTrack : public RewindDebugger::FRewindDebuggerTrack
	{
	public:
		FUAFLayerTrack(uint64 InLayerStackInstanceID, FName InLayerName, int32 InLayerIndex);
		int32 GetLayerIndex() const;
	
	private:
		virtual bool UpdateInternal() override;
		virtual TSharedPtr<SWidget> GetTimelineViewInternal() override;
		virtual TSharedPtr<SWidget> GetDetailsViewInternal() override;
		virtual FSlateIcon GetIconInternal() override;
		virtual FName GetNameInternal() const override;
		virtual FText GetDisplayNameInternal() const override;
		virtual uint64 GetObjectIdInternal() const override;
	
		void Initialize();
		bool GetTextAndColorForLayerState(ELayerVisualState LayerState, FText& OutStateDescription, FLinearColor& OutStateColor) const;
	
	private:
		uint64 LayerStackInstanceID = 0; 
		FName LayerName = NAME_None;
		int32 LayerIndex = INDEX_NONE;
		FSlateIcon Icon = FSlateIcon();
	
		TSharedPtr<SEventTimelineView::FTimelineEventData> EventData = nullptr;
		TSharedPtr<IDetailsView> DetailsView = nullptr;
		TStrongObjectPtr<UUAFLayerDetailsObject> DetailsObject = nullptr;
	
		double PreviousScrubTime = 0;
	};

	class FUAFLayerStackTrack : public RewindDebugger::FRewindDebuggerTrack
	{
	public:
		FUAFLayerStackTrack(uint64 InLayerStackInstanceID);
		
	private:
		virtual bool UpdateInternal() override;
		virtual TSharedPtr<SWidget> GetTimelineViewInternal() override;
		virtual TSharedPtr<SWidget> GetDetailsViewInternal() override;
		virtual FSlateIcon GetIconInternal() override;
		virtual FName GetNameInternal() const override;
		virtual FText GetDisplayNameInternal() const override;
		virtual uint64 GetObjectIdInternal() const override;
		virtual bool HandleDoubleClickInternal() override;
		virtual TConstArrayView<TSharedPtr<FRewindDebuggerTrack>> GetChildrenInternal(TArray<TSharedPtr<FRewindDebuggerTrack>>& OutTracks) const override;

		void Initialize();
	
	private:
		uint64 LayerStackInstanceID = 0; 
		FSlateIcon Icon = FSlateIcon();
	
		TSharedPtr<SEventTimelineView::FTimelineEventData> ExistenceRange = nullptr;
		TSharedPtr<IDetailsView> DetailsView = nullptr;
		TStrongObjectPtr<UUAFLayerStackDetailsObject> DetailsObject = nullptr;
	
		// Child tracks — one per layer
		TArray<TSharedPtr<FUAFLayerTrack>> LayerChildren;
		double PreviousScrubTime = 0;
		mutable FText DisplayNameCache;
	};

#if WITH_ENGINE
	class FLayerStackTrackCreator : public RewindDebugger::IRewindDebuggerTrackCreator
	{
	private:
		virtual FName GetTargetTypeNameInternal() const override;
		virtual FName GetNameInternal() const override;
		virtual void GetTrackTypesInternal(TArray<RewindDebugger::FRewindDebuggerTrackType>& Types) const override;
		virtual TSharedPtr<RewindDebugger::FRewindDebuggerTrack> CreateTrackInternal(const RewindDebugger::FObjectId& InObjectId) const override;
		virtual bool HasDebugInfoInternal(const RewindDebugger::FObjectId& InObjectId) const override;
	};

#endif // WITH_ENGINE
}

#endif // UAF_TRACE_ENABLED
