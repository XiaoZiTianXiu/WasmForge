// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "IRewindDebuggerTrackCreator.h"
#include "RewindDebuggerTrack.h"
#include "UAF/AnimOpCore/UAFInstancedAnimOpList.h"
#include "Textures/SlateIcon.h"
#include "SEventTimelineView.h"
#include "IDetailsView.h"
#include "UAF/AnimNodeCore/UAFAnimStructDebugProperties.h"
#include "SCurveTimelineView.h"

#include "UAFAnimNodeTrack.generated.h"


UCLASS()
class UUAFAnimNodeTrackDetailsObject : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = Details)
	FUAFAnimStructDebugProperties Properties;
};

namespace UE::UAF::Editor
{

class FUAFAnimNodeTrack : public RewindDebugger::FRewindDebuggerTrack
{
public:
	FUAFAnimNodeTrack(uint64 InObjectId);
	virtual ~FUAFAnimNodeTrack();
	
	static constexpr const TCHAR* TrackName = TEXT("AnimNodeTrack");
	
private:
	virtual bool UpdateInternal() override;
	virtual TSharedPtr<SWidget> GetDetailsViewInternal() override;

	virtual FSlateIcon GetIconInternal() override { return Icon; }
	virtual FName GetNameInternal() const override { return TrackName; }
	virtual FText GetDisplayNameInternal() const override;
	virtual uint64 GetObjectIdInternal() const override { return GraphId; }

	TWeakPtr<IDetailsView> DetailsView;
	TWeakPtr<SWidget> DetailsContainer;
	FSlateIcon Icon;
	uint64 GraphId;
	double PreviousScrubTime = -1.0;
	TStrongObjectPtr<UUAFAnimNodeTrackDetailsObject> DetailsObject;
};

class FUAFAnimNodeTrackCreator : public RewindDebugger::IRewindDebuggerTrackCreator
{
private:
	virtual FName GetTargetTypeNameInternal() const;
	virtual FName GetNameInternal() const override { return FUAFAnimNodeTrack::TrackName; }
	virtual void GetTrackTypesInternal(TArray<RewindDebugger::FRewindDebuggerTrackType>& Types) const override;
	virtual TSharedPtr<RewindDebugger::FRewindDebuggerTrack> CreateTrackInternal(const RewindDebugger::FObjectId& InObjectId) const override;
	virtual bool HasDebugInfoInternal(const RewindDebugger::FObjectId& InObjectId) const override;
	virtual int32 GetSortOrderPriorityInternal() const override { return 3; };
};

}