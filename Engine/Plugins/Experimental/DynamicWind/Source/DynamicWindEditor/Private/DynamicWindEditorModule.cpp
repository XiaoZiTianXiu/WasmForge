// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindEditorModule.h"

#include "Containers/Ticker.h"
#include "CoreGlobals.h"
#include "DynamicWindForceComponent.h"
#include "DynamicWindMassDebugEditMode.h"
#include "DynamicWindProjectSettings.h"
#include "DynamicWindSkeletalData.h"
#include "DynamicWindUSDImport.h"
#include "Editor.h"
#include "EditorModeRegistry.h"
#include "Engine/SkeletalMesh.h"
#include "DetailCategoryBuilder.h"
#include "IDetailCustomization.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "PropertyHandle.h"
#include "Framework/Docking/TabManager.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "SDynamicWindMassViewerPanel.h"
#include "Styling/AppStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Textures/SlateIcon.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "Widgets/Input/SButton.h"
#include "WorkflowOrientedApp/ApplicationMode.h"
#include "WorkflowOrientedApp/WorkflowTabFactory.h"

#define LOCTEXT_NAMESPACE "DynamicWindEditor"

static const FName SkeletalMeshEditorModeName(TEXT("SkeletalMeshEditorMode"));

namespace
{
	class FDynamicWindForceComponentDetails final : public IDetailCustomization
	{
	public:
		static TSharedRef<IDetailCustomization> MakeInstance()
		{
			return MakeShared<FDynamicWindForceComponentDetails>();
		}

		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override
		{
			TArray<TWeakObjectPtr<UObject>> CustomizedObjects;
			DetailBuilder.GetObjectsBeingCustomized(CustomizedObjects);

			TArray<TWeakObjectPtr<UDynamicWindForceComponent>> Components;
			for (const TWeakObjectPtr<UObject>& Object : CustomizedObjects)
			{
				if (UDynamicWindForceComponent* Component = Cast<UDynamicWindForceComponent>(Object.Get()))
				{
					Components.Add(Component);
				}
			}

			IDetailCategoryBuilder& Category = DetailBuilder.EditCategory(TEXT("DynamicWindForce"));
			Category.AddCustomRow(LOCTEXT("EmitEventFilter", "Emit Event"))
			.Visibility(TAttribute<EVisibility>::CreateLambda([Components]()
			{
				for (const TWeakObjectPtr<UDynamicWindForceComponent>& Component : Components)
				{
					if (Component.IsValid()
						&& Component->GetBaseStrengthMode() == EDynamicWindBaseStrengthMode::EventOnly
						&& Component->GetPropagationHistorySamples() >= 2)
					{
						return EVisibility::Visible;
					}
				}
				return EVisibility::Collapsed;
			}))
			.WholeRowContent()
			[
				SNew(SButton)
				.Text(LOCTEXT("EmitEventButton", "Emit Event"))
				.OnClicked_Lambda([Components]()
				{
					for (const TWeakObjectPtr<UDynamicWindForceComponent>& Component : Components)
					{
						if (Component.IsValid())
						{
							Component->EmitEvent();
						}
					}
					return FReply::Handled();
				})
			];
		}
	};
}

struct FDynamicWindMassViewerTabSummoner : public FWorkflowTabFactory
{
	static const FName TabName;

	explicit FDynamicWindMassViewerTabSummoner(TSharedPtr<FAssetEditorToolkit> InHostingApp)
		: FWorkflowTabFactory(TabName, InHostingApp)
	{
		TabLabel = LOCTEXT("DynamicWindMassViewerTabLabel", "Wind Mass Viewer");
		TabIcon = FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.SkeletalMesh");
		bIsSingleton = true;
		ViewMenuDescription = LOCTEXT("DynamicWindMassViewerMenuDesc", "Dynamic Wind Mass Viewer");
		ViewMenuTooltip = LOCTEXT("DynamicWindMassViewerMenuTooltip", "Visualize per-bone baked wind body properties and center of pressure for foliage wind simulation.");
	}

	virtual TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& Info) const override
	{
		return SNew(SDynamicWindMassViewerPanel).InHostingApp(HostingApp);
	}

	virtual FText GetTabToolTipText(const FWorkflowTabSpawnInfo& Info) const override
	{
		return LOCTEXT("DynamicWindMassViewerTabTooltip", "Dynamic Wind per-bone baked body property viewer.");
	}

	static TSharedPtr<FWorkflowTabFactory> CreateFactory(TSharedPtr<FAssetEditorToolkit> InAssetEditor)
	{
		return MakeShareable(new FDynamicWindMassViewerTabSummoner(InAssetEditor));
	}
};

const FName FDynamicWindMassViewerTabSummoner::TabName = SDynamicWindMassViewerPanel::TabId();

void FDynamicWindEditorModule::StartupModule()
{
	// Imports also run in commandlets (e.g. automated or scripted imports), so this comes before the commandlet early out
	const UDynamicWindProjectSettings* ProjectSettings = GetDefault<UDynamicWindProjectSettings>();
	check(ProjectSettings != nullptr);

	if (ProjectSettings->bEnableUSDImport)
	{
		DynamicWind::USD::InitializeUSDImport();
	}

	if (IsRunningCommandlet())
	{
		return;
	}

	ForceComponentClassName = UDynamicWindForceComponent::StaticClass()->GetFName();
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	PropertyEditorModule.RegisterCustomClassLayout(
		ForceComponentClassName,
		FOnGetDetailCustomizationInstance::CreateStatic(&FDynamicWindForceComponentDetails::MakeInstance));

	FEditorModeRegistry::Get().RegisterMode<FDynamicWindMassDebugEditMode>(
		FDynamicWindMassDebugEditMode::ModeId,
		LOCTEXT("DynamicWindMassDebugModeName", "Dynamic Wind Mass Viewer"),
		FSlateIcon(),
		false /* bVisible */);

	ModeExtender = FWorkflowApplicationModeExtender::CreateRaw(this, &FDynamicWindEditorModule::ExtendApplicationMode);
	FWorkflowCentricApplication::GetModeExtenderList().Add(ModeExtender);

	if (GEditor != nullptr)
	{
		RegisterAssetOpenedDelegate();
	}
	else
	{
		PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddRaw(this, &FDynamicWindEditorModule::RegisterAssetOpenedDelegate);
	}
}

void FDynamicWindEditorModule::RegisterAssetOpenedDelegate()
{
	if (GEditor == nullptr || AssetOpenedInEditorHandle.IsValid())
	{
		return;
	}

	if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
	{
		AssetOpenedInEditorHandle = AssetEditorSubsystem->OnAssetOpenedInEditor().AddRaw(this, &FDynamicWindEditorModule::HandleAssetOpenedInEditor);
	}
}

void FDynamicWindEditorModule::ShutdownModule()
{
	DynamicWind::USD::ShutdownUSDImport();

	if (IsRunningCommandlet())
	{
		return;
	}

	if (!ForceComponentClassName.IsNone())
	{
		if (FPropertyEditorModule* PropertyEditorModule = FModuleManager::GetModulePtr<FPropertyEditorModule>(TEXT("PropertyEditor")))
		{
			PropertyEditorModule->UnregisterCustomClassLayout(ForceComponentClassName);
		}
		ForceComponentClassName = NAME_None;
	}

	if (PostEngineInitHandle.IsValid())
	{
		FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);
		PostEngineInitHandle.Reset();
	}

	if (AssetOpenedInEditorHandle.IsValid() && GEditor != nullptr)
	{
		if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			AssetEditorSubsystem->OnAssetOpenedInEditor().Remove(AssetOpenedInEditorHandle);
		}
		AssetOpenedInEditorHandle.Reset();
	}

	FWorkflowCentricApplication::GetModeExtenderList().RemoveAll([this](const FWorkflowApplicationModeExtender& StoredExtender)
	{
		return StoredExtender.GetHandle() == ModeExtender.GetHandle();
	});

	SDynamicWindMassViewerPanel::CloseAllTabs();

	for (const TWeakPtr<FApplicationMode>& WeakMode : RegisteredApplicationModes)
	{
		if (TSharedPtr<FApplicationMode> Mode = WeakMode.Pin())
		{
			Mode->RemoveTabFactory(FDynamicWindMassViewerTabSummoner::TabName);
		}
	}
	RegisteredApplicationModes.Empty();

	if (DeferredTabInvokeHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(DeferredTabInvokeHandle);
		DeferredTabInvokeHandle.Reset();
	}

	FEditorModeRegistry::Get().UnregisterMode(FDynamicWindMassDebugEditMode::ModeId);
}

TSharedRef<FApplicationMode> FDynamicWindEditorModule::ExtendApplicationMode(const FName ModeName, TSharedRef<FApplicationMode> InMode)
{
	if (ModeName == SkeletalMeshEditorModeName)
	{
		InMode->AddTabFactory(FCreateWorkflowTabFactory::CreateStatic(&FDynamicWindMassViewerTabSummoner::CreateFactory));

		RegisteredApplicationModes.RemoveAll([](const TWeakPtr<FApplicationMode>& WeakMode) { return !WeakMode.IsValid(); });
		RegisteredApplicationModes.Add(InMode);
	}

	return InMode;
}

void FDynamicWindEditorModule::HandleAssetOpenedInEditor(UObject* Asset, IAssetEditorInstance* EditorInstance)
{
	USkeletalMesh* Mesh = Cast<USkeletalMesh>(Asset);
	if (Mesh == nullptr || EditorInstance == nullptr)
	{
		return;
	}

	const UDynamicWindSkeletalData* SkeletalData = Mesh->GetAssetUserData<UDynamicWindSkeletalData>();
	if (SkeletalData == nullptr || !SkeletalData->bIsEnabled)
	{
		return;
	}

	FAssetEditorToolkit* Toolkit = static_cast<FAssetEditorToolkit*>(EditorInstance);
	TWeakPtr<FTabManager> WeakTabManager = Toolkit->GetTabManager();

	if (DeferredTabInvokeHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(DeferredTabInvokeHandle);
	}

	DeferredTabInvokeHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakTabManager](float /*DeltaTime*/)
	{
		if (const TSharedPtr<FTabManager> TabManager = WeakTabManager.Pin())
		{
			TabManager->TryInvokeTab(FTabId(FDynamicWindMassViewerTabSummoner::TabName));
		}
		return false; // one-shot
	}));
}

FDynamicWindEditorModule& FDynamicWindEditorModule::GetModule()
{
	static const FName ModuleName = "DynamicWindEditor";
	return FModuleManager::LoadModuleChecked<FDynamicWindEditorModule>(ModuleName);
}

IMPLEMENT_MODULE(FDynamicWindEditorModule, DynamicWindEditor);

#undef LOCTEXT_NAMESPACE
