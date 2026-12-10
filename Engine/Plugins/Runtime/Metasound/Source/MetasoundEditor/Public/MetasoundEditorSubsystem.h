// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AssetRegistry/AssetData.h"
#include "EditorSubsystem.h"
#include "Framework/MultiBox/MultiBoxExtender.h"
#include "MetasoundBuilderBase.h"
#include "MetasoundDocumentInterface.h"
#include "MetasoundEditorDataTypes.h"
#include "MetasoundEditorGraphTypes.h"
#include "MetasoundEditorInterfaceTypes.h"
#include "MetasoundEditorNodeClassTypes.h"
#include "MetasoundFrontendDocument.h"
#include "Misc/Optional.h"
#include "UObject/ScriptInterface.h"

#include "MetasoundEditorSubsystem.generated.h"

#define UE_API METASOUNDEDITOR_API


// Forward Declarations
class UMetaSoundBuilderBase;
class UMetaSoundEditorBuilderListener;
class UMetasoundEditorGraphMember;
class UMetasoundEditorGraphMemberDefaultLiteral;
class UMetasoundGeneratorHandle;

struct FMetaSoundPageSettings;


/** The subsystem in charge of editor MetaSound functionality */
UCLASS(MinimalAPI, meta = (DisplayName = "MetaSound Editor Subsystem"))
class UMetaSoundEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	struct FInitAssetArgs
	{
		// (Optional) Template to apply to newly initialized asset
		TInstancedStruct<FMetaSoundFrontendDocumentTemplate> Template;

		// Currently selected objects in the focused ContentBrowser.
		TArray<UObject*> SelectedObjects;
	};

	// Binds literal editor Metadata to the given member.  If the literal already exists, adds literal
	// reference to given member (asserts that existing literal is of similar subclass provided).  If 
	// it does not exist, or an optional template object is provided, metadata is generated then bound.
	// Returns true if new literal metadata was generated, false if not. Asserts if bind failed.
	UE_API bool BindMemberMetadata(
		FMetaSoundFrontendDocumentBuilder& Builder,
		UMetasoundEditorGraphMember& InMember,
		TSubclassOf<UMetasoundEditorGraphMemberDefaultLiteral> LiteralClass,
		UMetasoundEditorGraphMemberDefaultLiteral* TemplateObject = nullptr);

	// Build the given builder to a MetaSound asset
	// @param Author - Sets the author on the given builder's document.
	// @param AssetName - Name of the asset to build.
	// @param PackagePath - Path of package to build asset to.
	// @param TemplateSoundWave - SoundWave settings such as attenuation, modulation, and sound class will be copied from the optional TemplateSoundWave.
	// For preset builders, TemplateSoundWave will override the template values from the referenced asset.
	UFUNCTION(BlueprintCallable, Category = "Audio|MetaSound|Builder|Editor", meta = (WorldContext = "Parent", ExpandEnumAsExecs = "OutResult"))
	UE_API UPARAM(DisplayName = "MetaSound Asset") TScriptInterface<IMetaSoundDocumentInterface> BuildToAsset(
		UPARAM(DisplayName = "Builder") UMetaSoundBuilderBase* InBuilder,
		const FString& Author,
		const FString& AssetName,
		const FString& PackagePath,
		EMetaSoundBuilderResult& OutResult,
		UPARAM(DisplayName = "Template SoundWave") const USoundWave* TemplateSoundWave = nullptr);

	UE_DEPRECATED(5.8, "Functionality is now private")
	UE_API UMetasoundEditorGraphMemberDefaultLiteral* CreateMemberMetadata(FMetaSoundFrontendDocumentBuilder& Builder, FName InMemberName, TSubclassOf<UMetasoundEditorGraphMemberDefaultLiteral> LiteralClass) const;

	// Returns a builder for the given MetaSound asset. Returns null if provided a transient MetaSound. For finding builders for transient
	// MetaSounds, use the UMetaSoundBuilderSubsystem's API (FindPatchBuilder, FindSourceBuilder, FindBuilderByName etc.)
	// Edits apply to the asset directly; save it to keep them.
	UFUNCTION(BlueprintCallable, Category = "Audio|MetaSound|Builder|Editor", meta = (DisplayName = "Find Or Begin Building MetaSound Asset", ExpandEnumAsExecs = "OutResult"))
	UE_API UPARAM(DisplayName = "Builder") UMetaSoundBuilderBase* FindOrBeginBuilding(TScriptInterface<IMetaSoundDocumentInterface> MetaSound, EMetaSoundBuilderResult& OutResult) const;
	
	// Find graph input metadata (which includes editor only range information for floats) for a given input. If the metadata does not exist, create it. 
	UFUNCTION(BlueprintCallable, Category = "Audio|MetaSound|Builder", meta = (ExpandEnumAsExecs = "OutResult"))
	UE_API UPARAM(DisplayName = "Input Metadata") UMetaSoundFrontendMemberMetadata* FindOrCreateGraphInputMetadata(UPARAM(DisplayName = "Builder") UMetaSoundBuilderBase* InBuilder, FName InputName, EMetaSoundBuilderResult& OutResult);

	
	// Returns the corresponding literal class for a given type
	UE_API TSubclassOf<UMetasoundEditorGraphMemberDefaultLiteral> GetLiteralClassForType(FName TypeName) const;

	// Get the build page 
	UFUNCTION(BlueprintCallable, Category = "Audio|MetaSound|Builder|Editor")
	UE_API FName GetBuildPage(UMetaSoundBuilderBase* Builder) const;

	// Sets the visual location to InLocation of a given node InNode of a given builder's document.
	UFUNCTION(BlueprintCallable, Category = "Audio|MetaSound|Builder|Editor", meta = (ExpandEnumAsExecs = "OutResult"))
	UE_API void SetNodeLocation(
		UPARAM(DisplayName = "Builder") UMetaSoundBuilderBase* InBuilder,
		UPARAM(DisplayName = "Node Handle") const FMetaSoundNodeHandle& InNode,
		UPARAM(DisplayName = "Location") const FVector2D& InLocation,
		EMetaSoundBuilderResult& OutResult);

	// Initialize the UObject asset with optional initialization arguments to be applied.
	// Clears the existing MetaSound document (for the case of duplicated assets).
	UE_API void InitAsset(UObject& InNewMetaSound, FInitAssetArgs InitAssetArgs = { });

	UE_DEPRECATED(5.8, "Use overload that is passed optional initialization arguments. Call SetSoundWaveSettingsFromTemplate directly if desired.")
	UE_API void InitAsset(UObject& InNewMetaSound, UObject* InReferencedMetaSound = nullptr, const bool bClearDocument = false);

	// Returns whether or not a page with the given name both exists and is set as
	// a valid, cooked target for the currently set audition platform in editor.
	UE_API bool IsPageAuditionPlatformCookTarget(FName InPageName) const;
	UE_API bool IsPageAuditionPlatformCookTarget(const FGuid& InPageID) const;

	// Add a builder listener for a builder which is used to add and remove custom editor builder delegates.
	UFUNCTION(BlueprintCallable, Category = "Audio|MetaSound|Builder|Editor", meta = (ExpandEnumAsExecs = "OutResult"))
	UE_API UPARAM(DisplayName = "Builder Listener") UMetaSoundEditorBuilderListener* AddBuilderDelegateListener(UMetaSoundBuilderBase* InBuilder, EMetaSoundBuilderResult& OutResult);
	
	// Wraps RegisterGraphWithFrontend logic in Frontend with any additional logic required to refresh editor & respective editor object state.
	// @param InMetaSound - MetaSound to register
	// @param bInForceSynchronize - Forces the synchronize flag for all open graphs being registered by this call (all referenced graphs and
	// referencing graphs open in editors)
	UE_API void RegisterGraphWithFrontend(UObject& InMetaSound, bool bInForceViewSynchronization = false) const;

	// Highest registered version of a class, loading and registering its asset first if needed.
	// Unset when no class has that name, or only a deprecated one does.
	UE_API TOptional<FMetasoundFrontendClass> FindOrRegisterHighestClass(const FMetasoundFrontendClassName& InClassName) const;

	// Register toolbar extender that will be displayed in the MetaSound Asset Editor.
	UE_API void RegisterToolbarExtender(TSharedRef<FExtender> InExtender);

	// If the given page name is implemented on the provided builder, sets the focused (and build) page of
	// the provided builder to the associated page and sets the audition page to
	// the provided name. If the given builder has an asset editor open, optionally opens or brings
	// that editor's associated PageID into user focus.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category = "Audio|MetaSound|Builder|Editor", meta = (ExpandEnumAsExecs = "OutResult"))
	UE_API void SetFocusedPage(UMetaSoundBuilderBase* Builder, FName PageName, bool bOpenEditor, EMetaSoundBuilderResult& OutResult) const;

	// If the given page name is implemented on the provided builder, sets the build page.
	// This page will be the page that graph operations (ex. node add)
	// will be applied to by default if a page name is not specified.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category = "Audio|MetaSound|Builder|Editor", meta = (ExpandEnumAsExecs = "OutResult"))
	UE_API void SetBuildPage(UMetaSoundBuilderBase* Builder, FName PageName, EMetaSoundBuilderResult& OutResult) const;

	/**
	 * Registered node classes matching Pattern, best first, one group per node. Highest versions only;
	 * no deprecated classes. No pins: describe the chosen class before wiring it.
	 *
	 * The session's first call completes late, once the asset scan settles; until then the result is
	 * empty, so await it or check is_complete. Fails in restricted (preset-only) mode.
	 *
	 * Every term must match the class triple, display name, description, keywords or category.
	 * Ranked by match strength, an exact name first; ties rank UE before Experimental. Asset
	 * MetaSounds are listed loaded or not, and match by asset name.
	 *
	 * @param Pattern Whitespace-separated terms. Empty matches all.
	 * @param Inputs Keep classes with these input types. Entries AND; "|" ORs within one, e.g.
	 *               ["Audio", "Float|Int32"]. Exact, case-insensitive: "Float" misses "Float:Array".
	 * @param Outputs Same, for outputs.
	 * @param bIncludeNonAddable Include what cannot be added to a graph: Input / Output / Literal /
	 *                           Variable / Template scaffolding, non-Referenceable MetaSounds.
	 * @param MaxResults Groups to return. 0 or less returns all.
	 * @param FirstResult Groups to skip.
	 * @param MaxPerGroup Variants or suffixes to list per group, applied only where it at least
	 *                    halves the list. 0 or less lists all.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Discovery")
	UE_API UMetaSoundNodeClassSearchAsyncResult* FindNodeClasses(
		const FString& Pattern,
		const TArray<FString>& Inputs,
		const TArray<FString>& Outputs,
		bool bIncludeNonAddable = false,
		int32 MaxResults = 20,
		int32 FirstResult = 0,
		int32 MaxPerGroup = 8) const;

	/**
	 * A registered class's default pins, without adding a node. Resolves the highest version. Raises
	 * when no class has that name, and in restricted (preset-only) mode.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Discovery")
	UE_API FMetaSoundNodeClassPins DescribeNodeClass(const FMetasoundFrontendClassName& ClassName) const;

	/**
	 * Returns the data types a graph input, output or variable can use, sorted by name. Array types are not listed.
	 * Check bHasArrayType instead.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Discovery")
	static UE_API TArray<FMetaSoundDataTypeInfo> GetGraphMemberDataTypes();

	/**
	 * Returns one registered data type. Array types and types that only node pins use are accepted. Raises on an
	 * unknown name.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Discovery")
	static UE_API FMetaSoundDataTypeInfo GetDataTypeInfo(FName DataTypeName);

	/**
	 * Returns every registered interface at its highest version, sorted by name. Deprecated interfaces are listed too.
	 * Their UClassOptions mark them not modifiable.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Discovery")
	static UE_API TArray<FMetasoundFrontendVersion> GetAllInterfaces();

	/** Returns the highest registered version of one interface. Raises on an unknown name. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Discovery")
	static UE_API FMetaSoundInterfaceInfo GetInterfaceInfo(FName InterfaceName);

	// If the given PageID is implemented on the provided builder, sets the focused page of
	// the provided builder to the associated page and sets the audition target page to
	// the provided ID. If the given builder has an asset editor open, optionally opens or brings
	// that editor's associated PageID into user focus. Returns whether or not the audition page
	// was set to the provided focus page.
	UE_API bool SetFocusedPage(UMetaSoundBuilderBase& Builder, const FGuid& InPageID, bool bOpenEditor, bool bPostTransaction = true) const;

	// Unregisters toolbar extender that is displayed in the MetaSound Asset Editor.
	UE_API bool UnregisterToolbarExtender(TSharedRef<FExtender> InExtender);

	// Get the default author for a MetaSound asset
	UE_API const FString GetDefaultAuthor();

	// Returns all currently toolbar extenders registered to be displayed within the MetaSound Asset Editor.
	UE_API const TArray<TSharedRef<FExtender>>& GetToolbarExtenders() const;

	// Copy over sound wave settings such as attenuation, modulation, and sound class from the template sound wave to the MetaSound
	UE_API void SetSoundWaveSettingsFromTemplate(USoundWave& NewMetasound, const USoundWave& TemplateSoundWave) const;

	/**
	 * Returns a generator handle for the MetaSound the editor preview voice is playing, for example to read its CPU
	 * usage (GetCPUCoreUtilization) or watch its outputs. Returns None when nothing is previewing, the preview isn't a
	 * MetaSound, or the MetaSound is in a folder the current user can't see. The handle follows the preview voice into
	 * later previews, so get a new one for each preview and keep it while polling. ApplyParameterPack on the handle
	 * doesn't check names or types the way AudioPreviewSubsystem's SetPreview*Parameter functions do.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Preview")
	UE_API UMetasoundGeneratorHandle* GetPreviewMetaSoundGeneratorHandle() const;

	/**
	 * Previews MetaSound through its open MetaSound editor, from StartTime seconds in, as the editor's Play does: with the
	 * editor's audition page and platform, live graph edits, and the editor's meters and live values. Raises if no editor is
	 * open for it (open one with AssetEditorSubsystem first), if its graph has errors, or if StartTime is negative. A
	 * StartTime above zero needs the MetaSound to implement the Start Time interface. The editor's play time still counts
	 * from when the preview starts.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Preview")
	UE_API void PreviewMetaSoundInEditor(UMetaSoundSource* MetaSound, double StartTime = 0.0);

	/** Graph inputs, in declaration order. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Asset")
	static UE_API TArray<FMetaSoundGraphMember> GetGraphInputs(UObject* MetaSound);

	/** Graph outputs, in declaration order. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Asset")
	static UE_API TArray<FMetaSoundGraphMember> GetGraphOutputs(UObject* MetaSound);

	/** Variables of PageName's graph. Raises if the MetaSound has no graph for PageName. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Asset")
	static UE_API TArray<FMetaSoundGraphMember> GetGraphVariables(UObject* MetaSound, FName PageName);

	/**
	 * Pages the MetaSound has a graph for, in project page order. A graph whose page was removed from the
	 * project settings is left out. Independent of the pages input defaults are stored on.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Asset")
	static UE_API TArray<FName> GetGraphPageNames(UObject* MetaSound);

	/** Defaults InputName stores, one per page, in project page order. Raises if the input doesn't exist. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Asset")
	static UE_API TArray<FMetaSoundGraphInputPageDefault> GetGraphInputPageDefaults(UObject* MetaSound, FName InputName);

	/**
	 * Stores Value as InputName's default on PageName, adding the page default if absent. Raises if the input
	 * or page doesn't exist, or Value can't be read as the input's data type.
	 *
	 * @param Value As FMetaSoundGraphInputPageDefault::Value reads back. Empty stores no value.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Asset")
	static UE_API void SetGraphInputPageDefault(UObject* MetaSound, FName InputName, FName PageName, const FString& Value);

	/**
	 * Removes InputName's default on PageName, so the page falls back to another. Raises if the input or page
	 * doesn't exist, PageName is Default, or the input stores no default there.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Asset")
	static UE_API void RemoveGraphInputPageDefault(UObject* MetaSound, FName InputName, FName PageName);

	/**
	 * The default each graph input plays when the game targets TargetPage on Platform, resolved as the editor's
	 * input details do: TargetPage, then each earlier project page, then Default. A page is skipped when the input
	 * stores no default on it, or Platform can't target it and it's excluded from cook. PageName on each entry is
	 * the page the value came from. A literal set on a graph input node isn't reflected here.
	 *
	 * @param TargetPage A page declared in the project settings.
	 * @param Platform   A platform name, as the editor's audition platform list shows it. Editor skips no page.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Asset")
	static UE_API TArray<FMetaSoundGraphInputPageDefault> ResolveGraphInputDefaults(UObject* MetaSound, FName TargetPage, FName Platform);

	/**
	 * Adds a graph for PageName, copied from the last graph in the MetaSound's graph list, as every page needs the
	 * interface's input and output nodes. The last graph isn't necessarily the one added most recently: removing a page
	 * moves the last graph into the removed one's slot. Raises if the page isn't declared in the project settings or the
	 * MetaSound already has a graph for it.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Asset")
	static UE_API void AddGraphPage(UObject* MetaSound, FName PageName);

	/** Removes PageName's graph. Raises if PageName is Default or the MetaSound has no graph for it. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Asset")
	static UE_API void RemoveGraphPage(UObject* MetaSound, FName PageName);

	/**
	 * Gives a location to PageName's nodes that have none, as a block below everything already placed.
	 * The editor doesn't draw a node without a location, and nodes a script adds have none, so call this once
	 * the script's edits are done. Placed nodes don't move; with none placed, the whole page is arranged.
	 * An output deleted from the canvas keeps its node without a location, so this draws it again.
	 * Raises if the MetaSound has no graph for PageName.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Asset")
	static UE_API void PlaceUnplacedNodes(UObject* MetaSound, FName PageName);

	/**
	 * Rearranges every node on PageName by connection depth, discarding the current arrangement, and refits
	 * comment boxes around their members. Like PlaceUnplacedNodes, draws outputs deleted from the canvas again.
	 * Raises as PlaceUnplacedNodes does.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|MetaSound|Asset")
	static UE_API void ArrangeMetaSound(UObject* MetaSound, FName PageName);

	static UE_API UMetaSoundEditorSubsystem& GetChecked();
	static UE_API const UMetaSoundEditorSubsystem& GetConstChecked();

private:
	UE_API UMetasoundEditorGraphMemberDefaultLiteral* CreateMemberMetadata(FMetaSoundFrontendDocumentBuilder& Builder, TSubclassOf<UMetasoundEditorGraphMemberDefaultLiteral> LiteralClass) const;

	UE_API bool SetFocusedPageInternal(FName PageName, const FGuid& InPageID, UMetaSoundBuilderBase& Builder, bool bOpenEditor, bool bPostTransaction, bool bSetAuditionPage = true) const;


	// Editor Toolbar Extenders
	TArray<TSharedRef<FExtender>> EditorToolbarExtenders;
};

#undef UE_API
