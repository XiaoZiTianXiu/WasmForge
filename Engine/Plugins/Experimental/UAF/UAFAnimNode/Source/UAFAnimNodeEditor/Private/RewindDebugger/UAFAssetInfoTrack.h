// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "IRewindDebuggerTrackCreator.h"
#include "RewindDebuggerTrack.h"
#include "UAF/AnimOpCore/UAFInstancedAnimOpList.h"
#include "UAF/AnimNodeCore/UAFAnimStructDebugProperties.h"
#include "UAF/AnimNodeCore/UAFAssetTraceInfo.h"
#include "UAF/AnimNodes/UAFBlendSpacePlayerNode.h"
#include "UAF/AnimOps/UAFDecompressAnimSequenceAnimOp.h"
#include "Animation/AnimTypes.h"
#include "Textures/SlateIcon.h"
#include "SEventTimelineView.h"
#include "SCurveTimelineView.h"
#include "IDetailCustomization.h"
#include "IDetailsView.h"
#include "IPropertyTypeCustomization.h"

#include "UAFAssetInfoTrack.generated.h"

class FStructOnScope;
class FUAFAnimNodeProvider;
namespace TraceServices { class IAnalysisSession; }

// Everything the details customization needs to rebuild the panel: which graph to read asset info from, and the scrub time to read it at.
// The traced data itself is pulled from the providers on demand.
UCLASS()
class UUAFAssetInfoDetailsObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	int64 GraphInstanceId = 0;

	UPROPERTY()
	double CurrentTime = 0.0;
};

// One instance of a playing asset on the scrubbed frame
USTRUCT()
struct FUAFAssetNodeDetails
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = Details)
	float Weight = 0.0f;

	// Points at the node that traced the asset info. FUAFAnimStructDebugPropertiesCustomization fills this
	// in from the provider, expanding the node's children into the whole subtree below it.
	UPROPERTY(EditAnywhere, Category = Details)
	FUAFAnimStructDebugProperties Node;
};

// Details for a single asset row. A row covers every instance of the asset played
UCLASS()
class UUAFAssetCurveDetailsObject : public UObject
{
	GENERATED_BODY()

public:
	// FUAFAssetCurveDetailsCustomization gives each entry its own category, so this never shows as an array.
	UPROPERTY(EditAnywhere, EditFixedSize, Category = Details)
	TArray<FUAFAssetNodeDetails> Nodes;

	// Name of the asset this row is for; titles the categories. Not displayed as a row.
	UPROPERTY()
	FString AssetName;
};

namespace UE::UAF::Editor
{
class FUAFAssetInfoDetailsCustomization : public IDetailCustomization
{
public:
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

private:
	// Keeps deserialized struct-value memory alive for as long as the detail rows exist.
	TArray<TSharedRef<FStructOnScope>> StructScopes;
};

// Lays out an asset row's details: one category per instance of the playing asset
class FUAFAssetCurveDetailsCustomization : public IDetailCustomization
{
public:
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
};

// Draws a FUAFAssetTraceInfo row: just the asset, on the name side of the row.
class FUAFAssetTraceInfoCustomization : public IPropertyTypeCustomization
{
public:
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle,
		class FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle,
		class IDetailChildrenBuilder& StructBuilder,
		IPropertyTypeCustomizationUtils& StructCustomizationUtils) override {}
};

// Draws a FUAFBlendSpaceTraceInfo row: the asset on the name side, and a preview of the blend space on the value side
class FUAFBlendSpaceTraceInfoCustomization : public IPropertyTypeCustomization
{
public:
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle,
		class FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle,
		class IDetailChildrenBuilder& StructBuilder,
		IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
};

// Play length and authored sync markers are properties of the sequence asset, not traced data, so the
// details customization pulls them off the resolved sequence and caches them here for its timeline widgets.
struct FUAFSequenceAssetInfo
{
	// Re-reads the cached values if the row is now showing a different sequence (or none).
	void Refresh(const UAnimSequence* InAnimSequence);

	float CalcAnimTimeRatio(float CurrentTimeSeconds) const
	{
		return DurationSeconds > 0.0f ? CurrentTimeSeconds / DurationSeconds : 0.0f;
	}

	TWeakObjectPtr<const UAnimSequence> AnimSequence;
	float DurationSeconds = 0.0f;
	TArray<FAnimSyncMarker> SyncMarkers;
};

class FUAFSequenceTraceInfoCustomization : public IPropertyTypeCustomization
{
public:
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle,
		class FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle,
		class IDetailChildrenBuilder& StructBuilder,
		IPropertyTypeCustomizationUtils& StructCustomizationUtils) override {}

private:
	// Held by shared ref so the widget lambdas can keep it alive independently of this customization.
	TSharedRef<FUAFSequenceAssetInfo> AssetInfo = MakeShared<FUAFSequenceAssetInfo>();
};

// One sub-track per unique asset active in the visible window, rendering that asset's blend weight over time.
// The same asset played by multiple nodes displays as overlapping curves
class FUAFAssetCurveTrack : public RewindDebugger::FRewindDebuggerTrack
{
public:
	FUAFAssetCurveTrack(uint64 InObjectId, uint64 InAssetId);

	uint64 GetAssetId() const { return AssetId; }

private:
	virtual bool UpdateInternal() override;
	virtual TSharedPtr<SWidget> GetTimelineViewInternal() override;
	virtual TSharedPtr<SWidget> GetDetailsViewInternal() override;

	virtual FSlateIcon GetIconInternal() override { return Icon; }
	virtual FName GetNameInternal() const override { return "AssetInfoCurve"; }
	virtual FText GetDisplayNameInternal() const override { return CurveName; }
	virtual uint64 GetObjectIdInternal() const override { return ObjectId; }
	virtual bool HandleDoubleClickInternal() override;

	TSharedPtr<SCurveTimelineView::FTimelineCurveData> GetCurveData() const;

	// Rebuilds DetailsObject's list from the nodes playing this asset on the scrubbed frame.
	void UpdateDetails(const TraceServices::IAnalysisSession& AnalysisSession, const FUAFAnimNodeProvider& UAFAnimNodeProvider, double ScrubTime);

	uint64 ObjectId;
	uint64 AssetId;

	FText CurveName;
	FSlateIcon Icon;

	mutable TSharedPtr<SCurveTimelineView::FTimelineCurveData> CurveData;
	mutable int32 CurvesUpdateRequested = 0;

	TWeakPtr<IDetailsView> DetailsView;
	TWeakPtr<SWidget> DetailsContainer;
	double PreviousScrubTime = -1.0;
	TStrongObjectPtr<UUAFAssetCurveDetailsObject> DetailsObject;
};

class FUAFAssetInfoTrack : public RewindDebugger::FRewindDebuggerTrack
{
public:
	FUAFAssetInfoTrack(uint64 InObjectId);
	virtual ~FUAFAssetInfoTrack();
	
	TSharedPtr<SEventTimelineView::FTimelineEventData> GetExistenceRange() const { return ExistenceRange; }

	static constexpr const TCHAR* TrackName = TEXT("AssetInfoTrack");
	static const UObject* ResolveTracedObject(const IGameplayProvider& GameplayProvider, uint64 TracedObjectId);
	
private:
	virtual bool UpdateInternal() override;
	virtual TSharedPtr<SWidget> GetDetailsViewInternal() override;
	virtual TConstArrayView<TSharedPtr<RewindDebugger::FRewindDebuggerTrack>> GetChildrenInternal(TArray<TSharedPtr<RewindDebugger::FRewindDebuggerTrack>>& OutTracks) const override;

	virtual FSlateIcon GetIconInternal() override { return Icon; }
	virtual FName GetNameInternal() const override { return TrackName; }
	virtual FText GetDisplayNameInternal() const override;
	virtual uint64 GetObjectIdInternal() const override { return ObjectId; }

	void Initialize();

	TWeakPtr<IDetailsView> DetailsView;
	FSlateIcon Icon;
	uint64 ObjectId;
	double PreviousScrubTime = -1.0;
	TStrongObjectPtr<UUAFAssetInfoDetailsObject> DetailsObject;
	TSharedPtr<SEventTimelineView::FTimelineEventData> ExistenceRange;
	TArray<TSharedPtr<FUAFAssetCurveTrack>> Children;
};

#if WITH_ENGINE
class FUAFAssetInfoTrackCreator : public RewindDebugger::IRewindDebuggerTrackCreator
{
private:
	virtual FName GetTargetTypeNameInternal() const;
	virtual FName GetNameInternal() const override { return FUAFAssetInfoTrack::TrackName; }
	virtual void GetTrackTypesInternal(TArray<RewindDebugger::FRewindDebuggerTrackType>& Types) const override;
	virtual TSharedPtr<RewindDebugger::FRewindDebuggerTrack> CreateTrackInternal(const RewindDebugger::FObjectId& InObjectId) const override;
	virtual bool HasDebugInfoInternal(const RewindDebugger::FObjectId& InObjectId) const override;
	virtual int32 GetSortOrderPriorityInternal() const override { return 1; };
};
#endif // WITH_ENGINE

}