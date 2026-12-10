// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "EditorSubsystem.h"

#include "MovieSceneFwd.h"
#include "MovieSceneTimeUnit.h"
#include "Containers/SortedMap.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Math/Color.h"
#include "Math/Vector2D.h"
#include "Templates/SubclassOf.h"
#include "UObject/StructOnScope.h"
#include "UniversalObjectLocator.h"
#include "UniversalObjectLocatorResolveParams.h"
#include "Misc/NotifyHook.h"
#include "MovieSceneTrack.h"
#include "SequencerCurveEditorObject.h"
#include "LevelSequenceEditorOutlinerTypes.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "LevelSequenceEditorSubsystem.generated.h"

#define UE_API LEVELSEQUENCEEDITOR_API

class UAsyncFunctionResultVoid;
class AActor;
class FLevelSequencePlaybackContext;
class IMovieScenePlaybackClient;
class UCurveEditorFilterBase;
class ULevelSequence;
class UWorld;
class UMovieSceneSubSection;
class FUICommandList;
class ISequencer;
class SCinematicLevelViewport;
class UMovieSceneTrack;
struct FMovieSceneBindingProxy;
struct FMovieScenePasteBindingsParams;
struct FMovieScenePasteFoldersParams;
struct FMovieScenePasteSectionsParams;
struct FMovieScenePasteTracksParams;
struct FBakingAnimationKeySettings;
struct FSequencerChangeBindingInfo;
struct FMovieScenePossessable;

DECLARE_LOG_CATEGORY_EXTERN(LogLevelSequenceEditor, Log, All);

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnLevelSequenceGlobalTimeChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnLevelSequencePlayEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnLevelSequenceStopEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnLevelSequenceRecordEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnLevelSequenceBeginScrubbingEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnLevelSequenceEndScrubbingEvent);

/** A world the Level Sequence editor's Sequencer can evaluate in, and the actor it previews through there. */
USTRUCT(BlueprintType, MinimalAPI)
struct FLevelSequencePlaybackContextOption
{
	GENERATED_BODY()

	/** An editor world, or a PIE world (a client or server when playing with networking). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	TObjectPtr<UWorld> World = nullptr;

	/** The actor that can preview the sequence in World, such as a Level Sequence Actor, or None for the world itself. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	TObjectPtr<AActor> Client = nullptr;

	/** As the world picker shows it, such as "Map (Client 1) (no actor)". */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	FString Description;
};

class ACineCameraActor;
class FExtender;
class FMenuBuilder;
class UMovieSceneCompiledDataManager;
class UMovieSceneFolder;
class UMovieSceneNodeGroup;
class UMovieSceneSection;
class UMovieSceneSequence;
class USequencerModuleScriptingLayer;
class IDetailsView;
class USequencerCurveEditorObject;
class UMovieSceneCustomBinding;
class IMenu;
class UMovieSceneTrackRowMetadataHelper;
class SWidget;
class FObjectPreSaveContext;
class FObjectPostSaveContext;
class FEditorUndoClient;
class UMovieSceneLanguagePreviewDecoration;
class UMovieScene;
class UPackage;

/** A Cinematic Viewport open in the level editor, by the config key of its slot in the viewport layout */
USTRUCT(meta = (PythonType))
struct FLevelSequenceCinematicViewport
{
	GENERATED_BODY()

	FLevelSequenceCinematicViewport() = default;

	/** The handle of InViewport, taken while the level editor shows it */
	explicit FLevelSequenceCinematicViewport(const TSharedRef<SCinematicLevelViewport>& InViewport);

	/** The open Cinematic Viewport this handle names, or null when none is in that slot */
	TSharedPtr<SCinematicLevelViewport> Resolve() const;

	/** The slot's config key, which names the layout type, the viewport tab and the slot, such as OnePane.Viewport 1.Viewport0 */
	UPROPERTY(meta = (PythonReadOnly))
	FName SlotName;
};

/** Clipboard payloads for folders and the objects and tracks they contain. */
USTRUCT(meta = (ScriptType))
struct FMovieSceneFolderClipboardText
{
	GENERATED_BODY()

	/** Folder hierarchy accepted by PasteFoldersFromText. */
	UPROPERTY(VisibleAnywhere, Category = "Level Sequence Editor")
	FString FoldersExportedText;

	/** Contained bindings accepted by PasteBindingsFromText. */
	UPROPERTY(VisibleAnywhere, Category = "Level Sequence Editor")
	FString ObjectsExportedText;

	/** Contained tracks accepted by PasteTracksFromText. */
	UPROPERTY(VisibleAnywhere, Category = "Level Sequence Editor")
	FString TracksExportedText;
};

USTRUCT(BlueprintType)
struct FMovieSceneScriptingParams
{
	GENERATED_BODY()
		
	FMovieSceneScriptingParams() {}

	UPROPERTY(BlueprintReadWrite, Category = "Movie Scene")
	EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate;
};

// Helper struct for Binding Properties UI for locators.
USTRUCT()
struct FMovieSceneBindingPropertyInfo
{
	GENERATED_BODY()

	// Locator for the entry
	UPROPERTY(EditAnywhere, Category = "Default", meta=(AllowedLocators="Actor, UsdPrim", DisplayName="Actor"))
	FUniversalObjectLocator Locator;

	// Flags for how to resolve the locator
	UPROPERTY()
	ELocatorResolveFlags ResolveFlags = ELocatorResolveFlags::None;

	UPROPERTY(Instanced, VisibleAnywhere, Category = "Default", meta=(EditInline, AllowEditInlineCustomization, DisplayName="Custom Binding Type"))
	TObjectPtr<UMovieSceneCustomBinding> CustomBinding = nullptr;
};

// Helper UObject for editing arrays of locators for object bindings. A UObject instead of a UStruct because we need to support instanced sub objects
UCLASS()
class UMovieSceneBindingPropertyInfoList : public UObject
{
	GENERATED_BODY()
public:
	// List of locator info for a particular binding
	UPROPERTY(EditAnywhere, Category = "Binding Properties")
	TArray<FMovieSceneBindingPropertyInfo> Bindings;

	// The Sequencer that the Bindings are sourced from
	TWeakPtr<ISequencer> Sequencer;

	// The object binding that the Bindings are sourced from
	FGuid BindingGuid;
};

/**
* ULevelSequenceEditorSubsystem
* Subsystem for level sequence editor related utilities to scripts
*/
UCLASS(MinimalAPI)
class ULevelSequenceEditorSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/** List addressable nodes in tree order, including their current labels and types. Nodes that share a path with another node are omitted. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceOutlinerNodeHandle> GetOutlinerNodes() const;

	/** List the unique node paths in tree order; paths shared by several nodes are omitted. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FString> GetOutlinerPaths() const;

	/** Expand or collapse paths atomically. Missing or ambiguous paths raise an error. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API int32 SetNodesExpandedByPath(const TArray<FString>& Paths, bool bExpanded);

	/** Read expansion state; missing or ambiguous paths raise an error. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API bool IsNodeExpandedByPath(const FString& Path) const;

	/** Expand or collapse every row that has a path, including rows whose path is ambiguous, returning the number updated. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API int32 ExpandAllOutlinerNodes(bool bExpanded = true);

	/** Snapshot the whole hierarchy in tree order, with parent indices into the returned array. Entries whose path another node shares are flagged and cannot be resolved. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceOutlinerTreeNode> GetOutlinerTree() const;

	/** Get immediate children with a unique path, optionally matching a node type name. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceOutlinerNodeHandle> GetOutlinerChildren(const FLevelSequenceOutlinerNodeHandle& Node, const FString& TypeFilter = TEXT("")) const;

	/** Collect unique sections from these nodes and their descendants without changing selection. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<UMovieSceneSection*> GetSectionsForNodes(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes) const;

	/** Get selected nodes that have a unique path. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceOutlinerNodeHandle> GetOutlinerSelection() const;

	/** Clears selection when Nodes is empty. All handles must resolve before selection changes. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API bool SetOutlinerSelection(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API FString GetNodeLabel(const FLevelSequenceOutlinerNodeHandle& Node) const;

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API bool SetNodeExpanded(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, bool bExpanded);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API bool IsNodeExpanded(const FLevelSequenceOutlinerNodeHandle& Node) const;

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API bool SetNodeMuted(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, bool bMuted);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API bool SetNodeSolo(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, bool bSoloed);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceOutlinerNodeHandle> GetMutedNodes() const;

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceOutlinerNodeHandle> GetSoloedNodes() const;

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API bool SetNodeDeactivated(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, bool bDeactivated);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceOutlinerNodeHandle> GetDeactivatedNodes() const;

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API bool SetNodeLocked(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, bool bLocked);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceOutlinerNodeHandle> GetLockedNodes() const;

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API bool SetNodePinned(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, bool bPinned);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceOutlinerNodeHandle> GetPinnedNodes() const;

	/** Hide nodes from the outliner, or show nodes hidden this way again. Hiding a node hides its descendants with it. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API bool SetNodeHidden(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, const bool bHidden);

	/** Nodes hidden through SetNodeHidden, without the descendants hidden with them */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceOutlinerNodeHandle> GetHiddenNodes() const;

	/** Whether the node is hidden, through SetNodeHidden on it or on an ancestor */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API bool IsNodeHidden(const FLevelSequenceOutlinerNodeHandle& Node) const;

	/** Isolate nodes so the outliner shows only isolated nodes with their ancestors and descendants, or stop isolating them */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API bool SetNodeIsolated(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, const bool bIsolated);

	/** Nodes isolated through SetNodeIsolated, without the descendants shown with them */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceOutlinerNodeHandle> GetIsolatedNodes() const;

	/** Whether the node is isolated, through SetNodeIsolated on it or on an ancestor */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API bool IsNodeIsolated(const FLevelSequenceOutlinerNodeHandle& Node) const;

	/** Show every hidden and isolated node again, as the filter bar's Show All Tracks does */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API bool ShowAllNodes();

	/** The Sequencer Groups of the focused sequence, as the Group Manager lists them */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<UMovieSceneNodeGroup*> GetNodeGroups() const;

	/** Create a Sequencer Group in the focused sequence holding Nodes, which may be empty. Nodes must be folders, object bindings, tracks or track rows, as the Group Manager offers. Name is stored without surrounding whitespace and must not be blank. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API UMovieSceneNodeGroup* CreateNodeGroup(const FName Name, const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes);

	/** Delete a Sequencer Group of the focused sequence */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void DeleteNodeGroup(UMovieSceneNodeGroup* const Group);

	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API FName GetNodeGroupName(UMovieSceneNodeGroup* const Group) const;

	/** Rename a Sequencer Group of the focused sequence. Name is stored without surrounding whitespace and must not be blank. Renaming to the current name changes nothing. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void SetNodeGroupName(UMovieSceneNodeGroup* const Group, const FName Name);

	/** The members of a Sequencer Group that the outliner currently shows with a unique path, in tree order */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceOutlinerNodeHandle> GetNodeGroupNodes(UMovieSceneNodeGroup* const Group) const;

	/** Every node path stored in a Sequencer Group, in stored order, including paths of nodes the outliner no longer shows */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FString> GetNodeGroupPaths(UMovieSceneNodeGroup* const Group) const;

	/** Add folders, object bindings, tracks or track rows to a Sequencer Group of the focused sequence, as the Group Manager offers. A node already in the group stays in it once. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void AddNodesToNodeGroup(UMovieSceneNodeGroup* const Group, const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes);

	/** Remove nodes from a Sequencer Group of the focused sequence. A node that is not in the group is left alone. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void RemoveNodesFromNodeGroup(UMovieSceneNodeGroup* const Group, const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes);

	/** Remove stored node paths from a Sequencer Group of the focused sequence without resolving them, so paths of deleted nodes can be cleared. A path that is not in the group is left alone. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void RemoveNodePathsFromNodeGroup(UMovieSceneNodeGroup* const Group, const TArray<FString>& Paths);

	/** Filter the outliner to the members of a Sequencer Group, as the Group Manager's filter toggle does, or stop filtering on it. The filter is editor state and is not saved with the sequence. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void SetNodeGroupFilterEnabled(UMovieSceneNodeGroup* const Group, const bool bEnabled);

	/** Whether the outliner is filtered to the members of a Sequencer Group */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API bool IsNodeGroupFilterEnabled(UMovieSceneNodeGroup* const Group) const;

	/** Sort every node by type and then by label, discarding stored sorting orders, as Sequencer's Sort All Nodes command does */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void SortAllNodes();

	/**
	 * Sort nodes among their siblings by the start of their earliest section, as the outliner's Sort by Start Time does, storing the
	 * result in their sorting orders. A folder in Nodes has its children sorted too. A node in Nodes with a descendant also in Nodes
	 * keeps its place, an unbounded section starts at its first key, and a node with no start, such as one with no sections or keys,
	 * counts as frame 0. Raises for a node that cannot be sorted, such as a channel row, and for a node under a binding, whose children
	 * keep their type and label order.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void SortNodesByStartTime(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, const bool bDescending = false);

	/**
	 * Place nodes among their siblings in the order given, as the outliner's Sort by Selection Order does, storing the result in their
	 * sorting orders. A node in Nodes with a descendant also in Nodes keeps its place. Raises for a node that cannot be sorted, such as
	 * a channel row, and for a node under a binding, whose children keep their type and label order.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void ReorderNodes(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes);

	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;
	virtual bool UsesInstanceDispatch() const override { return true; }
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;
	UE_API virtual TArray<FName> GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;

	UE_API void OnSequencerCreated(TSharedRef<ISequencer> InSequencer);

	UE_API void OnSequencerClosed(TSharedRef<ISequencer> InSequencer);

	/** Resolve a binding in the active editor's focused sequence context. Cross-sequence bindings require unique instances in the root hierarchy. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<UObject*> GetBoundObjectsForBinding(const FMovieSceneBindingProxy& Binding);

	/** Discard the pre-animated state the open Sequencer holds for the objects these bindings resolve to and their
	 * sub-objects, so removing their tracks or bindings afterwards leaves the objects at their current animated values,
	 * as the outliner's Delete and Keep State does. Raises, and discards nothing, when no sequence is open, a binding
	 * does not exist in its level sequence, or its sequence is not in the open sequence's hierarchy. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void DiscardPreAnimatedState(const TArray<FMovieSceneBindingProxy>& Bindings);

	/** Add all actors in the Sequencer playback world whose labels match the supplied names. Raises an error when no actors match. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API TArray<FMovieSceneBindingProxy> AddActorsByName(const TArray<FString>& ActorNames);

	/** Wait for a complete editor world tick after this call. TimeoutSeconds must be positive. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* WaitForEvaluationAsync(double TimeoutSeconds = 10.0);

	/** List the worlds and actors the open Level Sequence editor can evaluate in, as its world picker does. Raises when no Level Sequence editor is open. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API TArray<FLevelSequencePlaybackContextOption> GetPlaybackContextOptions();

	/** Get the world and actor the open Level Sequence editor currently evaluates in. Raises when no Level Sequence editor is open. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API FLevelSequencePlaybackContextOption GetPlaybackContext();

	/**
	 * Evaluate the open Level Sequence editor in World, previewing through Client, which must match one of
	 * GetPlaybackContextOptions. The choice lasts until PIE starts or ends, the map changes, or a world is added or
	 * removed; then the editor chooses automatically again. It applies from the next evaluation (see WaitForEvaluationAsync).
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void SetPlaybackContext(UWorld* World, AActor* Client = nullptr);

	/** Let the open Level Sequence editor choose its world automatically again, from the auto-bind to PIE and Simulate settings. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void ResetPlaybackContext();

	/** Open a sequence and wait for its first editor world evaluation. Fails for sequences hidden from scripting in this editor. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* OpenLevelSequenceAsync(ULevelSequence* Sequence);

	/** Close the current sequence and wait for the editor world to tick. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* CloseLevelSequenceAsync();

	/** Refresh the current sequence and wait for the editor world to tick. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* RefreshCurrentLevelSequenceAsync();

	/** Start playback and wait for the editor world to evaluate. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* PlayAsync();

	/** Pause playback and wait for the stopped pose to evaluate. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* PauseAsync();

	/** Move the global playhead to a frame of the root sequence, in its display rate, after pending structure changes settle, then wait for the pose to evaluate. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* SetPlayheadFrameAsync(int32 Frame);

	/** Evaluate the current sequence and wait for bound skeletal meshes to refresh. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* ForceUpdateAsync();

	/** Restore captured pre-animated state and wait for the editor world to tick. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* RestorePreAnimatedStateAsync();

	/** Set camera-cut viewport locking and wait for evaluation. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* SetLockCameraCutToViewportAsync(bool bLock);

	/**
	 * Play to a frame of the focused sequence, in its local display-rate time, and wait for the final pose.
	 * Fails if playback stops at another frame. Pauses playback and fails if the focused sequence changes,
	 * the tool call is canceled, or playback is still running after TimeoutSeconds (for example in loop mode).
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* PlayToFrameAsync(int32 Frame, double TimeoutSeconds = 120.0);

	/** Focus a sub-sequence and wait for its editor world evaluation. Fails for sub-sequences hidden from scripting in this editor. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* FocusLevelSequenceAsync(UMovieSceneSubSection* SubSection);

	/** Focus the parent sequence and wait for its editor world evaluation. Fails when the parent is hidden from scripting in this editor. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API UAsyncFunctionResultVoid* FocusParentSequenceAsync();

	/** Set the network mode the active Sequencer's root sequence emulates during playback and recompile to match. Raises when no Sequencer is open or the mask is None. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void SetEmulatedNetworkMask(const EMovieSceneServerClientMask NetworkMask);

	/** Set the network mode the active Sequencer's root sequence emulates during playback and wait for evaluation. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API UAsyncFunctionResultVoid* SetEmulatedNetworkMaskAsync(const EMovieSceneServerClientMask NetworkMask);

	/** The network mode the active Sequencer's root sequence emulates during playback. Session state; not saved with the sequence. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API EMovieSceneServerClientMask GetEmulatedNetworkMask() const;

	/** Retrieve the scripting layer */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor")
	UE_API USequencerModuleScriptingLayer* GetScriptingLayer();

	/** Retrieve the curve editor */
	UFUNCTION(BlueprintPure, Category = "Level Sequence Editor")
	UE_API USequencerCurveEditorObject* GetCurveEditor();

	/** Open the Curve Editor for the active Sequencer. Requires an active Sequencer. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void OpenCurveEditor();

	/** Close the Curve Editor for the active Sequencer. Requires an active Sequencer. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void CloseCurveEditor();

	/** Report whether the active Sequencer's Curve Editor is open. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API bool IsCurveEditorOpen();

	/** Return channel proxies containing selected Curve Editor keys. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API TArray<FSequencerChannelProxy> GetCurveEditorChannelsWithSelectedKeys();

	/** Return selected key indices for a channel proxy in the active Curve Editor. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API TArray<int32> GetCurveEditorSelectedKeys(const FSequencerChannelProxy& Channel);

	/** Add the specified key indices to the active Curve Editor selection. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void SelectCurveEditorKeys(const FSequencerChannelProxy& Channel, const TArray<int32>& Indices);

	/** Clear the active Curve Editor's selected keys. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void EmptyCurveEditorSelection();

	/** Show or hide a channel's curve in the active Curve Editor. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void ShowCurve(const FSequencerChannelProxy& Channel, bool bShowCurve);

	/** Report whether a channel's curve is displayed in the active Curve Editor. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API bool IsCurveShown(const FSequencerChannelProxy& Channel);

	/** Set how the active Sequencer's Curve Editor lays out its curves. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void SetCurveEditorViewMode(const ESequencerCurveEditorViewMode ViewMode);

	/** Report how the active Sequencer's Curve Editor lays out its curves. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API ESequencerCurveEditorViewMode GetCurveEditorViewMode();

	/** Frame the active Sequencer's open Curve Editor on its time bounds and the values of every curve shown. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void FrameAllCurves();

	/** Frame the keys selected in the active Sequencer's open Curve Editor. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void FrameCurveEditorSelection();

	/** Buffer a copy of the curves selected in the active Sequencer's open Curve Editor tree or by their keys */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void BufferCurves();

	/** Apply the buffered curves onto the selected curves of the active Sequencer's open Curve Editor */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void ApplyBufferedCurves();

	/** Apply the buffered curves as ApplyBufferedCurves does, and buffer each selected curve's previous keys */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void SwapBufferedCurves();

	/** Return the number of curves buffered in the active Sequencer's Curve Editor */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API int32 GetNumBufferedCurves();

	/** Pin or unpin a channel's curve in the active Sequencer's open Curve Editor tree, as the pin button on the channel's row does (for every section on that track row). */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void PinCurve(const FSequencerChannelProxy& Channel, bool bPin);

	/** Report whether a channel's curve is pinned in the active Sequencer's Curve Editor. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API bool IsCurvePinned(const FSequencerChannelProxy& Channel);

	/** Return the channels whose curves are pinned in the active Sequencer's Curve Editor. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API TArray<FSequencerChannelProxy> GetCurveEditorPinnedChannels();

	/** Expand every item in the active Sequencer's open Curve Editor tree. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void ExpandAllCurveEditorNodes();

	/** Collapse every item in the active Sequencer's open Curve Editor tree. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void CollapseAllCurveEditorNodes();

	/** Sort the items of the active Sequencer's open Curve Editor tree. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void SortAllCurveEditorNodes();

	/**
	 * Set the culture, such as "fr", whose localized sounds and animations this sequence's own sections preview in the
	 * editor. Only each section's own asset is swapped, not the waves a cue or MetaSound references. Sub-sequences keep their
	 * own setting. An empty culture clears it. The setting is not saved with the sequence and is not part of undo.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void SetPreviewLanguage(UMovieSceneSequence* Sequence, const FString& Culture);

	/** The culture this sequence previews localized assets in, or empty when its sections preview their unlocalized assets. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API FString GetPreviewLanguage(UMovieSceneSequence* Sequence);

	/**
	 * Apply a Curve Editor filter (e.g. /Script/CurveEditor.CurveEditorEulerFilter) to the selected keys in the active
	 * Curve Editor, or to every visible curve when no keys are selected. Requires an active, writable Sequencer with an
	 * open Curve Editor, and a concrete subclass of CurveEditorFilterBase.
	 *
	 * FilterSettings overrides the settings the filter panel shows, keyed by property name with nested struct members
	 * joined by '.', e.g. {"Tolerance": "0.5"} or {"SmartReduceParams.TolerancePercentage": "10"}. Settings not listed
	 * keep the filter's current defaults, which include any changes made in the filter panel, so an empty map uses them
	 * all. Like selecting the filter in the panel, this first initializes those defaults for the active Sequencer, so
	 * Bake's interval and range follow its rates when they have changed.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void ApplyCurveEditorFilter(TSubclassOf<UCurveEditorFilterBase> FilterClass, const TMap<FName, FString>& FilterSettings);

	/** Whether the active Sequencer limits viewport selection to the objects it binds, as its Limit Viewport Selection
	 * toggle shows. Raises when no level sequence is open in Sequencer, the sequence is hidden from scripting, or the host
	 * does not support limiting selection. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	UE_API bool IsViewportSelectionLimited() const;

	/** Limit viewport selection to the objects the active Sequencer binds, or lift the limit, like its Limit Viewport
	 * Selection toggle. Raises when no level sequence is open in Sequencer, the sequence is hidden from scripting, or the
	 * host does not support limiting selection. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API void SetViewportSelectionLimited(const bool bLimited);

	/** Called when the global time changes in the active sequencer */
	UPROPERTY(BlueprintAssignable, Category = "Level Sequence Editor")
	FOnLevelSequenceGlobalTimeChanged OnGlobalTimeChanged;

	/** Called when the active sequencer begins playing */
	UPROPERTY(BlueprintAssignable, Category = "Level Sequence Editor")
	FOnLevelSequencePlayEvent OnPlayEvent;

	/** Called when the active sequencer stops playing */
	UPROPERTY(BlueprintAssignable, Category = "Level Sequence Editor")
	FOnLevelSequenceStopEvent OnStopEvent;

	/** Called when the active sequencer toggles recording */
	UPROPERTY(BlueprintAssignable, Category = "Level Sequence Editor")
	FOnLevelSequenceRecordEvent OnRecordEvent;

	/** Called when the user begins scrubbing in the active sequencer */
	UPROPERTY(BlueprintAssignable, Category = "Level Sequence Editor")
	FOnLevelSequenceBeginScrubbingEvent OnBeginScrubbingEvent;

	/** Called when the user ends scrubbing in the active sequencer */
	UPROPERTY(BlueprintAssignable, Category = "Level Sequence Editor")
	FOnLevelSequenceEndScrubbingEvent OnEndScrubbingEvent;

	/** Add existing actors to Sequencer. Tracks will be automatically added based on default track settings. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API TArray<FMovieSceneBindingProxy> AddActors(const TArray<AActor*>& Actors);

	/** Add a new binding to this sequence that will spawn the specified object. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	UE_API FMovieSceneBindingProxy AddSpawnableFromInstance(UMovieSceneSequence* Sequence, UObject* ObjectToSpawn);

	/** Add a new binding to this sequence that will spawn the specified class. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	UE_API FMovieSceneBindingProxy AddSpawnableFromClass(UMovieSceneSequence* Sequence, UClass* ClassToSpawn);

	/**
	 * Create a cine camera actor and add it to Sequencer. When bSpawnable is false and the Sequencer supports Replaceable
	 * bindings, the camera becomes a Replaceable binding whose actor exists only in the editor preview, so it does not render
	 * in Movie Render Queue or PIE without a binding override. Use CreateCameraBinding for a camera placed in the level as a
	 * plain possessable.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	UE_API FMovieSceneBindingProxy CreateCamera(bool bSpawnable, ACineCameraActor*& OutActor);

	/**
	 * Create a cine camera in the active Sequencer and return its binding. A spawnable camera is owned by the sequence.
	 * Otherwise the camera is a CineCameraActor placed in the level and bound as a plain possessable, so it renders in
	 * Movie Render Queue and PIE without a binding override.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMovieSceneBindingProxy CreateCameraBinding(bool bSpawnable);

	/** 
	* Convert to spawnable. If there are multiple objects assigned to the possessable, multiple spawnables will be created. 
	* For level sequences, the bindings created will be custom bindings of type UMovieSceneSpawnableActorBinding.
	*/
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API TArray<FMovieSceneBindingProxy> ConvertToSpawnable(const FMovieSceneBindingProxy& ObjectBinding);

	/** Convert to possessable. If there are multiple objects assigned to the spawnable. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API FMovieSceneBindingProxy ConvertToPossessable(const FMovieSceneBindingProxy& ObjectBinding);

	/** Convert to a custom binding of the given binding type. Raises an error when the binding cannot be converted, including when it already uses that type. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API FMovieSceneBindingProxy ConvertToCustomBinding(const FMovieSceneBindingProxy& ObjectBinding, UPARAM(meta = (AllowAbstract = "false")) TSubclassOf<UMovieSceneCustomBinding> BindingType);

	/** In the case that the given binding proxy holds custom bindings, returns an array of the binding objects so properties can be accessed. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Read"))
	UE_API TArray<UMovieSceneCustomBinding*> GetCustomBindingObjects(const FMovieSceneBindingProxy& ObjectBinding);

	/** Returns all of the bindings in the sequence of the given custom type. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Read"))
	UE_API TArray<FMovieSceneBindingProxy> GetCustomBindingsOfType(TSubclassOf<UMovieSceneCustomBinding> CustomBindingType);

	/* Returns the custom binding type for the given binding, or nullptr for possessables*/
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Read"))
	UE_API TSubclassOf<UMovieSceneCustomBinding> GetCustomBindingType(const FMovieSceneBindingProxy& ObjectBinding);

	/* Sets the actor class for the spawnable or replaceable template, in the case those binding types support templates. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API bool ChangeActorTemplateClass(const FMovieSceneBindingProxy& ObjectBinding, TSubclassOf<AActor> ActorClass);

	/* Save the default state of the spawnable. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API void SaveDefaultSpawnableState(const FMovieSceneBindingProxy& ObjectBinding);

	/** 
	 * Copy folders 
	 * The copied folders will be saved to the clipboard as well as assigned to the ExportedText string. 
	 * The ExportedTest string can be used in conjunction with PasteFolders if, for example, pasting copy/pasting multiple 
	 * folders without relying on a single clipboard. 
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	UE_API void CopyFolders(const TArray<UMovieSceneFolder*>& Folders, FString& FoldersExportedText, FString& ObjectsExportedText, FString& TracksExportedText);

	/** Copy folders of the focused sequence to the clipboard and return all three text payloads. Raises when no Sequencer is open or a folder belongs elsewhere. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMovieSceneFolderClipboardText CopyFoldersToText(const TArray<UMovieSceneFolder*>& Folders);

	UE_DEPRECATED(5.5, "CopyFolders now gathers objects and tracks within the folders. Please use CopyFolders that outputs ObjectsExportedText and TracksExportedText")
	UE_API void CopyFolders(const TArray<UMovieSceneFolder*>& Folders, FString& FoldersExportedText);

	/** 
	 * Paste folders 
	 * Paste folders from the given TextToImport string (used in conjunction with CopyFolders). 
	 * If TextToImport is empty, the contents of the clipboard will be used.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	UE_API bool PasteFolders(const FString& TextToImport, FMovieScenePasteFoldersParams PasteFoldersParams, TArray<UMovieSceneFolder*>& OutFolders);

	/**
	 * Copy sections
	 * The copied sections will be saved to the clipboard as well as assigned to the ExportedText string.
	 * The ExportedTest string can be used in conjunction with PasteSections if, for example, pasting copy/pasting multiple
	 * sections without relying on a single clipboard.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	UE_API void CopySections(const TArray<UMovieSceneSection*>& Sections, FString& ExportedText);

	/** Copy sections to the clipboard and return the text accepted by PasteSectionsFromText. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FString CopySectionsToText(const TArray<UMovieSceneSection*>& Sections);

	/**
	 * Paste sections
	 * Paste sections from the given TextToImport string (used in conjunction with CopySections).
	 * If TextToImport is empty, the contents of the clipboard will be used.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	UE_API bool PasteSections(const FString& TextToImport, FMovieScenePasteSectionsParams PasteSectionsParams, TArray<UMovieSceneSection*>& OutSections);

	/**
	 * Copy tracks
	 * The copied tracks will be saved to the clipboard as well as assigned to the ExportedText string.
	 * The ExportedTest string can be used in conjunction with PasteTracks if, for example, pasting copy/pasting multiple
	 * tracks without relying on a single clipboard.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	UE_API void CopyTracks(const TArray<UMovieSceneTrack*>& Tracks, FString& ExportedText);

	/** Copy tracks to the clipboard and return the text accepted by PasteTracksFromText. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FString CopyTracksToText(const TArray<UMovieSceneTrack*>& Tracks);

	/**
	 * Paste tracks
	 * Paste tracks from the given TextToImport string (used in conjunction with CopyTracks).
	 * If TextToImport is empty, the contents of the clipboard will be used.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	UE_API bool PasteTracks(const FString& TextToImport, FMovieScenePasteTracksParams PasteTracksParams, TArray<UMovieSceneTrack*>& OutTracks);

	/**
	 * Copy bindings
	 * The copied bindings will be saved to the clipboard as well as assigned to the ExportedText string.
	 * The ExportedTest string can be used in conjunction with PasteBindings if, for example, pasting copy/pasting multiple
	 * bindings without relying on a single clipboard.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	UE_API void CopyBindings(const TArray<FMovieSceneBindingProxy>& Bindings, FString& ExportedText);

	/** Copy bindings of the focused sequence to the clipboard and return the text accepted by PasteBindingsFromText. Raises when no Sequencer is open or a binding belongs elsewhere. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FString CopyBindingsToText(const TArray<FMovieSceneBindingProxy>& Bindings);

	/**
	 * Paste bindings
	 * Paste bindings from the given TextToImport string (used in conjunction with CopyBindings).
	 * If TextToImport is empty, the contents of the clipboard will be used.
	 */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	UE_API bool PasteBindings(const FString& TextToImport, FMovieScenePasteBindingsParams PasteBindingsParams, TArray<FMovieSceneBindingProxy>& OutObjectBindings);

	/** Paste bindings and return the new objects, raising a script error if nothing was pasted. Empty text uses the clipboard. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API TArray<FMovieSceneBindingProxy> PasteBindingsFromText(const FString& TextToImport, FMovieScenePasteBindingsParams PasteBindingsParams);

	/** Paste tracks and return the new objects, raising a script error if nothing was pasted. Empty text uses the clipboard. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API TArray<UMovieSceneTrack*> PasteTracksFromText(const FString& TextToImport, FMovieScenePasteTracksParams PasteTracksParams);

	/** Paste sections and return the new objects, raising a script error if nothing was pasted. Empty text uses the clipboard. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API TArray<UMovieSceneSection*> PasteSectionsFromText(const FString& TextToImport, FMovieScenePasteSectionsParams PasteSectionsParams);

	/** Paste folders and return the new objects, raising a script error if nothing was pasted. Empty text uses the clipboard. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode="Write"))
	UE_API TArray<UMovieSceneFolder*> PasteFoldersFromText(const FString& TextToImport, FMovieScenePasteFoldersParams PasteFoldersParams);

	/** Snap sections to timeline using source timecode */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	UE_API void SnapSectionsToTimelineUsingSourceTimecode(const TArray<UMovieSceneSection*>& Sections);

	/** Sync section using source timecode */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor")
	UE_API void SyncSectionsUsingSourceTimecode(const TArray<UMovieSceneSection*>& Sections);

	/** Bake transform */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode="Write"))
	UE_API bool BakeTransformWithSettings(const TArray<FMovieSceneBindingProxy>& ObjectBindings, const FBakingAnimationKeySettings& InSettings, const FMovieSceneScriptingParams& Params = FMovieSceneScriptingParams());

	/** Attempts to automatically fix up broken actor references in the current scene */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API void FixActorReferences();

	/** Assigns the given actors to the binding */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API void AddActorsToBinding(const TArray<AActor*>& Actors, const FMovieSceneBindingProxy& ObjectBinding);

	/** Replaces the binding with the given actors */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API void ReplaceBindingWithActors(const TArray<AActor*>& Actors, const FMovieSceneBindingProxy& ObjectBinding);

	/** Removes the given actors from the binding. Raises an error when the list is empty or any actor is not bound to it. */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API void RemoveActorsFromBinding(const TArray<AActor*>& Actors, const FMovieSceneBindingProxy& ObjectBinding);

	/** Remove all bound actors from this track */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API void RemoveAllBindings(const FMovieSceneBindingProxy& ObjectBinding);

	/** Remove missing objects bound to this track */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API void RemoveInvalidBindings(const FMovieSceneBindingProxy& ObjectBinding);

	/** Rebind the component binding to the requested component */
	UFUNCTION(BlueprintCallable, Category = "Level Sequence Editor", meta = (AICallable, AIAccessMode = "Write"))
	UE_API void RebindComponent(const TArray<FMovieSceneBindingProxy>& ComponentBindings, const FName& ComponentName);

	// Refreshes the binding details when the bindings change in the menu
	UE_API void RefreshBindingDetails(IDetailsView* DetailsView, FGuid ObjectBindingID);

	// Refreshes the track row metadata details when the track row metadata changes in the menu
	UE_API void RefreshTrackRowMetadataDetails(IDetailsView* DetailsView);

	/** Whether a level editor viewport is currently a Cinematic Viewport */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API bool IsCinematicViewportOpen() const;

	/** Switch the active level editor viewport to the Cinematic Viewport type unless one is already open, which
	 * persists in the editor layout like the menu's choice. Raises when the active viewport cannot change type. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void OpenCinematicViewport();

	/** Switch every Cinematic Viewport back to the type its slot had before OpenCinematicViewport switched it, or to
	 * the default level viewport type, which persists in the editor layout like the menu's choice */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void CloseCinematicViewport();

	/** The Cinematic Viewports the level editor shows, in its viewport order, by tab then slot */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FLevelSequenceCinematicViewport> GetOpenCinematicViewports() const;

	/** The active Cinematic Viewport, or the first one in the level editor's viewport order, by tab then slot, when
	 * the active viewport is not one. Raises when none is open. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API FLevelSequenceCinematicViewport GetActiveCinematicViewport() const;

	/** Names of the composition overlays a Cinematic Viewport shows one of at a time, such as Grid3x3 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FName> GetFilmOverlayNames() const;

	/** The composition overlay of a Cinematic Viewport, or None when it shows none. Raises when the viewport is not open. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API FName GetFilmOverlay(const FLevelSequenceCinematicViewport& Viewport) const;

	/** Show one of GetFilmOverlayNames in a Cinematic Viewport, or None for no composition overlay. Raises when the
	 * viewport is not open or the name is unknown. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void SetFilmOverlay(const FLevelSequenceCinematicViewport& Viewport, const FName OverlayName);

	/** Names of the frame overlays, such as TitleSafe and LetterBox, any number of which every Cinematic Viewport shows at once */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FName> GetFilmOverlayFrameNames() const;

	/** Whether a frame overlay is enabled. Raises when the name is unknown. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API bool IsFilmOverlayFrameEnabled(const FName FrameName) const;

	/** Enable or disable a frame overlay, which every Cinematic Viewport shows while it is enabled. Raises when the name is unknown. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void SetFilmOverlayFrameEnabled(const FName FrameName, const bool bEnabled);

	/** The frame overlays currently enabled */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FName> GetEnabledFilmOverlayFrames() const;

	/** The tint a Cinematic Viewport applies to the composition overlay it shows. Raises when the viewport is not open. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API FLinearColor GetFilmOverlayTint(const FLevelSequenceCinematicViewport& Viewport) const;

	/** Set the tint a Cinematic Viewport applies to the composition overlay it shows, like the Film Overlay menu's
	 * tint control. Raises when the viewport is not open. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void SetFilmOverlayTint(const FLevelSequenceCinematicViewport& Viewport, const FLinearColor& Tint);

	/** The color a frame overlay draws with. Raises when the name is unknown. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API FLinearColor GetFilmOverlayFrameTint(const FName FrameName) const;

	/** Set the color a frame overlay draws with. Raises when the name is unknown. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void SetFilmOverlayFrameTint(const FName FrameName, const FLinearColor& Tint);

	/** The inset of a safe frame overlay as a percentage of the viewport. Raises when the name is not a safe frame. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API int32 GetSafeFrameSize(const FName FrameName) const;

	/** Set the inset of a safe frame overlay, from 1 to 99 percent of the viewport. Raises when the name is not
	 * a safe frame or the size is out of range. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void SetSafeFrameSize(const FName FrameName, const int32 SizePercentage);

	/** The width and height terms of the ratio the LetterBox frame overlay masks the viewport to, as X and Y, as the Film Overlay menu shows them */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API FVector2D GetLetterboxAspectRatio() const;

	/** Set the width and height terms of the ratio the LetterBox frame overlay masks the viewport to. Raises when either term is outside the range the Film Overlay menu accepts. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void SetLetterboxAspectRatio(const float Width, const float Height);

	/**
	 * Redraw the thumbnails of sections that draw them, such as shot and camera cut sections, as a section's Refresh
	 * thumbnails action does. Raises, redrawing nothing, when no Level Sequence is open, for a null section, for a
	 * section the active Sequencer does not show and for a section without thumbnails.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void RefreshThumbnails(const TArray<UMovieSceneSection*>& Sections);

private:

	// Used by binding properties menu
	struct FBindingPropertiesNotifyHook : FNotifyHook
	{
		UMovieSceneSequence* ObjectToModify = nullptr;
		FBindingPropertiesNotifyHook() {}

		FBindingPropertiesNotifyHook(UMovieSceneSequence* InObjectToModify) : ObjectToModify(InObjectToModify) {}

		virtual void NotifyPreChange(FProperty* PropertyAboutToChange) override;
		virtual void NotifyPostChange(const FPropertyChangedEvent& PropertyChangedEvent, FProperty* PropertyThatChanged) override;
	};

	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneBindingPropertyInfoList>> BindingPropertyInfoLists;

	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneTrackRowMetadataHelper>> TrackRowMetadataHelperList;
	
	FBindingPropertiesNotifyHook NotifyHook;

private:

	UE_API void AddBindingDetailCustomizations(TSharedRef<IDetailsView> DetailsView, TSharedPtr<ISequencer> ActiveSequencer, FGuid BindingGuid);
	UE_API void AddTrackRowMetadataCustomizations(TSharedRef<IDetailsView> DetailsView, TSharedPtr<ISequencer> ActiveSequencer, UMovieSceneSequence* Sequence);
	UE_API void OnTrackRowMetadataMenuBeingDestroyed(const TSharedRef<IMenu>& Menu, TSharedRef<IDetailsView> DetailsView);

	UE_API TSharedPtr<ISequencer> GetActiveSequencer() const;

	/** The playback context of the active Level Sequence editor, or null after raising a scripting error. */
	TSharedPtr<FLevelSequencePlaybackContext> GetActivePlaybackContext();

	/**
	 * The active Level Sequence editor's Curve Editor, or null after raising a scripting error. Validates the same
	 * Sequencer GetCurveEditor resolves, so with several Level Sequence editors open the checks and the edit agree.
	 * Operations that change keys pass bRequireWritable to also require the focused sequence to be writable.
	 */
	USequencerCurveEditorObject* GetActiveCurveEditorOrReport(const TCHAR* Operation, bool bRequireWritable = false);

	FLevelSequencePlaybackContextOption MakePlaybackContextOption(UWorld* World, IMovieScenePlaybackClient* Client) const;

	UE_API void RebindComponentInternal(const FName& ComponentName);

	UE_API void AddBindingPropertiesMenu(FMenuBuilder& MenuBuilder);
	
	UE_API void FillDirectorBlueprintBindingSubMenu(FMenuBuilder& MenuBuilder, TSharedRef<ISequencer> Sequencer, const TArray<FSequencerChangeBindingInfo>& BindingsToChange, bool bConvert, TFunction<void()> OnBindingChanged, const TSubclassOf<UMovieSceneCustomBinding>& CustomBindingType);
	UE_API void PopulateQuickBindSubMenu(FMenuBuilder& MenuBuilder, TSharedRef<ISequencer> Sequencer, const TArray<FSequencerChangeBindingInfo>& BindingsToChange, bool bConvert, TFunction<void()> OnBindingChanged, const TSubclassOf<UMovieSceneCustomBinding>& CustomBindingType);
	UE_API void FillBindingClassSubMenu(FMenuBuilder& MenuBuilder, TSharedRef<ISequencer> Sequencer, const TArray<FSequencerChangeBindingInfo>& BindingsToChange, bool bConvert, TFunction<void()> OnBindingChanged, const TArray<const TSubclassOf<UMovieSceneCustomBinding>>& UserCustomBindingTypes);
	UE_API void ChangeBindingTypes(const TSharedRef<ISequencer>& InSequencer
		, const TArray<FSequencerChangeBindingInfo>& InBindingsToChange
		, TFunction<FMovieScenePossessable* (FGuid, int32)> InDoChangeType
		, TFunction<void()> InOnBindingChanged);

	UE_API void AddTrackRowMetadataMenu(FMenuBuilder& MenuBuilder);
public:
	UE_API void AddBindingPropertiesSidebar(FMenuBuilder& MenuBuilder);

	UE_API TSharedRef<SWidget> BuildBindingPropertiesDetailsWidget(TSharedRef<ISequencer> Sequencer, FGuid ObjectBindingID);
	UE_API void RefreshBindingDetails(TSharedRef<ISequencer> Sequencer, IDetailsView* DetailsView, FGuid ObjectBindingID);

	/* Creates a menu for changing or converting a binding type. If bConvert is true, it will only show types that state they are able to be converted to from the passed in bindings
	and will attempt to convert them. If bConvert is false, it will change the binding type and reset to a default binding of that type.*/
	UE_API void AddChangeBindingTypeMenu(FMenuBuilder& MenuBuilder, TSharedRef<ISequencer> Sequencer, const TArray<FSequencerChangeBindingInfo>& BindingsToChange, bool bConvert, TFunction<void()> OnBindingChanged);

	/** Add the default movie scene tracks for the given actor to its binding in the sequencer's focused sequence. */
	UE_API void AddDefaultTracksForActor(TSharedRef<ISequencer> InSequencer, AActor& Actor, const FGuid Binding);

private:
	void OnFinishedChangingLocators(const FPropertyChangedEvent& PropertyChangedEvent, TWeakPtr<ISequencer> WeakSequencer, TSharedRef<IDetailsView> DetailsView, FGuid ObjectBindingID);

	UE_API void OnFinishedChangingTrackRowMetadata(const FPropertyChangedEvent& PropertyChangedEvent, TSharedRef<IDetailsView> DetailsView);

	UE_API void GetRebindComponentNames(TArray<FName>& OutComponentNames);
	UE_API void RebindComponentMenu(FMenuBuilder& MenuBuilder);

	UMovieSceneBindingPropertyInfoList* GetBindingPropertyInfoList(TSharedRef<ISequencer> Sequencer, FGuid ObjectBindingID);

	UE_API void CreatePlaybackDelegates(TSharedRef<ISequencer> InSequencer);

	void HandleGlobalTimeChanged();
	void HandlePlayEvent();
	void HandleStopEvent();
	void HandleRecordEvent();
	void HandleBeginScrubbingEvent();
	void HandleEndScrubbingEvent();

	struct FSequencerPlaybackDelegateHandles
	{
		FDelegateHandle GlobalTimeChanged;
		FDelegateHandle PlayEvent;
		FDelegateHandle StopEvent;
		FDelegateHandle RecordEvent;
		FDelegateHandle BeginScrubbing;
		FDelegateHandle EndScrubbing;
	};
	TMap<TWeakPtr<ISequencer>, FSequencerPlaybackDelegateHandles> SequencerPlaybackDelegateHandles;

	FDelegateHandle OnSequencerCreatedHandle;

	UMovieSceneLanguagePreviewDecoration* ApplyPreviewLanguage(UMovieScene& MovieScene, const FString& CultureName);
	void TrackPreviewLanguage(UMovieScene& MovieScene, UMovieSceneLanguagePreviewDecoration& Decoration, bool bCleared);
	void RemovePreviewLanguageBeforeSave(UObject* Object, FObjectPreSaveContext SaveContext);
	void RestorePreviewLanguagesAfterSave(const FString& PackageFileName, UPackage* Package, FObjectPostSaveContext SaveContext);

	/** Puts back preview decorations that a save took off and didn't restore, or that an undo or redo added or removed. */
	void RestorePreviewLanguages();

	/** Preview decorations taken off movie scenes for a save. Held here, since nothing else references them until restored. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMovieSceneLanguagePreviewDecoration>> PreviewLanguagesBeingSaved;

	struct FTrackedPreviewLanguage
	{
		TWeakObjectPtr<UMovieSceneLanguagePreviewDecoration> Decoration;
		bool bCleared = false;
	};

	/**
	 * The preview decoration script last set or cleared on each movie scene. An undo can restore a decoration list from
	 * before either happened, so the decoration itself is kept, along with any language the menu has since chosen.
	 */
	TMap<TWeakObjectPtr<UMovieScene>, FTrackedPreviewLanguage> TrackedPreviewLanguages;

	TSharedPtr<FEditorUndoClient> PreviewLanguageUndoClient;
	FTSTicker::FDelegateHandle PreviewLanguageRestoreTicker;
	FDelegateHandle OnObjectPreSaveHandle;
	FDelegateHandle OnPackageSavedHandle;

	/* List of sequencers that have been created */
	TArray<TWeakPtr<ISequencer>> Sequencers;

	/** The viewport type each slot had before OpenCinematicViewport switched it, by the slot's config key, for CloseCinematicViewport to restore */
	TMap<FName, FName> PreviousViewportTypes;

	/* Map of curve editors with their sequencers*/
	TMap<TWeakPtr<ISequencer>, TObjectPtr<USequencerCurveEditorObject>> CurveEditorObjects;
	/* property array of the curve editors*/
	UPROPERTY()
	TArray<TObjectPtr<USequencerCurveEditorObject>> CurveEditorArray;

	TSharedPtr<FExtender> RebindComponentMenuExtender;
	TSharedPtr<FExtender> SidebarMenuExtender;

	friend class FMovieSceneBindingPropertyInfoListCustomization;
};

#undef UE_API
