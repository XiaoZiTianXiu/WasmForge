// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeRenderTargetResolutionCustomization.h"

#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "Input/Reply.h"
#include "Layout/Margin.h"
#include "Math/UnrealMathUtility.h"
#include "PropertyHandle.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateColor.h"
#include "Templates/UnrealTemplate.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "CompositeResolutionCustomization"

TArray<TSharedPtr<FResolutionTypeCustomization::FNamedResolution>> FResolutionTypeCustomization::NamedResolutions =
{
	MakeShared<FNamedResolution>(LOCTEXT("240pResolutionName", "240p (QVGA) - 320x240"), FIntPoint(320, 240), LOCTEXT("Resolution240pToolTip", "Quarter video graphics array")),
	MakeShared<FNamedResolution>(LOCTEXT("360pResolutionName", "360p (nHD) - 640x360"), FIntPoint(640, 360), LOCTEXT("Resolution360pToolTip", "One ninth of a Full HD frame")),
	MakeShared<FNamedResolution>(LOCTEXT("480pResolutionName", "480p (VGA) - 640x480"), FIntPoint(640, 480), LOCTEXT("Resolution480pToolTip", "Video graphics array; the common webcam resolution")),
	MakeShared<FNamedResolution>(LOCTEXT("480pNTSCResolutionName", "480p (NTSC) - 720x480"), FIntPoint(720, 480), LOCTEXT("Resolution480pNTSCToolTip", "NTSC standard definition")),
	MakeShared<FNamedResolution>(LOCTEXT("576pPALResolutionName", "576p (PAL) - 720x576"), FIntPoint(720, 576), LOCTEXT("Resolution576pPALToolTip", "PAL standard definition")),
	MakeShared<FNamedResolution>(LOCTEXT("600pResolutionName", "600p (SVGA) - 800x600"), FIntPoint(800, 600), LOCTEXT("Resolution600pToolTip", "Super video graphics array")),
	MakeShared<FNamedResolution>(LOCTEXT("540pResolutionName", "540p (qHD) - 960x540"), FIntPoint(960, 540), LOCTEXT("Resolution540pToolTip", "Quarter High Definition")),
	MakeShared<FNamedResolution>(LOCTEXT("720pResolutionName", "720p (HD) - 1280x720"), FIntPoint(1280, 720), LOCTEXT("Resolution720pToolTip", "High Definition")),
	MakeShared<FNamedResolution>(LOCTEXT("1080pResolutionName", "1080p (FHD) - 1920x1080"), FIntPoint(1920, 1080), LOCTEXT("Resolution1080pToolTip", "Full high definition")),
	MakeShared<FNamedResolution>(LOCTEXT("1440pResolutionName", "1440p (QHD) - 2560x1440"), FIntPoint(2560, 1440), LOCTEXT("Resolution1440pToolTip", "Quad high definition")),
	MakeShared<FNamedResolution>(LOCTEXT("2160pResolutionName", "2160p (4K UHD) - 3840x2160"), FIntPoint(3840, 2160), LOCTEXT("Resolution2160pToolTip", "Ultra high definition (4k)")),
	MakeShared<FNamedResolution>(LOCTEXT("CustomResolutionName", "Custom"), FIntPoint::ZeroValue, FText::GetEmpty())
};

FResolutionTypeCustomization::FNamedResolutionPtr FResolutionTypeCustomization::FindNamedResolution(const FIntPoint& InResolution)
{
	const int32 Index = NamedResolutions.IndexOfByPredicate([&InResolution](const FNamedResolutionPtr& NamedResolution)
	{
		return NamedResolution->Resolution == InResolution;
	});

	// No preset matches, so fall through to the trailing "Custom" entry.
	return (Index != INDEX_NONE) ? NamedResolutions[Index] : NamedResolutions.Last();
}

void FResolutionTypeCustomization::SyncComboBoxToPropertyValue()
{
	FIntPoint Resolution = FIntPoint::ZeroValue;
	if (XPropertyHandle->GetValue(Resolution.X) != FPropertyAccess::Success ||
		YPropertyHandle->GetValue(Resolution.Y) != FPropertyAccess::Success)
	{
		return;
	}

	// Guarded so the X/Y change handlers don't race this back to "Custom" as the value lands.
	TGuardValue<bool> SettingNamedResolution(bSettingNamedResolution, true);
	ResolutionComboBox->SetSelectedItem(FindNamedResolution(Resolution));
	if (LockedAspectRatio.IsSet() && Resolution.Y > 0)
	{
		LockedAspectRatio = static_cast<double>(Resolution.X) / Resolution.Y;
	}
}

void FResolutionTypeCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> InPropertyHandle,
	FDetailWidgetRow& InHeaderRow,
	IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	PropertyHandle = InPropertyHandle;

	XPropertyHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FIntPoint, X));
	YPropertyHandle = InPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FIntPoint, Y));

	FIntPoint InitialResolution = FIntPoint::ZeroValue;
	XPropertyHandle->GetValue(InitialResolution.X);
	YPropertyHandle->GetValue(InitialResolution.Y);

	InHeaderRow
	.NameContent()
	[
		PropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	[
		SAssignNew(ResolutionComboBox, SComboBox<FNamedResolutionPtr>)
		.OptionsSource(&NamedResolutions)
		.OnGenerateWidget_Lambda([](FNamedResolutionPtr InItem)
		{
			return SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.Text(InItem->Name)
				.ToolTipText(InItem->ToolTip);
		})
		.OnSelectionChanged(this, &FResolutionTypeCustomization::SetResolution)
		.InitiallySelectedItem(FindNamedResolution(InitialResolution))
		[
			SNew(STextBlock)
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.Text(this, &FResolutionTypeCustomization::GetResolutionText)
		]
	];

	// Each property has its own default. Delegate reset to its handle, then resync the picker.
	InHeaderRow.OverrideResetToDefault(FResetToDefaultOverride::Create(
		FIsResetToDefaultVisible::CreateLambda([](TSharedPtr<IPropertyHandle> InPropertyHandle)
		{
			return InPropertyHandle->DiffersFromDefault();
		}), FResetToDefaultHandler::CreateLambda([this](TSharedPtr<IPropertyHandle> InPropertyHandle)
		{
			// Reset both components atomically with respect to the aspect-lock callbacks.
			TGuardValue<bool> SettingNamedResolution(bSettingNamedResolution, true);
			InPropertyHandle->ResetToDefault();
			SyncComboBoxToPropertyValue();
		})));
}

void FResolutionTypeCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> InPropertyHandle,
	IDetailChildrenBuilder& InChildBuilder,
	IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	InChildBuilder.AddCustomRow(InPropertyHandle->GetPropertyDisplayName())
	.NameContent()
	[
		XPropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	[
		XPropertyHandle->CreatePropertyValueWidget()
	]
	.ExtensionContent()
	[
		SNew(SButton)
		.OnClicked_Lambda([this]()
		{
			if (LockedAspectRatio.IsSet())
			{
				LockedAspectRatio.Reset();
			}
			else
			{
				double AspectRatio;
				if (GetAspectRatio(AspectRatio))
				{
					LockedAspectRatio = AspectRatio;
				}
			}

			return FReply::Handled();
		})
		.ContentPadding(FMargin(0, 0, 4, 0))
		.ButtonStyle(FAppStyle::Get(), "NoBorder")
		[
			SNew(SImage)
			.ColorAndOpacity(FSlateColor::UseForeground())
			.Image_Lambda([this]
			{
				return LockedAspectRatio.IsSet() ? FAppStyle::GetBrush(TEXT("Icons.Link")) : FAppStyle::GetBrush(TEXT("Icons.Unlink"));
			})
			.ToolTipText_Lambda([this]
			{
				return LockedAspectRatio.IsSet() ?
				FText::Format(LOCTEXT("LockedAspectRatioTooltipFormat", "Click to unlock Aspect Ratio ({0})"), FText::AsNumber(LockedAspectRatio.GetValue())) :
				LOCTEXT("UnlockedAspectRatioTooltip", "Click to lock the Aspect Ratio");
			})
		]
	];

	InChildBuilder.AddCustomRow(InPropertyHandle->GetPropertyDisplayName())
	.NameContent()
	[
		YPropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	[
		YPropertyHandle->CreatePropertyValueWidget()
	];

	XPropertyHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateLambda([this]
	{
		if (!bSettingNamedResolution)
		{
			ResolutionComboBox->SetSelectedItem(NamedResolutions.Last());
		}

		if (!bSettingNamedResolution && LockedAspectRatio.IsSet())
		{
			const double AspectRatio = LockedAspectRatio.GetValue();

			if (AspectRatio > UE_SMALL_NUMBER)
			{
				SetDimensionFromAspectRatio(XPropertyHandle, YPropertyHandle, 1.0 / AspectRatio);
			}
		}
	}));

	YPropertyHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateLambda([this]
	{
		if (!bSettingNamedResolution)
		{
			ResolutionComboBox->SetSelectedItem(NamedResolutions.Last());
		}

		if (!bSettingNamedResolution && LockedAspectRatio.IsSet())
		{
			SetDimensionFromAspectRatio(YPropertyHandle, XPropertyHandle, LockedAspectRatio.GetValue());
		}
	}));
}

FText FResolutionTypeCustomization::GetResolutionText() const
{
	FIntPoint Resolution;
	FPropertyAccess::Result XResult = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FIntPoint, X))->GetValue(Resolution.X);
	FPropertyAccess::Result YResult = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FIntPoint, Y))->GetValue(Resolution.Y);

	if (XResult == FPropertyAccess::Fail || YResult == FPropertyAccess::Fail)
	{
		return FText::GetEmpty();
	}

	if (XResult == FPropertyAccess::MultipleValues || YResult == FPropertyAccess::MultipleValues)
	{
		return LOCTEXT("MultipleValues", "Multiple Values");
	}

	FNamedResolutionPtr SelectedResolution = ResolutionComboBox->GetSelectedItem();
	if (SelectedResolution->Resolution != FIntPoint::ZeroValue)
	{
		return SelectedResolution->Name;
	}

	FNumberFormattingOptions FormattingOptions;
	FormattingOptions.UseGrouping = false;
	return FText::Format(LOCTEXT("CustomResolutionTextFormat", "Custom - {0}x{1}"),
		FText::AsNumber(Resolution.X, &FormattingOptions),
		FText::AsNumber(Resolution.Y, &FormattingOptions));
}

void FResolutionTypeCustomization::SetResolution(FNamedResolutionPtr InNamedResolution, ESelectInfo::Type SelectInfo)
{
	if (InNamedResolution->Resolution != FIntPoint::ZeroValue)
	{
		TGuardValue<bool> SettingNamedResolution(bSettingNamedResolution, true);
		PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FIntPoint, X))->SetValue(InNamedResolution->Resolution.X);
		PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FIntPoint, Y))->SetValue(InNamedResolution->Resolution.Y);
		// Explicitly choosing a preset establishes a new aspect, rather than letting the old
		// lock rewrite either component and leave a misleading preset label.
		if (LockedAspectRatio.IsSet())
		{
			double AspectRatio;
			if (GetAspectRatio(AspectRatio))
			{
				LockedAspectRatio = AspectRatio;
			}
		}
	}
}

bool FResolutionTypeCustomization::GetAspectRatio(double& OutAspectRatio) const
{
	int32 X = 0;
	int32 Y = 0;

	if (XPropertyHandle->GetValue(X) != FPropertyAccess::Success)
	{
		return false;
	}

	if (YPropertyHandle->GetValue(Y) != FPropertyAccess::Success)
	{
		return false;
	}

	if (Y == 0)
	{
		return false;
	}

	OutAspectRatio = static_cast<double>(X) / static_cast<double>(Y);
	return true;
}

void FResolutionTypeCustomization::SetDimensionFromAspectRatio(
	const TSharedPtr<IPropertyHandle>& SrcDimHandle,
	const TSharedPtr<IPropertyHandle>& DestDimHandle,
	double AspectRatio)
{
	if (bAspectRatioRecursionGuard)
	{
		return;
	}

	TGuardValue<bool> RecursionGuard(bAspectRatioRecursionGuard, true);

	int32 SrcDim;
	if (SrcDimHandle->GetValue(SrcDim) != FPropertyAccess::Success)
	{
		return;
	}

	const double ScaledSrcDim = SrcDim * AspectRatio;

	// Round to the nearest even number
	const int32 DestDim = FMath::RoundToInt(ScaledSrcDim / 2.0) * 2;

	DestDimHandle->SetValue(DestDim);
}

#undef LOCTEXT_NAMESPACE

