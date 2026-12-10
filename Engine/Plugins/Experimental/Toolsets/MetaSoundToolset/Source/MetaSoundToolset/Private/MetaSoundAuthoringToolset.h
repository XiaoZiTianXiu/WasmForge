// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Interfaces/MetasoundOutputFormatInterfaces.h"
#include "MetaSoundToolsetTypes.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "MetaSoundAuthoringToolset.generated.h"

/**
 * Pending result of an asset search.
 *
 * Completes once the asset scan has settled and any asset whose registry tags are stale has
 * loaded. Schema and payload both come from reflecting Value.
 */
UCLASS(MinimalAPI)
class UMetaSoundToolsetAssetSearchAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	bool SetValue(UE::MetaSoundToolset::FMetaSoundToolsetAssetSearchResult&& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}

	// Named Value because the base resolves both schema and payload by that name.
	UPROPERTY()
	UE::MetaSoundToolset::FMetaSoundToolsetAssetSearchResult Value;
};

/**
 * Create MetaSound builders and edit their graphs.
 *
 * Every mutating tool takes a list, so a graph is described in one call rather than one per node
 * and one per edge.
 *
 * Edits land on one page, chosen at attach and moved only by SetBuildPage. A mutator's optional Page
 * is checked, never applied: a wrong page fails the call rather than editing the wrong graph. Every
 * result names the page it targeted.
 */
UCLASS(BlueprintType, MinimalAPI)
class UMetaSoundAuthoringToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	
	//~ Begin UToolsetDefinition interface
	virtual TArray<FName> GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition interface
	
	// ---------- Assets ----------

	/**
	 * MetaSound assets in content, ordered by path. Where preset authoring starts: each can parent a
	 * preset, and a preset that is not read-only can be attached and retuned.
	 *
	 * Lists only what this editor lets the user see. A restricted editor also drops any asset a preset
	 * would fail validation from: a preset's chain must end at a built-in MetaSound, not a project's own.
	 * The preset creators and AttachBuilderToAsset refuse the same assets there.
	 *
	 * @param Pattern Whitespace-separated terms, each a case-insensitive substring of the asset path or
	 *                of the path the Content Browser shows for it. Terms AND. Empty matches everything.
	 * @param MaxResults How many to return. 0 or less returns everything from FirstResult on.
	 * @param FirstResult How many to skip.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundAuthoringToolset")
	static UMetaSoundToolsetAssetSearchAsyncResult* FindMetaSoundAssets(const FString& Pattern,
		int32 MaxResults = 50, int32 FirstResult = 0);

	// ---------- Builder lifecycle ----------

	/**
	 * Creates a Source builder registered under BuilderName. Persists for the session.
	 *
	 * The returned record already holds the interface members: an audio output per channel of
	 * OutputFormat, OnPlay, and -- when bIsOneShot -- OnFinished and the UE.Source.OneShot interface.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetDocument CreateSourceBuilder(const FString& BuilderName,
		EMetaSoundOutputAudioFormat OutputFormat = EMetaSoundOutputAudioFormat::Mono,
		bool bIsOneShot = true);

	/**
	 * Creates a Patch builder registered under BuilderName. Persists for the session.
	 * No built-in interface; its graph I/O must be declared explicitly.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetDocument CreatePatchBuilder(const FString& BuilderName);

	/**
	 * Creates a Source preset over an existing MetaSoundSource.
	 * The returned record's inputs are the whole overridable set; topology tools reject this builder.
	 * A restricted editor refuses a parent FindMetaSoundAssets would not list.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetDocument CreateSourcePresetBuilder(const FString& PresetName,
		const FString& ReferencedSourcePath);

	/** Same contract as CreateSourcePresetBuilder, for MetaSoundPatch parents. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetDocument CreatePatchPresetBuilder(const FString& PresetName,
		const FString& ReferencedPatchPath);

	/**
	 * Attaches an editable builder to an existing MetaSound under BuilderName, targeting Page.
	 *
	 * The builder is the engine's singleton for that asset, so anything else editing it in this
	 * editor shares the state. BuilderName is independent of the asset; any unused name works.
	 *
	 * Page is stated, not inherited: the page a builder arrives on differs by whether the asset is
	 * open, was opened earlier, or never has been, and those are indistinguishable from here. Pass
	 * "Default" unless the asset is paged. Fails without attaching on an unknown page, or one the
	 * asset does not carry -- AddGraphPage adopts it.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetDocument AttachBuilderToAsset(const FString& AssetPath,
		const FString& BuilderName, const FString& Page);

	/**
	 * Unregisters an attached builder and drops its attachment record. Returns BuilderName.
	 * Uncommitted edits are lost. Safe to call when the builder was already unregistered externally.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static FString DetachBuilderFromAsset(const FString& BuilderName);

	/**
	 * Writes the builder to a NEW asset on disk. Returns the new asset's object path.
	 * On an attached builder this forks a duplicate rather than saving it.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static FString BuildToAsset(const FString& BuilderName, const FString& AssetName,
		const FString& PackagePath, const FString& Author);

	/**
	 * Saves an attached builder's edits back to its source asset and re-registers its graph, so the
	 * next play of the asset hears them. Returns the asset's path. Only valid for an attached builder.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static FString CommitBuilderToAsset(const FString& BuilderName);

	// ---------- Topology ----------

	/**
	 * Adds nodes by registered class. Returns each new node's ref in the report's Nodes.
	 *
	 * @param Page Fails the call unless it names the targeted page. Empty skips the check.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetBatchReport AddNodes(const FString& BuilderName,
		const TArray<UE::MetaSoundToolset::FMetaSoundToolsetNodeSpec>& Nodes, const FString& Page = TEXT(""));

	/** Declares graph inputs. Each becomes a node whose ref is the input's own name. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetBatchReport AddGraphInputs(const FString& BuilderName,
		const TArray<UE::MetaSoundToolset::FMetaSoundToolsetGraphMember>& Inputs, const FString& Page = TEXT(""));

	/**
	 * Declares graph outputs. Each becomes a node whose ref is the output's own name.
	 * A Source's audio output is already an interface member.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetBatchReport AddGraphOutputs(const FString& BuilderName,
		const TArray<UE::MetaSoundToolset::FMetaSoundToolsetGraphMember>& Outputs, const FString& Page = TEXT(""));

	/**
	 * Removes nodes and every edge touching them. Refs are stale afterwards.
	 * Removing an interface-provided node leaves the interface inconsistent.
	 *
	 * @param bRemoveUnusedDependencies Also drop class dependencies the document no longer uses.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetBatchReport RemoveNodes(const FString& BuilderName,
		const TArray<FString>& Nodes, bool bRemoveUnusedDependencies = true, const FString& Page = TEXT(""));

	/**
	 * Wires outputs to inputs. Every edge is resolved before any is made.
	 *
	 * Direction is not checked beyond type: same-typed pins wired backwards connect cleanly and
	 * produce wrong audio.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetBatchReport Connect(const FString& BuilderName,
		const TArray<UE::MetaSoundToolset::FMetaSoundToolsetConnection>& Connections, const FString& Page = TEXT(""));

	/** Removes specific edges. Takes the same records a read reports. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetBatchReport Disconnect(const FString& BuilderName,
		const TArray<UE::MetaSoundToolset::FMetaSoundToolsetConnection>& Connections, const FString& Page = TEXT(""));

	/**
	 * Removes every edge touching the named pins, without knowing what is wired to them.
	 * An input takes at most one edge; clearing an output severs every consumer it fans out to.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetBatchReport ClearPins(const FString& BuilderName,
		const TArray<UE::MetaSoundToolset::FMetaSoundToolsetPinRef>& Pins, const FString& Page = TEXT(""));

	// ---------- Values ----------

	/**
	 * Sets default values on node pins and graph inputs. A node pin on a preset aborts the whole
	 * call rather than failing that one item.
	 *
	 * A value carries no type; each is parsed against the data type of the pin it lands on. Scalars
	 * go bare -- "true", "440", "0.5", an object path -- and arrays as JSON. An empty value clears
	 * the default rather than setting one.
	 *
	 * Array values on a node pin do not render in the MetaSound editor.
	 *
	 * A graph-input default is page-scoped. Each entry's Page names where it lands, empty meaning the
	 * targeted page. Unlike the mutators a named page here writes there rather than failing -- the
	 * write is addressed, not applied in place. Node-pin defaults ignore Page; there is no paged form.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetBatchReport SetDefaults(const FString& BuilderName,
		const TArray<UE::MetaSoundToolset::FMetaSoundToolsetDefault>& Defaults);

	// ---------- Graph variables ----------

	/** Declares graph variables, which carry state across blocks. Referenced by name thereafter. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetBatchReport AddGraphVariables(const FString& BuilderName,
		const TArray<UE::MetaSoundToolset::FMetaSoundToolsetGraphMember>& Variables, const FString& Page = TEXT(""));

	/**
	 * Removes graph variables, every Set and Get node bound to them, and the edges those carried.
	 * Refs to those nodes are stale afterwards.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetBatchReport RemoveGraphVariables(const FString& BuilderName,
		const TArray<FName>& Variables, const FString& Page = TEXT(""));

	/** Adds Set / Get / Delayed-Get nodes for already-declared graph variables. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetBatchReport AddVariableNodes(const FString& BuilderName,
		const TArray<UE::MetaSoundToolset::FMetaSoundToolsetVariableNodeSpec>& Nodes, const FString& Page = TEXT(""));

	// ---------- Layout ----------

	/**
	 * Arranges the targeted page left to right by connection depth, discarding manual arrangement.
	 * Comment boxes keep their members: each box is laid out as one block and refit around them.
	 * Node sizes are estimated from the document, so a graph lays out the same with its editor open
	 * or closed. Undoable in one step when the builder is attached to an asset.
	 *
	 * Applied counts the nodes positioned, which is every node the editor draws, so zero with bOk set
	 * means the page held no such nodes rather than that layout declined to run.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetBatchReport LayoutGraph(const FString& BuilderName,
		const FString& Page = TEXT(""));

	// ---------- Pages ----------

	/**
	 * Moves the builder to another page the asset carries. Every later edit lands there.
	 * Shared with the MetaSound editor, so an open editor follows. Transacted.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static void SetBuildPage(const FString& BuilderName, const FString& Page);

	/**
	 * Adds a paged graph. Page must be declared (FindRegisteredPages) and not already carried (the
	 * record's Pages). Duplicating copies topology but not graph-input defaults.
	 *
	 * @param bDuplicateLastGraph Copy the most-recently-added page rather than start empty.
	 * @param bSetAsBuildPage Target the new page on success.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static void AddGraphPage(const FString& BuilderName, const FString& Page,
		bool bDuplicateLastGraph = true, bool bSetAsBuildPage = true);

	/**
	 * Removes a paged graph. Removing the targeted page moves the builder to an adjacent one
	 * unreported -- read the next result's BuildPage. Default cannot be removed.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "MetaSoundAuthoringToolset")
	static void RemoveGraphPage(const FString& BuilderName, const FString& Page);
};
