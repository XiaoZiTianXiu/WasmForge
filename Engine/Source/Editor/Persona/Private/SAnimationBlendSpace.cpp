// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimationBlendSpace.h"
#include "BlendSpaceEditorUtils.h"

#include "Widgets/Notifications/SNotificationList.h"
#include "Editor.h"

#include "SlateOptMacros.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SButton.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "IContentBrowserSingleton.h"
#include "ContentBrowserModule.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "AnimPreviewInstance.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AimOffsetBlendSpace1D.h"
#include "BlendSpaceController.h"
#include "SAnimationBlendSpaceGridWidget.h"
#include "Animation/AnimSequenceHelpers.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMeshSocket.h"
#include "PersonaBlendSpaceAnalysis.h"

#define LOCTEXT_NAMESPACE "BlendSpaceEditor"

SBlendSpaceEditor::~SBlendSpaceEditor()
{
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(OnPropertyChangedHandleDelegateHandle);
}

void SBlendSpaceEditor::Construct(const FArguments& InArgs)
{
	BlendSpace = InArgs._BlendSpace;

	OnBlendSpaceBlendSampleAdded = InArgs._OnBlendSpaceBlendSampleAdded;
	OnBlendSpaceSampleDuplicated = InArgs._OnBlendSpaceSampleDuplicated;
	OnBlendSpaceSampleRemoved = InArgs._OnBlendSpaceSampleRemoved;
	OnBlendSpaceSampleReplaced = InArgs._OnBlendSpaceSampleReplaced;
	OnSetPreviewPosition = InArgs._OnSetPreviewPosition;

	bShouldSetPreviewPosition = false;

	SAnimEditorBase::Construct(SAnimEditorBase::FArguments()
		.DisplayAnimTimeline(false)
		.DisplayAnimScrubBar(InArgs._DisplayScrubBar)
		.DisplayAnimScrubBarEditing(false),
		PreviewScenePtr.Pin());

	NonScrollEditorPanels->AddSlot()
	[
		SNew(SVerticalBox)
		+SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SHorizontalBox)
				+SHorizontalBox::Slot()
				.FillWidth(1)
				.Padding(4.0f)
				[
					SNew(SHorizontalBox)
					+SHorizontalBox::Slot()
					.FillWidth(1)
					.Padding(2) 
					[
						SNew(SVerticalBox)
						// Grid area
						+SVerticalBox::Slot()
						.FillHeight(1)
						[
							SAssignNew(BlendSpaceGridWidget, SBlendSpaceGridWidget)
							.Cursor(EMouseCursor::Crosshairs)
							.BlendSpaceBase(BlendSpace)
							.NotifyHook(this)
							.Position(InArgs._PreviewPosition)
							.FilteredPosition(InArgs._PreviewFilteredPosition)
							.OnSampleMoved(this, &SBlendSpaceEditor::OnSampleMoved)
							.OnSampleRemoved(this, &SBlendSpaceEditor::OnSampleRemoved)
							.OnSampleAdded(this, &SBlendSpaceEditor::OnSampleAdded)
							.OnSampleDuplicated(this, &SBlendSpaceEditor::OnSampleDuplicated)
							.OnSampleReplaced(this, &SBlendSpaceEditor::OnSampleReplaced)
							.OnNavigateUp(InArgs._OnBlendSpaceNavigateUp)
							.OnNavigateDown(InArgs._OnBlendSpaceNavigateDown)
							.OnCanvasDoubleClicked(InArgs._OnBlendSpaceCanvasDoubleClicked)
							.OnSampleDoubleClicked(InArgs._OnBlendSpaceSampleDoubleClicked)
							.OnExtendSampleTooltip(InArgs._OnExtendSampleTooltip)
							.OnGetBlendSpaceSampleName(InArgs._OnGetBlendSpaceSampleName)
							.StatusBarName(InArgs._StatusBarName)
						]
					]
				]
			]
		]
	];

	OnPropertyChangedHandle = FCoreUObjectDelegates::FOnObjectPropertyChanged::FDelegate::CreateRaw(this, &SBlendSpaceEditor::OnPropertyChanged);
	OnPropertyChangedHandleDelegateHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.Add(OnPropertyChangedHandle);
	OnBlendSpaceModifiedHandle = BlendSpace->GetModifiedEvent().AddSP(this, &SBlendSpaceEditor::OnBlendSpaceModified);

	// Force a resampling of the data on construction - it should be fast, and ensures that the
	// runtime data are in sync with what is in the editor, so there's no surprises if the user
	// changes something. 
	ResampleData();
}

void SBlendSpaceEditor::Construct(const FArguments& InArgs, const TSharedRef<class IPersonaPreviewScene>& InPreviewScene)
{
	PreviewScenePtr = InPreviewScene;

	Construct(InArgs);
}

void SBlendSpaceEditor::OnSampleMoved(const int32 SampleIndex, const FVector& NewValue, bool bIsInteractive)
{
	const FVector TargetValue = BlendSpaceEditorUtils::GetSnappedSampleValue(*BlendSpace, NewValue);

	// Ignore unchanged positions and sample point overlaps
	if (BlendSpace->IsValidBlendSampleIndex(SampleIndex) && BlendSpace->GetBlendSample(SampleIndex).SampleValue != TargetValue && !BlendSpace->IsTooCloseToExistingSamplePoint(TargetValue, SampleIndex))
	{
		GetController()->MoveSample(SampleIndex, TargetValue);
	}
}

void SBlendSpaceEditor::OnSampleRemoved(const int32 SampleIndex)
{
	if (GetController()->RemoveSample(SampleIndex))
	{
		BlendSpaceGridWidget->InvalidateCachedData();
		BlendSpaceGridWidget->InvalidateState();

		OnBlendSpaceSampleRemoved.ExecuteIfBound(SampleIndex);
	}
}

//======================================================================================================================
int32 SBlendSpaceEditor::OnSampleAdded(const FBlendSample& Sample, bool bRunAnalysis)
{
	FBlendSample AdjustedSample = Sample;
	bool bAnalyzed[3] = { false, false, false };
	TOptional<FBlendParameter> AxesBeforeGrowth[3];

	// The axis growth and the add are one undo step
	UBlendSpaceController::FScopedBracket Bracket(*GetController(), LOCTEXT("AddSample", "Adding Blendspace Sample"));

	if (BlendSpace->IsAsset() && bRunAnalysis)
	{
		AdjustedSample.SampleValue = BlendSpaceAnalysis::CalculateSampleValue(*BlendSpace, *Sample.Animation, 1.0, Sample.SampleValue, bAnalyzed);

		// Analysis places a sample where its motion puts it; the axis grows to hold it, as UBlendSpace::ExpandRangeForSample did
		for (int32 Axis = 0; Axis < BlendSpace->GetNumAxes(); ++Axis)
		{
			const FBlendParameter& Parameter = BlendSpace->GetBlendParameter(Axis);
			const FBlendParameter Grown = BlendSpaceEditorUtils::GetParameterGrownToFit(Parameter, AdjustedSample.SampleValue[Axis]);
			if (bAnalyzed[Axis] && (Grown.Min != Parameter.Min || Grown.Max != Parameter.Max))
			{
				AxesBeforeGrowth[Axis] = Parameter;
				GetController()->SetAxisParameter(Axis, Grown);
			}
		}
	}

	AdjustedSample.SampleValue = BlendSpaceEditorUtils::GetSnappedSampleValue(*BlendSpace, AdjustedSample.SampleValue);

	const int32 NewSampleIndex = GetController()->AddSample(AdjustedSample);

	// A sample refused for another reason (a coinciding sample) leaves the axes as they were
	if (NewSampleIndex == INDEX_NONE)
	{
		for (int32 Axis = 0; Axis < UE_ARRAY_COUNT(AxesBeforeGrowth); ++Axis)
		{
			if (AxesBeforeGrowth[Axis].IsSet())
			{
				GetController()->SetAxisParameter(Axis, AxesBeforeGrowth[Axis].GetValue());
			}
		}
	}
	else
	{
		BlendSpaceGridWidget->InvalidateCachedData();
		BlendSpaceGridWidget->InvalidateState();

		if (OnBlendSpaceBlendSampleAdded.IsBound())
		{
			OnBlendSpaceBlendSampleAdded.Execute(AdjustedSample, bRunAnalysis);
		}
	}

	return NewSampleIndex;
}

void SBlendSpaceEditor::OnSampleDuplicated(const int32 SampleIndex, const FVector& NewValue, bool bRunAnalysis)
{
	FVector AdjustedValue = NewValue;
	if (BlendSpace->IsAsset() && bRunAnalysis)
	{
		bool bAnalyzed[3] = { false, false, false };
		const FBlendSample& Source = BlendSpace->GetBlendSample(SampleIndex);
		if (Source.Animation)
		{
			AdjustedValue = BlendSpaceAnalysis::CalculateSampleValue(*BlendSpace, *Source.Animation, 1.0, NewValue, bAnalyzed);
		}
	}

	AdjustedValue = BlendSpaceEditorUtils::GetSnappedSampleValue(*BlendSpace, AdjustedValue);

	const int32 NewSampleIndex = GetController()->DuplicateSample(SampleIndex, AdjustedValue);
	if (NewSampleIndex != INDEX_NONE)
	{
		BlendSpaceGridWidget->InvalidateCachedData();
		BlendSpaceGridWidget->InvalidateState();

		if (OnBlendSpaceBlendSampleAdded.IsBound())
		{
			OnBlendSpaceBlendSampleAdded.Execute(BlendSpace->GetBlendSample(NewSampleIndex), bRunAnalysis);
		}
	}
}

void SBlendSpaceEditor::OnSampleReplaced(int32 InSampleIndex, UAnimSequence* Animation)
{
	if (GetController()->ReplaceSampleAnimation(InSampleIndex, Animation))
	{
		OnBlendSpaceSampleReplaced.ExecuteIfBound(InSampleIndex, Animation);
	}
}

UBlendSpaceController* SBlendSpaceEditor::GetController() const
{
	UBlendSpaceController* Controller = UBlendSpaceController::Get(BlendSpace);
	checkf(Controller != nullptr, TEXT("Unable to retrieve valid controller for Blendspace"));
	return Controller;
}

void SBlendSpaceEditor::PostUndoRedo()
{
	// Validate and resample blend space data
	BlendSpace->ValidateSampleData();
	ResampleData();

	// Invalidate widget data
	BlendSpaceGridWidget->InvalidateCachedData();

	// Invalidate sample indices used for UI info
	BlendSpaceGridWidget->InvalidateState();

	// Set flag which will update the preview value in the next tick (this due the recreation of data after Undo)
	bShouldSetPreviewPosition = true;
}

TSharedPtr<class IPersonaPreviewScene> SBlendSpaceEditor::GetPreviewScene() const
{
	return PreviewScenePtr.Pin();
}

void SBlendSpaceEditor::UpdatePreviewParameter() const
{
	if(GetPreviewScene().IsValid())
	{
		class UDebugSkelMeshComponent* Component = GetPreviewScene()->GetPreviewMeshComponent();

		if (Component != nullptr && Component->IsPreviewOn())
		{
			if (Component->PreviewInstance->GetCurrentAsset() == BlendSpace)
			{
				const FVector PreviewPosition = BlendSpaceGridWidget->GetPreviewPosition();
				Component->PreviewInstance->SetBlendSpacePosition(PreviewPosition);
				GetPreviewScene()->InvalidateViews();
			}
		}
	}
	else if(OnSetPreviewPosition.IsBound())
	{
		const FVector PreviewPosition = BlendSpaceGridWidget->GetPreviewPosition();
		OnSetPreviewPosition.Execute(PreviewPosition);
	}
}

void SBlendSpaceEditor::UpdateFromBlendSpaceState() const
{
	if (GetPreviewScene().IsValid())
	{
		class UDebugSkelMeshComponent* Component = GetPreviewScene()->GetPreviewMeshComponent();

		if (Component != nullptr && Component->IsPreviewOn())
		{
			if (Component->PreviewInstance->GetCurrentAsset() == BlendSpace)
			{
				FVector FilteredPosition;
				FVector Position;
				Component->PreviewInstance->GetBlendSpaceState(Position, FilteredPosition);
				BlendSpaceGridWidget->SetPreviewingState(Position, FilteredPosition);
			}
		}
	}
}

void SBlendSpaceEditor::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	// Update the preview as long as its enabled
	if (BlendSpaceGridWidget->IsPreviewing() || bShouldSetPreviewPosition)
	{
		UpdatePreviewParameter();
		bShouldSetPreviewPosition = false;
	}

	UpdateFromBlendSpaceState();
}

void SBlendSpaceEditor::OnPropertyChanged(UObject* ObjectBeingModified, FPropertyChangedEvent& PropertyChangedEvent)
{
	if (ObjectBeingModified == BlendSpace)
	{
		RefreshGrid();
	}
}

void SBlendSpaceEditor::OnBlendSpaceModified(UBlendSpace* InBlendSpace, const EBlendSpaceNotifyType NotifyType, const FBlendSpaceNotifyPayload& Payload)
{
	if (NotifyType == EBlendSpaceNotifyType::SampleRemoved)
	{
		BlendSpaceGridWidget->InvalidateState();
	}

	if (!InBlendSpace->IsModifiedBracketOpen())
	{
		RefreshGrid();
	}
}

void SBlendSpaceEditor::RefreshGrid()
{
	BlendSpaceGridWidget->InvalidateCachedData();
	BlendSpaceGridWidget->ClearStaleSampleIndices();
}

void SBlendSpaceEditor::NotifyPreChange(FProperty* PropertyAboutToChange)
{
	if (BlendSpace)
	{
		BlendSpace->Modify();
	}	
}

void SBlendSpaceEditor::NotifyPostChange(const FPropertyChangedEvent& PropertyChangedEvent, FProperty* PropertyThatChanged)
{
	if (BlendSpace)
	{
		BlendSpace->ValidateSampleData();
		ResampleData();
		BlendSpace->MarkPackageDirty();
	}
}

void SBlendSpaceEditor::ResampleData()
{
	if (BlendSpace)
	{
		BlendSpace->ResampleData();
	}
}

#undef LOCTEXT_NAMESPACE
