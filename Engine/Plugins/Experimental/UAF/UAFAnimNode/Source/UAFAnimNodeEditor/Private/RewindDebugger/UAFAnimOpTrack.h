// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "IRewindDebuggerTrackCreator.h"
#include "RewindDebuggerTrack.h"
#include "UAF/AnimOpCore/UAFInstancedAnimOpList.h"
#include "Textures/SlateIcon.h"
#include "SEventTimelineView.h"
#include "IDetailsView.h"
#include "SEventTimelineView.h"
#include "UAF/AnimNodeCore/UAFAnimStructDebugProperties.h"

#include "UAFAnimOpTrack.generated.h"

UCLASS()
class UAnimOpListDetailsObject : public UObject
{
	GENERATED_BODY()
public:

	UPROPERTY(EditAnywhere, Category = Details)
	TArray<FUAFAnimStructDebugProperties> AnimOps;
};

namespace UE::UAF::Editor
{

class FUAFAnimOpTrack : public RewindDebugger::FRewindDebuggerTrack
{
public:
	FUAFAnimOpTrack(uint64 InObjectId);
	FUAFAnimOpTrack(uint64 InObjectId, uint64 InstanceId);
	virtual ~FUAFAnimOpTrack();
	
	TSharedPtr<SEventTimelineView::FTimelineEventData> GetExistenceRange() const { return ExistenceRange; }
private:
	virtual bool UpdateInternal() override;
	virtual TSharedPtr<SWidget> GetDetailsViewInternal() override;

	virtual FSlateIcon GetIconInternal() override { return Icon; }
	virtual FName GetNameInternal() const override { return "UAFModule"; }
	virtual FText GetDisplayNameInternal() const override;
	virtual uint64 GetObjectIdInternal() const override { return ObjectId; }

	void Initialize();

	TWeakPtr<IDetailsView> DetailsView;
	TWeakPtr<SWidget> DetailsContainer;
	FSlateIcon Icon;
	uint64 ObjectId;
	double PreviousScrubTime = -1.0;
	TStrongObjectPtr<UAnimOpListDetailsObject> DetailsObject;
	TSharedPtr<SEventTimelineView::FTimelineEventData> ExistenceRange;
};

#if WITH_ENGINE
class FUAFAnimOpTrackCreator : public RewindDebugger::IRewindDebuggerTrackCreator
{
private:
	virtual FName GetTargetTypeNameInternal() const;
	virtual FName GetNameInternal() const override { return "UAFModule"; }
	virtual void GetTrackTypesInternal(TArray<RewindDebugger::FRewindDebuggerTrackType>& Types) const override;
	virtual TSharedPtr<RewindDebugger::FRewindDebuggerTrack> CreateTrackInternal(const RewindDebugger::FObjectId& InObjectId) const override;
	virtual bool HasDebugInfoInternal(const RewindDebugger::FObjectId& InObjectId) const override;
	virtual int32 GetSortOrderPriorityInternal() const override { return 2; };
};
#endif // WITH_ENGINE

}
