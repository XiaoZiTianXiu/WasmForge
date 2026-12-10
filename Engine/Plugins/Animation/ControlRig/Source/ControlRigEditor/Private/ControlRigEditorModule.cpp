// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigEditorModule.h"

#include "AnimDetails/Customizations/AnimDetailsProxyDetails.h"
#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintNodeSpawner.h"
#include "PropertyEditorModule.h"
#include "ControlRig.h"
#include "ControlRigComponent.h"
#include "GraphEditorActions.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ISequencerModule.h"
#include "IAssetTools.h"
#include "ControlRigEditorStyle.h"
#include "ControlRigSequencerEditorLibrary.h"
#include "Editor/RigVMEditorStyle.h"
#include "Framework/Docking/LayoutExtender.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/SlateStyle.h"
#include "Modules/ModuleManager.h"
#include "EditorModeRegistry.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigSectionDetailsCustomization.h"
#include "EditMode/ControlRigEditModeCommands.h"
#include "EditMode/Tween/ControlRigMirrorTweenModel.h"
#include "EditMode/Tween/ControlRigTweenModels.h"
#include "Math/Abstraction/TweenModelRegistry.h"
#include "Math/Models/TransactionalTweenModelProxy.h"
#include "MVVM/CurveEditorExtension.h"
#include "MVVM/Extensions/SuppressBoundObjectSelectionExtension.h"
#include "MVVM/ViewModels/TrackModel.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "ToolMenus.h"
#include "ContentBrowserMenuContexts.h"
#include "Components/SkeletalMeshComponent.h"
#include "ContentBrowserModule.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor/ControlRigEditor.h"
#include "ControlRigBlueprintActions.h"
#include "RigVMBlueprintGeneratedClass.h"
#include "ControlRigGizmoLibraryActions.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetDebugUtilities.h"
#include "EdGraphUtilities.h"
#include "Graph/ControlRigGraphPanelPinFactory.h"
#include "SControlRigAssetReferenceGraphPin.h"
#include <Editor/ControlRigEditorCommands.h>
#include "ControlRigHierarchyCommands.h"
#include "ControlRigModularRigCommands.h"
#include "Editor/Constraints/Commands/ControlRigConstraintsCommands.h"
#include "Editor/ModularRigEventQueueCommands.h"
#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "RigDependencyGraph/RigDependencyGraphCommands.h"
#include "Animation/AnimSequence.h"
#include "Editor/ControlRigEditorEditMode.h"
#include "ControlRigElementDetails.h"
#include "ControlRigModuleDetails.h"
#include "ControlRigCompilerDetails.h"
#include "ControlRigDrawingDetails.h"
#include "ControlRigAnimGraphDetails.h"
#include "ControlRigBlueprintDetails.h"
#include "ControlRigOverrideDetails.h"
#include "ControlRigShapeSettingsDetails.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Sequencer/ControlRigParameterTrackEditor.h"
#include "ActorFactories/ActorFactorySkeletalMesh.h"
#include "ControlRigThumbnailRenderer.h"
#include "RigVMModel/RigVMController.h"
#include "ControlRigBlueprintLegacy.h"
#include "ControlRigEditorAsset.h"
#include "UObject/WeakInterfacePtr.h"
#include "Dialogs/Dialogs.h"
#include "Settings/ControlRigSettings.h"
#include "IPersonaToolkit.h"
#include "LevelSequence.h"
#include "AnimSequenceLevelSequenceLink.h"
#include "LevelSequenceActor.h"
#include "ISequencer.h"
#include "ILevelSequenceEditorToolkit.h"
#include "ClassViewerModule.h"
#include "Editor.h"
#include "LevelEditorViewport.h"
#include "Animation/SkeletalMeshActor.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "ControlRigObjectBinding.h"
#include "LevelSequenceAnimSequenceLink.h"
#include "Rigs/FKControlRig.h"
#include "SBakeToControlRigDialog.h"
#include "BakeToControlRigPicker.h"
#include "ControlRigAssetReference.h"
#include "SModifyLevelSequenceLinkDialog.h"
#include "Units/Execution/RigUnit_InverseExecution.h"
#include "Units/Execution/RigUnit_DynamicHierarchy.h"
#include "Widgets/SRigVMGraphPinVariableBinding.h"
#include "Dialog/SCustomDialog.h"
#include "Sequencer/MovieSceneControlRigSpaceChannel.h"
#include "SequencerChannelInterface.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "ICurveEditorModule.h"
#include "Channels/SCurveEditorKeyBarView.h"
#include "ControlRigSpaceChannelCurveModel.h"
#include "ControlRigSpaceChannelEditors.h"
#include "UserDefinedStructure/UserDefinedStructEditorData.h"
#include "UObject/FieldIterator.h"
#include "AnimationToolMenuContext.h"
#include "ControlConstraintChannelInterface.h"
#include "RigVMModel/Nodes/RigVMAggregateNode.h"
#include "RigVMUserWorkflowRegistry.h"
#include "Units/ControlRigNodeWorkflow.h"
#include "RigVMFunctions/Math/RigVMMathLibrary.h"
#include "Constraints/ControlRigTransformableHandle.h"
#include "Constraints/TransformConstraintChannelInterface.h"
#include "Async/TaskGraphInterfaces.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "SequencerUtilities.h"
#include "Sequencer/Scripting/MovieSceneScriptingSpace.h"
#include "Sequencer/Scripting/MovieSceneScriptingConstraint.h"
#include "Bindings/MovieSceneSpawnableActorBinding.h"
#if WITH_RIGVMLEGACYEDITOR
#include "Editor/ControlRigLegacyEditor.h"
#endif
#include "ControlRigAssetActions.h"
#include "ControlRigEditorAssetActions.h"
#include "ControlRigRuntimeAsset.h"
#include "Editor/Promises/Derivation/RigPromiseUpgradeDerivation.h"
#include "ControlRigAssetReferenceDetails.h"
#include "Editor/ControlRigNewEditor.h"
#include "Graph/ControlRigGraphSchema.h"
#include "Misc/LevelSequencePlaybackContext.h"
#include "Sequencer/SequencerSimpleViewExtension.h"
#include "Toolkits/AssetEditorToolkit.h"

#if WITH_RIGVMLEGACYEDITOR
#include "SKismetInspector.h"
#else
#include "Editor/SRigVMDetailsInspector.h"
#endif

#define LOCTEXT_NAMESPACE "ControlRigEditorModule"

DEFINE_LOG_CATEGORY(LogControlRigEditor);


void FControlRigEditorModule::StartupModule()
{
	using namespace UE::ControlRigEditor;

	FControlRigEditModeCommands::Register();
	FControlRigEditorCommands::Register();
	FControlRigHierarchyCommands::Register();
	FControlRigModularRigCommands::Register();
	FModularRigEventQueueCommands::Register();
	FRigDependencyGraphCommands::Register();
	FControlRigConstraintsCommands::Register();
	FControlRigEditorStyle::Get();

	// Blend To Mirror needs a Control Rig, so it cannot be listed by CurveEditorTools directly. Registering it here puts
	// it in Control Rig's own tween toolbar and in the Level Sequence curve editor's, without either having to know the
	// other's module.
	UE::TweeningUtilsEditor::FTweenModelRegistry::Get().RegisterModel(
		GetBlendToMirrorTweenModelId(), UE::TweeningUtilsEditor::EBlendFunction::BlendToMirror,
		UE::TweeningUtilsEditor::FCreateTweenModelDelegate::CreateLambda(
			[](FName InHostIdentifier, const TAttribute<TWeakPtr<FCurveEditor>>& InCurveEditorAttr)
				-> TUniquePtr<UE::TweeningUtilsEditor::FTweenModel>
			{
				// The curve editor toolbar is built for every curve editor there is. Only the one Sequencer owns can
				// ever show Control Rig curves; Niagara's and the curve asset editor's have no rig to mirror.
				const bool bHasControlRigs = InHostIdentifier == UE::ControlRigEditor::GetControlRigTweenToolbarHostId()
					|| InHostIdentifier == UE::Sequencer::FCurveEditorExtension::CurveEditorHostIdentifier;
				if (!bHasControlRigs)
				{
					return nullptr;
				}

				// Blend To Mirror blends toward the tangents the mirror produced, so it takes the transaction proxy but
				// not the tangent flattening one, which would fight it.
				return MakeUnique<UE::TweeningUtilsEditor::TTransactionalTweenModelProxy<FControlRigMirrorTweenModel>>(InCurveEditorAttr);
			})
		);

	EdGraphPanelPinFactory = MakeShared<FControlRigGraphPanelPinFactory>();
	FEdGraphUtilities::RegisterVisualPinFactory(EdGraphPanelPinFactory);

	ControlRigAssetReferencePinFactory = MakeShared<FControlRigAssetReferencePinFactory>();
	FEdGraphUtilities::RegisterVisualPinFactory(ControlRigAssetReferencePinFactory);

	StartupModuleCommon();

	// Register details customizations for animation controller nodes
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	ClassesToUnregisterOnShutdown.Reset();

	ClassesToUnregisterOnShutdown.Add(UMovieSceneControlRigParameterSection::StaticClass()->GetFName());
	PropertyEditorModule.RegisterCustomClassLayout(ClassesToUnregisterOnShutdown.Last(), FOnGetDetailCustomizationInstance::CreateStatic(&FMovieSceneControlRigSectionDetailsCustomization::MakeInstance));

	ClassesToUnregisterOnShutdown.Add(UControlRigBlueprint::StaticClass()->GetFName());
	PropertyEditorModule.RegisterCustomClassLayout(ClassesToUnregisterOnShutdown.Last(), FOnGetDetailCustomizationInstance::CreateStatic(&FControlRigBlueprintDetails::MakeInstance));

	ClassesToUnregisterOnShutdown.Add(UControlRig::StaticClass()->GetFName());
	PropertyEditorModule.RegisterCustomClassLayout(ClassesToUnregisterOnShutdown.Last(), FOnGetDetailCustomizationInstance::CreateStatic(&FRigModuleInstanceDetails::MakeInstance));

	const FName PropertyEditorModuleName("PropertyEditor");
	FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>(PropertyEditorModuleName);

	// same as ClassesToUnregisterOnShutdown but for properties, there is none right now
	PropertiesToUnregisterOnShutdown.Reset();
	PropertiesToUnregisterOnShutdown.Add(FRigVMCompileSettings::StaticStruct()->GetFName());
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FRigVMCompileSettingsDetails::MakeInstance));

	PropertiesToUnregisterOnShutdown.Add(FRigVMDrawContainer::StaticStruct()->GetFName());
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FControlRigDrawContainerDetails::MakeInstance));

	PropertiesToUnregisterOnShutdown.Add(FRigElementKey::StaticStruct()->GetFName());
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FRigElementKeyDetails::MakeInstance));

	PropertiesToUnregisterOnShutdown.Add(FRigComponentKey::StaticStruct()->GetFName());
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FRigComponentKeyDetails::MakeInstance));

	PropertiesToUnregisterOnShutdown.Add(FRigComputedTransform::StaticStruct()->GetFName());
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FRigComputedTransformDetails::MakeInstance));

	PropertiesToUnregisterOnShutdown.Add(FControlRigAnimNodeEventName::StaticStruct()->GetFName());
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FControlRigAnimNodeEventNameDetails::MakeInstance));

	PropertiesToUnregisterOnShutdown.Add(StaticEnum<ERigControlTransformChannel>()->GetFName());
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FRigControlTransformChannelDetails::MakeInstance));

	PropertiesToUnregisterOnShutdown.Add(FRigConnectionRuleStash::StaticStruct()->GetFName());
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FRigConnectionRuleDetails::MakeInstance));

	FRigBaseElementDetails::RegisterSectionMappings(PropertyEditorModule);

	PropertiesToUnregisterOnShutdown.Add(FControlRigOverrideContainer::StaticStruct()->GetFName());
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FControlRigOverrideDetails::MakeInstance));

	PropertiesToUnregisterOnShutdown.Add(FRigUnit_HierarchyAddControl_ShapeSettings::StaticStruct()->GetFName());
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FControlRigShapeSettingsDetails::MakeInstance));
	
	PropertiesToUnregisterOnShutdown.Add(FControlRigAssetSoftReference::StaticStruct()->GetFName());
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FControlRigAssetReferenceDetails::MakeInstance));
	
	PropertiesToUnregisterOnShutdown.Add(FControlRigAssetStrongReference::StaticStruct()->GetFName());
	PropertyEditorModule.RegisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown.Last(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FControlRigAssetReferenceDetails::MakeInstance));


	// Register asset tools
	auto RegisterAssetTypeAction = [this](const TSharedRef<IAssetTypeActions>& InAssetTypeAction)
		{
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			RegisteredAssetTypeActions.Add(InAssetTypeAction);
			AssetTools.RegisterAssetTypeActions(InAssetTypeAction);
		};

	RegisterAssetTypeAction(MakeShareable(new FControlRigBlueprintActions()));
	RegisterAssetTypeAction(MakeShareable(new FControlRigAssetActions()));
	RegisterAssetTypeAction(MakeShareable(new FControlRigEditorAssetActions()));
	RegisterAssetTypeAction(MakeShareable(new FControlRigShapeLibraryActions()));

	// Register sequencer track editor
	ISequencerModule& SequencerModule = FModuleManager::Get().LoadModuleChecked<ISequencerModule>("Sequencer");
	SequencerModule.RegisterChannelInterface<FMovieSceneControlRigSpaceChannel>();
	ControlRigParameterTrackCreateEditorHandle = SequencerModule.RegisterTrackEditor(FOnCreateTrackEditor::CreateStatic(&FControlRigParameterTrackEditor::CreateTrackEditor));

	// Tag Control Rig parameter tracks so that selecting one of their control channels in Sequencer or the Curve
	// Editor doesn't propagate to the owning skeletal-mesh actor's viewport selection. The default track model is
	// otherwise unchanged - we replicate its construction and only attach the marker extension.
	ControlRigParameterTrackModelHandle = SequencerModule.RegisterTrackModel(FOnCreateTrackModel::CreateLambda(
		[](UMovieSceneTrack* InTrack) -> TSharedPtr<UE::Sequencer::FTrackModel>
		{
			using namespace UE::Sequencer;
			if (!InTrack || !InTrack->IsA<UMovieSceneControlRigParameterTrack>())
			{
				return nullptr;
			}

			TSharedPtr<FTrackModel> TrackModel = MakeShared<FTrackModel>(InTrack);
			TrackModel->AddDynamicExtension<FSuppressBoundObjectSelectionExtension>();
			return TrackModel;
		}));

	// register UTransformableControlHandle animatable interface
	FConstraintChannelInterfaceRegistry& ConstraintChannelInterfaceRegistry = FConstraintChannelInterfaceRegistry::Get();
	ConstraintChannelInterfaceRegistry.RegisterConstraintChannelInterface<UTransformableControlHandle>(MakeUnique<FControlConstraintChannelInterface>());

	AddControlRigExtenderToToolMenu("AssetEditor.AnimationEditor.ToolBar");

	FEditorModeRegistry::Get().RegisterMode<FControlRigEditMode>(
		FControlRigEditMode::ModeName,
		NSLOCTEXT("AnimationModeToolkit", "DisplayName", "Animation"),
		FSlateIcon(FRigVMEditorStyle::Get().GetStyleSetName(), "RigVMEditMode", "RigVMEditMode.Small"),
		true,
		8000);

	FEditorModeRegistry::Get().RegisterMode<FControlRigEditorEditMode>(
		FControlRigEditorEditMode::ModeName,
		NSLOCTEXT("RiggingModeToolkit", "DisplayName", "Rigging"),
		FSlateIcon(FRigVMEditorStyle::Get().GetStyleSetName(), "RigVMEditMode", "RigVMEditMode.Small"),
		false,
		8500);

	FEditorModeRegistry::Get().RegisterMode<FModularRigEditorEditMode>(
		FModularRigEditorEditMode::ModeName,
		NSLOCTEXT("RiggingModeToolkit", "DisplayName", "Rigging"),
		FSlateIcon(FRigVMEditorStyle::Get().GetStyleSetName(), "RigVMEditMode", "RigVMEditMode.Small"),
		false,
		9000);

	ICurveEditorModule& CurveEditorModule = FModuleManager::LoadModuleChecked<ICurveEditorModule>("CurveEditor");
	FControlRigSpaceChannelCurveModel::ViewID = CurveEditorModule.RegisterView(FOnCreateCurveEditorView::CreateStatic(
		[](TWeakPtr<FCurveEditor> WeakCurveEditor) -> TSharedRef<SCurveEditorView>
		{
			return SNew(SCurveEditorKeyBarView, WeakCurveEditor);
		}
	));

	FControlRigBlueprintActions::ExtendSketalMeshToolMenu();
	FControlRigAssetActions::ExtendSketalMeshToolMenu();
	ExtendAnimSequenceMenu();

	UActorFactorySkeletalMesh::RegisterDelegatesForAssetClass(
		UControlRigBlueprint::StaticClass(),
		FGetSkeletalMeshFromAssetDelegate::CreateStatic(&FControlRigBlueprintActions::GetSkeletalMeshFromControlRigBlueprint),
		FPostSkeletalMeshActorSpawnedDelegate::CreateStatic(&FControlRigBlueprintActions::PostSpawningSkeletalMeshActor)
	);
	
	UActorFactorySkeletalMesh::RegisterDelegatesForAssetClass(
		UControlRigRuntimeAsset::StaticClass(),
		FGetSkeletalMeshFromAssetDelegate::CreateStatic(&FControlRigAssetActions::GetSkeletalMeshFromControlRigAsset),
		FPostSkeletalMeshActorSpawnedDelegate::CreateStatic(&FControlRigAssetActions::PostSpawningSkeletalMeshActor)
	);

	UThumbnailManager::Get().RegisterCustomRenderer(UControlRigBlueprint::StaticClass(), UControlRigThumbnailRenderer::StaticClass());
	UThumbnailManager::Get().RegisterCustomRenderer(UControlRigRuntimeAsset::StaticClass(), UControlRigThumbnailRenderer::StaticClass());
	//UThumbnailManager::Get().RegisterCustomRenderer(UControlRigPoseAsset::StaticClass(), UControlRigPoseThumbnailRenderer::StaticClass());

	URigVMUserWorkflowRegistry* WorkflowRegistry = URigVMUserWorkflowRegistry::Get();

	// register the workflow provider for ANY node
	FRigVMUserWorkflowProvider Provider;
	Provider.BindUFunction(UControlRigTransformWorkflowOptions::StaticClass()->GetDefaultObject(), TEXT("ProvideWorkflows"));
	WorkflowHandles.Add(WorkflowRegistry->RegisterProvider(nullptr, Provider));

	RigDependencyGraphPanelNodeFactory = MakeShareable(new FRigDependencyGraphPanelNodeFactory());
	FEdGraphUtilities::RegisterVisualNodeFactory(RigDependencyGraphPanelNodeFactory);

	auto RegisterSpaceChannel = [](UMovieSceneSection* Section, TSubclassOf<UMovieSceneScriptingChannel> ChannelType, TArray<UMovieSceneScriptingChannel*>& OutChannels) -> bool
		{
			if (ChannelType == UMovieSceneScriptingChannel::StaticClass() ||
				ChannelType == UMovieSceneScriptingSpaceChannel::StaticClass())
			{
				FMovieSceneChannelProxy& ChannelProxy = Section->GetChannelProxy();
				TWeakObjectPtr<UMovieSceneSequence> Sequence = Section->GetTypedOuter<UMovieSceneSequence>();
				GetScriptingChannelsForChannel<FMovieSceneControlRigSpaceChannel, UMovieSceneScriptingSpaceChannel>(ChannelProxy, Sequence, Section, OutChannels);
				return true;
			}
			return false;
		};
	auto RegisterConstraintChannel = [](UMovieSceneSection* Section, TSubclassOf<UMovieSceneScriptingChannel> ChannelType, TArray<UMovieSceneScriptingChannel*>& OutChannels)-> bool
		{
			if (ChannelType == UMovieSceneScriptingChannel::StaticClass() ||
				ChannelType == UMovieSceneScriptingConstraintChannel::StaticClass())
			{
				FMovieSceneChannelProxy& ChannelProxy = Section->GetChannelProxy();
				TWeakObjectPtr<UMovieSceneSequence> Sequence = Section->GetTypedOuter<UMovieSceneSequence>();
				GetScriptingChannelsForChannel<FMovieSceneConstraintChannel, UMovieSceneScriptingConstraintChannel>(ChannelProxy, Sequence, Section, OutChannels);
				return true;
			}
			return false;
		};

	SpaceCustomChannelGuid = UMovieSceneSectionExtensions::SetGetCustomChannelsFunction(RegisterSpaceChannel);
	ConstraintCustomChannelGuid = UMovieSceneSectionExtensions::SetGetCustomChannelsFunction(RegisterConstraintChannel);

	SequencerEditorLibraryToolsetRegistration.Emplace(UControlRigSequencerEditorLibrary::StaticClass());

	if (UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("ContentBrowser.AssetContextMenu"))
	{
		if (FToolMenuSection* Section = Menu->FindSection("CommonAssetActions"))
		{
			Section->AddDynamicEntry("CreateControlRigAsset", FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& InSection)
			{
				if (!CVarRigVMBlueprintIndependentAssets->GetBool())
				{
					return;
				}
				
				UContentBrowserAssetContextMenuContext* Context = InSection.FindContext<UContentBrowserAssetContextMenuContext>();
				if (Context)
				{
					TArray<FSoftObjectPath> SoftObjectPaths;
					for (const FAssetData& SelectedAssetData : Context->SelectedAssets)
					{
						if (SelectedAssetData.GetClass() == UControlRigBlueprint::StaticClass())
						{
							SoftObjectPaths.Add(SelectedAssetData.GetSoftObjectPath());
						}
					}

					if (SoftObjectPaths.IsEmpty())
					{
						// None of the selected assets are Control Rig Blueprints
						return;
					}

					
					InSection.AddMenuEntry("CreateAsset", LOCTEXT("CreateAsset", "Create Control Rig asset"), LOCTEXT("CreateAsset_ToolTip", "Create a Control Rig blueprint-independent asset from this blueprint"), FSlateIcon(FRigVMEditorStyle::Get().GetStyleSetName(), "RigVM", "RigVM.Unit"), FExecuteAction::CreateLambda([SoftObjectPaths]()
						{
							// Perform the load from within our lambda since this can be expensive, and should not be done speculatively
							for (const FSoftObjectPath& SoftObjectPath : SoftObjectPaths)
							{
								UObject* SelectedObject = SoftObjectPath.TryLoad();
								if (!SelectedObject)
								{
									continue;
								}

								if (UControlRigBlueprint* Blueprint = Cast<UControlRigBlueprint>(SelectedObject))
								{
									FControlRigAssetActions::CreateNewControlRigAsset(Blueprint);
								}
							}
						}));
				}
			}));
		}
	}

	UE::ControlRig::SimpleView::FSequencerSimpleViewExtension::Register();
}

void FControlRigEditorModule::ShutdownModule()
{
	UE::TweeningUtilsEditor::FTweenModelRegistry::Get().UnregisterModel(UE::ControlRigEditor::GetBlendToMirrorTweenModelId());

	UE::ControlRig::SimpleView::FSequencerSimpleViewExtension::Unregister();

	if (ICurveEditorModule* CurveEditorModule = FModuleManager::GetModulePtr<ICurveEditorModule>("CurveEditor"))
	{
		CurveEditorModule->UnregisterView(FControlRigSpaceChannelCurveModel::ViewID);
	}

	ShutdownModuleCommon();

	//UThumbnailManager::Get().UnregisterCustomRenderer(UControlRigBlueprint::StaticClass());
	//UActorFactorySkeletalMesh::UnregisterDelegatesForAssetClass(UControlRigBlueprint::StaticClass());

	FEditorModeRegistry::Get().UnregisterMode(FModularRigEditorEditMode::ModeName);
	FEditorModeRegistry::Get().UnregisterMode(FControlRigEditorEditMode::ModeName);
	FEditorModeRegistry::Get().UnregisterMode(FControlRigEditMode::ModeName);

	FEdGraphUtilities::UnregisterVisualPinFactory(EdGraphPanelPinFactory);
	FEdGraphUtilities::UnregisterVisualPinFactory(ControlRigAssetReferencePinFactory);

	ISequencerModule* SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>("Sequencer");
	if (SequencerModule)
	{
		SequencerModule->UnRegisterTrackEditor(ControlRigParameterTrackCreateEditorHandle);
		SequencerModule->UnregisterTrackModel(ControlRigParameterTrackModelHandle);
	}

	FAssetToolsModule* AssetToolsModule = FModuleManager::GetModulePtr<FAssetToolsModule>("AssetTools");
	if (AssetToolsModule)
	{
		for (TSharedRef<IAssetTypeActions> RegisteredAssetTypeAction : RegisteredAssetTypeActions)
		{
			AssetToolsModule->Get().UnregisterAssetTypeActions(RegisteredAssetTypeAction);
		}
	}

	FPropertyEditorModule* PropertyEditorModule = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor");
	if (PropertyEditorModule)
	{
		for (int32 Index = 0; Index < ClassesToUnregisterOnShutdown.Num(); ++Index)
		{
			PropertyEditorModule->UnregisterCustomClassLayout(ClassesToUnregisterOnShutdown[Index]);
		}

		for (int32 Index = 0; Index < PropertiesToUnregisterOnShutdown.Num(); ++Index)
		{
			PropertyEditorModule->UnregisterCustomPropertyTypeLayout(PropertiesToUnregisterOnShutdown[Index]);
		}
	}

	if (UObjectInitialized())
	{
		for(const int32 WorkflowHandle : WorkflowHandles)
		{
			if(URigVMUserWorkflowRegistry::StaticClass()->GetDefaultObject(false) != nullptr)
			{
				URigVMUserWorkflowRegistry::Get()->UnregisterProvider(WorkflowHandle);
			}
		}
	}
	WorkflowHandles.Reset();

	UnregisterPropertySectionMappings();

	if (RigDependencyGraphPanelNodeFactory.IsValid())
	{
		FEdGraphUtilities::UnregisterVisualNodeFactory(RigDependencyGraphPanelNodeFactory);
		RigDependencyGraphPanelNodeFactory.Reset();
	}
	UMovieSceneSectionExtensions::RemoveGetCustomChannelsFunction(SpaceCustomChannelGuid);
	UMovieSceneSectionExtensions::RemoveGetCustomChannelsFunction(ConstraintCustomChannelGuid);
	SequencerEditorLibraryToolsetRegistration.Reset();
}

void FControlRigEditorModule::UpgradeAssetToStorePromises(IControlRigEditorAssetInterface& InAsset)
{
	UE::ControlRigEditor::Promises::FRigPromiseUpgradeDerivation(InAsset).Compute();
}

UClass* FControlRigEditorModule::GetRigVMAssetClass() const
{
	if (CVarRigVMBlueprintIndependentAssets->GetBool())
	{
		return UControlRigRuntimeAsset::StaticClass();
	}
	return UControlRigBlueprint::StaticClass();
}

UClass* FControlRigEditorModule::GetRigVMEdGraphSchemaClass() const
{
	return UControlRigGraphSchema::StaticClass();
}

UScriptStruct* FControlRigEditorModule::GetRigVMExecuteContextStruct() const
{
	return FControlRigExecuteContext::StaticStruct();
}

TSharedRef<FPropertySection> FControlRigEditorModule::RegisterPropertySection(FPropertyEditorModule& PropertyModule, FName ClassName, FName SectionName, FText DisplayName)
{
	TSharedRef<FPropertySection> PropertySection = PropertyModule.FindOrCreateSection(ClassName, SectionName, DisplayName);
	RegisteredPropertySections.Add(ClassName, SectionName);

	return PropertySection;
}

void FControlRigEditorModule::UnregisterPropertySectionMappings()
{
	const FName PropertyEditorModuleName("PropertyEditor");
	FPropertyEditorModule* PropertyModule = FModuleManager::GetModulePtr<FPropertyEditorModule>(PropertyEditorModuleName);

	if (!PropertyModule)
	{
		return;
	}

	for (TMultiMap<FName, FName>::TIterator PropertySectionIterator = RegisteredPropertySections.CreateIterator(); PropertySectionIterator; ++PropertySectionIterator)
	{
		PropertyModule->RemoveSection(PropertySectionIterator->Key, PropertySectionIterator->Value);
		PropertySectionIterator.RemoveCurrent();
	}

	RegisteredPropertySections.Empty();
}

void FControlRigEditorModule::GetNodeContextMenuActions(TScriptInterface<IRigVMClientHost> RigVMClientHost,
                                                        const URigVMEdGraphNode* EdGraphNode, URigVMNode* ModelNode, UToolMenu* Menu) const
{
	FRigVMEditorModule::GetNodeContextMenuActions(RigVMClientHost, EdGraphNode, ModelNode, Menu);

	IControlRigEditorAssetInterface* ControlRigAsset = Cast<IControlRigEditorAssetInterface>(RigVMClientHost.GetObject());
	if(!ControlRigAsset)
	{
		return;
	}

	URigVMGraph* Model = RigVMClientHost->GetRigVMClient()->GetModel(EdGraphNode->GetGraph());
	URigVMController* Controller = RigVMClientHost->GetRigVMClient()->GetController(Model);

	const TWeakInterfacePtr<IControlRigEditorAssetInterface> WeakControlRigAsset(ControlRigAsset);
	const TWeakObjectPtr<URigVMController> WeakController(Controller);

	TArray<FName> SelectedNodeNames = Model->GetSelectNodes();
	SelectedNodeNames.AddUnique(ModelNode->GetFName());

	URigHierarchy* TemporaryHierarchy = NewObject<URigHierarchy>();
	TemporaryHierarchy->CopyHierarchy(ControlRigAsset->GetHierarchy());

	TArray<FRigElementKey> RigElementsToSelect;
	TMap<const URigVMPin*, FRigElementKey> PinToKey;

	for(const FName& SelectedNodeName : SelectedNodeNames)
	{
		if (URigVMNode* FoundNode = Model->FindNodeByName(SelectedNodeName))
		{
			TSharedPtr<FStructOnScope> StructOnScope;
			FRigVMStruct* StructMemory = nullptr;
			UScriptStruct* ScriptStruct = nullptr;
			if (URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(FoundNode))
			{
				ScriptStruct = UnitNode->GetScriptStruct();
				if(ScriptStruct)
				{
					StructOnScope = UnitNode->ConstructStructInstance(false);
					if(StructOnScope->GetStruct()->IsChildOf(FRigVMStruct::StaticStruct()))
					{
						StructMemory = (FRigVMStruct*)StructOnScope->GetStructMemory();
						StructMemory->Execute();
					}
				}
			}

			const TArray<URigVMPin*> AllPins = FoundNode->GetAllPinsRecursively();
			for (const URigVMPin* Pin : AllPins)
			{
				if (Pin->GetCPPType() == TEXT("FName"))
				{
					FRigElementKey Key;
					if (Pin->GetCustomWidgetName() == TEXT("BoneName"))
					{
						Key = FRigElementKey(*Pin->GetDefaultValue(), ERigElementType::Bone);
					}
					else if (Pin->GetCustomWidgetName() == TEXT("ControlName"))
					{
						Key = FRigElementKey(*Pin->GetDefaultValue(), ERigElementType::Control);
					}
					else if (Pin->GetCustomWidgetName() == TEXT("SpaceName"))
					{
						Key = FRigElementKey(*Pin->GetDefaultValue(), ERigElementType::Null);
					}
					else if (Pin->GetCustomWidgetName() == TEXT("CurveName"))
					{
						Key = FRigElementKey(*Pin->GetDefaultValue(), ERigElementType::Curve);
					}
					else
					{
						continue;
					}

					RigElementsToSelect.AddUnique(Key);
					PinToKey.Add(Pin, Key);
				}
				else if (Pin->GetCPPTypeObject() == FRigElementKey::StaticStruct() && !Pin->IsArray())
				{
					if (StructMemory == nullptr)
					{
						FString DefaultValue = Pin->GetDefaultValue();
						if (!DefaultValue.IsEmpty())
						{
							FRigElementKey Key;
							FRigElementKey::StaticStruct()->ImportText(*DefaultValue, &Key, nullptr, EPropertyPortFlags::PPF_None, nullptr, FRigElementKey::StaticStruct()->GetName(), true);
							if (Key.IsValid())
							{
								RigElementsToSelect.AddUnique(Key);
								if (URigVMPin* NamePin = Pin->FindSubPin(TEXT("Name")))
								{
									PinToKey.Add(NamePin, Key);
								}
							}
						}
					}
					else
					{
						check(ScriptStruct);

						TArray<FString> PropertyNames; 
						if(!URigVMPin::SplitPinPath(Pin->GetSegmentPath(true), PropertyNames))
						{
							PropertyNames.Add(Pin->GetName());
						}

						UScriptStruct* Struct = ScriptStruct;
						uint8* Memory = (uint8*)StructMemory; 

						while(!PropertyNames.IsEmpty())
						{
							FString PropertyName;
							PropertyNames.HeapPop(PropertyName);
							
							const FProperty* Property = ScriptStruct->FindPropertyByName(*PropertyName);
							if(Property == nullptr)
							{
								Memory = nullptr;
								break;
							}

							Memory = Property->ContainerPtrToValuePtr<uint8>(Memory);
							
							if(PropertyNames.IsEmpty())
							{
								continue;
							}
							
							if(const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
							{
								PropertyNames.HeapPop(PropertyName);

								int32 ArrayIndex = FCString::Atoi(*PropertyName);
								FScriptArrayHelper Helper(ArrayProperty, Memory);
								if(!Helper.IsValidIndex(ArrayIndex))
								{
									Memory = nullptr;
									break;
								}

								Memory = Helper.GetRawPtr(ArrayIndex);
								Property = ArrayProperty->Inner;
							}

							if(const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
							{
								Struct = StructProperty->Struct;
							}
						}

						if(Memory)
						{
							const FRigElementKey& Key = *(const FRigElementKey*)Memory;
							if (Key.IsValid())
							{
								RigElementsToSelect.AddUnique(Key);

								if (URigVMPin* NamePin = Pin->FindSubPin(TEXT("Name")))
								{
									PinToKey.Add(NamePin, Key);
								}
							}
						}
					}
				}
				else if (Pin->GetCPPTypeObject() == FRigElementKeyCollection::StaticStruct() && Pin->GetDirection() == ERigVMPinDirection::Output)
				{
					if (StructMemory == nullptr)
					{
						// not supported for now
					}
					else
					{
						check(ScriptStruct);
						if (const FProperty* Property = ScriptStruct->FindPropertyByName(Pin->GetFName()))
						{
							const FRigElementKeyCollection& Collection = *Property->ContainerPtrToValuePtr<FRigElementKeyCollection>(StructMemory);

							if (Collection.Num() > 0)
							{
								RigElementsToSelect.Reset();
								for (const FRigElementKey& Item : Collection)
								{
									RigElementsToSelect.AddUnique(Item);
								}
								break;
							}
						}
					}
				}
			}
		}
	}

	GetDirectManipulationMenuActions(RigVMClientHost.GetInterface(), ModelNode, nullptr, Menu);

	if (RigElementsToSelect.Num() > 0)
	{
		FToolMenuSection& Section = Menu->AddSection("RigVMEditorContextMenuHierarchy", LOCTEXT("HierarchyHeader", "Hierarchy"));
		Section.AddMenuEntry(
			"SelectRigElements",
			LOCTEXT("SelectRigElements", "Select Rig Elements"),
			LOCTEXT("SelectRigElements_Tooltip", "Selects the bone, controls or nulls associated with this node."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([WeakControlRigAsset, RigElementsToSelect]() {

				if(IControlRigEditorAssetInterface* ControlRigAsset = WeakControlRigAsset.Get())
				{
					ControlRigAsset->GetHierarchyController()->SetSelection(RigElementsToSelect);
				}

			})
		));
	}

	if (RigElementsToSelect.Num() > 0)
	{
		FToolMenuSection& Section = Menu->AddSection("RigVMEditorContextMenuHierarchy", LOCTEXT("ToolsHeader", "Tools"));
		Section.AddMenuEntry(
			"SearchAndReplaceNames",
			LOCTEXT("SearchAndReplaceNames", "Search & Replace / Mirror"),
			LOCTEXT("SearchAndReplaceNames_Tooltip", "Searches within all names and replaces with a different text."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([WeakControlRigAsset, WeakController, PinToKey]() {

				IControlRigEditorAssetInterface* ControlRigAsset = WeakControlRigAsset.Get();
				URigVMController* Controller = WeakController.Get();
				if(!ControlRigAsset || !Controller)
				{
					return;
				}

				FRigVMMirrorSettings Settings;
				TSharedPtr<FStructOnScope> StructToDisplay = MakeShareable(new FStructOnScope(FRigVMMirrorSettings::StaticStruct(), (uint8*)&Settings));
#if WITH_RIGVMLEGACYEDITOR
				TSharedRef<SKismetInspector> KismetInspector = SNew(SKismetInspector);
#else
				TSharedRef<SRigVMDetailsInspector> KismetInspector = SNew(SRigVMDetailsInspector);
#endif
				KismetInspector->ShowSingleStruct(StructToDisplay);

				TSharedRef<SCustomDialog> MirrorDialog = SNew(SCustomDialog)
					.Title(FText(LOCTEXT("ControlRigHierarchyMirror", "Mirror Graph")))
					.Content()
					[
						KismetInspector
					]
					.Buttons({
						SCustomDialog::FButton(LOCTEXT("OK", "OK")),
						SCustomDialog::FButton(LOCTEXT("Cancel", "Cancel"))
				});
				if (MirrorDialog->ShowModal() == 0)
				{
					Controller->OpenUndoBracket(TEXT("Mirroring Graph"));
					int32 ReplacedNames = 0;
					TArray<FString> UnchangedItems;

					for (const TPair<const URigVMPin*, FRigElementKey>& Pair : PinToKey)
					{
						const URigVMPin* Pin = Pair.Key;
						FRigElementKey Key = Pair.Value;

						if (Key.Name.IsNone())
						{
							continue;
						}

						FString OldNameStr = Key.Name.ToString();
						FString NewNameStr = OldNameStr.Replace(*Settings.SearchString, *Settings.ReplaceString, ESearchCase::CaseSensitive);
						if(NewNameStr != OldNameStr)
						{
							Key.Name = *NewNameStr;

							bool bIsValid = ControlRigAsset->GetHierarchy()->GetIndex(Key) != INDEX_NONE;

							if (!bIsValid)
							{
								for (ERigElementType ElementType = ERigElementType::First; ElementType <= ERigElementType::Last; ElementType = static_cast<ERigElementType>(static_cast<int32>(ElementType) + 1))
								{
									Key.Type = ElementType;
									if (ControlRigAsset->GetHierarchy()->GetIndex(Key) != INDEX_NONE)
									{
										bIsValid = true;
										break;
									}
								}
							}

							if(bIsValid)
							{
								if (Key.Type != Pair.Value.Type)
								{
									if (const URigVMPin* ParentPin = Pin->GetParentPin())
									{
										if (ParentPin->GetCPPTypeObject() == FRigElementKey::StaticStruct())
										{
											if (const URigVMPin* TypePin = ParentPin->FindSubPin(GET_MEMBER_NAME_STRING_CHECKED(FRigElementKey, Type)))
											{
												const FString TypeAsString = StaticEnum<ERigElementType>()->GetNameStringByValue(static_cast<int64>(Key.Type));
												Controller->SetPinDefaultValue(TypePin->GetPinPath(), TypeAsString, false, true, false, true);
											}
										}
									}
								}
								Controller->SetPinDefaultValue(Pin->GetPinPath(), NewNameStr, false, true, false, true);
								ReplacedNames++;
							}
							else
							{
								// save the names of the items that we skipped during this search & replace
								UnchangedItems.AddUnique(OldNameStr);
							} 
						}
					}

					if (UnchangedItems.Num() > 0)
					{
						FString ListOfUnchangedItems;
						for (int Index = 0; Index < UnchangedItems.Num(); Index++)
						{
							// construct the string "item1, item2, item3"
							ListOfUnchangedItems += UnchangedItems[Index];
							if (Index != UnchangedItems.Num() - 1)
							{
								ListOfUnchangedItems += TEXT(", ");
							}
						}
						
						// inform the user that some items were skipped due to invalid new names
						Controller->ReportAndNotifyError(FString::Printf(TEXT("Invalid Names after Search & Replace, action skipped for %s"), *ListOfUnchangedItems));
					}

					if (ReplacedNames > 0)
					{ 
						Controller->CloseUndoBracket();
					}
					else
					{
						Controller->CancelUndoBracket();
					}
				}
			})
		));
	}

	if (URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(EdGraphNode->GetModelNode()))
	{
		FToolMenuSection& SettingsSection = Menu->AddSection("RigVMEditorContextMenuSettings", LOCTEXT("SettingsHeader", "Settings"));
		SettingsSection.AddMenuEntry(
			"Save Default Expansion State",
			LOCTEXT("SaveDefaultExpansionState", "Save Default Expansion State"),
			LOCTEXT("SaveDefaultExpansionState_Tooltip", "Saves the expansion state of all pins of the node as the default."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([UnitNode]() {

#if WITH_EDITORONLY_DATA

				FScopedTransaction Transaction(LOCTEXT("RigUnitDefaultExpansionStateChanged", "Changed Rig Unit Default Expansion State"));
				UControlRigEditorSettings::Get()->Modify();

				FControlRigSettingsPerPinBool& ExpansionMap = UControlRigEditorSettings::Get()->RigUnitPinExpansion.FindOrAdd(UnitNode->GetScriptStruct()->GetName());
				ExpansionMap.Values.Empty();

				TArray<URigVMPin*> Pins = UnitNode->GetAllPinsRecursively();
				for (URigVMPin* Pin : Pins)
				{
					if (Pin->GetSubPins().Num() == 0)
					{
						continue;
					}

					FString PinPath = Pin->GetPinPath();
					FString NodeName, RemainingPath;
					URigVMPin::SplitPinPathAtStart(PinPath, NodeName, RemainingPath);
					ExpansionMap.Values.FindOrAdd(RemainingPath) = Pin->IsExpanded();
				}
#endif
			})
		));
	}
}

void FControlRigEditorModule::GetPinContextMenuActions(TScriptInterface<IRigVMClientHost> RigVMClientHost, const UEdGraphPin* EdGraphPin, URigVMPin* ModelPin, UToolMenu* Menu) const
{
	FRigVMEditorModule::GetPinContextMenuActions(RigVMClientHost, EdGraphPin, ModelPin, Menu);
	GetDirectManipulationMenuActions(RigVMClientHost.GetInterface(), ModelPin->GetNode(), ModelPin, Menu);
}

bool FControlRigEditorModule::AssetsPublicFunctionsAllowed(const FAssetData& InAssetData) const
{
	// Looking for public functions in cooked assets only happens in UEFN
	// Make sure we allow only ControlRig/ControlRigSpline/ControlRigModules functions
	// (to avoid adding actions for internal rigs public functions)
	const FString AssetClassPath = InAssetData.AssetClassPath.ToString();
	if (AssetClassPath.Contains(TEXT("ControlRigBlueprintGeneratedClass"))
		|| AssetClassPath.Contains(TEXT("RigVMBlueprintGeneratedClass")))
	{
		const FString PathString = InAssetData.PackagePath.ToString();
		if (!PathString.StartsWith(TEXT("/ControlRig/"))
			&& !PathString.StartsWith(TEXT("/ControlRigSpline/"))
			&& !PathString.StartsWith(TEXT("/ControlRigModules/")))
		{
			return false;
		}
	}
	
	return IControlRigEditorModule::AssetsPublicFunctionsAllowed(InAssetData);
}

UClass* FControlRigEditorModule::GetRigVMLegacyBlueprintClass() const
{
	return UControlRigBlueprint::StaticClass();
}

void FControlRigEditorModule::GetDirectManipulationMenuActions(IRigVMClientHost* RigVMClientHost, URigVMNode* InNode, URigVMPin* ModelPin, UToolMenu* Menu) const
{
    // Add direct manipulation context menu entries
	if(IControlRigEditorAssetInterface* ControlRigAsset = Cast<IControlRigEditorAssetInterface>(RigVMClientHost))
	{
		UControlRig* DebuggedRig = Cast<UControlRig>(ControlRigAsset->GetRigVMAssetInterface()->GetObjectBeingDebugged());
		if(DebuggedRig == nullptr)
		{
			return;
		}
		
		if(const URigVMUnitNode* UnitNode = Cast<URigVMUnitNode>(InNode))
		{
			if(!UnitNode->IsPartOfRuntime(DebuggedRig))
			{
				return;
			}
			
			const UScriptStruct* ScriptStruct = UnitNode->GetScriptStruct();
			if(ScriptStruct == nullptr)
			{
				return;
			}

			TSharedPtr<FStructOnScope> NodeInstance = UnitNode->ConstructStructInstance(false);
			if(!NodeInstance.IsValid() || !NodeInstance->IsValid())
			{
				return;
			}

			const FRigUnit* UnitInstance = UControlRig::GetRigUnitInstanceFromScope(NodeInstance);
			TArray<FRigDirectManipulationTarget> Targets;
			if(UnitInstance->GetDirectManipulationTargets(UnitNode, NodeInstance, DebuggedRig->GetHierarchy(), Targets, nullptr))
			{
				if(ModelPin)
				{
					Targets.RemoveAll([ModelPin, UnitNode, UnitInstance](const FRigDirectManipulationTarget& Target) -> bool
					{
						const TArray<const URigVMPin*> AffectedPins = UnitInstance->GetPinsForDirectManipulation(UnitNode, Target);
						return !AffectedPins.Contains(ModelPin);
					});
				}

				if(!Targets.IsEmpty())
				{
					FToolMenuSection& Section = Menu->AddSection("RigVMEditorContextMenuControlNode", LOCTEXT("ControlNodeDirectManipulation", "Direct Manipulation"));

					const TWeakInterfacePtr<IControlRigEditorAssetInterface> WeakControlRigAsset(ControlRigAsset);
					const TWeakObjectPtr<const URigVMUnitNode> WeakUnitNode(UnitNode);

					bool bHasPosition = false;
					bool bHasRotation = false;
					bool bHasScale = false;
					
					for(const FRigDirectManipulationTarget& Target : Targets)
					{
						auto IsSliced = [UnitNode]() -> bool
						{
							return UnitNode->IsWithinLoop();
						};
						
						auto HasNoUnconstrainedAffectedPin = [NodeInstance, UnitNode, Target]() -> bool
						{
							const FRigUnit* UnitInstance = UControlRig::GetRigUnitInstanceFromScope(NodeInstance);
							const TArray<const URigVMPin*> AffectedPins = UnitInstance->GetPinsForDirectManipulation(UnitNode, Target);

							int32 NumAffectedPinsWithRootLinks = 0;
							for(const URigVMPin* AffectedPin : AffectedPins)
							{
								if(!AffectedPin->GetRootPin()->GetSourceLinks().IsEmpty())
								{
									NumAffectedPinsWithRootLinks++;
								}
							}
							return NumAffectedPinsWithRootLinks == AffectedPins.Num();
						};

						FText Suffix;
						static const FText SuffixPosition = LOCTEXT("DirectManipulationPosition", " (W)"); 
						static const FText SuffixRotation = LOCTEXT("DirectManipulationRotation", " (E)"); 
						static const FText SuffixScale = LOCTEXT("DirectManipulationScale", " (R)"); 
						TSharedPtr< const FUICommandInfo > CommandInfo;
						if(!CommandInfo.IsValid() && !bHasPosition)
						{
							if(Target.ControlType == ERigControlType::EulerTransform || Target.ControlType == ERigControlType::Position)
							{
								CommandInfo = FControlRigEditorCommands::Get().RequestDirectManipulationPosition;
								Suffix = SuffixPosition;
								bHasPosition = true;
							}
						}
						if(!CommandInfo.IsValid() && !bHasRotation)
						{
							if(Target.ControlType == ERigControlType::EulerTransform || Target.ControlType == ERigControlType::Rotator)
							{
								CommandInfo = FControlRigEditorCommands::Get().RequestDirectManipulationRotation;
								Suffix = SuffixRotation;
								bHasRotation = true;
							}
						}
						if(!CommandInfo.IsValid() && !bHasScale)
						{
							if(Target.ControlType == ERigControlType::EulerTransform)
							{
								CommandInfo = FControlRigEditorCommands::Get().RequestDirectManipulationScale;
								Suffix = SuffixScale;
								bHasScale = true;
							}
						}

						const FText Label = FText::Format(LOCTEXT("ControlNodeLabelFormat", "Manipulate {0}{1}"), FText::FromString(Target.Name), Suffix);
						TAttribute<FText> ToolTipAttribute = TAttribute<FText>::CreateLambda([HasNoUnconstrainedAffectedPin, IsSliced, Target]() -> FText
						{
							if(HasNoUnconstrainedAffectedPin())
							{
								return FText::Format(LOCTEXT("ControlNodeLabelFormat_Tooltip_FullyConstrained", "The value of {0} cannot be manipulated, its pins have links fully constraining it."), FText::FromString(Target.Name));
							}
							if(IsSliced())
							{
								return FText::Format(LOCTEXT("ControlNodeLabelFormat_Tooltip_Sliced", "The value of {0} cannot be manipulated, the node is linked to a loop."), FText::FromString(Target.Name));
							}
							return FText::Format(LOCTEXT("ControlNodeLabelFormat_Tooltip", "Manipulate the value of {0} interactively"), FText::FromString(Target.Name));
						});

						FToolMenuEntry& MenuEntry = Section.AddMenuEntry(
							*Target.Name,
							Label,
							ToolTipAttribute,
							FSlateIcon(),
							FUIAction(FExecuteAction::CreateLambda([WeakControlRigAsset, WeakUnitNode, Target]() {

								IControlRigEditorAssetInterface* ControlRigAsset = WeakControlRigAsset.Get();
								const URigVMUnitNode* UnitNode = WeakUnitNode.Get();
								if(!ControlRigAsset || !UnitNode)
								{
									return;
								}

								// Mark this node as interactive so the compiler gives it its own literal
								// registers rather than sharing them with other nodes that have the same
								// default values. Only recompile if the node is not already in the set.
								FRigVMParserASTSettings& ASTSettings = ControlRigAsset->GetRigVMAssetInterface()->GetVMCompileSettings().ASTSettings;
								if(!ASTSettings.InteractiveNodes.Contains(FObjectKey(UnitNode)))
								{
									ASTSettings.InteractiveNodes.Add(FObjectKey(UnitNode));
									ControlRigAsset->GetRigVMAssetInterface()->RecompileVM();
								}

								// run the task after a bit so that the rig has the opportunity to run first
								ExecuteOnGameThread(UE_SOURCE_LOCATION, [WeakControlRigAsset, WeakUnitNode, Target]()
								{
									IControlRigEditorAssetInterface* ControlRigAsset = WeakControlRigAsset.Get();
									const URigVMUnitNode* UnitNode = WeakUnitNode.Get();
									if(ControlRigAsset && UnitNode)
									{
										ControlRigAsset->AddTransientControl(UnitNode, Target);
									}
								});
							}),
							FCanExecuteAction::CreateLambda([HasNoUnconstrainedAffectedPin, IsSliced]() -> bool
							{
								if(HasNoUnconstrainedAffectedPin() || IsSliced())
								{
									return false;
								}
								return true;
							})
						));
					}
				}
			}
		}
	}
}

namespace UE::ControlRigEditor::Private
{
	void BakeToControlRig(const FControlRigAssetStrongReference& InAssetReference, UAnimSequence* AnimSequence, USkeletalMesh* SkelMesh, USkeleton* InSkeleton);
}

TSharedRef< SWidget > FControlRigEditorModule::GenerateAnimationMenu(TWeakPtr<IAnimationEditor> InAnimationEditor)
{
	const bool bShouldCloseWindowAfterMenuSelection = true;
	FMenuBuilder MenuBuilder(bShouldCloseWindowAfterMenuSelection, nullptr);
	
	if(InAnimationEditor.IsValid())
	{
		TSharedRef<IAnimationEditor> AnimationEditor = InAnimationEditor.Pin().ToSharedRef();
		USkeleton* Skeleton = AnimationEditor->GetPersonaToolkit()->GetSkeleton();
		USkeletalMesh* SkeletalMesh = AnimationEditor->GetPersonaToolkit()->GetPreviewMesh();
		if (!SkeletalMesh) //if no preview mesh just get normal mesh
		{
			SkeletalMesh = AnimationEditor->GetPersonaToolkit()->GetMesh();
		}
		
		UAnimSequence* AnimSequence = Cast<UAnimSequence>(AnimationEditor->GetPersonaToolkit()->GetAnimationAsset());
		if (Skeleton && SkeletalMesh && AnimSequence)
		{
			FUIAction EditWithFKControlRig(
				FExecuteAction::CreateRaw(this, &FControlRigEditorModule::EditWithFKControlRig, AnimSequence, SkeletalMesh, Skeleton));

			FUIAction OpenIt(
				FExecuteAction::CreateStatic(&FControlRigEditorModule::OpenLevelSequence, AnimSequence),
				FCanExecuteAction::CreateLambda([AnimSequence]()
					{
						if (AnimSequence)
						{
							if (IInterface_AssetUserData* AnimAssetUserData = Cast< IInterface_AssetUserData >(AnimSequence))
							{
								UAnimSequenceLevelSequenceLink* AnimLevelLink = AnimAssetUserData->GetAssetUserData< UAnimSequenceLevelSequenceLink >();
								if (AnimLevelLink)
								{
									ULevelSequence* LevelSequence = AnimLevelLink->ResolveLevelSequence();
									if (LevelSequence)
									{
										return true;
									}
								}
							}
						}
						return false;
					}
				)

			);

			FUIAction UnLinkIt(
				FExecuteAction::CreateStatic(&FControlRigEditorModule::UnLinkLevelSequence, AnimSequence),
				FCanExecuteAction::CreateLambda([AnimSequence]()
					{
						if (AnimSequence)
						{
							if (IInterface_AssetUserData* AnimAssetUserData = Cast< IInterface_AssetUserData >(AnimSequence))
							{
								UAnimSequenceLevelSequenceLink* AnimLevelLink = AnimAssetUserData->GetAssetUserData< UAnimSequenceLevelSequenceLink >();
								if (AnimLevelLink)
								{
									ULevelSequence* LevelSequence = AnimLevelLink->ResolveLevelSequence();
									if (LevelSequence)
									{
										return true;
									}
								}
							}
						}
						return false;
					}
				)

			);

			FUIAction ModifyLinkSettingsAction(
				FExecuteAction::CreateStatic(&FControlRigEditorModule::ModifyLevelSequenceLinkSettings, AnimSequence),
				FCanExecuteAction::CreateLambda([AnimSequence]()
					{
						if (AnimSequence)
						{
							if (IInterface_AssetUserData* AnimAssetUserData = Cast< IInterface_AssetUserData >(AnimSequence))
							{
								UAnimSequenceLevelSequenceLink* AnimLevelLink = AnimAssetUserData->GetAssetUserData< UAnimSequenceLevelSequenceLink >();
								if (AnimLevelLink)
								{
									ULevelSequence* LevelSequence = AnimLevelLink->ResolveLevelSequence();
									if (LevelSequence)
									{
										return true;
									}
								}
							}
						}
						return false;
					}
				)
			);

			if (Skeleton)
			{
				MenuBuilder.BeginSection("Control Rig", LOCTEXT("ControlRig", "Control Rig"));
				{
					MenuBuilder.AddMenuEntry(LOCTEXT("EditWithFKControlRig", "Edit With FK Control Rig"),
						FText(), FSlateIcon(), EditWithFKControlRig, NAME_None, EUserInterfaceActionType::Button);

					MenuBuilder.AddSubMenu(
						LOCTEXT("BakeToControlRig", "Bake To Control Rig"), NSLOCTEXT("AnimationModeToolkit", "BakeToControlRigTooltip", "This Control Rig will Drive This Animation."),
						FNewMenuDelegate::CreateLambda([AnimSequence, SkeletalMesh, Skeleton](FMenuBuilder& InSubMenuBuilder)
							{
								UE::ControlRig::BuildBakeToControlRigPicker(InSubMenuBuilder, Skeleton,
									[AnimSequence, SkeletalMesh, Skeleton](const FControlRigAssetSoftReference& InReference)
									{
										UE::ControlRigEditor::Private::BakeToControlRig(InReference.LoadStrongReference(), AnimSequence, SkeletalMesh, Skeleton);
									});
							})
					);
				}
				MenuBuilder.EndSection();

			}

			MenuBuilder.AddMenuEntry(LOCTEXT("OpenLevelSequence", "Open Level Sequence"),
				FText(), FSlateIcon(), OpenIt, NAME_None, EUserInterfaceActionType::Button);

			MenuBuilder.AddMenuEntry(LOCTEXT("UnlinkLevelSequence", "Unlink Level Sequence"),
				FText(), FSlateIcon(), UnLinkIt, NAME_None, EUserInterfaceActionType::Button);

			MenuBuilder.AddMenuEntry(LOCTEXT("ModifyExistingLinkSettings", "Modify Existing Link Settings"),
				FText(), FSlateIcon(), ModifyLinkSettingsAction, NAME_None, EUserInterfaceActionType::Button);

		}
	}
	return MenuBuilder.MakeWidget();

}


void FControlRigEditorModule::ToggleIsDrivenByLevelSequence(UAnimSequence* AnimSequence) const
{

//todo what?
}

bool FControlRigEditorModule::IsDrivenByLevelSequence(UAnimSequence* AnimSequence) const
{
	if (AnimSequence->GetClass()->ImplementsInterface(UInterface_AssetUserData::StaticClass()))
	{
		if (IInterface_AssetUserData* AnimAssetUserData = Cast< IInterface_AssetUserData >(AnimSequence))
		{
			UAnimSequenceLevelSequenceLink* AnimLevelLink = AnimAssetUserData->GetAssetUserData< UAnimSequenceLevelSequenceLink >();
			return (AnimLevelLink != nullptr) ? true : false;
		}
	}
	return false;
}

void FControlRigEditorModule::EditWithFKControlRig(UAnimSequence* AnimSequence, USkeletalMesh* SkelMesh, USkeleton* InSkeleton)
{
	BakeToControlRig(FControlRigAssetStrongReference(UFKControlRig::StaticClass()), AnimSequence, SkelMesh, InSkeleton);
}

namespace UE::ControlRigEditor::Private
{

void LogBakeToControlRigError(const FString& InError)
{
	const FText Notification = FText::Format(
		NSLOCTEXT("ControlRigEditor", "BakeToControlRigError",
		"BakeToControlRig: invalid baking context: {0}. Aborting baking."), FText::FromString(InError));
	
	// output log notification
	UE_LOGF(LogControlRigEditor, Error, "%ls", *Notification.ToString());

	// editor notification
	FNotificationInfo Info(Notification);
	Info.Image = FAppStyle::GetBrush(TEXT("MessageLog.Error"));
	Info.ExpireDuration = 5.0f;

	FSlateNotificationManager::Get().AddNotification(Info);
}

void BakeToControlRig(const FControlRigAssetStrongReference& InAssetReference, UAnimSequence* AnimSequence, USkeletalMesh* SkelMesh, USkeleton* InSkeleton)
{
	if (!FSlateApplication::IsInitialized() || !InAssetReference.IsValid())
	{
		return;
	}
	
	FSlateApplication::Get().DismissAllMenus();

	UWorld* World = GCurrentLevelEditingViewportClient ? GCurrentLevelEditingViewportClient->GetWorld() : nullptr;

	{
		FLevelSequencePlaybackContext LevelSequencePlaybackContext(nullptr);
		const UObject* PlaybackContext = LevelSequencePlaybackContext.GetPlaybackContext();
		UWorld* WorldPlaybackContext = PlaybackContext ? PlaybackContext->GetWorld() : nullptr;
		if (!WorldPlaybackContext || WorldPlaybackContext->IsGameWorld() || World != WorldPlaybackContext)
		{
			const FString ContextError =
				!WorldPlaybackContext ? TEXT("null playback world") :
				WorldPlaybackContext->IsGameWorld() ? TEXT("cannot bake in a game world") :
				World ? TEXT("the playback context is different than the current editor world") : TEXT("null editor world");
			UE::ControlRigEditor::Private::LogBakeToControlRigError(ContextError);
			return;
		}
	}

	if (World)
	{
		FControlRigEditorModule::UnLinkLevelSequence(AnimSequence);

		FString SequenceName = FString::Printf(TEXT("Driving_%s"), *AnimSequence->GetName());
		FString PackagePath = AnimSequence->GetOutermost()->GetName();
		
		FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
		FString UniquePackageName;
		FString UniqueAssetName;
		AssetToolsModule.Get().CreateUniqueAssetName(PackagePath / SequenceName, TEXT(""), UniquePackageName, UniqueAssetName);

		UPackage* Package = CreatePackage(*UniquePackageName);
		ULevelSequence* LevelSequence = NewObject<ULevelSequence>(Package, *UniqueAssetName, RF_Public | RF_Standalone);
					
		FAssetRegistryModule::AssetCreated(LevelSequence);

		LevelSequence->Initialize(); //creates movie scene
		LevelSequence->MarkPackageDirty();
		UMovieScene* MovieScene = LevelSequence->GetMovieScene();

		FFrameRate TickResolution = MovieScene->GetTickResolution();
		float Duration = AnimSequence->GetPlayLength();
		MovieScene->SetPlaybackRange(0, (Duration * TickResolution).FloorToFrame().Value);
		FFrameRate SequenceFrameRate = AnimSequence->GetSamplingFrameRate();
		MovieScene->SetDisplayRate(SequenceFrameRate);


		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(LevelSequence);

		IAssetEditorInstance* AssetEditor = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(LevelSequence, false);
		ILevelSequenceEditorToolkit* LevelSequenceEditor = static_cast<ILevelSequenceEditorToolkit*>(AssetEditor);
		TWeakPtr<ISequencer> WeakSequencer = LevelSequenceEditor ? LevelSequenceEditor->GetSequencer() : nullptr;

		if (WeakSequencer.IsValid())
		{
			TSharedPtr<ISequencer> SequencerPtr = WeakSequencer.Pin();
			ASkeletalMeshActor* MeshActor = World->SpawnActor<ASkeletalMeshActor>(ASkeletalMeshActor::StaticClass(), FTransform::Identity);
			MeshActor->SetActorLabel(AnimSequence->GetName());

			FString StringName = MeshActor->GetActorLabel();
			FString AnimName = AnimSequence->GetName();
			StringName = StringName + FString(TEXT(" --> ")) + AnimName;
			MeshActor->SetActorLabel(StringName);
			if (SkelMesh)
			{
				MeshActor->GetSkeletalMeshComponent()->SetSkeletalMesh(SkelMesh);
			}
			MeshActor->RegisterAllComponents();
			TArray<TWeakObjectPtr<AActor> > ActorsToAdd;
			ActorsToAdd.Add(MeshActor);
			const TArray<FGuid> ActorTracks = SequencerPtr->AddActors(ActorsToAdd, false);

			FGuid ActorTrackGuid = ActorTracks.IsEmpty() ? FGuid() : ActorTracks[0];
			if (!ActorTrackGuid.IsValid())
			{
				World->EditorDestroyActor(MeshActor, true);
				return;
			}

			// By default, convert this to a spawnable and delete the existing actor. If for some reason, 
			// the spawnable couldn't be generated, use the existing actor as a possessable (this could 
			// eventually be an option)

			if (FMovieScenePossessable* Possessable = FSequencerUtilities::ConvertToCustomBinding(SequencerPtr.ToSharedRef(), ActorTrackGuid, UMovieSceneSpawnableActorBinding::StaticClass(), 0))
			{ 
				ActorTrackGuid = Possessable->GetGuid();

				UObject* SpawnedMesh = SequencerPtr->FindSpawnedObjectOrTemplate(ActorTrackGuid);

				if (SpawnedMesh)
				{
					GCurrentLevelEditingViewportClient->GetWorld()->EditorDestroyActor(MeshActor, true);
					MeshActor = Cast<ASkeletalMeshActor>(SpawnedMesh);
					if (MeshActor)
					{
						if (SkelMesh)
						{
							MeshActor->GetSkeletalMeshComponent()->SetSkeletalMesh(SkelMesh);
						}
						MeshActor->RegisterAllComponents();
					}
				}
			}

			if (!ensureMsgf(MeshActor, TEXT("BakeToControlRig: The skeletal mesh actor on which to bake the animations is null. Aborting baking.")))
			{
				return;
			}

			//Delete binding from default animating rig
			//if we have skel mesh component binding we can just delete that
			FGuid CompGuid = SequencerPtr->FindObjectId(*(MeshActor->GetSkeletalMeshComponent()), SequencerPtr->GetFocusedTemplateID());
			if (CompGuid.IsValid())
			{
				if (!MovieScene->RemovePossessable(CompGuid))
				{
					MovieScene->RemoveSpawnable(CompGuid);
				}
			}
			else //otherwise if not delete the track
			{
				if (UMovieSceneTrack* ExistingTrack = MovieScene->FindTrack<UMovieSceneControlRigParameterTrack>(ActorTrackGuid))
				{
					MovieScene->RemoveTrack(*ExistingTrack);
				}
			}

			UMovieSceneControlRigParameterTrack* Track = MovieScene->AddTrack<UMovieSceneControlRigParameterTrack>(ActorTrackGuid);
			if (Track)
			{
				USkeletalMeshComponent* SkelMeshComp = MeshActor->GetSkeletalMeshComponent();
				USkeletalMesh* SkeletalMesh = SkelMeshComp->GetSkeletalMeshAsset();

				FString ObjectName = InAssetReference.GetName();
				ObjectName.RemoveFromEnd(TEXT("_C"));

				UControlRig* ControlRig = InAssetReference.CreateInstance(Track, FName(*ObjectName), RF_Transactional);
				if (!ControlRig)
				{
					MovieScene->RemoveTrack(*Track);
					return;
				}
				ControlRig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());
				ControlRig->GetObjectBinding()->BindToObject(MeshActor);
				ControlRig->GetDataSourceRegistry()->RegisterDataSource(UControlRig::OwnerComponent, ControlRig->GetObjectBinding()->GetBoundObject());
				ControlRig->Initialize();
				ControlRig->Evaluate_AnyThread();

				SequencerPtr->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);

				Track->Modify();
				UMovieSceneSection* NewSection = Track->CreateControlRigSection(0, ControlRig, true);
				//mz todo need to have multiple rigs with same class
				Track->SetTrackName(FName(*ObjectName));
				Track->SetDisplayName(FText::FromString(ObjectName));
				UMovieSceneControlRigParameterSection* ParamSection = Cast<UMovieSceneControlRigParameterSection>(NewSection);
				FBakeToControlDelegate BakeCallback = FBakeToControlDelegate::CreateLambda([LevelSequence,
					AnimSequence, MovieScene, ControlRig, ParamSection,ActorTrackGuid, SkelMeshComp]
				(EControlRigReduceKeysType ReduceType, float KeyReduceTolerance, FFrameRate BakeFrameRate, bool bResetControls, FFrameNumber BakeInterval)
				{
					IAssetEditorInstance* AssetEditor = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(LevelSequence, false);
					ILevelSequenceEditorToolkit* LevelSequenceEditor = static_cast<ILevelSequenceEditorToolkit*>(AssetEditor);
					TWeakPtr<ISequencer> WeakSequencer = LevelSequenceEditor ? LevelSequenceEditor->GetSequencer() : nullptr;
					if (WeakSequencer.IsValid())
					{
						TSharedPtr<ISequencer> SequencerPtr = WeakSequencer.Pin();
						if (ParamSection)
						{
							FSmartReduceParams SmartReduce;
							SmartReduce.TolerancePercentage = KeyReduceTolerance;
							SmartReduce.SampleRate = BakeFrameRate;
							TOptional<TRange<FFrameNumber>> AnimFrameRamge; //use whole range there
							const bool bOntoSelectedControls = false;
							FControlRigParameterTrackEditor::LoadAnimationIntoSection(SequencerPtr, AnimSequence, SkelMeshComp, FFrameNumber(0),
								ReduceType, SmartReduce, BakeInterval, bResetControls, AnimFrameRamge, bOntoSelectedControls, ParamSection);
						}
						SequencerPtr->EmptySelection();
						SequencerPtr->SelectSection(ParamSection);
						SequencerPtr->ThrobSectionSelection();
						SequencerPtr->ObjectImplicitlyAdded(ControlRig);
						SequencerPtr->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
						FControlRigEditMode* ControlRigEditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
						if (!ControlRigEditMode)
						{
							GLevelEditorModeTools().ActivateMode(FControlRigEditMode::ModeName);
							ControlRigEditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
						}
						if (ControlRigEditMode)
						{
							ControlRigEditMode->AddControlRigObject(ControlRig, SequencerPtr);
						}

						//create soft links to each other
						if (IInterface_AssetUserData* AssetUserDataInterface = Cast< IInterface_AssetUserData >(LevelSequence))
						{
							ULevelSequenceAnimSequenceLink* LevelAnimLink = NewObject<ULevelSequenceAnimSequenceLink>(LevelSequence, NAME_None, RF_Public | RF_Transactional);
							FLevelSequenceAnimSequenceLinkItem LevelAnimLinkItem;
							LevelAnimLinkItem.SkelTrackGuid = ActorTrackGuid;
							LevelAnimLinkItem.PathToAnimSequence = FSoftObjectPath(AnimSequence);
							LevelAnimLinkItem.bSetRetargetSourceAsset = false;
							LevelAnimLinkItem.bExportMorphTargets = true;
							LevelAnimLinkItem.bExportAttributeCurves = true;
							LevelAnimLinkItem.Interpolation = EAnimInterpolationType::Linear;
							LevelAnimLinkItem.CurveInterpolation = ERichCurveInterpMode::RCIM_Linear;
							LevelAnimLinkItem.bExportMaterialCurves = true;
							LevelAnimLinkItem.bSkipCurvesWithZeroValue = true;
							LevelAnimLinkItem.bRemoveExcludedCurves = false;
							LevelAnimLinkItem.bExportTransforms = true;
							LevelAnimLinkItem.bRecordInWorldSpace = false;
							LevelAnimLinkItem.bEvaluateAllSkeletalMeshComponents = true;
							LevelAnimLink->AnimSequenceLinks.Add(LevelAnimLinkItem);
							AssetUserDataInterface->AddAssetUserData(LevelAnimLink);
						}
						if (IInterface_AssetUserData* AnimAssetUserData = Cast< IInterface_AssetUserData >(AnimSequence))
						{
							UAnimSequenceLevelSequenceLink* AnimLevelLink = AnimAssetUserData->GetAssetUserData< UAnimSequenceLevelSequenceLink >();
							if (!AnimLevelLink)
							{
								AnimLevelLink = NewObject<UAnimSequenceLevelSequenceLink>(AnimSequence, NAME_None, RF_Public | RF_Transactional);
								AnimAssetUserData->AddAssetUserData(AnimLevelLink);
							}
							AnimLevelLink->SetLevelSequence(LevelSequence);
							AnimLevelLink->SkelTrackGuid = ActorTrackGuid;
						}
					}
				});

				FOnWindowClosed BakeClosedCallback = FOnWindowClosed::CreateLambda([](const TSharedRef<SWindow>&) { });

				BakeToControlRigDialog::GetBakeParams(BakeCallback, BakeClosedCallback);
			}
		}
	}
}

}

void FControlRigEditorModule::BakeToControlRig(UClass* ControlRigClass, UAnimSequence* AnimSequence, USkeletalMesh* SkelMesh, USkeleton* InSkeleton)
{
	BakeToControlRig(FControlRigAssetStrongReference(ControlRigClass), AnimSequence, SkelMesh, InSkeleton);
}

void FControlRigEditorModule::BakeToControlRig(const FControlRigAssetStrongReference& InAssetReference, UAnimSequence* AnimSequence, USkeletalMesh* SkelMesh, USkeleton* InSkeleton)
{
	UE::ControlRigEditor::Private::BakeToControlRig(InAssetReference, AnimSequence, SkelMesh, InSkeleton);
}

void FControlRigEditorModule::UnLinkLevelSequence(UAnimSequence* AnimSequence)
{
	if (IInterface_AssetUserData* AnimAssetUserData = Cast< IInterface_AssetUserData >(AnimSequence))
	{
		UAnimSequenceLevelSequenceLink* AnimLevelLink = AnimAssetUserData->GetAssetUserData< UAnimSequenceLevelSequenceLink >();
		if (AnimLevelLink)
		{
			ULevelSequence* LevelSequence = AnimLevelLink->ResolveLevelSequence();
			if (LevelSequence)
			{
				if (IInterface_AssetUserData* LevelSequenceUserDataInterface = Cast< IInterface_AssetUserData >(LevelSequence))
				{

					ULevelSequenceAnimSequenceLink* LevelAnimLink = LevelSequenceUserDataInterface->GetAssetUserData< ULevelSequenceAnimSequenceLink >();
					if (LevelAnimLink)
					{
						for (int32 Index = 0; Index < LevelAnimLink->AnimSequenceLinks.Num(); ++Index)
						{
							FLevelSequenceAnimSequenceLinkItem& LevelAnimLinkItem = LevelAnimLink->AnimSequenceLinks[Index];
							if (LevelAnimLinkItem.ResolveAnimSequence() == AnimSequence)
							{
								LevelAnimLink->AnimSequenceLinks.RemoveAtSwap(Index);
							
								const FText NotificationText = FText::Format(LOCTEXT("UnlinkLevelSequenceSuccess", "{0} unlinked from "), FText::FromString(AnimSequence->GetName()));
								FNotificationInfo Info(NotificationText);
								Info.ExpireDuration = 5.f;
								Info.Hyperlink = FSimpleDelegate::CreateLambda([=]()
								{
									TArray<UObject*> Assets;
									Assets.Add(LevelSequence);
									GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAssets(Assets);
								});
								Info.HyperlinkText = FText::Format(LOCTEXT("OpenUnlinkedLevelSequenceLink", "{0}"), FText::FromString(LevelSequence->GetName()));
								FSlateNotificationManager::Get().AddNotification(Info)->SetCompletionState(SNotificationItem::CS_Success);
														
								break;
							}
						}
						if (LevelAnimLink->AnimSequenceLinks.Num() <= 0)
						{
							LevelSequenceUserDataInterface->RemoveUserDataOfClass(ULevelSequenceAnimSequenceLink::StaticClass());
						}
					}

				}
			}
			AnimAssetUserData->RemoveUserDataOfClass(UAnimSequenceLevelSequenceLink::StaticClass());
		}
	}
}

void FControlRigEditorModule::ModifyLevelSequenceLinkSettings(UAnimSequence* AnimSequence)
{
	if (IInterface_AssetUserData* AnimAssetUserData = Cast<IInterface_AssetUserData>(AnimSequence))
	{
		UAnimSequenceLevelSequenceLink* AnimLevelLink = AnimAssetUserData->GetAssetUserData<UAnimSequenceLevelSequenceLink>();
		if (!AnimLevelLink)
		{
			return;
		}
		ULevelSequence* LevelSequence = AnimLevelLink->ResolveLevelSequence();
		if (!LevelSequence)
		{
			return;
		}
		IInterface_AssetUserData* LSUserData = Cast<IInterface_AssetUserData>(LevelSequence);
		if (!LSUserData)
		{
			return;
		}
		ULevelSequenceAnimSequenceLink* LevelAnimLink = LSUserData->GetAssetUserData<ULevelSequenceAnimSequenceLink>();
		if (!LevelAnimLink)
		{
			return;
		}

		FLevelSequenceAnimSequenceLinkItem* FoundItem = nullptr;
		for (FLevelSequenceAnimSequenceLinkItem& Item : LevelAnimLink->AnimSequenceLinks)
		{
			if (Item.ResolveAnimSequence() == AnimSequence)
			{
				FoundItem = &Item;
				break;
			}
		}
		if (!FoundItem)
		{
			return;
		}

		TWeakObjectPtr<UAnimSequence> WeakAnimSeq = AnimSequence;
		TWeakObjectPtr<ULevelSequence> WeakLevelSeq = LevelSequence;
		TWeakObjectPtr<ULevelSequenceAnimSequenceLink> WeakLevelAnimLink = LevelAnimLink;

		FModifyLevelSequenceLinkDelegate Delegate;
		Delegate.BindLambda([WeakAnimSeq, WeakLevelSeq, WeakLevelAnimLink](const FLevelSequenceAnimSequenceLinkItem& EditedItem)
		{
			if (!WeakAnimSeq.IsValid() || !WeakLevelSeq.IsValid() || !WeakLevelAnimLink.IsValid())
			{
				return;
			}
			const FScopedTransaction Transaction(LOCTEXT("ModifyLevelSequenceLinkSettings", "Modify Level Sequence Link Settings"));
			WeakLevelSeq->Modify();
			for (FLevelSequenceAnimSequenceLinkItem& Item : WeakLevelAnimLink->AnimSequenceLinks)
			{
				if (Item.ResolveAnimSequence() == WeakAnimSeq.Get())
				{
					const FGuid SavedGuid = Item.SkelTrackGuid;
					const FSoftObjectPath SavedPath = Item.PathToAnimSequence;
					Item = EditedItem;
					Item.SkelTrackGuid = SavedGuid;
					Item.PathToAnimSequence = SavedPath;
					break;
				}
			}
			WeakLevelSeq->MarkPackageDirty();
		});

		FSlateApplication::Get().DismissAllMenus();
		ModifyLevelSequenceLinkDialog::ShowDialog(*FoundItem, MoveTemp(Delegate));
	}
}

void FControlRigEditorModule::OpenLevelSequence(UAnimSequence* AnimSequence)
{
	if (IInterface_AssetUserData* AnimAssetUserData = Cast< IInterface_AssetUserData >(AnimSequence))
	{
		UAnimSequenceLevelSequenceLink* AnimLevelLink = AnimAssetUserData->GetAssetUserData< UAnimSequenceLevelSequenceLink >();
		if (AnimLevelLink)
		{
			ULevelSequence* LevelSequence = AnimLevelLink->ResolveLevelSequence();
			if (LevelSequence)
			{
				GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(LevelSequence);
			}
		}
	}
}

void FControlRigEditorModule::AddControlRigExtenderToToolMenu(FName InToolMenuName)
{
	FToolMenuOwnerScoped OwnerScoped(this);

	UToolMenu* ToolMenu = UToolMenus::Get()->ExtendMenu(InToolMenuName);

	FToolUIAction UIAction;
	UIAction.IsActionVisibleDelegate.BindLambda([](const FToolMenuContext& Context) -> bool
	{
		if (const UAnimationToolMenuContext* MenuContext = Context.FindContext<UAnimationToolMenuContext>())
		{					
			if (const UAnimationAsset* AnimationAsset = MenuContext->AnimationEditor.Pin()->GetPersonaToolkit()->GetAnimationAsset())
			{
				return AnimationAsset->GetClass() == UAnimSequence::StaticClass();
			}
		}
		return false;
	});
	
	ToolMenu->AddMenuEntry("Sequencer",
		FToolMenuEntry::InitComboButton(
			"EditInSequencer",
			FToolUIActionChoice(UIAction),
			FNewToolMenuChoice(
				FNewToolMenuDelegate::CreateLambda([this](UToolMenu* InNewToolMenu)
				{
					if (UAnimationToolMenuContext* MenuContext = InNewToolMenu->FindContext<UAnimationToolMenuContext>())
					{
						InNewToolMenu->AddMenuEntry(
							"EditInSequencer", 
							FToolMenuEntry::InitWidget(
								"EditInSequencerMenu", 
								GenerateAnimationMenu(MenuContext->AnimationEditor),
								FText::GetEmpty(),
								true, false, true
							)
						);
					}
				})
			),
			LOCTEXT("EditInSequencer", "Edit in Sequencer"),
			LOCTEXT("EditInSequencer_Tooltip", "Edit this Anim Sequence In Sequencer."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Persona.EditInSequencer")
		)
	);
}

static void ExecuteOpenLevelSequence(const FToolMenuContext& InContext)
{
	if (const UContentBrowserAssetContextMenuContext* CBContext = InContext.FindContext<UContentBrowserAssetContextMenuContext>())
	{
		if (UAnimSequence* AnimSequence = CBContext->LoadFirstSelectedObject<UAnimSequence>())
        {
       		FControlRigEditorModule::OpenLevelSequence(AnimSequence);
        }
	}
}

static bool CanExecuteOpenLevelSequence(const FToolMenuContext& InContext)
{
	if (const UContentBrowserAssetContextMenuContext* CBContext = InContext.FindContext<UContentBrowserAssetContextMenuContext>())
	{
		if (CBContext->SelectedAssets.Num() != 1)
		{
			return false;
		}

		const FAssetData& SelectedAnimSequence = CBContext->SelectedAssets[0];

		FString PathToLevelSequence;
		if (SelectedAnimSequence.GetTagValue<FString>(GET_MEMBER_NAME_CHECKED(UAnimSequenceLevelSequenceLink, PathToLevelSequence), PathToLevelSequence))
		{
			if (!FSoftObjectPath(PathToLevelSequence).IsNull())
			{
				return true;
			}
		}
	}

	return false;
}

void FControlRigEditorModule::ExtendAnimSequenceMenu()
{
	UToolMenu* Menu = UE::ContentBrowser::ExtendToolMenu_AssetContextMenu(UAnimSequence::StaticClass());

	FToolMenuSection& Section = Menu->FindOrAddSection("GetAssetActions");
	Section.AddDynamicEntry(NAME_None, FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& InSection)
		{
			{
				const TAttribute<FText> Label = LOCTEXT("OpenLevelSequence", "Open Level Sequence");
				const TAttribute<FText> ToolTip =LOCTEXT("CreateControlRig_ToolTip", "Opens a Level Sequence if it is driving this Anim Sequence.");
				const FSlateIcon Icon = FSlateIcon(FAppStyle::GetAppStyleSetName(), "GenericCurveEditor.TabIcon");

				FToolUIAction UIAction;
				UIAction.ExecuteAction = FToolMenuExecuteAction::CreateStatic(&ExecuteOpenLevelSequence);
				UIAction.CanExecuteAction = FToolMenuCanExecuteAction::CreateStatic(&CanExecuteOpenLevelSequence);
				InSection.AddMenuEntry("OpenLevelSequence", Label, ToolTip, Icon, UIAction);
			}
		}));
}

TSharedRef<IControlRigEditor> FControlRigEditorModule::CreateControlRigEditor(const EToolkitMode::Type Mode, const TSharedPtr< IToolkitHost >& InitToolkitHost, class UControlRigBlueprint* InBlueprint)
{

#if WITH_RIGVMLEGACYEDITOR
	if(CVarRigVMUseNewEditor.GetValueOnAnyThread())
	{
		TSharedRef< FControlRigEditor > NewControlRigEditor(new FControlRigEditor());
		NewControlRigEditor->InitRigVMEditor(Mode, InitToolkitHost, InBlueprint);
		return NewControlRigEditor;
	}

	TSharedRef< FControlRigLegacyEditor > LegacyRigVMExampleEditor(new FControlRigLegacyEditor());
	LegacyRigVMExampleEditor->InitRigVMEditor(Mode, InitToolkitHost, InBlueprint);
	return LegacyRigVMExampleEditor;

#else
	
	TSharedRef< FControlRigEditor > NewControlRigEditor(new FControlRigEditor());
	NewControlRigEditor->InitRigVMEditor(Mode, InitToolkitHost, InBlueprint);
	return NewControlRigEditor;
#endif
	
}

TSharedRef<IControlRigEditor> FControlRigEditorModule::CreateControlRigEditor(const EToolkitMode::Type Mode, const TSharedPtr<IToolkitHost>& InitToolkitHost, UControlRigRuntimeAsset* InAsset)
{
	TSharedRef< FControlRigEditor > NewControlRigEditor(new FControlRigEditor());
	NewControlRigEditor->InitRigVMEditor(Mode, InitToolkitHost, InAsset->GetEditorOnlyData());
	return NewControlRigEditor;
}

FControlRigClassFilter::FControlRigClassFilter(bool bInCheckSkeleton, bool bInCheckAnimatable, bool bInCheckInversion, USkeleton* InSkeleton) :	bFilterAssetBySkeleton(bInCheckSkeleton),
                                                                                                                                              bFilterExposesAnimatableControls(bInCheckAnimatable),
                                                                                                                                              bFilterInversion(bInCheckInversion),
                                                                                                                                              Skeleton(InSkeleton),
                                                                                                                                              AssetRegistry(FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get())
{
}

bool FControlRigClassFilter::MatchesFilter(const FAssetData& AssetData)
{
	const bool bExposesAnimatableControls = AssetData.GetTagValueRef<bool>(TEXT("bExposesAnimatableControls"));
	if (bFilterExposesAnimatableControls == true && bExposesAnimatableControls == false)
	{
		return false;
	}
	if (bFilterInversion)
	{
		FAssetDataTagMapSharedView::FFindTagResult Tag = AssetData.TagsAndValues.FindTag(TEXT("SupportedEventNames"));
		bool bHasInversion = false;
		if (Tag.IsSet())
		{
			FString EventString = FRigUnit_InverseExecution::EventName.ToString();
			FString OldEventString = FString(TEXT("Inverse"));
			TArray<FString> SupportedEventNames;
			Tag.GetValue().ParseIntoArray(SupportedEventNames, TEXT(","), true);

			for (const FString& Name : SupportedEventNames)
			{
				if (Name.Contains(EventString) || Name.Contains(OldEventString))
				{
					bHasInversion = true;
					break;
				}
			}
		}

		if (bHasInversion == false)
		{
			return false;
		}
	}

	if (bFilterAssetBySkeleton)
	{
		FString SkeletonName;
		if (Skeleton)
		{
			SkeletonName = FAssetData(Skeleton).GetExportTextName();
		}
		FString PreviewSkeletalMesh = AssetData.GetTagValueRef<FString>(TEXT("PreviewSkeletalMesh"));
		if (PreviewSkeletalMesh.Len() > 0)
		{
			FAssetData SkelMeshData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(PreviewSkeletalMesh));
			FString PreviewSkeleton = SkelMeshData.GetTagValueRef<FString>(TEXT("Skeleton"));
			if (PreviewSkeleton == SkeletonName)
			{
				return true;
			}
			else if(Skeleton)
			{
				if (Skeleton->IsCompatibleForEditor(PreviewSkeleton))
				{
					return true;
				}
			}
		}
		FString PreviewSkeleton = AssetData.GetTagValueRef<FString>(TEXT("PreviewSkeleton"));
		if (PreviewSkeleton == SkeletonName)
		{
			return true;
		}
		else if (Skeleton)
		{
			if (Skeleton->IsCompatibleForEditor(PreviewSkeleton))
			{
				return true;
			}
		}
		FString SourceHierarchyImport = AssetData.GetTagValueRef<FString>(TEXT("SourceHierarchyImport"));
		if (SourceHierarchyImport == SkeletonName)
		{
			return true;
		}
		else if (Skeleton)
		{
			if (Skeleton->IsCompatibleForEditor(SourceHierarchyImport))
			{
				return true;
			}
		}
		FString SourceCurveImport = AssetData.GetTagValueRef<FString>(TEXT("SourceCurveImport"));
		if (SourceCurveImport == SkeletonName)
		{
			return true;
		}
		else if (Skeleton)
		{
			if (Skeleton->IsCompatibleForEditor(SourceCurveImport))
			{
				return true;
			}
		}
		return false;
	}
	return true;
}

bool FControlRigClassFilter::IsClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const UClass* InClass, TSharedRef< FClassViewerFilterFuncs > InFilterFuncs) 
{
	if(InClass)
	{
		const bool bChildOfObjectClass = InClass->IsChildOf(UControlRig::StaticClass());
		const bool bMatchesFlags = !InClass->HasAnyClassFlags(CLASS_Hidden | CLASS_HideDropDown | CLASS_Deprecated | CLASS_Abstract);
		const bool bNotNative = !InClass->IsNative();

		// Allow any class contained in the extra picker common classes array
		if (InInitOptions.ExtraPickerCommonClasses.Contains(InClass))
		{
			return true;
		}
			
		if (bChildOfObjectClass && bMatchesFlags && bNotNative)
		{
			const FAssetData AssetData(InClass);
			return MatchesFilter(AssetData);
		}
	}
	return false;
}

bool FControlRigClassFilter::IsUnloadedClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const TSharedRef< const IUnloadedBlueprintData > InUnloadedClassData, TSharedRef< FClassViewerFilterFuncs > InFilterFuncs)
{
	const bool bChildOfObjectClass = InUnloadedClassData->IsChildOf(UControlRig::StaticClass());
	const bool bMatchesFlags = !InUnloadedClassData->HasAnyClassFlags(CLASS_Hidden | CLASS_HideDropDown | CLASS_Deprecated | CLASS_Abstract);
	if (bChildOfObjectClass && bMatchesFlags)
	{
		const FString GeneratedClassPathString = InUnloadedClassData->GetClassPathName().ToString();
		const FString BlueprintPath = GeneratedClassPathString.LeftChop(2); // Chop off _C
		const FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(BlueprintPath));
		return MatchesFilter(AssetData);

	}
	return false;
}

IMPLEMENT_MODULE(FControlRigEditorModule, ControlRigEditor)

#undef LOCTEXT_NAMESPACE
