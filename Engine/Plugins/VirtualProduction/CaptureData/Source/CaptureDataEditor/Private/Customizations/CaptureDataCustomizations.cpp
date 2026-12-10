// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customizations/CaptureDataCustomizations.h"
#include "CaptureData.h"
#include "ImgMediaSource.h"
#include "FrameRangeArrayBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailGroup.h"
#include "IPropertyUtilities.h"
#include "ScopedTransaction.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SFrameRatePicker.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"

#define LOCTEXT_NAMESPACE "FootageCaptureDataCustomization"

TSharedRef<IDetailCustomization> FFootageCaptureDataCustomization::MakeInstance()
{
	return MakeShared<FFootageCaptureDataCustomization>();
}

void FFootageCaptureDataCustomization::CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder)
{
	UFootageCaptureData* FootageCaptureData = nullptr;

	if (!InDetailBuilder.GetSelectedObjects().IsEmpty())
	{
		FootageCaptureData = Cast<UFootageCaptureData>(InDetailBuilder.GetSelectedObjects()[0].Get());
	}

	if (!FootageCaptureData || !IsValid(FootageCaptureData))
	{
		return;
	}

	// Added before the sequence properties so the banner sits at the top of the Capture category,
	// above the arrays it warns about - and outside the collapsible Frame Rates section, so a
	// persisted collapse of that section (the collapse is saved per asset class, not per asset)
	// cannot hide the warning.
	AddSuspiciousFrameRateBanner(InDetailBuilder, FootageCaptureData);

	const TSharedRef<IPropertyHandle> ImageSequencesProperty = InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UFootageCaptureData, ImageSequences));
	const TSharedRef<IPropertyHandle> DepthSequencesProperty = InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UFootageCaptureData, DepthSequences));
	InDetailBuilder.AddPropertyToCategory(ImageSequencesProperty);
	InDetailBuilder.AddPropertyToCategory(DepthSequencesProperty);
	InDetailBuilder.AddPropertyToCategory(InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UFootageCaptureData, AudioTracks)));
	InDetailBuilder.AddPropertyToCategory(InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UFootageCaptureData, CameraCalibrations)));

	// The Frame Rates section is built from the current image/depth sequence counts, so adding or
	// removing a sequence must rebuild the panel - otherwise a new sequence's row (or the whole
	// section, when it was previously empty and hidden) does not appear until the asset is
	// reopened. Refresh on any element-count change. The utilities are captured weakly so the
	// delegate, held by the array handle, cannot keep the details view alive.
	const TWeakPtr<IPropertyUtilities> WeakUtilities = InDetailBuilder.GetPropertyUtilities();
	const FSimpleDelegate RefreshOnSequenceCountChanged = FSimpleDelegate::CreateLambda([WeakUtilities]()
	{
		if (const TSharedPtr<IPropertyUtilities> Utilities = WeakUtilities.Pin())
		{
			Utilities->ForceRefresh();
		}
	});

	if (const TSharedPtr<IPropertyHandleArray> ImageSequencesArray = ImageSequencesProperty->AsArray())
	{
		ImageSequencesArray->SetOnNumElementsChanged(RefreshOnSequenceCountChanged);
	}
	if (const TSharedPtr<IPropertyHandleArray> DepthSequencesArray = DepthSequencesProperty->AsArray())
	{
		DepthSequencesArray->SetOnNumElementsChanged(RefreshOnSequenceCountChanged);
	}

	CustomizeMetadata(InDetailBuilder);

	TSharedRef<IPropertyHandle> CaptureExcludedFramesProperty = InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UFootageCaptureData, CaptureExcludedFrames));
	IDetailCategoryBuilder& CaptureExcludedFramesCategory = InDetailBuilder.EditCategory(CaptureExcludedFramesProperty->GetDefaultCategoryName());
	CaptureExcludedFramesCategory.AddCustomBuilder(MakeShareable(new FFrameRangeArrayBuilder(CaptureExcludedFramesProperty, FootageCaptureData->CaptureExcludedFrames)), false);

	CustomizeFrameRates(InDetailBuilder, FootageCaptureData);
}

void FFootageCaptureDataCustomization::CustomizeMetadata(IDetailLayoutBuilder& InDetailBuilder)
{
	TSharedRef<IPropertyHandle> MetadataHandle = InDetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UFootageCaptureData, Metadata));

	// Suppress the struct's default row; it is rebuilt below as a group. Without this the
	// default layout still emits a (now childless) Metadata row alongside the group.
	InDetailBuilder.HideProperty(MetadataHandle);

	// The struct's default row is replaced with an equivalent group so the display-only FrameRate
	// mirror can be omitted while its siblings stay editable. FrameRate is not the authoritative
	// rate - the solve reads each sequence's FrameRateOverride, and the per-sequence "Frame Rate"
	// section is the real control - so a second "Frame Rate" field here only duplicates it and
	// invites a desyncing edit. Omitted from the panel; still present on the struct and settable
	// from BP/Python, where the property is written directly rather than through this customization.
	IDetailCategoryBuilder& MetadataCategory = InDetailBuilder.EditCategory(MetadataHandle->GetDefaultCategoryName());
	IDetailGroup& MetadataGroup = MetadataCategory.AddGroup(TEXT("Metadata"), MetadataHandle->GetPropertyDisplayName());

	uint32 NumChildren = 0;
	MetadataHandle->GetNumChildren(NumChildren);

	for (uint32 ChildIndex = 0; ChildIndex < NumChildren; ++ChildIndex)
	{
		TSharedPtr<IPropertyHandle> ChildHandle = MetadataHandle->GetChildHandle(ChildIndex);
		if (!ChildHandle.IsValid() || ChildHandle->GetProperty() == nullptr)
		{
			continue;
		}

		// Skip the redundant display-only frame-rate mirror (see comment above).
		if (ChildHandle->GetProperty()->GetFName() == GET_MEMBER_NAME_CHECKED(FFootageCaptureMetadata, FrameRate))
		{
			continue;
		}

		MetadataGroup.AddPropertyRow(ChildHandle.ToSharedRef());
	}
}

void FFootageCaptureDataCustomization::AddSuspiciousFrameRateBanner(IDetailLayoutBuilder& InDetailBuilder, UFootageCaptureData* InFootageCaptureData)
{
	const TWeakObjectPtr<UFootageCaptureData> WeakData = InFootageCaptureData;

	// The banner shares the Capture category with the sequence arrays rather than getting its own
	// section: the category is always present and the row's live visibility collapses cleanly when
	// no rate is suspicious, leaving no empty header. Unlike the Performance-editor banner there is
	// no button - the fix is in this same panel (the Frame Rates section below), so the text points
	// there instead of navigating away.
	IDetailCategoryBuilder& CaptureCategory = InDetailBuilder.EditCategory(TEXT("Capture"));

	CaptureCategory.AddCustomRow(LOCTEXT("SuspiciousFrameRateBannerFilter", "Frame Rate Warning"))
		.Visibility(TAttribute<EVisibility>::CreateLambda([WeakData]()
		{
			const TStrongObjectPtr<UFootageCaptureData> Data = WeakData.Pin();
			return Data.IsValid() && Data->HasSuspiciousFrameRate() ? EVisibility::Visible : EVisibility::Collapsed;
		}))
		.WholeRowContent()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("ToolPanel.GroupBorder"))
			.Padding(8.0f)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Image(FAppStyle::Get().GetBrush("Icons.Warning"))
					.ColorAndOpacity(FSlateColor(FStyleColors::Warning))
					.DesiredSizeOverride(FVector2D(16.0, 16.0))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				.Padding(8.0f, 0.0f)
				[
					SNew(STextBlock)
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.AutoWrapText(true)
					.Text(LOCTEXT("SuspiciousFrameRateBannerText", "This Capture Data has a sequence with an implausible frame rate. Until it's corrected, anything that uses this footage - including Performance processing - will be wrong. Set the correct rate in the Frame Rates section below."))
				]
			]
		];
}

void FFootageCaptureDataCustomization::CustomizeFrameRates(IDetailLayoutBuilder& InDetailBuilder, UFootageCaptureData* InFootageCaptureData)
{
	if (!IsValid(InFootageCaptureData))
	{
		return;
	}

	IDetailCategoryBuilder& FrameRateCategory = InDetailBuilder.EditCategory(TEXT("Frame Rates"), LOCTEXT("FrameRatesCategory", "Frame Rates"));

	const TWeakObjectPtr<UFootageCaptureData> WeakData = InFootageCaptureData;

	// Footage has few sequences (one color, maybe a depth sequence, or a stereo pair), so every
	// sequence is shown at the top level rather than tucking trusted ones under Advanced. A
	// sequence's prominence is driven purely by color, evaluated live so an in-panel edit that
	// makes a rate suspicious (or corrects one) recolors the row immediately - placement never
	// changes, so there is no build-time-vs-runtime inconsistency and no panel rebuild needed.
	auto IsSequenceSuspicious = [WeakData](int32 InView, bool bInIsDepth) -> bool
	{
		const TStrongObjectPtr<UFootageCaptureData> Data = WeakData.Pin();

		if (Data.IsValid())
		{
			return bInIsDepth ? Data->IsDepthSequenceFrameRateSuspicious(InView)
							  : Data->IsImageSequenceFrameRateSuspicious(InView);
		}
		return false;
	};

	// The rate shown in a row is the sequence's own override, read straight from the sequence -
	// the suspicion predicate above only reports a bool, so the displayed value comes from here.
	auto GetSequenceRate = [WeakData](int32 InView, bool bInIsDepth) -> FFrameRate
	{
		const TStrongObjectPtr<UFootageCaptureData> Data = WeakData.Pin();

		if (Data.IsValid())
		{
			const TArray<TObjectPtr<UImgMediaSource>>& Sequences = bInIsDepth ? Data->DepthSequences : Data->ImageSequences;
			if (Sequences.IsValidIndex(InView) && IsValid(Sequences[InView]))
			{
				return Sequences[InView]->FrameRateOverride;
			}
		}
		return FFrameRate();
	};

	// The visible row label is just modality and index ("Image 1" / "Depth 1"). The index lines up
	// with the array's Index [N] in the Image/Depth Sequences section above, which shows the asset
	// name - so the asset name is kept out of the visible row rather than duplicating it there.
	auto MakeSequenceLabel = [](int32 InView, bool bInIsDepth) -> FText
	{
		return FText::Format(
			bInIsDepth ? LOCTEXT("DepthSequenceRowLabel", "Depth {0}") : LOCTEXT("ImageSequenceRowLabel", "Image {0}"),
			FText::AsNumber(InView));
	};

	// The label plus the sequence's asset name, resolved live so swapping the asset in a slot updates
	// it without a panel rebuild; falls back to the bare label when the slot is empty or unnamed.
	// Used for the tooltip and the row's search text - so a sequence can still be identified by name
	// on hover (e.g. when the Capture section is collapsed), or found by typing its name into the
	// details Search - without putting the name in the visible row.
	auto MakeSequenceIdentity = [WeakData, MakeSequenceLabel](int32 InView, bool bInIsDepth) -> FText
	{
		const FText Label = MakeSequenceLabel(InView, bInIsDepth);
		const TStrongObjectPtr<UFootageCaptureData> Data = WeakData.Pin();

		if (Data.IsValid())
		{
			const TArray<TObjectPtr<UImgMediaSource>>& Sequences = bInIsDepth ? Data->DepthSequences : Data->ImageSequences;
			if (Sequences.IsValidIndex(InView) && IsValid(Sequences[InView]))
			{
				return FText::Format(
					LOCTEXT("SequenceRowIdentityWithAsset", "{0} ({1})"),
					Label,
					FText::FromString(Sequences[InView]->GetName()));
			}
		}

		return Label;
	};

	auto AddSequenceRow = [&FrameRateCategory, WeakData, IsSequenceSuspicious, GetSequenceRate, MakeSequenceLabel, MakeSequenceIdentity](int32 InView, bool bInIsDepth)
	{
		FDetailWidgetRow& Row = FrameRateCategory.AddCustomRow(MakeSequenceIdentity(InView, bInIsDepth));

		Row.NameContent()
		[
			SNew(STextBlock)
			.Font(IDetailLayoutBuilder::GetDetailFont())
			// Ellipsize when the name column is squeezed, matching the built-in property rows; the
			// full identity (including the asset name) is on the tooltip.
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			.Text_Lambda([MakeSequenceLabel, InView, bInIsDepth]() -> FText
			{
				return MakeSequenceLabel(InView, bInIsDepth);
			})
			.ColorAndOpacity_Lambda([IsSequenceSuspicious, InView, bInIsDepth]() -> FSlateColor
			{
				return IsSequenceSuspicious(InView, bInIsDepth) ? FSlateColor(FStyleColors::Warning) : FSlateColor::UseForeground();
			})
			.ToolTipText_Lambda([MakeSequenceIdentity, IsSequenceSuspicious, InView, bInIsDepth]() -> FText
			{
				const FText Identity = MakeSequenceIdentity(InView, bInIsDepth);
				if (IsSequenceSuspicious(InView, bInIsDepth))
				{
					return FText::Format(
						LOCTEXT("SuspiciousSequenceNameTooltip", "{0}\n\n{1}"),
						Identity,
						LOCTEXT("SuspiciousSequenceTooltip", "This sequence's frame rate looks implausible and may be a variable-frame-rate timescale mistaken for the frame rate. Set the correct rate here."));
				}
				return Identity;
			})
		];

		Row.ValueContent()
		.MinDesiredWidth(150.0f)
		[
			SNew(SHorizontalBox)

			// The frame rate itself is where the eye lands, so the suspicion is signaled on
			// the value: the number renders in the warning color and a warning icon (carrying
			// the explanation) appears beside it. Both are driven live off the same predicate.
			// SFrameRatePicker (the engine-standard FFrameRate editor) presents the common
			// rates as a dropdown with a Custom free-form field, so the usual correction is a
			// pick rather than a typed rate; arbitrary rates remain enterable under Custom.
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SFrameRatePicker)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Value_Lambda([GetSequenceRate, InView, bInIsDepth]() -> FFrameRate
				{
					return GetSequenceRate(InView, bInIsDepth);
				})
				.ForegroundColor_Lambda([IsSequenceSuspicious, InView, bInIsDepth]() -> FSlateColor
				{
					return IsSequenceSuspicious(InView, bInIsDepth) ? FSlateColor(FStyleColors::Warning) : FSlateColor::UseForeground();
				})
				.OnValueChanged_Lambda([WeakData, InView, bInIsDepth](FFrameRate InNewRate)
				{
					const TStrongObjectPtr<UFootageCaptureData> Data = WeakData.Pin();

					if (Data.IsValid())
					{
						// Open a transaction so the edit is undoable and, for the primary
						// sequence, the sequence rate and the mirrored Metadata rate revert
						// together as one action. The setter only calls Modify(); the scope
						// is opened here so a scripted caller can choose its own instead.
						FScopedTransaction Transaction(LOCTEXT("SetSequenceFrameRateTransaction", "Set Sequence Frame Rate"));

						if (bInIsDepth)
						{
							Data->SetDepthSequenceFrameRate(InView, InNewRate);
						}
						else
						{
							Data->SetImageSequenceFrameRate(InView, InNewRate);
						}
					}
				})
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SImage)
				.Image(FAppStyle::Get().GetBrush("Icons.Warning"))
				.ColorAndOpacity(FSlateColor(FStyleColors::Warning))
				.DesiredSizeOverride(FVector2D(16.0, 16.0))
				.Visibility_Lambda([IsSequenceSuspicious, InView, bInIsDepth]() -> EVisibility
				{
					return IsSequenceSuspicious(InView, bInIsDepth) ? EVisibility::Visible : EVisibility::Collapsed;
				})
				.ToolTipText(LOCTEXT("SuspiciousSequenceTooltip", "This sequence's frame rate looks implausible and may be a variable-frame-rate timescale mistaken for the frame rate. Set the correct rate here."))
			]
		];
	};

	for (int32 View = 0; View < InFootageCaptureData->ImageSequences.Num(); ++View)
	{
		AddSequenceRow(View, /* bIsDepth */ false);
	}

	for (int32 View = 0; View < InFootageCaptureData->DepthSequences.Num(); ++View)
	{
		AddSequenceRow(View, /* bIsDepth */ true);
	}
}

#undef LOCTEXT_NAMESPACE
