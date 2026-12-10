// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WidgetBlueprintEditorSubsystem.h"

#include "Animation/MovieScene2DTransformSection.h"
#include "Animation/MovieSceneWidgetMaterialTrack.h"
#include "Animation/WidgetAnimation.h"
#include "Animation/WidgetAnimationBinding.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetNavigation.h"
#include "Blueprint/WidgetTree.h"
#include "Components/ContentWidget.h"
#include "Components/NamedSlot.h"
#include "Components/NamedSlotInterface.h"
#include "Components/PanelSlot.h"
#include "Components/PanelWidget.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "K2Node_BaseMCDelegate.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CallFunctionOnMember.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_GetArrayItem.h"
#include "K2Node_Knot.h"
#include "K2Node_Select.h"
#include "K2Node_StructMemberGet.h"
#include "K2Node_Variable.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetNameValidators.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieScenePossessable.h"
#include "ScopedTransaction.h"
#include "Templates/WidgetTemplateBlueprintClass.h"
#include "Templates/WidgetTemplateClass.h"
#include "Templates/WidgetTemplateImageClass.h"
#include "UIComponentUtils.h"
#include "UMGEditorModule.h"
#include "UMGEditorProjectSettings.h"
#include "UObject/EnumProperty.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Application/SlateApplication.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Serialization/BufferArchive.h"
#include "Settings/WidgetDesignerSettings.h"
#include "WidgetPaletteFavorites.h"
#include "Engine/Texture2D.h"
#include "UObject/ScriptInterface.h"
#include "WidgetBlueprint.h"
#include "WidgetBlueprintEditor.h"
#include "WidgetBlueprintEditorUtils.h"
#include "K2Node_BaseMCDelegate.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CallParentFunction.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_Event.h"
#include "K2Node_Variable.h"
#include "ScopedTransaction.h"
#include "Templates/WidgetTemplateBlueprintClass.h"
#include "Templates/WidgetTemplateImageClass.h"
#include "AssetRegistry/AssetData.h"
#include "Blueprint/BlueprintExtension.h"
#include "Editor.h"
#include "EdGraph/EdGraph.h"
#include "IMessageLogListing.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/CompilerResultsLog.h"
#include "MovieSceneBinding.h"
#include "Tracks/MovieScenePropertyTrack.h"
#include "WidgetBlueprintExtension.h"
#include "UObject/MetaData.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "UIComponentWidgetBlueprintExtension.h"
#include "AssetScriptingUtils.h"
#include "AssetToolsModule.h"
#include "Interfaces/IPluginManager.h"
#include "PropertyAccessCheck.h"
#include "IAssetTools.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "UMG"

namespace Private
{
	FName SanitizeWidgetName(const FString& NewName, const FName CurrentName)
	{
		FString GeneratedName = SlugStringForValidName(NewName);

		// If the new name is empty (for example, because it was composed entirely of invalid characters).
		// then we'll use the current name
		if (GeneratedName.IsEmpty())
		{
			return CurrentName;
		}

		const FName GeneratedFName(*GeneratedName);
		check(GeneratedFName.IsValidXName(INVALID_OBJECTNAME_CHARACTERS));

		return GeneratedFName;
	}

	FWidgetBlueprintEditor* GetWidgetBlueprintEditorIfOpen(UWidgetBlueprint* WidgetBlueprint)
	{
		constexpr bool bFocusIfOpen = false;
		return static_cast<FWidgetBlueprintEditor*>(GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(WidgetBlueprint, bFocusIfOpen));
	}

	UWidget* GetPreviewWidgetFromTemplate(FWidgetBlueprintEditor* BlueprintEditor, UWidget* TemplateWidget)
	{
		if (TemplateWidget && BlueprintEditor)
		{
			if (UUserWidget* PreviewRoot = BlueprintEditor->GetPreview())
			{
				UWidget* PreviewWidget = PreviewRoot->GetWidgetFromName(TemplateWidget->GetFName());
				return PreviewWidget;
			}
		}
		return nullptr;
	}

	/** Content that WidgetBlueprint and its ancestors below TreeOwner put into TreeOwner's UNamedSlots, keyed by slot name. */
	TMap<FName, UWidget*> CollectInheritedNamedSlotContent(const UWidgetBlueprint* WidgetBlueprint, const UWidgetBlueprint* TreeOwner)
	{
		TMap<FName, UWidget*> ContentBySlotName;
		for (const UWidgetBlueprint* Current = WidgetBlueprint; Current && Current != TreeOwner;
			Current = Cast<UWidgetBlueprint>(UBlueprint::GetBlueprintFromClass(Current->ParentClass)))
		{
			if (!Current->WidgetTree)
			{
				continue;
			}

			for (const TPair<FName, TObjectPtr<UWidget>>& Binding : Current->WidgetTree->NamedSlotBindings)
			{
				if (Binding.Value)
				{
					ContentBySlotName.Add(Binding.Key, Binding.Value);
				}
			}
		}
		return ContentBySlotName;
	}

	/** InheritedSlotContent is visited as the content of the UNamedSlot with the same name. */
	void WalkImpl(
		const UWidget* Widget, const int32 Depth, const FName SlotName,
		const int32 MaxDepth, const TFunctionRef<void(const UWidget*, int32, FName)>& Visitor,
		const TMap<FName, UWidget*>& InheritedSlotContent, TSet<const UWidget*>& Visited)
	{
		if (!Widget || Visited.Contains(Widget))
			return;

		Visited.Add(Widget);

		Visitor(Widget, Depth, SlotName);

		if (MaxDepth >= 0 && Depth >= MaxDepth)
			return;

		if (Widget->IsA<UNamedSlot>())
		{
			if (UWidget* const* Content = InheritedSlotContent.Find(Widget->GetFName()))
			{
				WalkImpl(*Content, Depth + 1, Widget->GetFName(), MaxDepth, Visitor, InheritedSlotContent, Visited);
			}
		}

		if (const UPanelWidget* Panel = Cast<const UPanelWidget>(Widget))
		{
			for (int32 i = 0; i < Panel->GetChildrenCount(); ++i)
			{
				WalkImpl(Panel->GetChildAt(i), Depth + 1, NAME_None, MaxDepth, Visitor, InheritedSlotContent, Visited);
			}
		}

		if (const INamedSlotInterface* NamedSlot = Cast<const INamedSlotInterface>(Widget))
		{
			TArray<FName> SlotNames;
			NamedSlot->GetSlotNames(SlotNames);

			for (const FName& ChildSlotName : SlotNames)
			{
				if (const UWidget* Content = NamedSlot->GetContentForSlot(ChildSlotName))
				{
					WalkImpl(Content, Depth + 1, ChildSlotName, MaxDepth, Visitor, InheritedSlotContent, Visited);
				}
			}
		}
	}
}

bool UWidgetBlueprintEditorSubsystem::DoesPropertyExistInClass(UClass* Class, FProperty* Property, FText& OutError)
{
	if (!Class || !Property)
	{
		OutError = NSLOCTEXT("UMG", "PropertyExistCheck_InvalidArgs", "Cannot check property existence: missing class or property.");
		return false;
	}
	FProperty* FoundProperty = Class->FindPropertyByName(Property->GetFName());
	if (!FoundProperty)
	{
		OutError = FText::Format(
			NSLOCTEXT("UMG", "PropertyExistCheck_NameMissing", "Property '{0}' does not exist on class '{1}'."),
			FText::FromName(Property->GetFName()),
			FText::FromString(Class->GetName()));
		return false;
	}
	if (!FoundProperty->SameType(Property))
	{
		OutError = FText::Format(
			NSLOCTEXT("UMG", "PropertyExistCheck_TypeMismatch", "Property '{0}' on class '{1}' has type '{2}' which is not compatible with the original type '{3}'."),
			FText::FromName(Property->GetFName()),
			FText::FromString(Class->GetName()),
			FText::FromString(FoundProperty->GetClass()->GetName()),
			FText::FromString(Property->GetClass()->GetName()));
		return false;
	}
	return true;
}

bool UWidgetBlueprintEditorSubsystem::DoesFunctionExistInClass(UClass* Class, UFunction* Function, FText& OutError)
{
	if (!Class || !Function)
	{
		OutError = NSLOCTEXT("UMG", "FunctionExistCheck_InvalidArgs", "Cannot check function existence: missing class or function.");
		return false;
	}
	UFunction* FoundFunction = Class->FindFunctionByName(Function->GetFName());
	if (!FoundFunction)
	{
		OutError = FText::Format(
			NSLOCTEXT("UMG", "FunctionExistCheck_NameMissing", "Function '{0}' does not exist on class '{1}'."),
			FText::FromName(Function->GetFName()),
			FText::FromString(Class->GetName()));
		return false;
	}
	if (!FoundFunction->IsSignatureCompatibleWith(Function))
	{
		OutError = FText::Format(
			NSLOCTEXT("UMG", "FunctionExistCheck_SignatureMismatch", "Function '{0}' on class '{1}' has a signature incompatible with the original on class '{2}'."),
			FText::FromName(Function->GetFName()),
			FText::FromString(Class->GetName()),
			FText::FromString(Function->GetOuterUClass() ? Function->GetOuterUClass()->GetName() : FString(TEXT("?"))));
		return false;
	}
	return true;
}

UWidgetBlueprint* UWidgetBlueprintEditorSubsystem::CreateWidgetBlueprint(UObject* InParent, FName Name, EBlueprintType BlueprintType, TSubclassOf<UUserWidget> ParentClass, TSubclassOf<UWidget> RootWidgetClass, FName CallingContext, bool bRegisterAndCompile)
{
	if (!InParent || Name.IsNone() || !ParentClass)
	{
		return nullptr;
	}

	UWidgetBlueprint* BP = Cast<UWidgetBlueprint>(
		FKismetEditorUtilities::CreateBlueprint(
			ParentClass,
			InParent,
			Name,
			BlueprintType,
			UWidgetBlueprint::StaticClass(),
			UWidgetBlueprintGeneratedClass::StaticClass(),
			CallingContext));

	if (!BP)
	{
		return nullptr;
	}

	// Optionally set a root widget.
	if (BP->WidgetTree->RootWidget == nullptr)
	{
		if (TSubclassOf<UPanelWidget> RootWidgetPanel = static_cast<UClass*>(RootWidgetClass))
		{
			UWidget* Root = BP->WidgetTree->ConstructWidget<UWidget>(RootWidgetPanel);
			BP->WidgetTree->RootWidget = Root;
			BP->OnVariableAdded(Root->GetFName());
		}
	}

	BP->bCanCallInitializedWithoutPlayerContext = GetDefault<UUMGEditorProjectSettings>()->bCanCallInitializedWithoutPlayerContext;

	{
		IUMGEditorModule::FWidgetBlueprintCreatedArgs Args;
		Args.ParentClass = ParentClass;
		Args.Blueprint = BP;

		IUMGEditorModule& UMGEditor = FModuleManager::LoadModuleChecked<IUMGEditorModule>("UMGEditor");
		UMGEditor.OnWidgetBlueprintCreated().Broadcast(Args);
	}

	if (bRegisterAndCompile)
	{
		BP->MarkPackageDirty();
		FKismetEditorUtilities::CompileBlueprint(BP);
		FAssetRegistryModule::AssetCreated(BP);
	}

	return BP;
}

bool UWidgetBlueprintEditorSubsystem::CanAddToParent(UWidgetBlueprint* WidgetBlueprint, UWidget* ParentWidget, FText& OutErrorMessage)
{
	if (ParentWidget && WidgetBlueprint->WidgetTree->FindWidget(ParentWidget->GetFName()) != ParentWidget)
	{
		OutErrorMessage = LOCTEXT("ParentNotInBlueprint", "Parent widget is not in the widget blueprint's widget tree.");
		return false;
	}

	FWidgetBlueprintEditor* BlueprintEditor = Private::GetWidgetBlueprintEditorIfOpen(WidgetBlueprint);
	UWidget* ParentPreviewWidget = Private::GetPreviewWidgetFromTemplate(BlueprintEditor, ParentWidget);

	if (ParentPreviewWidget && ParentPreviewWidget->IsLockedInDesigner())
	{
		OutErrorMessage = LOCTEXT("LockedWidget", "Widget is locked.");
		return false;
	}

	if (ParentWidget)
	{
		UPanelWidget* NewParent = Cast<UPanelWidget>(ParentWidget);
		if (!NewParent)
		{
			OutErrorMessage = LOCTEXT("CantHaveChildren", "Widget can't have children.");
			return false;
		}

		if (!NewParent->CanAddMoreChildren())
		{
			OutErrorMessage = LOCTEXT("NoAdditionalChildren", "Widget can't accept additional children.");
			return false;
		}
	}
	else if (WidgetBlueprint->WidgetTree->RootWidget != nullptr)
	{
		OutErrorMessage = LOCTEXT("CantHaveChildren", "Widget can't have children.");
		return false;
	}

	return true;
}

UWidget* UWidgetBlueprintEditorSubsystem::CreateWidgetFromAsset(UWidgetBlueprint* WidgetBlueprint, const FAssetData& AssetData, UWidgetTree* RootWidgetTree, FText& OutErrorMessage)
{
	if (!WidgetBlueprint)
	{
		OutErrorMessage = LOCTEXT("InvalidWidgetBlueprint", "Widget blueprint is invalid. Can't construct a widget without a widget blueprint");
		return nullptr;
	}
	 
	RootWidgetTree = RootWidgetTree ? RootWidgetTree : WidgetBlueprint->WidgetTree.Get();

	if (!ensure(RootWidgetTree))
	{
		OutErrorMessage = LOCTEXT("InvalidWidgetTree", "Widget tree is invalid. Can't construct a widget without a widget tree");
		return nullptr;
	}

	UWidget* Widget = nullptr;

	bool CodeClass = AssetData.AssetClassPath == FTopLevelAssetPath(TEXT("/Script/CoreUObject"), TEXT("Class"));
	FString ClassName = CodeClass ? AssetData.GetObjectPathString() : AssetData.AssetClassPath.ToString();
	UClass* AssetClass = FindObject<UClass>(nullptr, *ClassName);

	if (!AssetClass)
	{
		ensure(false);
		OutErrorMessage = LOCTEXT("InvalidWidgetClass", "Can't export a valid class from the asset. Widget won't be constructed");
		return nullptr;
	}

	if (FWidgetTemplateBlueprintClass::Supports(AssetClass))
	{
		// Allows a UMG Widget Blueprint to be dragged from the Content Browser to another Widget Blueprint...as long as we're not trying to place a
		// blueprint inside itself.
		FString BlueprintPath = WidgetBlueprint->GetPathName();
		if (BlueprintPath != AssetData.GetSoftObjectPath().ToString())
		{
			Widget = FWidgetTemplateBlueprintClass(AssetData).Create(RootWidgetTree);
		}
	}
	else if (CodeClass && AssetClass && AssetClass->IsChildOf(UWidget::StaticClass()))
	{
		Widget = FWidgetTemplateClass(AssetClass).Create(RootWidgetTree);
	}
	else if (FWidgetTemplateImageClass::Supports(AssetClass))
	{
		Widget = FWidgetTemplateImageClass(AssetData).Create(RootWidgetTree);
	}
	else
	{
		OutErrorMessage = LOCTEXT("UnsupportedAssetClass", "Can't construct a widget using the passed class because it is unsupported.");
	}

	// Check to make sure that this widget can be added to the current blueprint
	if (Cast<UUserWidget>(Widget) && !WidgetBlueprint->IsWidgetFreeFromCircularReferences(Cast<UUserWidget>(Widget)))
	{
		RemoveTransientWidgetFromTree(WidgetBlueprint, Widget);
		OutErrorMessage = LOCTEXT("CircularDependencyWidget", "Circular dependency detected. Can't construct a widget in the widget blueprint");
		return nullptr;
	}

	return Widget;
}

UWidget* UWidgetBlueprintEditorSubsystem::CreateWidgetFromClass(UWidgetBlueprint* WidgetBlueprint, TSubclassOf<UWidget> WidgetClass, bool bCreatedFromPalette, FText& OutErrorMessage)
{
	if (!WidgetBlueprint)
	{
		OutErrorMessage = LOCTEXT("InvalidWidgetBlueprint", "Widget blueprint is invalid. Can't construct a widget without a widget blueprint");
		return nullptr;
	}

	if (!ensure(WidgetBlueprint->WidgetTree))
	{
		OutErrorMessage = LOCTEXT("InvalidWidgetTree", "Widget tree is invalid. Can't construct a widget without a widget tree");
		return nullptr;
	}

	if (!WidgetClass)
	{
		OutErrorMessage = LOCTEXT("NullWidgetClass", "Widget class is invalid. Can't construct a widget without a class");
		return nullptr;
	}

	if (WidgetClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated))
	{
		OutErrorMessage = LOCTEXT("AbstractOrDeprecatedWidgetClass", "Can't construct a widget from an abstract or deprecated class.");
		return nullptr;
	}

	UWidget* NewWidget = WidgetBlueprint->WidgetTree->ConstructWidget<UWidget>(WidgetClass);

	if (bCreatedFromPalette)
	{
		NewWidget->CreatedFromPalette();
	}

	if (UUserWidget* NewUserWidget = Cast<UUserWidget>(NewWidget))
	{
		if (!WidgetBlueprint->IsWidgetFreeFromCircularReferences(NewUserWidget))
		{
			RemoveTransientWidgetFromTree(WidgetBlueprint, NewWidget);
			OutErrorMessage = LOCTEXT("CircularDependencyWidget", "Circular dependency detected. Can't construct a widget in the widget blueprint");
			return nullptr;
		}
	}

	return NewWidget;
}

bool UWidgetBlueprintEditorSubsystem::AddWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* NewWidget, UWidget* ParentWidget, int32 ChildIndex, FText& OutErrorMessage)
{
	if (!WidgetBlueprint)
	{
		OutErrorMessage = LOCTEXT("NoWidgetBlueprint", "Can't add widget without a valid WidgetBlueprint to add to.");
		return false;
	}

	if (!NewWidget)
	{
		OutErrorMessage = LOCTEXT("NoWidget", "The widget instance to add is not valid.");
		return false;
	}

	if (!CanAddToParent(WidgetBlueprint, ParentWidget, OutErrorMessage))
	{
		RemoveTransientWidgetFromTree(WidgetBlueprint, NewWidget);
		return false;
	}

	// Are we adding to the root?
	if (!ParentWidget && WidgetBlueprint->WidgetTree->RootWidget == nullptr)
	{
		// TODO UMG Allow showing a preview of this.
		FScopedTransaction Transaction(LOCTEXT("AddWidgetFromTemplate", "Add Widget"));

		WidgetBlueprint->WidgetTree->SetFlags(RF_Transactional);
		WidgetBlueprint->WidgetTree->Modify();
		WidgetBlueprint->WidgetTree->RootWidget = NewWidget;
		WidgetBlueprint->OnVariableAdded(NewWidget->GetFName());
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);

		return true;
	}
	// Are we adding to a panel?
	else if (UPanelWidget* Parent = Cast<UPanelWidget>(ParentWidget))
	{
		FScopedTransaction Transaction(LOCTEXT("AddWidgetFromTemplate", "Add Widget"));

		WidgetBlueprint->WidgetTree->SetFlags(RF_Transactional);
		WidgetBlueprint->WidgetTree->Modify();

		Parent->SetFlags(RF_Transactional);
		Parent->Modify();
		UPanelSlot* NewSlot = nullptr;
		if (ChildIndex > -1)
		{
			NewSlot = Parent->InsertChildAt(ChildIndex, NewWidget);
		}
		else
		{
			NewSlot = Parent->AddChild(NewWidget);
		}
		check(NewSlot);

		WidgetBlueprint->OnVariableAdded(NewWidget->GetFName());

		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);
		return true;
	}

	return false;
}

bool UWidgetBlueprintEditorSubsystem::IsParentChildCycleFree(UWidgetBlueprint* WidgetBlueprint, UWidget* ChildWidget, UWidget* ParentWidget)
{
	if (!WidgetBlueprint || !ChildWidget || !ParentWidget)
	{
		return true;
	}

	// A widget cannot be its own parent; the walk below only visits descendants.
	if (ParentWidget == ChildWidget)
	{
		return false;
	}

	bool bFoundParentInChildSet = false;
	WidgetBlueprint->WidgetTree->ForWidgetAndChildren(ChildWidget, [&](UWidget* Widget) {
		if (ParentWidget == Widget)
		{
			bFoundParentInChildSet = true;
		}
		});

	return !bFoundParentInChildSet;
}

void UWidgetBlueprintEditorSubsystem::ImportPropertiesFromText(
	UPanelSlot* Slot, const UClass* SourceSlotClass, const TMap<FName, FString>& ExportedProperties)
{
	if (!Slot || !SourceSlotClass)
	{
		return;
	}

	auto GetPropertyEnum = [](const FProperty* Property) -> const UEnum*
	{
		if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			return EnumProperty->GetEnum();
		}
		if (const FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
		{
			return ByteProperty->Enum;
		}
		return nullptr;
	};

	// The one editable property of Class typed as Enum, or null when there is none or more than one
	auto FindUniqueEnumProperty = [&GetPropertyEnum](const UClass* Class, const UEnum* Enum) -> const FProperty*
	{
		const FProperty* Found = nullptr;
		for (TFieldIterator<FProperty> PropertyIt(Class); PropertyIt; ++PropertyIt)
		{
			if (PropertyIt->HasAllPropertyFlags(CPF_Edit) && GetPropertyEnum(*PropertyIt) == Enum)
			{
				if (Found)
				{
					return nullptr;
				}
				Found = *PropertyIt;
			}
		}
		return Found;
	};

	// Slot classes name alignment differently (USafeZoneSlot::HAlign, UOverlaySlot::HorizontalAlignment), so unmatched enums match by type
	TMap<FName, FString> SlotProperties = ExportedProperties;
	for (const TPair<FName, FString>& Exported : ExportedProperties)
	{
		if (FindFProperty<FProperty>(Slot->GetClass(), Exported.Key))
		{
			continue;
		}
		const UEnum* Enum = GetPropertyEnum(FindFProperty<FProperty>(SourceSlotClass, Exported.Key));
		const FProperty* TargetProperty =
			Enum && FindUniqueEnumProperty(SourceSlotClass, Enum) ? FindUniqueEnumProperty(Slot->GetClass(), Enum) : nullptr;
		if (TargetProperty && !SlotProperties.Contains(TargetProperty->GetFName()))
		{
			SlotProperties.Add(TargetProperty->GetFName(), Exported.Value);
		}
	}
	FWidgetBlueprintEditorUtils::ImportPropertiesFromText(Slot, SlotProperties);
}

bool UWidgetBlueprintEditorSubsystem::MoveWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, UPanelWidget* NewParent, int32 ChildIndex, FText& OutErrorMessage)
{
	if (!WidgetBlueprint || !Widget || !NewParent)
	{
		OutErrorMessage = LOCTEXT("CantMoveWidgetWithoutValidParameters", "A valid widget instance, parent instance, and widget blueprint is required to move a widget.");
		return false;
	}

	if (WidgetBlueprint->WidgetTree->FindWidget(Widget->GetFName()) != Widget)
	{
		OutErrorMessage = LOCTEXT("CantMoveWidgetNotInBlueprint", "Widget is not in the widget blueprint's widget tree. Widgets can only move within one widget blueprint.");
		return false;
	}

	if (!CanAddToParent(WidgetBlueprint, NewParent, OutErrorMessage))
	{
		return false;
	}

	if (!IsParentChildCycleFree(WidgetBlueprint, Widget, NewParent))
	{
		OutErrorMessage = LOCTEXT("CantMakeWidgetChildOfItsChildren", "Can't make widget a child of its children.");
		return false;
	}

	NewParent->SetFlags(RF_Transactional);
	NewParent->Modify();

	Widget->SetFlags(RF_Transactional);
	Widget->Modify();
	if (ChildIndex > -1)
	{
		// If we're inserting at an index, and the widget we're moving is already
		// in the hierarchy before the point we're moving it to, we need to reduce the index
		// count by one, because the whole set is about to be shifted when it's removed.
		const bool bInsertInSameParent = Widget->GetParent() == NewParent;
		const bool bNeedToDropIndex = NewParent->GetChildIndex(Widget) < ChildIndex;

		if (bInsertInSameParent && bNeedToDropIndex)
		{
			ChildIndex = ChildIndex - 1;
		}
	}

	// We don't know if this widget is being removed from a named slot and RemoveFromParent is not enough to take care of this
	UWidget* NamedSlotHostWidget = FWidgetBlueprintEditorUtils::FindNamedSlotHostWidgetForContent(Widget, WidgetBlueprint->WidgetTree);
	if (NamedSlotHostWidget != nullptr)
	{
		if (TScriptInterface<INamedSlotInterface> NamedSlotHost = TScriptInterface<INamedSlotInterface>(NamedSlotHostWidget))
		{
			NamedSlotHostWidget->SetFlags(RF_Transactional);
			NamedSlotHostWidget->Modify();
			FWidgetBlueprintEditorUtils::RemoveNamedSlotHostContent(Widget, NamedSlotHost);
		}
	}

	// If this widget inherits from another one, we can't access the inherited named slots by traversing the widget tree from its root.
	// So we have to look at the NamedSlotBindings to find a named slot for the moved content.
	else if (WidgetBlueprint->ParentClass && WidgetBlueprint->ParentClass != UUserWidget::StaticClass())
	{
		TArray<FName> SlotNames;
		WidgetBlueprint->WidgetTree->GetSlotNames(SlotNames);
		for (FName SlotName : SlotNames)
		{
			if (UWidget* SlotContent = WidgetBlueprint->WidgetTree->GetContentForSlot(SlotName))
			{
				if (SlotContent == Widget)
				{
					WidgetBlueprint->WidgetTree->SetContentForSlot(SlotName, nullptr);
				}
			}
		}
	}

	const FName OriginalWidgetName = Widget->GetFName();
	UPanelWidget* OriginalParent = Widget->GetParent();
	UWidgetBlueprint* OriginalBP = nullptr;

	// The widget's parent is changing
	if (OriginalParent != NewParent)
	{
		NewParent->SetFlags(RF_Transactional);
		NewParent->Modify();

		WidgetBlueprint->WidgetTree->SetFlags(RF_Transactional);
		WidgetBlueprint->WidgetTree->Modify();

		UWidgetTree* OriginalWidgetTree = Cast<UWidgetTree>(Widget->GetOuter());

		if (OriginalWidgetTree != nullptr && UWidgetTree::TryMoveWidgetToNewTree(Widget, WidgetBlueprint->WidgetTree))
		{
			OriginalWidgetTree->SetFlags(RF_Transactional);
			OriginalWidgetTree->Modify();

			OriginalBP = OriginalWidgetTree->GetTypedOuter<UWidgetBlueprint>();
		}
	}

	TMap<FName, FString> ExportedSlotProperties;
	FWidgetBlueprintEditorUtils::ExportPropertiesToText(Widget->Slot, ExportedSlotProperties);
	const UClass* OldSlotClass = Widget->Slot ? Widget->Slot->GetClass() : nullptr;

	Widget->RemoveFromParent();

	if (OriginalBP != nullptr && OriginalBP != WidgetBlueprint)
	{
		OriginalBP->OnVariableRemoved(OriginalWidgetName);
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(OriginalBP);
	}

	UPanelSlot* NewSlot = nullptr;
	if (ChildIndex > -1)
	{
		NewSlot = NewParent->InsertChildAt(ChildIndex, Widget);
		ChildIndex = ChildIndex + 1;
	}
	else
	{
		NewSlot = NewParent->AddChild(Widget);
	}
	check(NewSlot);

	if (OriginalBP != nullptr && OriginalBP != WidgetBlueprint)
	{
		WidgetBlueprint->OnVariableAdded(Widget->GetFName());
	}

	// Import the old slot properties
	ImportPropertiesFromText(NewSlot, OldSlotClass, ExportedSlotProperties);

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);

	return true;
}

bool UWidgetBlueprintEditorSubsystem::RemoveWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, FText& OutErrorMessage)
{
	if (!WidgetBlueprint || !Widget)
	{
		OutErrorMessage = LOCTEXT("CantRemoveWidgetWithoutValidParameters", "A valid widget instance and widget blueprint is required to remove a widget.");
		return false;
	}

	UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;
	if (!ensure(WidgetTree))
	{
		OutErrorMessage = LOCTEXT("CantRemoveWidgetWithInvalidWidgetTree", "Widget tree is invalid. Can't remove a widget without a widget tree");
		return false;
	}

	if (WidgetTree->FindWidget(Widget->GetFName()) != Widget)
	{
		OutErrorMessage = LOCTEXT("CantRemoveWidgetNotInBlueprint", "Widget not found in blueprint");
		return false;
	}

	FWidgetBlueprintEditorUtils::DeleteWidgets(WidgetBlueprint, { Widget }, FWidgetBlueprintEditorUtils::EDeleteWidgetWarningType::DeleteSilently);
	return true;
}

FUMGWidgetInfo UWidgetBlueprintEditorSubsystem::RenameWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, const FString& NewDisplayName)
{
	if (!WidgetBlueprint || !Widget)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("RenameWidget: WidgetBlueprint and Widget are required."));
		return FUMGWidgetInfo();
	}

	if (!WidgetBlueprint->WidgetTree || WidgetBlueprint->WidgetTree->FindWidget(Widget->GetFName()) != Widget)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("RenameWidget: Widget does not belong to WidgetBlueprint. The passed widget must be in the widget blueprint's tree."));
		return FUMGWidgetInfo();
	}

	FText OutErrorMessage;
	if (!UWidgetBlueprintEditorSubsystem::VerifyWidgetRename(WidgetBlueprint, Widget, FText::FromString(NewDisplayName), OutErrorMessage))
	{
		UKismetSystemLibrary::RaiseScriptError(OutErrorMessage.ToString());
		return FUMGWidgetInfo();
	}

	if (!UWidgetBlueprintEditorSubsystem::RenameWidgetInternal(WidgetBlueprint, Widget, NewDisplayName))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("RenameWidget: Failed to rename widget to '%s'."), *NewDisplayName));
		return FUMGWidgetInfo();
	}

	return UWidgetBlueprintEditorSubsystem::GetWidgetInfo(Widget, Widget->GetParent());
}

bool UWidgetBlueprintEditorSubsystem::RenameWidgetInternal(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, const FString& NewDisplayName)
{
	if (!WidgetBlueprint || !Widget)
	{
		return false;
	}

	const FName OldObjectName = Widget->GetFName();

	bool bRenamed = false;

	TSharedPtr<INameValidatorInterface> NameValidator = MakeShareable(new FKismetNameValidator(WidgetBlueprint, OldObjectName));

	const FName NewFName = Private::SanitizeWidgetName(NewDisplayName, Widget->GetFName());

	bool bBindWidget = false;
	if (UClass* ParentClass = WidgetBlueprint->ParentClass)
	{
		FObjectPropertyBase* ExistingProperty = CastField<FObjectPropertyBase>(ParentClass->FindPropertyByName(NewFName));
		bBindWidget = ExistingProperty && FWidgetBlueprintEditorUtils::IsBindWidgetProperty(ExistingProperty) && Widget->IsA(ExistingProperty->PropertyClass);
	}

	// NewName should be already validated. But one must make sure that NewTemplateName is also unique.
	const bool bUniqueNameForTemplate = (EValidatorResult::Ok == NameValidator->IsValid(NewFName) || bBindWidget);
	if (bUniqueNameForTemplate)
	{
		// Stringify the FNames
		const FString NewNameStr = NewFName.ToString();
		const FString OldNameStr = OldObjectName.ToString();

		const FScopedTransaction Transaction(LOCTEXT("RenameWidget", "Rename Widget"));

		// Rename Template
		WidgetBlueprint->Modify();
		Widget->Modify();

		WidgetBlueprint->OnVariableRenamed(OldObjectName, NewFName);

		FWidgetBlueprintEditor* BlueprintEditor = Private::GetWidgetBlueprintEditorIfOpen(WidgetBlueprint);

		if (BlueprintEditor)
		{
			// Rename Preview before renaming the template widget so the preview widget can be found
			UWidget* WidgetPreview = BlueprintEditor->GetReferenceFromTemplate(Widget).GetPreview();
			if (WidgetPreview)
			{
				WidgetPreview->SetDisplayLabel(NewDisplayName);
				WidgetPreview->Rename(*NewNameStr);
			}

			if (!WidgetPreview || WidgetPreview != Widget)
			{
				// Find and update all variable references in the graph
				Widget->SetDisplayLabel(NewDisplayName);
				Widget->Rename(*NewNameStr);
			}
		}
		else
		{
			Widget->SetDisplayLabel(NewDisplayName);
			Widget->Rename(*NewNameStr);
		}
#if UE_HAS_WIDGET_GENERATED_BY_CLASS
		// When a widget gets renamed we need to check any existing blueprint getters that may be placed
		// in the graphs to fix up their state
		if (Widget->bIsVariable)
		{
			TArray<UEdGraph*> AllGraphs;
			WidgetBlueprint->GetAllGraphs(AllGraphs);

			for (const UEdGraph* CurrentGraph : AllGraphs)
			{
				TArray<UK2Node_Variable*> GraphNodes;
				CurrentGraph->GetNodesOfClass(GraphNodes);

				for (UK2Node_Variable* CurrentNode : GraphNodes)
				{
					UClass* SelfClass = WidgetBlueprint->GeneratedClass;
					UClass* VariableParent = CurrentNode->VariableReference.GetMemberParentClass(SelfClass);

					if (SelfClass == VariableParent)
					{
						// Reconstruct this node in order to give it orphan pins and invalidate any 
						// connections that will no longer be valid
						if (NewFName == CurrentNode->GetVarName())
						{
							UEdGraphPin* ValuePin = CurrentNode->GetValuePin();
							ValuePin->Modify();
							CurrentNode->Modify();

							// Make the old pin an orphan and add a new pin of the proper type
							UEdGraphPin* NewPin = CurrentNode->CreatePin(
								ValuePin->Direction,
								ValuePin->PinType.PinCategory,
								ValuePin->PinType.PinSubCategory,
								Widget->WidgetGeneratedByClass.Get(),	// This generated object is what needs to patched up
								NewFName
							);

							ValuePin->bOrphanedPin = true;
						}
					}
				}
			}
		}
#endif

		// Replace the Desired focus Widget name if it match the renamed widget
		FWidgetBlueprintEditorUtils::ReplaceDesiredFocus(WidgetBlueprint, OldObjectName, NewFName);

		// Find and update all binding references in the widget blueprint
		for (FDelegateEditorBinding& Binding : WidgetBlueprint->Bindings)
		{
			if (Binding.ObjectName == OldNameStr)
			{
				Binding.ObjectName = NewNameStr;
			}
		}

		// Update widget blueprint names
		for (UWidgetAnimation* WidgetAnimation : WidgetBlueprint->Animations)
		{
			for (FWidgetAnimationBinding& AnimBinding : WidgetAnimation->AnimationBindings)
			{
				if (AnimBinding.WidgetName == OldObjectName)
				{
					AnimBinding.WidgetName = NewFName;

					WidgetAnimation->MovieScene->Modify();

					if (AnimBinding.SlotWidgetName == NAME_None)
					{
						FMovieScenePossessable* Possessable = WidgetAnimation->MovieScene->FindPossessable(AnimBinding.AnimationGuid);
						if (Possessable)
						{
							Possessable->SetName(NewFName.ToString());
						}
					}
					else
					{
						break;
					}
				}
			}
		}

		// Update any explicit widget bindings.
		WidgetBlueprint->WidgetTree->ForEachWidget([OldObjectName, NewFName](UWidget* Widget) {
			if (Widget->Navigation)
			{
				Widget->Navigation->SetFlags(RF_Transactional);
				Widget->Navigation->Modify();
				Widget->Navigation->TryToRenameBinding(OldObjectName, NewFName);
			}
			});

		// If we use Components, make sure to remane the target.
		FUIComponentUtils::OnWidgetRenamed(BlueprintEditor, WidgetBlueprint, OldObjectName, NewFName);

		// Validate child blueprints and adjust variable names to avoid a potential name collision
		FBlueprintEditorUtils::ValidateBlueprintChildVariables(WidgetBlueprint, NewFName);

		// Refresh references and flush editors
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);

		// Update Variable References and
		// Update Event References to member variables
		FBlueprintEditorUtils::ReplaceVariableReferences(WidgetBlueprint, OldObjectName, NewFName);

		// Update graph references of omponent variable names ("ComponentName_WidgetName").
		// Must run after MarkBlueprintAsStructurallyModified to avoid BroadcastChanged() reverting changes.
		FUIComponentUtils::ReplaceComponentVariableReferences(WidgetBlueprint, OldObjectName, NewFName);

		bRenamed = true;
	}

	return bRenamed;
}

void UWidgetBlueprintEditorSubsystem::ToggleWidgetAsVariable(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, bool bIsVariable, bool bMarkBlueprintModified)
{
	if (!WidgetBlueprint || !Widget)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("ToggleWidgetAsVariable: WidgetBlueprint and Widget are required."));
		return;
	}

	if (WidgetBlueprint->WidgetTree->FindWidget(Widget->GetFName()) != Widget)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("ToggleWidgetAsVariable: Widget '%s' does not belong to WidgetBlueprint '%s'. The passed widget must be in the widget blueprint's tree."), *GetNameSafe(Widget), *WidgetBlueprint->GetName()));
		return;
	}

	if (Widget->bIsVariable == bIsVariable)
	{
		return;
	}

	WidgetBlueprint->Modify();
	Widget->bIsVariable = bIsVariable;

	if (bMarkBlueprintModified)
	{
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);
	}
}

bool UWidgetBlueprintEditorSubsystem::BindToEventProperty(UWidgetBlueprint* WidgetBlueprint, FName EventName, FName PropertyName, UClass* PropertyClass, bool bShouldJumpToNode, FText& OutErrorMessage)
{
	if (!WidgetBlueprint)
	{
		OutErrorMessage = LOCTEXT("BindToEventProperty_NullBlueprint", "BindToEventProperty: WidgetBlueprint is required.");
		return false;
	}

	if (EventName.IsNone() || PropertyName.IsNone())
	{
		OutErrorMessage = LOCTEXT("BindToEventProperty_MissingNames", "BindToEventProperty: EventName and PropertyName are required.");
		return false;
	}

	if (!PropertyClass)
	{
		OutErrorMessage = LOCTEXT("BindToEventProperty_NullPropertyClass", "BindToEventProperty: a valid PropertyClass for the widget is required.");
		return false;
	}

	FObjectProperty* VariableProperty = FindFProperty<FObjectProperty>(WidgetBlueprint->SkeletonGeneratedClass, PropertyName);
	if (!VariableProperty)
	{
		OutErrorMessage = FText::Format(
			LOCTEXT("BindToEventProperty_VariableNotFound", "BindToEventProperty: Failed to find widget variable named '{0}' in widget blueprint '{1}'."),
			FText::FromName(PropertyName), FText::FromString(WidgetBlueprint->GetName()));
		return false;
	}

	if (const UK2Node_ComponentBoundEvent* ExistingNode = FKismetEditorUtilities::FindBoundEventForComponent(WidgetBlueprint, EventName, VariableProperty->GetFName()))
	{
		if (bShouldJumpToNode)
		{
			FKismetEditorUtilities::BringKismetToFocusAttentionOnObject(ExistingNode);
			return false;
		}

		OutErrorMessage = FText::Format(
			LOCTEXT("BindToEventProperty_AlreadyBound", "BindToEventProperty: The event '{0}' is already bound on widget '{1}' in widget blueprint '{2}'."),
			FText::FromName(EventName), FText::FromName(PropertyName), FText::FromString(WidgetBlueprint->GetName()));
		return false;
	}

	FMulticastDelegateProperty* DelegateProperty = FindFProperty<FMulticastDelegateProperty>(PropertyClass, EventName);
	if (!DelegateProperty)
	{
		OutErrorMessage = FText::Format(
			LOCTEXT("BindToEventProperty_DelegateNotFound", "BindToEventProperty: An event named '{0}' must exist on widget '{1}' in widget blueprint '{2}'."),
			FText::FromName(EventName), FText::FromName(PropertyName), FText::FromString(WidgetBlueprint->GetName()));
		return false;
	}

	FKismetEditorUtilities::CreateNewBoundEventForClass(PropertyClass, EventName, WidgetBlueprint, VariableProperty, bShouldJumpToNode);
	return true;
}

void UWidgetBlueprintEditorSubsystem::FixupWidgetBlueprintReferences(UWidgetBlueprint* WidgetBlueprint, UClass* OldClass, UClass* NewWidgetClass, FName VariableName)
{
	if (OldClass != NewWidgetClass)
	{
		TArray<UEdGraph*> AllGraphs;
		WidgetBlueprint->GetAllGraphs(AllGraphs);

		// Phase 1: Forward BFS from the variable's Get nodes.  Follow the widget
		// reference through reroutes and casts, retargeting function calls and
		// property accesses whose MemberParent / TargetType is the old class.
		TArray<UEdGraphPin*> Worklist;

		for (UEdGraph* Graph : AllGraphs)
		{
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (UK2Node_VariableGet* VarGet = Cast<UK2Node_VariableGet>(Node))
				{
					if (VarGet->VariableReference.IsSelfContext() && VarGet->GetVarName() == VariableName)
					{
						if (UEdGraphPin* ValuePin = VarGet->GetValuePin())
						{
							Worklist.Append(ValuePin->LinkedTo);
						}
					}
				}
			}
		}

		FText MissingReason;
		TSet<UEdGraphNode*> VisitedNodes;

		for (int32 WorkIdx = 0; WorkIdx < Worklist.Num(); ++WorkIdx)
		{
			UEdGraphNode* Node = Worklist[WorkIdx]->GetOwningNode();

			bool bAlreadyVisited = false;
			VisitedNodes.Add(Node, &bAlreadyVisited);
			if (bAlreadyVisited)
			{
				continue;
			}

			if (UK2Node_Knot* Knot = Cast<UK2Node_Knot>(Node))
			{
				// Reroute — follow through.
				if (Knot->GetOutputPin())
				{
					Worklist.Append(Knot->GetOutputPin()->LinkedTo);
				}
			}
			else if (UK2Node_DynamicCast* CastNode = Cast<UK2Node_DynamicCast>(Node))
			{
				if (CastNode->TargetType == OldClass)
				{
					CastNode->TargetType = NewWidgetClass;
				}
				// Follow through the cast result — the value is the same widget.
				if (UEdGraphPin* CastResult = CastNode->GetCastResultPin())
				{
					Worklist.Append(CastResult->LinkedTo);
				}
			}
			else if (UK2Node_GetArrayItem* GetItem = Cast<UK2Node_GetArrayItem>(Node))
			{
				// Pure pass-through: array element retains the widget's type.
				if (UEdGraphPin* ResultPin = GetItem->GetResultPin())
				{
					Worklist.Append(ResultPin->LinkedTo);
				}
			}
			else if (UK2Node_Select* SelectNode = Cast<UK2Node_Select>(Node))
			{
				// The Select's return value is the same widget as the chosen option.
				if (UEdGraphPin* ReturnPin = SelectNode->GetReturnValuePin())
				{
					Worklist.Append(ReturnPin->LinkedTo);
				}
			}
			else if (Cast<UK2Node_StructMemberGet>(Node) != nullptr)
			{
				for (UEdGraphPin* Pin : Node->Pins)
				{
					if (Pin->Direction == EGPD_Output && Pin->PinType.PinSubCategoryObject.Get() == OldClass)
					{
						Worklist.Append(Pin->LinkedTo);
					}
				}
			}
			else if (UK2Node_CallFunction* CallNode = Cast<UK2Node_CallFunction>(Node))
			{
				if (CallNode->FunctionReference.GetMemberParentClass() == OldClass)
				{
					if (DoesFunctionExistInClass(NewWidgetClass, CallNode->GetTargetFunction(), MissingReason))
					{
						CallNode->FunctionReference.SetExternalMember(CallNode->FunctionReference.GetMemberName(), NewWidgetClass);
					}
					else
					{
						UE_LOGF(LogUMGEditor, Warning, "Invalid Widget Blueprint Reference: Function '%ls' on node '%ls' has no compatible counterpart on class '%ls': %ls",
							*CallNode->FunctionReference.GetMemberName().ToString(),
							*CallNode->GetNodeTitle(ENodeTitleType::ListView).ToString(),
							*NewWidgetClass->GetName(),
							*MissingReason.ToString());
					}
					MissingReason = FText::GetEmpty();
				}
			}
			else if (UK2Node_BaseMCDelegate* DelegateNode = Cast<UK2Node_BaseMCDelegate>(Node))
			{
				// Covers UK2Node_AddDelegate, CallDelegate, RemoveDelegate, ClearDelegate, AssignDelegate.
				if (DelegateNode->DelegateReference.GetMemberParentClass() == OldClass)
				{
					// Multicast delegate properties on a widget appear as FMulticastDelegateProperty,
					// so the property compatibility check is the right shape here.
					if (DoesPropertyExistInClass(NewWidgetClass, DelegateNode->GetProperty(), MissingReason))
					{
						DelegateNode->DelegateReference.SetExternalMember(DelegateNode->DelegateReference.GetMemberName(), NewWidgetClass);
					}
					else
					{
						UE_LOGF(LogUMGEditor, Warning, "Invalid Widget Blueprint Reference: Delegate '%ls' on node '%ls' has no compatible counterpart on class '%ls': %ls",
							*DelegateNode->DelegateReference.GetMemberName().ToString(),
							*DelegateNode->GetNodeTitle(ENodeTitleType::ListView).ToString(),
							*NewWidgetClass->GetName(),
							*MissingReason.ToString());
					}
					MissingReason = FText::GetEmpty();
				}
			}
			else if (UK2Node_Variable* VarNode = Cast<UK2Node_Variable>(Node))
			{
				if (!VarNode->VariableReference.IsSelfContext() &&
					!VarNode->VariableReference.IsLocalScope() &&
					VarNode->VariableReference.GetMemberParentClass() == OldClass)
				{
					if (DoesPropertyExistInClass(NewWidgetClass, VarNode->GetPropertyForVariable(), MissingReason))
					{
						VarNode->VariableReference.SetExternalMember(VarNode->VariableReference.GetMemberName(), NewWidgetClass);
					}
					else
					{
						UE_LOGF(LogUMGEditor, Warning, "Invalid Widget Blueprint Reference: Property '%ls' on node '%ls' has no compatible counterpart on class '%ls': %ls",
							*VarNode->VariableReference.GetMemberName().ToString(),
							*VarNode->GetNodeTitle(ENodeTitleType::ListView).ToString(),
							*NewWidgetClass->GetName(),
							*MissingReason.ToString());
					}
					MissingReason = FText::GetEmpty();
				}
			}
		}

		// Phase 2: Handle nodes that reference the variable by name rather than
		// through pin connections (no graph traversal needed).
		for (UEdGraph* Graph : AllGraphs)
		{
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (UK2Node_ComponentBoundEvent* EventNode = Cast<UK2Node_ComponentBoundEvent>(Node))
				{
					if (EventNode->ComponentPropertyName == VariableName && OldClass->IsChildOf(EventNode->DelegateOwnerClass))
					{
						if (DoesPropertyExistInClass(NewWidgetClass, EventNode->GetTargetDelegateProperty(), MissingReason))
						{
							EventNode->DelegateOwnerClass = NewWidgetClass;
						}
						else
						{
							UE_LOGF(LogUMGEditor, Warning, "Invalid Widget Blueprint Reference: Bound-event delegate '%ls' on node '%ls' has no compatible counterpart on class '%ls': %ls",
								*EventNode->DelegatePropertyName.ToString(),
								*EventNode->GetNodeTitle(ENodeTitleType::ListView).ToString(),
								*NewWidgetClass->GetName(),
								*MissingReason.ToString());

							// Clear out the name so that the event node doesn't attempt to attach to the new replacement widget
							EventNode->ComponentPropertyName = FName();
						}
						MissingReason = FText::GetEmpty();
					}
				}
				else if (UK2Node_CallFunctionOnMember* MemberCallNode = Cast<UK2Node_CallFunctionOnMember>(Node))
				{
					if (MemberCallNode->MemberVariableToCallOn.GetMemberName() == VariableName &&
						MemberCallNode->FunctionReference.GetMemberParentClass() == OldClass)
					{
						if (DoesFunctionExistInClass(NewWidgetClass, MemberCallNode->GetTargetFunction(), MissingReason))
						{
							MemberCallNode->FunctionReference.SetExternalMember(MemberCallNode->FunctionReference.GetMemberName(), NewWidgetClass);
						}
						else
						{
							UE_LOGF(LogUMGEditor, Warning, "Invalid Widget Blueprint Reference: Function '%ls' on node '%ls' has no compatible counterpart on class '%ls': %ls",
								*MemberCallNode->FunctionReference.GetMemberName().ToString(),
								*MemberCallNode->GetNodeTitle(ENodeTitleType::ListView).ToString(),
								*NewWidgetClass->GetName(),
								*MissingReason.ToString());
						}
						MissingReason = FText::GetEmpty();
					}
				}
			}
		}
	}

	FBlueprintEditorUtils::RefreshAllNodes(WidgetBlueprint);
}

bool UWidgetBlueprintEditorSubsystem::ReplaceWidgetsWithTemplateClass(UWidgetBlueprint* BP, TSet<UWidget*> Widgets, TSharedPtr<FWidgetTemplateClass> TemplateClass, FWidgetBlueprintEditorUtils::EReplaceWidgetNamingMethod NewWidgetNamingMethod)
{
	TMap<FName, FName> ReplacedWidgetMap;

	bool bReplacedAll = true;
	for (UWidget* Item : Widgets)
	{
		BP->WidgetTree->SetFlags(RF_Transactional);
		BP->WidgetTree->Modify();

		UWidget* WidgetToReplace = Item;

		// If replacing a panel widget, then it must not have children or the replacement must also be a panel widget
		if (UPanelWidget* ExistingPanel = Cast<UPanelWidget>(WidgetToReplace))
		{
			if (ExistingPanel->GetChildrenCount() > 0 && !TemplateClass->GetWidgetClass()->IsChildOf(UPanelWidget::StaticClass()))
			{
				bReplacedAll = false;
				continue;
			}

			// A single-child replacement cannot take over several children; moving them would never finish.
			const UPanelWidget* TemplatePanelCDO = Cast<UPanelWidget>(TemplateClass->GetWidgetClass()->GetDefaultObject());
			if (ExistingPanel->GetChildrenCount() > 1 && TemplatePanelCDO && !TemplatePanelCDO->CanHaveMultipleChildren())
			{
				bReplacedAll = false;
				continue;
			}
		}

		UWidget* NewReplacementWidget = TemplateClass->Create(BP->WidgetTree);

		TMap<FName, FString> ExportedProperties;
		FWidgetBlueprintEditorUtils::ExportPropertiesToText(WidgetToReplace, ExportedProperties);
		FWidgetBlueprintEditorUtils::ImportPropertiesFromText(NewReplacementWidget, ExportedProperties);

		WidgetToReplace->SetFlags(RF_Transactional);
		WidgetToReplace->Modify();

		const FName OriginalWidgetName = WidgetToReplace->GetFName();

		// Look if the Widget to replace is inside a NamedSlot.
		if (TScriptInterface<INamedSlotInterface> NamedSlotHost = FWidgetBlueprintEditorUtils::FindNamedSlotHostForContent(WidgetToReplace, BP->WidgetTree))
		{
			const bool bDidReplace = FWidgetBlueprintEditorUtils::ReplaceNamedSlotHostContent(WidgetToReplace, NamedSlotHost, NewReplacementWidget);
			if (!bDidReplace)
			{
				bReplacedAll = false;
				continue;
			}
		}
		else if (UPanelWidget* CurrentParent = WidgetToReplace->GetParent())
		{
			CurrentParent->SetFlags(RF_Transactional);
			CurrentParent->Modify();
			const bool bDidReplace = CurrentParent->ReplaceChild(WidgetToReplace, NewReplacementWidget);
			if (!bDidReplace)
			{
				bReplacedAll = false;
				continue;
			}
		}
		else if (WidgetToReplace == BP->WidgetTree->RootWidget)
		{
			BP->WidgetTree->RootWidget = NewReplacementWidget;
		}
		else
		{
			bReplacedAll = false;
			continue;
		}

		NewReplacementWidget->SetFlags(RF_Transactional);
		NewReplacementWidget->Modify();

		if (UPanelWidget* ExistingPanel = Cast<UPanelWidget>(WidgetToReplace))
		{
			if (UPanelWidget* NewReplacementPanelWidget = Cast<UPanelWidget>(NewReplacementWidget))
			{
				while (ExistingPanel->GetChildrenCount() > 0)
				{
					UWidget* Widget = ExistingPanel->GetChildAt(0);
					Widget->SetFlags(RF_Transactional);
					Widget->Modify();

					// Preserve the child's slot properties as text so any properties shared with
					// the new slot type carry over. Properties unique to the old slot type are
					// silently dropped during import - that's the "as much as possible" semantic.
					TMap<FName, FString> ExportedSlotProperties;
					const UClass* OldSlotClass = Widget->Slot ? Widget->Slot->GetClass() : nullptr;
					if (Widget->Slot)
					{
						FWidgetBlueprintEditorUtils::ExportPropertiesToText(Widget->Slot, ExportedSlotProperties);
					}

					UPanelSlot* NewSlot = NewReplacementPanelWidget->AddChild(Widget);
					if (!NewSlot)
					{
						// The child stayed in the old panel; stop rather than retry it forever.
						bReplacedAll = false;
						break;
					}
					if (ExportedSlotProperties.Num() > 0)
					{
						ImportPropertiesFromText(NewSlot, OldSlotClass, ExportedSlotProperties);
					}
				}
			}
		}

		// We need to check before replacing because the Widget might be deleted, reseting the DesiredFocus
		const bool bReplacingDesiredFocus = FWidgetBlueprintEditorUtils::IsDesiredFocusWidget(BP, WidgetToReplace);

		FString ReplaceName = WidgetToReplace->GetName();
		const bool bCanKeepName = (NewWidgetNamingMethod == FWidgetBlueprintEditorUtils::EReplaceWidgetNamingMethod::MaintainNameAndReferencesForUnmatchingClass) ||
			(!WidgetToReplace->IsGeneratedName() && NewWidgetNamingMethod == FWidgetBlueprintEditorUtils::EReplaceWidgetNamingMethod::MaintainNameAndReferences
				&& ((WidgetToReplace->IsA<UPanelWidget>() && NewReplacementWidget->IsA<UPanelWidget>())
					|| WidgetToReplace->IsA(NewReplacementWidget->GetClass())
					|| NewReplacementWidget->IsA(WidgetToReplace->GetClass())));

		// Rename the removed widget to the transient package so that it doesn't conflict with the new widget if we try to keep the same name.
		FName TrashName = MakeUniqueObjectName(GetTransientPackage(), WidgetToReplace->GetClass(), *FString::Printf(TEXT("TRASH_%s"), *WidgetToReplace->GetName()));
		WidgetToReplace->Rename(*TrashName.ToString(), GetTransientPackage());

		// Rename the new Widget to maintain the current name if it's not a generic name
		if (NewWidgetNamingMethod == FWidgetBlueprintEditorUtils::EReplaceWidgetNamingMethod::MaintainNameAndReferences || NewWidgetNamingMethod == FWidgetBlueprintEditorUtils::EReplaceWidgetNamingMethod::MaintainNameAndReferencesForUnmatchingClass)
		{
			if (bCanKeepName)
			{
				ReplaceName = FWidgetBlueprintEditorUtils::FindNextValidName(BP->WidgetTree, ReplaceName);
				NewReplacementWidget->Rename(*ReplaceName, BP->WidgetTree);
			}

			// Preserve references to the widget if we haven't kept the same name
			if (OriginalWidgetName != NewReplacementWidget->GetFName())
			{
				BP->OnVariableRenamed(OriginalWidgetName, NewReplacementWidget->GetFName());
			}

			// Even if the name hasn't changed, we need to replace references since the type might have changed
			ReplacedWidgetMap.Add(OriginalWidgetName, NewReplacementWidget->GetFName());
		}
		else if (NewReplacementWidget->GetFName() != OriginalWidgetName)
		{
			BP->OnVariableRemoved(OriginalWidgetName);
			BP->OnVariableAdded(NewReplacementWidget->GetFName());
		}

		// Delete the widget that has been replaced
		FWidgetBlueprintEditorUtils::DeleteWidgets(BP, { Item }, FWidgetBlueprintEditorUtils::EDeleteWidgetWarningType::DeleteSilently);

		if (bReplacingDesiredFocus)
		{
			FWidgetBlueprintEditorUtils::SetDesiredFocus(BP, NewReplacementWidget->GetFName());
		}
	}

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);

	for (const TPair<FName, FName>& RenamedWidgets : ReplacedWidgetMap)
	{
		FBlueprintEditorUtils::ReplaceVariableReferences(BP, RenamedWidgets.Key, RenamedWidgets.Value);
	}

	return bReplacedAll;
}

bool UWidgetBlueprintEditorSubsystem::VerifyWidgetRename(UWidgetBlueprint* WidgetBlueprint, UWidget* TemplateWidget, const FText& NewName, FText& OutErrorMessage)
{
	if (NewName.IsEmptyOrWhitespace())
	{
		OutErrorMessage = LOCTEXT("EmptyWidgetName", "Empty Widget Name");
		return false;
	}

	const FString& NewNameString = NewName.ToString();

	if (NewNameString.Len() >= NAME_SIZE)
	{
		OutErrorMessage = LOCTEXT("WidgetNameTooLong", "Widget Name is Too Long");
		return false;
	}

	if (!TemplateWidget)
	{
		// In certain situations, the template might be lost due to mid recompile with focus lost on the rename box at
		// during a strange moment.
		return false;
	}

	// Slug the new name down to a valid object name
	const FName NewNameSlug = Private::SanitizeWidgetName(NewNameString, TemplateWidget->GetFName());

	UWidget* ExistingTemplate = WidgetBlueprint->WidgetTree->FindWidget(NewNameSlug);

	bool bIsSameWidget = false;
	if (ExistingTemplate != nullptr)
	{
		if (TemplateWidget != ExistingTemplate)
		{
			OutErrorMessage = LOCTEXT("ExistingWidgetName", "Existing Widget Name");
			return false;
		}
		else
		{
			bIsSameWidget = true;
		}
	}
	else
	{
		FWidgetBlueprintEditor* BlueprintEditor = Private::GetWidgetBlueprintEditorIfOpen(WidgetBlueprint);
		UWidget* PreviewWidget = Private::GetPreviewWidgetFromTemplate(BlueprintEditor, TemplateWidget);

		// Not an existing widget in the tree BUT it still mustn't create a UObject name clash
		if (PreviewWidget)
		{
			// Dummy rename with flag REN_Test returns if rename is possible
			if (!PreviewWidget->Rename(*NewNameSlug.ToString(), nullptr, REN_Test))
			{
				OutErrorMessage = LOCTEXT("ExistingObjectName", "Existing Object Name");
				return false;
			}
		}
		UWidget* RenamedTemplateWidget = TemplateWidget;
		// Dummy rename with flag REN_Test returns if rename is possible
		if (!RenamedTemplateWidget->Rename(*NewNameSlug.ToString(), nullptr, REN_Test))
		{
			OutErrorMessage = LOCTEXT("ExistingObjectName", "Existing Object Name");
			return false;
		}
	}

	UClass* ParentClass = WidgetBlueprint->ParentClass;
	if (ParentClass)
	{
		FObjectPropertyBase* Property = CastField<FObjectPropertyBase>(ParentClass->FindPropertyByName(NewNameSlug));
		if (Property && FWidgetBlueprintEditorUtils::IsBindWidgetProperty(Property))
		{
			if (!TemplateWidget->IsA(Property->PropertyClass))
			{
				OutErrorMessage = FText::Format(LOCTEXT("WidgetBindingOfWrongType", "Widget Binding is not type {0}"), Property->PropertyClass->GetDisplayNameText());
				return false;
			}
			return true;
		}
	}

	FKismetNameValidator Validator(WidgetBlueprint);

	// For variable comparison, use the slug
	EValidatorResult ValidatorResult = Validator.IsValid(NewNameSlug);

	if (ValidatorResult != EValidatorResult::Ok)
	{
		if (bIsSameWidget && (ValidatorResult == EValidatorResult::AlreadyInUse || ValidatorResult == EValidatorResult::ExistingName))
		{
			// Continue successfully
		}
		else
		{
			OutErrorMessage = INameValidatorInterface::GetErrorText(NewNameString, ValidatorResult);
			return false;
		}
	}

	return true;
}

bool UWidgetBlueprintEditorSubsystem::ReplaceWidgetWithTemplate(UWidgetBlueprint* WidgetBlueprint, UWidget* WidgetToReplace, TSubclassOf<UWidget> TemplateClass, FText& OutErrorMessage)
{
	if (!WidgetBlueprint || !WidgetToReplace || !TemplateClass)
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithTemplate_InvalidParams", "WidgetBlueprint, WidgetToReplace, and TemplateClass must all be valid.");
		return false;
	}

	UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;
	if (!WidgetTree || WidgetTree->FindWidget(WidgetToReplace->GetFName()) != WidgetToReplace)
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithTemplate_NotInTree", "Widget to replace is not in the blueprint's widget tree.");
		return false;
	}

	// Check circular references using the template class CDO
	UUserWidget* TemplateCDO = Cast<UUserWidget>(TemplateClass->GetDefaultObject());
	if (TemplateCDO && !WidgetBlueprint->IsWidgetFreeFromCircularReferences(TemplateCDO))
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithTemplate_CircularRef", "Template blueprint would create a circular reference.");
		return false;
	}

	UClass* OldClass = WidgetToReplace->GetClass();
	const FName OriginalName = WidgetToReplace->GetFName();

	// BindWidget contract: if a property up the parent class chain is bound to this widget by
	// name (UPROPERTY meta=(BindWidget) / BindWidgetOptional), the new class must satisfy that
	// property's declared widget class — otherwise the binding will be invalid as soon as the
	// blueprint compiles. FindPropertyByName walks ancestors, so checking from ParentClass
	// covers BindWidget declared on any C++ ancestor or intermediate widget blueprint.
	if (UClass* ParentClass = WidgetBlueprint->ParentClass)
	{
		if (FObjectPropertyBase* BindProperty = CastField<FObjectPropertyBase>(ParentClass->FindPropertyByName(OriginalName)))
		{
			if (FWidgetBlueprintEditorUtils::IsBindWidgetProperty(BindProperty)
				&& BindProperty->PropertyClass
				&& !TemplateClass->IsChildOf(BindProperty->PropertyClass))
			{
				OutErrorMessage = FText::Format(
					LOCTEXT("ReplaceWidgetWithTemplate_BindWidgetMismatch",
						"Cannot replace widget '{0}': it is bound to a BindWidget property declared as '{1}', and the new class '{2}' is not a subclass of that type."),
					FText::FromName(OriginalName),
					FText::FromString(BindProperty->PropertyClass->GetName()),
					FText::FromString(TemplateClass->GetName()));
				return false;
			}
		}
	}

	const bool bCanWidgetHaveBlueprintReferences = WidgetToReplace->bIsVariable;
	TSharedPtr<FWidgetTemplateClass> Template = MakeShared<FWidgetTemplateClass>(TemplateClass);

	if (!ReplaceWidgetsWithTemplateClass(WidgetBlueprint, { WidgetToReplace }, Template, FWidgetBlueprintEditorUtils::EReplaceWidgetNamingMethod::MaintainNameAndReferencesForUnmatchingClass))
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithTemplate_InnerFailed", "Replacement could not be performed (the widget could not be re-parented in the tree).");
		return false;
	}

	if (bCanWidgetHaveBlueprintReferences)
	{
		FixupWidgetBlueprintReferences(WidgetBlueprint, OldClass, TemplateClass, OriginalName);
	}
	return true;
}

void UWidgetBlueprintEditorSubsystem::RemoveTransientWidgetFromTree(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget)
{
	WidgetBlueprint->WidgetTree->SetFlags(RF_Transactional);
	WidgetBlueprint->WidgetTree->Modify();
	WidgetBlueprint->WidgetTree->RemoveWidget(Widget);
	if (Widget->GetOutermost() != GetTransientPackage())
	{
		Widget->SetFlags(RF_NoFlags);
		Widget->Rename(nullptr, GetTransientPackage());
	}
}

UWidget* UWidgetBlueprintEditorSubsystem::AddUIComponent(UWidgetBlueprint* WidgetBlueprint, UClass* ComponentClass, FName WidgetName, FText& OutErrorMessage)
{
	if (!WidgetBlueprint || !ComponentClass || WidgetName.IsNone())
	{
		OutErrorMessage = LOCTEXT("UIComponentRequiresValidParams", "A valid widget blueprint, component class, and widget name are required.");
		return nullptr;
	}

	FWidgetBlueprintEditor* EditorRaw = Private::GetWidgetBlueprintEditorIfOpen(WidgetBlueprint);
	return FUIComponentUtils::AddComponent(EditorRaw, WidgetBlueprint, ComponentClass, WidgetName, OutErrorMessage);
}

bool UWidgetBlueprintEditorSubsystem::RemoveUIComponent(UWidgetBlueprint* WidgetBlueprint, UClass* ComponentClass, FName WidgetName, FText& OutErrorMessage)
{
	if (!WidgetBlueprint || !ComponentClass || WidgetName.IsNone())
	{
		OutErrorMessage = LOCTEXT("UIComponentRequiresValidParams", "A valid widget blueprint, component class, and widget name are required.");
		return false;
	}

	FWidgetBlueprintEditor* EditorRaw = Private::GetWidgetBlueprintEditorIfOpen(WidgetBlueprint);
	return FUIComponentUtils::RemoveComponent(EditorRaw, WidgetBlueprint, ComponentClass, WidgetName, OutErrorMessage);
}

bool UWidgetBlueprintEditorSubsystem::MoveUIComponent(UWidgetBlueprint* WidgetBlueprint, UClass* ComponentClassToMove, UClass* RelativeToComponentClass, FName WidgetName, bool bMoveAfter, FText& OutErrorMessage)
{
	if (!WidgetBlueprint || !ComponentClassToMove || !RelativeToComponentClass || WidgetName.IsNone())
	{
		OutErrorMessage = LOCTEXT("MoveUIComponentRequiresBothClasses", "A valid widget blueprint, both component classes, and a widget name are required.");
		return false;
	}

	FWidgetBlueprintEditor* EditorRaw = Private::GetWidgetBlueprintEditorIfOpen(WidgetBlueprint);
	return FUIComponentUtils::MoveComponent(EditorRaw, WidgetBlueprint, ComponentClassToMove, RelativeToComponentClass, WidgetName, bMoveAfter, OutErrorMessage);
}

TArray<FUMGWidgetInfo> UWidgetBlueprintEditorSubsystem::WrapWidgets(UWidgetBlueprint* BP, TArray<UWidget*> Widgets, TSubclassOf<UPanelWidget> WrapperClass)
{
	TArray<FUMGWidgetInfo> Result;
	if (!BP || !WrapperClass.Get() || Widgets.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("WrapWidgets: WidgetBlueprint, WrapperClass, and at least one Widget are required."));
		return Result;
	}

	if (!UE::PropertyEditor::IsClassAllowed(WrapperClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("WrapWidgets: WrapperClass '%s' is not permitted in this project."), *WrapperClass->GetName()));
		return Result;
	}

	for (const UWidget* Widget : Widgets)
	{
		if (!Widget || BP->WidgetTree->FindWidget(Widget->GetFName()) != Widget)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("WrapWidgets: Widget '%s' does not belong to WidgetBlueprint '%s'. The passed widget must be in the widget blueprint's tree."), *GetNameSafe(Widget), *BP->GetName()));
			return Result;
		}
	}

	TArray<UWidget*> NewWrappers;

	const FScopedTransaction Transaction(LOCTEXT("WrapWidgets", "Wrap Widgets"));

	TSharedPtr<FWidgetTemplateClass> Template = MakeShareable(new FWidgetTemplateClass(WrapperClass.Get()));

	FWidgetBlueprintEditor* BlueprintEditor = Private::GetWidgetBlueprintEditorIfOpen(BP);
	const EWidgetDesignFlags DesignerFlags = BlueprintEditor ? BlueprintEditor->GetCurrentDesignerFlags() : EWidgetDesignFlags::None;

	TSet<UWidget*> WidgetSet(Widgets);
	// When selecting multiple widgets, we only want to create a new wrapping widget around the root-most set of widgets.
	// Remove any that are children of other selected widgets (their parents will be wrapped instead).
	TSet<UWidget*> WidgetsToRemove;
	for (UWidget* Widget : WidgetSet)
	{
		int32 OutIndex;
		for (UPanelWidget* Ancestor = BP->WidgetTree->FindWidgetParent(Widget, OutIndex); Ancestor; Ancestor = BP->WidgetTree->FindWidgetParent(Ancestor, OutIndex))
		{
			if (WidgetSet.Contains(Ancestor))
			{
				WidgetsToRemove.Add(Widget);
				break;
			}
		}
	}
	for (UWidget* Widget : WidgetsToRemove)
	{
		WidgetSet.Remove(Widget);
	}

	// Old Parent -> New Parent Map
	TMap<UPanelWidget*, UPanelWidget*> OldParentToNewParent;

	for (UWidget* Widget : WidgetSet)
	{
		int32 OutIndex;
		UPanelWidget* CurrentParent = BP->WidgetTree->FindWidgetParent(Widget, OutIndex);
		TScriptInterface<INamedSlotInterface> NamedSlotHost = FWidgetBlueprintEditorUtils::FindNamedSlotHostForContent(Widget, BP->WidgetTree);

		// If the widget doesn't currently have a slot or parent, and isn't the root, ignore it.
		if (NamedSlotHost == nullptr && CurrentParent == nullptr && Widget != BP->WidgetTree->RootWidget)
		{
			continue;
		}

		Widget->Modify();
		BP->WidgetTree->SetFlags(RF_Transactional);
		BP->WidgetTree->Modify();

		if (NamedSlotHost)
		{
			// If this is a named slot, we need to properly remove and reassign the slot content
			if (UObject* NamedSlotObject = NamedSlotHost.GetObject())
			{
				NamedSlotObject->SetFlags(RF_Transactional);
				NamedSlotObject->Modify();

				UPanelWidget* NewSlotContents = CastChecked<UPanelWidget>(Template->Create(BP->WidgetTree));
				NewSlotContents->SetDesignerFlags(DesignerFlags);

				BP->OnVariableAdded(NewSlotContents->GetFName());

				FWidgetBlueprintEditorUtils::ReplaceNamedSlotHostContent(Widget, NamedSlotHost, NewSlotContents);

				NewSlotContents->AddChild(Widget);
				NewWrappers.AddUnique(NewSlotContents);
			}
		}
		else if (CurrentParent)
		{
			UPanelWidget*& NewWrapperWidget = OldParentToNewParent.FindOrAdd(CurrentParent);
			if (NewWrapperWidget == nullptr || !NewWrapperWidget->CanAddMoreChildren())
			{
				NewWrapperWidget = CastChecked<UPanelWidget>(Template->Create(BP->WidgetTree));
				NewWrapperWidget->SetDesignerFlags(DesignerFlags);

				BP->OnVariableAdded(NewWrapperWidget->GetFName());

				CurrentParent->SetFlags(RF_Transactional);
				CurrentParent->Modify();
				CurrentParent->ReplaceChildAt(OutIndex, NewWrapperWidget);
				NewWrappers.AddUnique(NewWrapperWidget);
			}

			if (NewWrapperWidget != nullptr && NewWrapperWidget->CanAddMoreChildren())
			{
				NewWrapperWidget->Modify();
				NewWrapperWidget->AddChild(Widget);
			}
		}
		else
		{
			UPanelWidget* NewRootContents = CastChecked<UPanelWidget>(Template->Create(BP->WidgetTree));
			NewRootContents->SetDesignerFlags(DesignerFlags);

			BP->OnVariableAdded(NewRootContents->GetFName());

			BP->WidgetTree->RootWidget = NewRootContents;
			NewRootContents->AddChild(Widget);
			NewWrappers.AddUnique(NewRootContents);
		}
	}

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);

	for (UWidget* Wrapper : NewWrappers)
	{
		Result.Add(UWidgetBlueprintEditorSubsystem::GetWidgetInfo(Wrapper, Wrapper->GetParent()));
	}
	return Result;
}

bool UWidgetBlueprintEditorSubsystem::ReplaceWidgetWithChild(UWidgetBlueprint* WidgetBlueprint, UWidget* WidgetToReplace, FText& OutErrorMessage)
{
	if (!WidgetBlueprint || !WidgetToReplace)
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithChild_InvalidParams", "WidgetBlueprint and WidgetToReplace must both be valid.");
		return false;
	}

	UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;
	if (!WidgetTree || WidgetTree->FindWidget(WidgetToReplace->GetFName()) != WidgetToReplace)
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithChild_NotInTree", "Widget to replace is not in the blueprint's widget tree.");
		return false;
	}

	UPanelWidget* ExistingPanelTemplate = Cast<UPanelWidget>(WidgetToReplace);
	if (!ExistingPanelTemplate)
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithChild_NotPanel", "Widget to replace must be a UPanelWidget.");
		return false;
	}

	if (ExistingPanelTemplate->GetChildrenCount() != 1)
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithChild_NotExactlyOneChild", "Panel widget must have exactly one child.");
		return false;
	}

	UWidget* FirstChildTemplate = ExistingPanelTemplate->GetChildAt(0);
	if (!FirstChildTemplate)
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithChild_NullChild", "Panel widget's first child is null.");
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("ReplaceWidgets", "Replace Widgets"));

	ExistingPanelTemplate->SetFlags(RF_Transactional);
	ExistingPanelTemplate->Modify();

	FirstChildTemplate->SetFlags(RF_Transactional);
	FirstChildTemplate->Modify();

	if (TScriptInterface<INamedSlotInterface> NamedSlotHost = FWidgetBlueprintEditorUtils::FindNamedSlotHostForContent(ExistingPanelTemplate, WidgetBlueprint->WidgetTree))
	{
		FWidgetBlueprintEditorUtils::ReplaceNamedSlotHostContent(ExistingPanelTemplate, NamedSlotHost, FirstChildTemplate);
	}
	else if (UPanelWidget* PanelParentTemplate = ExistingPanelTemplate->GetParent())
	{
		PanelParentTemplate->Modify();

		FirstChildTemplate->RemoveFromParent();
		PanelParentTemplate->ReplaceChild(ExistingPanelTemplate, FirstChildTemplate);
	}
	else if (ExistingPanelTemplate == WidgetBlueprint->WidgetTree->RootWidget)
	{
		FirstChildTemplate->RemoveFromParent();

		WidgetBlueprint->WidgetTree->Modify();
		WidgetBlueprint->WidgetTree->RootWidget = FirstChildTemplate;
	}
	else
	{
		Transaction.Cancel();
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithChild_NoParent", "Widget to replace has no parent and is not the root widget.");
		return false;
	}

	FWidgetBlueprintEditorUtils::DeleteWidgets(WidgetBlueprint, {WidgetToReplace}, FWidgetBlueprintEditorUtils::EDeleteWidgetWarningType::DeleteSilently);

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);
	return true;
}

bool UWidgetBlueprintEditorSubsystem::ReplaceWidgetWithNamedSlot(UWidgetBlueprint* WidgetBlueprint, UWidget* WidgetToReplace, FName NamedSlot, FWidgetBlueprintEditorUtils::EDeleteWidgetWarningType DeleteWarningType, FText& OutErrorMessage)
{
	if (!WidgetBlueprint || !WidgetToReplace)
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithNamedSlot_InvalidParams", "WidgetBlueprint and WidgetToReplace must both be valid.");
		return false;
	}

	if (NamedSlot.IsNone())
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithNamedSlot_NoneSlot", "NamedSlot must not be None.");
		return false;
	}

	UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;
	if (!WidgetTree || WidgetTree->FindWidget(WidgetToReplace->GetFName()) != WidgetToReplace)
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithNamedSlot_NotInTree", "Widget to replace is not in the blueprint's widget tree.");
		return false;
	}

	INamedSlotInterface* ExistingNamedSlotContainerTemplate = Cast<INamedSlotInterface>(WidgetToReplace);
	if (!ExistingNamedSlotContainerTemplate)
	{
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithNamedSlot_NotNamedSlotHost", "Widget to replace does not implement INamedSlotInterface.");
		return false;
	}

	UWidget* NamedSlotContentTemplate = ExistingNamedSlotContainerTemplate->GetContentForSlot(NamedSlot);
	if (!NamedSlotContentTemplate)
	{
		OutErrorMessage = FText::Format(
			LOCTEXT("ReplaceWidgetWithNamedSlot_EmptySlot", "Named slot '{0}' has no content."),
			FText::FromName(NamedSlot));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("ReplaceWidgets", "Replace Widgets"));

	WidgetToReplace->SetFlags(RF_Transactional);
	WidgetToReplace->Modify();

	NamedSlotContentTemplate->SetFlags(RF_Transactional);
	NamedSlotContentTemplate->Modify();

	if (TScriptInterface<INamedSlotInterface> NamedSlotHost = FWidgetBlueprintEditorUtils::FindNamedSlotHostForContent(WidgetToReplace, WidgetBlueprint->WidgetTree))
	{
		FWidgetBlueprintEditorUtils::ReplaceNamedSlotHostContent(WidgetToReplace, NamedSlotHost, NamedSlotContentTemplate);
	}
	else if (UPanelWidget* PanelParentTemplate = WidgetToReplace->GetParent())
	{
		PanelParentTemplate->Modify();

		if (TScriptInterface<INamedSlotInterface> ContentNamedSlotHost = FWidgetBlueprintEditorUtils::FindNamedSlotHostForContent(NamedSlotContentTemplate, WidgetBlueprint->WidgetTree))
		{
			FWidgetBlueprintEditorUtils::RemoveNamedSlotHostContent(NamedSlotContentTemplate, ContentNamedSlotHost);
		}

		PanelParentTemplate->ReplaceChild(WidgetToReplace, NamedSlotContentTemplate);
	}
	else if (WidgetToReplace == WidgetBlueprint->WidgetTree->RootWidget)
	{
		if (UPanelWidget* Parent = NamedSlotContentTemplate->GetParent())
		{
			Parent->Modify();
			NamedSlotContentTemplate->RemoveFromParent();
		}

		WidgetBlueprint->WidgetTree->Modify();
		WidgetBlueprint->WidgetTree->RootWidget = NamedSlotContentTemplate;
	}
	else
	{
		Transaction.Cancel();
		OutErrorMessage = LOCTEXT("ReplaceWidgetWithNamedSlot_NoParent", "Widget to replace has no parent and is not the root widget.");
		return false;
	}

	FWidgetBlueprintEditorUtils::DeleteWidgets(WidgetBlueprint, {WidgetToReplace}, DeleteWarningType);

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);
	return true;
}

const UWidgetBlueprint* UWidgetBlueprintEditorSubsystem::FindWidgetTreeOwningBlueprint(const UWidgetBlueprint* WidgetBlueprint)
{
	for (const UWidgetBlueprint* Current = WidgetBlueprint; Current;
		Current = Cast<UWidgetBlueprint>(UBlueprint::GetBlueprintFromClass(Current->ParentClass)))
	{
		if (Current->WidgetTree && Current->WidgetTree->RootWidget)
		{
			return Current;
		}
	}
	return WidgetBlueprint;
}

void UWidgetBlueprintEditorSubsystem::WalkWidgetTree(
	const UWidgetBlueprint* WidgetBlueprint,
	const UWidget* StartWidget,
	int32 MaxDepth,
	TFunctionRef<void(const UWidget* Widget, int32 Depth, FName SlotName)> Visitor)
{
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree) return;

	const UWidgetBlueprint* TreeOwner = FindWidgetTreeOwningBlueprint(WidgetBlueprint);
	const UWidget* Root = StartWidget ? StartWidget : TreeOwner->WidgetTree->RootWidget.Get();
	if (!Root) return;

	const TMap<FName, UWidget*> InheritedSlotContent = Private::CollectInheritedNamedSlotContent(WidgetBlueprint, TreeOwner);
	TSet<const UWidget*> Visited;
	Private::WalkImpl(Root, 0, NAME_None, MaxDepth, Visitor, InheritedSlotContent, Visited);
}

int32 UWidgetBlueprintEditorSubsystem::ComputeWidgetTreeDepth(
	const UWidgetBlueprint* WidgetBlueprint,
	const UWidget* StartWidget)
{
	if (!WidgetBlueprint || !WidgetBlueprint->WidgetTree) return -1;

	int32 MaxVisitedDepth = 0;
	WalkWidgetTree(WidgetBlueprint, StartWidget, INDEX_NONE, [&MaxVisitedDepth](const UWidget* Widget, int32 Depth, FName SlotName)
	{
		MaxVisitedDepth = FMath::Max(MaxVisitedDepth, Depth);
	});
	return MaxVisitedDepth;
}

bool UWidgetBlueprintEditorSubsystem::CanSetContentInNamedSlot(UWidgetBlueprint* WidgetBlueprint, INamedSlotInterface* NamedSlotHost, FName SlotName, UWidget* Content, FText& OutErrorMessage)
{
	if (!WidgetBlueprint)
	{
		OutErrorMessage = LOCTEXT("NamedslotWidgetBlueprintInvalid", "WidgetBlueprint is invalid.");
		return false;
	}

	if (!NamedSlotHost)
	{
		OutErrorMessage = LOCTEXT("NamedSlotHostInvalid", "Named Slot host is invalid.");
		return false;
	}

	if (NamedSlotHost->GetContentForSlot(SlotName) != nullptr)
	{
		OutErrorMessage = LOCTEXT("NamedSlotAlreadyFull", "Named Slot already has a child.");
		return false;
	}

	if (UWidget* NamedSlotHostWidget = Cast<UWidget>(NamedSlotHost))
	{
		if (!UWidgetBlueprintEditorSubsystem::IsParentChildCycleFree(WidgetBlueprint, Content, NamedSlotHostWidget))
		{
			OutErrorMessage = LOCTEXT("CantMakeWidgetChildOfChildren", "Can't make widget a child of its children.");
			return false;
		}
	}

	if (!WidgetBlueprint->IsWidgetFreeFromCircularReferences(Cast<UUserWidget>(Content)))
	{
		OutErrorMessage = LOCTEXT("CantMakeWidgetBlueprintChildOfItself", "Can't add a widget blueprint as a child of itself.");
		return false;
	}

	return true;
}

void UWidgetBlueprintEditorSubsystem::AddNewContentToNamedSlot(UWidgetBlueprint* WidgetBlueprint, INamedSlotInterface* NamedSlotHost, FName SlotName, UWidget* Content)
{
	if (!WidgetBlueprint || !Content || !NamedSlotHost)
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("AddWidgetFromTemplate", "Add Widget"));

	WidgetBlueprint->WidgetTree->SetFlags(RF_Transactional);
	WidgetBlueprint->WidgetTree->Modify();

	WidgetBlueprint->OnVariableAdded(Content->GetFName());
	SetNamedSlotContent(WidgetBlueprint, NamedSlotHost, SlotName, Content);
}

void UWidgetBlueprintEditorSubsystem::MoveContentToNamedSlot(UWidgetBlueprint* WidgetBlueprint, INamedSlotInterface* NamedSlotHost, FName SlotName, UWidget* Content)
{
	if (!WidgetBlueprint || !Content || !NamedSlotHost)
	{
		return;
	}

	WidgetBlueprint->WidgetTree->SetFlags(RF_Transactional);
	WidgetBlueprint->WidgetTree->Modify();

	// We don't know if this widget is being removed from a named slot and RemoveFromParent is not enough to take care of this
	if (UWidget* SourceNamedSlotHostWidget = FWidgetBlueprintEditorUtils::FindNamedSlotHostWidgetForContent(Content, WidgetBlueprint->WidgetTree))
	{
		if (TScriptInterface<INamedSlotInterface> SourceNamedSlotHost = TScriptInterface<INamedSlotInterface>(SourceNamedSlotHostWidget))
		{
			SourceNamedSlotHostWidget->SetFlags(RF_Transactional);
			SourceNamedSlotHostWidget->Modify();
			FWidgetBlueprintEditorUtils::RemoveNamedSlotHostContent(Content, SourceNamedSlotHost);
		}
	}
	else
	{
		FName SourceSlotName = WidgetBlueprint->WidgetTree->FindSlotForContent(Content);
		if (SourceSlotName != NAME_None)
		{
			WidgetBlueprint->WidgetTree->SetContentForSlot(SourceSlotName, nullptr);
		}
	}

	Content->RemoveFromParent();

	SetNamedSlotContent(WidgetBlueprint, NamedSlotHost, SlotName, Content);
}

void UWidgetBlueprintEditorSubsystem::SetNamedSlotContent(UWidgetBlueprint* WidgetBlueprint, INamedSlotInterface* NamedSlotHost, FName SlotName, UWidget* Content)
{
	if (!WidgetBlueprint || !Content || !NamedSlotHost)
	{
		return;
	}

	if (UObject* NamedSlotHostObject = Cast<UObject>(NamedSlotHost))
	{
		NamedSlotHostObject->SetFlags(RF_Transactional);
		NamedSlotHostObject->Modify();
	}

	NamedSlotHost->SetContentForSlot(SlotName, Content);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);
}

// ============================================================================
// Internal helpers
// ============================================================================

namespace UE::UMGEditor::Private
{

/**
 * Rejects folder paths the agent must not create assets in. Duplicates UToolsetLibrary::ValidateAssetPath
 * because that lives in the ToolsetRegistry plugin, which this module does not depend on; the
 * allowed roots are rebuilt from IPluginManager. CreateWidgetBlueprint below is the only caller and
 * UWidgetBlueprintEditorSubsystem::CreateWidgetBlueprint does no path checking, so this is the only
 * guard between a script-supplied path and asset creation.
 *
 * On rejection this raises a script error and returns false. RaiseScriptError broadcasts rather than
 * unwinding, so the caller must return immediately.
 */
bool ValidateAssetPath(const FString& FolderPath)
{
	FString NormalizedPath;
	if (!AssetScriptingUtils::TryConvertToInternalPath(FolderPath, NormalizedPath))
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("FolderPath \"%s\" contains an unresolvable \"..\"."), *FolderPath));
		return false;
	}

	// Test sandboxes mount under the automation-transient dir, outside the content roots.
	FString ResolvedDir;
	if (FPackageName::TryConvertLongPackageNameToFilename(NormalizedPath, ResolvedDir) &&
		FPaths::ConvertRelativePathToFull(ResolvedDir).StartsWith(
			FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir())))
	{
		return true;
	}

	// Valid roots: /Game plus the mount of every enabled project or engine content plugin. Other mounts
	// are deliberately rejected. UEditorAssetLibrary::GetProjectRootAssetDirectory is not used because
	// it lives in a plugin this module does not depend on.
	TArray<FString> ValidRoots;
	ValidRoots.Add(TEXT("/Game/"));
	for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetEnabledPlugins())
	{
		if (!Plugin->CanContainContent())
		{
			continue;
		}
		const EPluginLoadedFrom LoadedFrom = Plugin->GetLoadedFrom();
		if (LoadedFrom != EPluginLoadedFrom::Project && LoadedFrom != EPluginLoadedFrom::Engine)
		{
			continue;
		}
		const FString Mount = Plugin->GetMountedAssetPath();
		if (!Mount.IsEmpty())
		{
			ValidRoots.Add(Mount);
		}
	}

	bool bUnderValidRoot = false;
	for (FString Root : ValidRoots)
	{
		if (Root.EndsWith(TEXT("/")))
		{
			Root.LeftChopInline(1);
		}
		if (NormalizedPath.Equals(Root, ESearchCase::IgnoreCase) ||
			NormalizedPath.StartsWith(Root + TEXT("/"), ESearchCase::IgnoreCase))
		{
			bUnderValidRoot = true;
			break;
		}
	}

	if (!bUnderValidRoot)
	{
		// A project can have over a hundred valid roots; listing them all floods the log, so cap the list.
		constexpr int32 MaxRootsToList = 15;
		FString RootsSummary;
		if (ValidRoots.Num() <= MaxRootsToList)
		{
			RootsSummary = FString::Join(ValidRoots, TEXT(", "));
		}
		else
		{
			TArray<FString> ShownRoots;
			ShownRoots.Append(ValidRoots.GetData(), MaxRootsToList);
			RootsSummary = FString::Printf(
				TEXT("%s, and %d more; look up the writable paths for the full list"),
				*FString::Join(ShownRoots, TEXT(", ")), ValidRoots.Num() - MaxRootsToList);
		}
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("FolderPath \"%s\" is outside this project's valid asset roots (%s)."),
			*NormalizedPath, *RootsSummary));
		return false;
	}

	// UEFN projects narrow writability to the plugins the open project owns; a no-op for a plain .uproject.
	if (!IAssetTools::Get().AllPassWritableFolderFilter({ NormalizedPath }))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("FolderPath \"%s\" is not writable in this project."), *NormalizedPath));
		return false;
	}

	return true;
}

/**
 * Returns an FSoftClassPath that round-trips through TSubclassOf.
 * Native classes: /Script/UMG.TextBlock (works as-is).
 * Blueprint classes: FSoftClassPath(GeneratedClass) produces a _C subobject path
 * that ToolsetRegistry's FSoftObjectPath::TryLoad can't resolve. Use the Blueprint
 * asset path instead - ToolsetRegistry loads the Blueprint and extracts the class.
 */
FSoftClassPath GetResolvableClassPath(UClass* Class)
{
	if (Class && Class->ClassGeneratedBy)
	{
		return FSoftClassPath(Class->ClassGeneratedBy->GetPathName());
	}
	return FSoftClassPath(Class);
}

/**
 * Returns true if WidgetName matches any UPROPERTY on the blueprint's parent class.
 * GUID registration is skipped for these names - the compiler maps them to the
 * existing C++ property (BindWidget, BindWidgetOptional, or any other UPROPERTY).
 */
bool IsParentClassPropertyName(UWidgetBlueprint* BP, FName WidgetName)
{
	if (!BP || WidgetName.IsNone())
	{
		return false;
	}

	UClass* ParentClass = BP->ParentClass;
	if (!ParentClass)
	{
		return false;
	}

	return FindFProperty<FProperty>(ParentClass, WidgetName) != nullptr;
}

/** Inherited when it comes from a parent Widget Blueprint's tree, or is named after a parent class property. */
bool IsInheritedWidget(UWidgetBlueprint* BP, const UWidget* Widget)
{
	return !Widget->IsIn(BP->WidgetTree) || IsParentClassPropertyName(BP, Widget->GetFName());
}

/**
 * Depth-first walk of the widget tree. NamedSlotHostWidget is set when recursing into named slot content.
 * InheritedSlotContent is collected as the content of the UNamedSlot with the same name.
 */
void CollectWidgets(UWidget* Widget, UPanelWidget* Parent, UWidget* NamedSlotHostWidget, UWidgetBlueprint* BP,
	const TMap<FName, UWidget*>& InheritedSlotContent, TArray<FUMGWidgetInfo>& OutWidgets)
{
	if (!Widget)
	{
		return;
	}

	FUMGWidgetInfo Info;
	Info.Widget = Widget;
	Info.Parent = Parent;
	Info.Slot = Widget->Slot;

	Info.NamedSlotHost = NamedSlotHostWidget;
	Info.WidgetClassPath = GetResolvableClassPath(Widget->GetClass());
	Info.WidgetName = Widget->GetFName();
	Info.bInherited = IsInheritedWidget(BP, Widget);
	Info.bIsVariable = Widget->bIsVariable;
	OutWidgets.Add(MoveTemp(Info));

	if (Widget->IsA<UNamedSlot>())
	{
		if (UWidget* const* Content = InheritedSlotContent.Find(Widget->GetFName()))
		{
			CollectWidgets(*Content, nullptr, Widget, BP, InheritedSlotContent, OutWidgets);
		}
	}

	if (UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
	{
		for (int32 i = 0; i < Panel->GetChildrenCount(); i++)
		{
			CollectWidgets(Panel->GetChildAt(i), Panel, nullptr, BP, InheritedSlotContent, OutWidgets);
		}
	}

	if (INamedSlotInterface* SlotHost = Cast<INamedSlotInterface>(Widget))
	{
		TArray<FName> SlotNames;
		SlotHost->GetSlotNames(SlotNames);
		for (const FName& SlotName : SlotNames)
		{
			if (UWidget* Content = SlotHost->GetContentForSlot(SlotName))
			{
				CollectWidgets(Content, nullptr, Widget, BP, InheritedSlotContent, OutWidgets);
			}
		}
	}
}

/** CreateWidgetFromAsset only accepts native classes and uncooked Widget Blueprint classes. Anything else is
 * constructed directly, as the designer does: plain Blueprint classes (e.g. UEFN_TextBlock) and cooked classes,
 * which have no blueprint behind them (e.g. UEFN_Button_Regular). */
UWidget* ConstructWidgetInstance(UWidgetBlueprint* WidgetBlueprint, TSubclassOf<UWidget> WidgetClass, FText& OutErrorMessage)
{
	const bool bIsUncookedWidgetBlueprintClass = Cast<UWidgetBlueprintGeneratedClass>(WidgetClass.Get()) && WidgetClass->ClassGeneratedBy;
	if (WidgetClass->HasAnyClassFlags(CLASS_Native) || bIsUncookedWidgetBlueprintClass)
	{
		FAssetData Asset = FAssetData(WidgetClass.Get());
		return UWidgetBlueprintEditorSubsystem::CreateWidgetFromAsset(WidgetBlueprint, Asset, WidgetBlueprint->WidgetTree, OutErrorMessage);
	}

	if (WidgetClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated))
	{
		return nullptr;
	}

	UWidget* NewWidget = WidgetBlueprint->WidgetTree->ConstructWidget<UWidget>(WidgetClass);
	NewWidget->CreatedFromPalette();

	if (UUserWidget* NewUserWidget = Cast<UUserWidget>(NewWidget))
	{
		if (!WidgetBlueprint->IsWidgetFreeFromCircularReferences(NewUserWidget))
		{
			UWidgetBlueprintEditorSubsystem::RemoveTransientWidgetFromTree(WidgetBlueprint, NewWidget);
			OutErrorMessage = NSLOCTEXT("UMGToolSet", "ConstructWidgetInstance_CircularDependency",
				"Circular dependency detected. Can't construct a widget in the widget blueprint");
			return nullptr;
		}
	}

	return NewWidget;
}

/**
 * Sources the description via FWidgetTemplateClass so it matches the UMG editor palette.
 * Class must be non-null and derive from UWidget.
 */
FUMGWidgetClassEntry MakeWidgetClassEntry(UClass* Class)
{
	FUMGWidgetClassEntry Entry;
	Entry.WidgetClass = Class;
	Entry.bIsPanel = Class->IsChildOf(UPanelWidget::StaticClass());

	FWidgetTemplateClass Template(Class);
	Entry.Category = Template.GetCategory();
	Entry.Description = Template.GetToolTipText();
	return Entry;
}

/**
 * Returns Key's value from every class (Class up to UWidget) that sets it directly, base class first.
 * Class metadata is not inherited, so each declaring class contributes one entry.
 */
TArray<FString> CollectNavigationMeta(UClass* Class, const TCHAR* Key, bool bShouldStopAtFirstMatch = false)
{
	TArray<FString> Values;
	for (UClass* Cur = Class; Cur && Cur->IsChildOf(UWidget::StaticClass()); Cur = Cur->GetSuperClass())
	{
		if (Cur->HasMetaData(Key))
		{
			// Walking derived->base but prepending, so the final order is base->derived.
			Values.Insert(Cur->GetMetaData(Key), 0);

			if (bShouldStopAtFirstMatch)
			{
				return Values;
			}
		}
	}
	return Values;
}

TArray<FString> SplitAndTrim(const FString& Source, const TCHAR Delim)
{
	TArray<FString> Result;
	if (Source.IsEmpty())
	{
		return Result;
	}
	TArray<FString> Raw;
	Source.ParseIntoArray(Raw, *FString::Chr(Delim), /*InCullEmpty*/ false);
	for (FString& Entry : Raw)
	{
		Entry.TrimStartAndEndInline();
		if (!Entry.IsEmpty())
		{
			Result.Add(MoveTemp(Entry));
		}
	}
	return Result;
}

/**
 * Builds a FUMGNavigationDoc from the Navigation* UCLASS meta keys, accumulating up the class chain
 * (base class first). ChildFocusPolicy comes from the leafmost class that defines it.
 * bDocumented is true when any Navigation* key resolved on the class or an ancestor up to UWidget.
 */
FUMGNavigationDoc MakeNavigationDoc(UClass* Class)
{
	FUMGNavigationDoc Doc;
	Doc.WidgetClass = Class;

	auto ResolveJoined = [&](const TCHAR* Key, FString& Out, bool bShouldStopAtFirstMatch = false)
	{
		const TArray<FString> Values = CollectNavigationMeta(Class, Key, bShouldStopAtFirstMatch);
		if (Values.Num() > 0)
		{
			Doc.bDocumented = true;
			Out = FString::Join(Values, TEXT(" "));
		}
	};

	ResolveJoined(TEXT("NavigationChildFocusPolicy"), Doc.ChildFocusPolicy, true);
	ResolveJoined(TEXT("NavigationNotes"), Doc.Notes);

	// NavigationRelatedProperties holds only property names (comma-separated); each effect comes from the
	// property's own doc comment (ToolTip metadata), which keeps the meta value under UHT's 1024-char limit.
	// Name lists are unioned across the class chain so a leaf (e.g. UTileView) also reports its bases'
	// properties. Duplicates are dropped, keeping the base-class occurrence.
	const TArray<FString> RelatedLists = CollectNavigationMeta(Class, TEXT("NavigationRelatedProperties"));
	if (RelatedLists.Num() > 0)
	{
		Doc.bDocumented = true;
		TSet<FName> SeenNames;
		for (const FString& ListStr : RelatedLists)
		{
			for (const FString& Name : SplitAndTrim(ListStr, TEXT(',')))
			{
				bool bAlreadySeen = false;
				SeenNames.Add(FName(*Name), &bAlreadySeen);
				if (bAlreadySeen)
				{
					continue;
				}
				FUMGNavigationRelatedProperty Prop;
				Prop.Name = Name;
				if (const FProperty* Property = FindFProperty<FProperty>(Class, *Name))
				{
					Prop.Effect = Property->GetMetaData(TEXT("ToolTip"));
				}
				Doc.RelatedProperties.Add(MoveTemp(Prop));
			}
		}
	}

	return Doc;
}

/**
 * Walks the blueprint-visible members declared on OldClass above UWidget/UUserWidget and
 * collects those that have no compatible counterpart on NewClass, with a per-member reason.
 */
static void CollectUnmatchedMembers(UClass* OldClass, UClass* NewClass, TArray<FWidgetUnmatchedMember>& OutUnmatchedProperties, TArray<FWidgetUnmatchedMember>& OutUnmatchedFunctions)
{
	if (!OldClass || !NewClass)
	{
		return;
	}

	for (TFieldIterator<FProperty> PropertyIt(OldClass); PropertyIt && PropertyIt.GetStruct() != UUserWidget::StaticClass() && PropertyIt.GetStruct() != UWidget::StaticClass(); ++PropertyIt)
	{
		FProperty* Property = *PropertyIt;
		if (!Property || !Property->HasAnyPropertyFlags(CPF_BlueprintVisible | CPF_BlueprintAssignable))
		{
			continue;
		}
		FText Reason;
		if (!UWidgetBlueprintEditorSubsystem::DoesPropertyExistInClass(NewClass, Property, Reason))
		{
			OutUnmatchedProperties.Add(FWidgetUnmatchedMember{ Property->GetFName(), MoveTemp(Reason) });
		}
	}

	for (TFieldIterator<UFunction> FuncIt(OldClass); FuncIt && FuncIt.GetStruct() != UUserWidget::StaticClass() && FuncIt.GetStruct() != UWidget::StaticClass(); ++FuncIt)
	{
		UFunction* Function = *FuncIt;
		if (!Function || !Function->HasAnyFunctionFlags(FUNC_BlueprintCallable | FUNC_BlueprintEvent))
		{
			continue;
		}
		FText Reason;
		if (!UWidgetBlueprintEditorSubsystem::DoesFunctionExistInClass(NewClass, Function, Reason))
		{
			OutUnmatchedFunctions.Add(FWidgetUnmatchedMember{ Function->GetFName(), MoveTemp(Reason) });
		}
	}
}

/**
 * Walks the blueprint and records every member of OldClass referenced through the named widget
 * variable: graph nodes (both pin-flow and name-keyed), legacy delegate bindings, animation
 * property tracks, and extension-defined references via UWidgetBlueprintExtension.
 */
static void CollectReferencedMembers(UWidgetBlueprint* BP, UClass* OldClass, FName VariableName, TSet<FName>& OutReferencedProperties, TSet<FName>& OutReferencedFunctions)
{
	if (!BP || !OldClass || VariableName.IsNone())
	{
		return;
	}

	TArray<UEdGraph*> AllGraphs;
	BP->GetAllGraphs(AllGraphs);

	// Get any graph not included in GetAllGraphs
	TSet<UEdGraph*> SeenGraphs(AllGraphs);
	ForEachObjectWithOuter(BP, [&AllGraphs, &SeenGraphs](UObject* Inner)
		{
			if (UEdGraph* Graph = Cast<UEdGraph>(Inner))
			{
				bool bAlreadyIn = false;
				SeenGraphs.Add(Graph, &bAlreadyIn);
				if (!bAlreadyIn)
				{
					AllGraphs.Add(Graph);
					Graph->GetAllChildrenGraphs(AllGraphs);
				}
			}
		}, EGetObjectsFlags::IncludeNestedObjects);

	// Phase 1: BFS forward from the variable's Get nodes, following the widget value through
	// reroutes / casts / array gets / selects.
	TArray<UEdGraphPin*> Worklist;
	for (UEdGraph* Graph : AllGraphs)
	{
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (UK2Node_VariableGet* VarGet = Cast<UK2Node_VariableGet>(Node))
			{
				if (VarGet->VariableReference.IsSelfContext() && VarGet->GetVarName() == VariableName)
				{
					if (UEdGraphPin* ValuePin = VarGet->GetValuePin())
					{
						Worklist.Append(ValuePin->LinkedTo);
					}
				}
			}
		}
	}

	TSet<UEdGraphNode*> VisitedNodes;
	for (int32 WorkIdx = 0; WorkIdx < Worklist.Num(); ++WorkIdx)
	{
		UEdGraphNode* Node = Worklist[WorkIdx]->GetOwningNode();
		bool bAlreadyVisited = false;
		VisitedNodes.Add(Node, &bAlreadyVisited);
		if (bAlreadyVisited)
		{
			continue;
		}

		if (UK2Node_Knot* Knot = Cast<UK2Node_Knot>(Node))
		{
			if (UEdGraphPin* Out = Knot->GetOutputPin())
			{
				Worklist.Append(Out->LinkedTo);
			}
		}
		else if (UK2Node_DynamicCast* CastNode = Cast<UK2Node_DynamicCast>(Node))
		{
			if (UEdGraphPin* CastResult = CastNode->GetCastResultPin())
			{
				Worklist.Append(CastResult->LinkedTo);
			}
		}
		else if (UK2Node_GetArrayItem* GetItem = Cast<UK2Node_GetArrayItem>(Node))
		{
			if (UEdGraphPin* Result = GetItem->GetResultPin())
			{
				Worklist.Append(Result->LinkedTo);
			}
		}
		else if (UK2Node_Select* SelectNode = Cast<UK2Node_Select>(Node))
		{
			if (UEdGraphPin* Ret = SelectNode->GetReturnValuePin())
			{
				Worklist.Append(Ret->LinkedTo);
			}
		}
		else if (Cast<UK2Node_StructMemberGet>(Node) != nullptr)
		{
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin->Direction == EGPD_Output && Pin->PinType.PinSubCategoryObject.Get() == OldClass)
				{
					Worklist.Append(Pin->LinkedTo);
				}
			}
		}
		else if (UK2Node_CallFunction* CallNode = Cast<UK2Node_CallFunction>(Node))
		{
			if (CallNode->FunctionReference.GetMemberParentClass() == OldClass)
			{
				OutReferencedFunctions.Add(CallNode->FunctionReference.GetMemberName());
			}
		}
		else if (UK2Node_BaseMCDelegate* DelegateNode = Cast<UK2Node_BaseMCDelegate>(Node))
		{
			if (DelegateNode->DelegateReference.GetMemberParentClass() == OldClass)
			{
				OutReferencedFunctions.Add(DelegateNode->DelegateReference.GetMemberName());
			}
		}
		else if (UK2Node_Variable* VarNode = Cast<UK2Node_Variable>(Node))
		{
			if (!VarNode->VariableReference.IsSelfContext() &&
				!VarNode->VariableReference.IsLocalScope() &&
				VarNode->VariableReference.GetMemberParentClass() == OldClass)
			{
				OutReferencedProperties.Add(VarNode->VariableReference.GetMemberName());
			}
		}
	}

	// Phase 2: name-keyed references that don't flow through pins.
	for (UEdGraph* Graph : AllGraphs)
	{
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (UK2Node_ComponentBoundEvent* EventNode = Cast<UK2Node_ComponentBoundEvent>(Node))
			{
				if (EventNode->ComponentPropertyName == VariableName && EventNode->DelegateOwnerClass == OldClass)
				{
					OutReferencedFunctions.Add(EventNode->DelegatePropertyName);
				}
			}
			else if (UK2Node_CallFunctionOnMember* MemberCallNode = Cast<UK2Node_CallFunctionOnMember>(Node))
			{
				if (MemberCallNode->MemberVariableToCallOn.GetMemberName() == VariableName &&
					MemberCallNode->FunctionReference.GetMemberParentClass() == OldClass)
				{
					OutReferencedFunctions.Add(MemberCallNode->FunctionReference.GetMemberName());
				}
			}
		}
	}

	// Phase 3: legacy property-delegate bindings.
	const FString VariableNameString = VariableName.ToString();
	for (const FDelegateEditorBinding& Binding : BP->Bindings)
	{
		if (Binding.ObjectName == VariableNameString && !Binding.PropertyName.IsNone())
		{
			OutReferencedProperties.Add(Binding.PropertyName);
		}
	}

	// Phase 4: animation bindings. Each binding is keyed by widget name; each tracked property
	// inside the bound possessable identifies a property on the widget.
	for (UWidgetAnimation* Animation : BP->Animations)
	{
		if (!Animation || !Animation->MovieScene)
		{
			continue;
		}
		for (const FWidgetAnimationBinding& AnimBinding : Animation->AnimationBindings)
		{
			if (AnimBinding.WidgetName != VariableName)
			{
				continue;
			}
			const FMovieSceneBinding* SceneBinding = Animation->MovieScene->FindBinding(AnimBinding.AnimationGuid);
			if (!SceneBinding)
			{
				continue;
			}
			for (UMovieSceneTrack* Track : SceneBinding->GetTracks())
			{
				if (UMovieScenePropertyTrack* PropertyTrack = Cast<UMovieScenePropertyTrack>(Track))
				{
					const FName AnimatedProperty = PropertyTrack->GetPropertyName();
					if (!AnimatedProperty.IsNone())
					{
						OutReferencedProperties.Add(AnimatedProperty);
					}
				}
			}
		}
	}

	// Phase 5: extension-defined references. Each UWidgetBlueprintExtension reports its own
	// widget-member references via GatherWidgetMemberReferences
	for (const TObjectPtr<UBlueprintExtension>& Extension : BP->GetExtensions())
	{
		if (const UWidgetBlueprintExtension* WidgetExt = Cast<UWidgetBlueprintExtension>(Extension))
		{
			WidgetExt->GatherWidgetMemberReferences(VariableName, OldClass, OutReferencedProperties, OutReferencedFunctions);
		}
	}
}
} // namespace UE::UMGEditor::Private

UWidgetBlueprintEditorSubsystem* UWidgetBlueprintEditorSubsystem::Get()
{
	return GEditor ? GEditor->GetEditorSubsystem<UWidgetBlueprintEditorSubsystem>() : nullptr;
}

UObject* UWidgetBlueprintEditorSubsystem::ResolveToolDispatchTarget() const
{
	return Get();
}

TArray<FName> UWidgetBlueprintEditorSubsystem::GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	if (!Provider->IsRestricted())
	{
		return {};
	}

	// Both are Blueprint-graph authoring affordances - variable exposure and delegate event nodes -
	// that a restricted host shouldn't offer. BindToEventProperty has a deprecated overload, so
	// its name cannot be checked at compile time.
	return {
		GET_FUNCTION_NAME_CHECKED(UWidgetBlueprintEditorSubsystem, ToggleWidgetAsVariable),
		FName(TEXT("BindToEventProperty"))
	};
}

FUMGWidgetInfo UWidgetBlueprintEditorSubsystem::GetWidgetInfo(UWidget* Widget, UPanelWidget* Parent)
{
	FUMGWidgetInfo Info;
	if (!Widget)
	{
		return Info;
	}
	Info.Widget = Widget;
	Info.Parent = Parent;
	Info.Slot = Widget->Slot;

	Info.WidgetClassPath = UE::UMGEditor::Private::GetResolvableClassPath(Widget->GetClass());
	Info.WidgetName = Widget->GetFName();
	Info.bIsVariable = Widget->bIsVariable;
	Info.bInherited = false;
	return Info;
}

// ============================================================================
// Preview export
// ============================================================================

bool UWidgetBlueprintEditorSubsystem::ExportWidgetPreviewToPNG(UWidgetBlueprint* WidgetBlueprint, const FString& Filename)
{
	if (!WidgetBlueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("ExportWidgetPreviewToPNG: WidgetBlueprint is required."));
		return false;
	}

	if (Filename.TrimStartAndEnd().IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("ExportWidgetPreviewToPNG: Filename is required."));
		return false;
	}

	if (!WidgetBlueprint->GeneratedClass)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("ExportWidgetPreviewToPNG: '%s' has no generated class. Compile it first."), *WidgetBlueprint->GetName()));
		return false;
	}

	if (!FSlateApplication::IsInitialized() || !FApp::CanEverRender())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("ExportWidgetPreviewToPNG: Rendering is unavailable in a commandlet or with -nullrhi."));
		return false;
	}

	// Without an open editor there is no designer preview, so render a design time instance like the Content Browser thumbnail renderer does.
	FWidgetBlueprintEditor* BlueprintEditor = Private::GetWidgetBlueprintEditorIfOpen(WidgetBlueprint);
	UUserWidget* EditorPreview = BlueprintEditor ? BlueprintEditor->GetPreview() : nullptr;
	UUserWidget* PreviewWidget = EditorPreview ? EditorPreview : FWidgetBlueprintEditorUtils::CreateUserWidgetFromBlueprint(
		GEditor->GetEditorWorldContext().World(),
		WidgetBlueprint,
		FWidgetBlueprintEditorUtils::FCreateWidgetFromBlueprintParams{ EWidgetDesignFlags::Designing | EWidgetDesignFlags::ExecutePreConstruct });
	ON_SCOPE_EXIT
	{
		if (PreviewWidget != EditorPreview)
		{
			FWidgetBlueprintEditorUtils::DestroyUserWidget(PreviewWidget);
		}
	};

	UTextureRenderTarget2D* RenderTarget2D = NewObject<UTextureRenderTarget2D>();
	if (!FWidgetBlueprintEditorUtils::DrawSWidgetInRenderTarget(PreviewWidget, RenderTarget2D).IsSet())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("ExportWidgetPreviewToPNG: Failed to create image source."));
		return false;
	}

	FBufferArchive Buffer;
	if (!FImageUtils::ExportRenderTarget2DAsPNG(RenderTarget2D, Buffer))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("ExportWidgetPreviewToPNG: Failed to encode the preview as PNG."));
		return false;
	}

	if (!FFileHelper::SaveArrayToFile(Buffer, *Filename))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("ExportWidgetPreviewToPNG: Failed to write '%s'."), *Filename));
		return false;
	}
	return true;
}

// ============================================================================
// Creation
// ============================================================================

UWidgetBlueprint* UWidgetBlueprintEditorSubsystem::CreateWidgetBlueprint(const FString& FolderPath, const FString& AssetName, TSubclassOf<UUserWidget> ParentClass)
{
	if (FolderPath.IsEmpty() || AssetName.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CreateWidgetBlueprint: FolderPath and AssetName are required."));
		return nullptr;
	}

	if (!ParentClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CreateWidgetBlueprint: ParentClass is required."));
		return nullptr;
	}

	if (!UE::PropertyEditor::IsClassAllowed(ParentClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CreateWidgetBlueprint: ParentClass '%s' is not permitted in this project."), *ParentClass->GetName()));
		return nullptr;
	}

	FString NormalizedPath = FolderPath;
	if (!NormalizedPath.StartsWith(TEXT("/")))
	{
		NormalizedPath = TEXT("/") + NormalizedPath;
	}
	NormalizedPath.RemoveFromEnd(TEXT("/"));

	if (!UE::UMGEditor::Private::ValidateAssetPath(NormalizedPath))
	{
		return nullptr;
	}

	const FString PackagePath = NormalizedPath / AssetName;

	// Do not clobber an existing asset.
	if (FindPackage(nullptr, *PackagePath))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CreateWidgetBlueprint: Failed to create blueprint '%s' at '%s'. The path already exists."),
			*AssetName, *FolderPath));
		return nullptr;
	}

	UPackage* Package = CreatePackage(*PackagePath);
	if (!Package)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CreateWidgetBlueprint: Failed to create package for blueprint '%s' at '%s'."),
			*AssetName, *FolderPath));
		return nullptr;
	}

	UClass* RootWidgetClass = GetDefault<UUMGEditorProjectSettings>()->DefaultRootWidget;

	UWidgetBlueprint* BP = UWidgetBlueprintEditorSubsystem::CreateWidgetBlueprint(Package, FName(*AssetName), BPTYPE_Normal, ParentClass, RootWidgetClass, NAME_None, /*bRegisterAndCompile=*/true);

	if (!BP)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CreateWidgetBlueprint: Failed to create blueprint '%s' at '%s'."),
			*AssetName, *FolderPath));
		return nullptr;
	}

	return BP;
}

bool UWidgetBlueprintEditorSubsystem::BindToEventProperty(UWidgetBlueprint* WidgetBlueprint, FName EventName, FName PropertyName, UClass* PropertyClass, bool bShouldJumpToNode)
{
	FText ErrorMessage;
	const bool bResult = UWidgetBlueprintEditorSubsystem::BindToEventProperty(WidgetBlueprint, EventName, PropertyName, PropertyClass, bShouldJumpToNode, ErrorMessage);

	// Jumping to an already bound node fails without a message.
	if (!bResult && !ErrorMessage.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(ErrorMessage.ToString());
	}

	return bResult;
}

FUMGWidgetInfo UWidgetBlueprintEditorSubsystem::CreateAndAddWidget(UWidgetBlueprint* WidgetBlueprint, TSubclassOf<UWidget> WidgetClass, const FString& WidgetDisplayName, UWidget* ParentWidget, int32 ChildIndex)
{
	FUMGWidgetInfo EmptyInfo;

	if (!WidgetBlueprint || !WidgetClass.Get())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CreateAndAddWidget: WidgetBlueprint and WidgetClass is required."));
		return EmptyInfo;
	}

	if (!UE::PropertyEditor::IsClassAllowed(WidgetClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CreateAndAddWidget: WidgetClass '%s' is not permitted in this project."), *WidgetClass->GetName()));
		return EmptyInfo;
	}

	FText OutErrorMessage;

	UWidget* NewWidget = UE::UMGEditor::Private::ConstructWidgetInstance(WidgetBlueprint, WidgetClass, OutErrorMessage);

	if (!NewWidget)
	{
		if (!OutErrorMessage.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("CreateAndAddWidget: '%s'."), *OutErrorMessage.ToString()));
		}
		else
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("CreateAndAddWidget: Failed to construct widget."));
		}

		return EmptyInfo;
	}

	OutErrorMessage = FText::GetEmpty();
	if (!UWidgetBlueprintEditorSubsystem::VerifyWidgetRename(WidgetBlueprint, NewWidget, FText::FromString(WidgetDisplayName), OutErrorMessage))
	{
		UWidgetBlueprintEditorSubsystem::RemoveTransientWidgetFromTree(WidgetBlueprint, NewWidget);

		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CreateAndAddWidget: '%s'."), *OutErrorMessage.ToString()));
		return EmptyInfo;
	}

	if (!UWidgetBlueprintEditorSubsystem::AddWidget(WidgetBlueprint, NewWidget, ParentWidget, ChildIndex, OutErrorMessage))
	{
		UWidgetBlueprintEditorSubsystem::RemoveTransientWidgetFromTree(WidgetBlueprint, NewWidget);

		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CreateAndAddWidget: '%s'."), *OutErrorMessage.ToString()));
		return EmptyInfo;
	}

	if (!UWidgetBlueprintEditorSubsystem::RenameWidgetInternal(WidgetBlueprint, NewWidget, WidgetDisplayName))
	{
		OutErrorMessage = FText::GetEmpty();
		UWidgetBlueprintEditorSubsystem::RemoveWidget(WidgetBlueprint, NewWidget, OutErrorMessage);

			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("CreateAndAddWidget: Failed to name widget to '%s'. Deleting the widget."), *WidgetDisplayName));
		return EmptyInfo;
	}

	UPanelWidget* ActualParent = NewWidget->GetParent();
	return UWidgetBlueprintEditorSubsystem::GetWidgetInfo(NewWidget, ActualParent);
}

FUMGWidgetInfo UWidgetBlueprintEditorSubsystem::SetNamedSlotContent(UWidgetBlueprint* WidgetBlueprint, FName SlotName, TSubclassOf<UWidget> WidgetClass, FName WidgetName, UWidget* HostWidget)
{
	FUMGWidgetInfo EmptyInfo;

	if (!WidgetBlueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetNamedSlotContent: WidgetBlueprint is required."));
		return EmptyInfo;
	}

	if (SlotName.IsNone() || !WidgetClass || WidgetName.IsNone())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetNamedSlotContent: SlotName, WidgetClass, and WidgetName are required."));
		return EmptyInfo;
	}

	if (!UE::PropertyEditor::IsClassAllowed(WidgetClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetNamedSlotContent: WidgetClass '%s' is not permitted in this project."), *WidgetClass->GetName()));
		return EmptyInfo;
	}

	if (WidgetClass->HasAnyClassFlags(CLASS_Abstract))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetNamedSlotContent: '%s' is abstract and cannot be instantiated."), *WidgetClass->GetName()));
		return EmptyInfo;
	}

	if (UE::UMGEditor::Private::IsParentClassPropertyName(WidgetBlueprint, WidgetName))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetNamedSlotContent: '%s' conflicts with a C++ property on the parent class."), *WidgetName.ToString()));
		return EmptyInfo;
	}

	UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;
	if (!WidgetTree)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetNamedSlotContent: WidgetBlueprint has no WidgetTree."));
		return EmptyInfo;
	}

	INamedSlotInterface* SlotHost = nullptr;
	TArray<FName> AvailableSlotNames;
	if (!HostWidget)
	{
		SlotHost = WidgetTree;
		AvailableSlotNames = WidgetBlueprint->GetInheritedAvailableNamedSlots();
	}
	else
	{
		if (WidgetTree->FindWidget(HostWidget->GetFName()) != HostWidget)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("SetNamedSlotContent: HostWidget '%s' does not belong to WidgetBlueprint '%s'. The passed host must be in the widget blueprint's tree."), *HostWidget->GetName(), *WidgetBlueprint->GetName()));
			return EmptyInfo;
		}

		SlotHost = Cast<INamedSlotInterface>(HostWidget);
		if (!SlotHost)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("SetNamedSlotContent: HostWidget '%s' (%s) does not implement INamedSlotInterface."),
				*HostWidget->GetName(), *HostWidget->GetClass()->GetName()));
			return EmptyInfo;
		}
		SlotHost->GetSlotNames(AvailableSlotNames);
	}

	// SetContentForSlot does not validate SlotName, so an unknown name leaves an orphaned widget or a dangling binding.
	if (!AvailableSlotNames.Contains(SlotName))
	{
		if (HostWidget)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("SetNamedSlotContent: named slot '%s' does not exist on HostWidget '%s'."),
				*SlotName.ToString(), *HostWidget->GetName()));
		}
		else
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("SetNamedSlotContent: named slot '%s' does not exist on the widget blueprint."),
				*SlotName.ToString()));
		}
		return EmptyInfo;
	}

	// If widget already exists in the tree, reparent it into the named slot
	UWidget* ExistingWidget = WidgetTree->FindWidget(WidgetName);
	if (ExistingWidget)
	{
		if (HostWidget && !UWidgetBlueprintEditorSubsystem::IsParentChildCycleFree(WidgetBlueprint, ExistingWidget, HostWidget))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("SetNamedSlotContent: widget '%s' cannot be placed inside itself or one of its descendants."), *WidgetName.ToString()));
			return EmptyInfo;
		}

		UWidgetBlueprintEditorSubsystem::MoveContentToNamedSlot(WidgetBlueprint, SlotHost, SlotName, ExistingWidget);

		FUMGWidgetInfo ExistingInfo = UWidgetBlueprintEditorSubsystem::GetWidgetInfo(ExistingWidget, nullptr);
		ExistingInfo.NamedSlotHost = HostWidget;
		return ExistingInfo;
	}

	FString WidgetNameString = WidgetName.ToString();
	FText OutErrorMessage = FText::GetEmpty();

	UWidget* NewWidget = UE::UMGEditor::Private::ConstructWidgetInstance(WidgetBlueprint, WidgetClass, OutErrorMessage);

	if (!NewWidget)
	{
		if (!OutErrorMessage.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("SetNamedSlotContent: '%s'."), *OutErrorMessage.ToString()));
		}
		else
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("SetNamedSlotContent: Failed to construct widget '%s'."), *WidgetNameString));
		}
		return EmptyInfo;
	}

	OutErrorMessage = FText::GetEmpty();
	if (!UWidgetBlueprintEditorSubsystem::VerifyWidgetRename(WidgetBlueprint, NewWidget, FText::FromString(WidgetNameString), OutErrorMessage))
	{
		UWidgetBlueprintEditorSubsystem::RemoveTransientWidgetFromTree(WidgetBlueprint, NewWidget);

		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetNamedSlotContent: '%s'."), *OutErrorMessage.ToString()));
		return EmptyInfo;
	}

	UWidgetBlueprintEditorSubsystem::AddNewContentToNamedSlot(WidgetBlueprint, SlotHost, SlotName, NewWidget);

	if (!UWidgetBlueprintEditorSubsystem::RenameWidgetInternal(WidgetBlueprint, NewWidget, WidgetNameString))
	{
		OutErrorMessage = FText::GetEmpty();
		UWidgetBlueprintEditorSubsystem::RemoveWidget(WidgetBlueprint, NewWidget, OutErrorMessage);

		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetNamedSlotContent: Failed to name widget to '%s'. Deleting the widget."), *WidgetNameString));
		return EmptyInfo;
	}

	FUMGWidgetInfo NewInfo = UWidgetBlueprintEditorSubsystem::GetWidgetInfo(NewWidget, nullptr);
	NewInfo.NamedSlotHost = HostWidget;
	return NewInfo;

}

// ============================================================================
// Thumbnail
// ============================================================================

UTexture2D* UWidgetBlueprintEditorSubsystem::CaptureWidgetThumbnail(UWidgetBlueprint* WidgetBlueprint)
{
	if (!WidgetBlueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("CaptureWidgetThumbnail: WidgetBlueprint is required.")));
		return nullptr;
	}

	if (!WidgetBlueprint->GeneratedClass)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CaptureWidgetThumbnail: '%s' has no generated class. Compile it first."), *WidgetBlueprint->GetName()));

		return nullptr;
	}

	if (!FSlateApplication::IsInitialized() || !FApp::CanEverRender())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CaptureWidgetThumbnail: Rendering is unavailable in a commandlet or with -nullrhi."));

		return nullptr;
	}

	// Without an open editor there is no designer preview, so render a design time instance like the Content Browser thumbnail renderer does.
	FWidgetBlueprintEditor* BlueprintEditor = Private::GetWidgetBlueprintEditorIfOpen(WidgetBlueprint);
	UUserWidget* EditorPreview = BlueprintEditor ? BlueprintEditor->GetPreview() : nullptr;
	UUserWidget* PreviewWidget = EditorPreview ? EditorPreview : FWidgetBlueprintEditorUtils::CreateUserWidgetFromBlueprint(
		GEditor->GetEditorWorldContext().World(),
		WidgetBlueprint,
		FWidgetBlueprintEditorUtils::FCreateWidgetFromBlueprintParams{ EWidgetDesignFlags::Designing | EWidgetDesignFlags::ExecutePreConstruct });
	ON_SCOPE_EXIT
	{
		if (PreviewWidget != EditorPreview)
		{
			FWidgetBlueprintEditorUtils::DestroyUserWidget(PreviewWidget);
		}
	};

	UTextureRenderTarget2D* RenderTarget2D = NewObject<UTextureRenderTarget2D>();
	const TOptional<FWidgetBlueprintEditorUtils::FWidgetThumbnailProperties> ScaleAndOffset =
		FWidgetBlueprintEditorUtils::DrawSWidgetInRenderTargetForThumbnail(
			PreviewWidget, RenderTarget2D, FVector2D(256.f, 256.f), TOptional<FVector2D>(), EThumbnailPreviewSizeMode::MatchDesignerMode);
	if (!ScaleAndOffset.IsSet())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("CaptureWidgetThumbnail: The preview could not be drawn.")));

		return nullptr;
	}

	FImage Image;
	if (!FImageUtils::GetRenderTargetImage(RenderTarget2D, Image))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("CaptureWidgetThumbnail: The drawn preview could not be read back.")));

		return nullptr;
	}

	FWidgetBlueprintEditorUtils::SetImageAsAssetThumbnail(WidgetBlueprint, Image);
	return WidgetBlueprint->ThumbnailImage;
}

// ============================================================================
// Query
// ============================================================================

FUMGWidgetTreeInfo UWidgetBlueprintEditorSubsystem::GetWidgets(UWidgetBlueprint* WidgetBlueprint)
{
	FUMGWidgetTreeInfo Result;

	if (!WidgetBlueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetWidgets: WidgetBlueprint is required."));
		return Result;
	}

	if (!WidgetBlueprint->WidgetTree)
	{
		return Result;
	}

	UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;
	// A child of a Widget Blueprint has no root of its own; its layout is the parent's tree.
	const UWidgetBlueprint* TreeOwner = FindWidgetTreeOwningBlueprint(WidgetBlueprint);
	UWidgetTree* LayoutTree = TreeOwner->WidgetTree;

	Result.Info.ParentClass = TSubclassOf<UUserWidget>(WidgetBlueprint->ParentClass);

	if (LayoutTree->RootWidget)
	{
		Result.Info.RootWidgetClass = LayoutTree->RootWidget->GetClass();
	}

	const TMap<FName, UWidget*> InheritedSlotContent = Private::CollectInheritedNamedSlotContent(WidgetBlueprint, TreeOwner);
	if (LayoutTree->RootWidget)
	{
		UE::UMGEditor::Private::CollectWidgets(LayoutTree->RootWidget, nullptr, nullptr, WidgetBlueprint, InheritedSlotContent, Result.Widgets);
	}

	// Collect inherited named slot content. Content filling a slot in a parent Widget Blueprint's layout was
	// already collected in place above; content whose slot no longer exists there is still listed.
	for (const auto& Binding : WidgetTree->NamedSlotBindings)
	{
		const bool bCollectedInPlace = Result.Widgets.ContainsByPredicate([&Binding](const FUMGWidgetInfo& Info)
		{
			return Info.Widget == Binding.Value;
		});
		if (Binding.Value && !bCollectedInPlace)
		{
			UE::UMGEditor::Private::CollectWidgets(Binding.Value, nullptr, nullptr, WidgetBlueprint, InheritedSlotContent, Result.Widgets);
		}
	}

	// Collect any remaining widgets not reached by the tree walk (e.g. named slot
	// content on inherited C++ host widgets outside the panel hierarchy).
	TSet<UWidget*> Visited;
	for (const FUMGWidgetInfo& Info : Result.Widgets)
	{
		Visited.Add(Info.Widget.Get());
	}
	LayoutTree->ForEachWidget([&](UWidget* Widget)
	{
		if (Widget && !Visited.Contains(Widget))
		{
			FUMGWidgetInfo Info;
			Info.Widget = Widget;
			Info.Parent = Widget->GetParent();
			Info.Slot = Widget->Slot;
			Info.WidgetClassPath = UE::UMGEditor::Private::GetResolvableClassPath(Widget->GetClass());
			Info.WidgetName = Widget->GetFName();
			Info.bInherited = UE::UMGEditor::Private::IsInheritedWidget(WidgetBlueprint, Widget);
			Info.bIsVariable = Widget->bIsVariable;
			Result.Widgets.Add(MoveTemp(Info));
		}
	});

	// Placeholder entries (null Widget) for BindWidget properties declared in C++ but not yet in the tree.
	// Skipped when the tree is empty (uninitialized blueprint).
	TSet<FName> WidgetNamesInTree;
	for (const FUMGWidgetInfo& Info : Result.Widgets)
	{
		WidgetNamesInTree.Add(Info.WidgetName);
	}
	if (LayoutTree->RootWidget && WidgetBlueprint->ParentClass)
	{
		UClass* ParentClass = WidgetBlueprint->ParentClass;
		for (TFieldIterator<FObjectProperty> It(ParentClass, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			if (It->PropertyClass && It->PropertyClass->IsChildOf(UWidget::StaticClass())
				&& (It->HasMetaData(TEXT("BindWidget")) || It->HasMetaData(TEXT("BindWidgetOptional"))))
			{
				FName PropName = It->GetFName();
				if (!WidgetNamesInTree.Contains(PropName))
				{
					FUMGWidgetInfo Placeholder;
					Placeholder.WidgetClassPath = FSoftClassPath(It->PropertyClass);
					Placeholder.WidgetName = PropName;
					Placeholder.bInherited = true;
					Result.Widgets.Add(MoveTemp(Placeholder));
				}
			}
		}
	}

	// Populate UIComponents for each widget from the extension of the blueprint that owns it; an inherited
	// widget's components live on its parent blueprint.
	for (FUMGWidgetInfo& WidgetInfo : Result.Widgets)
	{
		if (!WidgetInfo.Widget)
		{
			continue;
		}
		const UWidgetBlueprint* ComponentOwner = WidgetInfo.Widget->GetTypedOuter<UWidgetBlueprint>();
		if (UUIComponentWidgetBlueprintExtension* Ext = UWidgetBlueprintExtension::GetExtension<UUIComponentWidgetBlueprintExtension>(ComponentOwner ? ComponentOwner : WidgetBlueprint))
		{
			for (UUIComponent* Comp : Ext->GetComponentsFor(WidgetInfo.Widget.Get()))
			{
				if (Comp)
				{
					FUMGUIComponentInfo CompInfo;
					CompInfo.Component = Comp;
					CompInfo.ComponentClassPath = UE::UMGEditor::Private::GetResolvableClassPath(Comp->GetClass());
					WidgetInfo.UIComponents.Add(MoveTemp(CompInfo));
				}
			}
		}
	}

	Result.Info.WidgetCount = Result.Widgets.Num();
	for (const FUMGWidgetInfo& WidgetInfo : Result.Widgets)
	{
		if (WidgetInfo.bInherited)
		{
			Result.Info.InheritedWidgetCount++;
		}
	}

	Result.Info.NamedSlotCount = WidgetTree->NamedSlotBindings.Num();
	WidgetTree->ForEachWidget([&](UWidget* Widget)
	{
		if (INamedSlotInterface* SlotHost = Cast<INamedSlotInterface>(Widget))
		{
			TArray<FName> SlotNames;
			SlotHost->GetSlotNames(SlotNames);
			for (const FName& SlotName : SlotNames)
			{
				if (SlotHost->GetContentForSlot(SlotName))
				{
					Result.Info.NamedSlotCount++;
				}
			}
		}
	});

	return Result;
}

TArray<FUMGNamedSlotEntry> UWidgetBlueprintEditorSubsystem::GetNamedSlots(UWidgetBlueprint* WidgetBlueprint)
{
	TArray<FUMGNamedSlotEntry> Result;

	if (!WidgetBlueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetNamedSlots: WidgetBlueprint is required."));
		return Result;
	}

	if (!WidgetBlueprint->WidgetTree)
	{
		return Result;
	}

	UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;

	// Read inherited slot content from the live tree, not the generated class, so uncompiled edits show.
	for (const FName& SlotName : WidgetBlueprint->GetInheritedAvailableNamedSlots())
	{
		FUMGNamedSlotEntry Entry;
		Entry.SlotName = SlotName;
		// HostWidget nullptr = inherited from parent class
		Entry.ContentWidget = WidgetTree->GetContentForSlot(SlotName);
		Result.Add(MoveTemp(Entry));
	}

	// Named slots on widget instances in the tree
	WidgetTree->ForEachWidget([&](UWidget* Widget)
	{
		if (INamedSlotInterface* SlotHost = Cast<INamedSlotInterface>(Widget))
		{
			TArray<FName> SlotNames;
			SlotHost->GetSlotNames(SlotNames);
			for (const FName& SlotName : SlotNames)
			{
				if (UWidget* Content = SlotHost->GetContentForSlot(SlotName))
				{
					FUMGNamedSlotEntry Entry;
					Entry.SlotName = SlotName;
					Entry.HostWidget = Widget;
					Entry.ContentWidget = Content;
					Result.Add(MoveTemp(Entry));
				}
			}
		}
	});

	return Result;
}

FWidgetReplacementReport UWidgetBlueprintEditorSubsystem::ReplaceWidgetWithTemplate(UWidgetBlueprint* WidgetBlueprint, UWidget* WidgetToReplace, TSubclassOf<UWidget> TemplateClass)
{
	FWidgetReplacementReport Report;

	if (!WidgetBlueprint || !WidgetToReplace || !TemplateClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("ReplaceWidgetWithTemplate: WidgetBlueprint, WidgetToReplace, and TemplateClass must all be valid."));
		return Report;
	}

	if (!UE::PropertyEditor::IsClassAllowed(TemplateClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("ReplaceWidgetWithTemplate: TemplateClass '%s' is not permitted in this project."), *TemplateClass->GetName()));
		return Report;
	}

	// Public members with no compatible counterpart on the new class, and the subset the blueprint references.
	UClass* OldClass = WidgetToReplace->GetClass();
	const FName OriginalName = WidgetToReplace->GetFName();

	UE::UMGEditor::Private::CollectUnmatchedMembers(OldClass, TemplateClass, Report.UnmatchedProperties, Report.UnmatchedFunctions);

	TSet<FName> ReferencedProperties;
	TSet<FName> ReferencedFunctions;
	UE::UMGEditor::Private::CollectReferencedMembers(WidgetBlueprint, OldClass, OriginalName, ReferencedProperties, ReferencedFunctions);

	for (const FWidgetUnmatchedMember& UnmatchedProperty : Report.UnmatchedProperties)
	{
		if (ReferencedProperties.Contains(UnmatchedProperty.Name))
		{
			Report.UnmatchedReferencedProperties.Add(UnmatchedProperty);
		}
	}
	for (const FWidgetUnmatchedMember& UnmatchedFunction : Report.UnmatchedFunctions)
	{
		if (ReferencedFunctions.Contains(UnmatchedFunction.Name))
		{
			Report.UnmatchedReferencedFunctions.Add(UnmatchedFunction);
		}
	}

	// Not a hard fail: callers may replace first and remap references to differently named members afterwards.
	if (Report.UnmatchedReferencedProperties.Num() > 0 || Report.UnmatchedReferencedFunctions.Num() > 0)
	{
		TArray<FString> Lines;
		Lines.Reserve(Report.UnmatchedReferencedProperties.Num() + Report.UnmatchedReferencedFunctions.Num() + 2);

		if (Report.UnmatchedReferencedProperties.Num() > 0)
		{
			Lines.Add(FString::Printf(TEXT("Properties (%d):"), Report.UnmatchedReferencedProperties.Num()));
			for (const FWidgetUnmatchedMember& Member : Report.UnmatchedReferencedProperties)
			{
				Lines.Add(FString::Printf(TEXT("  - %s: %s"), *Member.Name.ToString(), *Member.Reason.ToString()));
			}
		}
		if (Report.UnmatchedReferencedFunctions.Num() > 0)
		{
			Lines.Add(FString::Printf(TEXT("Functions (%d):"), Report.UnmatchedReferencedFunctions.Num()));
			for (const FWidgetUnmatchedMember& Member : Report.UnmatchedReferencedFunctions)
			{
				Lines.Add(FString::Printf(TEXT("  - %s: %s"), *Member.Name.ToString(), *Member.Reason.ToString()));
			}
		}

		Report.MissingReferencesWarning = FText::Format(
			NSLOCTEXT("UMGToolSet", "ReplaceWidgetWithTemplate_UnmatchedReferencedMembers",
				"Warning on replacing widget '{0}' with class '{1}': {2} member(s) referenced by the blueprint have no compatible counterpart on the new class. Remove or update those references, otherwise the widget blueprint won't compile.\n\n{3}"),
			FText::FromName(OriginalName),
			FText::FromString(TemplateClass->GetName()),
			FText::AsNumber(Report.UnmatchedReferencedProperties.Num() + Report.UnmatchedReferencedFunctions.Num()),
			FText::FromString(FString::Join(Lines, TEXT("\n"))));

		UE_LOGF(LogUMGEditor, Warning, "%ls", *Report.MissingReferencesWarning.ToString());
	}

	FText ReplaceError;
	if (!UWidgetBlueprintEditorSubsystem::ReplaceWidgetWithTemplate(WidgetBlueprint, WidgetToReplace, TemplateClass, ReplaceError))
	{
		UKismetSystemLibrary::RaiseScriptError(ReplaceError.ToString());
		return Report;
	}

	Report.bSuccess = true;
	return Report;
}

bool UWidgetBlueprintEditorSubsystem::ReplaceWidgetWithNamedSlot(UWidgetBlueprint* WidgetBlueprint, UWidget* WidgetToReplace, FName NamedSlot, bool bWarnAndAskUser)
{
	const FWidgetBlueprintEditorUtils::EDeleteWidgetWarningType DeleteWarningType = bWarnAndAskUser
		? FWidgetBlueprintEditorUtils::EDeleteWidgetWarningType::WarnAndAskUser
		: FWidgetBlueprintEditorUtils::EDeleteWidgetWarningType::DeleteSilently;

	FText OutErrorMessage;
	if (!UWidgetBlueprintEditorSubsystem::ReplaceWidgetWithNamedSlot(WidgetBlueprint, WidgetToReplace, NamedSlot, DeleteWarningType, OutErrorMessage))
	{
		UKismetSystemLibrary::RaiseScriptError(OutErrorMessage.ToString());
		return false;
	}
	return true;
}

bool UWidgetBlueprintEditorSubsystem::ReplaceWidgetWithChild(UWidgetBlueprint* WidgetBlueprint, UWidget* WidgetToReplace)
{
	FText OutErrorMessage;
	if (!UWidgetBlueprintEditorSubsystem::ReplaceWidgetWithChild(WidgetBlueprint, WidgetToReplace, OutErrorMessage))
	{
		UKismetSystemLibrary::RaiseScriptError(OutErrorMessage.ToString());
		return false;
	}
	return true;
}

namespace UE::UMGEditor::Private
{
	/** The widgets the compiler matches to BindWidget properties: the nearest blueprint with source widgets, then its parent blueprint's. */
	TArray<UWidget*> GetBindableSourceWidgets(UWidgetBlueprint* WidgetBlueprint)
	{
		TArray<UWidget*> Widgets;
		UWidgetBlueprint* WidgetBPToScan = WidgetBlueprint;
		while (WidgetBPToScan != nullptr)
		{
			Widgets = WidgetBPToScan->GetAllSourceWidgets();
			WidgetBPToScan = WidgetBPToScan->ParentClass && WidgetBPToScan->ParentClass->ClassGeneratedBy ? Cast<UWidgetBlueprint>(WidgetBPToScan->ParentClass->ClassGeneratedBy) : nullptr;
			if (Widgets.Num() != 0)
			{
				if (WidgetBPToScan != nullptr)
				{
					Widgets.Append(WidgetBPToScan->GetAllSourceWidgets());
				}
				break;
			}
		}
		return Widgets;
	}

	/** The animations of the blueprint and of every parent widget blueprint. */
	TArray<UWidgetAnimation*> GetBindableSourceAnimations(UWidgetBlueprint* WidgetBlueprint)
	{
		TArray<UWidgetAnimation*> WidgetAnimations;
		UWidgetBlueprint* WidgetBPToScan = WidgetBlueprint;
		while (WidgetBPToScan != nullptr)
		{
			WidgetAnimations.Append(WidgetBPToScan->Animations);
			WidgetBPToScan = WidgetBPToScan->ParentClass && WidgetBPToScan->ParentClass->ClassGeneratedBy ? Cast<UWidgetBlueprint>(WidgetBPToScan->ParentClass->ClassGeneratedBy) : nullptr;
		}
		return WidgetAnimations;
	}
} // namespace UE::UMGEditor::Private

TArray<FUMGBindWidgetRequirement> UWidgetBlueprintEditorSubsystem::GetBindWidgetRequirements(UWidgetBlueprint* WidgetBlueprint)
{
	TArray<FUMGBindWidgetRequirement> Result;
	if (!WidgetBlueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetBindWidgetRequirements: WidgetBlueprint is required."));
		return Result;
	}

	const TArray<UWidget*> AllWidgets = UE::UMGEditor::Private::GetBindableSourceWidgets(WidgetBlueprint);
	const TArray<UWidgetAnimation*> AllWidgetAnimations = UE::UMGEditor::Private::GetBindableSourceAnimations(WidgetBlueprint);

	TSet<FName> ProcessedPropertyNames;

	auto ProcessBindWidgetProperties = [&Result, &AllWidgets, &AllWidgetAnimations, &ProcessedPropertyNames](UClass* ClassToScan, EFieldIterationFlags IterationFlags)
	{
		if (!ClassToScan)
		{
			return;
		}

		for (FObjectProperty* WidgetProperty : TFieldRange<FObjectProperty>(ClassToScan, IterationFlags))
		{
			if (ProcessedPropertyNames.Contains(WidgetProperty->GetFName()))
			{
				continue;
			}

			const bool bIsWidgetProperty = WidgetProperty->PropertyClass->IsChildOf(UWidget::StaticClass());
			const bool bIsAnimationProperty = !bIsWidgetProperty && WidgetProperty->PropertyClass->IsChildOf(UWidgetAnimation::StaticClass());

			bool bIsOptional = false;
			if ((bIsWidgetProperty && FWidgetBlueprintEditorUtils::IsBindWidgetProperty(WidgetProperty, bIsOptional))
				|| (bIsAnimationProperty && FWidgetBlueprintEditorUtils::IsBindWidgetAnimProperty(WidgetProperty, bIsOptional)))
			{
				ProcessedPropertyNames.Add(WidgetProperty->GetFName());

				FUMGBindWidgetRequirement& Requirement = Result.AddDefaulted_GetRef();
				Requirement.PropertyName = WidgetProperty->GetFName();
				Requirement.RequiredClass = WidgetProperty->PropertyClass;
				Requirement.DeclaringClass = WidgetProperty->GetOwnerClass();
				Requirement.bIsAnimation = bIsAnimationProperty;
				Requirement.bIsOptional = bIsOptional;

				const UObject* BoundObject = nullptr;
				if (bIsWidgetProperty)
				{
					UWidget* const* FoundWidget = AllWidgets.FindByPredicate([WidgetProperty](const UWidget* Widget) { return Widget->GetFName() == WidgetProperty->GetFName(); });
					BoundObject = FoundWidget ? *FoundWidget : nullptr;
				}
				else
				{
					UWidgetAnimation* const* FoundAnimation = AllWidgetAnimations.FindByPredicate([WidgetProperty](const UWidgetAnimation* Animation) { return Animation->GetFName() == WidgetProperty->GetFName(); });
					BoundObject = FoundAnimation ? *FoundAnimation : nullptr;
				}
				Requirement.bIsBound = BoundObject != nullptr;
				Requirement.bIsCorrectClass = BoundObject && BoundObject->IsA(WidgetProperty->PropertyClass);
			}
		}
	};

	ProcessBindWidgetProperties(WidgetBlueprint->ParentClass, EFieldIterationFlags::IncludeSuper);
	ProcessBindWidgetProperties(WidgetBlueprint->SkeletonGeneratedClass, EFieldIterationFlags::None);

	return Result;
}

TArray<FSoftObjectPath> UWidgetBlueprintEditorSubsystem::ListWidgetBlueprints(const FString& FolderPath)
{
	TArray<FSoftObjectPath> Result;

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

	FARFilter Filter;
	Filter.ClassPaths.Add(UWidgetBlueprint::StaticClass()->GetClassPathName());
	Filter.bRecursivePaths = true;
	Filter.bRecursiveClasses = true;

	FString NormalizedPath = FolderPath;
	if (!NormalizedPath.StartsWith(TEXT("/")))
	{
		NormalizedPath = TEXT("/") + NormalizedPath;
	}
	if (!NormalizedPath.EndsWith(TEXT("/")))
	{
		NormalizedPath += TEXT("/");
	}
	Filter.PackagePaths.Add(FName(*NormalizedPath));

	TArray<FAssetData> AssetDataList;
	AssetRegistry.GetAssets(Filter, AssetDataList);

	for (const FAssetData& AssetData : AssetDataList)
	{
		Result.Add(AssetData.GetSoftObjectPath());
	}

	return Result;
}

TArray<FUMGWidgetClassEntry> UWidgetBlueprintEditorSubsystem::ListWidgetClasses(const FString& Filter)
{
	TArray<FUMGWidgetClassEntry> Result;

	for (TObjectIterator<UClass> It; It; ++It)
	{
		UClass* Class = *It;
		if (!Class->IsChildOf(UWidget::StaticClass()))
		{
			continue;
		}
		if (Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated))
		{
			continue;
		}

		if (!UE::PropertyEditor::IsClassAllowed(Class))
		{
			continue;
		}

		if (!Filter.IsEmpty() && !Class->GetName().Contains(Filter))
		{
			continue;
		}

		Result.Add(UE::UMGEditor::Private::MakeWidgetClassEntry(Class));
	}

	return Result;
}

FUMGWidgetClassEntry UWidgetBlueprintEditorSubsystem::GetWidgetClassInfo(TSubclassOf<UWidget> WidgetClass)
{
	if (!WidgetClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetWidgetClassInfo: WidgetClass is required."));
		return FUMGWidgetClassEntry();
	}

	return UE::UMGEditor::Private::MakeWidgetClassEntry(WidgetClass.Get());
}

FUMGNavigationDoc UWidgetBlueprintEditorSubsystem::GetContainerWidgetNavigationDoc(TSubclassOf<UWidget> WidgetClass)
{
	if (!WidgetClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetContainerWidgetNavigationDoc: WidgetClass is required."));
		return FUMGNavigationDoc();
	}

	return UE::UMGEditor::Private::MakeNavigationDoc(WidgetClass.Get());
}

// ============================================================================
// Palette Favorites
// ============================================================================

TArray<FString> UWidgetBlueprintEditorSubsystem::GetPaletteFavorites()
{
	return GetDefault<UWidgetDesignerSettings>()->Favorites->GetFavorites();
}

void UWidgetBlueprintEditorSubsystem::AddPaletteFavorite(const FString& EntryName)
{
	if (EntryName.TrimStartAndEnd().IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddPaletteFavorite: EntryName is required."));
		return;
	}

	GetDefault<UWidgetDesignerSettings>()->Favorites->Add(EntryName);
}

void UWidgetBlueprintEditorSubsystem::RemovePaletteFavorite(const FString& EntryName)
{
	UWidgetPaletteFavorites* Favorites = GetDefault<UWidgetDesignerSettings>()->Favorites;
	if (!Favorites->GetFavorites().Contains(EntryName))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("RemovePaletteFavorite: '%s' is not a Palette favorite."), *EntryName));
		return;
	}

	Favorites->Remove(EntryName);
}

// ============================================================================
// Modification
// ============================================================================

FUMGWidgetInfo UWidgetBlueprintEditorSubsystem::MoveWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget, UPanelWidget* NewParent, int32 ChildIndex)
{
	if (!WidgetBlueprint || !Widget || !NewParent)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("MoveWidget: WidgetBlueprint and Widget and NewParent are required."));
		return FUMGWidgetInfo();
	}

	FText OutErrorMessage;
	if (!UWidgetBlueprintEditorSubsystem::MoveWidget(WidgetBlueprint, Widget, NewParent, ChildIndex, OutErrorMessage))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("MoveWidget: NewParent '%s' (%s) rejected widget '%s' at index %d. The provided error: '%s'"),
			*NewParent->GetName(), *NewParent->GetClass()->GetName(), *Widget->GetName(), ChildIndex, *OutErrorMessage.ToString()));
		return FUMGWidgetInfo();
	}

	return UWidgetBlueprintEditorSubsystem::GetWidgetInfo(Widget, NewParent);
}

bool UWidgetBlueprintEditorSubsystem::RemoveWidget(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget)
{
	FText OutErrorMessage;
	if (!UWidgetBlueprintEditorSubsystem::RemoveWidget(WidgetBlueprint, Widget, OutErrorMessage))
	{
		UKismetSystemLibrary::RaiseScriptError(OutErrorMessage.ToString());
		return false;
	}
	
	return true;
}

// ============================================================================
// Animations
// ============================================================================

namespace UE::UMGEditor::Private
{
	bool ValidateBlueprintAnimation(UWidgetBlueprint* WidgetBlueprint, UWidgetAnimation* Animation, const TCHAR* FunctionName)
	{
		if (!WidgetBlueprint || !Animation)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: WidgetBlueprint and Animation are required."), FunctionName));
			return false;
		}

		if (GEditor->IsPlayingSessionInEditor())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: Not supported during PIE."), FunctionName));
			return false;
		}

		if (!WidgetBlueprint->Animations.Contains(Animation))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: '%s' is not an animation of '%s'."), FunctionName, *Animation->GetName(), *WidgetBlueprint->GetName()));
			return false;
		}
		return true;
	}

	bool IsValidWidgetAnimationLength(float LengthSeconds)
	{
		return FMath::IsFinite(LengthSeconds) && LengthSeconds > 0.0f;
	}

	/** Sets the playback range to [0, LengthSeconds], keeping the end frame inclusive as the Animations tab does. */
	void SetWidgetAnimationPlaybackLength(UMovieScene& MovieScene, float LengthSeconds)
	{
		const FFrameTime EndFrame = LengthSeconds * MovieScene.GetTickResolution();
		MovieScene.SetPlaybackRange(TRange<FFrameNumber>(FFrameNumber(0), EndFrame.FrameNumber + 1));
	}

	FWidgetAnimationInfo MakeWidgetAnimationInfo(UWidgetAnimation* Animation)
	{
		FWidgetAnimationInfo Info;
		if (!Animation)
		{
			return Info;
		}

		Info.Animation = Animation;
		Info.AnimationName = Animation->GetFName();
		Info.DisplayLabel = Animation->GetDisplayLabel();
		if (const UMovieScene* MovieScene = Animation->GetMovieScene())
		{
			const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
			Info.LengthSeconds = static_cast<float>(MovieScene->GetTickResolution().AsSeconds(PlaybackRange.GetUpperBoundValue() - PlaybackRange.GetLowerBoundValue()));
		}
		Info.BindingCount = Animation->GetBindings().Num();
		return Info;
	}
} // namespace UE::UMGEditor::Private

bool UWidgetBlueprintEditorSubsystem::VerifyWidgetAnimationRename(UWidgetBlueprint* WidgetBlueprint, const FString& NewAnimationName, FText& OutErrorMessage)
{
	if (NewAnimationName != SlugStringForValidName(NewAnimationName))
	{
		const FString InvalidCharacters = INVALID_OBJECTNAME_CHARACTERS;
		FString FoundInvalidCharacters;
		for (int32 StringIndex = 0; StringIndex < InvalidCharacters.Len(); ++StringIndex)
		{
			const FString CurrentInvalidCharacter = InvalidCharacters.Mid(StringIndex, 1);
			if (NewAnimationName.Contains(CurrentInvalidCharacter))
			{
				FoundInvalidCharacters += CurrentInvalidCharacter;
			}
		}

		OutErrorMessage = FText::Format(LOCTEXT("NameContainsInvalidCharacters", "The object name may not contain the following characters:  {0}"), FText::FromString(FoundInvalidCharacters));
		return false;
	}

	if (FindObject<UWidgetAnimation>(WidgetBlueprint, *NewAnimationName, EFindObjectFlags::ExactClass))
	{
		OutErrorMessage = LOCTEXT("NameInUseByAnimation", "An animation with this name already exists");
		return false;
	}

	const FName NewAnimationFName(*NewAnimationName);
	if (WidgetBlueprint->WidgetTree && WidgetBlueprint->WidgetTree->FindWidget<UWidget>(NewAnimationFName))
	{
		OutErrorMessage = LOCTEXT("NameInUseByWidget", "A widget with this name already exists");
		return false;
	}

	// Functions come from the open editor's preview, or from the generated class when no editor is open.
	const FWidgetBlueprintEditor* BlueprintEditor = Private::GetWidgetBlueprintEditorIfOpen(WidgetBlueprint);
	const UUserWidget* PreviewWidget = BlueprintEditor ? BlueprintEditor->GetPreview() : nullptr;
	const UClass* ClassWithFunctions = PreviewWidget ? PreviewWidget->GetClass() : WidgetBlueprint->GeneratedClass.Get();
	if (ClassWithFunctions && ClassWithFunctions->FindFunctionByName(NewAnimationFName))
	{
		OutErrorMessage = LOCTEXT("NameInUseByFunction", "A function with this name already exists");
		return false;
	}

	// A BindWidgetAnim property of the parent class must be fulfilled by an animation of the same name.
	if (WidgetBlueprint->ParentClass)
	{
		const FProperty* Property = WidgetBlueprint->ParentClass->FindPropertyByName(NewAnimationFName);
		if (Property && FWidgetBlueprintEditorUtils::IsBindWidgetAnimProperty(Property))
		{
			return true;
		}
	}

	FKismetNameValidator Validator(WidgetBlueprint);
	const EValidatorResult ValidationResult = Validator.IsValid(NewAnimationName);
	if (ValidationResult != EValidatorResult::Ok)
	{
		OutErrorMessage = FText::FromString(FKismetNameValidator::GetErrorString(NewAnimationName, ValidationResult));
		return false;
	}

	return true;
}

UWidgetAnimation* UWidgetBlueprintEditorSubsystem::ConstructWidgetAnimation(UWidgetBlueprint* WidgetBlueprint, FName AnimationName, float LengthSeconds)
{
	UWidgetAnimation* NewAnimation = NewObject<UWidgetAnimation>(WidgetBlueprint, AnimationName, RF_Transactional);
	NewAnimation->SetDisplayLabel(AnimationName.ToString());

	UMovieScene* MovieScene = NewObject<UMovieScene>(NewAnimation, AnimationName, RF_Transactional);
	NewAnimation->MovieScene = MovieScene;
	MovieScene->SetDisplayRate(FFrameRate(GetDefault<UUMGEditorProjectSettings>()->DefaultWidgetAnimationFrameRate, 1));
	UE::UMGEditor::Private::SetWidgetAnimationPlaybackLength(*MovieScene, LengthSeconds);
	MovieScene->GetEditorData().WorkStart = 0.0;
	MovieScene->GetEditorData().WorkEnd = LengthSeconds;
	return NewAnimation;
}

void UWidgetBlueprintEditorSubsystem::SetWidgetAnimationName(UWidgetAnimation* Animation, const FString& NewName)
{
	Animation->Modify();
	Animation->SetDisplayLabel(NewName);
	Animation->Rename(*NewName);

	if (UMovieScene* MovieScene = Animation->GetMovieScene())
	{
		MovieScene->Modify();
		MovieScene->Rename(*NewName);
	}
}

FWidgetAnimationInfo UWidgetBlueprintEditorSubsystem::CreateWidgetAnimation(UWidgetBlueprint* WidgetBlueprint, FName AnimationName, float LengthSeconds)
{
	if (!WidgetBlueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CreateWidgetAnimation: WidgetBlueprint is required."));
		return FWidgetAnimationInfo();
	}

	if (AnimationName.IsNone())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CreateWidgetAnimation: AnimationName is required."));
		return FWidgetAnimationInfo();
	}

	if (!UE::UMGEditor::Private::IsValidWidgetAnimationLength(LengthSeconds))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CreateWidgetAnimation: LengthSeconds must be finite and > 0."));
		return FWidgetAnimationInfo();
	}

	FText ErrorMessage;
	if (!VerifyWidgetAnimationRename(WidgetBlueprint, AnimationName.ToString(), ErrorMessage))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("CreateWidgetAnimation: %s"), *ErrorMessage.ToString()));
		return FWidgetAnimationInfo();
	}

	UWidgetAnimation* NewAnimation = nullptr;
	{
		const FScopedTransaction Transaction(LOCTEXT("NewAnimation", "New Animation"));
		NewAnimation = ConstructWidgetAnimation(WidgetBlueprint, AnimationName, LengthSeconds);
		AddWidgetAnimation(WidgetBlueprint, NewAnimation);
	}

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);
	return UE::UMGEditor::Private::MakeWidgetAnimationInfo(NewAnimation);
}

TArray<FWidgetAnimationInfo> UWidgetBlueprintEditorSubsystem::ListWidgetAnimations(UWidgetBlueprint* WidgetBlueprint)
{
	TArray<FWidgetAnimationInfo> Result;
	if (!WidgetBlueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("ListWidgetAnimations: WidgetBlueprint is required."));
		return Result;
	}

	Result.Reserve(WidgetBlueprint->Animations.Num());
	for (UWidgetAnimation* Animation : WidgetBlueprint->Animations)
	{
		if (Animation)
		{
			Result.Add(UE::UMGEditor::Private::MakeWidgetAnimationInfo(Animation));
		}
	}
	return Result;
}

FWidgetAnimationInfo UWidgetBlueprintEditorSubsystem::FindWidgetAnimation(UWidgetBlueprint* WidgetBlueprint, FName AnimationName)
{
	if (!WidgetBlueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("FindWidgetAnimation: WidgetBlueprint is required."));
		return FWidgetAnimationInfo();
	}

	const TObjectPtr<UWidgetAnimation>* Found = WidgetBlueprint->Animations.FindByPredicate([AnimationName](const UWidgetAnimation* Animation)
	{
		return Animation && Animation->GetFName() == AnimationName;
	});
	return UE::UMGEditor::Private::MakeWidgetAnimationInfo(Found ? Found->Get() : nullptr);
}

bool UWidgetBlueprintEditorSubsystem::RenameWidgetAnimation(UWidgetBlueprint* WidgetBlueprint, UWidgetAnimation* Animation, FName NewName)
{
	if (!UE::UMGEditor::Private::ValidateBlueprintAnimation(WidgetBlueprint, Animation, TEXT("RenameWidgetAnimation")))
	{
		return false;
	}

	if (NewName.IsNone())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("RenameWidgetAnimation: NewName is required."));
		return false;
	}

	const FName OldName = Animation->GetFName();
	if (OldName == NewName)
	{
		return true;
	}

	FText ErrorMessage;
	if (!VerifyWidgetAnimationRename(WidgetBlueprint, NewName.ToString(), ErrorMessage))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("RenameWidgetAnimation: %s"), *ErrorMessage.ToString()));
		return false;
	}

	{
		const FScopedTransaction Transaction(LOCTEXT("RenameAnimation", "Rename Animation"));
		SetWidgetAnimationName(Animation, NewName.ToString());
		WidgetBlueprint->OnVariableRenamed(OldName, NewName);
		FBlueprintEditorUtils::ReplaceVariableReferences(WidgetBlueprint, OldName, NewName);
	}

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);
	return true;
}

bool UWidgetBlueprintEditorSubsystem::SetWidgetAnimationDisplayLabel(UWidgetAnimation* Animation, const FString& DisplayLabel)
{
	if (!Animation)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetWidgetAnimationDisplayLabel: Animation is required."));
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetAnimDisplayLabel", "Set Widget Animation Display Label"));
	Animation->Modify();
	Animation->SetDisplayLabel(DisplayLabel);
	return true;
}

bool UWidgetBlueprintEditorSubsystem::SetWidgetAnimationLength(UWidgetAnimation* Animation, float LengthSeconds)
{
	if (!Animation)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetWidgetAnimationLength: Animation is required."));
		return false;
	}

	if (!UE::UMGEditor::Private::IsValidWidgetAnimationLength(LengthSeconds))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetWidgetAnimationLength: LengthSeconds must be finite and > 0."));
		return false;
	}

	UMovieScene* MovieScene = Animation->GetMovieScene();
	if (!MovieScene)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetWidgetAnimationLength: Animation has no MovieScene."));
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetAnimLength", "Set Widget Animation Length"));
	// Modifying the blueprint marks the asset dirty; a transient animation has none.
	if (UWidgetBlueprint* OwningBlueprint = Animation->GetTypedOuter<UWidgetBlueprint>())
	{
		OwningBlueprint->Modify();
	}
	MovieScene->Modify();
	UE::UMGEditor::Private::SetWidgetAnimationPlaybackLength(*MovieScene, LengthSeconds);
	return true;
}

bool UWidgetBlueprintEditorSubsystem::RemoveWidgetAnimation(UWidgetBlueprint* WidgetBlueprint, UWidgetAnimation* Animation)
{
	if (!UE::UMGEditor::Private::ValidateBlueprintAnimation(WidgetBlueprint, Animation, TEXT("RemoveWidgetAnimation")))
	{
		return false;
	}

	{
		const FScopedTransaction Transaction(LOCTEXT("DeleteAnimationTransaction", "Delete Animation"));
		WidgetBlueprint->Modify();
		const FName RemovedAnimationName = Animation->GetFName();
		// The transient package frees the name for a new animation at once.
		Animation->Rename(nullptr, GetTransientPackage());
		WidgetBlueprint->Animations.Remove(Animation);
		WidgetBlueprint->OnVariableRemoved(RemovedAnimationName);
	}

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);

	if (FWidgetBlueprintEditor* BlueprintEditor = Private::GetWidgetBlueprintEditorIfOpen(WidgetBlueprint))
	{
		BlueprintEditor->NotifyWidgetAnimListChanged();
		if (BlueprintEditor->GetCurrentAnimation() == Animation)
		{
			BlueprintEditor->ChangeViewedAnimation(*UWidgetAnimation::GetNullAnimation());
		}
	}
	return true;
}

UWidgetAnimation* UWidgetBlueprintEditorSubsystem::CreateWidgetAnimationDuplicate(UWidgetBlueprint* WidgetBlueprint, UWidgetAnimation* Animation)
{
	UWidgetAnimation* NewAnimation = DuplicateObject<UWidgetAnimation>(
		Animation,
		WidgetBlueprint,
		MakeUniqueObjectName(WidgetBlueprint, UWidgetAnimation::StaticClass(), Animation->GetFName()));

	NewAnimation->MovieScene->Rename(*NewAnimation->GetName(), nullptr, REN_DontCreateRedirectors | REN_AllowPackageLinkerMismatch);
	NewAnimation->SetDisplayLabel(NewAnimation->GetName());
	return NewAnimation;
}

void UWidgetBlueprintEditorSubsystem::AddWidgetAnimation(UWidgetBlueprint* WidgetBlueprint, UWidgetAnimation* Animation)
{
	WidgetBlueprint->Modify();
	WidgetBlueprint->Animations.Add(Animation);
	WidgetBlueprint->OnVariableAdded(Animation->GetFName());

	if (FWidgetBlueprintEditor* BlueprintEditor = Private::GetWidgetBlueprintEditorIfOpen(WidgetBlueprint))
	{
		BlueprintEditor->NotifyWidgetAnimListChanged();
	}
}

UWidgetAnimation* UWidgetBlueprintEditorSubsystem::DuplicateWidgetAnimation(UWidgetBlueprint* WidgetBlueprint, UWidgetAnimation* Animation)
{
	if (!UE::UMGEditor::Private::ValidateBlueprintAnimation(WidgetBlueprint, Animation, TEXT("DuplicateWidgetAnimation")))
	{
		return nullptr;
	}

	UWidgetAnimation* NewAnimation = nullptr;
	{
		const FScopedTransaction Transaction(LOCTEXT("DuplicateAnimation", "Duplicate Animation"));
		NewAnimation = CreateWidgetAnimationDuplicate(WidgetBlueprint, Animation);
		AddWidgetAnimation(WidgetBlueprint, NewAnimation);
	}

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);
	return NewAnimation;
}

bool UWidgetBlueprintEditorSubsystem::MoveWidgetAnimation(UWidgetBlueprint* WidgetBlueprint, UWidgetAnimation* Animation, int32 NewIndex)
{
	if (!UE::UMGEditor::Private::ValidateBlueprintAnimation(WidgetBlueprint, Animation, TEXT("MoveWidgetAnimation")))
	{
		return false;
	}

	if (!WidgetBlueprint->Animations.IsValidIndex(NewIndex))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("MoveWidgetAnimation: NewIndex %d is out of range [0, %d]."), NewIndex, WidgetBlueprint->Animations.Num() - 1));
		return false;
	}

	if (WidgetBlueprint->Animations[NewIndex] == Animation)
	{
		return true;
	}

	{
		const FScopedTransaction Transaction(LOCTEXT("MoveAnimation", "Move Animation"));
		WidgetBlueprint->Modify();
		WidgetBlueprint->Animations.Remove(Animation);
		WidgetBlueprint->Animations.Insert(Animation, NewIndex);
	}

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);

	if (FWidgetBlueprintEditor* BlueprintEditor = Private::GetWidgetBlueprintEditorIfOpen(WidgetBlueprint))
	{
		BlueprintEditor->NotifyWidgetAnimListChanged();
	}
	return true;
}

FMovieSceneBindingProxy UWidgetBlueprintEditorSubsystem::AddWidgetToAnimation(UWidgetBlueprint* WidgetBlueprint, UWidgetAnimation* Animation, UObject* ObjectToBind)
{
	if (!WidgetBlueprint || !Animation || !ObjectToBind)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddWidgetToAnimation: WidgetBlueprint, Animation and ObjectToBind are required."));
		return FMovieSceneBindingProxy();
	}

	UMovieScene* MovieScene = Animation->GetMovieScene();
	if (!MovieScene)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddWidgetToAnimation: Animation has no MovieScene."));
		return FMovieSceneBindingProxy();
	}

	FString BindingDisplayName;
	if (const UPanelSlot* Slot = Cast<UPanelSlot>(ObjectToBind))
	{
		if (!Slot->Content)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("AddWidgetToAnimation: Cannot bind an empty UPanelSlot (Content is null)."));
			return FMovieSceneBindingProxy();
		}
		BindingDisplayName = Slot->Content->GetName();
	}
	else if (const UWidget* Widget = Cast<UWidget>(ObjectToBind))
	{
		BindingDisplayName = Widget->GetName();
	}
	else
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddWidgetToAnimation: ObjectToBind must be a UWidget or a UPanelSlot."));
		return FMovieSceneBindingProxy();
	}

	if (!UE::PropertyEditor::IsClassAllowed(ObjectToBind->GetClass()))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("AddWidgetToAnimation: '%s' is not permitted in this project."), *ObjectToBind->GetClass()->GetName()));
		return FMovieSceneBindingProxy();
	}

	// Bindings resolve by name against the user widget's own tree at runtime, so a widget of another blueprint never resolves.
	if (!ObjectToBind->IsIn(WidgetBlueprint))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("AddWidgetToAnimation: '%s' does not belong to '%s'; cross-blueprint bindings won't resolve at runtime. Bind a widget or slot from this Widget Blueprint instead."),
			*ObjectToBind->GetName(), *WidgetBlueprint->GetName()));
		return FMovieSceneBindingProxy();
	}

	if (!WidgetBlueprint->GeneratedClass || !WidgetBlueprint->GeneratedClass->IsChildOf(UUserWidget::StaticClass()))
	{
		FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint);
	}
	if (!WidgetBlueprint->GeneratedClass || !WidgetBlueprint->GeneratedClass->IsChildOf(UUserWidget::StaticClass()))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddWidgetToAnimation: Widget Blueprint has no valid UUserWidget GeneratedClass (compile failed?)."));
		return FMovieSceneBindingProxy();
	}

	const FScopedTransaction Transaction(LOCTEXT("AddWidgetToAnimation", "Add widget to animation"));
	WidgetBlueprint->Modify();
	Animation->Modify();
	MovieScene->Modify();

	const FGuid NewGuid = MovieScene->AddPossessable(BindingDisplayName, ObjectToBind->GetClass());
	if (!NewGuid.IsValid())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddWidgetToAnimation: MovieScene::AddPossessable returned an invalid GUID."));
		return FMovieSceneBindingProxy();
	}

	// The context only tells a root widget binding apart and the binding entry is name based, so the CDO is enough.
	UUserWidget* BindingContext = WidgetBlueprint->GeneratedClass->GetDefaultObject<UUserWidget>();
	Animation->BindPossessableObject(NewGuid, *ObjectToBind, BindingContext);

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);
	return FMovieSceneBindingProxy(NewGuid, Animation);
}

TArray<FMovieSceneBindingProxy> UWidgetBlueprintEditorSubsystem::GetWidgetAnimationBindings(UWidgetAnimation* Animation)
{
	TArray<FMovieSceneBindingProxy> Result;
	if (!Animation)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetWidgetAnimationBindings: Animation is required."));
		return Result;
	}

	UMovieScene* MovieScene = Animation->GetMovieScene();
	if (!MovieScene)
	{
		return Result;
	}

	const int32 PossessableCount = MovieScene->GetPossessableCount();
	Result.Reserve(PossessableCount);
	for (int32 Index = 0; Index < PossessableCount; ++Index)
	{
		Result.Emplace(MovieScene->GetPossessable(Index).GetGuid(), Animation);
	}
	return Result;
}

bool UWidgetBlueprintEditorSubsystem::RemoveWidgetBinding(UWidgetAnimation* Animation, FGuid BindingGuid)
{
	if (!Animation)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("RemoveWidgetBinding: Animation is required."));
		return false;
	}

	if (!BindingGuid.IsValid())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("RemoveWidgetBinding: BindingGuid is invalid."));
		return false;
	}

	UMovieScene* MovieScene = Animation->GetMovieScene();
	if (!MovieScene)
	{
		return false;
	}

	if (!MovieScene->FindPossessable(BindingGuid))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("RemoveWidgetBinding: BindingGuid does not match an existing binding on this animation."));
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("RemoveWidgetBinding", "Remove Widget Binding"));
	Animation->Modify();
	MovieScene->Modify();
	Animation->UnbindPossessableObjects(BindingGuid);
	MovieScene->RemovePossessable(BindingGuid);
	return true;
}

TArray<FWidgetAnimationBindingInfo> UWidgetBlueprintEditorSubsystem::GetWidgetAnimationBindingInfos(UWidgetBlueprint* WidgetBlueprint, UWidgetAnimation* Animation)
{
	TArray<FWidgetAnimationBindingInfo> Result;
	if (!WidgetBlueprint || !Animation)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetWidgetAnimationBindingInfos: WidgetBlueprint and Animation are required."));
		return Result;
	}

	UMovieScene* MovieScene = Animation->GetMovieScene();
	if (!MovieScene)
	{
		return Result;
	}

	// A child Widget Blueprint with no root widget of its own uses its parent's widget tree.
	const UWidgetTree* WidgetTree = WidgetBlueprint->WidgetTree;
	const UWidgetBlueprint* Ancestor = WidgetBlueprint;
	while ((!WidgetTree || !WidgetTree->RootWidget) && Ancestor)
	{
		Ancestor = Cast<UWidgetBlueprint>(UBlueprint::GetBlueprintFromClass(Ancestor->ParentClass));
		if (Ancestor)
		{
			WidgetTree = Ancestor->WidgetTree;
		}
	}

	for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
	{
		const FMovieScenePossessable& Possessable = MovieScene->GetPossessable(Index);
		FWidgetAnimationBindingInfo& Info = Result.Emplace_GetRef();
		Info.Binding = FMovieSceneBindingProxy(Possessable.GetGuid(), Animation);

		// One possessable can be bound to several widgets, so every entry for its GUID counts.
		bool bHasBindingEntry = false;
		for (const FWidgetAnimationBinding& Binding : Animation->GetBindings())
		{
			if (Binding.AnimationGuid != Possessable.GetGuid())
			{
				continue;
			}

			if (!bHasBindingEntry)
			{
				Info.WidgetName = Binding.WidgetName;
				Info.SlotWidgetName = Binding.SlotWidgetName;
				Info.bIsRootWidget = Binding.bIsRootWidget;
				bHasBindingEntry = true;
			}

			// The root binding animates the user widget itself, which always exists.
			if (Binding.bIsRootWidget || (WidgetTree && WidgetTree->FindWidget(Binding.WidgetName)))
			{
				Info.bWidgetExists = true;
			}
		}

		if (!bHasBindingEntry)
		{
			// Without a binding entry the possessable resolves no widget, even if a widget has its name.
			Info.WidgetName = FName(*Possessable.GetName());
		}
	}
	return Result;
}

FWidgetAnimation2DTransformChannels UWidgetBlueprintEditorSubsystem::GetTransformMask2D(UMovieScene2DTransformSection* Section)
{
	FWidgetAnimation2DTransformChannels Result;
	if (!Section)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetTransformMask2D: Section is required."));
		return Result;
	}

	const EMovieScene2DTransformChannel Channels = Section->GetMask().GetChannels();
	Result.bTranslationX = EnumHasAllFlags(Channels, EMovieScene2DTransformChannel::TranslationX);
	Result.bTranslationY = EnumHasAllFlags(Channels, EMovieScene2DTransformChannel::TranslationY);
	Result.bRotation = EnumHasAllFlags(Channels, EMovieScene2DTransformChannel::Rotation);
	Result.bScaleX = EnumHasAllFlags(Channels, EMovieScene2DTransformChannel::ScaleX);
	Result.bScaleY = EnumHasAllFlags(Channels, EMovieScene2DTransformChannel::ScaleY);
	Result.bShearX = EnumHasAllFlags(Channels, EMovieScene2DTransformChannel::ShearX);
	Result.bShearY = EnumHasAllFlags(Channels, EMovieScene2DTransformChannel::ShearY);
	return Result;
}

bool UWidgetBlueprintEditorSubsystem::SetTransformMask2D(UMovieScene2DTransformSection* Section, const FWidgetAnimation2DTransformChannels& Channels)
{
	if (!Section)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetTransformMask2D: Section is required."));
		return false;
	}

	const TPair<bool, EMovieScene2DTransformChannel> ChannelStates[] =
	{
		{ Channels.bTranslationX, EMovieScene2DTransformChannel::TranslationX },
		{ Channels.bTranslationY, EMovieScene2DTransformChannel::TranslationY },
		{ Channels.bRotation, EMovieScene2DTransformChannel::Rotation },
		{ Channels.bScaleX, EMovieScene2DTransformChannel::ScaleX },
		{ Channels.bScaleY, EMovieScene2DTransformChannel::ScaleY },
		{ Channels.bShearX, EMovieScene2DTransformChannel::ShearX },
		{ Channels.bShearY, EMovieScene2DTransformChannel::ShearY },
	};

	EMovieScene2DTransformChannel Mask = EMovieScene2DTransformChannel::None;
	for (const TPair<bool, EMovieScene2DTransformChannel>& ChannelState : ChannelStates)
	{
		if (ChannelState.Key)
		{
			Mask |= ChannelState.Value;
		}
	}

	const FScopedTransaction Transaction(LOCTEXT("SetTransformMask2D", "Set 2D Transform Active Channels"));
	Section->Modify();
	// SetMask also drops the channel proxy, so the section's channel list rebuilds with the new mask.
	Section->SetMask(FMovieScene2DTransformMask(Mask));
	return true;
}

bool UWidgetBlueprintEditorSubsystem::SetWidgetMaterialTrackBrushPropertyPath(UMovieSceneWidgetMaterialTrack* Track, const TArray<FName>& BrushPropertyPath)
{
	if (!Track)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetWidgetMaterialTrackBrushPropertyPath: Track is required."));
		return false;
	}

	if (BrushPropertyPath.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetWidgetMaterialTrackBrushPropertyPath: BrushPropertyPath is required."));
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetWidgetMaterialTrackBrushPropertyPath", "Set Widget Material Track Brush Property Path"));
	Track->Modify();
	Track->SetBrushPropertyNamePath(BrushPropertyPath);
	return true;
}

TArray<FName> UWidgetBlueprintEditorSubsystem::GetWidgetMaterialTrackBrushPropertyPath(UMovieSceneWidgetMaterialTrack* Track)
{
	if (!Track)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetWidgetMaterialTrackBrushPropertyPath: Track is required."));
		return TArray<FName>();
	}
	return Track->GetBrushPropertyNamePath();
}

// ============================================================================
// UI Components
// ============================================================================

FUMGWidgetInfo UWidgetBlueprintEditorSubsystem::AddUIComponent(UWidgetBlueprint* WidgetBlueprint, FName WidgetName, TSubclassOf<UUIComponent> ComponentClass)
{
	FUMGWidgetInfo EmptyInfo;

	if (!WidgetBlueprint || WidgetName.IsNone() || !ComponentClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddUIComponent: WidgetBlueprint, WidgetName, and ComponentClass are required."));
		return EmptyInfo;
	}

	if (!UE::PropertyEditor::IsClassAllowed(ComponentClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("AddUIComponent: ComponentClass '%s' is not permitted in this project."), *ComponentClass->GetName()));
		return EmptyInfo;
	}

	FText OutErrorMessage;
	UWidget* Widget = UWidgetBlueprintEditorSubsystem::AddUIComponent(WidgetBlueprint, ComponentClass.Get(), WidgetName, OutErrorMessage);
	if (!Widget)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("AddUIComponent: %s"), *OutErrorMessage.ToString()));
		return EmptyInfo;
	}

	FUMGWidgetInfo Info = UWidgetBlueprintEditorSubsystem::GetWidgetInfo(Widget, Widget->GetParent());
	if (UUIComponentWidgetBlueprintExtension* Ext = UWidgetBlueprintExtension::GetExtension<UUIComponentWidgetBlueprintExtension>(WidgetBlueprint))
	{
		for (UUIComponent* Component : Ext->GetComponentsFor(Widget))
		{
			if (Component)
			{
				FUMGUIComponentInfo CompInfo;
				CompInfo.Component = Component;
				CompInfo.ComponentClassPath = UE::UMGEditor::Private::GetResolvableClassPath(Component->GetClass());
				Info.UIComponents.Add(MoveTemp(CompInfo));
			}
		}
	}
	return Info;
}

bool UWidgetBlueprintEditorSubsystem::RemoveUIComponent(UWidgetBlueprint* WidgetBlueprint, FName WidgetName, TSubclassOf<UUIComponent> ComponentClass)
{
	if (!WidgetBlueprint || WidgetName.IsNone() || !ComponentClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("RemoveUIComponent: WidgetBlueprint, WidgetName, and ComponentClass are required."));
		return false;
	}

	FText OutErrorMessage;
	if (!UWidgetBlueprintEditorSubsystem::RemoveUIComponent(WidgetBlueprint, ComponentClass.Get(), WidgetName, OutErrorMessage))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("RemoveUIComponent: %s"), *OutErrorMessage.ToString()));
		return false;
	}
	return true;
}

bool UWidgetBlueprintEditorSubsystem::MoveUIComponent(UWidgetBlueprint* WidgetBlueprint, FName WidgetName, TSubclassOf<UUIComponent> ComponentClassToMove, TSubclassOf<UUIComponent> RelativeToComponentClass, bool bMoveAfter)
{
	if (!WidgetBlueprint || WidgetName.IsNone() || !ComponentClassToMove || !RelativeToComponentClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("MoveUIComponent: WidgetBlueprint, WidgetName, ComponentClassToMove, and RelativeToComponentClass are required."));
		return false;
	}

	FText OutErrorMessage;
	if (!UWidgetBlueprintEditorSubsystem::MoveUIComponent(WidgetBlueprint, ComponentClassToMove.Get(), RelativeToComponentClass.Get(), WidgetName, bMoveAfter, OutErrorMessage))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("MoveUIComponent: %s"), *OutErrorMessage.ToString()));
		return false;
	}
	return true;
}

// ============================================================================
// Palette
// ============================================================================

namespace UE::UMGEditor::Private
{
	UUserWidget* GetPaletteDefaultWidget(UWidgetBlueprint* WidgetBlueprint, const TCHAR* FunctionName)
	{
		if (!WidgetBlueprint)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: WidgetBlueprint is required."), FunctionName));
			return nullptr;
		}

		UUserWidget* DefaultWidget = WidgetBlueprint->GeneratedClass ? WidgetBlueprint->GeneratedClass->GetDefaultObject<UUserWidget>() : nullptr;
		if (!DefaultWidget)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: '%s' has no generated class. Compile it first."), FunctionName, *WidgetBlueprint->GetName()));
		}
		return DefaultWidget;
	}
} // namespace UE::UMGEditor::Private

FText UWidgetBlueprintEditorSubsystem::GetPaletteCategory(UWidgetBlueprint* WidgetBlueprint)
{
	const UUserWidget* DefaultWidget = UE::UMGEditor::Private::GetPaletteDefaultWidget(WidgetBlueprint, TEXT("GetPaletteCategory"));
	return DefaultWidget ? DefaultWidget->PaletteCategory : FText::GetEmpty();
}

void UWidgetBlueprintEditorSubsystem::SetPaletteCategory(UWidgetBlueprint* WidgetBlueprint, const FText& Category)
{
	UUserWidget* DefaultWidget = UE::UMGEditor::Private::GetPaletteDefaultWidget(WidgetBlueprint, TEXT("SetPaletteCategory"));
	if (!DefaultWidget)
	{
		return;
	}

	if (Category.IsEmptyOrWhitespace())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetPaletteCategory: Category cannot be empty."));
		return;
	}

	DefaultWidget->PaletteCategory = Category;
	// The palette reads this asset registry tag for blueprints that are not loaded.
	WidgetBlueprint->PaletteCategory = Category.ToString();

	// A structural change makes open palettes rebuild under the new category.
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBlueprint);
}

// ============================================================================
// Lifecycle
// ============================================================================

bool UWidgetBlueprintEditorSubsystem::CompileWidgetBlueprint(UWidgetBlueprint* WidgetBlueprint)
{
	if (!WidgetBlueprint)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CompileWidgetBlueprint: WidgetBlueprint is required."));
		return false;
	}

	if (GEditor->IsPlayingSessionInEditor())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CompileWidgetBlueprint: Not supported during PIE."));
		return false;
	}

	// The compiler downgrades missing BindWidgets to warnings while bIsNewlyCreated is set, which hides real errors.
	WidgetBlueprint->bIsNewlyCreated = false;

	FKismetEditorUtilities::CompileBlueprint(WidgetBlueprint, EBlueprintCompileOptions::SkipSave);

	if (WidgetBlueprint->Status != BS_Error)
	{
		return true;
	}

	// Collect error messages from graph nodes.
	FString Errors;
	TArray<UEdGraph*> AllGraphs;
	AllGraphs.Append(WidgetBlueprint->UbergraphPages);
	AllGraphs.Append(WidgetBlueprint->FunctionGraphs);
	for (UEdGraph* Graph : AllGraphs)
	{
		if (!Graph) continue;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (Node && Node->bHasCompilerMessage && Node->ErrorType <= (int32)EMessageSeverity::Error)
			{
				if (!Errors.IsEmpty()) Errors += TEXT("; ");
				Errors += Node->ErrorMsg;
			}
		}
	}

	// BindWidget errors come through the compiler message log, not graph nodes.
	if (Errors.IsEmpty())
	{
		TSharedRef<IMessageLogListing> LogListing = FCompilerResultsLog::GetBlueprintMessageLog(WidgetBlueprint);
		const TArray<TSharedRef<FTokenizedMessage>>& Messages = LogListing->GetFilteredMessages();
		for (const TSharedRef<FTokenizedMessage>& Msg : Messages)
		{
			if (Msg->GetSeverity() <= EMessageSeverity::Error)
			{
				if (!Errors.IsEmpty()) Errors += TEXT("; ");
				Errors += Msg->ToText().ToString();
			}
		}
	}

	if (Errors.IsEmpty())
	{
		Errors = TEXT("Blueprint has compile errors.");
	}

	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("CompileWidgetBlueprint: Compilation failed. %s"), *Errors));
	return false;
}

#undef LOCTEXT_NAMESPACE