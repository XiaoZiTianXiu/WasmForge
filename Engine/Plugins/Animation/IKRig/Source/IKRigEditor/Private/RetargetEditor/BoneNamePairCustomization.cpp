// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "RetargetEditor/BoneNamePairCustomization.h"

#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IPropertyUtilities.h"
#include "PropertyHandle.h"
#include "Animation/Skeleton.h"
#include "Retargeter/RetargetOps/BoneNamePair.h"
#include "RigEditor/IKRigStructViewer.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "BoneNamePairCustomization"

void FBoneNamePairCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> PropertyHandle,
	FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	StructProperty = PropertyHandle;

	// record selected objects in case they are needed to find the skeleton provider (see GetSkeleton())
	if (const TSharedPtr<IPropertyUtilities> PropertyUtility = CustomizationUtils.GetPropertyUtilities())
	{
		SelectedObjects = PropertyUtility->GetSelectedObjects();
	}

	SourceBoneProperty = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FBoneNamePair, SourceBone));
	TargetBoneProperty = PropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FBoneNamePair, TargetBone));
	check(SourceBoneProperty.IsValid() && TargetBoneProperty.IsValid());

	// the header row is a read-only "Source -> Target" summary so the mapping is readable at a glance,
	// including when this struct is an element of a TArray<FBoneNamePair> and the row is collapsed.
	// editing happens in the child rows (see CustomizeChildren), which are collapsed by default.
	HeaderRow
	.NameContent()
	[
		PropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	.MinDesiredWidth(250.f)
	.MaxDesiredWidth(0.0f)
	[
		SNew(STextBlock)
		.Text_Lambda([this]()
		{
			bool bUnusedMultipleValues;
			const FName Source = GetSelectedBone(SourceBoneProperty, bUnusedMultipleValues);
			const FName Target = GetSelectedBone(TargetBoneProperty, bUnusedMultipleValues);
			return FText::Format(LOCTEXT("BoneMapSummary", "{0} -> {1}"), FText::FromName(Source), FText::FromName(Target));
		})
		.ToolTipText_Lambda([this]()
		{
			bool bUnusedMultipleValues;
			const FName Source = GetSelectedBone(SourceBoneProperty, bUnusedMultipleValues);
			const FName Target = GetSelectedBone(TargetBoneProperty, bUnusedMultipleValues);
			return FText::Format(LOCTEXT("BoneMapSummaryTooltip", "Source: {0}\nTarget: {1}"), FText::FromName(Source), FText::FromName(Target));
		})
		.ColorAndOpacity(FSlateColor::UseSubduedForeground())
	];
}

void FBoneNamePairCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> PropertyHandle,
	IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	ChildBuilder.AddCustomRow(SourceBoneProperty->GetPropertyDisplayName())
	.NameContent()
	[
		SourceBoneProperty->CreatePropertyNameWidget()
	]
	.ValueContent()
	[
		MakeBoneWidget(true, SourceBoneProperty)
	];

	ChildBuilder.AddCustomRow(TargetBoneProperty->GetPropertyDisplayName())
	.NameContent()
	[
		TargetBoneProperty->CreatePropertyNameWidget()
	]
	.ValueContent()
	[
		MakeBoneWidget(false, TargetBoneProperty)
	];
}

TSharedRef<SWidget> FBoneNamePairCustomization::MakeBoneWidget(bool bSource, TSharedPtr<IPropertyHandle> InBoneProperty) const
{
	return SNew(SWidgetSwitcher)
	.WidgetIndex_Lambda([this, bSource]()
	{
		// no skeleton to validate against yet (e.g. before both meshes are assigned) -- fall back to freeform text
		return GetSkeleton(bSource) != nullptr ? 0 : 1;
	})
	+ SWidgetSwitcher::Slot()
	[
		SNew(SBoneSelectionWidget)
		.bShowNone(true)
		.ToolTipText(InBoneProperty->GetToolTipText())
		.OnBoneSelectionChanged_Lambda([this, InBoneProperty](FName InBoneName)
		{
			OnBoneSelectionChanged(InBoneName, InBoneProperty);
		})
		.OnGetSelectedBone_Lambda([this, InBoneProperty](bool& bOutMultipleValues)
		{
			return GetSelectedBone(InBoneProperty, bOutMultipleValues);
		})
		.OnGetReferenceSkeleton_Lambda([this, bSource]() -> const FReferenceSkeleton&
		{
			return GetReferenceSkeleton(bSource);
		})
	]
	+ SWidgetSwitcher::Slot()
	[
		SNew(SEditableTextBox)
		.ToolTipText(InBoneProperty->GetToolTipText())
		.OnTextCommitted_Lambda([this, InBoneProperty](const FText& InText, ETextCommit::Type)
		{
			OnBoneSelectionChanged(FName(*InText.ToString()), InBoneProperty);
		})
		.Text_Lambda([this, InBoneProperty]()
		{
			bool bUnusedMultipleValues;
			return FText::FromName(GetSelectedBone(InBoneProperty, bUnusedMultipleValues));
		})
	];
}

void FBoneNamePairCustomization::OnBoneSelectionChanged(FName InBoneName, TSharedPtr<IPropertyHandle> InBoneProperty) const
{
	InBoneProperty->SetValue(InBoneName);
}

FName FBoneNamePairCustomization::GetSelectedBone(TSharedPtr<IPropertyHandle> InBoneProperty, bool& bOutMultipleValues) const
{
	FString OutText;
	const FPropertyAccess::Result Result = InBoneProperty->GetValueAsFormattedString(OutText);
	bOutMultipleValues = (Result == FPropertyAccess::MultipleValues);
	return FName(*OutText);
}

const FReferenceSkeleton& FBoneNamePairCustomization::GetReferenceSkeleton(bool bSource) const
{
	static FReferenceSkeleton EmptySkeleton;
	const USkeleton* Skeleton = GetSkeleton(bSource);
	return Skeleton ? Skeleton->GetReferenceSkeleton() : EmptySkeleton;
}

USkeleton* FBoneNamePairCustomization::GetSkeleton(bool bSource) const
{
	// Main use-case is UIKRigStructViewer which can't use GetOuters (see e.g. LoadAndValidateStructToCustomize)
	// Assume selected object is the main struct viewer wrapper
	if (!SelectedObjects.IsEmpty())
	{
		if (IRetargetBoneMapSkeletonProvider* SkeletonProvider = Cast<IRetargetBoneMapSkeletonProvider>(SelectedObjects[0].Get()))
		{
			return bSource ? SkeletonProvider->GetSourceSkeleton() : SkeletonProvider->GetTargetSkeleton();
		}
	}

	// Fallback: a normal UObject-owned property, in case these get embedded in a standard UObject
	TArray<UObject*> Objects;
	StructProperty->GetOuterObjects(Objects);
	for (UObject* Object : Objects)
	{
		if (IRetargetBoneMapSkeletonProvider* SkeletonProvider = Cast<IRetargetBoneMapSkeletonProvider>(Object))
		{
			return bSource ? SkeletonProvider->GetSourceSkeleton() : SkeletonProvider->GetTargetSkeleton();
		}
	}

	return nullptr;
}

#undef LOCTEXT_NAMESPACE
