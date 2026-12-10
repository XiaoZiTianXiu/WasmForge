// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstrainableArrayDetailsCustomization.h"

#include "DetailWidgetRow.h"
#include "Editor/Constraints/Commands/ControlRigConstraintsCommands.h"
#include "Editor/Constraints/Data/Constrainable.h"
#include "Editor/Constraints/Data/ConstrainableArray.h"
#include "IDetailPropertyRow.h"
#include "PropertyHandle.h"
#include "Editor/Constraints/Views/Picking/Widgets/SMultiConstraintsTargetPicker.h"

#define LOCTEXT_NAMESPACE "ConstrainableArrayDetails"

namespace UE::ControlRigEditor
{
TSharedRef<IPropertyTypeCustomization> FConstrainableArrayDetailsCustomization::MakeInstance(TSharedRef<FActorPickingViewModel> InActorPickingViewModel)
{
	return MakeShared<FConstrainableArrayDetailsCustomization>(InActorPickingViewModel);
}

FConstrainableArrayDetailsCustomization::FConstrainableArrayDetailsCustomization(const TSharedRef<FActorPickingViewModel>& InActorPickingViewModel)
	: ActorPickingViewModel(InActorPickingViewModel)
{}

void FConstrainableArrayDetailsCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> PropertyHandle,
	FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	StructHandle = PropertyHandle;

	const FText DisplayName = PropertyHandle->GetPropertyDisplayName();
	const FText SelectText = FText::Format(LOCTEXT("SelectTargetFormat", "Select {0}"), DisplayName);
	const FText SelectTooltip = FText::Format(LOCTEXT("SelectTargetTooltipFormat", "Select the constraint's {0} actors."), DisplayName);

	HeaderRow
	.NameContent()
	[
		PropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	.MinDesiredWidth(250.f)
	[
		SNew(SMultiConstraintsTargetPicker)
		.Label(DisplayName)
		.SelectTargetText(SelectText)
		.SelectTargetTooltip(SelectTooltip)
		.PickFromSelectionCommand(FControlRigConstraintsCommands::Get().PickChildrenFromSelection)
		.ActorPickingViewModel(ActorPickingViewModel)
		.OnGetConstrainables(FOnGetConstrainables::CreateSP(this, &FConstrainableArrayDetailsCustomization::ReadConstrainables))
		.OnConstrainablesChanged(FOnConstrainablesChanged::CreateSP(this, &FConstrainableArrayDetailsCustomization::WriteConstrainables))
	]
	.OverrideResetToDefault(FResetToDefaultOverride::Create(
		FIsResetToDefaultVisible::CreateSP(this, &FConstrainableArrayDetailsCustomization::IsResetToDefaultVisible),
		FResetToDefaultHandler::CreateSP(this, &FConstrainableArrayDetailsCustomization::OnResetToDefault)
		));
}

void FConstrainableArrayDetailsCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> PropertyHandle,
	IDetailChildrenBuilder& ChildBuilder,
	IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	// The picker is the entire editor for this struct; no child rows are displayed.
}

TArray<FConstrainable> FConstrainableArrayDetailsCustomization::ReadConstrainables() const
{
	TArray<FConstrainable> Result;

	if (!StructHandle.IsValid())
	{
		return Result;
	}

	void* RawData = nullptr;
	if (StructHandle->GetValueData(RawData) != FPropertyAccess::Success || !RawData)
	{
		return Result;
	}

	const FControlRig_ConstrainableArray* Value = static_cast<const FControlRig_ConstrainableArray*>(RawData);
	Result.Reserve(Value->Constrainables.Num());
	for (const FControlRig_Constrainable& Entry : Value->Constrainables)
	{
		FConstrainable Constrainable;
		Constrainable.Actor = Entry.GetActor();
		Constrainable.Object = Entry.GetObject();
		Constrainable.Socket = Entry.Socket;
		Result.Add(Constrainable);
	}

	return Result;
}

void FConstrainableArrayDetailsCustomization::WriteConstrainables(const TArray<FConstrainable>& InConstrainables) const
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

	FControlRig_ConstrainableArray* Value = static_cast<FControlRig_ConstrainableArray*>(RawData);
	Value->Constrainables.Reset(InConstrainables.Num());
	for (const FConstrainable& Constrainable : InConstrainables)
	{
		FControlRig_Constrainable& Entry = Value->Constrainables.AddDefaulted_GetRef();
		Entry.SetActor(Constrainable.Actor.Get());
		Entry.SetObject(Constrainable.Object.Get());
		Entry.Socket = Constrainable.Socket;
	}

	StructHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
	StructHandle->NotifyFinishedChangingProperties();
}

bool FConstrainableArrayDetailsCustomization::IsResetToDefaultVisible(TSharedPtr<IPropertyHandle> InPropertyHandle) const
{
	// Offer the reset only once at least one target has actually been picked.
	return !ReadConstrainables().IsEmpty();
}

void FConstrainableArrayDetailsCustomization::OnResetToDefault(TSharedPtr<IPropertyHandle> InPropertyHandle)
{
	WriteConstrainables(TArray<FConstrainable>());
}
}

#undef LOCTEXT_NAMESPACE
