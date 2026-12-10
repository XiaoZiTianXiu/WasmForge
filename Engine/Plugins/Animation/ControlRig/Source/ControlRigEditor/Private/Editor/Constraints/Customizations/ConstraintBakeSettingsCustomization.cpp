// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintBakeSettingsCustomization.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "Editor/Constraints/Data/ConstraintBakeSettings.h"
#include "Editor/Constraints/ViewModels/BakeConstraintsViewModel.h"
#include "IDetailPropertyRow.h"
#include "PropertyHandle.h"

namespace UE::ControlRigEditor::BakeSettingsDetail
{
/** The order the bake settings read best in. Properties left out keep their declared position, after every listed one. */
static TArray<FName> GetDisplayOrder()
{
	return {
		GET_MEMBER_NAME_CHECKED(FBakingAnimationKeySettings, BakingKeySettings),
		GET_MEMBER_NAME_CHECKED(FControlRig_ConstraintBakeSettings, bCustomRange),
		GET_MEMBER_NAME_CHECKED(FBakingAnimationKeySettings, StartFrame),
		GET_MEMBER_NAME_CHECKED(FBakingAnimationKeySettings, EndFrame),
		GET_MEMBER_NAME_CHECKED(FBakingAnimationKeySettings, FrameIncrement),
		GET_MEMBER_NAME_CHECKED(FBakingAnimationKeySettings, bReduceKeys),
		GET_MEMBER_NAME_CHECKED(FBakingAnimationKeySettings, Tolerance),
		GET_MEMBER_NAME_CHECKED(FBakingAnimationKeySettings, bTimeWarp),
		GET_MEMBER_NAME_CHECKED(FControlRig_ConstraintBakeSettings, bDeleteConstraintOnBake)
	};
}

static FName GetPropertyName(const TSharedRef<IPropertyHandle>& InProperty)
{
	const FProperty* Property = InProperty->GetProperty();
	return Property ? Property->GetFName() : NAME_None;
}

static int32 GetOrderIndex(const TArray<FName>& InDisplayOrder, const TSharedRef<IPropertyHandle>& InProperty)
{
	const int32 Index = InDisplayOrder.IndexOfByKey(GetPropertyName(InProperty));
	return Index == INDEX_NONE ? InDisplayOrder.Num() : Index;
}

/**
 * Picks a handle out of the laid out properties.
 *
 * IDetailLayoutBuilder::GetProperty cannot be used instead: it resolves names against the class currently being
 * customized, which is never set for a layout invoked through SetGenericLayoutDetailsDelegate, so it hands back an
 * invalid handle that silently reads as "no value".
 */
static TSharedPtr<IPropertyHandle> FindProperty(const TArray<TSharedRef<IPropertyHandle>>& InProperties, FName InPropertyName)
{
	const TSharedRef<IPropertyHandle>* Found = InProperties.FindByPredicate([InPropertyName](const TSharedRef<IPropertyHandle>& Property)
	{
		return GetPropertyName(Property) == InPropertyName;
	});
	if (Found)
	{
		return *Found;
	}
	return nullptr;
}

/** Sorts the laid out properties into GetDisplayOrder, leaving properties it doesn't mention in their declared order. */
static void SortByDisplayOrder(TArray<TSharedRef<IPropertyHandle>>& InOutProperties)
{
	const TArray<FName> DisplayOrder = GetDisplayOrder();
	InOutProperties.StableSort([&DisplayOrder](const TSharedRef<IPropertyHandle>& Left, const TSharedRef<IPropertyHandle>& Right)
	{
		return GetOrderIndex(DisplayOrder, Left) < GetOrderIndex(DisplayOrder, Right);
	});
}
}

namespace UE::ControlRigEditor
{
TSharedRef<IDetailCustomization> FConstraintBakeSettingsCustomization::MakeInstance(TSharedRef<FBakeConstraintsViewModel> InViewModel)
{
	return MakeShared<FConstraintBakeSettingsCustomization>(InViewModel);
}

FConstraintBakeSettingsCustomization::FConstraintBakeSettingsCustomization(const TSharedRef<FBakeConstraintsViewModel>& InViewModel)
	: ViewModel(InViewModel)
{
}

void FConstraintBakeSettingsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	IDetailCategoryBuilder& Category = DetailBuilder.EditCategory(TEXT("Bake"));

	TArray<TSharedRef<IPropertyHandle>> Properties;
	Category.GetDefaultProperties(Properties);

	// Re-adding the rows is what orders them, so take them all out of the default layout first.
	for (const TSharedRef<IPropertyHandle>& Property : Properties)
	{
		DetailBuilder.HideProperty(Property);
	}

	BakeSettingsDetail::SortByDisplayOrder(Properties);

	CustomRangeHandle = BakeSettingsDetail::FindProperty(Properties, GET_MEMBER_NAME_CHECKED(FControlRig_ConstraintBakeSettings, bCustomRange));

	// Without it the frame range has nothing to follow, and would end up permanently shown rather than obviously broken.
	if (ensureMsgf(CustomRangeHandle.IsValid(), TEXT("bCustomRange is missing from the laid out bake settings.")))
	{
		CustomRangeHandle->SetOnPropertyValueChanged(
			FSimpleDelegate::CreateSP(this, &FConstraintBakeSettingsCustomization::OnCustomRangeChanged));
	}

	const FName StartFrameName = GET_MEMBER_NAME_CHECKED(FBakingAnimationKeySettings, StartFrame);
	const FName EndFrameName = GET_MEMBER_NAME_CHECKED(FBakingAnimationKeySettings, EndFrame);

	for (const TSharedRef<IPropertyHandle>& Property : Properties)
	{
		IDetailPropertyRow& Row = Category.AddProperty(Property);

		const FName PropertyName = BakeSettingsDetail::GetPropertyName(Property);
		if (PropertyName == StartFrameName || PropertyName == EndFrameName)
		{
			Row.Visibility(TAttribute<EVisibility>::CreateSP(this, &FConstraintBakeSettingsCustomization::GetCustomRangeVisibility));
		}
	}
}

EVisibility FConstraintBakeSettingsCustomization::GetCustomRangeVisibility() const
{
	bool bCustomRange = false;
	if (!CustomRangeHandle.IsValid() || CustomRangeHandle->GetValue(bCustomRange) != FPropertyAccess::Success)
	{
		return EVisibility::Visible;
	}

	return bCustomRange ? EVisibility::Visible : EVisibility::Collapsed;
}

void FConstraintBakeSettingsCustomization::OnCustomRangeChanged()
{
	bool bCustomRange = false;
	if (!CustomRangeHandle.IsValid() || CustomRangeHandle->GetValue(bCustomRange) != FPropertyAccess::Success || !bCustomRange)
	{
		return;
	}

	// The frames left over from the last custom range are arbitrary, so start the user off on the sequence's own range.
	ViewModel->ResetRangeToSequencePlaybackRange();
}
}
