// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FlattenedConstraintDetailCustomization.h"

#include "ConstraintsManager.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "PropertyHandle.h"
#include "Transform/TransformConstraint.h"
#include "Editor/Constraints/Data/ConstraintInfo.h"
#include "Editor/Constraints/ViewModels/ConstraintsDetailsViewModel.h"
#include "Editor/Constraints/Views/SConstraintRelationship.h"
#include "UObject/UnrealType.h"
#include "UObject/WeakObjectPtr.h"

#define LOCTEXT_NAMESPACE "FlattenedConstraintDetails"

namespace UE::ControlRigEditor
{
namespace FlattenedConstraintDetail
{
static FText GetCreationTitle(UClass* InClass)
{
	return FText::Format(LOCTEXT("CreationTitle", "{0} Creation Options"), FConstraintInfo::GetConstraintTypeDisplayName(InClass));
}

static FText GetMultiEditTitle(UClass* InClass)
{
	return FText::Format(LOCTEXT("MultiEditTitle", "Editing multiple {0} constraints"), FConstraintInfo::GetConstraintTypeDisplayName(InClass));
}

// Builds the relationship summary (type icon, child -> parent labels) shown as the header when editing a single constraint.
static TSharedRef<SWidget> MakeRelationshipHeader(UObject* InObject)
{
	UTickableConstraint* Constraint = Cast<UTickableConstraint>(InObject);
	
	// We want the widget to be rendered with gray background
	return SNew(SConstraintRelationship)
		.Constraint(Constraint)
		.IsActive(false)
		.IsSelected(false);
}

// Sets the "Constraint Options" category title based on whether the view is creating, editing one, or editing several constraints.
static IDetailCategoryBuilder& SetUpTargetCategory(IDetailLayoutBuilder& InDetailBuilder, const FConstraintsDetailsViewModel& InViewModel, UObject& InObject, int32 InNumObjects)
{
	if (!InViewModel.IsEditingSelectedObjects())
	{
		return InDetailBuilder.EditCategory("ConstraintOptions", GetCreationTitle(InObject.GetClass()));
	}
	
	if (InNumObjects == 1)
	{
		IDetailCategoryBuilder& Category = InDetailBuilder.EditCategory("ConstraintOptions", FText::GetEmpty()); 
		constexpr bool bWholeRowContent = true;
		Category.HeaderContent(MakeRelationshipHeader(&InObject), bWholeRowContent);
		return Category;
	}

	return InDetailBuilder.EditCategory("ConstraintOptions", GetMultiEditTitle(InObject.GetClass()));
}
}

FFlattenedConstraintDetailCustomization::FFlattenedConstraintDetailCustomization(const TSharedRef<FConstraintsDetailsViewModel>& InDetailsViewModel)
	: DetailsViewModel(InDetailsViewModel)
{}

TSharedRef<IDetailCustomization> FFlattenedConstraintDetailCustomization::MakeInstance(TSharedRef<FConstraintsDetailsViewModel> InDetailsViewModel)
{
	return MakeShared<FFlattenedConstraintDetailCustomization>(InDetailsViewModel);
}

void FFlattenedConstraintDetailCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailBuilder.GetObjectsBeingCustomized(Objects);
	if (Objects.IsEmpty() || !Objects[0].IsValid())
	{
		return;
	}

	IDetailCategoryBuilder& TargetCategory = FlattenedConstraintDetail::SetUpTargetCategory(DetailBuilder, *DetailsViewModel, *Objects[0], Objects.Num());

	// Properties that should not be displayed at all in the creation form.
	const TSet<FName> HiddenProperties =
	{
		GET_MEMBER_NAME_CHECKED(UTickableConstraint, Active)
	};
	
	// Properties that should be displayed on the top.
	const TSet<FName> PriorityProperties =
	{
		GET_MEMBER_NAME_CHECKED(UTickableTransformConstraint, bMaintainOffset),
		GET_MEMBER_NAME_CHECKED(UTickableTransformConstraint, bDynamicOffset),
		GET_MEMBER_NAME_CHECKED(UTickableTransformConstraint, bUseCurrentOffset)
	};
	for (const FName& PriorityPropertyName : PriorityProperties)
	{
		const TSharedRef<IPropertyHandle> PropertyHandle = DetailBuilder.GetProperty(PriorityPropertyName, UTickableTransformConstraint::StaticClass());
		if (PropertyHandle->IsValidHandle())
		{
			TargetCategory.AddProperty(PropertyHandle);
		}
	}

	// Re-base every remaining editable property into the single target category. Adding a property to a custom
	// category claims it, so it no longer appears under its originally-declared category.
	for (TFieldIterator<FProperty> It(Objects[0]->GetClass()); It; ++It)
	{
		const FProperty* Property = *It;
		if (!Property->HasAnyPropertyFlags(CPF_Edit) || PriorityProperties.Contains(Property->GetFName()))
		{
			continue;
		}

		const TSharedRef<IPropertyHandle> PropertyHandle = DetailBuilder.GetProperty(Property->GetFName(), It.GetStruct());
		if (!PropertyHandle->IsValidHandle())
		{
			continue;
		}

		// Not re-basing an editable property leaves it visible under its original category, so hide it explicitly.
		if (HiddenProperties.Contains(Property->GetFName()))
		{
			DetailBuilder.HideProperty(PropertyHandle);
			continue;
		}

		TargetCategory.AddProperty(PropertyHandle);
	}
}
}

#undef LOCTEXT_NAMESPACE
