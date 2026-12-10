// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "BlueprintReferences/BlueprintReferenceNaming.h"
#include "HAL/Platform.h"

class UClass;
class UEdGraphNode;

namespace UE::BlueprintReferences::Private
{
	/**
	 * Which interface a family comes from. Entry families (IK2Node_EventNodeInterface) read back as "entry <identity>"; node families
	 * (IK2Node_ReferenceIdentityInterface) read back as the identity itself. Both kinds share one prefix space.
	 */
	enum class EFamilyKind : uint8
	{
		Entry,
		Node,
	};

	/** A node class and the prefix its reference identity starts with, as the class default object declares them. */
	struct FEntryFamilyCandidate
	{
		const UClass* NodeClass = nullptr;
		FString Prefix;
		EFamilyKind Kind = EFamilyKind::Entry;
	};

	/** Why candidates cannot be families: the classes involved and a message that names the prefix. */
	struct FEntryFamilyProblem
	{
		TArray<const UClass*> Classes;
		FString Message;

		// A subclass that kept its parent's family only goes without a reference, so it is logged rather than warned about.
		bool bInheritedFamily = false;
	};

	/**
	 * A prefix that ends in '|' ("Key|") is followed by a value; one without ('InputTouch') is the whole reference. The word before the
	 * final '|' holds no '|', '.', '/' or whitespace and is not a reference verb, an owner word or one of the library's own prefixes. A class
	 * claims one prefix and no two classes claim the same word; when one claimant derives from the other only the derived class is at fault,
	 * since it inherited the prefix. A class may be neither a built-in entry or anchor class nor a base of one; only candidates are ever listed
	 * as classes to exclude, the library's own classes appear in the message alone.
	 */
	TArray<FEntryFamilyProblem> ValidateEntryFamilies(TConstArrayView<FEntryFamilyCandidate> Candidates);

	/** A family that passed validation. */
	struct FEntryFamily
	{
		const UClass* NodeClass = nullptr;
		FString Prefix;
		EFamilyKind Kind = EFamilyKind::Entry;

		bool HasValue() const
		{
			return Prefix.EndsWith(PartSeparator, ESearchCase::CaseSensitive);
		}
	};

	/**
	 * The class default objects of every concrete native node class that implements IK2Node_EventNodeInterface or
	 * IK2Node_ReferenceIdentityInterface and declares a family, of either kind.
	 */
	TArray<FEntryFamilyCandidate> DiscoverEntryFamilyCandidates();

	/** The valid entry families. Classes with a problem are excluded: their nodes read back empty and their prefix is unknown. */
	TConstArrayView<FEntryFamily> EntryFamilies();

	/** The valid entry family whose node class is exactly Class. */
	const FEntryFamily* FindEntryFamilyForClass(const UClass* Class);

	/** The valid entry family Body names: its prefix followed by a value, or, for a family without a value, the prefix alone. */
	const FEntryFamily* FindEntryFamilyForBody(const FString& Body);

	/** The valid node families, excluded the same way as entry families. */
	TConstArrayView<FEntryFamily> NodeFamilies();

	/** The valid node family whose node class is exactly Class. */
	const FEntryFamily* FindNodeFamilyForClass(const UClass* Class);

	/** The valid node family Body names, matched as FindEntryFamilyForBody matches an entry family. */
	const FEntryFamily* FindNodeFamilyForBody(const FString& Body);

	/** Whether Class declared a family that validation excluded. */
	bool IsExcludedFamilyClass(const UClass* Class);

	/** The problems the current families were built with; a walk happens only when the state is dirty. */
	TArray<FEntryFamilyProblem> EntryFamilyProblems();

	/**
	 * Marks the families stale without touching any class: the next query walks the loaded classes once, and the same walk gives the families
	 * and their problems. Safe when a module is unloading, since no class default object is asked.
	 */
	void MarkEntryFamiliesDirty();

	/** How many class walks have built the state; for tests. */
	int32 EntryFamilyWalkCount();

	/** Logs each current problem not yet logged, rebuilding the state first if it is dirty. Only the module calls this; queries never log. */
	void LogCurrentEntryFamilyProblems();

	/** Logs each problem that has not been logged before: a warning, or a plain log line for an inherited family. */
	void LogEntryFamilyProblems(TConstArrayView<FEntryFamilyProblem> Problems);

	/** How many distinct problems have been logged; for tests. */
	int32 LoggedEntryFamilyProblemCount();

	/** Forgets which problems were logged; for tests. */
	void ResetLoggedEntryFamilyProblems();

	/** Replaces discovery with Candidates for its lifetime, so tests can validate and exclude families without fixture classes. */
	struct FScopedEntryFamilyCandidates
	{
		explicit FScopedEntryFamilyCandidates(TArray<FEntryFamilyCandidate> Candidates);
		~FScopedEntryFamilyCandidates();
	};
}
