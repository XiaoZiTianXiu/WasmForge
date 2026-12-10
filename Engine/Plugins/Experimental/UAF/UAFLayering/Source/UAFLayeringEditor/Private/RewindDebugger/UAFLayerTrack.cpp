// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFLayerTrack.h"

#if UAF_TRACE_ENABLED

#include "Editor.h"
#include "PropertyEditorModule.h"
#include "UAFAssetInstance.h"
#include "UAFLayeringProvider.h"
#include "UAFLayeringStyle.h"
#include "Modules/ModuleManager.h"
#include "TraceServices/Model/Frames.h"
#include "RewindDebugger/UAFLayeringTrace.h"
#include "IGameplayProvider.h"
#include "Subsystems/AssetEditorSubsystem.h"

#define LOCTEXT_NAMESPACE "LayerStackTrack"

namespace UE::UAF::LayeringEditor
{
	FUAFLayerTrack::FUAFLayerTrack(uint64 InLayerStackInstanceID, FName InLayerName, int32 InLayerIndex)
		: LayerStackInstanceID(InLayerStackInstanceID)
		, LayerName(InLayerName)
		, LayerIndex(InLayerIndex)
	{
		Initialize();
	}
	
	int32 FUAFLayerTrack::GetLayerIndex() const
	{
		return LayerIndex;
	}

	void FUAFLayerTrack::Initialize()
	{
		EventData = MakeShared<SEventTimelineView::FTimelineEventData>();
		Icon = FSlateIcon(FUAFLayeringStyle::Get().GetStyleSetName(), "ClassIcon.UAFLayer"); 

		FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
		FDetailsViewArgs DetailsViewArgs;
		DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		DetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);

		DetailsObject = TStrongObjectPtr(NewObject<UUAFLayerDetailsObject>());
		DetailsView->SetObject(DetailsObject.Get());
	}
	
	bool FUAFLayerTrack::UpdateInternal()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FLayerTrack::UpdateInternal);
	
		IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
		const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession();
	
		if (const FUAFLayeringProvider* LayeringProvider = AnalysisSession->ReadProvider<FUAFLayeringProvider>(FUAFLayeringProvider::ProviderName))
		{
			const double CurrentScrubTime = RewindDebugger->CurrentTraceTime();
			if (PreviousScrubTime != CurrentScrubTime)
			{
				PreviousScrubTime = CurrentScrubTime;
				// Get the owning layer stacks data 
				TraceServices::FProviderReadScopeLock ProviderReadScope(*LayeringProvider);
				TSharedPtr<UE::UAF::Layering::FLayerStackTimelineData> StackData = nullptr;
				{
					StackData = LayeringProvider->GetLayerStackData(LayerStackInstanceID);
					if (!StackData)
					{
						return false;
					}
				}
				
				// Find the frame at the current scrub time
				bool bFrameFound = false;
				TraceServices::FFrame MarkerFrame;
				{
					TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
					const TraceServices::IFrameProvider& FrameProvider = TraceServices::ReadFrameProvider(*AnalysisSession);
					bFrameFound = FrameProvider.GetFrameFromTime(TraceFrameType_Game, CurrentScrubTime, MarkerFrame);
				}

				if (bFrameFound && DetailsObject)
				{
					DetailsObject->Layer = FUAFLayerDetails();
					StackData->LayerStackTimeline.EnumerateEvents(MarkerFrame.StartTime, MarkerFrame.EndTime, [this](double InStartTime, double InEndTime, uint32 InDepth, const UE::UAF::Layering::FLayerStateEntry& Entry) -> TraceServices::EEventEnumerate
					{
						if (Entry.LayerName == LayerName)
						{
							DetailsObject->Layer.LayerIndex = Entry.LayerIndex;
							DetailsObject->Layer.bIsLayerEnabled = Entry.bEnabled;
							DetailsObject->Layer.LayerName = Entry.LayerName;
							DetailsObject->Layer.EffectiveWeight = Entry.EffectiveWeight;
							DetailsObject->Layer.DesiredWeight = Entry.DesiredWeight;
							DetailsObject->Layer.BlendInTime = Entry.BlendInTime;
							DetailsObject->Layer.BlendOutTime = Entry.BlendOutTime;
							DetailsObject->Layer.BlendAlpha = Entry.BlendAlpha;
							DetailsObject->Layer.BlendTimeRemaining = Entry.BlendTimeRemaining;
							DetailsObject->Layer.BlendOptionText = UEnum::GetDisplayValueAsText((EAlphaBlendOption)(Entry.BlendOption));
							DetailsObject->Layer.CustomCurve = FSoftObjectPath::ConstructFromStringPath(Entry.CustomCurvePath);
							DetailsObject->Layer.BlendMask = FSoftObjectPath::ConstructFromStringPath(Entry.BlendMaskPath);
							return TraceServices::EEventEnumerate::Stop;
						}
						
						return TraceServices::EEventEnumerate::Continue;
					});
				}
				
				EventData->EventWindows.SetNum(0, EAllowShrinking::No);
			
				// Walk the full timeline to build enable/disable ranges
				const double TimelineStartTime = StackData->LayerStackTimeline.GetStartTime();
				const double TimelineEndTime = StackData->LayerStackTimeline.GetEndTime();
			
				bool bFirstEvent = true;
				double RangeStart = StackData->StartTime;
				ELayerVisualState LastState = ELayerVisualState::Disabled;
			
				StackData->LayerStackTimeline.EnumerateEvents(TimelineStartTime, TimelineEndTime, [this, &RangeStart, &LastState, &bFirstEvent ](double InStartTime, double InEndTime, uint32 InDepth, const UE::UAF::Layering::FLayerStateEntry& Entry) -> TraceServices::EEventEnumerate
				{
					if (Entry.LayerName == LayerName)
					{
						const bool bEntryDisabled = Entry.EffectiveWeight <= 0.0f || !Entry.bEnabled; 
						const bool bIsBlending = (Entry.bEnabled && !FMath::IsNearlyEqual(Entry.EffectiveWeight, Entry.DesiredWeight)) 
												|| (!Entry.bEnabled && Entry.EffectiveWeight != 0.0f);
					
						ELayerVisualState CurrentState; 
						if (bIsBlending)
						{
							CurrentState = ELayerVisualState::Blending;
						}
						else if (bEntryDisabled)
						{
							CurrentState = ELayerVisualState::Disabled;
						}
						else
						{
							CurrentState = ELayerVisualState::Enabled;
						}
					
						// if it's the first event, we set up the data 
						if (bFirstEvent)
						{
							LastState = CurrentState; 
							RangeStart = Entry.RecordingTime;
							bFirstEvent = false;
						}
						else 
						{
							if (LastState != CurrentState)
							{
								FText RangeDescription;
								FLinearColor RangeColor;
								GetTextAndColorForLayerState(LastState, RangeDescription, RangeColor);
							
								EventData->EventWindows.Add({RangeStart, Entry.RecordingTime, RangeDescription, RangeDescription, RangeColor });

								RangeStart = Entry.RecordingTime;
								LastState = CurrentState;
							}
						}
					}
					return TraceServices::EEventEnumerate::Continue;
				});
			
				// Close the final range
				if (!bFirstEvent)
				{
					FText RangeDescription;
					FLinearColor RangeColor;
					GetTextAndColorForLayerState(LastState, RangeDescription, RangeColor);
					EventData->EventWindows.Add({RangeStart, StackData->EndTime, RangeDescription, RangeDescription, RangeColor });
				}
			}
		}
	
		return false;
	}

	bool FUAFLayerTrack::GetTextAndColorForLayerState(ELayerVisualState LayerState, FText& OutStateDescription, FLinearColor& OutStateColor) const
	{
		static constexpr FLinearColor EnabledColor(0.1f, 0.4f, 0.1f);
		static constexpr FLinearColor DisabledColor(0.3f, 0.1f, 0.1f);
		static constexpr FLinearColor BlendingColor(1.0f, 0.9f, 0.0f);
		static const FText DisabledText = LOCTEXT("Disabled", "Disabled");
		static const FText EnabledText = LOCTEXT("Enabled", "Enabled");
		static const FText BlendingText = LOCTEXT("Blending", "Blending");
	
		switch (LayerState)
		{
		case ELayerVisualState::Disabled:
			OutStateDescription = DisabledText;
			OutStateColor = DisabledColor;
			return true;
		case ELayerVisualState::Enabled:
			OutStateDescription = EnabledText;
			OutStateColor = EnabledColor;
			return true;
		case ELayerVisualState::Blending:
			OutStateDescription = BlendingText;
			OutStateColor = BlendingColor;
			return true;
		default:
			OutStateDescription = FText();
			OutStateColor = FLinearColor::White;
			return false;
		}
	}


	TSharedPtr<SWidget> FUAFLayerTrack::GetTimelineViewInternal()
	{
		return SNew(SEventTimelineView)
		   .ViewRange_Lambda([]() { return IRewindDebugger::Instance()->GetCurrentViewRange(); })
		   .EventData_Lambda([this]() { return EventData; });
	}

	TSharedPtr<SWidget> FUAFLayerTrack::GetDetailsViewInternal()
	{
		return DetailsView;
	}

	FSlateIcon FUAFLayerTrack::GetIconInternal()
	{
		return Icon;
	}

	FName FUAFLayerTrack::GetNameInternal() const
	{
		return LayerName;
	}

	FText FUAFLayerTrack::GetDisplayNameInternal() const
	{
		return FText::Format(LOCTEXT("LayerTrackName", "{0}"), FText::FromName(LayerName));
	}

	uint64 FUAFLayerTrack::GetObjectIdInternal() const
	{
		return LayerStackInstanceID;
	}

	FUAFLayerStackTrack::FUAFLayerStackTrack(uint64 InLayerStackInstanceID)
		: LayerStackInstanceID(InLayerStackInstanceID)
	{
		Initialize();
	}
	
	void FUAFLayerStackTrack::Initialize()
	{
		ExistenceRange = MakeShared<SEventTimelineView::FTimelineEventData>();
		ExistenceRange->EventWindows.Add({0, 0, LOCTEXT("LayerStackExistence", "Layer Stack"), LOCTEXT("LayerStackExistence", "Layer Stack"),FLinearColor(0.15f, 0.1f, 0.2f) });
	
		Icon = FSlateIcon(FUAFLayeringStyle::Get().GetStyleSetName(), "ClassIcon.UAFLayerStack"); 

		FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
		FDetailsViewArgs DetailsViewArgs;
		DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		DetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);

		DetailsObject = TStrongObjectPtr(NewObject<UUAFLayerStackDetailsObject>());
		DetailsView->SetObject(DetailsObject.Get());
	}
	
	bool FUAFLayerStackTrack::UpdateInternal()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FLayerStackTrack::UpdateInternal);

		IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
		const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession();
		bool bChanged = false;
	
		// Get layering provider
		if (const FUAFLayeringProvider* LayeringProvider = AnalysisSession->ReadProvider<FUAFLayeringProvider>(FUAFLayeringProvider::ProviderName))
		{
			// Get the owning layer stacks data 
			TraceServices::FProviderReadScopeLock ProviderReadScope(*LayeringProvider);
			TSharedPtr<UE::UAF::Layering::FLayerStackTimelineData> StackData = nullptr;
			{
				StackData = LayeringProvider->GetLayerStackData(LayerStackInstanceID);
				if (!StackData)
				{
					return false;
				}
			}

			const double CurrentScrubTime = RewindDebugger->CurrentTraceTime();
			if (PreviousScrubTime != CurrentScrubTime)
			{
				PreviousScrubTime = CurrentScrubTime;
			
				ExistenceRange->EventWindows.SetNum(1, EAllowShrinking::No);
				ExistenceRange->EventWindows[0].TimeStart = StackData->StartTime;
				ExistenceRange->EventWindows[0].TimeEnd = StackData->EndTime;
			
				const double TimelineStartTime = StackData->LayerStackTimeline.GetStartTime();
				const double TimelineEndTime = StackData->LayerStackTimeline.GetEndTime();
				
				TSet<FLayerNameIndexPair> DiscoveredLayers;
				StackData->LayerStackTimeline.EnumerateEvents( TimelineStartTime, TimelineEndTime,
					[&DiscoveredLayers](double, double, uint32, const UE::UAF::Layering::FLayerStateEntry& Entry) -> TraceServices::EEventEnumerate
						{
							DiscoveredLayers.Add(FLayerNameIndexPair(Entry.LayerName, Entry.LayerIndex));
							return TraceServices::EEventEnumerate::Continue;
						});

			
				if (DiscoveredLayers.Num() != LayerChildren.Num())
				{
					bChanged = true;
				}
			
				DiscoveredLayers.Sort([](const FLayerNameIndexPair& A, const FLayerNameIndexPair& B)
					{
						return A.LayerIndex < B.LayerIndex;
					});

				TArray<TSharedPtr<FUAFLayerTrack>> NewChildren;
				NewChildren.Reserve(DiscoveredLayers.Num());
				for (const FLayerNameIndexPair& LayerNameIndexPair : DiscoveredLayers)
				{
					// Reuse existing track if it matches
					TSharedPtr<FUAFLayerTrack>* Existing = LayerChildren.FindByPredicate([LayerNameIndexPair](const TSharedPtr<FUAFLayerTrack>& Track)
						{
							return Track.IsValid() && Track->GetLayerIndex() == LayerNameIndexPair.LayerIndex;
						});

					if (Existing)
					{
						NewChildren.Add(*Existing);
					}
					else
					{
						NewChildren.Add(MakeShared<FUAFLayerTrack>(LayerStackInstanceID, LayerNameIndexPair.LayerName, LayerNameIndexPair.LayerIndex));
						bChanged = true;
					}
				}
				
				LayerChildren = MoveTemp(NewChildren);
				
				bool bFrameFound = false;
				TraceServices::FFrame MarkerFrame;
				{
					TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
					const TraceServices::IFrameProvider& FrameProvider = TraceServices::ReadFrameProvider(*AnalysisSession);
					bFrameFound = FrameProvider.GetFrameFromTime(TraceFrameType_Game, CurrentScrubTime, MarkerFrame);
				}

				if (bFrameFound && DetailsObject)
				{
					DetailsObject->Layers.Reset(DiscoveredLayers.Num());
					StackData->LayerStackTimeline.EnumerateEvents(MarkerFrame.StartTime, MarkerFrame.EndTime,
						[this](double, double, uint32, const UE::UAF::Layering::FLayerStateEntry& Entry) -> TraceServices::EEventEnumerate
							{
								FUAFLayerDetails& Detail = DetailsObject->Layers.AddDefaulted_GetRef();
								Detail.LayerName = Entry.LayerName;
								Detail.EffectiveWeight = Entry.EffectiveWeight;
								Detail.DesiredWeight = Entry.DesiredWeight;
								Detail.BlendInTime = Entry.BlendInTime;
								Detail.BlendOutTime = Entry.BlendOutTime;
								Detail.BlendAlpha = Entry.BlendAlpha;
								Detail.BlendTimeRemaining = Entry.BlendTimeRemaining;
								Detail.BlendOptionText = UEnum::GetDisplayValueAsText((EAlphaBlendOption)(Entry.BlendOption));
								Detail.CustomCurve = FSoftObjectPath::ConstructFromStringPath(Entry.CustomCurvePath);
								Detail.LayerIndex = Entry.LayerIndex;
								Detail.bIsLayerEnabled = Entry.bEnabled;
								Detail.BlendMask = FSoftObjectPath::ConstructFromStringPath(Entry.BlendMaskPath);
								
								return TraceServices::EEventEnumerate::Continue;
							});
				}
			}
		}
	
		// Update children
		for (const TSharedPtr<FUAFLayerTrack>& Child : LayerChildren)
		{
			if (Child->Update())
			{
				bChanged = true;
			}
		}

		return bChanged;
	}

	TSharedPtr<SWidget> FUAFLayerStackTrack::GetTimelineViewInternal()
	{
		return SNew(SEventTimelineView)
		   .ViewRange_Lambda([]() { return IRewindDebugger::Instance()->GetCurrentViewRange(); })
		   .EventData_Lambda([this] () {return ExistenceRange; });
	}

	TSharedPtr<SWidget> FUAFLayerStackTrack::GetDetailsViewInternal()
	{
		return DetailsView;
	}

	FSlateIcon FUAFLayerStackTrack::GetIconInternal()
	{
		return Icon;
	}

	FName FUAFLayerStackTrack::GetNameInternal() const
	{
		return FName("LayerStack");
	}

	FText FUAFLayerStackTrack::GetDisplayNameInternal() const
	{
		if (DisplayNameCache.IsEmpty())
		{
			if (LayerStackInstanceID != 0)
			{
				const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
				if (const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession())
				{
					if (const IGameplayProvider* GameplayProvider = AnalysisSession->ReadProvider<IGameplayProvider>("GameplayProvider"))
					{
						TraceServices::FProviderReadScopeLock ProviderReadScope(*GameplayProvider);
						const FObjectInfo& LayerStackObjectInfo = GameplayProvider->GetObjectInfo(LayerStackInstanceID);
						DisplayNameCache = FText::FromString(LayerStackObjectInfo.Name);
						return DisplayNameCache;
					}
				}
			}
			
			return LOCTEXT("UAFLayerStackTrackName", "Layer Stack");
		}

		return DisplayNameCache;
	}

	uint64 FUAFLayerStackTrack::GetObjectIdInternal() const
	{
		return LayerStackInstanceID;
	}

	bool FUAFLayerStackTrack::HandleDoubleClickInternal()
	{
		const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
		const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession();
		if (!AnalysisSession)
		{
			return false;
		}

		FString AssetPath;
		if (const FUAFLayeringProvider* LayeringProvider = AnalysisSession->ReadProvider<FUAFLayeringProvider>(FUAFLayeringProvider::ProviderName))
		{
			TraceServices::FProviderReadScopeLock ProviderReadScope(*LayeringProvider);
			if (TSharedPtr<UE::UAF::Layering::FLayerStackTimelineData> StackData = LayeringProvider->GetLayerStackData(LayerStackInstanceID))
			{
				AssetPath = StackData->LayerStackAssetPath;
			}
		}

		if (!AssetPath.IsEmpty())
		{
			GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(AssetPath);
			return true;
		}
		return false;
	}

	TConstArrayView<TSharedPtr<RewindDebugger::FRewindDebuggerTrack>> FUAFLayerStackTrack::GetChildrenInternal(
		TArray<TSharedPtr<FRewindDebuggerTrack>>& OutTracks) const
	{
		return MakeConstArrayView<TSharedPtr<FRewindDebuggerTrack>>(reinterpret_cast<const TSharedPtr<FRewindDebuggerTrack>*>(LayerChildren.GetData()), LayerChildren.Num());
	}

	FName FLayerStackTrackCreator::GetTargetTypeNameInternal() const
	{
		// Same target type as the existing AnimNext module track —
		// our tracks appear as siblings under UAF asset instance objects
		return FUAFAssetInstance::StaticStruct()->GetFName();
	}

	FName FLayerStackTrackCreator::GetNameInternal() const
	{
		return FName("LayerStack");
	}

	void FLayerStackTrackCreator::GetTrackTypesInternal(TArray<RewindDebugger::FRewindDebuggerTrackType>& Types) const
	{
		static const FName LayerStacksName("LayerStacks");
		Types.Add({ LayerStacksName, LOCTEXT("LayerStacks", "Layer Stacks") });
	}

	TSharedPtr<RewindDebugger::FRewindDebuggerTrack> FLayerStackTrackCreator::CreateTrackInternal(const RewindDebugger::FObjectId& InObjectId) const
	{
		return MakeShared<FUAFLayerStackTrack>(InObjectId.GetMainId());
	}

	bool FLayerStackTrackCreator::HasDebugInfoInternal(const RewindDebugger::FObjectId& InObjectId) const
	{
		const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
		const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession();
		if (!AnalysisSession)
		{
			return false;
		}

		const FUAFLayeringProvider* LayeringProvider = AnalysisSession->ReadProvider<FUAFLayeringProvider>(FUAFLayeringProvider::ProviderName);
		if (!LayeringProvider)
		{
			return false;
		}

		TraceServices::FProviderReadScopeLock ProviderReadScope(*LayeringProvider);
		return LayeringProvider->GetLayerStackData(InObjectId.GetMainId()) != nullptr;
	}
}

#undef LOCTEXT_NAMESPACE


#endif //UAF_TRACE_ENABLED

