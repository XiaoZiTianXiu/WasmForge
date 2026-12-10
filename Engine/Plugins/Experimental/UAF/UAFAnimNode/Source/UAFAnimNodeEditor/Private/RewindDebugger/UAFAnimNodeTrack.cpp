// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAnimNodeTrack.h"

#include "Common/ProviderLock.h"
#include "HAL/PlatformTime.h"
#include "UAFAnimNodeProvider.h"
#include "UAFAnimStructDebugProperties.h"
#include "IGameplayProvider.h"
#include "IRewindDebugger.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Styling/AppStyle.h"
#include "TraceServices/Model/Frames.h"
#include "IAnimationProvider.h"
#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Text/STextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimNodeTrack)

#define LOCTEXT_NAMESPACE "UAFAnimNodeTrack"

namespace UE::UAF::Editor
{

FName FUAFAnimNodeTrackCreator::GetTargetTypeNameInternal() const
{
	return FRigUnit_RunAnimNode_v2::StaticStruct()->GetFName();
}

FText FUAFAnimNodeTrack::GetDisplayNameInternal() const
{
	return LOCTEXT("Anim Node Tree","Anim Node Tree");
}

void FUAFAnimNodeTrackCreator::GetTrackTypesInternal(TArray<RewindDebugger::FRewindDebuggerTrackType>& Types) const
{
	Types.Add({ FUAFAnimNodeTrack::TrackName, LOCTEXT("UAFAnimNode", "UAF Anim Node")});
}

TSharedPtr<RewindDebugger::FRewindDebuggerTrack> FUAFAnimNodeTrackCreator::CreateTrackInternal(const RewindDebugger::FObjectId& InObjectId) const
{
	return MakeShared<FUAFAnimNodeTrack>(InObjectId.GetMainId());
}

FUAFAnimNodeTrack::FUAFAnimNodeTrack(uint64 InObjectId)
	: GraphId(InObjectId)
{
	DetailsObject = TStrongObjectPtr(NewObject<UUAFAnimNodeTrackDetailsObject>());
}

FUAFAnimNodeTrack::~FUAFAnimNodeTrack()
{
}

TSharedPtr<SWidget> FUAFAnimNodeTrack::GetDetailsViewInternal()
{
	if (TSharedPtr<SWidget> DetailsContainerPtr = DetailsContainer.Pin())
	{
		return DetailsContainerPtr;
	}

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	TSharedRef<IDetailsView> DetailsViewRef = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
	DetailsView = DetailsViewRef;

	DetailsViewRef->SetObject(DetailsObject.Get());

	// Switch away from details panel while PIE is active to avoid affecting performance
	TSharedRef<SWidget> DetailsContainerRef = SNew(SWidgetSwitcher)
		.WidgetIndex_Lambda([]() -> int32 { return IsLiveRecording() ? 1 : 0; })
		+ SWidgetSwitcher::Slot()
		[
			DetailsViewRef
		]
		+ SWidgetSwitcher::Slot()
		[
			SNew(SBox)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("RecordingInProgress", "Recording in progress..."))
				.Font(FAppStyle::Get().GetFontStyle("DetailsView.CategoryFontStyle"))
			]
		];

	DetailsContainer = DetailsContainerRef;
	return DetailsContainerRef;
}
	
bool FUAFAnimNodeTrack::UpdateInternal()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FUAFAnimNodeTrack::UpdateInternal);
	 	
	TSharedPtr<IDetailsView> DetailsViewPtr = DetailsView.Pin();
 	
	// the Details View should only be valid when the track is selected and details are visible
	if (DetailsViewPtr)
	{
		IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
		check(RewindDebugger);

		// The details panel is occluded by the "Recording in progress" placeholder while live-recording,
		// so skip the per-frame rebuild entirely; it repopulates for the scrubbed frame once PIE stops.
		if (IsLiveRecording())
		{
			return false;
		}

		const TraceServices::IAnalysisSession* Session = RewindDebugger->GetAnalysisSession();
		if (Session == nullptr)
		{
			return false;
		}

		const IGameplayProvider* GameplayProvider = Session->ReadProvider<IGameplayProvider>("GameplayProvider");
		const IAnimationProvider* AnimationProvider = Session->ReadProvider<IAnimationProvider>("AnimationProvider");
		const FUAFAnimNodeProvider* UAFAnimNodeProvider = Session->ReadProvider<FUAFAnimNodeProvider>("UAFAnimNodeProvider");
		if (GameplayProvider == nullptr
			|| AnimationProvider == nullptr
			|| UAFAnimNodeProvider == nullptr)
		{
			return false;
		}

		const double CurrentScrubTime = RewindDebugger->CurrentTraceTime();

		TraceServices::FFrame MarkerFrame;
		{
			const TraceServices::IFrameProvider& FrameProvider = TraceServices::ReadFrameProvider(*RewindDebugger->GetAnalysisSession());
			TraceServices::FAnalysisSessionReadScope SessionReadScope(*Session);
			if (!FrameProvider.GetFrameFromTime(ETraceFrameType::TraceFrameType_Game, CurrentScrubTime, MarkerFrame))
			{
				return false;
			}
		}

		TraceServices::FProviderReadScopeLock UAFAnimNodeProviderReadScope(*UAFAnimNodeProvider);
		if (const FAnimNodeUpdateTimelineData* Data = UAFAnimNodeProvider->GetAnimNodeTimelineData(GraphId))
		{
			if (PreviousScrubTime != CurrentScrubTime && DetailsObject)
			{
				PreviousScrubTime = CurrentScrubTime;

				// Point the details struct at this node; FUAFAnimStructDebugPropertiesCustomization
				// pulls the property values from the provider for the current frame.
				DetailsObject->Properties.Id = static_cast<int64>(GraphId);
				DetailsObject->Properties.GraphInstanceId = static_cast<int64>(GraphId);

				DetailsViewPtr->RequestForceRefresh();
			}
		}
	}

	return false;
}

bool FUAFAnimNodeTrackCreator::HasDebugInfoInternal(const RewindDebugger::FObjectId& InObjectId) const
{
	return true;
}
}

#undef LOCTEXT_NAMESPACE
