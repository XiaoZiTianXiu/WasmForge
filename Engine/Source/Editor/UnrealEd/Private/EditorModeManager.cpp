// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorModeManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Selection.h"
#include "Misc/MessageDialog.h"
#include "Editor/EditorPerProjectUserSettings.h"
#include "Misc/ConfigCacheIni.h"
#include "GameFramework/WorldSettings.h"
#include "LevelEditorViewport.h"
#include "EditorModeRegistry.h"
#include "EditorModes.h"
#include "EditorSupportDelegates.h"
#include "EdMode.h"
#include "Rendering/PositionVertexBuffer.h"
#include "SceneView.h"
#include "StaticMeshResources.h"
#include "Toolkits/IToolkitHost.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Editor/EditorEngine.h"
#include "Editor/UnrealEdEngine.h"
#include "Framework/Commands/UICommandList.h"
#include "Toolkits/BaseToolkit.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Subsystems/BrushEditingSubsystem.h"
#include "Tools/DefaultEdMode.h"
#include "Tools/UEdMode.h"
#include "InputRouter.h"
#include "Tools/EdModeInteractiveToolsContext.h"
#include "Tools/LegacyEdModeInterfaces.h"
#include "CanvasTypes.h"
#include "CanvasItem.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "Tools/AssetEditorContextObject.h"
#include "ContextObjectStore.h"
#include "EditorInteractiveGizmoManager.h"
#include "GizmoEdModeInterface.h"
#include "UObject/GCObjectScopeGuard.h"
#include "Settings/LevelEditorViewportSettings.h"
#include "Subsystems/EditorElementSubsystem.h"

#include "Elements/Interfaces/TypedElementWorldInterface.h"
#include "TextureResource.h"
#include "EditorGizmos/EditorGizmoStateTarget.h"
#include "EditorGizmos/EditorTransformGizmoUtil.h"
#include "EditorGizmos/GizmoRotationUtil.h"
#include "Toolkits/ToolkitManager.h"

#include "BaseGizmos/TransformGizmoUtil.h"
#include "DataStorage/Features.h"
#include "Elements/Columns/TypedElementCompatibilityColumns.h"
#include "Elements/Interfaces/TypedElementDataStorageCompatibilityInterface.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "ToolGroup.h"
#include "ToolGroupManager.h"
#include "VisualizerTool.h"
#include "InteractiveToolQueryInterfaces.h"
#include "Overlay/SDraggableBoxOverlay.h"
#include "ModelessToolsStyle.h"
#include "Widgets/SModelessToolPalette.h"
#include "Widgets/Images/SImage.h"
#include "ModelessToolPaletteContextObject.h"
#include "Widgets/SModelessToolQuickSettings.h"
#include "Widgets/SModelessToolPropertiesPanel.h"
#include "Widgets/ModelessToolCompletionButtons.h"
#include "Tools/PropertySetTedsTypes.h"
#include "Tools/PropertySetViews.h"
#include "SPrimaryButton.h"
#include "Widgets/Input/SButton.h"
#include "Styling/AppStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"

/*------------------------------------------------------------------------------
	FEditorModeTools.

	The master class that handles tracking of the current mode.
------------------------------------------------------------------------------*/

namespace
{
TAutoConsoleVariable<int32> CVarEnableITFCursorOverrideSupport(
	TEXT("Editor.EnableITFCursorOverrideSupport"),
	0,
	TEXT("Enable support for the EditorModeManager to query the InteractiveToolsContext for tool customized cursor overrides."));

TAutoConsoleVariable<bool> CVarEnableModelessTools(
	TEXT("Editor.EnableModelessTools"),
	false,
	TEXT("Enable the new modeless tools framework."),
	ECVF_ReadOnly);

TAutoConsoleVariable<bool> CVarEnableITFVisualizer(
	TEXT("Editor.EnableITFVisualizer"),
	false,
	TEXT("Enable the new ITF visualizer framework."),
	ECVF_ReadOnly);

/**
 * Register (or look up) the bare TEDS table used for modeless tool property-set
 * rows. The table carries no columns up front; OnToolStarted populates each
 * row via UE::ModelessTools::PopulatePropertySetRow, which writes
 * FTypedElementUObjectColumn, FQuickSettingsPropertyListColumn,
 * FPropertyOverrideMapColumn, and FPropertySetObjectTag synchronously.
 */
UE::Editor::DataStorage::TableHandle GetOrRegisterModelessPropertySetTable(
	UE::Editor::DataStorage::ICoreProvider& Storage)
{
	using namespace UE::Editor::DataStorage;
	static TableHandle Cached = InvalidTableHandle;
	if (Cached == InvalidTableHandle)
	{
		Cached = Storage.RegisterTable(
			TConstArrayView<const UScriptStruct*>(),
			FName(TEXT("Editor_ModelessToolPropertySetTable")));
	}
	return Cached;
}
}

FEditorModeTools::FEditorModeTools()
	: PivotShown(false)
	, Snapping(false)
	, SnappedActor(false)
	, CachedLocation(ForceInitToZero)
	, PivotLocation(ForceInitToZero)
	, SnappedLocation(ForceInitToZero)
	, GridBase(ForceInitToZero)
	, TranslateRotateXAxisAngle(0.0f)
	, TranslateRotate2DAngle(0.0f)
	, DefaultModeIDs({ FAssetEdModes::EM_AssetDefault })
	, WidgetMode(UE::Widget::WM_None)
	, OverrideWidgetMode(UE::Widget::WM_None)
	, bShowWidget(true)
	, bHideViewportUI(false)
	, bSelectionHasSceneComponent(false)
	, WidgetScale(1.0f)
	, CoordSystem(COORD_World)
	, bIsTracking(false)
{
	InteractiveToolsContext = NewObject<UModeManagerInteractiveToolsContext>(GetTransientPackage(), UModeManagerInteractiveToolsContext::StaticClass(), NAME_None, RF_Transient);
	InteractiveToolsContext->InitializeContextWithEditorModeManager(this);
	InteractiveToolsContext->Activate();

	if (CVarEnableModelessTools.GetValueOnAnyThread())
	{
		InitializeModelessToolsContext();
	}

	if (CVarEnableITFVisualizer.GetValueOnAnyThread())
	{
		InitializeVisualizer();
	}

	// Load the last used settings
	LoadConfig();

	if( GEditor )
	{
		// Register our callback for undo/redo
		GEditor->RegisterForUndo(this);

		// This binding ensures the mode is destroyed if the type is unregistered outside of normal shutdown process
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OnEditorModeUnregistered().AddRaw(this, &FEditorModeTools::OnModeUnregistered);
		GEditor->OnViewportClientListChanged().AddRaw(this, &FEditorModeTools::OnViewportListChanged);
	}

	UE::EditorTransformGizmoUtil::RegisterTransformGizmoContextObject(this);

	FWorldDelegates::OnWorldCleanup.AddRaw(this, &FEditorModeTools::OnWorldCleanup);
}

FEditorModeTools::~FEditorModeTools()
{
	SetDefaultMode( FAssetEdModes::EM_AssetDefault );
	DeactivateAllModes();

	RemoveAllDelegateHandlers();

	ExitAllModesPendingDeactivate();
	RecycledScriptableModes.Empty();

	// We may be destroyed after the UObject system has already shutdown,
	// which would mean that this instances will be garbage
	if (UObjectInitialized())
	{
		/**
		 * Tear down child ITCs before the parent. The child contexts hold raw
		 * back-pointers to this FEditorModeTools (set in OnChildEdModeActivated);
		 * leaving them alive past our destruction left observers (TEDS rows in
		 * particular) holding a still-IsValid UObject whose internals reference
		 * freed memory, crashing later consumers on virtual dispatch.
		 */
		DeinitializeModelessToolsContext();
		DeinitializeVisualizer();

		UE::EditorTransformGizmoUtil::UnregisterTransformGizmoContextObject(this);
		InteractiveToolsContext->Deactivate();
		InteractiveToolsContext->ShutdownContext();
		InteractiveToolsContext = nullptr;
		WeakGizmoStateTarget = nullptr;
		WeakGizmoContext = nullptr;
	}
}

void FEditorModeTools::LoadConfig(void)
{
	GConfig->GetBool(TEXT("FEditorModeTools"),TEXT("ShowWidget"),bShowWidget,
		GEditorPerProjectIni);

	static constexpr bool bGetRawValue = true;
	int32 CoordSystemAsInt = (int32)GetCoordSystem(bGetRawValue);
	GConfig->GetInt(TEXT("FEditorModeTools"),TEXT("CoordSystem"), CoordSystemAsInt,
		GEditorPerProjectIni);

	const ECoordSystem CoordinateSystem = static_cast<ECoordSystem>(CoordSystemAsInt);
	if (CoordinateSystem == COORD_Parent || CoordinateSystem == COORD_Explicit)
	{
		// parent mode is only supported with new trs gizmos for now
		if (!(bViewportITF && UEditorInteractiveGizmoManager::UsesNewTRSGizmos()))
		{
			CoordSystemAsInt = static_cast<int32>(COORD_Local);
		}
	}
	
	SetCoordSystem((ECoordSystem)CoordSystemAsInt);

	LoadWidgetSettings();
}

void FEditorModeTools::SaveConfig(void)
{
	GConfig->SetBool(TEXT("FEditorModeTools"), TEXT("ShowWidget"), bShowWidget, GEditorPerProjectIni);

	static constexpr bool bGetRawValue = true;
	GConfig->SetInt(TEXT("FEditorModeTools"), TEXT("CoordSystem"), (int32)GetCoordSystem(bGetRawValue), GEditorPerProjectIni);

	SaveWidgetSettings();
}

TSharedPtr<class IToolkitHost> FEditorModeTools::GetToolkitHost() const
{
	TSharedPtr<class IToolkitHost> Result = ToolkitHost.Pin();
	check(ToolkitHost.IsValid());
	return Result;
}

bool FEditorModeTools::HasToolkitHost() const
{
	return ToolkitHost.Pin().IsValid();
}

void FEditorModeTools::SetToolkitHost(TSharedRef<class IToolkitHost> InHost)
{
	checkf(!ToolkitHost.IsValid(), TEXT("SetToolkitHost can only be called once"));
	ToolkitHost = InHost;

	// Remove the existing context, if it exists
	InteractiveToolsContext->ContextObjectStore->RemoveContextObjectsOfType<UAssetEditorContextObject>();

	if (HasToolkitHost())
	{
		IToolkitHost* Host = GetToolkitHost().Get();
		UAssetEditorContextObject* AssetEditorContextObject = NewObject<UAssetEditorContextObject>(InteractiveToolsContext->ToolManager);
		AssetEditorContextObject->SetToolkitHost(Host);
		InteractiveToolsContext->ContextObjectStore->AddContextObject(AssetEditorContextObject);

		if (CVarEnableModelessTools.GetValueOnAnyThread())
		{
			Host->OnActiveViewportChanged().AddRaw(this, &FEditorModeTools::OnActiveViewportChanged);
		}
	}
}

USelection* FEditorModeTools::GetSelectedActors() const
{
	return GEditor->GetSelectedActors();
}

USelection* FEditorModeTools::GetSelectedObjects() const
{
	return GEditor->GetSelectedObjects();
}

USelection* FEditorModeTools::GetSelectedComponents() const
{
	return GEditor->GetSelectedComponents();
}

UTypedElementSelectionSet* FEditorModeTools::GetEditorSelectionSet() const
{
	if (USelection* SelectedActorsSet = GetSelectedActors())
	{
		return SelectedActorsSet->GetElementSelectionSet();
	}
	return nullptr;
}

void FEditorModeTools::StoreSelection(FName SelectionStoreKey, bool bClearSelection)
{
	if (UTypedElementSelectionSet* SelectionSet = GetEditorSelectionSet())
	{
		StoredSelectionSets.Emplace(SelectionStoreKey, SelectionSet->GetCurrentSelectionState());

		if (bClearSelection)
		{
			SelectionSet->ClearSelection(FTypedElementSelectionOptions().SetAllowHidden(true));
		}
	}
}

void FEditorModeTools::RestoreSelection(FName SelectionStoreKey)
{
	if (UTypedElementSelectionSet* SelectionSet = GetEditorSelectionSet())
	{
		if (FTypedElementSelectionSetState* StoredState = StoredSelectionSets.Find(SelectionStoreKey))
		{
			SelectionSet->RestoreSelectionState(*StoredState);
		}
	}
}

UWorld* FEditorModeTools::GetWorld() const
{
	// When in 'Simulate' mode, the editor mode tools will actually interact with the PIE world
	if( GEditor->bIsSimulatingInEditor && GEditor->GetPIEWorldContext() )
	{
		return GEditor->GetPIEWorldContext()->World();
	}
	else
	{
		return GEditor->GetEditorWorldContext().World();
	}
}

FEditorViewportClient* FEditorModeTools::GetHoveredViewportClient() const
{
	// Note: as per the comment in MouseLeave, this currently acts as LastHoveredViewportClient.
	return HoveredViewportClient;
}

FEditorViewportClient* FEditorModeTools::GetFocusedViewportClient() const
{
	// Note: as per the comment in LostFocus, this actually currently acts as LastFocusedViewportClient.
	return FocusedViewportClient;
}

bool FEditorModeTools::SelectionHasSceneComponent() const
{
	return bSelectionHasSceneComponent;
}

void FEditorModeTools::SetSelectionHasSceneComponent(bool bHasSceneComponent)
{
	bSelectionHasSceneComponent = bHasSceneComponent;
}

bool FEditorModeTools::IsEditingDisallowed(AActor* InActor) const
{
	for (const UEdMode* Mode : ActiveScriptableModes)
	{
		if (Mode->IsEditingDisallowed(InActor))
		{
			return true;
		}
	}
	return false;
}

bool FEditorModeTools::IsSelectionAllowed(AActor* InActor, const bool bInSelected) const
{
	bool bSelectionAllowed = (ActiveScriptableModes.Num() == 0);

	for (const UEdMode* Mode : ActiveScriptableModes)
	{
		// Exclusive ability for a mode to disable selection
		if (Mode->IsSelectionDisallowed(InActor, bInSelected))
		{
			return false;
		}
				
		bSelectionAllowed |= Mode->IsSelectionAllowed(InActor, bInSelected);		
	}

	return bSelectionAllowed;
}

bool FEditorModeTools::IsSelectionHandled(AActor* InActor, const bool bInSelected) const
{
	bool bSelectionHandled = false;
	ForEachEdMode([&bSelectionHandled, bInSelected, InActor](UEdMode* Mode)
		{
			bSelectionHandled |= Mode->Select(InActor, bInSelected);
			return true;
		});

	return bSelectionHandled;
}

bool FEditorModeTools::ProcessEditDuplicate()
{
	bool bHandled = false;
	ForEachEdMode([&bHandled](UEdMode* Mode)
		{
			bHandled |= Mode->ProcessEditDuplicate();
			return true;
		});

	return bHandled;
}

bool FEditorModeTools::ProcessEditDelete()
{
	bool bHandled = InteractiveToolsContext->ProcessEditDelete();

	ForEachEdMode([&bHandled](UEdMode* Mode)
		{
			bHandled |= Mode->ProcessEditDelete();
			return true;
		});

	return bHandled;
}

bool FEditorModeTools::ProcessEditCut()
{
	bool bHandled = false;
	ForEachEdMode([&bHandled](UEdMode* Mode)
		{
			bHandled = Mode->ProcessEditCut();
			return !bHandled;
		});

	return bHandled;
}

bool FEditorModeTools::ProcessEditCopy()
{
	bool bHandled = false;
	ForEachEdMode([&bHandled](UEdMode* Mode)
		{
			bHandled = Mode->ProcessEditCopy();
			return !bHandled;
		});

	return bHandled;
}

bool FEditorModeTools::ProcessEditPaste()
{
	bool bHandled = false;
	ForEachEdMode([&bHandled](UEdMode* Mode)
		{
			bHandled = Mode->ProcessEditPaste();
			return !bHandled;
		});

	return bHandled;
}

EEditAction::Type FEditorModeTools::GetActionEditDuplicate()
{
	EEditAction::Type ReturnedAction = EEditAction::Skip;
	ForEachEdMode([&ReturnedAction](UEdMode* Mode)
		{
			const EEditAction::Type EditAction = Mode->GetActionEditDuplicate();
			if (EditAction == EEditAction::Process || EditAction == EEditAction::Halt)
			{
				ReturnedAction = EditAction;
				return false;
			}

			return true;
		});

	return ReturnedAction;
}

EEditAction::Type FEditorModeTools::GetActionDragDuplicate()
{
	EEditAction::Type ReturnedAction = EEditAction::Skip;
	ForEachEdMode([&ReturnedAction](UEdMode* Mode)
		{
			const EEditAction::Type EditAction = Mode->GetActionDragDuplicate();
			if (EditAction == EEditAction::Process || EditAction == EEditAction::Halt)
			{
				ReturnedAction = EditAction;
				return false;
			}

			return true;
		});

	return ReturnedAction;
}

EEditAction::Type FEditorModeTools::GetActionEditDelete()
{
	EEditAction::Type ReturnedAction = EEditAction::Skip;
	ForEachEdMode([&ReturnedAction](UEdMode* Mode)
	{
		const EEditAction::Type EditAction = Mode->GetActionEditDelete();
		if (EditAction == EEditAction::Process || EditAction == EEditAction::Halt)
		{
			ReturnedAction = EditAction;
			return false;
		}

		return true;
	});

	return ReturnedAction;
}

EEditAction::Type FEditorModeTools::GetActionEditCut()
{
	EEditAction::Type ReturnedAction = EEditAction::Skip;
	ForEachEdMode([&ReturnedAction](UEdMode* Mode)
		{
			const EEditAction::Type EditAction = Mode->GetActionEditCut();
			if (EditAction == EEditAction::Process || EditAction == EEditAction::Halt)
			{
				ReturnedAction = EditAction;
				return false;
			}

			return true;
		});

	return ReturnedAction;
}

EEditAction::Type FEditorModeTools::GetActionEditCopy()
{
	EEditAction::Type ReturnedAction = EEditAction::Skip;
	ForEachEdMode([&ReturnedAction](UEdMode* Mode)
		{
			const EEditAction::Type EditAction = Mode->GetActionEditCopy();
			if (EditAction == EEditAction::Process || EditAction == EEditAction::Halt)
			{
				ReturnedAction = EditAction;
				return false;
			}

			return true;
		});

	return ReturnedAction;
}

EEditAction::Type FEditorModeTools::GetActionEditPaste()
{
	EEditAction::Type ReturnedAction = EEditAction::Skip;
	ForEachEdMode([&ReturnedAction](UEdMode* Mode)
		{
			const EEditAction::Type EditAction = Mode->GetActionEditPaste();
			if (EditAction == EEditAction::Process || EditAction == EEditAction::Halt)
			{
				ReturnedAction = EditAction;
				return false;
			}

			return true;
		});

	return ReturnedAction;
}

void FEditorModeTools::DeactivateOtherVisibleModes(FEditorModeID InMode)
{
	ForEachEdMode([this, InMode](UEdMode* Mode)
		{
			if (Mode->GetID() != InMode && Mode->GetModeInfo().IsVisible())
			{
				DeactivateMode(Mode->GetID());
			}
			return true;
		});
}

bool FEditorModeTools::IsSnapRotationEnabled() const
{
	bool bRetVal = false;
	ForEachEdMode([&bRetVal](UEdMode* Mode)
		{
			bRetVal = Mode->IsSnapRotationEnabled();
			return !bRetVal;
		});

	return bRetVal;
}

bool FEditorModeTools::SnapRotatorToGridOverride(FRotator& InRotation) const
{
	bool bRetVal = false;
	ForEachEdMode([&bRetVal, &InRotation](UEdMode* Mode)
		{
			bRetVal = Mode->SnapRotatorToGridOverride(InRotation);
			return !bRetVal;
		});

	return bRetVal;
}

void FEditorModeTools::ActorsDuplicatedNotify(TArray<AActor*>& InPreDuplicateSelection, TArray<AActor*>& InPostDuplicateSelection, const bool bOffsetLocations)
{
	ForEachEdMode([&InPreDuplicateSelection, &InPostDuplicateSelection, bOffsetLocations](UEdMode* Mode)
	{
		// Tell the tools about the duplication
		Mode->ActorsDuplicatedNotify(InPreDuplicateSelection, InPostDuplicateSelection, bOffsetLocations);
		return true;
	});
}

void FEditorModeTools::ActorMoveNotify()
{
	ForEachEdMode([](UEdMode* Mode)
	{
		// Also notify the current editing modes if they are interested.
		Mode->ActorMoveNotify();
		return true;
	});
}

void FEditorModeTools::ActorSelectionChangeNotify()
{
	ForEachEdMode([](UEdMode* Mode)
	{
		Mode->ActorSelectionChangeNotify();
		return true;
	});
}

void FEditorModeTools::ElementSelectionChangeNotify()
{
	ForEachEdMode([](UEdMode* Mode)
	{
		Mode->ElementSelectionChangeNotify();
		return true;
	});
}

void FEditorModeTools::ActorPropChangeNotify()
{
	ForEachEdMode([](UEdMode* Mode)
	{
		Mode->ActorPropChangeNotify();
		return true;
	});
}

void FEditorModeTools::UpdateInternalData()
{
	ForEachEdMode([](UEdMode* Mode)
	{
		Mode->UpdateInternalData();
		return true;
	});
}

bool FEditorModeTools::IsOnlyVisibleActiveMode(FEditorModeID InMode) const
{
	// Only return true if this is the *only* active mode
	bool bFoundAnotherVisibleMode = false;
	ForEachEdMode([&bFoundAnotherVisibleMode, InMode](UEdMode* Mode)
	{
		bFoundAnotherVisibleMode = (Mode->GetModeInfo().IsVisible() && Mode->GetID() != InMode);
		return !bFoundAnotherVisibleMode;
	});
	return !bFoundAnotherVisibleMode;
}

bool FEditorModeTools::IsOnlyActiveMode(FEditorModeID InMode) const
{
	return ActiveScriptableModes.Num() == 1 && ActiveScriptableModes[0]->GetID() == InMode;
}

void FEditorModeTools::DrawBrackets(FEditorViewportClient* ViewportClient, FViewport* Viewport, const FSceneView* View, FCanvas* Canvas)
{
	if (!ViewportClient->IsPerspective() || !GetDefault<ULevelEditorViewportSettings>()->bHighlightWithBrackets)
	{
		return;
	}

	if (UTypedElementSelectionSet* CurrentSelection = GetEditorSelectionSet())
	{
		CurrentSelection->ForEachSelectedObject<AActor>([Canvas, View, Viewport, ViewportClient](AActor* Actor)
			{
				const FLinearColor SelectedActorBoxColor(0.6f, 0.6f, 1.0f);
				const bool bDrawBracket = Actor->IsA<AStaticMeshActor>();
				ViewportClient->DrawActorScreenSpaceBoundingBox(Canvas, View, Viewport, Actor, SelectedActorBoxColor, bDrawBracket);
				return true;
			});
	}
}

void FEditorModeTools::ForEachEdMode(TFunctionRef<bool(UEdMode*)> InCalllback) const
{
	// Copy Array in case callback deactivates a mode
	auto ActiveModes = ActiveScriptableModes;
	for (UEdMode* Mode : ActiveModes)
	{
		if (Mode)
		{
			if (!InCalllback(Mode))
			{
				break;
			}
		}
	}
}

bool FEditorModeTools::TestAllModes(TFunctionRef<bool(UEdMode*)> InCalllback, bool bExpected) const
{
	for (UEdMode* Mode : ActiveScriptableModes)
	{
		if (Mode)
		{
			if (InCalllback(Mode) != bExpected)
			{
				return false;
			}
		}
	}

	return true;
}

void FEditorModeTools::ExitAllModesPendingDeactivate()
{
	bIsExitingModesDuringTick = true;

	// Loop so that exiting one mode can queue the exit of another and have that be processed in the same frame.
	constexpr int32 MaxCycles = 32; 
	int32 RemainingCycles = MaxCycles;
	while (PendingDeactivateModes.Num() && RemainingCycles > 0)
	{
		// Make a copy so we can modify the pending deactivate modes map during ExitMode
		TMap<FEditorModeID, UEdMode*> PendingDeactivateModesCopy(ObjectPtrDecay(PendingDeactivateModes));
		for (auto& Pair : PendingDeactivateModesCopy)
		{
			ExitMode(Pair.Value);
			PendingDeactivateModes.Remove(Pair.Key);
		}
		
		--RemainingCycles;
	}

	bIsExitingModesDuringTick = false;

	if (PendingDeactivateModes.Num() > 0)
	{
		UE_LOGF(LogEditorModes, Error, "Flushing PendingDeactivateModes had %i items in the list after %i cycles. There may be a loop where modes remove each other.", PendingDeactivateModes.Num(), MaxCycles);
		for (const auto& Pair : PendingDeactivateModes)
		{
			FString ObjectName;
			if (Pair.Value)
			{
				Pair.Value->GetName(ObjectName);
			}
			UE_LOGF(LogEditorModes, Log, "  Mode Id: %ls; Mode: %ls", *Pair.Key.ToString(), *ObjectName);
		}
	}
}

void FEditorModeTools::SetPivotLocation( const FVector& Location, const bool bIncGridBase )
{
	CachedLocation = PivotLocation = SnappedLocation = Location;
	if ( bIncGridBase )
	{
		GridBase = Location;
	}
}

ECoordSystem FEditorModeTools::GetCoordSystem(bool bGetRawValue) const
{
	if (!bGetRawValue && (GetWidgetMode() == UE::Widget::WM_Scale))
	{
		return COORD_Local;
	}
	
	return CoordSystem;
}

void FEditorModeTools::SetCoordSystem(ECoordSystem NewCoordSystem)
{
	CoordSystem = NewCoordSystem;
	BroadcastCoordSystemChanged(NewCoordSystem);
}

void FEditorModeTools::SetDefaultMode( const FEditorModeID DefaultModeID )
{
	DefaultModeIDs.Reset();
	DefaultModeIDs.Add( DefaultModeID );
}

void FEditorModeTools::AddDefaultMode( const FEditorModeID DefaultModeID )
{
	DefaultModeIDs.AddUnique( DefaultModeID );
}

void FEditorModeTools::RemoveDefaultMode( const FEditorModeID DefaultModeID )
{
	DefaultModeIDs.RemoveSingle( DefaultModeID );
}

void FEditorModeTools::ActivateDefaultMode()
{
	// NOTE: Activating EM_Default will cause ALL default editor modes to be activated (handled specially in ActivateMode())
	ActivateMode( FBuiltinEditorModes::EM_Default );
}

void FEditorModeTools::ExitMode(UEdMode* InMode)
{
	if (InMode)
	{
		InMode->Exit();

		const FEditorModeID EditorModeID = InMode->GetID();
		PendingDeactivateModes.Remove(EditorModeID);
		RecycledScriptableModes.Add(EditorModeID, InMode);
	}
}

void FEditorModeTools::OnModeUnregistered(FEditorModeID ModeID)
{
	DestroyMode(ModeID);
}




void FEditorModeTools::OnWorldCleanup(UWorld* InWorld, bool bSessionEnded, bool bCleanupResources)
{
	UWorld* World = GetWorld();
	if (InWorld == World)
	{
		ExitAllModesPendingDeactivate();
	}
}

void FEditorModeTools::OnViewportListChanged()
{
	bool bFoundHovered = false;
	bool bFoundFocused = false;
	
	if (GEditor)
	{
		for (const FEditorViewportClient* Client : GEditor->GetAllViewportClients())
		{
			if (Client == HoveredViewportClient)
			{
				bFoundHovered = true;
			}
			if (Client == FocusedViewportClient)
			{
				bFoundFocused = true;
			}
		}
	}
	
	// If the hovered or focused clients are not found in the list, they have been removed.
	// Their pointers are now pointing at garbage and need to be reset.
	if (!bFoundHovered)
	{
		HoveredViewportClient = nullptr;
	}
	if (!bFoundFocused)
	{
		FocusedViewportClient = nullptr;
	}
}

void FEditorModeTools::RemoveAllDelegateHandlers()
{
	if (GEditor)
	{
		GEditor->UnregisterForUndo(this);
		if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			AssetEditorSubsystem->OnEditorModeUnregistered().RemoveAll(this);
		}
		
		GEditor->OnViewportClientListChanged().RemoveAll(this);
	}

	FWorldDelegates::OnWorldCleanup.RemoveAll(this);

	if (CVarEnableModelessTools.GetValueOnAnyThread() && HasToolkitHost())
	{
		GetToolkitHost()->OnActiveViewportChanged().RemoveAll(this);
	}

	OnEditorModeIDChanged().Clear();
	OnWidgetModeChanged().Clear();
	OnCoordSystemChanged().Clear();
}

void FEditorModeTools::DeactivateModeAtIndex(int32 Index)
{
	UEdMode* Mode = ActiveScriptableModes[Index];
	const FEditorModeID ModeID = Mode->GetID();
	PendingDeactivateModes.Emplace(ModeID, Mode);
	ActiveScriptableModes.RemoveAt(Index);
		
	if (const TSharedPtr<FModeToolkit> Toolkit = Mode->GetToolkit().Pin())
	{
		FToolkitManager::Get().CloseToolkit(Toolkit.ToSharedRef());
	}

	constexpr bool bIsEnteringMode = false;
	BroadcastEditorModeIDChanged(ModeID, bIsEnteringMode);
}

void FEditorModeTools::DeactivateMode( FEditorModeID InID )
{
	// Find the mode from the ID and exit it.
	for (int32 Index = ActiveScriptableModes.Num() - 1; Index >= 0; --Index)
	{
		UEdMode* Mode = ActiveScriptableModes[Index];
		if (Mode->GetID() == InID)
		{
			DeactivateModeAtIndex(Index);
			break;
		}
	}
}

void FEditorModeTools::DeactivateAllModes()
{
	TArray<FEditorModeID> EditorModesToRemove;
	for (int32 Index = ActiveScriptableModes.Num() - 1; Index >= 0; --Index)
	{
		UEdMode* Mode = ActiveScriptableModes[Index];
		EditorModesToRemove.Add(Mode->GetID());
	}

	for (FEditorModeID EditorModeToRemove : EditorModesToRemove)
	{
		DeactivateMode(EditorModeToRemove);
	}
}

void FEditorModeTools::DestroyMode( FEditorModeID InID )
{
	// Since deactivating the last active mode will cause the default modes to be activated, make sure this mode is removed from defaults.
	RemoveDefaultMode( InID );
	
	// Add back the default default mode if we just removed the last valid default.
	if ( DefaultModeIDs.Num() == 0 )
	{
		AddDefaultMode( FAssetEdModes::EM_AssetDefault );
	}

	// Find the mode from the ID and exit it.
	DeactivateMode(InID);
	if (UEdMode* DeactivatedMode = PendingDeactivateModes.FindRef(InID))
	{
		ExitMode(DeactivatedMode);
	}

	RecycledScriptableModes.Remove(InID);
}



bool FEditorModeTools::ShouldShowModeToolbox() const
{
	for (const UEdMode* Mode : ActiveScriptableModes)
	{
		if (Mode->GetModeInfo().IsVisible() && Mode->UsesToolkits())
		{
			return true;
		}
	}

	return false;
}

void FEditorModeTools::ActivateMode(FEditorModeID InID, bool bToggle)
{
	static bool bReentrant = false;
	if( !bReentrant )
	{
		if (InID == FBuiltinEditorModes::EM_Default)
		{
			bReentrant = true;

			for( const FEditorModeID& ModeID : DefaultModeIDs )
			{
				ActivateMode( ModeID );
			}

			for( const FEditorModeID& ModeID : DefaultModeIDs )
			{
				check( IsModeActive( ModeID ) );
			}

			bReentrant = false;
			return;
		}
	}

	// Check to see if the mode is already active
	if (IsModeActive(InID))
	{
		// The mode is already active toggle it off if we should toggle off already active modes.
		if (bToggle)
		{
			DeactivateMode(InID);
		}
		// Nothing more to do
		return;
	}

	// Recycle a mode or factory a new one
	UEdMode* ScriptableMode = RecycledScriptableModes.FindRef(InID);
	bool bNeedsEnter = true;
	if (!ScriptableMode)
	{
		ScriptableMode = PendingDeactivateModes.FindRef(InID);

		if (ScriptableMode)
		{
			// If we are actively exiting modes, don't re-activate the mode
			if (bIsExitingModesDuringTick)
			{
				return;
			}

			bNeedsEnter = false;
		}
	}

	if (!ScriptableMode)
	{
		ScriptableMode = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CreateEditorModeWithToolsOwner(InID, *this);
	}

	if (!ScriptableMode)
	{
		UE_LOGF(LogEditorModes, Log, "FEditorModeTools::ActivateMode : Couldn't find mode '%ls'.", *InID.ToString());
		// Just return and leave the mode list unmodified
		return;
	}
	
	{
		// Make sure ScriptableMode doesn't get GCed while Deactivating modes
		FGCObjectScopeGuard ScriptModeGuard(ScriptableMode);

		// Remove anything that isn't compatible with this mode
		TArray<FEditorModeID> EditorModesToRemove;
		const bool bIsVisibleMode = ScriptableMode->GetModeInfo().IsVisible();
		for (int32 ModeIndex = ActiveScriptableModes.Num() - 1; ModeIndex >= 0; ModeIndex--)
		{
			UEdMode* Mode = ActiveScriptableModes[ModeIndex];
			const bool bModesAreCompatible = ScriptableMode->IsCompatibleWith(Mode->GetID()) || Mode->IsCompatibleWith(ScriptableMode->GetID());
			if (!bModesAreCompatible || (bIsVisibleMode && Mode->GetModeInfo().IsVisible()))
			{
				EditorModesToRemove.Add(Mode->GetID());
			}
		}

		for (FEditorModeID EditorModeToRemove : EditorModesToRemove)
		{
			DeactivateMode(EditorModeToRemove);
		}
	}

	ActiveScriptableModes.Add(ScriptableMode);

	// Enter the new mode
	if (bNeedsEnter)
	{
		ScriptableMode->Enter();
	}

	const bool bIsEnteringMode = true;
	BroadcastEditorModeIDChanged(InID, bIsEnteringMode);

	PendingDeactivateModes.Remove(InID);
	RecycledScriptableModes.Remove(InID);

	// Update the editor UI
	FEditorSupportDelegates::UpdateUI.Broadcast();
}

bool FEditorModeTools::EnsureNotInMode(FEditorModeID ModeID, const FText& ErrorMsg, bool bNotifyUser) const
{
	// We're in a 'safe' mode if we're not in the specified mode.
	const bool bInASafeMode = !IsModeActive(ModeID);
	if( !bInASafeMode && !ErrorMsg.IsEmpty() )
	{
		// Do we want to display this as a notification or a dialog to the user
		if ( bNotifyUser )
		{
			FNotificationInfo Info( ErrorMsg );
			FSlateNotificationManager::Get().AddNotification( Info );
		}
		else
		{
			FMessageDialog::Open( EAppMsgType::Ok, ErrorMsg );
		}		
	}
	return bInASafeMode;
}

UEdMode* FEditorModeTools::GetActiveScriptableMode(FEditorModeID InID) const
{
	if (auto* FoundMode = ActiveScriptableModes.FindByPredicate([InID](UEdMode* Mode) { return (Mode->GetID() == InID); }))
	{
		return *FoundMode;
	}

	return nullptr;
}

UTexture2D* FEditorModeTools::GetVertexTexture() const
{
	return GEngine->DefaultBSPVertexTexture;
}

FMatrix FEditorModeTools::GetCustomDrawingCoordinateSystem() const
{
	FMatrix Matrix = FMatrix::Identity;

	switch (GetCoordSystem())
	{
		case COORD_World:
		{
			if (UEditorTransformGizmoContextObject* GizmoContextObject = WeakGizmoContext.Get())
			{
				GizmoContextObject->RotationContext = FRotationContext();
			}
		}
		break;
		
		case COORD_Local:
			Matrix = GetLocalCoordinateSystem();
		break;
		
		case COORD_Parent:
			Matrix = GetParentSpaceCoordinateSystem();
		break;

		case COORD_Explicit:
			Matrix = GetExplicitCoordinateSystem();
		break;

		default:
			break;
	}

	return Matrix;
}

FMatrix FEditorModeTools::GetCustomInputCoordinateSystem() const
{
	return GetCustomDrawingCoordinateSystem();
}

FMatrix FEditorModeTools::GetLocalCoordinateSystem() const
{
	return GetCustomCoordinateSystem([](const TTypedElement<ITypedElementWorldInterface>& InElement, FTransform& OutTransform)
	{
		InElement.GetWorldTransform(OutTransform);
	});
}

FMatrix FEditorModeTools::GetParentSpaceCoordinateSystem() const
{
	return GetCustomCoordinateSystem([](const TTypedElement<ITypedElementWorldInterface>& InElement, FTransform& OutTransform)
	{
		if (InElement.GetWorldTransform(OutTransform))
		{
			FTransform RelativeTransform;
			if (InElement.GetRelativeTransform(RelativeTransform))
			{
				const FTransform ParentWorld = RelativeTransform.Inverse() * OutTransform;
				OutTransform.SetRotation(ParentWorld.GetRotation());
			}
			return true;
		}
		return false;
	});
}

FMatrix FEditorModeTools::GetExplicitCoordinateSystem() const
{
	return GetCustomCoordinateSystem([this](const TTypedElement<ITypedElementWorldInterface>& InElement, FTransform& OutTransform)
	{
		if (UEditorTransformGizmoContextObject* GizmoContext = GetGizmoContext())
		{
			FRotationContext& RotationContext = GizmoContext->RotationContext;
			
			RotationContext = FRotationContext();
			RotationContext.bUseExplicitRotator = GetWidgetMode() == UE::Widget::EWidgetMode::WM_Rotate;

			if (UE::GizmoRotationUtil::GetRelativeTransform(InElement, OutTransform, RotationContext))
			{
				return true;
			}
		}
		return false;
	});
}

FMatrix FEditorModeTools::GetCustomCoordinateSystem(TUniqueFunction<void(const TTypedElement<ITypedElementWorldInterface>&, FTransform&)>&& InGetTransformFunc) const
{
	FMatrix Matrix = FMatrix::Identity;
	// Let the current mode have a shot at setting the local coordinate system.

	bool CustomCoordinateSystemProvided = false;
	ForEachEdMode<ILegacyEdModeWidgetInterface>([&Matrix, &CustomCoordinateSystemProvided](ILegacyEdModeWidgetInterface* LegacyMode)
		{
			CustomCoordinateSystemProvided = LegacyMode->GetCustomDrawingCoordinateSystem(Matrix, nullptr);
			return !CustomCoordinateSystemProvided;
		});

	// If there isn't an active mode overriding the local coordinate system, create it by looking at the current selection.
	if (!CustomCoordinateSystemProvided)
	{
		if (UEditorTransformGizmoContextObject* GizmoContextObject = WeakGizmoContext.Get())
		{
			GizmoContextObject->RotationContext = FRotationContext();
		}
		
		TTypedElement<ITypedElementWorldInterface> LastSelected;
		if ((this == &GLevelEditorModeTools()) && GCurrentLevelEditingViewportClient)
		{
			// Use the cache from the viewport when available
			LastSelected = GCurrentLevelEditingViewportClient->GetElementsToManipulate()->GetBottomElement<ITypedElementWorldInterface>();
		}
		else
		{
			LastSelected = UEditorElementSubsystem::GetLastSelectedEditorManipulableElement(UEditorElementSubsystem::GetEditorNormalizedSelectionSet(*GetEditorSelectionSet()));
		}

		
		if (LastSelected)
		{
			FTransform CustomToWorldTransform;
			InGetTransformFunc(LastSelected, CustomToWorldTransform);
			Matrix = FQuatRotationMatrix(CustomToWorldTransform.GetRotation());
		}
	}

	if (!Matrix.Equals(FMatrix::Identity))
	{
		Matrix.RemoveScaling();
	}

	return Matrix;
}

/** Gets the widget axis to be drawn */
EAxisList::Type FEditorModeTools::GetWidgetAxisToDraw( UE::Widget::EWidgetMode InWidgetMode ) const
{
	EAxisList::Type OutAxis = EAxisList::All;
	for( int Index = ActiveScriptableModes.Num() - 1; Index >= 0 ; Index-- )
	{
		ILegacyEdModeWidgetInterface* Mode = Cast<ILegacyEdModeWidgetInterface>(ActiveScriptableModes[Index]);
		if ( Mode && Mode->ShouldDrawWidget() )
		{
			OutAxis = Mode->GetWidgetAxisToDraw( InWidgetMode );
			break;
		}
	}

	return OutAxis;
}

/** Mouse tracking interface.  Passes tracking messages to all active modes */
bool FEditorModeTools::StartTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport)
{
	bIsTracking = true;
	CachedLocation = PivotLocation;	// Cache the pivot location

	bool bTrackingHandled = InteractiveToolsContext->StartTracking(InViewportClient, InViewport);

	// no need to go further if bHasOngoingTransform is true
	if (!bHasOngoingTransform)
	{
		ForEachEdMode<ILegacyEdModeViewportInterface>([&bTrackingHandled, InViewportClient, InViewport](ILegacyEdModeViewportInterface* ViewportInterface)
		{
			bTrackingHandled |= ViewportInterface->StartTracking(InViewportClient, InViewport);
			return true;
		});
	}

	return bTrackingHandled;
}

/** Mouse tracking interface.  Passes tracking messages to all active modes */
bool FEditorModeTools::EndTracking(FEditorViewportClient* InViewportClient, FViewport* InViewport)
{
	bIsTracking = false;

	bool bTrackingHandled = InteractiveToolsContext->EndTracking(InViewportClient, InViewport);
	// no need to go further if bHasOngoingTransform is true
	if (!bHasOngoingTransform)
	{
		ForEachEdMode<ILegacyEdModeViewportInterface>([&bTrackingHandled, InViewportClient, InViewport](ILegacyEdModeViewportInterface* ViewportInterface)
		   {
			   bTrackingHandled |= ViewportInterface->EndTracking(InViewportClient, InViewport);
			   return true;
		   });
	}
	
	CachedLocation = PivotLocation;	// Clear the pivot location
	bHasOngoingTransform = false;
	
	return bTrackingHandled;
}

bool FEditorModeTools::AllowsViewportDragTool() const
{
	if (bHasOngoingTransform)
	{
		return false;
	}
	
	bool bCanUseDragTool = false;
	ForEachEdMode<const ILegacyEdModeViewportInterface>([&bCanUseDragTool](const ILegacyEdModeViewportInterface* LegacyMode)
		{
			bCanUseDragTool |= LegacyMode->AllowsViewportDragTool();
			return true;
		});

	return bCanUseDragTool;
}

/** Notifies all active modes that a map change has occured */
void FEditorModeTools::MapChangeNotify()
{
	ForEachEdMode([](UEdMode* Mode)
		{
			Mode->MapChangeNotify();
			return true;
		});
}

/** Notifies all active modes to empty their selections */
void FEditorModeTools::SelectNone()
{
	ForEachEdMode([](UEdMode* Mode)
		{
			Mode->SelectNone();
			return true;
		});
}

/** Notifies all active modes of box selection attempts */
bool FEditorModeTools::BoxSelect( FBox& InBox, bool InSelect )
{
	bool bHandled = false;
	ForEachEdMode<ILegacyEdModeSelectInterface>([&bHandled, &InBox, InSelect](ILegacyEdModeSelectInterface* LegacyMode)
		{
			bHandled |= LegacyMode->BoxSelect(InBox, InSelect);
			return true;
		});
	return bHandled;
}

/** Notifies all active modes of frustum selection attempts */
bool FEditorModeTools::FrustumSelect( const FConvexVolume& InFrustum, FEditorViewportClient* InViewportClient, bool InSelect )
{
	bool bHandled = false;
	ForEachEdMode<ILegacyEdModeSelectInterface>([&bHandled, InFrustum, InViewportClient, InSelect](ILegacyEdModeSelectInterface* LegacyMode)
		{
			bHandled |= LegacyMode->FrustumSelect(InFrustum, InViewportClient, InSelect);
			return true;
		});
	return bHandled;
}


/** true if any active mode uses a transform widget */
bool FEditorModeTools::UsesTransformWidget() const
{
	bool bUsesTransformWidget = false;
	ForEachEdMode<const ILegacyEdModeWidgetInterface>([&bUsesTransformWidget](const ILegacyEdModeWidgetInterface* LegacyMode)
		{
			bUsesTransformWidget |= LegacyMode->UsesTransformWidget();
			return true;
		});

	return bUsesTransformWidget;
}

/** true if any active mode uses the passed in transform widget */
bool FEditorModeTools::UsesTransformWidget( UE::Widget::EWidgetMode CheckMode ) const
{
	bool bUsesTransformWidget = false;
	ForEachEdMode<const ILegacyEdModeWidgetInterface>([&bUsesTransformWidget, CheckMode](const ILegacyEdModeWidgetInterface* LegacyMode)
		{
			bUsesTransformWidget |= LegacyMode->UsesTransformWidget(CheckMode);
			return true;
		});

	return bUsesTransformWidget;
}

/** Sets the current widget axis */
void FEditorModeTools::SetCurrentWidgetAxis( EAxisList::Type NewAxis )
{
	ForEachEdMode<ILegacyEdModeWidgetInterface>([NewAxis](ILegacyEdModeWidgetInterface* LegacyMode)
		{
			LegacyMode->SetCurrentWidgetAxis(NewAxis);
			return true;
		});
}

/** Notifies all active modes of mouse click messages. */
bool FEditorModeTools::HandleClick(FEditorViewportClient* InViewportClient,  HHitProxy *HitProxy, const FViewportClick& Click )
{
	bool bHandled = false;
	ForEachEdMode<ILegacyEdModeViewportInterface>([&bHandled, InViewportClient, HitProxy, Click](ILegacyEdModeViewportInterface* Mode)
		{
			bHandled |= Mode->HandleClick(InViewportClient, HitProxy, Click);
			return true;
		});

	return bHandled;
}

bool FEditorModeTools::ComputeBoundingBoxForViewportFocus(AActor* Actor, UPrimitiveComponent* PrimitiveComponent, FBox& InOutBox)
{
	bool bHandled = false;
	for (const UEdMode* Mode : ActiveScriptableModes)
	{
		bHandled |= Mode->ComputeBoundingBoxForViewportFocus(Actor, PrimitiveComponent, InOutBox);
	}

	return bHandled;
}

/** true if the passed in brush actor should be drawn in wireframe */	
bool FEditorModeTools::ShouldDrawBrushWireframe( AActor* InActor ) const
{
	bool bShouldDraw = false;

	for (const UEdMode* Mode : ActiveScriptableModes)
	{
		bShouldDraw |= Mode->ShouldDrawBrushWireframe(InActor);
	}

	if((ActiveScriptableModes.Num() == 0))
	{
		// We can get into a state where there are no active modes at editor startup if the builder brush is created before the default mode is activated.
		// Ensure we can see the builder brush when no modes are active.
		bShouldDraw = true;
	}
	return bShouldDraw;
}

/** true if brush vertices should be drawn */
bool FEditorModeTools::ShouldDrawBrushVertices() const
{
	if(UBrushEditingSubsystem* BrushSubsystem = GEditor->GetEditorSubsystem<UBrushEditingSubsystem>())
	{
		// Currently only geometry mode being active prevents vertices from being drawn.
		return !BrushSubsystem->IsGeometryEditorModeActive();
	}

	return true;
}

void FEditorModeTools::PropagateInvalidations( FEditorViewportClient* ViewportClient )
{
	if (InteractiveToolsContext)
	{
		InteractiveToolsContext->PropagateInvalidations(ViewportClient);
	}
}

/** Ticks all active modes */
void FEditorModeTools::Tick( FEditorViewportClient* ViewportClient, float DeltaTime )
{	
	// Remove anything pending destruction
	ExitAllModesPendingDeactivate();

	if (ActiveScriptableModes.Num() == 0)
	{
		// Ensure the default mode is active if there are no active modes.
		ActivateDefaultMode();
	}

	// This particular tools context exists to house an always-on visualizer tool
	// This tool can occasionally shut down when changing worlds, auto saving, entering PIE, etc.
	// This is the most straightforward way to keep it running all the time while letting it shut down as
	// expected in these scenarios. It is better to do this than to try to prevent these automatic shutdowns.
	if (VisualizerToolsContext && !VisualizerToolsContext->ToolManager->HasActiveTool(EToolSide::Mouse))
	{
		VisualizerToolsContext->ToolManager->SelectActiveToolType(EToolSide::Mouse, UVisualizerToolBuilder::ToolName);
		VisualizerToolsContext->ToolManager->ActivateTool(EToolSide::Mouse);
	}

	InteractiveToolsContext->Tick(ViewportClient, DeltaTime);

	ForEachEdMode([ViewportClient, DeltaTime](UEdMode* Mode)
		{
			if (ILegacyEdModeViewportInterface* ViewportInterface = Cast<ILegacyEdModeViewportInterface>(Mode))
			{
				ViewportInterface->Tick(ViewportClient, DeltaTime);
			}

			Mode->ModeTick(DeltaTime);
			return true;
		});
}

/** Notifies all active modes of any change in mouse movement */
bool FEditorModeTools::InputDelta( FEditorViewportClient* InViewportClient,FViewport* InViewport,FVector& InDrag,FRotator& InRot,FVector& InScale )
{
	bool bHandled = false;
	ForEachEdMode<ILegacyEdModeViewportInterface>([&bHandled, InViewportClient, InViewport, &InDrag, &InRot, &InScale](ILegacyEdModeViewportInterface* Mode)
		{
			bHandled |= Mode->InputDelta(InViewportClient, InViewport, InDrag, InRot, InScale);
			return true;
		});
	return bHandled;
}

/** Notifies all active modes of captured mouse movement */	
bool FEditorModeTools::CapturedMouseMove( FEditorViewportClient* InViewportClient, FViewport* InViewport, int32 InMouseX, int32 InMouseY )
{
	bool bHandled = InteractiveToolsContext->CapturedMouseMove(InViewportClient, InViewport, InMouseX, InMouseY);
	ForEachEdMode<ILegacyEdModeViewportInterface>([&bHandled, InViewportClient, InViewport, InMouseX, InMouseY](ILegacyEdModeViewportInterface* Mode)
		{
			bHandled |= Mode->CapturedMouseMove(InViewportClient, InViewport, InMouseX, InMouseY);
			return true;
		});
	return bHandled;
}

/** Notifies all active modes of all captured mouse movement */	
bool FEditorModeTools::ProcessCapturedMouseMoves( FEditorViewportClient* InViewportClient, FViewport* InViewport, const TArrayView<FIntPoint>& CapturedMouseMoves )
{
	bool bHandled = false;
	ForEachEdMode<ILegacyEdModeViewportInterface>([&bHandled, InViewportClient, InViewport, &CapturedMouseMoves](ILegacyEdModeViewportInterface* Mode)
		{
			bHandled |= Mode->ProcessCapturedMouseMoves(InViewportClient, InViewport, CapturedMouseMoves);
			return true;
		});
	return bHandled;
}

/** Notifies all active modes of keyboard input via a viewport client */
bool FEditorModeTools::InputKey(FEditorViewportClient* InViewportClient, FViewport* Viewport, FKey Key, EInputEvent Event, bool bRouteToToolsContext)
{
	const bool bHadOngoingTransform = bHasOngoingTransform;

	bool bWasHandledByToolsContext = false;
	if (bRouteToToolsContext)
	{
		bWasHandledByToolsContext = InteractiveToolsContext->InputKey(InViewportClient, Viewport, Key, Event);
	}
	else
	{
		// If we're not routing to the tools context, we still need to let it look at the event so that it can update
		// its internal memory of which mouse keys are down, to pass the correct mouse state later.
		InteractiveToolsContext->UpdateStateWithoutRoutingInputKey(InViewportClient, Viewport, Key, Event);
	}

	if (bWasHandledByToolsContext && !bIsTracking && GetInteractiveToolsContext()->InputRouter->HasActiveMouseCapture())
	{
		StartTracking(InViewportClient, Viewport);
	}
	else if (bRouteToToolsContext && bIsTracking && !GetInteractiveToolsContext()->InputRouter->HasActiveMouseCapture())
	{
		EndTracking(InViewportClient, Viewport);
	}

	// no need to go further if bHasOngoingTransform state has changed 
	// NOTE, this should probably be done comparing HasActiveMouseCapture changes instead as it means that the ITF handled the event
	// however, as with StartTracking/EndTracking and bTrackingHandled, testing bWasHandledByToolsContext is not reliable as
	// InteractiveToolsContext->InputKey will return false when the mouse is released, even if there was an ongoing capture before the release event ended it.
	if (bHasOngoingTransform != bHadOngoingTransform)
	{
		return true;
	}
	
	// If the toolkit should process the command, it should not have been handled by ITF, or be tracked elsewhere.
	const bool bPassToToolkitCommands = bRouteToToolsContext && !bWasHandledByToolsContext;
	bool bHandled = bWasHandledByToolsContext;
	ForEachEdMode([&bHandled, bPassToToolkitCommands, Event, Key, InViewportClient, Viewport](UEdMode* Mode)
	{
		// First, always give the legacy viewport interface a chance to process they key press. This is to support any of the FModeTools that may still exist.
		if (ILegacyEdModeViewportInterface* ViewportInterface = Cast<ILegacyEdModeViewportInterface>(Mode))
		{
			if (ViewportInterface->InputKey(InViewportClient, Viewport, Key, Event))
			{
				bHandled |= true;
				return true;  // Skip passing to the mode's toolkit if the legacy mode interface handled the input.
			}
		}
		
		// Next, give the toolkit commands a chance to process the key press if the tools context did not handle the key press.
		if (bPassToToolkitCommands && (Event != IE_Released) && Mode->UsesToolkits() && Mode->GetToolkit().IsValid())
		{
			bHandled |= Mode->GetToolkit().Pin()->GetToolkitCommands()->ProcessCommandBindings(Key, FSlateApplication::Get().GetModifierKeys(), (Event == EInputEvent::IE_Repeat));
			return true;
		}

		return true;
		});

	// Modeless palette command bindings -- processed last so they have the lowest priority.
	// Hotkey routing is scoped to the active tab's subtree on the
	// UModelessToolPaletteContextObject; non-active tabs do not fire chords.
	if (!bHandled && CVarEnableModelessTools.GetValueOnAnyThread() && ModelessToolsContext && Event != IE_Released)
	{
		if (UModelessToolPaletteContextObject* PaletteCtx =
			ModelessToolsContext->ContextObjectStore->FindContext<UModelessToolPaletteContextObject>())
		{
			bHandled = PaletteCtx->ProcessCommandBindings(Key, FSlateApplication::Get().GetModifierKeys(), Event == IE_Repeat);
		}
	}

	return bHandled;
}

/** Notifies all active modes of axis movement */
bool FEditorModeTools::InputAxis(FEditorViewportClient* InViewportClient, FViewport* Viewport, int32 ControllerId, FKey Key, float Delta, float DeltaTime)
{
	bool bHandled = false;

	ForEachEdMode<ILegacyEdModeViewportInterface>([&bHandled, InViewportClient, Viewport, ControllerId, Key, Delta, DeltaTime](ILegacyEdModeViewportInterface* Mode)
		{
			bHandled |= Mode->InputAxis(InViewportClient, Viewport, ControllerId, Key, Delta, DeltaTime);
			return true;
		});

	return bHandled;
}

bool FEditorModeTools::GetPivotForOrbit( FVector& Pivot ) const
{
	bool bHandled = false;
	// Just return the first pivot point specified by a mode
	ForEachEdMode([&Pivot, &bHandled](const UEdMode* Mode)
		{
			bHandled = Mode->GetPivotForOrbit(Pivot);
			return !bHandled;
		});
		
	return bHandled;
}

bool FEditorModeTools::MouseEnter( FEditorViewportClient* InViewportClient, FViewport* Viewport, int32 X, int32 Y )
{
	HoveredViewportClient = InViewportClient;
	bool bHandled = InteractiveToolsContext->MouseEnter(InViewportClient, Viewport, X, Y);

	ForEachEdMode<ILegacyEdModeViewportInterface>([&bHandled, InViewportClient, Viewport, X, Y](ILegacyEdModeViewportInterface* Mode)
		{
			bHandled |= Mode->MouseEnter(InViewportClient, Viewport, X, Y);
			return true;
		});

	return bHandled;
}

bool FEditorModeTools::MouseLeave( FEditorViewportClient* InViewportClient, FViewport* Viewport )
{
	// TODO: HoveredViewportClient should be reset here, but there is currently a bug (UE-119516) 
	// that makes it so that flying in viewports can create mismatches between MouseEnter and MouseLeave.
	// For this reason, we currently use HoveredViewportClient as if it were LastHoveredViewportClient,
	// which works for the purposes that we use it for.
	// If we never fix the bug, we should probably just rename it.
	//HoveredViewportClient = nullptr;
	
	bool bHandled = InteractiveToolsContext->MouseLeave(InViewportClient, Viewport);

	ForEachEdMode<ILegacyEdModeViewportInterface>([&bHandled, InViewportClient, Viewport](ILegacyEdModeViewportInterface* Mode)
		{
			bHandled |= Mode->MouseLeave(InViewportClient, Viewport);
			return true;
		});

	return bHandled;
}

/** Notifies all active modes that the mouse has moved */
bool FEditorModeTools::MouseMove( FEditorViewportClient* InViewportClient, FViewport* Viewport, int32 X, int32 Y )
{
	bool bHandled = InteractiveToolsContext->MouseMove(InViewportClient, Viewport, X, Y);

	ForEachEdMode<ILegacyEdModeViewportInterface>([&bHandled, InViewportClient, Viewport, X, Y](ILegacyEdModeViewportInterface* Mode)
		{
			bHandled |= Mode->MouseMove(InViewportClient, Viewport, X, Y);
			return true;
		});

	return bHandled;
}

bool FEditorModeTools::ReceivedFocus( FEditorViewportClient* InViewportClient, FViewport* Viewport )
{
	FocusedViewportClient = InViewportClient;
	bool bHandled = false;
	ForEachEdMode<ILegacyEdModeViewportInterface>([&bHandled, InViewportClient, Viewport](ILegacyEdModeViewportInterface* Mode)
		{
			bHandled |= Mode->ReceivedFocus(InViewportClient, Viewport);
			return true;
		});

	return bHandled;
}

bool FEditorModeTools::LostFocus( FEditorViewportClient* InViewportClient, FViewport* Viewport )
{
	// Note that we don't reset FocusedViewportClient intentionally. EdModeInteractiveToolsContext
	// only ticks its objects once for the focused viewport to avoid multi-ticking, so if we cleared
	// it here, we'd stop ticking things in the level editor when clicking out of the viewport.
	// TODO: Conceptually, we should probably clear FocusedViewportClient here, but also have a
	// LastFocusedViewportClient property that we don't clear, to use in ticking.

	bool bHandled = InteractiveToolsContext->LostFocus(InViewportClient, Viewport);

	ForEachEdMode<ILegacyEdModeViewportInterface>([&bHandled, InViewportClient, Viewport](ILegacyEdModeViewportInterface* Mode)
		{
			bHandled |= Mode->LostFocus(InViewportClient, Viewport);
			return true;
		});

	return bHandled;
}

/** Draws all active mode components */	
void FEditorModeTools::DrawActiveModes( const FSceneView* InView, FPrimitiveDrawInterface* PDI )
{
	ForEachEdMode<ILegacyEdModeDrawHelperInterface>([InView, PDI](ILegacyEdModeDrawHelperInterface* DrawHelper)
		{
			DrawHelper->Draw(InView, PDI);
			return true;
		});
}

/** Renders all active modes */
void FEditorModeTools::Render( const FSceneView* InView, FViewport* Viewport, FPrimitiveDrawInterface* PDI )
{
	InteractiveToolsContext->Render(InView, Viewport, PDI);

	ForEachEdMode<ILegacyEdModeWidgetInterface>([InView, Viewport, PDI](ILegacyEdModeWidgetInterface* Mode)
		{
			Mode->Render(InView, Viewport, PDI);
			return true;
		});
}

/** Draws the HUD for all active modes */
void FEditorModeTools::DrawHUD( FEditorViewportClient* InViewportClient,FViewport* Viewport, const FSceneView* View, FCanvas* Canvas )
{
	InteractiveToolsContext->DrawHUD(InViewportClient, Viewport, View, Canvas);

	DrawBrackets(InViewportClient, Viewport, View, Canvas);

	if (!(InViewportClient->EngineShowFlags.ModeWidgets))
	{
		return;
	}

	// Clear Hit proxies
	const bool bIsHitTesting = Canvas->IsHitTesting();
	if (!bIsHitTesting)
	{
		Canvas->SetHitProxy(nullptr);
	}

	ForEachEdMode<ILegacyEdModeWidgetInterface>([InViewportClient, Viewport, View, Canvas](ILegacyEdModeWidgetInterface* Mode)
		{
			Mode->DrawHUD(InViewportClient, Viewport, View, Canvas);
			return true;
		});

	// Draw vertices for selected BSP brushes and static meshes if the large vertices show flag is set.
	if (!InViewportClient->bDrawVertices)
	{
		return;
	}

	const bool bLargeVertices = View->Family->EngineShowFlags.LargeVertices;
	if (!bLargeVertices)
	{
		return;
	}

	// Temporaries.
	const bool bShowBrushes = View->Family->EngineShowFlags.Brushes;
	const bool bShowBSP = View->Family->EngineShowFlags.BSP;
	const bool bShowBuilderBrush = View->Family->EngineShowFlags.BuilderBrush != 0;

	UTexture2D* VertexTexture = GetVertexTexture();
	const float TextureSizeX = VertexTexture->GetSizeX() * (bLargeVertices ? 1.0f : 0.5f);
	const float TextureSizeY = VertexTexture->GetSizeY() * (bLargeVertices ? 1.0f : 0.5f);

	GetEditorSelectionSet()->ForEachSelectedObject<AStaticMeshActor>([View, Canvas, VertexTexture, TextureSizeX, TextureSizeY, bIsHitTesting](AStaticMeshActor* Actor)
		{
			TArray<FVector> Vertices;
			FCanvasItemTestbed::bTestState = !FCanvasItemTestbed::bTestState;

			// Static mesh vertices
			if (Actor->GetStaticMeshComponent() && Actor->GetStaticMeshComponent()->GetStaticMesh()
				&& Actor->GetStaticMeshComponent()->GetStaticMesh()->GetRenderData())
			{
				FTransform ActorToWorld = Actor->ActorToWorld();
				const FPositionVertexBuffer& VertexBuffer = Actor->GetStaticMeshComponent()->GetStaticMesh()->GetRenderData()->LODResources[0].VertexBuffers.PositionVertexBuffer;
				for (uint32 i = 0; i < VertexBuffer.GetNumVertices(); i++)
				{
					Vertices.AddUnique(ActorToWorld.TransformPosition((FVector)VertexBuffer.VertexPosition(i)));
				}

				const float InvDpiScale = 1.0f / Canvas->GetDPIScale();

				FCanvasTileItem TileItem(FVector2D(0.0f, 0.0f), FVector2D(0.0f, 0.0f), FLinearColor::White);
				TileItem.BlendMode = SE_BLEND_Translucent;
				for (int32 VertexIndex = 0; VertexIndex < Vertices.Num(); ++VertexIndex)
				{
					const FVector& Vertex = Vertices[VertexIndex];
					FVector2D PixelLocation;
					if (View->ScreenToPixel(View->WorldToScreen(Vertex), PixelLocation))
					{
						PixelLocation *= InvDpiScale;

						const bool bOutside =
							PixelLocation.X < 0.0f || PixelLocation.X > View->UnscaledViewRect.Width() * InvDpiScale ||
							PixelLocation.Y < 0.0f || PixelLocation.Y > View->UnscaledViewRect.Height() * InvDpiScale;
						if (!bOutside)
						{
							const double X = PixelLocation.X - (TextureSizeX / 2);
							const double Y = PixelLocation.Y - (TextureSizeY / 2);
							if (bIsHitTesting)
							{
								Canvas->SetHitProxy(new HStaticMeshVert(Actor, Vertex));
							}
							TileItem.Texture = VertexTexture->GetResource();

							TileItem.Size = FVector2D(TextureSizeX, TextureSizeY);
							Canvas->DrawItem(TileItem, FVector2D(X, Y));
							if (bIsHitTesting)
							{
								Canvas->SetHitProxy(nullptr);
							}
						}
					}
				}
			}

			return true;
		});
}

/** Calls PostUndo on all active modes */
void FEditorModeTools::PostUndo(bool bSuccess)
{
	if (bSuccess)
	{
		ForEachEdMode([](UEdMode* Mode)
			{
				Mode->PostUndo();
				return true;
			});
	}
}
void FEditorModeTools::PostRedo(bool bSuccess)
{
	PostUndo(bSuccess);
}

/** true if we should allow widget move */
bool FEditorModeTools::AllowWidgetMove() const
{
	bool bAllow = false;
	ForEachEdMode<ILegacyEdModeWidgetInterface>([&bAllow](ILegacyEdModeWidgetInterface* LegacyMode)
		{
			bAllow |= LegacyMode->AllowWidgetMove();
			return true;
		});

	return bAllow;
}

bool FEditorModeTools::DisallowMouseDeltaTracking() const
{
	bool bDisallow = false;
	ForEachEdMode<ILegacyEdModeViewportInterface>([&bDisallow](ILegacyEdModeViewportInterface* LegacyMode)
		{
			bDisallow |= LegacyMode->DisallowMouseDeltaTracking();
			return true;
		});

	return bDisallow;
}

bool FEditorModeTools::RequiresLegacyViewportInteractions() const
{
	bool bRequiresGizmos = false;
	ForEachEdMode([&bRequiresGizmos, this](UEdMode* EdMode)
		{
			if (ILegacyEdModeViewportInterface* Interface = Cast<ILegacyEdModeViewportInterface>(EdMode))
			{
				if (Interface->RequiresLegacyViewportInteractions())
				{
					if (bViewportITF)
					{
						UE_LOGF(LogEditorModes, Warning, "ITF Gizmos and Controls have been disabled. The \"%ls\" Editor Mode requires the legacy systems.", *EdMode->GetModeInfo().Name.ToString())
					}
					
					bRequiresGizmos = true;
				}
			}
			return true;
		});
	return bRequiresGizmos;	
}

bool FEditorModeTools::GetCursor(EMouseCursor::Type& OutCursor) const
{
	bool bHandled = false;

	if (CVarEnableITFCursorOverrideSupport.GetValueOnGameThread() > 0)
	{
		bHandled = InteractiveToolsContext->GetCursor(OutCursor);
	}

	if (!bHandled)
	{
		for (const UEdMode* Mode : ActiveScriptableModes)
		{
			bHandled |= Mode->GetCursor(OutCursor);
		}
	}
	return bHandled;
}

TSharedPtr<SWidget> FEditorModeTools::MapCursor() const
{
	if (CVarEnableITFCursorOverrideSupport.GetValueOnGameThread() > 0)
	{
		return InteractiveToolsContext->GetCursorWidget();
	}

	return nullptr;
}

bool FEditorModeTools::GetOverrideCursorVisibility(bool& bWantsOverride, bool& bHardwareCursorVisible, bool bSoftwareCursorVisible) const
{
	return GetCursorVisibilityOverride(bWantsOverride, bHardwareCursorVisible, bSoftwareCursorVisible);
}

bool FEditorModeTools::GetCursorVisibilityOverride(bool& bOutWantsOverride, bool& bOutHardwareCursorVisible, bool& bOutSoftwareCursorVisible) const
{
	if (CVarEnableITFCursorOverrideSupport.GetValueOnGameThread() > 0)
	{
		if (InteractiveToolsContext->GetCursorVisibilityOverride(bOutHardwareCursorVisible, bOutSoftwareCursorVisible))
		{
			bOutWantsOverride = true;
			return true;
		}
	}

	bool bHandled = false;
	for (const UEdMode* Mode : ActiveScriptableModes)
	{
		bHandled |= Mode->GetOverrideCursorVisibility(bOutWantsOverride, bOutHardwareCursorVisible, bOutSoftwareCursorVisible);
	}
	return bHandled;
}

bool FEditorModeTools::PreConvertMouseMovement(FEditorViewportClient* InViewportClient)
{
	bool bHandled = false;
	ForEachEdMode<ILegacyEdModeViewportInterface>([&bHandled, InViewportClient](ILegacyEdModeViewportInterface* Mode)
		{
			bHandled |= Mode->PreConvertMouseMovement(InViewportClient);
			return true;
		});

	return bHandled;
}

bool FEditorModeTools::PostConvertMouseMovement(FEditorViewportClient* InViewportClient)
{
	bool bHandled = false;
	ForEachEdMode<ILegacyEdModeViewportInterface>([&bHandled, InViewportClient](ILegacyEdModeViewportInterface* ViewportInterface)
		{
			bHandled |= ViewportInterface->PostConvertMouseMovement(InViewportClient);
			return true;
		});

	return bHandled;
}

bool FEditorModeTools::GetShowWidget() const
{
	if (!bShowWidget)
	{
		return false;
	}
	
	bool bDrawModeSupportsWidgetDrawing = false;
	// Check to see of any active modes support widget drawing
	ForEachEdMode<ILegacyEdModeWidgetInterface>([&bDrawModeSupportsWidgetDrawing](ILegacyEdModeWidgetInterface* LegacyMode)
		{
			bDrawModeSupportsWidgetDrawing |= LegacyMode->ShouldDrawWidget();
			return !bDrawModeSupportsWidgetDrawing;
		});

	if (bDrawModeSupportsWidgetDrawing)
	{
		if (VisualizerToolsContext != nullptr && VisualizerToolsContext->ToolManager->HasAnyActiveTool())
		{
			IInteractiveToolEditorGizmoAPI* GizmoAPI = Cast<IInteractiveToolEditorGizmoAPI>(VisualizerToolsContext->ToolManager->GetActiveTool(EToolSide::Left));
			if (!GizmoAPI || !GizmoAPI->GetAllowStandardEditorGizmos())
			{
				bDrawModeSupportsWidgetDrawing = false;
			}
		}

		if (ModelessToolsContext != nullptr && ModelessToolsContext->ToolManager->HasAnyActiveTool())
		{
			IInteractiveToolEditorGizmoAPI* GizmoAPI = Cast<IInteractiveToolEditorGizmoAPI>(ModelessToolsContext->ToolManager->GetActiveTool(EToolSide::Left));
			if (!GizmoAPI || !GizmoAPI->GetAllowStandardEditorGizmos())
			{
				bDrawModeSupportsWidgetDrawing = false;
			}
		}
	}

	return bDrawModeSupportsWidgetDrawing;
}

/**
 * Used to cycle widget modes
 */
void FEditorModeTools::CycleWidgetMode (void)
{
	//make sure we're not currently tracking mouse movement.  If we are, changing modes could cause a crash due to referencing an axis/plane that is incompatible with the widget
	for (FLevelEditorViewportClient* ViewportClient : GEditor->GetLevelViewportClients())
	{
		if (ViewportClient->IsTracking())
		{
			return;
		}
	}

	//only cycle when the mode is requesting the drawing of a widget
	if( GetShowWidget() )
	{
		const int32 CurrentWk = GetWidgetMode();
		int32 Wk = CurrentWk;
		do
		{
			Wk++;
			if ((Wk == UE::Widget::WM_TranslateRotateZ) && (!GetDefault<ULevelEditorViewportSettings>()->bAllowTranslateRotateZWidget))
			{
				Wk++;
			}
			// Roll back to the start if we go past UE::Widget::WM_Scale
			if( Wk >= UE::Widget::WM_Max)
			{
				Wk -= UE::Widget::WM_Max;
			}
		}
		while (!UsesTransformWidget((UE::Widget::EWidgetMode)Wk) && Wk != CurrentWk);
		SetWidgetMode( (UE::Widget::EWidgetMode)Wk );
		FEditorSupportDelegates::RedrawAllViewports.Broadcast();
	}
}

/**Save Widget Settings to Ini file*/
void FEditorModeTools::SaveWidgetSettings(void)
{
	GetMutableDefault<UEditorPerProjectUserSettings>()->SaveConfig();
}

/**Load Widget Settings from Ini file*/
void FEditorModeTools::LoadWidgetSettings(void)
{
}

/**
 * Returns a good location to draw the widget at.
 */

FVector FEditorModeTools::GetWidgetLocation() const
{
	for (int Index = ActiveScriptableModes.Num() - 1; Index >= 0; Index--)
	{
		if (ILegacyEdModeWidgetInterface* LegacyMode = Cast<ILegacyEdModeWidgetInterface>(ActiveScriptableModes[Index]))
		{
			if (LegacyMode->UsesTransformWidget())
			{
				return LegacyMode->GetWidgetLocation();
			}
		}
	}
	
	return FVector(ForceInitToZero);
}

/**
 * Changes the current widget mode.
 */

void FEditorModeTools::SetWidgetMode( UE::Widget::EWidgetMode InWidgetMode )
{
	WidgetMode = InWidgetMode;
}

/**
 * Allows you to temporarily override the widget mode.  Call this function again
 * with UE::Widget::WM_None to turn off the override.
 */

void FEditorModeTools::SetWidgetModeOverride( UE::Widget::EWidgetMode InWidgetMode )
{
	OverrideWidgetMode = InWidgetMode;
}

/**
 * Retrieves the current widget mode, taking overrides into account.
 */

UE::Widget::EWidgetMode FEditorModeTools::GetWidgetMode() const
{
	if( OverrideWidgetMode != UE::Widget::WM_None )
	{
		return OverrideWidgetMode;
	}

	return WidgetMode;
}


/**
* Set Scale On The Widget
*/

void FEditorModeTools::SetWidgetScale(float InScale)
{
	WidgetScale = InScale;
}

/**
* Get Scale On The Widget
*/

float FEditorModeTools::GetWidgetScale() const
{
	return WidgetScale;
}

void FEditorModeTools::AddReferencedObjects( FReferenceCollector& Collector )
{
	Collector.AddReferencedObjects(ActiveScriptableModes);
	Collector.AddReferencedObjects(PendingDeactivateModes);
	Collector.AddReferencedObjects(RecycledScriptableModes);
	Collector.AddReferencedObject(InteractiveToolsContext);
}

FEdMode* FEditorModeTools::GetActiveMode( FEditorModeID InID )
{
	if (UEdMode* Mode = GetActiveScriptableMode(InID))
	{
		return Mode->AsLegacyMode();
	}

	return nullptr;
}

const FEdMode* FEditorModeTools::GetActiveMode( FEditorModeID InID ) const
{
	if (UEdMode* Mode = GetActiveScriptableMode(InID))
	{
		return Mode->AsLegacyMode();
	}

	return nullptr;
}

const FModeTool* FEditorModeTools::GetActiveTool( FEditorModeID InID ) const
{
	ILegacyEdModeToolInterface* ActiveMode = Cast<ILegacyEdModeToolInterface>(GetActiveScriptableMode( InID ));
	const FModeTool* Tool = nullptr;
	if( ActiveMode )
	{
		Tool = ActiveMode->GetCurrentTool();
	}
	return Tool;
}

bool FEditorModeTools::IsModeActive( FEditorModeID InID ) const
{
	return (GetActiveScriptableMode(InID) != nullptr);
}

bool FEditorModeTools::IsDefaultModeActive() const
{
	bool bAllDefaultModesActive = true;
	for( const FEditorModeID& ModeID : DefaultModeIDs )
	{
		if( !IsModeActive( ModeID ) )
		{
			bAllDefaultModesActive = false;
			break;
		}
	}
	return bAllDefaultModesActive;
}

bool FEditorModeTools::CanCycleWidgetMode() const
{
	bool bCanCycleWidget = false;
	ForEachEdMode<ILegacyEdModeWidgetInterface>([&bCanCycleWidget](ILegacyEdModeWidgetInterface* LegacyMode)
		{
			bCanCycleWidget = LegacyMode->CanCycleWidgetMode();
			return !bCanCycleWidget;
		});
	return bCanCycleWidget;
}


bool FEditorModeTools::CanAutoSave() const
{
	return FEditorModeTools::TestAllModes([](UEdMode* Mode) { return Mode->CanAutoSave(); }, true);
}


bool FEditorModeTools::OnRequestClose()
{
	return FEditorModeTools::TestAllModes([](UEdMode* Mode) { return Mode->OnRequestClose(); }, true);
}

bool FEditorModeTools::IsOperationSupportedForCurrentAsset(EAssetOperation InOperation) const
{
	return FEditorModeTools::TestAllModes([InOperation](UEdMode* Mode) { return Mode->IsOperationSupportedForCurrentAsset(InOperation); }, true);
}

UModeManagerInteractiveToolsContext* FEditorModeTools::GetInteractiveToolsContext() const
{
	return InteractiveToolsContext;
}

bool FEditorModeTools::UsesViewportITF() const
{
	return bViewportITF && InteractiveToolsContext && InteractiveToolsContext->UsesViewportInteractions() && UEditorInteractiveGizmoManager::UsesNewTRSGizmos();
}

void FEditorModeTools::SetSupportsViewportITF(bool bIsSupported)
{
	bViewportITF = bIsSupported;
}

bool FEditorModeTools::SupportsViewportITF() const
{
	return bViewportITF;
}

IGizmoStateTarget* FEditorModeTools::GetGizmoStateTarget()
{
	if (!WeakGizmoStateTarget.IsValid())
	{
		WeakGizmoStateTarget = UEditorGizmoStateTarget::Construct(
			this,
			NSLOCTEXT("UTransformGizmo", "UTransformGizmoTransaction", "Transform"),
			InteractiveToolsContext->GizmoManager);
	}
	return WeakGizmoStateTarget.Get();
}

UEditorTransformGizmoContextObject* FEditorModeTools::GetGizmoContext() const
{
	if (!WeakGizmoContext.IsValid())
	{
		const UModeManagerInteractiveToolsContext* ToolsContext = GetInteractiveToolsContext();
		const UContextObjectStore* ContextStore = ToolsContext ? ToolsContext->ToolManager->GetContextObjectStore() : nullptr;
		WeakGizmoContext = ContextStore ? ContextStore->FindContext<UEditorTransformGizmoContextObject>() : nullptr;
	}
	return WeakGizmoContext.Get();
}

const FRotationContext& FEditorModeTools::GetRotationContext() const
{
	static const FRotationContext DefaultContext;
	return WeakGizmoContext.IsValid() ? WeakGizmoContext->RotationContext : DefaultContext;
}

bool FEditorModeTools::BeginTransform(const FGizmoState& InState)
{
	bool bHandled = false;
	ForEachEdMode<IGizmoEdModeInterface>([&bHandled, &InState](IGizmoEdModeInterface* GizmoInterface)
	{
		bHandled |= GizmoInterface->BeginTransform(InState);
		return true;
	});

	// Give the focused VPC an opportunity to open the transform transacting if it has not been handled before 
	if (!bHandled && FocusedViewportClient)
	{
		bHandled = FocusedViewportClient->BeginTransform(InState);
	}

	bHasOngoingTransform = bHandled;
	
	return bHandled;
}

bool FEditorModeTools::EndTransform(const FGizmoState& InState) const
{
	bool bHandled = false;
	ForEachEdMode<IGizmoEdModeInterface>([&bHandled, &InState](IGizmoEdModeInterface* GizmoInterface)
	{
		bHandled |= GizmoInterface->EndTransform(InState);
		return true;
	});

	// Give the focused VPC an opportunity to close the transform transacting if it has not been handled before 
	if (!bHandled && FocusedViewportClient)
	{
		bHandled = FocusedViewportClient->EndTransform(InState);
	}

	// NOTE bHasOngoingTransform is not set to false here but in EndTracking as its needed there.
	// See header file more more explanations
	
	return bHandled;
}

bool FEditorModeTools::OnTransformCanceled(const FGizmoState& InState) const
{
	bool bHandled = false;
	ForEachEdMode<IGizmoEdModeInterface>([&bHandled, &InState](IGizmoEdModeInterface* GizmoInterface)
	{
		bHandled |= GizmoInterface->OnTransformCanceled(InState);
		return true;
	});

	// Give the focused VPC an opportunity to close the transform transacting if it has not been handled before 
	if (!bHandled && FocusedViewportClient)
	{
		bHandled = FocusedViewportClient->OnTransformCanceled(InState);
	}

	// NOTE bHasOngoingTransform is not set to false here but in EndTracking as its needed there.
	// See header file more more explanations
	
	return bHandled;
}

bool FEditorModeTools::HasOngoingTransform() const
{
	return bHasOngoingTransform;
}

void FEditorModeTools::OnActiveViewportChanged(TSharedPtr<IAssetViewport> OldViewport, TSharedPtr<IAssetViewport> NewViewport)
{
	TSharedPtr<class IToolkitHost> Host = GetToolkitHost();

	if (OldViewport)
	{
		if (ModelessToolPalette.IsValid())
		{
			Host->RemoveViewportOverlayWidget(ModelessToolPalette.ToSharedRef(), OldViewport);
		}
		if (ModelessQuickSettings.IsValid())
		{
			Host->RemoveViewportOverlayWidget(ModelessQuickSettings.ToSharedRef(), OldViewport);
		}
		if (ModelessPropertiesPanel.IsValid())
		{
			Host->RemoveViewportOverlayWidget(ModelessPropertiesPanel.ToSharedRef(), OldViewport);
		}
	}

	if (ModelessToolPalette.IsValid())
	{
		Host->AddViewportOverlayWidget(ModelessToolPalette.ToSharedRef(), NewViewport);
	}
	if (ModelessQuickSettings.IsValid())
	{
		Host->AddViewportOverlayWidget(ModelessQuickSettings.ToSharedRef(), NewViewport);
	}
	if (ModelessPropertiesPanel.IsValid())
	{
		Host->AddViewportOverlayWidget(ModelessPropertiesPanel.ToSharedRef(), NewViewport);
	}
}

void FEditorModeTools::InitializeModelessToolsContext()
{
	ModelessToolsContext = InteractiveToolsContext->CreateNewChildEdModeToolsContext();

	if (ModelessToolsContext)
	{
		// Activate context
		InteractiveToolsContext->OnChildEdModeActivated(ModelessToolsContext);

		// Make visible to TEDS
		using namespace UE::Editor::DataStorage;
		if (ICompatibilityProvider* Storage = GetMutableDataStorageFeature<ICompatibilityProvider>(CompatibilityFeatureName))
		{
			Storage->AddCompatibleObject(ModelessToolsContext);
		}

		/**
		 * Create the palette context object. Owns the FModelessPaletteNode tree
		 * and the active-tab back-channel for hotkey routing. Factories push
		 * tabs onto it via SetTabs(); the SModelessToolPalette widget reads
		 * GetTabs() to render and updates SetActiveTabIndex on tab pick.
		 */
		UModelessToolPaletteContextObject* PaletteCtx = NewObject<UModelessToolPaletteContextObject>(ModelessToolsContext->ToolManager);
		ModelessToolsContext->ContextObjectStore->AddContextObject(PaletteCtx);

		/**
		 * Prepare extensible tool palette.
		 *
		 * The palette mirrors the mesh terrain submode palette shape: a vertical
		 * tab column on the left and a scrollable tool list on the right. The
		 * widget is hosted in a draggable overlay so the user can reposition it
		 * within the viewport. There is no visible drag handle -- dragging is
		 * picked up by the SDraggableBox edge hit-targets, matching the mesh
		 * terrain palette which is also handle-less.
		 */
		TSharedRef<SModelessToolPalette> TabbedPalette =
			SNew(SModelessToolPalette)
			.ToolsContext(ModelessToolsContext);
		TWeakPtr<SModelessToolPalette> TabbedPaletteWeak = TabbedPalette;

		ModelessToolPalette = SNew(UE::ToolWidgets::SDraggableBoxOverlay)
			.Visibility_Lambda([TabbedPaletteWeak]()
			{
				const TSharedPtr<SModelessToolPalette> Strong = TabbedPaletteWeak.Pin();
				return (Strong.IsValid() && Strong->HasAnyTabs())
					? EVisibility::Visible
					: EVisibility::Collapsed;
			})
			[
				TabbedPalette
			];

		/**
		 * Combined quick-settings + completion bar -- fixed bottom-center anchor.
		 *
		 * Accept / Cancel / Complete buttons are built here and injected into
		 * SModelessToolQuickSettings via the ToolShutdownButtons slate-arg so
		 * the two visually separate bars are collapsed into one widget row.
		 * The outer SOverlay slot pins the bar to the bottom center of the
		 * viewport with a small bottom margin; no draggable wrapper is used.
		 *
		 * The full properties panel retains its SDraggableBoxOverlay so the user
		 * can reposition it while inspecting tool properties.
		 */

		/** Gate visibility on whether a modeless tool is running. */
		auto ToolActiveVisibility = [this]() -> EVisibility
		{
			if (ModelessToolsContext && ModelessToolsContext->ToolManager
				&& ModelessToolsContext->ToolManager->HasActiveTool(EToolSide::Mouse))
			{
				return EVisibility::Visible;
			}
			return EVisibility::Collapsed;
		};

		/**
		 * Build the Accept / Cancel / Complete button row up front. The same
		 * cluster is reused inside the sectioned details view (when no QS rows
		 * are present); the helper hands back a fresh SHorizontalBox each call
		 * with all callbacks bound to the same tools-context.
		 */
		TWeakObjectPtr<UInteractiveToolsContext> WeakToolsContext = ModelessToolsContext.Get();
		TSharedRef<SWidget> ShutdownButtonRow =
			UE::ModelessTools::MakeToolCompletionButtons(WeakToolsContext);

		TSharedRef<SModelessToolQuickSettings> QuickSettingsWidget =
			SNew(SModelessToolQuickSettings)
			.ToolShutdownButtons(ShutdownButtonRow);
		TWeakPtr<SModelessToolQuickSettings> WeakQuickSettings = QuickSettingsWidget;

		/**
		 * Fixed bottom-center anchor: mirrors MeshTerrainModeToolkit::MakeToolShutdownOverlayWidget.
		 * SHorizontalBox with SelfHitTestInvisible so the surrounding box does not block
		 * viewport clicks; the slot HAlign/VAlign pins content to bottom-center.
		 * SBorder uses EditorViewport.OverlayBrush for the rounded overlay look.
		 */
		ModelessQuickSettings = SNew(SHorizontalBox)
			.Visibility_Lambda([this, WeakQuickSettings]() -> EVisibility
			{
				if (!ModelessToolsContext || !ModelessToolsContext->ToolManager
					|| !ModelessToolsContext->ToolManager->HasActiveTool(EToolSide::Mouse))
				{
					return EVisibility::Collapsed;
				}

				/**
				 * Truth table for the bottom-strip QS bar:
				 *   cvar == Full                 -> visible (always; hosts buttons)
				 *   cvar == Sectioned, QSCount>0 -> visible (hosts QS rows + buttons)
				 *   cvar == Sectioned, QSCount=0 -> hidden (sectioned view hosts buttons)
				 */
				const bool bFullStyle =
					SModelessToolPropertiesPanel::GetDetailsViewStyle() == EModelessDetailsViewStyle::Full;
				int32 QSCount = 0;
				if (const TSharedPtr<SModelessToolQuickSettings> QS = WeakQuickSettings.Pin())
				{
					QSCount = QS->GetQuickSettingsPropertyCount();
				}
				return (bFullStyle || QSCount > 0)
					? EVisibility::SelfHitTestInvisible
					: EVisibility::Collapsed;
			})
			+ SHorizontalBox::Slot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(0.0f, 0.0f, 0.f, 15.f))
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::Get().GetBrush("ProjectBrowser.ProjectTile.DropShadow"))
				.Padding(FMargin(0.f, 0.f, 0.f, 4.f))
				.HAlign(HAlign_Fill)
				[
					SNew(SBorder)
					.BorderImage(FModelessToolsStyle::Get()->GetBrush("Modeless.OpaqueOverlayBrush"))
					.Padding(8.f)
					[
						QuickSettingsWidget
					]
				]
			];

		/**
		 * Sectioned-view embedded completion buttons appear only when the QS
		 * bar is hidden -- i.e. Sectioned mode with no QS rows. The QS bar is
		 * the canonical button host whenever it is visible.
		 */
		TAttribute<EVisibility> EmbeddedCompletionButtonVisibility =
			TAttribute<EVisibility>::CreateLambda([WeakQuickSettings]() -> EVisibility
			{
				int32 QSCount = 0;
				if (const TSharedPtr<SModelessToolQuickSettings> QS = WeakQuickSettings.Pin())
				{
					QSCount = QS->GetQuickSettingsPropertyCount();
				}
				const bool bFullStyle =
					SModelessToolPropertiesPanel::GetDetailsViewStyle() == EModelessDetailsViewStyle::Full;
				return (bFullStyle || QSCount > 0) ? EVisibility::Collapsed : EVisibility::Visible;
			});

		TSharedRef<SModelessToolPropertiesPanel> PropertiesPanelWidget =
			SNew(SModelessToolPropertiesPanel)
			.ToolsContext(WeakToolsContext)
			.CompletionButtonVisibility(EmbeddedCompletionButtonVisibility);
		TWeakPtr<SModelessToolPropertiesPanel> WeakPropertiesPanel = PropertiesPanelWidget;

		/**
		 * The outer SDraggableBoxOverlay drives sizing of the panel. Mirrors
		 * mesh terrain's MakeSectionedDetailsOverlayWidget at
		 * MeshTerrainModeToolkit_Details.cpp:248-272 -- minimum 300x400, no
		 * maximum bounds, no explicit Width/HeightOverride (initial size is
		 * driven by the minimum). Persistence to user settings is deferred.
		 */
		ModelessPropertiesPanel = SNew(UE::ToolWidgets::SDraggableBoxOverlay)
			.Cursor(EMouseCursor::Default)
			.Resizable(UE::ToolWidgets::EResizeEdges::Right | UE::ToolWidgets::EResizeEdges::Bottom)
			.ResizeHandleThickness(6.f)
			.MinimumBoxWidth(300.f)
			.MinimumBoxHeight(400.f)
			.Visibility_Lambda([this, WeakQuickSettings]() -> EVisibility
			{
				if (!ModelessToolsContext || !ModelessToolsContext->ToolManager
					|| !ModelessToolsContext->ToolManager->HasActiveTool(EToolSide::Mouse))
				{
					return EVisibility::Collapsed;
				}

				/**
				 * The Properties toggle on the QS bar is the user-facing
				 * "show / hide details panel" affordance. When the user has
				 * toggled it off, collapse the panel; the QS bar stays up so
				 * they can toggle back.
				 */
				if (const TSharedPtr<SModelessToolQuickSettings> QS = WeakQuickSettings.Pin())
				{
					if (!QS->ShowingDetailsView())
					{
						return EVisibility::Collapsed;
					}
				}

				return EVisibility::SelfHitTestInvisible;
			})
			[ PropertiesPanelWidget ];

		/**
		 * Per-tool OnPropertySetsModified subscription. The handle is shared
		 * between the start/end lambdas so OnToolEnded can detach the lambda
		 * we attached in OnToolStarted; otherwise each tool restart leaks one
		 * subscription on the tool's broadcast list.
		 */
		TSharedRef<FDelegateHandle> PropertySetsModifiedHandle = MakeShared<FDelegateHandle>();

		/**
		 * TEDS rows allocated for the active tool's property sets, keyed by
		 * the property-set UObject so OnPropertySetsModified can diff cheaply
		 * (newly-added property sets get a row; vanished ones have their row
		 * removed). One entry per tool generation -- cleared on OnToolEnded.
		 */
		TSharedRef<TMap<TWeakObjectPtr<UObject>, UE::Editor::DataStorage::RowHandle>> ToolPropertySetRows =
			MakeShared<TMap<TWeakObjectPtr<UObject>, UE::Editor::DataStorage::RowHandle>>();

		/**
		 * Diff the tool's current enabled property sets against the rows we
		 * already have. Add a row for each new property set (UObject column
		 * first, FPropertySetObjectTag last to satisfy the seeding observer's
		 * All<Tag, UObjectColumn> gate); remove rows for property sets that
		 * have disappeared. Safe to call repeatedly and on tools whose set is
		 * static -- the second call is a no-op.
		 */
		auto ReconcilePropertySetRows = [ToolPropertySetRows](UInteractiveTool* Tool)
		{
			using namespace UE::Editor::DataStorage;
			if (Tool == nullptr)
			{
				UE_LOG(LogEditorModes, Verbose, TEXT("ReconcilePropertySetRows: null tool, skipping"));
				return;
			}
			ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
			if (Storage == nullptr)
			{
				UE_LOG(LogEditorModes, Verbose, TEXT("ReconcilePropertySetRows: no ICoreProvider, skipping"));
				return;
			}
			const TableHandle Table = GetOrRegisterModelessPropertySetTable(*Storage);

			TArray<UObject*> CurrentPropertySets = Tool->GetToolProperties(/*bEnabledOnly*/ true);
			TSet<TWeakObjectPtr<UObject>> CurrentSet;
			CurrentSet.Reserve(CurrentPropertySets.Num());
			for (UObject* PropertySet : CurrentPropertySets)
			{
				if (PropertySet != nullptr)
				{
					CurrentSet.Add(PropertySet);
				}
			}

			UE_LOG(LogEditorModes, Verbose, TEXT("ReconcilePropertySetRows: tool=%s  current=%d  tracked=%d"),
				*GetNameSafe(Tool), CurrentPropertySets.Num(), ToolPropertySetRows->Num());

			/** Remove rows whose property set is no longer in the tool's enabled list. */
			int32 NumRemoved = 0;
			for (auto It = ToolPropertySetRows->CreateIterator(); It; ++It)
			{
				if (!CurrentSet.Contains(It->Key))
				{
					UE_LOG(LogEditorModes, Verbose, TEXT("ReconcilePropertySetRows: -row  set=%s  row=%llu"),
						*GetNameSafe(It->Key.Get()), (uint64)It->Value);
					Storage->RemoveRow(It->Value);
					It.RemoveCurrent();
					++NumRemoved;
				}
			}

			/** Add rows for newly-seen property sets. UObject column first, tag last. */
			int32 NumAdded = 0;
			for (UObject* PropertySet : CurrentPropertySets)
			{
				if (PropertySet == nullptr || ToolPropertySetRows->Contains(PropertySet))
				{
					continue;
				}
				const RowHandle Row = Storage->AddRow(Table);
				if (Row == InvalidRowHandle)
				{
					UE_LOG(LogEditorModes, Warning, TEXT("ReconcilePropertySetRows: AddRow failed for set=%s class=%s"),
						*GetNameSafe(PropertySet), *GetNameSafe(PropertySet->GetClass()));
					continue;
				}
				/** Synchronous column population -- writes UObject column, QS list, override map, and tag (last). */
				UE::ModelessTools::PopulatePropertySetRow(*Storage, Row, PropertySet, Tool);
				ToolPropertySetRows->Add(PropertySet, Row);
				UE_LOG(LogEditorModes, Verbose, TEXT("ReconcilePropertySetRows: +row  set=%s  class=%s  row=%llu"),
					*GetNameSafe(PropertySet), *GetNameSafe(PropertySet->GetClass()), (uint64)Row);
				++NumAdded;
			}

			UE_LOG(LogEditorModes, Verbose, TEXT("ReconcilePropertySetRows: tool=%s  added=%d  removed=%d  tracked_after=%d"),
				*GetNameSafe(Tool), NumAdded, NumRemoved, ToolPropertySetRows->Num());
		};

		/** Subscribe to tool start/end to populate the widgets. */
		ModelessToolsContext->ToolManager->OnToolStarted.AddLambda(
			[this, WeakQuickSettings, WeakPropertiesPanel, PropertySetsModifiedHandle, ToolPropertySetRows, ReconcilePropertySetRows]
			(UInteractiveToolManager* /*Manager*/, UInteractiveTool* Tool)
			{
				/**
				 * Allocate TEDS rows for the tool's initial property-set list
				 * BEFORE the surface SetActiveTool calls -- the surfaces query
				 * the TEDS rows when rebuilding their bodies, so the rows must
				 * exist by then.
				 */
				ReconcilePropertySetRows(Tool);

				if (TSharedPtr<SModelessToolQuickSettings> QS = WeakQuickSettings.Pin())
				{
					QS->SetActiveTool(Tool);
				}
				if (TSharedPtr<SModelessToolPropertiesPanel> PP = WeakPropertiesPanel.Pin())
				{
					PP->SetActiveTool(Tool);
				}

				if (Tool != nullptr)
				{
					/**
					 * Rebuild properties panel and reconcile TEDS rows when the
					 * tool's property-set list changes (add, remove, or enabled
					 * toggle). The reconcile is idempotent on the steady state.
					 */
					*PropertySetsModifiedHandle = Tool->OnPropertySetsModified.AddLambda(
						[WeakPropertiesPanel, ReconcilePropertySetRows, WeakTool = TWeakObjectPtr<UInteractiveTool>(Tool)]()
						{
							if (TSharedPtr<SModelessToolPropertiesPanel> StrongPP = WeakPropertiesPanel.Pin())
							{
								StrongPP->RefreshProperties();
							}
							ReconcilePropertySetRows(WeakTool.Get());
						});
				}
			});

		ModelessToolsContext->ToolManager->OnToolEnded.AddLambda(
			[WeakQuickSettings, WeakPropertiesPanel, PropertySetsModifiedHandle, ToolPropertySetRows]
			(UInteractiveToolManager* /*Manager*/, UInteractiveTool* Tool)
			{
				if (Tool && PropertySetsModifiedHandle->IsValid())
				{
					Tool->OnPropertySetsModified.Remove(*PropertySetsModifiedHandle);
					*PropertySetsModifiedHandle = FDelegateHandle();
				}

				/**
				 * Tear down all TEDS rows we created for this tool's property
				 * sets. The ICoreProvider may be unavailable during late
				 * editor shutdown, in which case the map clear below is enough
				 * since the storage is being torn down with us.
				 */
				if (!ToolPropertySetRows->IsEmpty())
				{
					using namespace UE::Editor::DataStorage;
					if (ICoreProvider* Storage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName))
					{
						for (const TPair<TWeakObjectPtr<UObject>, RowHandle>& Pair : *ToolPropertySetRows)
						{
							Storage->RemoveRow(Pair.Value);
						}
					}
					ToolPropertySetRows->Reset();
				}

				if (TSharedPtr<SModelessToolPropertiesPanel> PP = WeakPropertiesPanel.Pin())
				{
					PP->ClearActiveTool();
				}
			});

		/**
		 * Rebuild the QS bar when a row's QS list changes. Coarse: any change
		 * triggers a full QS surface rebuild against the current active tool.
		 * Today only PopulatePropertySetRow broadcasts; future runtime mutators
		 * of FQuickSettingsPropertyListColumn must broadcast through the same
		 * accessor.
		 */
		UE::ModelessTools::OnQuickSettingsListChanged().AddLambda(
			[WeakQuickSettings, ModelessCtxWeak = TWeakObjectPtr<UInteractiveToolsContext>(ModelessToolsContext.Get())]()
			{
				const TSharedPtr<SModelessToolQuickSettings> QS = WeakQuickSettings.Pin();
				const UInteractiveToolsContext* Ctx = ModelessCtxWeak.Get();
				if (!QS.IsValid() || Ctx == nullptr || Ctx->ToolManager == nullptr)
				{
					return;
				}
				QS->SetActiveTool(Ctx->ToolManager->GetActiveTool(EToolSide::Mouse));
			});
	}
}

/**
 * Symmetric counterpart to InitializeModelessToolsContext. Drops the palette
 * widgets, removes the child ITC from TEDS so observers stop reporting it as
 * alive, deactivates it on the parent ITC, then shuts the child down. Must run
 * while the parent InteractiveToolsContext is still valid.
 */
void FEditorModeTools::DeinitializeModelessToolsContext()
{
	if (!ModelessToolsContext)
	{
		return;
	}

	// Widgets hold weak refs back to ModelessToolsContext; drop them first.
	ModelessQuickSettings.Reset();
	ModelessPropertiesPanel.Reset();
	ModelessToolPalette.Reset();

	using namespace UE::Editor::DataStorage;
	if (ICompatibilityProvider* Storage = GetMutableDataStorageFeature<ICompatibilityProvider>(CompatibilityFeatureName))
	{
		Storage->RemoveCompatibleObject(ModelessToolsContext);
	}

	if (InteractiveToolsContext)
	{
		InteractiveToolsContext->OnChildEdModeDeactivated(ModelessToolsContext);
	}

	ModelessToolsContext->Deactivate();
	ModelessToolsContext->ShutdownContext();
	ModelessToolsContext = nullptr;
}

void FEditorModeTools::InitializeVisualizer()
{
	VisualizerToolsContext = InteractiveToolsContext->CreateNewChildEdModeToolsContext();

	if (VisualizerToolsContext)
	{
		// Activate context
		InteractiveToolsContext->OnChildEdModeActivated(VisualizerToolsContext);

		// The visualizer tool is an always-on default that Tick re-activates whenever no tool
		// is active. Its ActivateTool path would otherwise emit a per-activation "Activate Tool"
		// undo entry into whatever transaction window is open at that moment -- typically a
		// stray entry one tick after any user action that nudged the tool inactive. Suppress
		// at the source: this context's tool changes are not user-driven, do not belong in the
		// undo buffer.
		VisualizerToolsContext->ToolManager->ConfigureChangeTrackingMode(EToolChangeTrackingMode::NoChangeTracking);

		// Prepare tool group
		TSharedPtr<FToolGroup> ToolGroup = MakeShared<FToolGroup>();

		ToolGroup->Tools = {
			{ UVisualizerToolBuilder::ToolName, UVisualizerToolBuilder::StaticClass() }
		};

		ToolGroup->Features = {{
			TEXT("TransformGizmoContextObject"),
			[](UInteractiveToolsContext& InToolsContext)
			{
				UE::TransformGizmoUtil::RegisterTransformGizmoContextObject(&InToolsContext);
			},
			[](UInteractiveToolsContext& InToolsContext)
			{
				UE::TransformGizmoUtil::DeregisterTransformGizmoContextObject(&InToolsContext);
			}
		}};

		// Register and enable tool group
		static const FName VisualizerGroupName = TEXT("VisualizerToolGroup");
		VisualizerToolsContext->ToolGroupManager->RegisterToolGroup(VisualizerGroupName, ToolGroup);
		VisualizerToolsContext->ToolGroupManager->EnableToolGroup(VisualizerGroupName);
	}
}

/**
 * Symmetric counterpart to InitializeVisualizer. The visualizer ITC isn't
 * registered with TEDS, so cleanup is just disabling the tool group, notifying
 * the parent ITC, and shutting the child down.
 */
void FEditorModeTools::DeinitializeVisualizer()
{
	if (!VisualizerToolsContext)
	{
		return;
	}

	if (VisualizerToolsContext->ToolGroupManager)
	{
		static const FName VisualizerGroupName = TEXT("VisualizerToolGroup");
		VisualizerToolsContext->ToolGroupManager->DisableToolGroup(VisualizerGroupName);
	}

	if (InteractiveToolsContext)
	{
		InteractiveToolsContext->OnChildEdModeDeactivated(VisualizerToolsContext);
	}

	VisualizerToolsContext->Deactivate();
	VisualizerToolsContext->ShutdownContext();
	VisualizerToolsContext = nullptr;
}