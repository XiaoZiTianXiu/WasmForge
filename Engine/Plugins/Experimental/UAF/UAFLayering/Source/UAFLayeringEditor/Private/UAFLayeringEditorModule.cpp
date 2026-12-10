// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFLayeringEditorModule.h"

#include "ContextObjectStore.h"
#include "EditorModeManager.h"
#include "EditorUtils.h"
#include "IAnimNextEditorModule.h"
#include "IRewindDebuggerTrackCreator.h"
#include "IWorkspaceEditor.h"
#include "UAFAnimNodeDescFactory.h"
#include "UAFLayeringEditorMode.h"
#include "UAFLayeringStyle.h"
#include "UAFLayerStack.h"
#include "Customizations/UAFLayerContentInputSourceCustomization.h"
#include "Customizations/UAFLayerDetailCustomization.h"
#include "Features/IModularFeatures.h"
#include "Layers/UAFLayer.h"
#include "LayeringUncookedOnlyTypes.h"
#include "PropertyEditorModule.h"
#include "RewindDebugger/UAFLayeringTraceModule.h"
#include "RewindDebugger/UAFLayerTrack.h"
#include "Tools/EdModeInteractiveToolsContext.h"
#include "TraceServices/ModuleService.h"
#include "Widgets/SLayerStack.h"
#include "Workspace/LayerStackItemDetails.h"
#include "Workspace/LayerStackViewportController.h"
#include "Workspace/UAFLayerStackWorkspaceOutlinerData.h"

#define LOCTEXT_NAMESPACE "FUAFLayeringEditorModule"

namespace UE::UAF::LayeringEditor
{
#if UAF_TRACE_ENABLED
	static FUAFLayeringTraceModule GLayeringTraceModule;
	static FLayerStackTrackCreator GLayerStackTrackCreator;
#endif
	
void FUAFLayeringEditorModule::StartupModule()
{
	FUAFLayeringStyle::Get();
	
	LayerStackClassAssetPath = FUAFAnimNodeDataFactory::RegisterAsset<Layering::FUAFLayerStackNodeDesc, UUAFLayerStack>(
		[](UUAFLayerStack* LayerStack)
			{
				Layering::FUAFLayerStackNodeDesc LayerStackAnimNodeDesc;
				LayerStackAnimNodeDesc.LayerStack = LayerStack;
				return LayerStackAnimNodeDesc;
			});

	UE::UAF::Editor::IAnimNextEditorModule& UAFEditorModule = FModuleManager::Get().LoadModuleChecked<UE::UAF::Editor::IAnimNextEditorModule>("UAFEditor");
	UAFEditorModule.AddWorkspaceSupportedAssetClass(UUAFLayerStack::StaticClass()->GetClassPathName());

	// Detail customization for UAF Layer
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	PropertyEditorModule.RegisterCustomClassLayout(UUAFLayer::StaticClass()->GetFName(), FOnGetDetailCustomizationInstance::CreateStatic(&FUAFLayerDetailCustomization::MakeInstance));
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(StaticEnum<EUAFLayerContentInputSource>()->GetFName(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FUAFLayerContentInputSourceCustomization::MakeInstance));

	// Build Document Args
	UE::Workspace::FObjectDocumentArgs LayerStackDocumentArgs;
	LayerStackDocumentArgs.OnMakeDocumentWidget.BindRaw(this, &FUAFLayeringEditorModule::MakeDocumentWidget);
	LayerStackDocumentArgs.OnGetDocumentBreadcrumbTrail.BindRaw(this, &FUAFLayeringEditorModule::GetBreadcrumbTrail);
	LayerStackDocumentArgs.SpawnLocation = UE::Workspace::WorkspaceTabs::TopMiddleDocumentArea;
	LayerStackDocumentArgs.DocumentEditorMode = UUAFLayeringEditorMode::EM_UAFLayeringMode;
	LayerStackDocumentArgs.OnGetTabIcon = UE::Workspace::FOnGetTabIcon::CreateLambda([](const UE::Workspace::FWorkspaceEditorContext& InContext)
		{
			return FUAFLayeringStyle::Get().GetBrush(TEXT("ClassIcon.UAFLayerStack"));
		});

	UE::Workspace::IWorkspaceEditorModule& WorkspaceEditorModule = FModuleManager::Get().LoadModuleChecked<UE::Workspace::IWorkspaceEditorModule>("WorkspaceEditor");
	WorkspaceEditorModule.RegisterObjectDocumentType(UUAFLayerStack::StaticClass()->GetClassPathName(), LayerStackDocumentArgs);

	// Navigating to a UUAFLayer opens its owning stack's document and selects the layer
	UE::Workspace::FDocumentSubObjectArgs LayerSubObjectArgs;
	LayerSubObjectArgs.OnGetDocumentForSubObject = UE::Workspace::FOnGetDocumentForSubObject::CreateLambda([](const UObject* InObject) -> UObject*
		{
			if (const UUAFLayer* Layer = Cast<UUAFLayer>(InObject))
			{
				return Layer->GetTypedOuter<UUAFLayerStack>();
			}
			return nullptr;
		});
	LayerSubObjectArgs.OnPostDocumentOpenedForSubObject = UE::Workspace::FOnPostDocumentOpenedForSubObject::CreateLambda([](const UE::Workspace::FWorkspaceEditorContext& InContext, TSharedRef<SWidget> InWidget, UObject* InObject)
		{
			if (UUAFLayer* Layer = Cast<UUAFLayer>(InObject))
			{
				check(InWidget->GetWidgetClass().GetWidgetType() == UE::UAF::Layering::SLayerStack::StaticWidgetClass().GetWidgetType());
				StaticCastSharedRef<UE::UAF::Layering::SLayerStack>(InWidget)->SelectLayer(Layer);
			}
		});
	WorkspaceEditorModule.RegisterDocumentSubObjectType(UUAFLayer::StaticClass()->GetClassPathName(), LayerSubObjectArgs);

	WorkspaceEditorModule.RegisterWorkspaceItemDetails(UE::Workspace::FOutlinerItemDetailsId(FUAFLayerStackWorkspaceOutlinerData::StaticStruct()->GetFName()), MakeShared<UE::UAF::LayeringEditor::ULayerStackItemDetails>());
	WorkspaceEditorModule.RegisterWorkspaceItemDetails(UE::Workspace::FOutlinerItemDetailsId(FUAFLayerStackLayerOutlinerData::StaticStruct()->GetFName()), MakeShared<UE::UAF::LayeringEditor::ULayerStackLayerItemDetails>());
	
	WorkspaceEditorModule.RegisterViewportControllerFactory(UUAFLayerStack::StaticClass(), []()
		{
			return MakeUnique<FLayerStackViewportController>();
		});
	
#if UAF_TRACE_ENABLED
	// Rewind Debugger
	IModularFeatures::Get().RegisterModularFeature(TraceServices::ModuleFeatureName, &GLayeringTraceModule);
	IModularFeatures::Get().RegisterModularFeature(RewindDebugger::IRewindDebuggerTrackCreator::ModularFeatureName, &GLayerStackTrackCreator);
#endif
}

void FUAFLayeringEditorModule::ShutdownModule()
{
	FUAFAnimNodeDataFactory::UnregisterAsset(LayerStackClassAssetPath);

#if UAF_TRACE_ENABLED
	// Rewind Debugger
	IModularFeatures::Get().UnregisterModularFeature(TraceServices::ModuleFeatureName, &GLayeringTraceModule);
	IModularFeatures::Get().UnregisterModularFeature(RewindDebugger::IRewindDebuggerTrackCreator::ModularFeatureName, &GLayerStackTrackCreator);
#endif
	
	if (UObjectInitialized())
	{
		if (FPropertyEditorModule* PropertyEditorModule = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
		{
			PropertyEditorModule->UnregisterCustomClassLayout(UUAFLayer::StaticClass()->GetFName());
			PropertyEditorModule->UnregisterCustomPropertyTypeLayout(StaticEnum<EUAFLayerContentInputSource>()->GetFName());
		}
		
		// Unregister document type for layer stack class from workspace 
		if (UE::Workspace::IWorkspaceEditorModule* WorkspaceEditorModule = FModuleManager::Get().GetModulePtr<UE::Workspace::IWorkspaceEditorModule>("WorkspaceEditor"))
		{
			WorkspaceEditorModule->UnregisterObjectDocumentType(UUAFLayerStack::StaticClass()->GetClassPathName());
			WorkspaceEditorModule->UnregisterDocumentSubObjectType(UUAFLayer::StaticClass()->GetClassPathName());
			WorkspaceEditorModule->UnregisterWorkspaceItemDetails(UE::Workspace::FOutlinerItemDetailsId(FUAFLayerStackWorkspaceOutlinerData::StaticStruct()->GetFName()));
			WorkspaceEditorModule->UnregisterWorkspaceItemDetails(UE::Workspace::FOutlinerItemDetailsId(FUAFLayerStackLayerOutlinerData::StaticStruct()->GetFName()));
			WorkspaceEditorModule->UnregisterViewportControllerFactory(UUAFLayerStack::StaticClass());
		}

		// Unregister layer stack class from UAFEditor
		if (UE::UAF::Editor::IAnimNextEditorModule* UAFEditorModule = FModuleManager::Get().GetModulePtr<UE::UAF::Editor::IAnimNextEditorModule>("UAFEditor"))
		{
			UAFEditorModule->RemoveWorkspaceSupportedAssetClass(UUAFLayerStack::StaticClass()->GetClassPathName());
		}
	}
}

TSharedRef<SWidget> FUAFLayeringEditorModule::MakeDocumentWidget(const UE::Workspace::FWorkspaceEditorContext& InContext)
{
	if (UUAFLayerStack* LayerStack = InContext.Document.GetTypedObject<UUAFLayerStack>())
	{
		return SNew(UE::UAF::Layering::SLayerStack)
			.LayerStack(LayerStack)
			.WorkspaceEditor(InContext.WorkspaceEditor);
	}

	return SNullWidget::NullWidget;
}

void FUAFLayeringEditorModule::GetBreadcrumbTrail(const UE::Workspace::FWorkspaceEditorContext& InContext, TArray<TSharedPtr<UE::Workspace::FWorkspaceBreadcrumb>>& OutBreadcrumbs)
{
	UUAFLayerStack* LayerStack = InContext.Document.GetTypedObject<UUAFLayerStack>();
	if (!LayerStack)
	{
		UE_LOGF(LogAnimation, Error, "Tried to get breadcrumb trail for LayerStack asset but object was not a LayerStack");
		return;
	}

	// Create Breadcrumb
	const TSharedPtr<UE::Workspace::FWorkspaceBreadcrumb>& BreadCrumb = OutBreadcrumbs.Add_GetRef(MakeShared<UE::Workspace::FWorkspaceBreadcrumb>());

	// Set Breadcrumb Label
	BreadCrumb->OnGetLabel = UE::Workspace::FWorkspaceBreadcrumb::FOnGetBreadcrumbLabel::CreateLambda([LayerStackName = LayerStack->GetFName()]
		{
			return FText::FromName(LayerStackName);
		});

	// Set Breadcrumb dirty flag 
	TWeakObjectPtr<UUAFLayerStack> WeakLayerStack = LayerStack;
	BreadCrumb->CanSave = UE::Workspace::FWorkspaceBreadcrumb::FCanSaveBreadcrumb::CreateLambda([WeakLayerStack]
		{
			return WeakLayerStack.IsValid() && WeakLayerStack->GetPackage()->IsDirty();
		});

	// Set breadcrumb click behavior
	TWeakPtr<UE::Workspace::IWorkspaceEditor> WeakWorkspaceEditor = InContext.WorkspaceEditor;
	BreadCrumb->OnClicked = UE::Workspace::FWorkspaceBreadcrumb::FOnBreadcrumbClicked::CreateLambda([WeakWorkspaceEditor, Export = InContext.Document.Export]
		{
			if (const TSharedPtr<UE::Workspace::IWorkspaceEditor> SharedWorkspaceEditor = WeakWorkspaceEditor.Pin())
			{
				SharedWorkspaceEditor->OpenExports({ Export });
			}
		});
}

IMPLEMENT_MODULE(FUAFLayeringEditorModule, UAFLayeringEditor)

}

#undef LOCTEXT_NAMESPACE
	
