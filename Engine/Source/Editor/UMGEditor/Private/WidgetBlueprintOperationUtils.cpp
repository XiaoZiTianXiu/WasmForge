// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WidgetBlueprintOperationUtils.h"

#include "Components/PanelWidget.h"
#include "WidgetBlueprintEditorSubsystem.h"

PRAGMA_DISABLE_DEPRECATION_WARNINGS

UWidgetBlueprint* FWidgetBlueprintOperationUtils::CreateWidgetBlueprint(UObject* InParent, FName Name, EBlueprintType BlueprintType, TSubclassOf<UUserWidget> ParentClass, TSubclassOf<UWidget> RootWidgetClass, FName CallingContext, bool bRegisterAndCompile)
{
	return UWidgetBlueprintEditorSubsystem::CreateWidgetBlueprint(InParent, Name, BlueprintType, ParentClass, RootWidgetClass, CallingContext, bRegisterAndCompile);
}

bool FWidgetBlueprintOperationUtils::AddWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* NewWidget, UWidget* ParentWidget, int32 ChildIndex, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::AddWidget(WidgetBlueprint, NewWidget, ParentWidget, ChildIndex, OutErrorMessage);
}

bool FWidgetBlueprintOperationUtils::CanAddToParent(UWidgetBlueprint* WidgetBlueprint, UWidget* ParentWidget, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::CanAddToParent(WidgetBlueprint, ParentWidget, OutErrorMessage);
}

UWidget* FWidgetBlueprintOperationUtils::CreateWidgetFromAsset(UWidgetBlueprint* WidgetBlueprint, const FAssetData& AssetData, UWidgetTree* RootWidgetTree, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::CreateWidgetFromAsset(WidgetBlueprint, AssetData, RootWidgetTree, OutErrorMessage);
}

UWidget* FWidgetBlueprintOperationUtils::CreateWidgetFromClass(UWidgetBlueprint* WidgetBlueprint, TSubclassOf<UWidget> WidgetClass, bool bCreatedFromPalette, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::CreateWidgetFromClass(WidgetBlueprint, WidgetClass, bCreatedFromPalette, OutErrorMessage);
}

bool FWidgetBlueprintOperationUtils::IsParentChildCycleFree(UWidgetBlueprint* WidgetBlueprint, UWidget* ChildWidget, UWidget* ParentWidget)
{
	return UWidgetBlueprintEditorSubsystem::IsParentChildCycleFree(WidgetBlueprint, ChildWidget, ParentWidget);
}

bool FWidgetBlueprintOperationUtils::MoveWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, UPanelWidget* NewParent, int32 ChildIndex, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::MoveWidget(WidgetBlueprint, Widget, NewParent, ChildIndex, OutErrorMessage);
}

bool FWidgetBlueprintOperationUtils::RemoveWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::RemoveWidget(WidgetBlueprint, Widget, OutErrorMessage);
}

bool FWidgetBlueprintOperationUtils::RenameWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, const FString& NewDisplayName)
{
	UWidgetBlueprintEditorSubsystem* Subsystem = UWidgetBlueprintEditorSubsystem::Get();
	return Subsystem && Subsystem->RenameWidget(WidgetBlueprint, Widget, NewDisplayName);
}

bool FWidgetBlueprintOperationUtils::VerifyWidgetRename(UWidgetBlueprint* WidgetBlueprint, UWidget* TemplateWidget, const FText& NewName, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::VerifyWidgetRename(WidgetBlueprint, TemplateWidget, NewName, OutErrorMessage);
}

void FWidgetBlueprintOperationUtils::ToggleWidgetAsVariable(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, bool bIsVariable, bool bMarkBlueprintModified)
{
	if (UWidgetBlueprintEditorSubsystem* Subsystem = UWidgetBlueprintEditorSubsystem::Get())
	{
		Subsystem->ToggleWidgetAsVariable(WidgetBlueprint, Widget, bIsVariable, bMarkBlueprintModified);
	}
}

bool FWidgetBlueprintOperationUtils::BindToEventProperty(UWidgetBlueprint* WidgetBlueprint, FName EventName, FName PropertyName, UClass* PropertyClass, bool bShouldJumpToNode, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::BindToEventProperty(WidgetBlueprint, EventName, PropertyName, PropertyClass, bShouldJumpToNode, OutErrorMessage);
}

bool FWidgetBlueprintOperationUtils::ReplaceWidgetWithTemplate(UWidgetBlueprint* WidgetBlueprint, UWidget* WidgetToReplace, TSubclassOf<UWidget> TemplateClass, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::ReplaceWidgetWithTemplate(WidgetBlueprint, WidgetToReplace, TemplateClass, OutErrorMessage);
}

void FWidgetBlueprintOperationUtils::RemoveTransientWidgetFromTree(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget)
{
	UWidgetBlueprintEditorSubsystem::RemoveTransientWidgetFromTree(WidgetBlueprint, Widget);
}

UWidget* FWidgetBlueprintOperationUtils::AddUIComponent(UWidgetBlueprint* WidgetBlueprint, UClass* ComponentClass, FName WidgetName, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::AddUIComponent(WidgetBlueprint, ComponentClass, WidgetName, OutErrorMessage);
}

bool FWidgetBlueprintOperationUtils::RemoveUIComponent(UWidgetBlueprint* WidgetBlueprint, UClass* ComponentClass, FName WidgetName, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::RemoveUIComponent(WidgetBlueprint, ComponentClass, WidgetName, OutErrorMessage);
}

bool FWidgetBlueprintOperationUtils::MoveUIComponent(UWidgetBlueprint* WidgetBlueprint, UClass* ComponentClassToMove, UClass* RelativeToComponentClass, FName WidgetName, bool bMoveAfter, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::MoveUIComponent(WidgetBlueprint, ComponentClassToMove, RelativeToComponentClass, WidgetName, bMoveAfter, OutErrorMessage);
}

bool FWidgetBlueprintOperationUtils::DoesPropertyExistInClass(UClass* Class, FProperty* Property, FText& OutError)
{
	return UWidgetBlueprintEditorSubsystem::DoesPropertyExistInClass(Class, Property, OutError);
}

bool FWidgetBlueprintOperationUtils::DoesFunctionExistInClass(UClass* Class, UFunction* Function, FText& OutError)
{
	return UWidgetBlueprintEditorSubsystem::DoesFunctionExistInClass(Class, Function, OutError);
}

TArray<UWidget*> FWidgetBlueprintOperationUtils::WrapWidgets(UWidgetBlueprint* BP, TArray<UWidget*> Widgets, UClass* WidgetClass)
{
	TArray<UWidget*> Wrappers;
	UWidgetBlueprintEditorSubsystem* Subsystem = UWidgetBlueprintEditorSubsystem::Get();
	if (!Subsystem)
	{
		return Wrappers;
	}

	for (const FUMGWidgetInfo& Info : Subsystem->WrapWidgets(BP, MoveTemp(Widgets), WidgetClass))
	{
		Wrappers.Add(Info.Widget);
	}
	return Wrappers;
}

bool FWidgetBlueprintOperationUtils::ReplaceWidgetWithChild(UWidgetBlueprint* WidgetBlueprint, UWidget* WidgetToReplace, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::ReplaceWidgetWithChild(WidgetBlueprint, WidgetToReplace, OutErrorMessage);
}

bool FWidgetBlueprintOperationUtils::ReplaceWidgetWithNamedSlot(UWidgetBlueprint* WidgetBlueprint, UWidget* WidgetToReplace, FName NamedSlot, FWidgetBlueprintEditorUtils::EDeleteWidgetWarningType DeleteWarningType, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::ReplaceWidgetWithNamedSlot(WidgetBlueprint, WidgetToReplace, NamedSlot, DeleteWarningType, OutErrorMessage);
}

void FWidgetBlueprintOperationUtils::WalkWidgetTree(const UWidgetBlueprint* WidgetBlueprint, const UWidget* StartWidget, int32 MaxDepth, TFunctionRef<void(const UWidget* Widget, int32 Depth, FName SlotName)> Visitor)
{
	UWidgetBlueprintEditorSubsystem::WalkWidgetTree(WidgetBlueprint, StartWidget, MaxDepth, Visitor);
}

int32 FWidgetBlueprintOperationUtils::ComputeWidgetTreeDepth(const UWidgetBlueprint* WidgetBlueprint, const UWidget* StartWidget)
{
	return UWidgetBlueprintEditorSubsystem::ComputeWidgetTreeDepth(WidgetBlueprint, StartWidget);
}

bool FWidgetBlueprintOperationUtils::CanSetContentInNamedSlot(UWidgetBlueprint* WidgetBlueprint, INamedSlotInterface* NamedSlotHost, FName SlotName, UWidget* Content, FText& OutErrorMessage)
{
	return UWidgetBlueprintEditorSubsystem::CanSetContentInNamedSlot(WidgetBlueprint, NamedSlotHost, SlotName, Content, OutErrorMessage);
}

void FWidgetBlueprintOperationUtils::AddNewContentToNamedSlot(UWidgetBlueprint* WidgetBlueprint, INamedSlotInterface* NamedSlotHost, FName SlotName, UWidget* Content)
{
	UWidgetBlueprintEditorSubsystem::AddNewContentToNamedSlot(WidgetBlueprint, NamedSlotHost, SlotName, Content);
}

void FWidgetBlueprintOperationUtils::MoveContentToNamedSlot(UWidgetBlueprint* WidgetBlueprint, INamedSlotInterface* NamedSlotHost, FName SlotName, UWidget* Content)
{
	UWidgetBlueprintEditorSubsystem::MoveContentToNamedSlot(WidgetBlueprint, NamedSlotHost, SlotName, Content);
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS
