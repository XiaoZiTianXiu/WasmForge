// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "UObject/Interface.h"
#include "UObject/ObjectMacros.h"

#include "K2Node_ReferenceIdentityInterface.generated.h"

namespace UE::BlueprintGraph
{
	/** Divides a reference family from its value ("Family|Value"). BlueprintEditorLibrary's reference grammar spells its part separator with it. */
	inline constexpr const TCHAR* ReferencePartSeparator = TEXT("|");
}

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UK2Node_ReferenceIdentityInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * Lets a node kind that is not an entry point be written and read as text. BlueprintEditorLibrary's node references read such a node back
 * as its identity, CreateNodeFromReference creates it from that identity, and the palette lists it under the identity its action
 * configures. Implementing it is optional: it is only for node kinds that should be creatable and readable from text and that the library
 * cannot name from a member, a type or a class token. For example, the instanced-struct nodes are call nodes of their own class, which the
 * function they call does not determine, so UK2Node_InstancedStruct names itself "InstancedStruct|<Function>".
 *
 * An identity is a family word followed by the part separator and a value ("Family|Value"), or the bare word for a kind with nothing to
 * configure. Identities are persisted in DSL text, so a family word and the values a kind accepts must stay stable: changing either breaks
 * every text that spells the old one. The word shares its rules and its namespace with the entry families of IK2Node_EventNodeInterface:
 * it holds no '|', '.', '/' or whitespace, is not a reference verb or owner word, and is unique across node classes. A subclass that keeps
 * its parent's word has no reference. A class implements this interface or the entry one, not both; a family with an invalid or clashing
 * word is excluded with a warning.
 *
 * Override GetReferenceFamilyWord, and for a kind with a value HasReferenceValue, GetReferenceValue and ResolveReferenceValue. The
 * identity, its canonical form and creation from it follow from those.
 */
class IK2Node_ReferenceIdentityInterface
{
	GENERATED_BODY()

public:
	/** The word this node kind's identity starts with, asked of the class default object. The default leaves the node unnameable. */
	virtual FString GetReferenceFamilyWord() const
	{
		return FString();
	}

	/** Whether an identity carries a value after the family word; false for a kind spelled by its word alone. */
	virtual bool HasReferenceValue() const
	{
		return false;
	}

	/** This node's value, spelled as ResolveReferenceValue returns it; empty when the node is unconfigured. */
	virtual FString GetReferenceValue() const
	{
		return FString();
	}

	/**
	 * Checks Value against what this node kind can hold and returns the spelling every spelling of the same value shares, or an empty string
	 * with OutError set. NodeToConfigure, when given, is a newly spawned node of this class whose pins are not yet allocated; it is
	 * configured for the value too.
	 */
	virtual FString ResolveReferenceValue(const FString& Value, IK2Node_ReferenceIdentityInterface* NodeToConfigure, FString& OutError) const
	{
		OutError = FString::Printf(TEXT("\"%s\" takes no value."), *GetReferenceFamilyWord());
		return FString();
	}

	/** The prefix every identity of this node kind starts with: the family word, then the part separator for a kind with a value. */
	FString GetReferenceFamily() const
	{
		const FString Word = GetReferenceFamilyWord();
		return Word.IsEmpty() || !HasReferenceValue() ? Word : Word + UE::BlueprintGraph::ReferencePartSeparator;
	}

	/** This node's identity; empty when unconfigured. */
	FString GetReferenceIdentity() const
	{
		if (!HasReferenceValue())
		{
			return GetReferenceFamilyWord();
		}
		const FString Value = GetReferenceValue();
		return Value.IsEmpty() ? FString() : GetReferenceFamily() + Value;
	}

	/** The identity two spellings of the same node share; empty with OutError set when Identity names nothing this node kind can hold. */
	FString CanonicalizeReferenceIdentity(const FString& Identity, FString& OutError) const
	{
		return ResolveReferenceIdentity(Identity, nullptr, OutError);
	}

	/** Configures a newly spawned node, before its pins are allocated, from its identity; false with OutError when it can't. */
	bool InitializeFromReferenceIdentity(const FString& Identity, FString& OutError)
	{
		return !ResolveReferenceIdentity(Identity, this, OutError).IsEmpty();
	}

private:
	FString ResolveReferenceIdentity(const FString& Identity, IK2Node_ReferenceIdentityInterface* NodeToConfigure, FString& OutError) const
	{
		const FString Family = GetReferenceFamily();
		if (Family.IsEmpty())
		{
			const UObject* Node = Cast<UObject>(this);
			OutError = FString::Printf(TEXT("%s has no reference identity."), Node ? *Node->GetClass()->GetName() : TEXT("This node"));
			return FString();
		}
		if (!HasReferenceValue())
		{
			if (!Identity.Equals(Family, ESearchCase::CaseSensitive))
			{
				OutError = FString::Printf(TEXT("\"%s\" is not %s; this node has no value after its name."), *Identity, *Family);
				return FString();
			}
			return Family;
		}
		if (!Identity.StartsWith(Family, ESearchCase::CaseSensitive))
		{
			OutError = FString::Printf(TEXT("\"%s\" does not start with \"%s\"."), *Identity, *Family);
			return FString();
		}
		const FString Value = ResolveReferenceValue(Identity.Mid(Family.Len()), NodeToConfigure, OutError);
		return Value.IsEmpty() ? FString() : Family + Value;
	}
};
