// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "BlueprintEditorLibrary.h"
#include "BlueprintEditorLibrary/BlueprintGraphPin.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "Engine/Blueprint.h"
#include "Templates/Function.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "BlueprintToolset.generated.h"

class UActorComponent;
class UBlueprintGraphEditor;
class UEdGraph;
class UEdGraphNode;
class UEdGraphNode_Comment;
class UK2Node_CreateDelegate;
class UK2Node_CustomEvent;
class UK2Node_EditablePinBase;
class UK2Node_FunctionEntry;

/** Container kind applied to a Blueprint variable or function parameter's underlying type. */
UENUM(BlueprintType)
enum class EBlueprintContainerType : uint8
{
	Array,
	Set,
	/** Uses FString as the key type. */
	Map,
};

/** Which of a Blueprint's variables a query considers. */
UENUM(BlueprintType)
enum class EBlueprintVariableScope : uint8
{
	Member,
	Local,
	Component,
};

/** Which connections a replicated Blueprint variable replicates to, as the details panel offers it. */
UENUM(BlueprintType)
enum class EBlueprintReplicationCondition : uint8
{
	None,
	InitialOnly,
	OwnerOnly,
	SkipOwner,
	SimulatedOnly,
	AutonomousOnly,
	SimulatedOrPhysics,
	InitialOrOwner,
	Custom,
	ReplayOrOwner,
	ReplayOnly,
	SimulatedOnlyNoReplay,
	SimulatedOrPhysicsNoReplay,
	SkipReplay,
};

/** Where a call to a custom event runs. */
UENUM(BlueprintType)
enum class EBlueprintEventReplication : uint8
{
	NotReplicated,
	/** Runs on the server and on every client. Call it on the server. */
	Multicast,
	/** Runs on the server. Call it on the client that owns the actor. */
	RunOnServer,
	/** Runs on the client that owns the actor. Call it on the server. */
	RunOnOwningClient,
};

/** Access level for a Blueprint function. */
UENUM(BlueprintType)
enum class EBlueprintFunctionAccessSpecifier : uint8
{
	Public,
	Protected,
	Private,
};

/** How a Blueprint's class is compiled. */
UENUM(BlueprintType)
enum class EBlueprintClassCompileMode : uint8
{
	/** The project's default. */
	Default,
	/** Always development mode, even when cooking. */
	Development,
	/** Always final release mode. */
	FinalRelease,
};

/** Uniquely identifies a pin on a Blueprint graph node. */
USTRUCT(BlueprintType)
struct FBlueprintPinID
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TObjectPtr<UEdGraphNode> Node = nullptr;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	int32 IndexId = 0;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TEnumAsByte<EEdGraphPinDirection> Direction = EGPD_Input;
};

/** Summarizes information about a pin on a Blueprint node. */
USTRUCT(BlueprintType)
struct FBlueprintPinInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	FString Name;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	FString TypeId;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	FBlueprintPinID PinId;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TArray<FBlueprintPinID> ConnectedPins;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	FString Value;
};

/** Summarizes information about a node in a Blueprint graph. */
USTRUCT(BlueprintType)
struct FBlueprintNodeInfo
{
	GENERATED_BODY()

	/**
	 * The reference that creates the node, e.g. "KismetSystemLibrary.PrintString", "set self.Health" or, for an entry point,
	 * "entry self.ReceiveBeginPlay". Empty when the node has no reference.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	FString Reference;

	/** The instance name of a timeline or add-component node; empty for every other node. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	FString AnchorName;

	/** What the node does, as its tooltip in the graph editor describes it. Empty when the node has no description. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	FString Description;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TObjectPtr<UEdGraphNode> Node = nullptr;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	FIntPoint Position = FIntPoint::ZeroValue;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TArray<FBlueprintPinInfo> InputPins;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TArray<FBlueprintPinInfo> OutputPins;
};

/** The kind of change a graph difference describes. */
UENUM(BlueprintType)
enum class EBlueprintGraphDifferenceKind : uint8
{
	NodeAdded,
	NodeRemoved,
	NodeMoved,
	NodeCommentChanged,
	PinLinksChanged,
	PinDefaultChanged,
	PinTypeChanged,
	/** Any other change to a matched node, such as its pin count or node-specific properties. */
	NodeChanged,
};

/** Two nodes, one from each graph version, that the diff treats as the same node. */
USTRUCT(BlueprintType)
struct FBlueprintGraphNodeMatch
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TObjectPtr<UEdGraphNode> OldNode = nullptr;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TObjectPtr<UEdGraphNode> NewNode = nullptr;
};

/** One entry of the list the editor's Diff window shows for a graph. */
USTRUCT(BlueprintType)
struct FBlueprintGraphDifference
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	EBlueprintGraphDifferenceKind Kind = EBlueprintGraphDifferenceKind::NodeChanged;

	/** The text the editor's Diff window shows for this entry. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	FString Description;

	/** The node in the old graph. Null for NodeAdded. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TObjectPtr<UEdGraphNode> OldNode = nullptr;

	/** The node in the new graph. Null for NodeRemoved. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TObjectPtr<UEdGraphNode> NewNode = nullptr;

	/** The affected pin on OldNode. Empty when the difference is not about one pin. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	FString OldPinName;

	/** The affected pin on NewNode. Empty when the difference is not about one pin. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	FString NewPinName;
};

/** The result of comparing two versions of one graph. */
USTRUCT(BlueprintType)
struct FBlueprintGraphDiff
{
	GENERATED_BODY()

	/** Every node present in both versions, including unchanged ones. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TArray<FBlueprintGraphNodeMatch> NodeMatches;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TArray<FBlueprintGraphDifference> Differences;
};

/**
 * Names one Blueprint variable and says whether a graph may write it.
 *
 * Only variables a Blueprint graph can read are reported, so a getter can always be created for
 * one of these; bWritable additionally allows a setter.
 */
USTRUCT(BlueprintType)
struct FBlueprintVariableInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	FString Name;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	bool bWritable = false;
};

/**
 * The detail-panel settings of a Blueprint function.
 *
 * GetFunctionFlags populates every field. For SetFunctionFlags, leave a field unset to keep the
 * function's current value for that flag.
 */
USTRUCT(BlueprintType)
struct FBlueprintFunctionFlags
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<EBlueprintFunctionAccessSpecifier> Access;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bIsPure;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bIsConst;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bIsExec;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bIsThreadSafe;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bIsCallInEditor;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bIsUnsafeDuringActorConstruction;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bIsDeprecated;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> DeprecationMessage;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> Category;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> Tooltip;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> Keywords;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> CompactNodeTitle;
};

/** The replication settings of a custom event. */
USTRUCT(BlueprintType)
struct FBlueprintEventReplicationInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	EBlueprintEventReplication Replication = EBlueprintEventReplication::NotReplicated;

	/** True if the call is guaranteed to arrive. Always false for NOT_REPLICATED. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	bool bReliable = false;
};

/**
 * The Class Settings of a Blueprint.
 *
 * GetClassSettings populates every field. For SetClassSettings, leave a field unset to keep the Blueprint's current value;
 * an empty string or array clears a field.
 */
USTRUCT(BlueprintType)
struct FBlueprintClassSettings
{
	GENERATED_BODY()

	/** Name the editor shows for the Blueprint in place of its asset name. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> DisplayName;

	/** Text the content browser shows when the Blueprint is hovered. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> Description;

	/** Category the class is filed under in class pickers, with "|" separating subcategories. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> Category;

	/** Namespace of the Blueprint, such as "Tools.Weapons". */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> Namespace;

	/** Details-panel categories hidden on instances, in addition to the ones the parent class hides. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<TArray<FString>> HideCategories;

	/** Namespaces whose types and functions the Blueprint's graphs may use. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<TArray<FString>> ImportedNamespaces;

	/** The class cannot be instantiated. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bAbstract;

	/** The class is deprecated, so the editor warns where it is used. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bDeprecated;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<EBlueprintClassCompileMode> CompileMode;
};

/** Optional settings shared by AddFunctionParam, AddStructFunctionParam, and AddObjectFunctionParam. */
USTRUCT(BlueprintType)
struct FBlueprintFunctionParamOptions
{
	GENERATED_BODY()

	/** Wraps the type in an Array, Set or Map (with a String key). Leave unset when the type text already names a container, such as "Array of Integer". */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<EBlueprintContainerType> ContainerType;

	/** True to pass the param by reference. Input params only. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bPassByReference;

	/** True to make the param const. Requires bPassByReference. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bIsConst;
};

/**
 * The detail-panel flags of a Blueprint member variable.
 *
 * GetVariableFlags populates every field. For SetVariableFlags, leave a field unset to keep the variable's current
 * value for it; an empty string clears a text field.
 */
USTRUCT(BlueprintType)
struct FBlueprintVariableFlags
{
	GENERATED_BODY()

	/** Shown as an input pin on the nodes that spawn or construct the Blueprint. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bExposeOnSpawn;

	/** Only this Blueprint's graphs may use the variable; child Blueprints may not. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bPrivate;

	/** Keyable in Sequencer. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bExposeToCinematics;

	/** The default value may be overridden from the class's config file. Not accepted for object or interface references. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bConfig;

	/** Not saved with the object, and reset to the default when the object loads. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bTransient;

	/** Saved by the save-game serializer. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bSaveGame;

	/** Shown in the advanced section of the details panel. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bAdvancedDisplay;

	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bDeprecated;

	/** Shown in the warning for nodes that use a deprecated variable. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> DeprecationMessage;

	/** Lower end of the details-panel slider, as a number such as "0". Integer, byte and float variables only. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> SliderMin;

	/** Upper end of the details-panel slider, as a number. Integer, byte and float variables only. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> SliderMax;

	/** Smallest value the details panel accepts, as a number. Integer, byte and float variables only. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> ValueMin;

	/** Largest value the details panel accepts, as a number. Integer, byte and float variables only. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> ValueMax;

	/**
	 * Unit the details panel shows the value in: a full name such as "Centimeters" or an abbreviation such as "cm".
	 * GetVariableFlags returns the full name. Integer and float variables only.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> Units;

	/** The details panel edits the value as a set of bit flags. Integer variables only. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bBitmask;

	/** Enum, by bare name or object path, whose entries name the bitmask flags. Requires bBitmask. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> BitmaskEnum;

	/** Name of a function of the Blueprint that returns an array of strings, offered as a drop-down. String and name variables only. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> GetOptions;

	/** The details panel edits the text over several lines. String and text variables, and containers of them, only. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bMultiLine;

	/** Which connections the variable replicates to. Replicated variables only. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<EBlueprintReplicationCondition> ReplicationCondition;

	/**
	 * Name of the function of the Blueprint that clients call when a new value arrives; empty when there is none.
	 * Setting a name makes a replicated variable REP_NOTIFY; an empty string makes a REP_NOTIFY variable REPLICATED.
	 * The function must take no params. Replicated variables only.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> RepNotifyFunction;
};

/** Optional settings shared by AddVariable, AddStructVariable, and AddObjectVariable. */
USTRUCT(BlueprintType)
struct FBlueprintAddVariableOptions
{
	GENERATED_BODY()

	/** If set, adds a local variable to this function graph instead of a member variable. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<TObjectPtr<UEdGraph>> Graph;

	/** Wraps the type in an Array, Set or Map (with a String key). Leave unset when the type text already names a container, such as "Array of Integer". */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<EBlueprintContainerType> ContainerType;

	/** Tooltip text shown for the variable in the editor. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> Tooltip;

	/** My Blueprint panel category to file the variable under. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> Category;

	/** True to mark the variable Blueprint Read Only, so graphs can read but not write it. Member variables only. */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<bool> bReadOnly;

	/** Default value, as text a pin of the variable's type accepts (e.g. "42", "0.5", "true"). */
	UPROPERTY(BlueprintReadWrite, Category = "BlueprintToolset")
	TOptional<FString> DefaultValue;
};

/**
 * Provides tools for working with Blueprints: graphs, functions, events, event dispatchers,
 * nodes, pins, comment boxes, node notes, variables, and interfaces.
 */
UCLASS(BlueprintType, MinimalAPI)
class UBlueprintToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	// -------------------------------------------------------------------------
	// Blueprint creation, compilation, and graph listing
	// -------------------------------------------------------------------------

	/**
	 * Creates a new Blueprint asset in the project.
	 * @param FolderPath The path to the folder that will contain the asset.
	 * @param AssetName The name of the asset in the folder.
	 * @param AssetType The parent class of the new Blueprint: an Actor, component or other Blueprintable class;
	 *        BlueprintFunctionLibrary for a Function Library; or Interface for a Blueprint Interface.
	 * @return The Blueprint that was created.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static UBlueprint* Create(const FString& FolderPath, const FString& AssetName, UClass* AssetType);

	/**
	 * Creates a new Blueprint Macro Library asset in the project.
	 * @param FolderPath The path to the folder that will contain the asset.
	 * @param AssetName The name of the asset in the folder.
	 * @param ParentClass The class the library's macros can be used in, with its subclasses.
	 * @return The Macro Library that was created.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static UBlueprint* CreateMacroLibrary(const FString& FolderPath, const FString& AssetName, UClass* ParentClass);

	/**
	 * Compiles the given Blueprint. Blueprints should be compiled after all graph modifications
	 * are complete. Raises if the compile fails, listing the compiler's errors, or if
	 * bWarningsAsErrors is set and the compile produced warnings, listing those too.
	 * @param Blueprint The Blueprint to compile.
	 * @param bWarningsAsErrors If true, treat compile warnings as errors too.
	 * @return The compiler's errors and warnings, each listed once and prefixed "Error: " or
	 *         "Warning: ", including those not attached to a node. Empty for a clean compile.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static TArray<FString> CompileBlueprint(UBlueprint* Blueprint, bool bWarningsAsErrors = false);

	/**
	 * Returns the Class Default Object (CDO) for a Blueprint.
	 * @param Blueprint The Blueprint whose CDO to retrieve.
	 * @return The Class Default Object for the Blueprint's generated class.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static UObject* GetDefaultObject(UBlueprint* Blueprint);

	/**
	 * Creates a new Blueprint asset from an actor placed in a level. The actor's class becomes the parent class, and its
	 * components and property values become the Blueprint's components and class defaults.
	 * @param FolderPath The path to the folder that will contain the asset.
	 * @param AssetName The name of the asset in the folder.
	 * @param Actor The placed actor to copy.
	 * @param bReplaceActor If true, the actor in the level is replaced with an instance of the new Blueprint.
	 * @return The Blueprint that was created.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static UBlueprint* CreateFromActor(const FString& FolderPath, const FString& AssetName, AActor* Actor, bool bReplaceActor = false);

	/**
	 * Copies the property values and added components of a placed instance of a Blueprint class into that Blueprint's
	 * class defaults, then compiles the Blueprint. Other instances whose values matched the old defaults receive the new ones.
	 * @param Actor A placed actor whose class is a Blueprint class.
	 * @return The number of properties and components that changed in the Blueprint.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static int32 ApplyInstanceChanges(AActor* Actor);

	/**
	 * Gets the Class Settings of a Blueprint.
	 * @param Blueprint The Blueprint to query.
	 * @return Every Class Settings field of the Blueprint.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static FBlueprintClassSettings GetClassSettings(UBlueprint* Blueprint);

	/**
	 * Sets Class Settings of a Blueprint. The Blueprint must be recompiled for the change to take effect.
	 * @param Blueprint The Blueprint to modify.
	 * @param Settings The settings to change; unset fields keep their current value.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void SetClassSettings(UBlueprint* Blueprint, const FBlueprintClassSettings& Settings);

	/**
	 * Lists all graphs in the Blueprint.
	 * @param Blueprint The Blueprint asset with the graphs to list.
	 * @return The graphs in the Blueprint.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static TArray<UEdGraph*> ListGraphs(UBlueprint* Blueprint);

	/**
	 * Retrieves a specific graph from a Blueprint asset by name.
	 * @param Blueprint The Blueprint asset to search within.
	 * @param GraphName The name of the graph to retrieve (e.g. "EventGraph", "MyFunction").
	 * @return The graph object matching the specified name.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static UEdGraph* GetGraph(UBlueprint* Blueprint, const FString& GraphName);

	/**
	 * Compares two versions of a graph with the same matching the editor's Diff window uses.
	 * @param OldGraph The baseline graph.
	 * @param NewGraph The graph to look for changes in.
	 * @return The matched nodes and the differences, empty when the graphs are identical.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static FBlueprintGraphDiff DiffGraphs(UEdGraph* OldGraph, UEdGraph* NewGraph);

	/**
	 * Lists all functions visible on the Blueprint - locally defined plus inheritable ones from
	 * the parent class chain and implemented interfaces.
	 * @param Blueprint The Blueprint asset to query.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static TArray<FBlueprintFunctionInfo> ListFunctions(UBlueprint* Blueprint);

	/**
	 * Lists all events visible on the Blueprint - locally defined custom events plus inheritable
	 * events from the parent class chain and implemented interfaces.
	 * @param Blueprint The Blueprint asset to query.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static TArray<FBlueprintFunctionInfo> ListEvents(UBlueprint* Blueprint);

	/**
	 * Adds a function graph to the Blueprint.
	 *
	 * If GraphName matches an inherited overridable function, the new graph is a function-graph
	 * override of that function. Idempotent - if a graph with that name already exists, that
	 * graph is returned.
	 *
	 * @param Blueprint The Blueprint asset to add the function to.
	 * @param GraphName The name of the new function graph.
	 * @param Flags If set, the detail-panel flags applied to the function. Unset fields are left
	 *        unchanged.
	 * @return The function graph.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static UEdGraph* AddFunctionGraph(UBlueprint* Blueprint, const FString& GraphName, TOptional<FBlueprintFunctionFlags> Flags);

	/**
	 * Adds an event node to the Blueprint's event graph. Idempotent - if the event already has a
	 * node, that node is returned.
	 *
	 * @param Blueprint The Blueprint asset to add the event to.
	 * @param EventName The event: the name of an inherited or interface event to implement (e.g.
	 *        "ReceiveAnyDamage"), "Custom|<Name>" for a custom event, or an entry reference as
	 *        GetNodeInfos returns it (e.g. "entry self.ReceiveAnyDamage" or "entry Key|F5"). Use
	 *        AddFunctionGraph for an inherited function that must be implemented as a graph.
	 * @param Position Position of the new node in the event graph. Without one, the node goes in a fresh row below the
	 *        graph's nodes, clear of every one, as the DSL places a new node with nothing to sit beside.
	 * @return The event node.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static UEdGraphNode* AddEvent(UBlueprint* Blueprint, const FString& EventName, TOptional<FIntPoint> Position);

	/**
	 * Adds an event graph page to the Blueprint. Idempotent - if an event graph page with that name already exists,
	 * that graph is returned.
	 * @param Blueprint The Blueprint to add the page to. Its type must support event graphs.
	 * @param GraphName The name of the new page; must not be used by another member of the Blueprint.
	 * @return The event graph page.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static UEdGraph* AddEventGraph(UBlueprint* Blueprint, const FString& GraphName);

	/**
	 * Removes a function graph, macro, event graph page or event dispatcher from the Blueprint. The first event graph
	 * page cannot be removed.
	 * @param Blueprint The Blueprint asset to remove the graph from.
	 * @param GraphName The name of the function, macro, page or dispatcher to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void RemoveFunctionGraph(UBlueprint* Blueprint, const FString& GraphName);

	/**
	 * Gets where calls to a custom event run.
	 * @param EventNode A custom event node.
	 * @return The event's replication and whether it is reliable.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static FBlueprintEventReplicationInfo GetEventReplication(UEdGraphNode* EventNode);

	/**
	 * Sets where calls to a custom event run. The Blueprint must be recompiled for the change to take effect.
	 * @param EventNode A custom event node that does not override an event of the parent class.
	 * @param Replication Where calls run.
	 * @param bReliable True to guarantee the call arrives. Not accepted with NOT_REPLICATED.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void SetEventReplication(UEdGraphNode* EventNode, EBlueprintEventReplication Replication, bool bReliable);

	/**
	 * Renames a function, macro or event graph page of a Blueprint. Nodes that call the function, in this Blueprint and
	 * in other loaded Blueprints, follow the new name, and so do overrides of it in loaded child Blueprints.
	 * @param Graph The graph to rename. Event dispatchers are renamed with RenameDispatcher; graphs that implement an
	 *        interface function or override an inherited function cannot be renamed.
	 * @param NewName The new name; must not be used by another member of the Blueprint.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void RenameGraph(UEdGraph* Graph, const FString& NewName);

	/**
	 * Moves a function or macro graph just before another of the same kind in the order the My Blueprint panel lists
	 * them in, as dragging one onto the other there does.
	 * @param Graph The function or macro graph to move.
	 * @param BeforeGraph A function graph of the same Blueprint when Graph is a function, a macro graph when it is a
	 *        macro; Graph is listed just before it.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void MoveGraph(UEdGraph* Graph, UEdGraph* BeforeGraph);

	// -------------------------------------------------------------------------
	// Function / event dispatcher parameters
	// -------------------------------------------------------------------------

	/**
	 * Adds an input or output to a function or event dispatcher. Output params are not supported
	 * on event dispatchers.
	 *
	 * @param Graph The function or event dispatcher graph to add the parameter to.
	 * @param ParamName The name of the new parameter.
	 * @param ParamType The parameter type, worded as the Blueprint editor words types: "Integer", "Float",
	 *        "Boolean", "String", "Vector Structure", "Actor Object Reference", "Pawn Class Reference",
	 *        "Actor Soft Object Reference", "Actor Soft Class Reference", "EMyEnum Enum", "Array of Integer",
	 *        "Set of Name", "Map of Name to Float". Native classes, structs and enums use their native name
	 *        ("SceneComponent Object Reference"); assets use their /Package/Asset path. Also accepts the
	 *        shorthands bool, int, float, byte, name, string, text, Vector, Rotator, Transform, Vector2D,
	 *        LinearColor, and the name or object path of a UEnum or UScriptStruct. Pass by reference with
	 *        Options.bPassByReference, not " (by ref)".
	 * @param bInputParam True to add an input param, false to add an output.
	 * @param Options Container type and passing-mode settings for the parameter.
	 * @return The FBlueprintPinID of the newly created parameter.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static FBlueprintPinID AddFunctionParam(UEdGraph* Graph, const FString& ParamName, const FString& ParamType,
		bool bInputParam, const FBlueprintFunctionParamOptions& Options = FBlueprintFunctionParamOptions());

	/**
	 * Removes an input or output from a function or event dispatcher. Output params are not
	 * supported on event dispatchers. Every call of the function loses the param's pin, and the links
	 * to it in the function's body and at its callers are broken rather than left on orphaned pins.
	 * @param Graph The function or event dispatcher graph to remove the param from.
	 * @param ParamName The name of the param to remove.
	 * @param bInputParam True to remove an input param, false to remove an output.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void RemoveFunctionParam(UEdGraph* Graph, const FString& ParamName, bool bInputParam);

	/**
	 * Renames an input or output of a function. Calls to the function and nodes reading the input keep their
	 * connections under the new name. Not supported on event dispatchers.
	 * @param Graph The function graph that has the param.
	 * @param ParamName The current name of the param.
	 * @param NewName The new name; must not be used by another param or local variable of the function.
	 * @param bInputParam True to rename an input param, false to rename an output.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void RenameFunctionParam(UEdGraph* Graph, const FString& ParamName, const FString& NewName, bool bInputParam);

	/**
	 * Changes the type of an input or output of a function, clearing its default value. Connections the new type
	 * cannot take are broken when the Blueprint compiles. Not supported on event dispatchers.
	 *
	 * Supported parameter types are the ones AddFunctionParam accepts.
	 *
	 * @param Graph The function graph that has the param.
	 * @param ParamName The name of the param.
	 * @param ParamType The new type as a string.
	 * @param bInputParam True to retype an input param, false to retype an output.
	 * @param Options Container type and passing-mode settings for the new type.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void SetFunctionParamType(UEdGraph* Graph, const FString& ParamName, const FString& ParamType, bool bInputParam,
		const FBlueprintFunctionParamOptions& Options = FBlueprintFunctionParamOptions());

	/**
	 * Moves an input or output of a function to a new position in the function's signature. Calls to the function
	 * keep their connections. Not supported on event dispatchers.
	 * @param Graph The function graph that has the param.
	 * @param ParamName The name of the param to move.
	 * @param NewIndex The param's new zero-based position among the function's inputs (or outputs).
	 * @param bInputParam True to move an input param, false to move an output.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void MoveFunctionParam(UEdGraph* Graph, const FString& ParamName, int32 NewIndex, bool bInputParam);

	/**
	 * Adds a struct input or output to a function or event dispatcher. Output params are not
	 * supported on event dispatchers.
	 *
	 * Use this to add parameters of any UStruct type, including custom structs and engine structs
	 * not in the basic list supported by AddFunctionParam (e.g. HitResult, GameplayTag).
	 *
	 * @param Graph The function or event dispatcher graph to add the parameter to.
	 * @param ParamName The name of the new parameter.
	 * @param StructType The struct type for this parameter.
	 * @param bInputParam True to add an input param, false to add an output.
	 * @param Options Container type and passing-mode settings for the parameter.
	 * @return The FBlueprintPinID of the newly created parameter.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static FBlueprintPinID AddStructFunctionParam(UEdGraph* Graph, const FString& ParamName, UScriptStruct* StructType,
		bool bInputParam, const FBlueprintFunctionParamOptions& Options = FBlueprintFunctionParamOptions());

	/**
	 * Adds an object reference input or output to a function or event dispatcher. Output params
	 * are not supported on event dispatchers.
	 * @param Graph The function or event dispatcher graph to add the param to.
	 * @param ParamName The name of the new param.
	 * @param ObjectClass The class of object this param will reference.
	 * @param bInputParam True to add an input param, false to add an output.
	 * @param Options Container type and passing-mode settings for the param.
	 * @return The FBlueprintPinID of the newly created param.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static FBlueprintPinID AddObjectFunctionParam(UEdGraph* Graph, const FString& ParamName, UClass* ObjectClass,
		bool bInputParam, const FBlueprintFunctionParamOptions& Options = FBlueprintFunctionParamOptions());

	/**
	 * Returns the detail-panel settings of a Blueprint function.
	 * @param Graph The function graph to query.
	 * @return The function's settings, with every field populated.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static FBlueprintFunctionFlags GetFunctionFlags(UEdGraph* Graph);

	/**
	 * Sets detail-panel settings on a Blueprint function. Only the fields set on Flags are
	 * applied; leave a field unset to keep the function's current value for that flag. The
	 * Blueprint must be recompiled for the changes to take effect.
	 * @param Graph The function graph to modify.
	 * @param Flags The flags to apply. Unset fields are left unchanged.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void SetFunctionFlags(UEdGraph* Graph, const FBlueprintFunctionFlags& Flags);

	// -------------------------------------------------------------------------
	// Node / pin queries
	// -------------------------------------------------------------------------

	/**
	 * Retrieves detailed information for a list of Blueprint graph nodes.
	 * @param Nodes The graph nodes to retrieve information from.
	 * @return Information about each node, including type, pins, connections, and position.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static TArray<FBlueprintNodeInfo> GetNodeInfos(const TArray<UEdGraphNode*>& Nodes);

	/**
	 * Returns the function currently bound to a Create Event node.
	 * @param Node The Create Event node.
	 * @return The bound function name, or empty string if none is set.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static FString GetCreateEventFunction(UK2Node_CreateDelegate* Node);

	/**
	 * Binds a function to a Create Event node. Use ListCompatibleEventFunctions to find valid
	 * function names.
	 * @param Node The Create Event node.
	 * @param FunctionName The name of the function to bind.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void SetCreateEventFunction(UK2Node_CreateDelegate* Node, const FString& FunctionName);

	/**
	 * Adds a function graph matching a Create Event node's delegate signature and binds it.
	 *
	 * The generated function's params match the delegate exactly, including the passing mode of
	 * each param. The node's OutputDelegate pin must be connected first; the signature is read
	 * from it. Idempotent - if a graph of the requested name already exists and matches the
	 * delegate it is bound and returned.
	 *
	 * @param Node The Create Event node to bind.
	 * @param FunctionName The name for the new function graph. Empty to generate a name.
	 * @return The function graph, whose entry and return nodes carry the delegate's params.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static UEdGraph* AddMatchingDelegateFunction(UK2Node_CreateDelegate* Node, const FString& FunctionName = FString());

	/**
	 * Adds a custom event matching a Create Event node's delegate signature and binds it.
	 *
	 * The generated event's params match the delegate exactly. Signatures with output params or a
	 * return value cannot be implemented by an event - use AddMatchingDelegateFunction for those.
	 * The node's OutputDelegate pin must be connected first; the signature is read from it.
	 * Idempotent - if an event of the requested name already exists and matches the delegate it
	 * is bound and returned.
	 *
	 * @param Node The Create Event node to bind.
	 * @param EventName The name for the new custom event. Empty to generate a name.
	 * @return The custom event node, whose output pins carry the delegate's params.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static UEdGraphNode* AddMatchingDelegateEvent(UK2Node_CreateDelegate* Node, const FString& EventName = FString());

	/**
	 * Returns the signature a Create Event node's bound function must implement. Each param is
	 * listed on its own line with its type, direction and passing mode, in the terms
	 * AddFunctionParam takes.
	 * @param Node The Create Event node.
	 * @return One line per param, or an empty string if OutputDelegate is not connected.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static FString GetDelegateSignature(UK2Node_CreateDelegate* Node);

	/**
	 * Lists functions that can be bound to a Create Event node.
	 * @param Node The Create Event node.
	 * @return The names of functions valid for binding.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static TArray<FString> ListCompatibleEventFunctions(UK2Node_CreateDelegate* Node);

	/**
	 * Finds nodes in a graph by title, class, and/or execution role. All filters are optional and
	 * ANDed together.
	 * @param Graph The graph to search.
	 * @param Title Case-insensitive substring to match against the node's displayed title. Empty
	 *        matches any title.
	 * @param NodeClass If set, only returns nodes that are instances of this class or its subclasses.
	 * @param bEntryPointsOnly If true, only returns entry point nodes - nodes with an exec output
	 *        but no exec input (event nodes, function entry nodes, macro input tunnels, etc.).
	 * @return All nodes in the graph matching the given filters.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static TArray<UEdGraphNode*> FindNodes(UEdGraph* Graph, const FString& Title = FString(), UClass* NodeClass = nullptr, bool bEntryPointsOnly = false);

	/**
	 * Returns detailed information for all nodes connected to the given node, including itself.
	 * @param Node The starting node.
	 * @return Every node reachable from the given node via any connection.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static TArray<FBlueprintNodeInfo> GetConnectedSubgraph(UEdGraphNode* Node);

	/**
	 * Finds the nodes a graph can create whose palette text or reference matches a query.
	 * @param Graph The graph the nodes would be created in.
	 * @param Query Text matched against each node's menu name, category path, keywords and
	 *        reference, ignoring case and spaces. Must not be empty.
	 * @param ContextPins If set, restricts the results to nodes that can connect to these pins. Macros are not restricted.
	 * @return Each match's reference, which DSL statements and GetNodeTypePins take, with its
	 *         menu name, category and owner as the editor displays them.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static TArray<FBlueprintNodeReferenceMatch> FindNodeReferences(UEdGraph* Graph, const FString& Query, TOptional<TArray<FBlueprintPinID>> ContextPins);

	/**
	 * Finds the references for a node as it appears in the editor's palette.
	 * @param Graph The graph the nodes would be created in.
	 * @param MenuText A menu name, optionally preceded by its category path and '|', e.g.
	 *        "Print String" or "Development|Print String". Case and spaces are ignored.
	 * @return Every node whose palette entry matches, which can be more than one.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static TArray<FBlueprintNodeReferenceMatch> FindReferencesForPaletteEntry(UEdGraph* Graph, const FString& MenuText);

	/**
	 * Returns the pin names and types of the node a reference names, without adding it to the graph.
	 * @param Graph The graph context used to resolve the reference.
	 * @param Reference A node reference as returned by FindNodeReferences, e.g.
	 *        "KismetSystemLibrary.PrintString" or "set self.Health".
	 * @return NodeInfo with input and output pins listing each pin's name and type.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static FBlueprintNodeInfo GetNodeTypePins(UEdGraph* Graph, const FString& Reference);

	/**
	 * Lists the bindable delegate events available on a component.
	 * @param Component The component to query. Must be a component on a Blueprint actor.
	 * @return The names of all bindable events on the component, e.g. OnComponentBeginOverlap.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static TArray<FString> ListComponentEvents(UActorComponent* Component);

	/**
	 * Creates a component bound event node in the event graph.
	 * @param Component The component to bind the event to. Must be a component on a Blueprint actor.
	 * @param EventName The name of the delegate event to bind, e.g. "OnComponentBeginOverlap".
	 * @param Graph The event graph to add the node to.
	 * @return The created or pre-existing component bound event node.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static UEdGraphNode* AddComponentBoundEvent(UActorComponent* Component, const FString& EventName, UEdGraph* Graph);

	// -------------------------------------------------------------------------
	// Node creation, deletion, and layout
	// -------------------------------------------------------------------------

	/**
	 * Adds a timeline to the Blueprint and its node to an event graph.
	 * @param Blueprint The Blueprint to add the timeline to.
	 * @param Graph An event graph of Blueprint; timelines cannot be placed in function graphs.
	 * @param Name The timeline's name, unique among the Blueprint's timelines and variables.
	 * @return The timeline node, which Graph DSL text addresses as `Timeline|<Name>`.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static UEdGraphNode* AddTimeline(UBlueprint* Blueprint, UEdGraph* Graph, const FString& Name);

	/**
	 * Adds the node a reference names to the graph. Entry points such as events are added with
	 * AddEvent and timelines with AddTimeline; add-component nodes cannot be created here.
	 * @param Graph The graph to add a node to.
	 * @param Reference The node reference as returned by FindNodeReferences, e.g.
	 *        "KismetSystemLibrary.PrintString", "set self.Health", "cast Pawn",
	 *        "parent.MyFunction", or a macro like
	 *        "/Engine/EditorBlueprintResources/StandardMacros.ForLoop".
	 * @param Pos The x, y position of the created node.
	 * @return The new node.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static UEdGraphNode* CreateNode(UEdGraph* Graph, const FString& Reference, const FIntPoint& Pos);

	/**
	 * Deletes the node from its graph.
	 * @param Node The node to be deleted.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void DeleteNode(UEdGraphNode* Node);

	/**
	 * Adds a pin to a node that supports dynamic pin addition (Switch, Sequence, commutative
	 * binary operators like Add/Multiply, Make Array, etc.).
	 * @param Node The node to add a pin to. Must support dynamic pin addition.
	 * @return The FBlueprintPinID of the newly added pin.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static FBlueprintPinID AddNodePin(UEdGraphNode* Node);

	/**
	 * Removes a specific pin from a node that supports dynamic pin removal.
	 * @param Node The node to remove a pin from. Must support dynamic pin removal.
	 * @param Pin The FBlueprintPinID of the pin to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void RemoveNodePin(UEdGraphNode* Node, const FBlueprintPinID& Pin);

	/**
	 * Replaces a node's baked-in class reference from OldClass to NewClass in place, and
	 * reconstructs the node so its pins reflect the new type. A no-op if the node already
	 * references NewClass. The Blueprint must be recompiled after retargeting is complete.
	 * @param Node The node to retarget.
	 * @param OldClass The class currently baked into the node.
	 * @param NewClass The replacement class.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void RetargetNodeClass(UEdGraphNode* Node, UClass* OldClass, UClass* NewClass);

	/**
	 * Sets a new position for the node.
	 * @param Node Node to be moved.
	 * @param Pos New x, y position of the node in the graph.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void SetNodePosition(UEdGraphNode* Node, const FIntPoint& Pos);

	/**
	 * Arranges a whole graph in a readable left-to-right layout, per connected component: each
	 * component becomes a horizontal band, execution chains hold a single straight row, and
	 * comment boxes are honored as nested groups and rebuilt around their members. Does not
	 * require an open graph editor.
	 * @param Graph The graph to arrange.
	 * @param PinnedNodes Nodes that keep their current position. They steer placement and are
	 *        avoided, but do not define columns.
	 * @param RestrictToIslandOf When set, only the connected component containing this node is
	 *        arranged; everything else is left alone.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void ArrangeGraphLayered(UEdGraph* Graph, TOptional<TArray<UEdGraphNode*>> PinnedNodes, UEdGraphNode* RestrictToIslandOf = nullptr);

	/**
	 * Arranges Nodes in a readable left-to-right layout, using every other node in Graph as a
	 * fixed anchor so the arranged subset integrates cleanly with the rest of the graph. Comment
	 * boxes whose members are all in the touched region are rebuilt to fit.
	 * @param Graph The graph containing Nodes.
	 * @param Nodes The nodes to arrange.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void ArrangeNodes(UEdGraph* Graph, const TArray<UEdGraphNode*>& Nodes);

	// -------------------------------------------------------------------------
	// Comment boxes (the resizable labeled rectangles, UEdGraphNode_Comment)
	// -------------------------------------------------------------------------

	/**
	 * Adds a comment box (the resizable labeled rectangle) to a Blueprint graph. Pass Nodes to
	 * wrap them in a box sized to their bounds, or pass Rect to place a standalone box.
	 * @param Graph The graph to add the comment box to.
	 * @param CommentText The text displayed on the comment box.
	 * @param Nodes Nodes to wrap. When unset or empty, a standalone box is created.
	 * @param Rect Position and size of a standalone box (min is the top-left corner). Required
	 *        when no nodes are given.
	 * @param Padding Space between the wrapped nodes and the box border, when nodes are given.
	 * @return The created comment box.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static UEdGraphNode_Comment* AddCommentBox(UEdGraph* Graph, const FString& CommentText,
		TOptional<TArray<UEdGraphNode*>> Nodes, TOptional<FBox2D> Rect, int32 Padding = 50);

	/**
	 * Returns the nodes grouped inside a comment box. A box no open editor has touched yet has no registered members,
	 * so then the nodes whose position lies within its bounds are returned, leaving out other comment boxes.
	 * @param CommentBox The comment box to query.
	 * @return The nodes inside the comment box.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static TArray<UEdGraphNode*> GetNodesInCommentBox(UEdGraphNode_Comment* CommentBox);

	/**
	 * Lists all comment boxes in a Blueprint graph.
	 * @param Graph The graph to list comment boxes from.
	 * @return All comment boxes in the graph.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static TArray<UEdGraphNode_Comment*> ListCommentBoxes(UEdGraph* Graph);

	/**
	 * Removes a comment box from its graph.
	 * @param CommentBox The comment box to remove.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void RemoveCommentBox(UEdGraphNode_Comment* CommentBox);

	/**
	 * Returns the text of a comment box.
	 * @param CommentBox The comment box to read.
	 * @return The comment box text.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static FString GetCommentBoxText(UEdGraphNode_Comment* CommentBox);

	/**
	 * Sets the text on a comment box.
	 * @param CommentBox The comment box to update.
	 * @param Text The new comment box text.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void SetCommentBoxText(UEdGraphNode_Comment* CommentBox, const FString& Text);

	// -------------------------------------------------------------------------
	// Node notes (the comment bubble attached to an individual node)
	// -------------------------------------------------------------------------

	/**
	 * Returns the note text on a Blueprint node (the small comment bubble shown over an
	 * individual node).
	 * @param Node The node to read.
	 * @return The note text, or an empty string if no note is set.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static FString GetNodeNote(UEdGraphNode* Node);

	/**
	 * Sets the note text on a Blueprint node (its comment bubble). The bubble is made immediately
	 * visible in the graph editor when a non-empty note is set.
	 * @param Node The node to annotate.
	 * @param Text The note text. Pass an empty string to clear.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void SetNodeNote(UEdGraphNode* Node, const FString& Text);

	/**
	 * Returns whether a node's note bubble is pinned (always visible).
	 * @param Node The node to query.
	 * @return True if the note bubble is pinned, false if it is hover-only.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static bool IsNodeNotePinned(UEdGraphNode* Node);

	/**
	 * Sets whether a node's note bubble is pinned (always visible), vs. only shown on hover.
	 * @param Node The node to update.
	 * @param bPinned True to pin the bubble, false to make it hover-only.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void SetNodeNotePinned(UEdGraphNode* Node, bool bPinned);

	// -------------------------------------------------------------------------
	// Pins
	// -------------------------------------------------------------------------

	/**
	 * Makes a connection between source (output) and dest (input) pins.
	 * @param OutputPin The FBlueprintPinID of the output pin to connect from.
	 * @param InputPin The FBlueprintPinID of the input pin to connect to.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void ConnectPins(const FBlueprintPinID& OutputPin, const FBlueprintPinID& InputPin);

	/**
	 * Breaks two connected pins.
	 * @param OutputPin The FBlueprintPinID of the output pin to disconnect from.
	 * @param InputPin The FBlueprintPinID of the input pin to disconnect from.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void DisconnectPins(const FBlueprintPinID& OutputPin, const FBlueprintPinID& InputPin);

	/**
	 * Sets the value of a Blueprint graph pin. Must be an input pin that supports default values.
	 * @param Pin The FBlueprintPinID of the pin to modify.
	 * @param Value The value to assign as a string; format depends on the pin's data type (e.g.
	 *        "42", "3.14", "true", "Hello World", "/Game/Path/To/Asset.Asset").
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void SetPinValue(const FBlueprintPinID& Pin, const FString& Value);

	/**
	 * Gets the value of a Blueprint graph pin. Must be an input pin that supports default values.
	 * @param Pin The FBlueprintPinID of the pin to read.
	 * @return The value of the pin as a string.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static FString GetPinValue(const FBlueprintPinID& Pin);

	// -------------------------------------------------------------------------
	// Parent class and interfaces
	// -------------------------------------------------------------------------

	/**
	 * Returns the parent class of a Blueprint.
	 * @param Blueprint The Blueprint whose parent class to retrieve.
	 * @return The parent class of the Blueprint's generated class.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static UClass* GetParent(UBlueprint* Blueprint);

	/**
	 * Reparents a Blueprint to a new parent class. The Blueprint must be recompiled afterward.
	 * @param Blueprint The Blueprint to reparent.
	 * @param ParentClass The new parent class.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void SetParent(UBlueprint* Blueprint, UClass* ParentClass);

	/**
	 * Adds an interface to a Blueprint's implemented interfaces. The interface's function-shape
	 * members become function graphs on the Blueprint, and its event-shape members become
	 * overridable events. The Blueprint must be recompiled for the change to take effect.
	 * Idempotent - adding an interface the Blueprint already implements is a no-op.
	 * @param Blueprint The Blueprint to add the interface to.
	 * @param InterfaceClass The interface class to implement.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void AddInterface(UBlueprint* Blueprint, UClass* InterfaceClass);

	/**
	 * Removes an implemented interface from a Blueprint. The Blueprint must be recompiled afterward.
	 * @param Blueprint The Blueprint to remove the interface from.
	 * @param InterfaceClass The interface class to remove.
	 * @param bPreserveFunctions If true, the interface's implemented function graphs are kept as
	 *        normal Blueprint functions instead of being deleted.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void RemoveInterface(UBlueprint* Blueprint, UClass* InterfaceClass, bool bPreserveFunctions = false);

	/**
	 * Lists the interfaces implemented by a Blueprint.
	 * @param Blueprint The Blueprint to query.
	 * @param bIncludeInherited If true, also includes interfaces inherited through the parent
	 *        class chain, including natively-implemented ones.
	 * @return The implemented interface classes.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static TArray<UClass*> ListInterfaces(UBlueprint* Blueprint, bool bIncludeInherited = false);

	// -------------------------------------------------------------------------
	// Member / local variables
	// -------------------------------------------------------------------------

	/**
	 * Adds a member or local variable to a Blueprint. Function Library, Interface and Macro Library
	 * Blueprints hold no member variables.
	 *
	 * @param Blueprint The Blueprint to add the variable to.
	 * @param VariableName The variable name.
	 * @param TypeName The variable type, worded as the Blueprint editor words types: "Integer", "Float",
	 *        "Boolean", "String", "Vector Structure", "Actor Object Reference", "Pawn Class Reference",
	 *        "Actor Soft Object Reference", "Actor Soft Class Reference", "EMyEnum Enum", "Array of Integer",
	 *        "Set of Name", "Map of Name to Float". Native classes, structs and enums use their native name
	 *        ("SceneComponent Object Reference"); assets use their /Package/Asset path. Also accepts the
	 *        shorthands bool, int, float, byte, name, string, text, Vector, Rotator, Transform, Vector2D,
	 *        LinearColor, and the name or object path of a UEnum or UScriptStruct.
	 * @param Options Local-graph, container-type, tooltip, and category settings.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void AddVariable(UBlueprint* Blueprint, const FString& VariableName, const FString& TypeName,
		const FBlueprintAddVariableOptions& Options = FBlueprintAddVariableOptions());

	/**
	 * Adds a member or local variable of a struct type to a Blueprint. Use this to add variables
	 * of any UStruct type, including custom structs and engine structs not in the basic list
	 * supported by AddVariable (e.g. HitResult, GameplayTag).
	 * @param Blueprint The Blueprint to add the variable to.
	 * @param VariableName The variable name.
	 * @param StructType The struct type for this variable.
	 * @param Options Local-graph, container-type, tooltip, and category settings.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void AddStructVariable(UBlueprint* Blueprint, const FString& VariableName, UScriptStruct* StructType,
		const FBlueprintAddVariableOptions& Options = FBlueprintAddVariableOptions());

	/**
	 * Adds a member or local variable that holds an object reference to a Blueprint.
	 * @param Blueprint The Blueprint to add the variable to.
	 * @param VariableName The variable name.
	 * @param ObjectClass The class of object this variable will reference.
	 * @param Options Local-graph, container-type, tooltip, and category settings.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void AddObjectVariable(UBlueprint* Blueprint, const FString& VariableName, UClass* ObjectClass,
		const FBlueprintAddVariableOptions& Options = FBlueprintAddVariableOptions());

	/**
	 * Changes the type of a member or local variable, container included. Getter and setter nodes of the variable, in the
	 * Blueprint and, for a member, its loaded child Blueprints, take the new type; connections the new type cannot take are
	 * broken when the Blueprint compiles. A local variable's default value is cleared. Components are not accepted, nor are event
	 * dispatchers, whose params SetDispatcherSignature changes.
	 * @param Blueprint The Blueprint that declares the variable.
	 * @param VariableName The name of the variable to retype.
	 * @param TypeText The new type, in the wording AddVariable's TypeName accepts: "Integer", "Array of Integer",
	 *        "Set of Name", "Map of Name to Float", "Actor Object Reference", and so on.
	 * @param Graph If set, retypes a local variable of this function graph instead of a member variable. The function
	 *        must have been compiled since it was added.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void ChangeVariableType(UBlueprint* Blueprint, const FString& VariableName, const FString& TypeText, UEdGraph* Graph = nullptr);

	/**
	 * Lists a Blueprint's variables in one scope, leaving out ones a graph cannot read.
	 * @param Blueprint The Blueprint to list variables for.
	 * @param Scope Which variables to list; MEMBER when unset. MEMBER leaves out inherited
	 *        variables unless bIncludeInherited is set.
	 * @param Graph The function graph whose local variables to list. Required for the LOCAL
	 *        scope, and not accepted for the others.
	 * @param bIncludeInherited Also report members inherited from the parent class chain, named
	 *        in fully qualified form. MEMBER scope only.
	 * @return One entry per variable a Blueprint graph may read, each saying whether it may also
	 *         be written.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read", PythonCallable), Category = "BlueprintToolset")
	static TArray<FBlueprintVariableInfo> ListVariables(UBlueprint* Blueprint, TOptional<EBlueprintVariableScope> Scope,
		UEdGraph* Graph = nullptr, bool bIncludeInherited = false);

	/**
	 * Sets whether a member variable is editable per-instance on actors placed in the level.
	 * @param Blueprint The Blueprint containing the variable.
	 * @param VariableName The name of the member variable to modify.
	 * @param bInstanceEditable True to make the variable editable on instances, false to hide it.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void SetVariableInstanceEditable(UBlueprint* Blueprint, const FString& VariableName, bool bInstanceEditable);

	/**
	 * Gets whether a member variable is Blueprint Read Only (graphs can read but not write it).
	 * @param Blueprint The Blueprint containing the variable.
	 * @param VariableName The name of the member variable to query.
	 * @return True if the variable is Blueprint Read Only.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static bool GetVariableReadOnly(UBlueprint* Blueprint, const FString& VariableName);

	/**
	 * Sets whether a member variable is Blueprint Read Only. A read-only variable can still be
	 * read by graphs, but a setter can no longer be created for it. Local variables are not
	 * supported. The Blueprint must be recompiled for the change to take effect.
	 * @param Blueprint The Blueprint containing the variable.
	 * @param VariableName The name of the member variable to modify.
	 * @param bReadOnly True to make the variable Blueprint Read Only, false to make it writable.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void SetVariableReadOnly(UBlueprint* Blueprint, const FString& VariableName, bool bReadOnly);

	/**
	 * Gets the replication mode of a Blueprint member variable.
	 * @param Blueprint The Blueprint containing the variable.
	 * @param VariableName The name of the member variable to query.
	 * @return The replication mode (NONE, REPLICATED, or REP_NOTIFY).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static EBlueprintVariableReplication GetVariableReplication(UBlueprint* Blueprint, const FString& VariableName);

	/**
	 * Sets the replication mode on a Blueprint member variable. REP_NOTIFY will automatically
	 * create an OnRep_ function on the Blueprint if one does not already exist.
	 * @param Blueprint The Blueprint containing the variable.
	 * @param VariableName The name of the member variable to modify.
	 * @param Replication Replication mode (NONE, REPLICATED, or REP_NOTIFY).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void SetVariableReplication(UBlueprint* Blueprint, const FString& VariableName, EBlueprintVariableReplication Replication);

	/**
	 * Gets the detail-panel flags of a Blueprint member variable.
	 * @param Blueprint The Blueprint containing the variable.
	 * @param VariableName The name of the member variable to query.
	 * @return Every flag of the variable.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static FBlueprintVariableFlags GetVariableFlags(UBlueprint* Blueprint, const FString& VariableName);

	/**
	 * Sets detail-panel flags of a Blueprint member variable. Every set field is checked against the variable's type
	 * before any is applied. The Blueprint must be recompiled for the change to take effect.
	 * @param Blueprint The Blueprint containing the variable.
	 * @param VariableName The name of the member variable to modify.
	 * @param Flags The flags to change; unset fields keep their current value.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void SetVariableFlags(UBlueprint* Blueprint, const FString& VariableName, const FBlueprintVariableFlags& Flags);

	/**
	 * Gets the user-defined category of a Blueprint variable. Categories group variables in the
	 * My Blueprint panel. Variables with no explicit category default to the Blueprint's name.
	 * @param Blueprint The Blueprint containing the variable.
	 * @param VariableName The name of the variable to query.
	 * @param Graph If set, reads a local variable in this function graph instead of a member variable.
	 * @return The category, or an empty string if the variable has no custom category override.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static FString GetVariableCategory(UBlueprint* Blueprint, const FString& VariableName, UEdGraph* Graph = nullptr);

	/**
	 * Sets the user-defined category on a Blueprint variable. Pass an empty string to reset to
	 * the default (the Blueprint's name).
	 * @param Blueprint The Blueprint containing the variable.
	 * @param VariableName The name of the variable to modify.
	 * @param Category The new category text.
	 * @param Graph If set, modifies a local variable in this function graph instead of a member variable.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", PythonCallable), Category = "BlueprintToolset")
	static void SetVariableCategory(UBlueprint* Blueprint, const FString& VariableName, const FString& Category, UEdGraph* Graph = nullptr);

	/**
	 * Gets the tooltip shown for a Blueprint variable in the editor.
	 * @param Blueprint The Blueprint containing the variable.
	 * @param VariableName The name of the variable to query.
	 * @param Graph If set, reads a local variable in this function graph instead of a member variable.
	 * @return The tooltip text, or an empty string if no tooltip is set.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static FString GetVariableTooltip(UBlueprint* Blueprint, const FString& VariableName, UEdGraph* Graph = nullptr);

	/**
	 * Sets the tooltip shown for a Blueprint variable in the editor.
	 * @param Blueprint The Blueprint containing the variable.
	 * @param VariableName The name of the variable to modify.
	 * @param Tooltip The new tooltip text. Pass empty to clear.
	 * @param Graph If set, modifies a local variable in this function graph instead of a member variable.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void SetVariableTooltip(UBlueprint* Blueprint, const FString& VariableName, const FString& Tooltip, UEdGraph* Graph = nullptr);

	/**
	 * Removes a member or local variable from a Blueprint.
	 * @param Blueprint The Blueprint to remove the variable from.
	 * @param VariableName The name of the variable to remove.
	 * @param Graph If set, removes a local variable from this function graph instead of a member variable.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void RemoveVariable(UBlueprint* Blueprint, const FString& VariableName, UEdGraph* Graph = nullptr);

	/**
	 * Moves a member variable to another place in the order the My Blueprint panel and the details panel list the
	 * Blueprint's variables in.
	 * @param Blueprint The Blueprint that has the variable.
	 * @param VariableName The name of the member variable to move.
	 * @param NewIndex Its new position among the member variables ListVariables returns, from 0.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void MoveVariable(UBlueprint* Blueprint, const FString& VariableName, int32 NewIndex);

	/**
	 * Moves a member variable this Blueprint declares up to its parent Blueprint, as the editor's Move to Parent Class
	 * does: the parent declares it with this Blueprint's default value, and this Blueprint's nodes keep using it, now
	 * inherited. Compile both Blueprints afterward.
	 * @param Blueprint The Blueprint that declares the variable; its parent class must be a Blueprint's.
	 * @param VariableName The name of the member variable to move.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void MoveVariableToParent(UBlueprint* Blueprint, const FString& VariableName);

	/**
	 * Moves a member category ahead of another in the order the My Blueprint panel lists categories in, as dragging
	 * one category onto another there does. Categories order by their root, the text before the first "|".
	 * @param Blueprint The Blueprint whose categories to reorder.
	 * @param Category A category of one of the Blueprint's variables, functions, macros or event dispatchers.
	 * @param BeforeCategory Another such category; Category is listed just before it.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void MoveCategory(UBlueprint* Blueprint, const FString& Category, const FString& BeforeCategory);

	/**
	 * Renames a member or local variable of a Blueprint. Nodes that read or write the variable follow the new name,
	 * and a local variable keeps its default value.
	 * @param Blueprint The Blueprint that has the variable.
	 * @param VariableName The current name of the variable.
	 * @param NewName The new name; must not be used by another member of the Blueprint, or by a param or local of Graph.
	 * @param Graph If set, renames a local variable of this function graph instead of a member variable. The function
	 *        must have been compiled since it was added.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void RenameVariable(UBlueprint* Blueprint, const FString& VariableName, const FString& NewName, UEdGraph* Graph = nullptr);

	// -------------------------------------------------------------------------
	// Event dispatchers
	// -------------------------------------------------------------------------

	/**
	 * Adds an event dispatcher to a Blueprint.
	 * @param Blueprint The Blueprint to add the dispatcher to.
	 * @param Name The name of the new event dispatcher.
	 * @return The event dispatcher graph.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static UEdGraph* AddEventDispatcher(UBlueprint* Blueprint, const FString& Name);

	/**
	 * Lists all event dispatchers defined on a Blueprint.
	 * @param Blueprint The Blueprint to list event dispatchers for.
	 * @return The event dispatcher graphs, one per dispatcher.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "BlueprintToolset")
	static TArray<UEdGraph*> ListEventDispatchers(UBlueprint* Blueprint);

	/**
	 * Replaces an event dispatcher's params with copies of a function's params, as the dispatcher's Copy Signature
	 * From option does. Nodes that call or bind the dispatcher take the new params when the Blueprint compiles.
	 * @param DispatcherGraph The event dispatcher graph, as AddEventDispatcher or ListEventDispatchers returns it.
	 * @param FunctionName The name of a function of the Blueprint or its parent classes, or of another dispatcher. It
	 *        must have no outputs and be usable as an event.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void SetDispatcherSignature(UEdGraph* DispatcherGraph, const FString& FunctionName);

	/**
	 * Renames an event dispatcher of a Blueprint. Nodes that call, bind, unbind or clear it, in this Blueprint and in other
	 * loaded Blueprints, follow the new name.
	 * @param Blueprint The Blueprint that has the dispatcher.
	 * @param Name The current name of the dispatcher.
	 * @param NewName The new name; must not be used by another member of the Blueprint.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "BlueprintToolset")
	static void RenameDispatcher(UBlueprint* Blueprint, const FString& Name, const FString& NewName);

	/**
	 * Returns why no variable, param or local can have Type, or an empty string when one can: Type names a class, struct
	 * or enum that is not a Blueprint type, an interface reference to a class that is not an interface, or a set or map
	 * whose element or key can't be hashed. TypeText is the type's spelling, which the refusal quotes.
	 */
	static FString FindVariableTypeRefusal(const FEdGraphPinType& Type, const FString& TypeText);

	/**
	 * Retypes Local, a local variable of Entry's function, to NewType without FBlueprintEditorUtils::ChangeLocalVariableType's
	 * confirmation dialog, which nothing answers during a tool call: clears its default and reconstructs the nodes that use it.
	 * Scope is the function's compiled scope, which the nodes reference the local through.
	 */
	static void RetypeLocalVariable(UBlueprint& Blueprint, UK2Node_FunctionEntry& Entry, FBPVariableDescription& Local,
		const UStruct* Scope, const FEdGraphPinType& NewType);

	//~ Begin UToolsetDefinition interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition interface

private:
	// -------------------------------------------------------------------------
	// Shared helpers
	// -------------------------------------------------------------------------

	/** RAII guard restoring a Blueprint package's dirty flag on scope exit. Null blueprint is a no-op. */
	struct FPreservePackageDirty
	{
		explicit FPreservePackageDirty(UBlueprint* InBlueprint);
		~FPreservePackageDirty();
		UBlueprint* Blueprint = nullptr;
		bool bWasDirty = false;
	};

	/** Returns pins on Node in the given direction, via UBlueprintEditorLibrary::ListAllPins. */
	static TArray<FBlueprintGraphPin> ListPins(UEdGraphNode* Node, EEdGraphPinDirection Direction);

	/** Resolves an FBlueprintPinID to a live pin. Raises and returns an invalid pin if out of range. */
	static FBlueprintGraphPin ResolvePin(const FBlueprintPinID& PinId);

	/** Returns the FBlueprintPinID (node, direction, index) identifying Pin among its siblings. */
	static FBlueprintPinID PinToId(const FBlueprintGraphPin& Pin);

	/** Formats a pin as "output[index] name (type)" from its FBlueprintPinID coordinates. */
	static FString PinLabel(const FBlueprintGraphPin& Pin, const FBlueprintPinID& PinId);

	/** Lists a node's pins as "output[index] name (type)", nearest Target's index first if set. */
	static FString DescribeNodePins(UEdGraphNode* Node, const FBlueprintPinID* Target = nullptr);

	/** Lists connections on Node, oriented producer -> consumer, or "(none)". */
	static FString DescribeNodeConnections(UEdGraphNode* Node, const FBlueprintPinID* Target = nullptr);

	/** Returns the reference, position, and pin info for a single node. */
	static FBlueprintNodeInfo GetNodeInfo(UEdGraphNode* Node);

	/** Creates the node Reference names at Pos, raising CreateNodeRefusal's error if the library refuses it. */
	static UEdGraphNode* CreateReferencedNode(UEdGraph* Graph, const FString& Reference, const FIntPoint& Pos);

	/**
	 * Returns the error for a Reference the library refused with LibraryError. A palette type id
	 * gets its matching references, and a toolset-only palette prefix the tool or reference to use
	 * instead.
	 */
	static FString CreateNodeRefusal(UEdGraph* Graph, const FString& Reference, const FString& LibraryError);

	/** Raises and returns false if Graph is null or its Blueprint has no generated class, which leaves it without a node palette. */
	static bool RequirePaletteGraph(UEdGraph* Graph);

	/** Creates a node with Create, reads its NodeInfo and removes it, leaving the package's dirty flag as it was. Empty if Create returns null. */
	static FBlueprintNodeInfo ProbeNodePins(UEdGraph* Graph, TFunctionRef<UEdGraphNode*()> Create);

	/** Refuses a comment box passed to one of the node-note verbs. Raises if Node is a comment box. */
	static bool RejectCommentBox(UEdGraphNode* Node, const FString& Verb, const FString& Instead = FString());

	/** Returns the Blueprint owning a graph node, walking the outer chain. Raises and returns null if none. */
	static UBlueprint* BlueprintForNode(UEdGraphNode* Node);

	/** True if Graph is an event dispatcher graph. */
	static bool IsDispatcherGraph(UEdGraph* Graph);

	/** True if Graph is a function graph (holds function params and local variables). */
	static bool IsFunctionGraph(UEdGraph* Graph);

	/** Returns a graph editor for Graph after asserting it is a function graph. Raises and returns null otherwise. */
	static UBlueprintGraphEditor* FunctionGraphEditor(UEdGraph* Graph);

	/**
	 * Renders candidate strings for an error message: every item (in the order given) when
	 * there are at most Threshold of them, otherwise the first Show plus a truncation count and
	 * HowToList. Sort Items with SortStringsClosestTo first for a "nearest match" ordering.
	 */
	static FString SummarizeOptions(const TArray<FString>& Items, const FString& HowToList, int32 Threshold = 30, int32 Show = 10);

	/** Sorts Items in place, nearest Target first, by Levenshtein edit distance. */
	static void SortStringsClosestTo(TArray<FString>& Items, const FString& Target);

	/** Applies each set (non-unset) field of Flags via its individual setter. */
	static void ApplyFunctionFlags(UBlueprintGraphEditor* GraphEditor, const FBlueprintFunctionFlags& Flags);

	/**
	 * Converts a type name to a pin type: the type words PinTypeFromText reads ("Integer", "Pawn Class Reference", "Map of Name to Float"),
	 * then the shorthands ("bool", "Vector", "EMyEnum", ...). Raises and returns unset on an unknown name, a by-ref spelling, a container
	 * spelling when ContainerType is also set, a set or map spelling whose element or key type cannot be hashed, an interface reference
	 * to a class that is not an interface, or a type that is not a Blueprint type. bForParam words the by-ref refusal for a param.
	 */
	static TOptional<FEdGraphPinType> MakeVariableType(const FString& TypeName, TOptional<EBlueprintContainerType> ContainerType, bool bForParam);

	/** Resolves a UEnum or UScriptStruct from a bare name or a full object path. Returns null if not found. */
	static UObject* ResolveEnumOrStruct(const FString& TypeName);

	/**
	 * Returns PinType wrapped in the requested container, or PinType unchanged if ContainerType is unset.
	 * Raises and returns unset if ContainerType asks for a set whose element type can't be hashed. A map is keyed by String, which can.
	 */
	static TOptional<FEdGraphPinType> ApplyContainer(const FEdGraphPinType& PinType, TOptional<EBlueprintContainerType> ContainerType);

	/** Raises and returns false if PinType is a set or map whose element or key type can't be hashed. TypeText names the type in the refusal. */
	static bool CheckContainerHashable(const FEdGraphPinType& PinType, const FString& TypeText);

	/** Returns PinType with the requested passing mode. Raises and returns unset on an invalid combination. */
	static TOptional<FEdGraphPinType> ApplyPassingMode(UEdGraph* Graph, const FEdGraphPinType& PinType, bool bInputParam, bool bPassByReference, bool bIsConst);

	/** Returns a short type label for error messages: a struct/enum's schema title, or its schema. */
	static FString PinTypeLabel(const FEdGraphPinType& PinType);

	/** Returns a pin type's label and, when set, its passing mode, for error messages. */
	static FString PinTypeDescription(const FEdGraphPinType& PinType);

	/**
	 * Idempotency guard for param adds. Returns the existing param's id when one of the same
	 * name, type and passing mode already exists. Returns unset (with bOutRaised false) when
	 * the name is free. Raises and sets bOutRaised true when the name is taken by a param whose
	 * type or passing mode differs.
	 */
	static TOptional<FBlueprintPinID> ParamCollision(UEdGraph* Graph, const FString& ParamName, const FEdGraphPinType& RequestedType, bool bInputParam, bool& bOutRaised);

	/** Returns the PinInfo for each input or output param of a function/dispatcher graph (the exec pin excluded). */
	static TArray<FBlueprintPinInfo> ParamPinInfos(UEdGraph* FunctionGraph, bool bInputParam);

	/** True if ParamName names an existing input or output param of FunctionGraph. */
	static bool ParamNameExists(UEdGraph* FunctionGraph, const FString& ParamName, bool bInputParam);

	/** Returns a function graph's entry node (bInputParam) or its result nodes. */
	static TArray<UK2Node_EditablePinBase*> ParamTerminalNodes(UEdGraph* Graph, bool bInputParam);

	/** Raises unless Graph is a function graph (not a dispatcher) with an input or output param named ParamName. */
	static bool AssertParamEditable(UEdGraph* Graph, const FString& ParamName, bool bInputParam);

	/** Raises if Graph is an event dispatcher and bInputParam is false (dispatchers have no outputs). */
	static bool AssertDispatcherInputOnly(UEdGraph* Graph, bool bInputParam);

	/** Adds a parameter to an event dispatcher graph and returns its id. Raises on failure. */
	static TOptional<FBlueprintPinID> AddDispatcherParam(UEdGraph* Graph, const FString& ParamName, const FEdGraphPinType& PinType);

	/** Shared implementation for AddFunctionParam / AddStructFunctionParam / AddObjectFunctionParam. */
	static FBlueprintPinID AddFunctionParamWithType(UEdGraph* Graph, const FString& ParamName, FEdGraphPinType PinType,
		bool bInputParam, const FBlueprintFunctionParamOptions& Options);

	/**
	 * Returns a scope's variable names, whether or not a graph may access them. Raises and returns
	 * unset on an invalid scope/graph pairing, so callers can distinguish "already raised, stop"
	 * from a real (possibly empty) result.
	 */
	static TOptional<TArray<FString>> VariableNames(UBlueprint* Blueprint, EBlueprintVariableScope Scope, UEdGraph* Graph, bool bIncludeInherited = false);

	/** Returns the variable names of Blueprint's components (including inherited), each name once. */
	static TArray<FString> ComponentVariableNames(UBlueprint* Blueprint);

	/** Raises if VariableName is not a member/local variable of Blueprint (or Graph, when set). */
	static bool AssertVariableExists(UBlueprint* Blueprint, const FString& VariableName, UEdGraph* Graph = nullptr);

	// The root categories of Blueprint's own variables, event dispatchers, functions and macros, in member order.
	static TArray<FString> MemberCategoryRoots(UBlueprint* Blueprint);

	/** Raises and returns null unless VariableName is a compiled member variable of Blueprint. */
	static const FProperty* FlaggableMemberProperty(UBlueprint* Blueprint, const FString& VariableName);

	/** Raises and returns false if a set field of Flags does not apply to the member Property of Blueprint. */
	static bool AssertVariableFlagsApply(UBlueprint* Blueprint, const FProperty& Property, const FBlueprintVariableFlags& Flags);

	/** Raises and returns null unless EventNode is a custom event node whose replication may be changed. */
	static UK2Node_CustomEvent* ReplicableCustomEvent(UEdGraphNode* EventNode, bool bForWrite);

	/** Raises, naming the reason, unless Blueprint can implement InterfaceClass without renaming or replacing any member. */
	static bool AssertInterfaceImplementable(UBlueprint* Blueprint, UClass* InterfaceClass);

	/** Returns the compiled function of Graph that holds its locals, or raises and returns null if it has none yet. */
	static UFunction* LocalVariableScope(UBlueprint* Blueprint, UEdGraph* Graph);

	/** ChangeVariableType for a local variable of Graph, which the caller has checked exists. */
	static void ChangeLocalVariableType(UBlueprint* Blueprint, FName VarName, const FString& TypeText, UEdGraph* Graph);

	/** Raises, naming what holds it, if Name cannot be given to a new member variable (or a new local of Graph, when set). */
	static bool AssertVariableNameFree(UBlueprint* Blueprint, const FString& Name, UEdGraph* Graph);

	/** Raises and returns false unless NewName may replace member Name of Blueprint; Kind names the member in the message. */
	static bool AssertMemberNameFree(UBlueprint* Blueprint, const FString& Kind, const FString& Name, const FString& NewName);

	/**
	 * Idempotency guard for variable adds; see ParamCollision. Returns true when a variable of
	 * the same name and type already exists (the add is a no-op). Returns false (with
	 * bOutRaised false) when the name is free. Raises and sets bOutRaised true when the name is
	 * taken by a variable of another type.
	 */
	static bool VariableCollision(UBlueprint* Blueprint, const FString& Name, const FEdGraphPinType& RequestedType, UEdGraph* Graph, bool& bOutRaised);

	/** Shared implementation for AddVariable / AddStructVariable / AddObjectVariable. */
	static void AddVariableWithType(UBlueprint* Blueprint, const FString& Name, FEdGraphPinType VarType, const FBlueprintAddVariableOptions& Options);

	/** Raises RuntimeError-equivalent if Node's OutputDelegate pin is not connected. */
	static bool EnsureDelegateConnected(UEdGraphNode* Node);

	/** Raises if the delegate signature cannot be read from Node's OutputDelegate pin. */
	static bool EnsureDelegateSignatureResolved(UK2Node_CreateDelegate* Node);

	/** Raises if Node resolves its function against a class other than its owning Blueprint. */
	static bool EnsureDelegateBindsHere(UK2Node_CreateDelegate* Node);

	/** Returns a name-collision hint for a create failure, empty when RequestedName is empty. */
	static FString NameInUseHint(const FString& RequestedName);

	/**
	 * Binds a Create Event node to a function or custom event of its Blueprint; raises if it does not match the delegate's
	 * signature. Opens no transaction: SetCreateEventFunction and AddMatchingDelegate* open theirs before calling it.
	 */
	static void BindCreateEventFunction(UK2Node_CreateDelegate* Node, const FString& FunctionName);

	/** Returns the SetCreateEventFunction/AddMatchingDelegate* error naming the required signature and compatible functions. */
	static FString DelegateBindingError(UK2Node_CreateDelegate* Node, const FString& FunctionName, const FString& Remedy = FString());

	friend class FBlueprintToolsetSpec;
};
