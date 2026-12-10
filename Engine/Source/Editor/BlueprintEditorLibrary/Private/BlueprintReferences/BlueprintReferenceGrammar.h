// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "K2Node_ReferenceIdentityInterface.h"
#include "Math/Vector2D.h"

#define UE_API BLUEPRINTEDITORLIBRARY_API

class FField;
class UBlueprint;
class UClass;
class UEdGraph;
class UEdGraphNode;
class UField;
class UObject;

/**
 * The grammar node references are spelled in, and the pieces of the library a caller composing or splitting references itself needs.
 * Exported for the Blueprint graph DSL in BlueprintToolsets, which reads and writes whole graphs as references; it is not public API.
 */
namespace UE::BlueprintReferences
{
	/** The node classes a reference names with a leading word. None is a plain reference. */
	enum class EReferenceVerb : uint8
	{
		None,
		Set,
		Add,
		Remove,
		Clear,
		Message,
		Make,
		Break,
		SetMembers,
		Cast,
		CastClass,
		EnumLiteral,
		EnumCount,
		ForEach,
		Defaults,
		Subsystem,
		PcSubsystem,
		Switch,
		Select,

		/** Reads back every entry point. CreateEntryPoint takes the identity after it; CreateNodeFromReference refuses it. */
		Entry,
	};

	// The marks a reference is built from: a member follows its owner after the member separator, a family prefix and the parts of a
	// handler spelling are divided by the part separator, and an asset path begins with the asset path mark.
	inline constexpr const TCHAR* MemberSeparator = TEXT(".");
	inline constexpr TCHAR MemberSeparatorChar = TEXT('.');
	inline constexpr const TCHAR* PartSeparator = UE::BlueprintGraph::ReferencePartSeparator;
	inline constexpr TCHAR PartSeparatorChar = *UE::BlueprintGraph::ReferencePartSeparator;
	inline constexpr const TCHAR* AssetPathMark = TEXT("/");
	inline constexpr TCHAR AssetPathMarkChar = TEXT('/');

	// The owner words a reference reads before a type could be named.
	inline constexpr const TCHAR* SelfOwner = TEXT("self");
	inline constexpr const TCHAR* ParentOwner = TEXT("parent");
	inline constexpr const TCHAR* LocalOwner = TEXT("local");

	// The prefixes of the entry points the library names itself: a custom event spells "Custom|<Name>", and a handler event, which keeps its
	// own function name while its pins come from another function or a dispatcher, spells "Signature|<Owner.Member>|<Name>". Either part of a
	// handler may hold a '|', so creation tries each split and keeps the one whose Owner.Member resolves.
	inline constexpr const TCHAR* CustomEventPrefix = TEXT("Custom|");
	inline constexpr const TCHAR* SignatureEventPrefix = TEXT("Signature|");
	// A UMG widget animation event spells "WidgetAnimation|<Animation>|<Started or Finished>", with "|<UserTag>" after it when it has one.
	inline constexpr const TCHAR* WidgetAnimationEventPrefix = TEXT("WidgetAnimation|");

	/** The word a reference spells before its body, one row per verb except None. */
	struct FVerbWord
	{
		EReferenceVerb Verb;
		const TCHAR* Word;
	};

	UE_API TConstArrayView<FVerbWord> VerbWords();

	/** The word Verb is spelled with; empty for None. */
	UE_API const TCHAR* VerbWord(EReferenceVerb Verb);

	/** The owner words a reference reads before a type could be named: self, parent and local. */
	UE_API TConstArrayView<const TCHAR*> ReservedOwnerWords();

	UE_API bool IsReservedOwnerWord(const FString& Word);

	/**
	 * Splits a reference into its verb and body. Only leading whitespace is trimmed: member names may legally end in spaces, so the body
	 * keeps whatever follows the verb verbatim. False with OutError set for empty text or a verb with no body.
	 */
	UE_API bool ParseReference(const FString& Text, EReferenceVerb& OutVerb, FString& OutBody, FString& OutError);

	UE_API FString MakeReference(EReferenceVerb Verb, const FString& Body);

	/** Whether Text can be turned into an FName, which asserts on text of NAME_SIZE characters or more. False sets OutError naming the limit. */
	UE_API bool CheckNameLength(const FString& Text, FString& OutError);

	/**
	 * The spelling references use for a type: the short name of a native class, struct or enum, its path when another native type of the same
	 * kind shares the name, and the package of an asset such as a Blueprint class.
	 */
	UE_API FString GetTypeReference(const UObject& Type);

	/** Resolves a type spelling to the class, struct or enum it names. Kind is UClass, UScriptStruct or UEnum; any other kind is refused. */
	UE_API UObject* ResolveTypeReference(const FString& Spelling, const UClass& Kind, FString& OutError);

	/**
	 * "Owner.Member" for a member that has no node, spelled as GetNodeReference spells a node for it in Context: the owner is "self" when
	 * Context's class chain holds the member's owning class. Context may be null, which never spells "self". The UField overload
	 * spells functions and the FField overload properties; the result is empty for a member with no owning class, such as one of a
	 * user-defined struct.
	 */
	UE_API FString GetMemberReference(const UField& Member, const UBlueprint* Context);
	UE_API FString GetMemberReference(const FField& Member, const UBlueprint* Context);

	/**
	 * Splits "Owner.Member" by the owner's own grammar and never looks inside the member, which may hold spaces, dots, pipes and backticks.
	 * An asset-path owner that could end at either of two dots is settled by whether it resolves to a class. False with OutError set when
	 * the text has no owner and member or the owner is ambiguous.
	 */
	UE_API bool SplitMemberReference(const FString& Body, FString& OutOwner, FString& OutMember, FString& OutError);

	/** Resolves the owner of a member reference to its class, loading the asset for a Blueprint path. */
	UE_API UClass* ResolveOwnerReference(const FString& Owner, FString& OutError);

	/**
	 * The editor's bookkeeping for a node a caller placed itself rather than through creation: the Blueprint is marked modified, structurally
	 * when the node changes its structure.
	 */
	UE_API void FinishNodeSpawn(UEdGraphNode& Node);

	/**
	 * Whether Name, written bare where an entry identity is expected, would read as something other than a custom event: it holds a member
	 * separator, part separator or asset path mark, or it is the identity of an entry family that takes no value, in any casing. An event
	 * with such a name is spelled with CustomEventPrefix.
	 */
	UE_API bool IsAmbiguousCustomEventName(const FString& Name);

	/** The token a node of NodeClass is created and read by, e.g. "|IfThenElse"; empty for a class whose nodes another reference names. */
	UE_API FString GetNodeToken(const UClass& NodeClass);

	/** Why CreateNodeFromReference returned null. */
	enum class ECreateRefusal : uint8
	{
		/** The node was created. */
		None,

		/**
		 * The reference resolves, but a placement rule keeps the node out of this graph, so the palette would not offer it here: the
		 * member's access for Blueprints (CanUserAccessVariable, and the dispatcher operations the palette gates), or the node's own
		 * judgement of the graph (IsCompatibleWithGraph, and for calls and macros CanPasteHere and the action filter).
		 */
		Placement,

		/** Anything else: the reference is malformed, names nothing or an unusable member, or names a declaration or an entry point. */
		Other,
	};

	/** CreateNodeFromReference, also saying through OutRefusal which kind of refusal a null result was. */
	UE_API UEdGraphNode* CreateNodeFromReference(UEdGraph& Graph, const FString& Reference, FVector2D Location, FString& OutError, ECreateRefusal& OutRefusal);
}

#undef UE_API
