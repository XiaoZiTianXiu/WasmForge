// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "BlueprintReferences/BlueprintReferenceNaming.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Math/Vector2D.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class UBlueprint;
class UBlueprintNodeSpawner;
class UClass;
class UEdGraph;
class UEdGraphNode;
class FProperty;
class UFunction;
class UK2Node_Event;

namespace UE::BlueprintReferences::Private
{
	enum class EBuiltInEntry : uint8
	{
		Custom,
		Signature,
		WidgetAnimation,
	};

	struct FBuiltInEntryPrefix
	{
		const TCHAR* Prefix;
		EBuiltInEntry Kind;
	};

	// The entry prefixes the library reads itself. Routing, family validation and the CreateEntryPoint message all read this list.
	TConstArrayView<FBuiltInEntryPrefix> BuiltInEntryPrefixes();

	// A node class with no identity of its own spells "|" and its class name without the K2Node_ prefix.
	inline constexpr const TCHAR* NodeTokenMark = TEXT("|");
	inline constexpr const TCHAR* NodeClassNamePrefix = TEXT("K2Node_");

	/** How the library treats a node class it knows by name. A class holds one row; a row with a verb is spelled under that verb. */
	enum class EBuiltInRole : uint8
	{
		// Only its verb is known.
		Plain,

		// Somewhere execution enters; reads back as "entry ...".
		Entry,

		// A declaration (a timeline, an add-component node) that reads back as its token and is created by its own library function.
		Anchor,
	};

	struct FBuiltInNodeKind
	{
		UClass* (*NodeClass)();
		EBuiltInRole Role;
		EReferenceVerb Verb;

		// Entry only: subclasses are read through the row as well.
		bool bIncludesSubclasses;

		// Anchor only: the library function that declares the node.
		FName (*DeclaringFunction)();
	};

	TConstArrayView<FBuiltInNodeKind> BuiltInNodeKinds();

	// The row whose class is exactly Class.
	const FBuiltInNodeKind* FindBuiltInNodeKind(const UClass* Class);

	// Whether Class is, or for an including row derives from, a built-in entry or anchor class.
	bool IsBuiltInEntryClass(const UClass& Class);

	// The anchor row for Class or null.
	const FBuiltInNodeKind* FindAnchorKind(const UClass& Class);

	// The token a class without an identity of its own spells.
	FString NodeTokenForClassName(const UClass& NodeClass);

	// The anchor row whose token is Token, or null.
	const FBuiltInNodeKind* FindAnchorKindForToken(const FString& Token);

	// The one refusal text for a declaration spelled where a node or an entry point is wanted.
	FString DeclarationMessage(const FString& Spelled, const FBuiltInNodeKind& Anchor);

	/** The words a select spells for its non-enum index types, one row per category. */
	struct FSelectIndexWord
	{
		const TCHAR* Word;
		FName Category;
	};

	TConstArrayView<FSelectIndexWord> SelectIndexWords();

	// The row for an index category or for a spelled word, or null.
	const FSelectIndexWord* FindSelectIndexWord(FName Category);
	const FSelectIndexWord* FindSelectIndexWord(const FString& Word);

	/**
	 * One row per node class whose identity is a type under a verb. FromNode spells a live node and FromSpawner an
	 * unspawned action, so reads and the palette listing cannot drift apart. An empty spelling falls through to the
	 * palette machinery; a null FromSpawner means the class never lists. The first matching row wins, so the enum
	 * switch precedes the generic switch row.
	 */
	struct FTypeRefRow
	{
		UClass* (*NodeClass)();
		FString (*FromNode)(const UEdGraphNode& Node);
		FString (*FromSpawner)(const UBlueprintNodeSpawner& Spawner);
	};

	const FTypeRefRow* TypeRefRowFor(const UClass* NodeClass);

	// The full reference (verb included) a row spells for a spawner; empty when the row or its verb declines.
	FString TypeRefReferenceForSpawner(const FTypeRefRow& Row, const UBlueprintNodeSpawner& Spawner);

	// The verb a node class is spelled under, by exact class name; None for a plain reference.
	EReferenceVerb VerbForNodeClass(const UClass& NodeClass);

	bool IsMemberDelegateNodeClass(const UClass& NodeClass);

	// "self.Macro" for one of Blueprint's own macros, else the library's /Package/Asset path and the macro name.
	FString MacroReference(const UEdGraph& MacroGraph, const UBlueprint* Context);

	// "Owner.Member", with the owner spelled as MemberOwnerSpelling does.
	FString MemberReferenceText(const UClass& Owner, const FString& Member, const UBlueprint* Context);

	/**
	 * Whether the editor's own placement rules let Node into Graph, the judgement creation and the palette listing share. A node kind can refuse
	 * a graph through IsCompatibleWithGraph (an input event in a graph that cannot take input, an async task in a function graph); that refusal
	 * leaves OutReasons empty. Calls and macro instances state their rules in CanPasteHere and, for calls, the action filter's access check:
	 * the refusal then fills OutReasons with the likely reasons. Other node kinds are not asked, since CanPasteHere refuses by default for some
	 * of them (events).
	 */
	bool IsNodeAllowedInGraph(UEdGraphNode& Node, UEdGraph& Graph, UBlueprint& Blueprint, FString& OutReasons);

	/**
	 * Why a reference with Verb may not act on Property of Scope, or empty when it may; creation and the palette listing share it. A variable
	 * must be accessible to Blueprints (and not read-only to be set). A dispatcher is added to when BlueprintAssignable, removed from or cleared
	 * when assignable or callable, and called when BlueprintCallable, as the palette's own delegate actions are gated. A private member is
	 * refused outside its owning class and a protected one outside its subclasses, judged from Accessor's class as the palette's access filter
	 * does. The text completes "<member> ...", e.g. "is read-only".
	 */
	FString MemberOperationRefusal(const FProperty& Property, const UClass& Scope, EReferenceVerb Verb, const UBlueprint& Accessor);

	// Whether Class declared a family that validation excluded and is not a class the library reads itself.
	bool DeclaresUnusableFamily(const UClass& Class);

	// Whether nodes of Class are only created through an entry spelling: node kinds that name themselves (IK2Node_EventNodeInterface) and component bound events.
	bool IsEntryHeadNodeClass(const UClass& Class);

	// The identity after "entry " that Node reads back as when it is an entry node of a family; empty for a node without one.
	FString FamilyIdentityForNode(const UEdGraphNode& Node);

	// The identity Node reads back as when it is a node of a node family; empty for a node without one.
	FString NodeFamilyIdentityForNode(const UEdGraphNode& Node);

	// The class a self reference on Blueprint resolves in: the skeleton class, or the generated class when there is no skeleton.
	UClass* BlueprintSelfScope(const UBlueprint& Blueprint);

	/** What a UMG widget animation event node binds to: the animation's member name, the event (Started or Finished) and the user tag. */
	struct FWidgetAnimationEventFields
	{
		FName Animation;
		FString Action;
		FName UserTag;
	};

	// UK2Node_WidgetAnimationEvent, or null when UMGEditor is not loaded. This module does not link UMGEditor, so the class is found by path.
	UClass* WidgetAnimationEventClass();

	// Reads Node's binding by reflection; false when Node is not a widget animation event or its event value has no name.
	bool ReadWidgetAnimationEventFields(const UEdGraphNode& Node, FWidgetAnimationEventFields& OutFields);

	// The identity after "entry ", or empty when a part holds a '|' and so would not split back.
	FString MakeWidgetAnimationEventIdentity(const FWidgetAnimationEventFields& Fields);

	// Splits Body, which starts with WidgetAnimationEventPrefix; false with OutError when it is not "WidgetAnimation|<Animation>|<Action>[|<UserTag>]".
	bool ParseWidgetAnimationEventIdentity(const FString& Body, FWidgetAnimationEventFields& OutFields, FString& OutError);

	/**
	 * The class a member of Owner is judged on when a reference names it from Blueprint, the same one creation resolves the reference in:
	 * the Blueprint's own class when the reference spells the owner as self, which is where a category the Blueprint hides is hidden, else
	 * the owner itself.
	 */
	const UClass* MemberAccessScope(const UClass& Owner, const UBlueprint& Blueprint);

	// The selection type a typed switch spells, or empty when its class or type is ambiguous or untyped.
	FString SwitchTypeSpelling(const UEdGraphNode* Node);

	// A select word ("bool", "int", "byte") or the enum's reference; empty for any other index type.
	FString SelectIndexSpelling(const UEdGraphNode* Node);

	// Non-enum switch classes keyed by the reference spelling of their selection type.
	const TMap<FString, TArray<UClass*>>& SwitchClassesBySpelling();

	/**
	 * The spawner a plain function reference creates its node from: the registry's factory binding for an async task,
	 * else the function spawner, which picks the node class from the function's metadata.
	 */
	UBlueprintNodeSpawner* SpawnerForFunction(const UFunction& Function);

	// The node class SpawnerForFunction creates, cached per function. A call node of any other class spells no reference.
	const UClass* CreationNodeClassForFunction(const UFunction& Function);

	/**
	 * Whether Blueprint can implement an event declared on Owner: its class is a child of Owner or implements it as an
	 * interface anywhere in the chain, the same rule the editor's event filter applies.
	 */
	bool CanBlueprintOwnEvent(const UBlueprint& Blueprint, const UClass& Owner);

	// The function graph of Blueprint or of an interface it implements that carries Name. Macros and event graph pages are not function graphs.
	UEdGraph* FindOwnFunctionGraph(const UBlueprint& Blueprint, FName Name);

	/**
	 * The editor's rule for implementing an inherited function (SMyBlueprint::ImplementFunction): an event node only when the function is
	 * shaped like an event and no function graph of Blueprint or of a parent Blueprint carries its name, since a parent that implemented it as a
	 * function graph makes every child do the same.
	 */
	bool ShouldImplementAsEvent(const UBlueprint& Blueprint, const UFunction& Declaration);

	// Whether Function, or the declaration its override chain starts from, can be implemented as an event node that Blueprint may own.
	bool CanImplementAsEvent(const UBlueprint& Blueprint, const UFunction& Function);

	// Whether a Blueprint can implement Function at all, as an event node or as an override function graph.
	bool CanImplementFunction(const UBlueprint& Blueprint, const UFunction& Function);

	enum class EOverrideGraphOutcome : uint8
	{
		Created,
		Existing,
		NotOverridable,
		ExistsAsEventNode,
	};

	/**
	 * Creates the override function graph for the inherited or interface function FunctionName, the way the editor's override menu does.
	 * Existing returns the graph that already carries the name; ExistsAsEventNode returns null and reports the event node through
	 * OutExistingEvent.
	 */
	UEdGraph* CreateOverrideFunctionGraph(UBlueprint& Blueprint, FName FunctionName, EOverrideGraphOutcome& OutOutcome, const UK2Node_Event** OutExistingEvent = nullptr);

	/**
	 * Whether a plain reference to Function creates a call. A function of another Blueprint is judged by its compiled class,
	 * where the compiler has marked bound-event and timeline stubs internal, rather than by its skeleton.
	 */
	bool IsCallableFunction(const UBlueprint& Blueprint, const UFunction& Function);

	FString ReferenceForNode(const UEdGraphNode& Node);

	FString AnchorNameForNode(const UEdGraphNode& Node);

	// Creates the node Reference names in Graph. Null with OutError set when the reference is malformed or refused, entry points included.
	UEdGraphNode* CreateFromReference(UEdGraph& Graph, const FString& Reference, FVector2D Location, FString& OutError, ECreateRefusal* OutRefusal = nullptr);

	// Creates the entry point Identity names, with or without the leading "entry ". Null with OutError set when it is malformed or refused.
	UEdGraphNode* CreateEntryPointFromIdentity(UEdGraph& Graph, const FString& Identity, FVector2D Location, FString& OutError);

	// Resets this unit's caches; used when the subscriptions are released.
	void ResetNodeReferenceCaches();

	// The shared invalidation calls these: the creation classes go stale with any registry entry change (a recompiled skeleton replaces its
	// functions), the switch classes only when classes or modules change.
	void ClearCreationClassCache();
	void ClearSwitchClassCache();

	// How many functions the creation-class cache holds; for tests.
	int32 CreationClassCacheCount();
}
