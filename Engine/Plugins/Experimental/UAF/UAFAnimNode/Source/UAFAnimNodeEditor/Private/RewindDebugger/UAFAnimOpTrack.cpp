// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAnimOpTrack.h"

#include "Common/ProviderLock.h"
#include "HAL/PlatformTime.h"
#include "UAFAnimNodeProvider.h"
#include "UAFAnimStructDebugProperties.h"
#include "Editor.h"
#include "IAnimationProvider.h"
#include "IGameplayProvider.h"
#include "IRewindDebugger.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Styling/AppStyle.h"
#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "Component/AnimNextComponent.h"
#include "TraceServices/Model/Frames.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Text/STextBlock.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimOpTrack)


#define LOCTEXT_NAMESPACE "UAFAnimOpTrack"

namespace UE::UAF::Editor
{

static const FName UAFModulesName("UAFModules");

 FName FUAFAnimOpTrackCreator::GetTargetTypeNameInternal() const
 {
	return FRigUnit_RunAnimNode_v2::StaticStruct()->GetFName();
}

FText FUAFAnimOpTrack::GetDisplayNameInternal() const
{
 	return NSLOCTEXT("RewindDebugger", "UAFAnimOpTrackName", "AnimOps");
}

void FUAFAnimOpTrackCreator::GetTrackTypesInternal(TArray<RewindDebugger::FRewindDebuggerTrackType>& Types) const
{
	Types.Add({ UAFModulesName, LOCTEXT("UAFSystems", "UAF Systems")});
}

TSharedPtr<RewindDebugger::FRewindDebuggerTrack> FUAFAnimOpTrackCreator::CreateTrackInternal(const RewindDebugger::FObjectId& InObjectId) const
{
	return MakeShared<FUAFAnimOpTrack>(InObjectId.GetMainId());
}

		
FUAFAnimOpTrack::FUAFAnimOpTrack(uint64 InObjectId) :
	ObjectId(InObjectId)
{
	Initialize();
}
	
FUAFAnimOpTrack::FUAFAnimOpTrack(uint64 InObjectId, uint64 InInstanceId) :
   	ObjectId(InObjectId)
{
   	Initialize();
}
	
	
FUAFAnimOpTrack::~FUAFAnimOpTrack()
{
}
	
void FUAFAnimOpTrack::Initialize()
{
	ExistenceRange = MakeShared<SEventTimelineView::FTimelineEventData>();
	ExistenceRange->EventWindows.Add({0,0, GetDisplayNameInternal(), GetDisplayNameInternal(), FLinearColor(0.1f,0.15f,0.11f)});
 	
 	DetailsObject = TStrongObjectPtr(NewObject<UAnimOpListDetailsObject>());
}
	
bool FUAFAnimOpTrack::UpdateInternal()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FUAFAnimOpTrack::UpdateInternal);
 	
 	TSharedPtr<IDetailsView> DetailsViewPtr = DetailsView.Pin();
 	
 	// the Details View should only be valid when the track is selected and details are visible
 	if (DetailsViewPtr)
 	{
		const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();

		// The details panel is occluded by the "Recording in progress" placeholder while live-recording,
		// so skip the per-frame rebuild entirely; it repopulates for the scrubbed frame once PIE stops.
		if (IsLiveRecording())
		{
			return false;
		}

		const TRange<double> ViewRange = RewindDebugger->GetCurrentViewRange();

		const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession();

		constexpr bool bChanged = false;
		
		const IGameplayProvider* GameplayProvider = AnalysisSession->ReadProvider<IGameplayProvider>("GameplayProvider");
		const IAnimationProvider* AnimationProvider = AnalysisSession->ReadProvider<IAnimationProvider>("AnimationProvider");
		const FUAFAnimNodeProvider* UAFAnimNodeProvider = AnalysisSession->ReadProvider<FUAFAnimNodeProvider>("UAFAnimNodeProvider");
		if (GameplayProvider == nullptr
			 || AnimationProvider == nullptr
			 || UAFAnimNodeProvider == nullptr)
		{
			return false;
		}
		
		const double CurrentScrubTime = IRewindDebugger::Instance()->CurrentTraceTime();


		DetailsObject->AnimOps.SetNum(0);

		bool bFrameFound;
		TraceServices::FFrame MarkerFrame;
		{
			TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
			const TraceServices::IFrameProvider& FrameProvider = TraceServices::ReadFrameProvider(*AnalysisSession);
			bFrameFound = FrameProvider.GetFrameFromTime(TraceFrameType_Game, CurrentScrubTime, MarkerFrame);
		}

		if (bFrameFound)
		{
			TraceServices::FProviderReadScopeLock UAFProviderReadScope(*UAFAnimNodeProvider);
			if (const FAnimOpData* Data = UAFAnimNodeProvider->GetAnimOpData(ObjectId))
			{
				// Only build the list of ops present this frame; the per-op property
				// values are pulled from the provider on demand by FUAFAnimStructDebugPropertiesCustomization.
				Data->AnimOpTimeline.EnumerateEvents(MarkerFrame.StartTime, MarkerFrame.EndTime,
					[this]
					(double InStartTime, double InEndTime, uint32 InDepth, const TArray<uint64>& OpIdList)
					{
						for (uint64 Id : OpIdList)
						{
							FUAFAnimStructDebugProperties& OpDebugData = DetailsObject->AnimOps.AddDefaulted_GetRef();
							OpDebugData.Id = static_cast<int64>(Id);
							OpDebugData.GraphInstanceId = static_cast<int64>(ObjectId);
						}
						return TraceServices::EEventEnumerate::Stop;
					});
			}
		}

 		if (PreviousScrubTime != CurrentScrubTime)
 		{
 			PreviousScrubTime = CurrentScrubTime;
 			
			// Trigger details customization to rebuild ops list
			DetailsViewPtr->RequestForceRefresh();
 		}
	}

	return false;
}

TSharedPtr<SWidget> FUAFAnimOpTrack::GetDetailsViewInternal()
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

	// While PIE is live-recording, the details panel would rebuild every frame for values that change
	// faster than they can be read, so occlude it with a placeholder (mirrors the Pose Search debugger).
	// The bound index is re-evaluated every tick, so it swaps back automatically when recording stops.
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

bool FUAFAnimOpTrackCreator::HasDebugInfoInternal(const RewindDebugger::FObjectId& InObjectId) const
{
	// TRACE_CPUPROFILER_EVENT_SCOPE(FEvaluationProgramTrack::HasDebugInfoInternal);

	const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
	if (const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession())
	{
		if (const FUAFAnimNodeProvider* UAFAnimNodeProvider = AnalysisSession->ReadProvider<FUAFAnimNodeProvider>("UAFAnimNodeProvider"))
		{
			TraceServices::FProviderReadScopeLock ProviderReadScope(*UAFAnimNodeProvider);
			if (const FAnimOpData* Data = UAFAnimNodeProvider->GetAnimOpData(InObjectId.GetMainId()))
			{
				return Data->AnimOpTimeline.GetEventCount() != 0;
			}
		}
	}

	// We don't have any AnimOps
	return false;
}


}

#undef LOCTEXT_NAMESPACE
