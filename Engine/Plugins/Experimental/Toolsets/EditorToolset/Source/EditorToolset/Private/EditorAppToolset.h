// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CollectionManagerScriptingTypes.h"
#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "Settings/LevelEditorPlaySettings.h"

#include "ToolsetRegistry/ToolsetImage.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "EditorAppToolset.generated.h"

class AActor;
class UEdGraph;
class UObject;
class UAsyncFunctionResultVoid;
class UToolCallAsyncResultImage;
class UToolCallAsyncResultImageArray;

/**
 * Severity of an editor notification toast. Maps directly onto Slate's
 * SNotificationItem::ECompletionState, which drives the toast's icon.
 */
UENUM(BlueprintType)
enum class EEditorNotificationState : uint8
{
	/** Neutral information; no status icon (CS_None). */
	None,
	/** In-progress / pending; shows a throbber (CS_Pending). */
	Pending,
	/** Success; green check icon (CS_Success). */
	Success,
	/** Failure; red cross icon (CS_Fail). */
	Fail,
};

/*
 * Configures session launch and when StartPIE completes.
 */
USTRUCT()
struct FPIESessionOptions
{
	GENERATED_BODY()

	/*
	 * If true, starts Simulate-In-Editor: the world ticks and AI / physics /
	 * subsystems run, but no player pawn is spawned or possessed. Useful for
	 * observing initialization, autonomous agents, and physics state
	 * independently of player input.
	 * If false (default), starts standard PIE with the player pawn possessed.
	 */
	UPROPERTY()
	bool bSimulate = false;

	/*
	 * Editor play mode (in-viewport, floating window, etc.). Out-of-process
	 * modes (NewProcess, MobilePreview, VR, QuickLaunch) are downgraded to
	 * PlayMode_InViewPort with a log warning since this tool requires
	 * in-process PIE for delegate-based completion tracking.
	 */
	UPROPERTY()
	TEnumAsByte<EPlayModeType> PlayMode = PlayMode_InViewPort;

	/*
	 * Optional spawn override. When set, the player pawn (PIE) or simulation
	 * reference (Simulate) spawns at this transform instead of the level's
	 * PlayerStart / GameMode default. To spawn at the editor viewport camera,
	 * retrieve the current editor camera properties and use the result here.
	 */
	UPROPERTY()
	TOptional<FTransform> StartTransform;

	/*
	 * Settling time in seconds after PostPIEStarted and world creation.
	 * Local worlds usually exist at the event; deferred login time does not count.
	 * Zero skips warmup, but still waits for the event and world.
	 */
	UPROPERTY()
	float WarmupSeconds = 2.f;
};

/** Identifies a collection in the content browser. */
USTRUCT(BlueprintType)
struct FContentBrowserCollectionInfo
{
	GENERATED_BODY()

	/** The collection's name. */
	UPROPERTY(BlueprintReadWrite, Category = "EditorAppToolset")
	FString Name;

	/** How the collection is shared. */
	UPROPERTY(BlueprintReadWrite, Category = "EditorAppToolset")
	ECollectionScriptingShareType ShareType = ECollectionScriptingShareType::Local;
};

/**
 * What is selected inside an open asset editor. Scoped to a single asset's editor: graph nodes,
 * widget templates, and objects shown in the editor's details panels (which can include selected
 * components). Level-actor and content-browser selection are separate concerns; see
 * GetSelectedActors and GetSelectedAssets.
 */
USTRUCT(BlueprintType)
struct FAssetEditorSelection
{
	GENERATED_BODY()

	/** Empty when nothing is selected or the asset is not open in an editor. */
	UPROPERTY(BlueprintReadOnly, Category = "EditorAppToolset")
	TArray<TObjectPtr<UObject>> SelectedObjects;

	/** The graph currently in focus, when the editor is graph-based (Blueprint, Widget, Material). Null otherwise. */
	UPROPERTY(BlueprintReadOnly, Category = "EditorAppToolset")
	TObjectPtr<UEdGraph> FocusedGraph = nullptr;
};

/** How CloseEditorForAsset treats an asset that has unsaved changes. */
UENUM(BlueprintType)
enum class EEditorCloseUnsavedChanges : uint8
{
	/** Raise an error and leave the editor open if the asset has unsaved changes. */
	Fail,
	/** Save the asset, then close its editor. Raises an error and leaves the editor open if the save fails. */
	Save,
	/** Close the editor without saving. The changes stay in memory and the asset remains dirty. */
	Discard,
};

/**
 * Editor group a show flag belongs to (mirrors the engine's EShowFlagGroup),
 * matching how the viewport Show menu organises flags.
 */
UENUM(BlueprintType)
enum class EEditorShowFlagGroup : uint8
{
	Normal,
	Advanced,
	PostProcess,
	CollisionModes,
	Developer,
	Visualize,
	LightTypes,
	LightingComponents,
	LightingFeatures,
	Lumen,
	MegaLights,
	Nanite,
	Hidden,
	Transient,
	Custom,
};

/**
 * Static description of one engine show flag: its toggle name, a human-readable
 * display name, and the editor group it belongs to. The live on/off state is a
 * separate, per-viewport query — see GetShowFlag.
 */
USTRUCT(BlueprintType)
struct FShowFlagInfo
{
	GENERATED_BODY()

	/** Internal flag name, accepted by GetShowFlag and SetShowFlag (e.g. "StaticMeshes"). */
	UPROPERTY(BlueprintReadOnly, Category = "EditorAppToolset")
	FString Name;

	/** Human-readable display name (e.g. "Static Meshes" for the "StaticMeshes" flag). Falls back to Name when none is registered. */
	UPROPERTY(BlueprintReadOnly, Category = "EditorAppToolset")
	FString DisplayName;

	/** Editor group the flag belongs to. */
	UPROPERTY(BlueprintReadOnly, Category = "EditorAppToolset")
	EEditorShowFlagGroup Group = EEditorShowFlagGroup::PostProcess;
};

/// Tools for querying and modifying Unreal Editor state: asset imaging,
/// actor, asset, and asset-editor selection, scene outliner folder selection, viewport camera,
/// content browser navigation, content browser collections, and Play-In-Editor session control.
UCLASS(MinimalAPI)
class UEditorAppToolset : public UToolsetDefinition
{
	GENERATED_BODY()
public:
	/*
	 * Shows a transient editor notification (Slate toast, bottom-right).
	 * @param Message The text to display.
	 * @param State The notification's status, which drives its icon. Defaults to
	 *   None (neutral info, no icon).
	 * @param ExpireDuration Seconds the toast remains on screen before it fades out.
	 *   Defaults to 1 (FNotificationInfo's own default).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void ShowNotification(
		const FString& Message, EEditorNotificationState State = EEditorNotificationState::None,
		float ExpireDuration = 1.f);

	/*	 
	 * Renders a thumbnail for the specified asset (e.g. static meshes, skeletal meshes,
	 * skeletons, animations, montages, materials, textures).
	 * @param AssetPath The path to the asset, e.g. '/Game/Meshes/SM_Cube'.
	 * @return An image of the asset.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static UToolCallAsyncResultImage* CaptureAssetImage(const FString& AssetPath);

	/*
	 * Returns the assets' existing cached thumbnails (the images the Content Browser shows) without
	 * loading or rendering the assets.
	 *
	 * On success the result's value holds one image per requested path, in request order; an entry is
	 * an empty image when the asset has no saved thumbnail or its thumbnail could not be decoded. The
	 * call completes with an error instead if any requested path cannot be found.
	 * @param AssetPaths The asset paths to fetch, e.g. '/Game/Meshes/SM_Cube'.
	 * @return An async result whose value is one image per requested path, in request order.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static UToolCallAsyncResultImageArray* GetAssetThumbnails(const TArray<FString>& AssetPaths);

	/*
	 * Captures an image of the entire editor application as the user sees it.
	 * Fails with an error when the process renders nothing (-nullrhi, a server or a commandlet).
	 *
	 * @return An image of editor windows as they appear on the users' desktop.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static FToolsetImage CaptureEditorImage();

	/*
	 * Gets the currently selected actors in the level editor.
	 * @return A list of the currently selected actors.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static TArray<AActor*> GetSelectedActors();

	/*
	 * Gets what is selected inside the asset editor for the given asset (e.g. selected graph nodes
	 * in a Blueprint or Material editor, selected widgets in a UMG editor, and objects shown in the
	 * editor's details panels). This is distinct from level-actor selection (GetSelectedActors) and
	 * content-browser selection (GetSelectedAssets).
	 * @param Asset The asset whose editor selection to query. Open the editor first with OpenEditorForAsset.
	 * @return The selection within the asset's editor. Empty if the asset is not open in an editor.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static FAssetEditorSelection GetAssetEditorSelection(UObject* Asset);

	/*
	 * Sets what is selected inside the asset editor for the given asset, replacing the current
	 * selection. Supported for Blueprint editors (graph nodes) and Widget editors (widgets and graph
	 * nodes); raises for material editors and other asset types whose selection cannot be set.
	 * @param Asset The asset whose editor selection to set. Must already be open in an editor.
	 * @param Objects The objects to select: graph nodes (UEdGraphNode), plus widgets (UWidget) for
	 *   Widget editors. An empty array clears the selection.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void SelectAssetEditorObjects(UObject* Asset, const TArray<UObject*>& Objects);

	/*
	 * Selects the specified actors in the current scene.
	 * @param Actors The actors to select.
	 * @param bSelectSelectionParents Whether an actor with a selection parent, such as a child actor or an actor
	 *   inside a level instance, selects that parent. Otherwise that actor isn't selected.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void SelectActors(const TArray<AActor*>& Actors, bool bSelectSelectionParents = false);

	/*
	 * Gets the folder paths selected across all open scene outliners.
	 * @return Paths of folders currently selected in the level outliners.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static TArray<FString> GetSelectedOutlinerFolders();

	/*
	 * Selects the specified folders in every open scene outliner. Replaces the
	 * existing folder selection; non-folder selections (e.g. selected actors)
	 * are preserved.
	 * @param FolderPaths The folder paths to select.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void SelectOutlinerFolders(const TArray<FString>& FolderPaths);

	/*
	 * Returns the position and rotation of the level viewport camera.
	 * @return The transform for the level viewport camera.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static FTransform GetCameraTransform();

	/*
	 * Sets the position and/or rotation of the level viewport camera. Anything not provided keeps its
	 * current value.
	 * @param Translation The new camera position, or unset to keep the current one.
	 * @param Rotation The new camera rotation, or unset to keep the current one.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void SetCameraTransform(TOptional<FVector> Translation, TOptional<FRotator> Rotation);

	/*
	 * Repositions the level editor camera to focus on the specified actors.
	 * Cannot be called while PIE is active.
	 * @param Actors The actors to focus the level camera on.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void FocusOnActors(const TArray<AActor*>& Actors);

	/*
	 * Shows an object to the user. An actor in the editor's level is framed in the level viewport, and a Blueprint's class,
	 * class default object, or something they own, such as a component template, opens that Blueprint's editor. Anything else is shown as clicking an asset link in the assistant shows
	 * it: an asset or map is revealed in the content browser without opening it, and anything inside an asset opens that
	 * asset's editor; a Blueprint graph or node is also zoomed to.
	 * @param Object The object to show.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void ShowObject(UObject* Object);

	/*
	 * Gets the current location of the editor's transform-gizmo pivot.
	 * @return The pivot's world-space location.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static FVector GetPivotLocation();

	/*
	 * Sets the location of the editor's transform-gizmo pivot.
	 * @param Location The world-space location to move the pivot to.
	 * @param bSnapToGrid Snaps the pivot to the active editor grid after moving it.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void SetPivotLocation(const FVector& Location, bool bSnapToGrid = false);

	/*
	 * Returns all actors in the current level whose bounds intersect the viewport frustum.
	 * @return The actors that are at least partially in view.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static TArray<AActor*> GetVisibleActors();

	/*
	 * Converts a world-space position into normalized screen space based on the editor viewport camera.
	 * @param Position The world space position to convert.
	 * @return The normalized screen-space coordinates for the position if it is in view.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static FVector2D WorldPosToScreenCoords(FVector Position);

	/*
	 * Finds the world position of the nearest solid object at a given set of normalized view space coords.
	 * @param Coords The normalized screen-space coordinates to trace from.
	 * @param TraceDistance The maximum distance to trace within the scene.
	 * @return The world-space coordinates of the intersection point.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static FVector ScreenCoordsToWorld(FVector2D Coords, float TraceDistance = 100000.f);

	/*
	 * Sets the view mode of the active level editor viewport (e.g. Lit, Unlit,
	 * Wireframe, Lighting-only, complexity visualizations).
	 * @param ViewMode The view mode to apply.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void SetViewportViewMode(TEnumAsByte<EViewModeIndex> ViewMode);

	/*
	 * Lists every engine show flag with its display name and editor group.
	 * @return One entry per show flag.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static TArray<FShowFlagInfo> ListShowFlags();

	/*
	 * Reads whether a named engine show flag is currently enabled on the active level
	 * editor viewport.
	 * @param FlagName The show flag name (see ListShowFlags).
	 * @return True if the flag is enabled, false if disabled.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static bool GetShowFlag(const FString& FlagName);

	/*
	 * Toggles a named engine show flag on the active level editor viewport (e.g.
	 * "Navigation", "Collision", "Grid", "Bounds", "Fog", "Landscape", "Volumes").
	 * @param FlagName The show flag name (see ListShowFlags).
	 * @param bEnabled Whether to enable or disable the flag.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void SetShowFlag(const FString& FlagName, bool bEnabled);

	/*
	 * Gets the list of assets selected in the content browser.
	 * @return A list of full object paths to the assets selected in the content browser.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static TArray<FString> GetSelectedAssets();

	/*
	 * Selects the specified assets in the content browser.
	 * Completes once the content browser has applied the selection.
	 * @param AssetPaths The object paths of the assets to select. Bare package paths are also accepted.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static UAsyncFunctionResultVoid* SelectAssets(const TArray<FString>& AssetPaths);

	/*
	 * Gets the current path of the active content browser.
	 * @return The path to the folder currently shown in the content browser.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static FString GetContentBrowserPath();

	/*
	 * Navigates the active content browser to the specified folder path.
	 * @param Path The internal path to navigate to, e.g. '/Game/Meshes'.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void SetContentBrowserPath(const FString& Path);

	/*
	 * Opens an asset editor for the specified asset.
	 * @param AssetPath The object path of the asset to open. Bare package paths are also accepted.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void OpenEditorForAsset(const FString& AssetPath);

	/*
	 * Closes every asset editor open for the specified asset.
	 * @param AssetPath The object path of the asset whose editors to close. Bare package paths are also accepted.
	 * @param UnsavedChanges What to do if the asset has unsaved changes.
	 * @return The number of editors that were closed. Zero if the asset was not open in any editor.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static int32 CloseEditorForAsset(const FString& AssetPath, EEditorCloseUnsavedChanges UnsavedChanges);

	/*
	 * Gets the list of assets currently open in asset editors.
	 * @return A list of full object paths to the assets open in asset editors.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static TArray<FString> GetOpenAssets();

	/*
	 * Lists all collections in the content browser.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static TArray<FContentBrowserCollectionInfo> ListCollections();

	/*
	 * Returns the assets in the specified collection.
	 * @param Collection The collection to query.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static TArray<FString> GetCollectionAssets(const FContentBrowserCollectionInfo& Collection);

	/*
	 * Creates a new static collection.
	 * @param CollectionName The name of the new collection.
	 * @param ShareType How the collection is shared.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void CreateCollection(const FString& CollectionName, ECollectionScriptingShareType ShareType);

	/*
	 * Deletes the specified collection.
	 * @param Collection The collection to delete.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void DestroyCollection(const FContentBrowserCollectionInfo& Collection);

	/*
	 * Adds assets to the specified collection.
	 * @param Collection The collection to add to.
	 * @param AssetPaths The package paths of the assets to add.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void AddAssetsToCollection(const FContentBrowserCollectionInfo& Collection, const TArray<FString>& AssetPaths);

	/*
	 * Removes assets from the specified collection.
	 * @param Collection The collection to remove from.
	 * @param AssetPaths The package paths of the assets to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void RemoveAssetsFromCollection(const FContentBrowserCollectionInfo& Collection, const TArray<FString>& AssetPaths);

	/*
	 * Lists the IDs of all registered editor modes (e.g. "EM_Default",
	 * "EM_Landscape", "EM_Foliage"), ordered by mode priority.
	 * @return The registered editor mode IDs, in priority order.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static TArray<FString> ListEditorModes();

	/*
	 * Returns the IDs of the currently active editor modes. More than one mode can
	 * be active at once; the default placement mode ("EM_Default") is usually present.
	 * @return The active editor mode IDs.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static TArray<FString> GetActiveEditorModes();

	/*
	 * Activates the specified editor mode. Pass "EM_Default" (or an empty string) to
	 * return to the default placement/select mode. Cannot be used during PIE.
	 * @param ModeId The editor mode ID to activate (see ListEditorModes).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static void SetEditorMode(const FString& ModeId);

	/*
	 * Starts PIE or simulation in the current level, then waits for warmup.
	 * Local single-player worlds usually exist at PostPIEStarted; deferred online
	 * login delays warmup until a world exists. The whole request has a 30-second timeout.
	 * Errors if a session is active or queued.
	 * @param Options Optional session configuration: PIE vs Simulate, play mode, optional
	 *   spawn transform override, warmup duration. See FPIESessionOptions. When unset, the
	 *   defaults apply: PIE in the viewport, no start transform, 2 seconds of warmup.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static UAsyncFunctionResultVoid* StartPIE(TOptional<FPIESessionOptions> Options);

	/*
	 * Stops PIE or simulation and waits for shutdown. Normally handled on an editor tick;
	 * pending online login defers shutdown until a world exists. Errors if no session is active.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	static UAsyncFunctionResultVoid* StopPIE();

	/*
	 * True for active PIE or simulation, including online login before world creation.
	 * A queued start alone returns false.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static bool IsPIERunning();

	/*
	 * Requests a shutdown of the editor application. The request is queued for the next editor tick so
	 * this call can return first; the process then exits and no further tool calls are possible.
	 * Errors if any level or content package has unsaved changes and bDiscardUnsavedChanges is false.
	 * @param bDiscardUnsavedChanges Exit even if packages have unsaved changes, losing them.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Execute"))
	static void ExitEditor(bool bDiscardUnsavedChanges = false);

	//~ Begin UToolsetDefinition Interface
	virtual TArray<FName> GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface

private:
	friend class FEditorAppToolsetSpec;
};
