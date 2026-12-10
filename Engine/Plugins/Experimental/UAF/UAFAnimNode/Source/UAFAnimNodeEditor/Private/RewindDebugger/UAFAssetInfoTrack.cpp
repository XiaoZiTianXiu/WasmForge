// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAssetInfoTrack.h"

#include "UAFAnimNodeProvider.h"
#include "Common/ProviderLock.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IAnimationProvider.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "IGameplayProvider.h"
#include "IRewindDebugger.h"
#include "ObjectAsTraceIdProxyArchiveReader.h"
#include "PersonaModule.h"
#include "Serialization/MemoryReader.h"
#include "StructUtils/PropertyBag.h"
#include "UAFAnimStructDebugProperties.h"
#include "UObject/StructOnScope.h"
#include "Styling/AppStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Animation/AnimSequence.h"
#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "Component/AnimNextComponent.h"
#include "TraceServices/Model/Frames.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "Hash/CityHash.h"
#include "Math/RandomStream.h"
#include "Styling/SlateIconFinder.h"
#include "Widgets/SCanvas.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAssetInfoTrack)

#define LOCTEXT_NAMESPACE "UAFAssetInfoTrack"

namespace UE::UAF::Editor
{
FName FUAFAssetInfoTrackCreator::GetTargetTypeNameInternal() const
{
	return FRigUnit_RunAnimNode_v2::StaticStruct()->GetFName();
}


FText FUAFAssetInfoTrack::GetDisplayNameInternal() const
{
	return NSLOCTEXT("RewindDebugger", "UAFAssetInfoTrackName", "AssetInfo");
}

void FUAFAssetInfoTrackCreator::GetTrackTypesInternal(TArray<RewindDebugger::FRewindDebuggerTrackType>& Types) const
{
	Types.Add({ FUAFAssetInfoTrack::TrackName, LOCTEXT("UAFAssetInfo", "AssetInfo")});
}

TSharedPtr<RewindDebugger::FRewindDebuggerTrack> FUAFAssetInfoTrackCreator::CreateTrackInternal(const RewindDebugger::FObjectId& InObjectId) const
{
	return MakeShared<FUAFAssetInfoTrack>(InObjectId.GetMainId());
}



void FUAFAssetTraceInfoCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, class FDetailWidgetRow& HeaderRow,
                                                            IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	TSharedPtr<IPropertyHandle> AssetProperty =
		StructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFAssetTraceInfo, Asset));
	if (!AssetProperty.IsValid())
	{
		return;
	}

	// The asset is all there is to show, so it goes on the name side and the value side stays empty.
	HeaderRow
		.NameContent()
		[
			AssetProperty->CreatePropertyValueWidget()
		];
}

// Helper for the preview attributes, which re-read the row every frame.
static const FUAFBlendSpaceTraceInfo* ExtractBlendSpaceTraceInfo(TSharedRef<IPropertyHandle> StructPropertyHandle)
{
	void* StructData = nullptr;
	if (StructPropertyHandle->GetValueData(StructData) != FPropertyAccess::Success)
	{
		return nullptr;
	}

	return static_cast<const FUAFBlendSpaceTraceInfo*>(StructData);
}

void FUAFBlendSpaceTraceInfoCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, class FDetailWidgetRow& HeaderRow,
                                                                 IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	TSharedPtr<IPropertyHandle> AssetProperty =
		StructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFBlendSpaceTraceInfo, Asset));
	if (!AssetProperty.IsValid())
	{
		return;
	}

	// Same read-only grid the Animation Blueprint blend space player node draws: samples, plus the
	// requested position and the filtered one it eased towards.
	FBlendSpacePreviewArgs PreviewArgs;

	PreviewArgs.PreviewBlendSpace = MakeAttributeLambda([StructPropertyHandle]() -> const UBlendSpace*
	{
		const FUAFBlendSpaceTraceInfo* BlendSpaceInfo = ExtractBlendSpaceTraceInfo(StructPropertyHandle);
		return BlendSpaceInfo ? BlendSpaceInfo->Asset.Get() : nullptr;
	});

	PreviewArgs.PreviewPosition = MakeAttributeLambda([StructPropertyHandle]()
	{
		const FUAFBlendSpaceTraceInfo* BlendSpaceInfo = ExtractBlendSpaceTraceInfo(StructPropertyHandle);
		return BlendSpaceInfo ? FVector(BlendSpaceInfo->InputX, BlendSpaceInfo->InputY, 0.0f) : FVector::ZeroVector;
	});

	PreviewArgs.PreviewFilteredPosition = MakeAttributeLambda([StructPropertyHandle]()
	{
		const FUAFBlendSpaceTraceInfo* BlendSpaceInfo = ExtractBlendSpaceTraceInfo(StructPropertyHandle);
		return BlendSpaceInfo ? FVector(BlendSpaceInfo->FilteredX, BlendSpaceInfo->FilteredY, 0.0f) : FVector::ZeroVector;
	});

	FPersonaModule& PersonaModule = FModuleManager::LoadModuleChecked<FPersonaModule>("Persona");

	HeaderRow
		.NameContent()
		[
			AssetProperty->CreatePropertyValueWidget()
		]
		.ValueContent()
		.MinDesiredWidth(150.0f)
		[
			SNew(SBox)
			.MinDesiredHeight(100.0f)
			[
				PersonaModule.CreateBlendSpacePreviewWidget(PreviewArgs)
			]
		];
}

void FUAFBlendSpaceTraceInfoCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle,
                                                                   class IDetailChildrenBuilder& StructBuilder,
                                                                   IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	// The asset is already in the header; keep the numbers behind the two markers available underneath it.
	static const FName ValuePropertyNames[] =
	{
		GET_MEMBER_NAME_CHECKED(FUAFBlendSpaceTraceInfo, InputX),
		GET_MEMBER_NAME_CHECKED(FUAFBlendSpaceTraceInfo, InputY),
		GET_MEMBER_NAME_CHECKED(FUAFBlendSpaceTraceInfo, FilteredX),
		GET_MEMBER_NAME_CHECKED(FUAFBlendSpaceTraceInfo, FilteredY),
	};

	for (const FName& ValuePropertyName : ValuePropertyNames)
	{
		if (TSharedPtr<IPropertyHandle> ValueProperty = StructPropertyHandle->GetChildHandle(ValuePropertyName))
		{
			StructBuilder.AddProperty(ValueProperty.ToSharedRef());
		}
	}
}

// Copied from SAnimNotifyPanel
// Todo: find common place for this to live
static FLinearColor GenerateColorFromName(FName Name)
{
	constexpr uint8 Saturation = 255;
	constexpr uint8 Luminosity = 255;
	const uint8 Hue = static_cast<uint8>(GetTypeHash(Name.ToString())) * 157;
	return FLinearColor::MakeFromHSV8(Hue, Saturation, Luminosity);
}

// Helper for lambdas
static const FUAFSequenceTraceInfo* ExtractSequenceTraceInfo(TSharedRef<IPropertyHandle> StructPropertyHandle)
{
	void* StructData = nullptr;
	FPropertyAccess::Result Result = StructPropertyHandle->GetValueData(StructData);
	if (Result != FPropertyAccess::Success)
		return nullptr;

	const FUAFSequenceTraceInfo* SequenceInfo = static_cast<FUAFSequenceTraceInfo*>(StructData);
	return SequenceInfo;
}

// Resolves a traced object id (as recorded by ObjectTrace) back to the live UObject, loading its
// package if necessary. Mirrors ResolveTracedObject in UAFAnimStructDebugProperties.cpp.
const UObject* FUAFAssetInfoTrack::ResolveTracedObject(const IGameplayProvider& GameplayProvider, uint64 TracedObjectId)
{
	if (TracedObjectId == 0)
	{
		return nullptr;
	}

	const FObjectInfo& AssetInfo = GameplayProvider.GetObjectInfo(TracedObjectId);
	if (AssetInfo.GetUObjectId() != 0)
	{
		const FString PackagePathString = FPackageName::ObjectPathToPackageName(FString(AssetInfo.PathName));
		if (UPackage* Package = LoadPackage(nullptr, ToCStr(PackagePathString), LOAD_NoRedirects))
		{
			Package->FullyLoad();
			const FString AssetName = FPaths::GetBaseFilename(AssetInfo.PathName);
			return FindObject<UObject>(Package, *AssetName);
		}
	}

	// fallback for unsaved assets
	return FindObject<UObject>(nullptr, AssetInfo.PathName);
}

void FUAFSequenceAssetInfo::Refresh(const UAnimSequence* InAnimSequence)
{
	if (AnimSequence.Get() == InAnimSequence)
	{
		return;
	}

	AnimSequence = InAnimSequence;

	if (InAnimSequence)
	{
		DurationSeconds = InAnimSequence->GetPlayLength();
		SyncMarkers = InAnimSequence->AuthoredSyncMarkers;
	}
	else
	{
		DurationSeconds = 0.0f;
		SyncMarkers.Reset();
	}
}

// Time ratio for one row, refreshing the cached asset info first in case the row's sequence changed.
static float GetAnimTimeRatio(const FUAFSequenceTraceInfo& SequenceInfo, const TSharedRef<FUAFSequenceAssetInfo>& AssetInfo)
{
	AssetInfo->Refresh(SequenceInfo.AnimSequence.Get());
	return AssetInfo->CalcAnimTimeRatio(SequenceInfo.CurrentTimeSeconds);
}

// The timeline goes in the header rather than in a child row, so that the sequence and its playhead are
// visible wherever this struct is shown, without having to expand the row first.
void FUAFSequenceTraceInfoCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle,
                                                              class FDetailWidgetRow& HeaderRow,
                                                              IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	if (FStructProperty* StructProperty = CastField<FStructProperty>(StructPropertyHandle->GetProperty()))
	{
		if (StructProperty->Struct == FUAFSequenceTraceInfo::StaticStruct())
		{
			static const FColor TimelineBackground(0xFF575761);
			static const FColor TimelineForeground(0xFFF59F00);
			constexpr float TimelineWidth = 300.f;
			constexpr float TimelineHeight = 20.f;

			const FUAFSequenceTraceInfo* SequenceInfo = ExtractSequenceTraceInfo(StructPropertyHandle);
			if (SequenceInfo == nullptr)
				return;

			// Duration + sync markers come from the sequence asset, cached here for this row's widgets.
			const TSharedRef<FUAFSequenceAssetInfo> SequenceAssetInfo = AssetInfo;
			SequenceAssetInfo->Refresh(SequenceInfo->AnimSequence.Get());

			TSharedRef<SCanvas> TimelineCanvas =
				SNew(SCanvas)

				// Before playhead block
				+ SCanvas::Slot()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				.Position(FVector2D::ZeroVector)
				.Size_Lambda( [=]()
				{
					const FUAFSequenceTraceInfo* UpdatedSequenceInfo = ExtractSequenceTraceInfo(StructPropertyHandle);
					if (UpdatedSequenceInfo == nullptr)
						return FVector2D::ZeroVector;
					return FVector2D(TimelineWidth * GetAnimTimeRatio(*UpdatedSequenceInfo, SequenceAssetInfo), TimelineHeight);
				} )
				[
					SNew(SColorBlock)
					.Color(TimelineForeground)
				]

				// After playhead block
				+ SCanvas::Slot()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				.Position_Lambda([=]()
				{
					const FUAFSequenceTraceInfo* UpdatedSequenceInfo = ExtractSequenceTraceInfo(StructPropertyHandle);
					if (UpdatedSequenceInfo == nullptr)
						return FVector2D::ZeroVector;

					return FVector2D(GetAnimTimeRatio(*UpdatedSequenceInfo, SequenceAssetInfo) * TimelineWidth, 0.f);
				})
				.Size_Lambda([=]()
				{
					const FUAFSequenceTraceInfo* UpdatedSequenceInfo = ExtractSequenceTraceInfo(StructPropertyHandle);
					if (UpdatedSequenceInfo == nullptr)
						return FVector2D::ZeroVector;

					return FVector2D(TimelineWidth * (1.0f - GetAnimTimeRatio(*UpdatedSequenceInfo, SequenceAssetInfo)), TimelineHeight);
				})
				[
					SNew(SColorBlock)
					.Color(TimelineBackground)
				]

				// Time info
				+ SCanvas::Slot()
				.Position(FVector2D(TimelineWidth, 0.f))
				.Size(FVector2D(TimelineWidth, TimelineHeight))
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					                .Text_Lambda([=]()
					                {
					                	const FUAFSequenceTraceInfo* UpdatedSequenceInfo = ExtractSequenceTraceInfo(StructPropertyHandle);
					                	if (UpdatedSequenceInfo == nullptr)
					                		return FText::FromString("NULL");
						                return FText::FromString(
					   FString::Printf(TEXT("%.2fs (%.0f%%)"), UpdatedSequenceInfo->CurrentTimeSeconds, GetAnimTimeRatio(*UpdatedSequenceInfo, SequenceAssetInfo) * 100.0f));
					                })
					                .Margin(FMargin(2.0f))
					                .Justification(ETextJustify::Left)
				];

			// Todo: how to do this with lambda?
			// Add all sync markers
			if (SequenceAssetInfo->DurationSeconds > 0.0f)
			{
				for (const FAnimSyncMarker& Marker : SequenceAssetInfo->SyncMarkers)
				{
					constexpr float MarkerHeight = 8.f;
					constexpr float MarkerWidth = 4.0f;
					float MarkerTimeRatio = Marker.Time / SequenceAssetInfo->DurationSeconds;

					TimelineCanvas->AddSlot()
					              .HAlign(HAlign_Left)
					              .VAlign(VAlign_Center)
					              .Position(FVector2D((MarkerTimeRatio * TimelineWidth) - 0.5f * MarkerWidth,
					                                  (0.5f * (TimelineHeight) + MarkerHeight)))
					              .Size(FVector2D(MarkerWidth, MarkerHeight))
					[
						SNew(SColorBlock)
						.Color(GenerateColorFromName(Marker.MarkerName))
						.ToolTipText(FText::FromString(Marker.MarkerName.ToString()))
					];
				}
			}

			TSharedPtr<IPropertyHandle> SequenceProperty =
				StructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFSequenceTraceInfo, AnimSequence));

			HeaderRow
				.NameContent()
				[
					SequenceProperty->CreatePropertyValueWidget()
				]
				.ValueContent()
				[
					TimelineCanvas
				];
		}
	}

	StructPropertyHandle->SetOnPropertyValueChanged(
		FSimpleDelegate::CreateLambda([]
		{
			UE_LOGF(LogTemp, Display, "PropertyChange");
		}));
}

static FLinearColor MakeAssetCurveColor(uint32 InSeed, bool bInLine = false)
{
	FRandomStream Stream(InSeed);
	const uint8 Hue = static_cast<uint8>(Stream.FRand() * 255.0f);
	const uint8 SatVal = bInLine ? 196 : 128;
	return FLinearColor::MakeFromHSV8(Hue, SatVal, SatVal);
}

FUAFAssetCurveTrack::FUAFAssetCurveTrack(uint64 InObjectId, uint64 InAssetId)
	: ObjectId(InObjectId)
	, AssetId(InAssetId)
{
	SetIsExpanded(false);

	DetailsObject = TStrongObjectPtr(NewObject<UUAFAssetCurveDetailsObject>());
}

TSharedPtr<SWidget> FUAFAssetCurveTrack::GetDetailsViewInternal()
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

	// Rebuilding the node subtree every frame is expensive, so switch away from the details panel while
	// PIE is recording, as the Anim Node Tree track does with the same content.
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

void FUAFAssetCurveTrack::UpdateDetails(const TraceServices::IAnalysisSession& AnalysisSession, const FUAFAnimNodeProvider& UAFAnimNodeProvider, double ScrubTime)
{
	bool bFrameFound;
	TraceServices::FFrame MarkerFrame;
	{
		TraceServices::FAnalysisSessionReadScope SessionReadScope(AnalysisSession);
		const TraceServices::IFrameProvider& FrameProvider = TraceServices::ReadFrameProvider(AnalysisSession);
		bFrameFound = FrameProvider.GetFrameFromTime(TraceFrameType_Game, ScrubTime, MarkerFrame);
	}
	
	// This row covers every node that played the asset, so list them all. They stay in update order rather
	// than weight order, so that entries don't swap places as weights cross while scrubbing.
	TArray<FUAFAssetNodeDetails>& Nodes = DetailsObject->Nodes;
	Nodes.Reset();

	if (!bFrameFound)
	{
		return;
	}

	TraceServices::FProviderReadScopeLock UAFProviderReadScope(UAFAnimNodeProvider);
	if (const FAssetInfoTimelineData* AssetInfoData = UAFAnimNodeProvider.GetAssetInfoTimelineData(ObjectId))
	{
		AssetInfoData->NodeUpdateTimeline.EnumerateEvents(MarkerFrame.StartTime, MarkerFrame.EndTime,
			[&Nodes, this](double InStartTime, double InEndTime, uint32 InDepth, const FAssetInfoData& Event)
			{
				if (Event.AssetId != AssetId)
				{
					return TraceServices::EEventEnumerate::Continue;
				}

				// A node that traced more than once in the frame gets one entry, at its highest weight.
				const int64 NodeId = static_cast<int64>(Event.InstanceId);
				FUAFAssetNodeDetails* NodeDetails = Nodes.FindByPredicate(
					[NodeId](const FUAFAssetNodeDetails& Entry) { return Entry.Node.Id == NodeId; });

				if (NodeDetails == nullptr)
				{
					// Point the details struct at the node; FUAFAnimStructDebugPropertiesCustomization pulls
					// its property values (and its children, recursively) from the provider for this frame.
					NodeDetails = &Nodes.AddDefaulted_GetRef();
					NodeDetails->Node.Id = NodeId;
					NodeDetails->Node.GraphInstanceId = static_cast<int64>(ObjectId);
				}

				NodeDetails->Weight = FMath::Max(NodeDetails->Weight, Event.Weight);
				return TraceServices::EEventEnumerate::Continue;
			});
	}

	// Each node's traced debug name titles its details category.
	// Every entry is the same asset, so its name titles the categories. Already resolved for the track name.
	DetailsObject->AssetName = CurveName.ToString();
}

void FUAFAssetCurveDetailsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TSharedRef<IPropertyHandle> NodesHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UUAFAssetCurveDetailsObject, Nodes));
	DetailBuilder.HideProperty(NodesHandle);

	TSharedPtr<IPropertyHandleArray> NodesArray = NodesHandle->AsArray();
	if (!NodesArray.IsValid())
	{
		return;
	}

	TArray<TWeakObjectPtr<UObject>> CustomizedObjects;
	DetailBuilder.GetObjectsBeingCustomized(CustomizedObjects);
	const UUAFAssetCurveDetailsObject* DetailsObject = CustomizedObjects.Num() == 1
		? Cast<UUAFAssetCurveDetailsObject>(CustomizedObjects[0].Get())
		: nullptr;
	const FString AssetName = DetailsObject ? DetailsObject->AssetName : FString();

	uint32 NumNodes = 0;
	NodesArray->GetNumElements(NumNodes);

	for (uint32 Index = 0; Index < NumNodes; ++Index)
	{
		TSharedRef<IPropertyHandle> NodeDetailsHandle = NodesArray->GetElement(Index);

		// Every entry in a row is playing the same asset, so an instance number is only worth showing when
		// more than one node is playing it.
		const int32 InstanceNumber = static_cast<int32>(Index) + 1;
		FText CategoryTitle;
		if (AssetName.IsEmpty())
		{
			CategoryTitle = FText::Format(LOCTEXT("AssetNodeCategoryUnnamed", "Node {0}"), FText::AsNumber(InstanceNumber));
		}
		else if (NumNodes > 1)
		{
			CategoryTitle = FText::Format(LOCTEXT("AssetNodeCategoryInstance", "{0} (Instance {1})"),
				FText::FromString(AssetName), FText::AsNumber(InstanceNumber));
		}
		else
		{
			CategoryTitle = FText::FromString(AssetName);
		}

		// Category names are keyed by index rather than by title: every entry in a row shares the asset
		// name, and same-named categories would merge into one.
		const FName CategoryName(*FString::Printf(TEXT("AssetNode_%u"), Index));

		IDetailCategoryBuilder& NodeCategory = DetailBuilder.EditCategory(CategoryName, CategoryTitle);
		NodeCategory.AddProperty(NodeDetailsHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFAssetNodeDetails, Weight)));

		IDetailPropertyRow& NodeRow = NodeCategory.AddProperty(NodeDetailsHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FUAFAssetNodeDetails, Node)));

		// Open every node, so selecting a row shows the asset each one is playing without a click.
		NodeRow.ShouldAutoExpand(true);
	}
}

TSharedPtr<SCurveTimelineView::FTimelineCurveData> FUAFAssetCurveTrack::GetCurveData() const
{
	if (!CurveData.IsValid())
	{
		CurveData = MakeShared<SCurveTimelineView::FTimelineCurveData>();
	}

	CurvesUpdateRequested++;

	return CurveData;
}

bool FUAFAssetCurveTrack::UpdateInternal()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FUAFAssetCurveTrack::UpdateInternal);

	const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
	const TRange<double>& TraceTimeRange = RewindDebugger->GetCurrentTraceRange();
	const double StartTime = TraceTimeRange.GetLowerBoundValue();
	const double EndTime = TraceTimeRange.GetUpperBoundValue();

	const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession();
	if (AnalysisSession == nullptr)
	{
		return false;
	}
	
	const FUAFAnimNodeProvider* UAFAnimNodeProvider = AnalysisSession->ReadProvider<FUAFAnimNodeProvider>("UAFAnimNodeProvider");
	const IGameplayProvider* GameplayProvider = AnalysisSession->ReadProvider<IGameplayProvider>("GameplayProvider");

	bool bChanged = false;

	// Rebuild the weight curve periodically (matches FBlendWeightTrack's throttle). Every event for this
	// asset is added, so an asset played by more than one node yields overlapping points.
	if (CurvesUpdateRequested > 10 && UAFAnimNodeProvider)
	{
		TArray<SCurveTimelineView::FTimelineCurveData::CurvePoint>& CurvePoints = GetCurveData()->Points;
		CurvePoints.SetNum(0, EAllowShrinking::No);

		TraceServices::FProviderReadScopeLock UAFProviderReadScope(*UAFAnimNodeProvider);
		if (const FAssetInfoTimelineData* AssetInfoData = UAFAnimNodeProvider->GetAssetInfoTimelineData(ObjectId))
		{
			AssetInfoData->NodeUpdateTimeline.EnumerateEvents(StartTime, EndTime,
				[&CurvePoints, this](double InStartTime, double InEndTime, uint32 InDepth, const FAssetInfoData& Event)
				{
					if (Event.AssetId == AssetId)
					{
						CurvePoints.Add({ Event.RecordingTime, Event.Weight });
					}
					return TraceServices::EEventEnumerate::Continue;
				});
		}

		CurvesUpdateRequested = 0;
	}

	// Resolve the display name and icon once from the traced asset's object info.
	if (CurveName.IsEmpty() && GameplayProvider)
	{
		TraceServices::FProviderReadScopeLock GameplayProviderReadScope(*GameplayProvider);
		if (const FObjectInfo* ObjectInfo = GameplayProvider->FindObjectInfo(AssetId))
		{
			CurveName = FText::FromString(ObjectInfo->Name);
			if (const UStruct* FoundType = GameplayProvider->FindType(ObjectInfo->ClassId, true))
			{
				Icon = FSlateIconFinder::FindIconForClass(FoundType);
			}
			bChanged = true;
		}
	}

	// The Details View weak ptr is only valid while this track is selected and the panel is shown, and the
	// panel is occluded while live recording, so skip the rebuild in both cases.
	TSharedPtr<IDetailsView> DetailsViewPtr = DetailsView.Pin();
	const double CurrentScrubTime = RewindDebugger->CurrentTraceTime();
	if (DetailsViewPtr
		&& UAFAnimNodeProvider
		&& PreviousScrubTime != CurrentScrubTime
		&& !IsLiveRecording())
	{
		PreviousScrubTime = CurrentScrubTime;

		UpdateDetails(*AnalysisSession, *UAFAnimNodeProvider, CurrentScrubTime);

		DetailsViewPtr->RequestForceRefresh();
	}

	return bChanged;
}

TSharedPtr<SWidget> FUAFAssetCurveTrack::GetTimelineViewInternal()
{
	FLinearColor FillColor = MakeAssetCurveColor(CityHash32(reinterpret_cast<const char*>(&AssetId), sizeof(AssetId)));
	FillColor.A = 0.5f;

	FLinearColor CurveColor = FillColor;
	CurveColor.R *= 0.5f;
	CurveColor.G *= 0.5f;
	CurveColor.B *= 0.5f;
	const FLinearColor SelectedColor = CurveColor;

	TSharedPtr<SCurveTimelineView> CurveTimelineView = SNew(SCurveTimelineView)
		.TrackName(GetDisplayNameInternal())
		.FillColor(FillColor)
		.CurveColor_Lambda([CurveColor, SelectedColor, this]() { return GetIsSelected() ? SelectedColor : CurveColor; })
		.ViewRange_Lambda([]() { return IRewindDebugger::Instance()->GetCurrentViewRange(); })
		.RenderFill(true)
		.CurveData_Raw(this, &FUAFAssetCurveTrack::GetCurveData);

	CurveTimelineView->SetFixedRange(0, 1);

	return CurveTimelineView;
}

bool FUAFAssetCurveTrack::HandleDoubleClickInternal()
{
	const TraceServices::IAnalysisSession* AnalysisSession = IRewindDebugger::Instance()->GetAnalysisSession();
	const IGameplayProvider* GameplayProvider = AnalysisSession ? AnalysisSession->ReadProvider<IGameplayProvider>("GameplayProvider") : nullptr;
	if (GameplayProvider == nullptr)
	{
		return false;
	}

	const UObject* Asset = nullptr;
	{
		TraceServices::FProviderReadScopeLock GameplayProviderReadScope(*GameplayProvider);
		Asset = FUAFAssetInfoTrack::ResolveTracedObject(*GameplayProvider, AssetId);
	}

	if (Asset)
	{
		if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			return AssetEditorSubsystem->OpenEditorForAsset(const_cast<UObject*>(Asset));
		}
	}

	return false;
}

FUAFAssetInfoTrack::FUAFAssetInfoTrack(uint64 InObjectId)
	: ObjectId(InObjectId)
{
	Initialize();
}

TConstArrayView<TSharedPtr<RewindDebugger::FRewindDebuggerTrack>> FUAFAssetInfoTrack::GetChildrenInternal(TArray<TSharedPtr<RewindDebugger::FRewindDebuggerTrack>>& OutTracks) const
{
	return MakeConstArrayView<TSharedPtr<RewindDebugger::FRewindDebuggerTrack>>(reinterpret_cast<const TSharedPtr<RewindDebugger::FRewindDebuggerTrack>*>(Children.GetData()), Children.Num());
}

FUAFAssetInfoTrack::~FUAFAssetInfoTrack()
{
}

void FUAFAssetInfoTrack::Initialize()
{
	ExistenceRange = MakeShared<SEventTimelineView::FTimelineEventData>();
	ExistenceRange->EventWindows.Add({0, 0, GetDisplayNameInternal(), GetDisplayNameInternal(), FLinearColor(0.1f, 0.15f, 0.11f)});

	DetailsObject = TStrongObjectPtr(NewObject<UUAFAssetInfoDetailsObject>());
}

TSharedPtr<SWidget> FUAFAssetInfoTrack::GetDetailsViewInternal()
{
	TSharedPtr<IDetailsView> DetailsViewPtr = DetailsView.Pin();
	if (DetailsViewPtr)
	{
		return DetailsViewPtr;
	}

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsViewPtr = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
	DetailsView = DetailsViewPtr;

	DetailsViewPtr->SetObject(DetailsObject.Get());

	return DetailsViewPtr;
}

// One asset active on the scrubbed frame, and the traced property (on the instance that owns the asset)
// holding that asset type's debug struct. Two events for the same instance + property are the same asset,
// so AssetId is payload and takes no part in the comparison.
struct FTracedAssetProperty
{
	uint64 InstanceId = 0;
	uint32 NameId = 0;
	uint64 AssetId = 0;

	bool operator==(const FTracedAssetProperty& Other) const
	{
		return InstanceId == Other.InstanceId && NameId == Other.NameId;
	}
};

// Deserializes a traced struct value (as traced by UAF_TRACE_ANIM_VALUE) into a struct scope the detail
// rows can reference. Returns null for values that aren't structs, or whose type isn't loaded here.
static TSharedPtr<FStructOnScope> ReadTracedStructValue(const FAnimNodeValueData& ValueEvent, const IGameplayProvider& GameplayProvider)
{
	if (static_cast<EPropertyBagPropertyType>(ValueEvent.Type) == EPropertyBagPropertyType::Struct && ValueEvent.StructTypeId != 0)
	{
		const FClassInfo& StructInfo = GameplayProvider.GetClassInfo(ValueEvent.StructTypeId);
		if (UStruct* StructType = FindObject<UScriptStruct>(nullptr, StructInfo.PathName))
		{
			TSharedRef<FStructOnScope> Scope = MakeShared<FStructOnScope>(StructType);

			TArray<uint8> ValueArray(ValueEvent.Value.GetData(), ValueEvent.Value.Num());
			FMemoryReader ValueReader(ValueArray);
			FObjectAsTraceIdProxyArchiveReader StructReader(ValueReader, &GameplayProvider);
			StructType->SerializeBin(StructReader, Scope->GetStructMemory());
			
			return Scope;
		}
	}
	
	return nullptr;
}

void FUAFAssetInfoDetailsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	// Rows from the previously scrubbed frame are gone; their struct memory can go with them.
	StructScopes.Reset();

	TArray<TWeakObjectPtr<UObject>> CustomizedObjects;
	DetailBuilder.GetObjectsBeingCustomized(CustomizedObjects);
	if (CustomizedObjects.Num() != 1)
	{
		return;
	}

	const UUAFAssetInfoDetailsObject* DetailsObject = Cast<UUAFAssetInfoDetailsObject>(CustomizedObjects[0].Get());
	if (DetailsObject == nullptr || DetailsObject->GraphInstanceId == 0)
	{
		return;
	}

	const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
	const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger ? RewindDebugger->GetAnalysisSession() : nullptr;
	if (AnalysisSession == nullptr)
	{
		return;
	}

	const FUAFAnimNodeProvider* UAFAnimNodeProvider = AnalysisSession->ReadProvider<FUAFAnimNodeProvider>("UAFAnimNodeProvider");
	const IGameplayProvider* GameplayProvider = AnalysisSession->ReadProvider<IGameplayProvider>("GameplayProvider");
	const IAnimationProvider* AnimationProvider = AnalysisSession->ReadProvider<IAnimationProvider>("AnimationProvider");
	if (UAFAnimNodeProvider == nullptr || GameplayProvider == nullptr || AnimationProvider == nullptr)
	{
		return;
	}

	bool bFrameFound;
	TraceServices::FFrame MarkerFrame;
	{
		TraceServices::FAnalysisSessionReadScope SessionReadScope(*AnalysisSession);
		const TraceServices::IFrameProvider& FrameProvider = TraceServices::ReadFrameProvider(*AnalysisSession);
		bFrameFound = FrameProvider.GetFrameFromTime(TraceFrameType_Game, DetailsObject->CurrentTime, MarkerFrame);
	}

	if (!bFrameFound)
	{
		return;
	}

	const uint64 GraphInstanceId = static_cast<uint64>(DetailsObject->GraphInstanceId);

	TraceServices::FProviderReadScopeLock UAFProviderReadScope(*UAFAnimNodeProvider);
	const FAssetInfoTimelineData* AssetInfoData = UAFAnimNodeProvider->GetAssetInfoTimelineData(GraphInstanceId);
	const FAnimNodeValueTimelineData* ValueData = UAFAnimNodeProvider->GetAnimNodeValueTimelineData(GraphInstanceId);
	if (AssetInfoData == nullptr || ValueData == nullptr)
	{
		return;
	}

	TraceServices::FProviderReadScopeLock GameplayProviderReadScope(*GameplayProvider);
	TraceServices::FProviderReadScopeLock AnimationProviderReadScope(*AnimationProvider);

	// An asset info event doesn't carry the asset's debug data itself: it names a property traced on the
	// instance that owns the asset. Collect this frame's references first, so the traced values only need
	// one pass no matter how many assets are active.
	TArray<FTracedAssetProperty, TInlineAllocator<8>> AssetProperties;
	AssetInfoData->NodeUpdateTimeline.EnumerateEvents(MarkerFrame.StartTime, MarkerFrame.EndTime,
		[&AssetProperties](double InStartTime, double InEndTime, uint32 InDepth, const FAssetInfoData& Event)
		{
			AssetProperties.AddUnique({ Event.InstanceId, Event.NameId, Event.AssetId });
			return TraceServices::EEventEnumerate::Continue;
		});

	if (AssetProperties.IsEmpty())
	{
		return;
	}

	IDetailCategoryBuilder& AssetInfoCategory = DetailBuilder.EditCategory("AssetInfo", LOCTEXT("AssetInfoCategory", "Asset Info"));

	// Each referenced struct becomes a row of its own, so that its details customization draws it
	// (the sequence timeline widget, for FUAFSequenceTraceInfo).
	ValueData->NodeValueTimeline.EnumerateEvents(MarkerFrame.StartTime, MarkerFrame.EndTime,
		[this, &AssetProperties, &AssetInfoCategory, GameplayProvider, AnimationProvider](double InStartTime, double InEndTime, uint32 InDepth, const FAnimNodeValueData& ValueEvent)
		{
			const FTracedAssetProperty* AssetProperty = AssetProperties.FindByKey(FTracedAssetProperty{ ValueEvent.NodeId, ValueEvent.NameId });
			if (AssetProperty == nullptr)
			{
				return TraceServices::EEventEnumerate::Continue;
			}

			TSharedPtr<FStructOnScope> Scope = ReadTracedStructValue(ValueEvent, *GameplayProvider);
			if (!Scope.IsValid())
			{
				return TraceServices::EEventEnumerate::Continue;
			}

			// Retain the scope: AddExternalStructure references this memory, so it has to outlive this call.
			StructScopes.Add(Scope.ToSharedRef());

			if (IDetailPropertyRow* Row = AssetInfoCategory.AddExternalStructure(Scope))
			{
				// Name the row after the asset it belongs to, since several assets can share a property
				// name (two sequence players both trace "AnimSequence").
				const FObjectInfo* AssetObjectInfo = GameplayProvider->FindObjectInfo(AssetProperty->AssetId);
				Row->DisplayName(AssetObjectInfo
					? FText::FromString(AssetObjectInfo->Name)
					: FText::FromName(AnimationProvider->GetName(ValueEvent.NameId)));
			}

			return TraceServices::EEventEnumerate::Continue;
		});
}

bool FUAFAssetInfoTrack::UpdateInternal()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FUAFAssetInfoTrack::UpdateInternal);

	const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
	const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession();

	bool bChanged = false;

	if (const FUAFAnimNodeProvider* UAFAnimNodeProvider = AnalysisSession->ReadProvider<FUAFAnimNodeProvider>("UAFAnimNodeProvider"))
	{
		if (ObjectId)
		{
			// Sync one child curve track per unique asset active in the visible window. This runs
			// every frame (not just on scrub) so panning the view range adds/removes tracks correctly.
			TArray<uint64> UniqueAssetIds;
			const TRange<double>& TraceTimeRange = RewindDebugger->GetCurrentTraceRange();
			const double TraceStartTime = TraceTimeRange.GetLowerBoundValue();
			const double TraceEndTime = TraceTimeRange.GetUpperBoundValue();

			{
				TraceServices::FProviderReadScopeLock UAFProviderReadScope(*UAFAnimNodeProvider);
				if (const FAssetInfoTimelineData* AssetInfoData = UAFAnimNodeProvider->GetAssetInfoTimelineData(ObjectId))
				{
					AssetInfoData->NodeUpdateTimeline.EnumerateEvents(TraceStartTime, TraceEndTime,
						[&UniqueAssetIds, TraceStartTime, TraceEndTime](double InStartTime, double InEndTime, uint32 InDepth, const FAssetInfoData& Event)
						{
							if (Event.AssetId != 0 && InEndTime > TraceStartTime && InStartTime < TraceEndTime)
							{
								UniqueAssetIds.AddUnique(Event.AssetId);
							}
							return TraceServices::EEventEnumerate::Continue;
						});
				}
			}

			UniqueAssetIds.Sort();

			if (Children.Num() != UniqueAssetIds.Num())
			{
				bChanged = true;
			}

			Children.SetNum(UniqueAssetIds.Num());
			for (int32 Index = 0; Index < UniqueAssetIds.Num(); ++Index)
			{
				if (!Children[Index].IsValid() || Children[Index]->GetAssetId() != UniqueAssetIds[Index])
				{
					Children[Index] = MakeShared<FUAFAssetCurveTrack>(ObjectId, UniqueAssetIds[Index]);
					bChanged = true;
				}

				if (Children[Index]->Update())
				{
					bChanged = true;
				}
			}
		}

		// The Details View weak ptr is only valid while this track is selected and the panel is shown,
		// so skip the (relatively expensive) details rebuild entirely when it isn't visible.
		TSharedPtr<IDetailsView> DetailsViewPtr = DetailsView.Pin();
		const double CurrentScrubTime = RewindDebugger->CurrentTraceTime();
		if (ObjectId
			&& DetailsViewPtr
			&& PreviousScrubTime != CurrentScrubTime)
		{
			PreviousScrubTime = CurrentScrubTime;

			DetailsObject->GraphInstanceId = static_cast<int64>(ObjectId);
			DetailsObject->CurrentTime = CurrentScrubTime;

			// Rebuilds the rows from the traced data in FUAFAssetInfoDetailsCustomization.
			// todo: how to handle without recreating UI?
			DetailsViewPtr->RequestForceRefresh();
		}
	}

	return bChanged;
}

bool FUAFAssetInfoTrackCreator::HasDebugInfoInternal(const RewindDebugger::FObjectId& InObjectId) const
{
	const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
	if (const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession())
	{
		if (const FUAFAnimNodeProvider* UAFAnimNodeProvider = IRewindDebugger::Instance()->GetAnalysisSession()->ReadProvider<FUAFAnimNodeProvider>("UAFAnimNodeProvider"))
		{
			TraceServices::FProviderReadScopeLock ProviderReadScope(*UAFAnimNodeProvider);

			if (const FAssetInfoTimelineData* Data = UAFAnimNodeProvider->GetAssetInfoTimelineData(InObjectId.GetMainId()))
			{
				return Data->NodeUpdateTimeline.GetEventCount() != 0;
			}
		}
	}

	// We don't have any AnimOps
	return false;
}
}

#undef LOCTEXT_NAMESPACE
