// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstrainableDetailsCustomization.h"

#include "DetailWidgetRow.h"
#include "Editor/Constraints/Commands/ControlRigConstraintsCommands.h"
#include "Editor/Constraints/Data/Constrainable.h"
#include "Editor/Constraints/Views/Picking/PickConstraintTargetWorkflow.h"
#include "Editor/Constraints/Views/Picking/Widgets/SSingleConstraintTargetPicker.h"
#include "IDetailPropertyRow.h"
#include "PropertyHandle.h"

#define LOCTEXT_NAMESPACE "ConstrainableDetails"

namespace UE::ControlRigEditor
{
TSharedRef<IPropertyTypeCustomization> FConstrainableDetailsCustomization::MakeInstance(TSharedRef<FActorPickingViewModel> InActorPickingViewModel)
{
	return MakeShared<FConstrainableDetailsCustomization>(InActorPickingViewModel);
}

FConstrainableDetailsCustomization::FConstrainableDetailsCustomization(const TSharedRef<FActorPickingViewModel>& InActorPickingViewModel)
	: ActorPickingViewModel(InActorPickingViewModel)
{}

void FConstrainableDetailsCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> PropertyHandle,
	FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	StructHandle = PropertyHandle;

	// The property display name (e.g. "Child", "Parent") drives the picker's labels, so one customization serves both members.
	const FText DisplayName = PropertyHandle->GetPropertyDisplayName();
	const FText SelectText = FText::Format(LOCTEXT("SelectTargetFormat", "Select {0}"), DisplayName);
	const FText SelectTooltip = FText::Format(LOCTEXT("SelectTargetTooltipFormat", "Select the constraint's {0} actor."), DisplayName);

	HeaderRow
	.NameContent()
	[
		PropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	.MinDesiredWidth(250.f)
	[
		SNew(SSingleConstraintTargetPicker)
		.Label(DisplayName)
		.SelectTargetText(SelectText)
		.SelectTargetTooltip(SelectTooltip)
		.PickFromSelectionCommand(FControlRigConstraintsCommands::Get().PickParentFromSelection)
		.ActorPickingViewModel(ActorPickingViewModel)
		.OnGetConstrainable(FOnGetConstrainable::CreateSP(this, &FConstrainableDetailsCustomization::ReadConstrainable))
		.OnConstrainableChanged(FOnConstrainableChanged::CreateSP(this, &FConstrainableDetailsCustomization::WriteConstrainable))
	]
	.OverrideResetToDefault(FResetToDefaultOverride::Create(
		FIsResetToDefaultVisible::CreateSP(this, &FConstrainableDetailsCustomization::IsResetToDefaultVisible),
		FResetToDefaultHandler::CreateSP(this, &FConstrainableDetailsCustomization::OnResetToDefault)
		));
}

void FConstrainableDetailsCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> PropertyHandle,
	IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	// The picker is the entire editor for this struct; no child rows are displayed.
}

FConstrainable FConstrainableDetailsCustomization::ReadConstrainable() const
{
	FConstrainable Result;

	if (!StructHandle.IsValid())
	{
		return Result;
	}

	void* RawData = nullptr;
	if (StructHandle->GetValueData(RawData) == FPropertyAccess::Success && RawData)
	{
		const FControlRig_Constrainable* Value = static_cast<const FControlRig_Constrainable*>(RawData);
		Result.Actor = Value->GetActor();
		Result.Object = Value->GetObject();
		Result.Socket = Value->Socket;
	}

	return Result;
}

void FConstrainableDetailsCustomization::WriteConstrainable(const FConstrainable& InConstrainable) const
{
	if (!StructHandle.IsValid())
	{
		return;
	}

	void* RawData = nullptr;
	if (StructHandle->GetValueData(RawData) != FPropertyAccess::Success || !RawData)
	{
		return;
	}

	StructHandle->NotifyPreChange();

	FControlRig_Constrainable* Value = static_cast<FControlRig_Constrainable*>(RawData);
	Value->SetActor(InConstrainable.Actor.Get());
	Value->SetObject(InConstrainable.Object.Get());
	Value->Socket = InConstrainable.Socket;

	StructHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
	StructHandle->NotifyFinishedChangingProperties();
}

bool FConstrainableDetailsCustomization::IsResetToDefaultVisible(TSharedPtr<IPropertyHandle> InPropertyHandle) const
{
	// Offer the reset only once a target has actually been picked.
	return ReadConstrainable().Actor.IsValid();
}

void FConstrainableDetailsCustomization::OnResetToDefault(TSharedPtr<IPropertyHandle> InPropertyHandle)
{
	WriteConstrainable(FConstrainable());
}
}

#undef LOCTEXT_NAMESPACE