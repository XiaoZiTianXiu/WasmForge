// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SNiagaraBlueprintPreviewTab.h"

#include "Preview/NiagaraBlueprintPreviewController.h"
#include "Widgets/SNiagaraBlueprintPreviewViewport.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "GameFramework/Actor.h"
#include "IDetailCustomization.h"
#include "IDetailsView.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemEditorData.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyEditorModule.h"
#include "Modules/ModuleManager.h"
#include "Styling/AppStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Images/SImage.h"

#define LOCTEXT_NAMESPACE "SNiagaraBlueprintPreviewTab"

namespace UE::Niagara::BlueprintPreview
{
	class FActorDetailsLayout : public IDetailCustomization
	{
	public:
		virtual void CustomizeDetails(IDetailLayoutBuilder& Layout) override
		{
			Layout.HideCategory(FName("Actor"));
			//Layout.EditCategory(FName("Transform")).SetSortOrder(10000);
		}

		static TSharedRef<IDetailCustomization> MakeInstance()
		{
			return MakeShared<FActorDetailsLayout>();
		}
	};
}

void SNiagaraBlueprintPreviewTab::Construct(const FArguments& InArgs, UNiagaraSystem* InSystem)
{
	Controller = MakeShared<FNiagaraBlueprintPreviewController>(InSystem);

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	FDetailsViewArgs ViewArgs;
	ViewArgs.NameAreaSettings = FDetailsViewArgs::ObjectsUseNameArea;
	ViewArgs.bAllowSearch = true;
	ViewArgs.bShowPropertyMatrixButton = false;
	ViewArgs.bShowKeyablePropertiesOption = false;
	ViewArgs.bShowAnimatedPropertiesOption = false;
	ViewArgs.bShowHiddenPropertiesWhilePlayingOption = false;
	ViewArgs.bShowSectionSelector = false;
	DetailsView = PropertyEditorModule.CreateDetailView(ViewArgs);

	DetailsView->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateSP(this, &SNiagaraBlueprintPreviewTab::IsPropertyVisible));

	DetailsView->SetGenericLayoutDetailsDelegate(FOnGetDetailCustomizationInstance::CreateStatic(&UE::Niagara::BlueprintPreview::FActorDetailsLayout::MakeInstance));

	DetailsView->OnFinishedChangingProperties().AddSP(this, &SNiagaraBlueprintPreviewTab::OnFinishedChangingProperties);

	DetailsView->SetObject(Controller->GetSpawnedActor());

	SpawnedActorChangedHandle = Controller->OnSpawnedActorChanged().AddSP(this, &SNiagaraBlueprintPreviewTab::OnSpawnedActorChanged);

	ChildSlot
	[
		SNew(SVerticalBox)

		// Header row
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			.Padding(0, 0, 4, 0)
			[
				SNew(SClassPropertyEntryBox)
				.MetaClass(AActor::StaticClass())
				.AllowAbstract(false)
				.IsBlueprintBaseOnly(false)
				.AllowNone(true)
				.SelectedClass(this, &SNiagaraBlueprintPreviewTab::GetPickedClass)
				.OnSetClass(this, &SNiagaraBlueprintPreviewTab::OnSetPickedClass)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4, 0, 0, 0)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ToolTipText(LOCTEXT("EditBPTooltip", "Open the picked Blueprint in its asset editor."))
				.OnClicked(this, &SNiagaraBlueprintPreviewTab::OnEditBlueprintClicked)
				.IsEnabled(this, &SNiagaraBlueprintPreviewTab::CanEditBlueprint)
				.ContentPadding(FMargin(4, 2))
				[
					SNew(SImage).Image(FAppStyle::Get().GetBrush("Icons.Edit"))
				]
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4, 0, 0, 0)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ToolTipText(LOCTEXT("ResetTooltip", "Destroy + respawn the preview Blueprint (re-runs Construction Script)."))
				.OnClicked(this, &SNiagaraBlueprintPreviewTab::OnResetClicked)
				.ContentPadding(FMargin(4, 2))
				[
					SNew(SImage).Image(FAppStyle::Get().GetBrush("Icons.Refresh"))
				]
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4, 0, 0, 0)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ToolTipText(this, &SNiagaraBlueprintPreviewTab::GetPlayPauseTooltip)
				.OnClicked(this, &SNiagaraBlueprintPreviewTab::OnPlayPauseClicked)
				.ContentPadding(FMargin(4, 2))
				[
					SNew(SImage).Image(this, &SNiagaraBlueprintPreviewTab::GetPlayPauseBrush)
				]
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4, 0, 0, 0)
			[
				SNew(SComboButton)
				.ComboButtonStyle(&FAppStyle::Get().GetWidgetStyle<FComboButtonStyle>("SimpleComboButton"))
				.ToolTipText(LOCTEXT("SettingsTooltip", "Blueprint preview options."))
				.HasDownArrow(false)
				.OnGetMenuContent(this, &SNiagaraBlueprintPreviewTab::BuildSettingsMenu)
				.ContentPadding(FMargin(4, 2))
				.ButtonContent()
				[
					SNew(SImage).Image(FAppStyle::Get().GetBrush("Icons.Settings"))
				]
			]
		]

		// Body
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SSplitter)
			.Orientation(Orient_Vertical)

			+ SSplitter::Slot()
			.Value(0.65f)
			[
				SAssignNew(Viewport, SNiagaraBlueprintPreviewViewport, Controller.ToWeakPtr())
			]

			+ SSplitter::Slot()
			.Value(0.35f)
			[
				DetailsView.ToSharedRef()
			]
		]
	];
}

SNiagaraBlueprintPreviewTab::~SNiagaraBlueprintPreviewTab()
{
	if (Controller.IsValid() && SpawnedActorChangedHandle.IsValid())
	{
		Controller->OnSpawnedActorChanged().Remove(SpawnedActorChangedHandle);
	}

	Viewport.Reset();
	DetailsView.Reset();
	Controller.Reset();
}

const UClass* SNiagaraBlueprintPreviewTab::GetPickedClass() const
{
	return Controller.IsValid() ? Controller->GetPreviewClass() : nullptr;
}

void SNiagaraBlueprintPreviewTab::OnSetPickedClass(const UClass* NewClass)
{
	if (Controller.IsValid())
	{
		Controller->SetPreviewClass(const_cast<UClass*>(NewClass));
	}
}

FReply SNiagaraBlueprintPreviewTab::OnResetClicked()
{
	if (Controller.IsValid())
	{
		Controller->Reset();
	}
	return FReply::Handled();
}

FReply SNiagaraBlueprintPreviewTab::OnPlayPauseClicked()
{
	if (Controller.IsValid())
	{
		Controller->SetPlaying(!Controller->IsPlaying());
	}
	return FReply::Handled();
}

FReply SNiagaraBlueprintPreviewTab::OnEditBlueprintClicked()
{
	if (!Controller.IsValid())
	{
		return FReply::Handled();
	}
	UClass* PickedClass = Controller->GetPreviewClass();
	UBlueprint* BP = PickedClass ? Cast<UBlueprint>(PickedClass->ClassGeneratedBy) : nullptr;
	if (BP && GEditor)
	{
		if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			AssetEditorSubsystem->OpenEditorForAsset(BP);
		}
	}
	return FReply::Handled();
}

bool SNiagaraBlueprintPreviewTab::CanEditBlueprint() const
{
	if (!Controller.IsValid())
	{
		return false;
	}
	UClass* PickedClass = Controller->GetPreviewClass();
	return PickedClass != nullptr && Cast<UBlueprint>(PickedClass->ClassGeneratedBy) != nullptr;
}

const FSlateBrush* SNiagaraBlueprintPreviewTab::GetPlayPauseBrush() const
{
	const bool bPlaying = Controller.IsValid() && Controller->IsPlaying();
	return FAppStyle::Get().GetBrush(bPlaying ? "GenericPause" : "GenericPlay");
}

FText SNiagaraBlueprintPreviewTab::GetPlayPauseTooltip() const
{
	const bool bPlaying = Controller.IsValid() && Controller->IsPlaying();
	return bPlaying ? LOCTEXT("PauseTooltip", "Pause the Blueprint preview.") : LOCTEXT("PlayTooltip", "Resume the Blueprint preview.");
}

void SNiagaraBlueprintPreviewTab::OnSpawnedActorChanged()
{
	if (DetailsView.IsValid() && Controller.IsValid())
	{
		DetailsView->SetObject(Controller->GetSpawnedActor());
	}
}

TSharedRef<SWidget> SNiagaraBlueprintPreviewTab::BuildSettingsMenu()
{
	FMenuBuilder Builder(/*bShouldCloseWindowAfterMenuSelection=*/ false, /*CommandList=*/ nullptr);

	Builder.BeginSection("Injection", LOCTEXT("InjectionSection", "System Injection"));
	{
		Builder.AddMenuEntry(
			LOCTEXT("AutoInjectLabel", "Auto-inject in-edit system"),
			LOCTEXT("AutoInjectTooltip", "When enabled, the editor writes the in-edit UNiagaraSystem into every editable UNiagaraSystem* property on the spawned BP before its Construction Script runs. Disable for BPs that source their system through a custom path."),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(this, &SNiagaraBlueprintPreviewTab::ToggleAutoInjectSystem),
				FCanExecuteAction(),
				FIsActionChecked::CreateSP(this, &SNiagaraBlueprintPreviewTab::GetAutoInjectSystem)),
			NAME_None,
			EUserInterfaceActionType::ToggleButton);

		Builder.AddMenuEntry(
			LOCTEXT("OverrideSystemRefsLabel", "Override Niagara system references"),
			LOCTEXT("OverrideSystemRefsTooltip", "When enabled, every editable UPROPERTY of type UNiagaraSystem* on the spawned BP is overwritten with the in-edit system. Only effective when auto-inject is on."),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(this, &SNiagaraBlueprintPreviewTab::ToggleOverrideSystemReferences),
				FCanExecuteAction::CreateSP(this, &SNiagaraBlueprintPreviewTab::GetAutoInjectSystem),
				FIsActionChecked::CreateSP(this, &SNiagaraBlueprintPreviewTab::GetOverrideSystemReferences)),
			NAME_None,
			EUserInterfaceActionType::ToggleButton);

		Builder.AddMenuEntry(
			LOCTEXT("OverrideComponentAssetsLabel", "Override Niagara component assets"),
			LOCTEXT("OverrideComponentAssetsTooltip", "When enabled, every UNiagaraComponent on the spawned BP has its Asset (the held UNiagaraSystem) overridden to the in-edit system. Only effective when auto-inject is on."),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(this, &SNiagaraBlueprintPreviewTab::ToggleOverrideComponentAssets),
				FCanExecuteAction::CreateSP(this, &SNiagaraBlueprintPreviewTab::GetAutoInjectSystem),
				FIsActionChecked::CreateSP(this, &SNiagaraBlueprintPreviewTab::GetOverrideComponentAssets)),
			NAME_None,
			EUserInterfaceActionType::ToggleButton);
	}
	Builder.EndSection();

	Builder.BeginSection("Details", LOCTEXT("DetailsSection", "Details Panel"));
	{
		Builder.AddMenuEntry(
			LOCTEXT("ShowAdvancedLabel", "Show advanced properties"),
			LOCTEXT("ShowAdvancedTooltip", "When off (default), the details panel shows only properties declared on the BP itself. Turn on to also show engine-class properties (Transform, Physics, Rendering, Tags, ...)."),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(this, &SNiagaraBlueprintPreviewTab::ToggleShowAdvancedProperties),
				FCanExecuteAction(),
				FIsActionChecked::CreateSP(this, &SNiagaraBlueprintPreviewTab::GetShowAdvancedProperties)),
			NAME_None,
			EUserInterfaceActionType::ToggleButton);

		Builder.AddMenuEntry(
			LOCTEXT("ClearOverridesLabel", "Clear stored overrides"),
			LOCTEXT("ClearOverridesTooltip", "Forget any per-property edits saved for this BP and respawn from defaults."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateSP(this, &SNiagaraBlueprintPreviewTab::ClearOverridesAndReset)));
	}
	Builder.EndSection();

	return Builder.MakeWidget();
}

bool SNiagaraBlueprintPreviewTab::GetAutoInjectSystem() const
{
	if (!Controller.IsValid())
	{
		return true;
	}
	UNiagaraSystem* System = Controller->GetEditedSystem();
	UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr;
	return EditorData ? EditorData->GetBlueprintPreviewSettings().bAutoInjectSystem : true;
}

void SNiagaraBlueprintPreviewTab::SetAutoInjectSystem(bool bNew)
{
	if (!Controller.IsValid())
	{
		return;
	}
	UNiagaraSystem* System = Controller->GetEditedSystem();
	if (UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr)
	{
		EditorData->Modify();
		EditorData->GetMutableBlueprintPreviewSettings().bAutoInjectSystem = bNew;
	}
}

bool SNiagaraBlueprintPreviewTab::GetOverrideSystemReferences() const
{
	if (!Controller.IsValid())
	{
		return true;
	}
	UNiagaraSystem* System = Controller->GetEditedSystem();
	UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr;
	return EditorData ? EditorData->GetBlueprintPreviewSettings().bOverrideNiagaraSystemReferences : true;
}

void SNiagaraBlueprintPreviewTab::SetOverrideSystemReferences(bool bNew)
{
	if (!Controller.IsValid())
	{
		return;
	}
	UNiagaraSystem* System = Controller->GetEditedSystem();
	if (UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr)
	{
		EditorData->Modify();
		EditorData->GetMutableBlueprintPreviewSettings().bOverrideNiagaraSystemReferences = bNew;
	}
}

bool SNiagaraBlueprintPreviewTab::GetOverrideComponentAssets() const
{
	if (!Controller.IsValid())
	{
		return true;
	}
	UNiagaraSystem* System = Controller->GetEditedSystem();
	UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr;
	return EditorData ? EditorData->GetBlueprintPreviewSettings().bOverrideNiagaraComponentAssets : true;
}

void SNiagaraBlueprintPreviewTab::SetOverrideComponentAssets(bool bNew)
{
	if (!Controller.IsValid())
	{
		return;
	}
	UNiagaraSystem* System = Controller->GetEditedSystem();
	if (UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr)
	{
		EditorData->Modify();
		EditorData->GetMutableBlueprintPreviewSettings().bOverrideNiagaraComponentAssets = bNew;
	}
}

bool SNiagaraBlueprintPreviewTab::GetShowAdvancedProperties() const
{
	if (!Controller.IsValid())
	{
		return false;
	}
	UNiagaraSystem* System = Controller->GetEditedSystem();
	UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr;
	return EditorData ? EditorData->GetBlueprintPreviewSettings().bShowAdvancedProperties : false;
}

void SNiagaraBlueprintPreviewTab::SetShowAdvancedProperties(bool bNew)
{
	if (!Controller.IsValid())
	{
		return;
	}
	UNiagaraSystem* System = Controller->GetEditedSystem();
	if (UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr)
	{
		EditorData->Modify();
		EditorData->GetMutableBlueprintPreviewSettings().bShowAdvancedProperties = bNew;
	}
}

bool SNiagaraBlueprintPreviewTab::IsPropertyVisible(const FPropertyAndParent& InPropertyAndParent) const
{
	if (InPropertyAndParent.Property.HasAllPropertyFlags(CPF_DisableEditOnInstance))
	{
		return false;
	}

	if (GetShowAdvancedProperties())
	{
		return true;
	}

	auto IsBPOwned =
		[](const FProperty* Prop) -> bool
		{
			if (Prop)
			{
				return Cast<UBlueprintGeneratedClass>(Prop->GetOwnerClass()) != nullptr;
			}
			return false;
		};

	if (IsBPOwned(&InPropertyAndParent.Property))
	{
		return true;
	}

	for (const FProperty* Parent : InPropertyAndParent.ParentProperties)
	{
		if (IsBPOwned(Parent))
		{
			return true;
		}
	}

	static const FName NAME_Category(TEXT("Category"));
	if (InPropertyAndParent.Property.GetMetaData(NAME_Category) == TEXT("Transform"))
	{
		return true;
	}

	return false;
}

namespace UE::Niagara::BlueprintPreview
{
	static bool TryGetBagType(const FProperty* Property, EPropertyBagPropertyType& OutType, const UObject*& OutTypeObject)
	{
		OutTypeObject = nullptr;
		if (Property->IsA<FBoolProperty>())   { OutType = EPropertyBagPropertyType::Bool;   return true; }
		if (Property->IsA<FIntProperty>())    { OutType = EPropertyBagPropertyType::Int32;  return true; }
		if (Property->IsA<FInt64Property>())  { OutType = EPropertyBagPropertyType::Int64;  return true; }
		if (Property->IsA<FFloatProperty>())  { OutType = EPropertyBagPropertyType::Float;  return true; }
		if (Property->IsA<FDoubleProperty>()) { OutType = EPropertyBagPropertyType::Double; return true; }
		if (Property->IsA<FNameProperty>())   { OutType = EPropertyBagPropertyType::Name;   return true; }
		if (Property->IsA<FStrProperty>())    { OutType = EPropertyBagPropertyType::String; return true; }

		if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Property))
		{
			OutType = EPropertyBagPropertyType::Enum;
			OutTypeObject = EnumProp->GetEnum();
			return true;
		}

		if (const FStructProperty* StructProp = CastField<FStructProperty>(Property))
		{
			UScriptStruct* ScriptStruct = StructProp->Struct;
			if (ScriptStruct == TBaseStructure<FVector>::Get() ||
				ScriptStruct == TBaseStructure<FRotator>::Get() ||
				ScriptStruct == TBaseStructure<FColor>::Get() ||
				ScriptStruct == TBaseStructure<FLinearColor>::Get() ||
				ScriptStruct == TBaseStructure<FVector2D>::Get())
			{
				OutType = EPropertyBagPropertyType::Struct;
				OutTypeObject = ScriptStruct;
				return true;
			}
		}

		return false;
	}
}

void SNiagaraBlueprintPreviewTab::OnFinishedChangingProperties(const FPropertyChangedEvent& PropertyChangedEvent)
{
	if (!Controller.IsValid())
	{
		return;
	}

	const FProperty* ChangedProperty = PropertyChangedEvent.MemberProperty;
	if (!ChangedProperty)
	{
		return;
	}

	if (!Cast<UBlueprintGeneratedClass>(ChangedProperty->GetOwnerClass()))
	{
		return;
	}

	AActor* SpawnedActor = Controller->GetSpawnedActor();
	if (!SpawnedActor)
	{
		return;
	}

	EPropertyBagPropertyType BagType;
	const UObject* TypeObject = nullptr;
	if (!UE::Niagara::BlueprintPreview::TryGetBagType(ChangedProperty, BagType, TypeObject))
	{
		return;
	}

	FNiagaraSystemBlueprintPreviewSettings* Settings = GetMutableSettings();
	if (!Settings)
	{
		return;
	}

	UNiagaraSystem* System = Controller->GetEditedSystem();
	UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr;
	if (!EditorData)
	{
		return;
	}
	EditorData->Modify();

	const FName PropertyName = ChangedProperty->GetFName();
	FInstancedPropertyBag& Bag = Settings->UserOverrides;
	Bag.AddProperty(PropertyName, BagType, TypeObject);

	const FPropertyBagPropertyDesc* Desc = Bag.FindPropertyDescByName(PropertyName);
	if (!Desc || !Desc->CachedProperty)
	{
		return;
	}

	const void* SourceAddress = ChangedProperty->ContainerPtrToValuePtr<void>(SpawnedActor);
	void* DestAddress = Desc->CachedProperty->ContainerPtrToValuePtr<void>(Bag.GetMutableValue().GetMemory());
	Desc->CachedProperty->CopyCompleteValue(DestAddress, SourceAddress);
}

void SNiagaraBlueprintPreviewTab::ToggleAutoInjectSystem()
{
	SetAutoInjectSystem(!GetAutoInjectSystem());
	if (Controller.IsValid())
	{
		Controller->Reset();
	}
}

void SNiagaraBlueprintPreviewTab::ToggleOverrideSystemReferences()
{
	SetOverrideSystemReferences(!GetOverrideSystemReferences());
	if (Controller.IsValid())
	{
		Controller->Reset();
	}
}

void SNiagaraBlueprintPreviewTab::ToggleOverrideComponentAssets()
{
	SetOverrideComponentAssets(!GetOverrideComponentAssets());
	if (Controller.IsValid())
	{
		Controller->Reset();
	}
}

void SNiagaraBlueprintPreviewTab::ToggleShowAdvancedProperties()
{
	SetShowAdvancedProperties(!GetShowAdvancedProperties());
	if (DetailsView.IsValid())
	{
		DetailsView->ForceRefresh();
	}
}

void SNiagaraBlueprintPreviewTab::ClearOverridesAndReset()
{
	ClearUserOverrides();
	if (Controller.IsValid())
	{
		Controller->Reset();
	}
}

void SNiagaraBlueprintPreviewTab::ClearUserOverrides()
{
	if (FNiagaraSystemBlueprintPreviewSettings* Settings = GetMutableSettings())
	{
		UNiagaraSystem* System = Controller.IsValid() ? Controller->GetEditedSystem() : nullptr;
		if (UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr)
		{
			EditorData->Modify();
			Settings->UserOverrides.Reset();
		}
	}
}

FNiagaraSystemBlueprintPreviewSettings* SNiagaraBlueprintPreviewTab::GetMutableSettings() const
{
	UNiagaraSystem* System = Controller.IsValid() ? Controller->GetEditedSystem() : nullptr;
	UNiagaraSystemEditorData* EditorData = System ? Cast<UNiagaraSystemEditorData>(System->GetEditorData()) : nullptr;
	return EditorData ? &EditorData->GetMutableBlueprintPreviewSettings() : nullptr;
}

#undef LOCTEXT_NAMESPACE
