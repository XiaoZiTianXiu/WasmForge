// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintReferences/BlueprintEntryFamilies.h"

#include "Algo/Find.h"
#include "BlueprintEditorLibrary.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "BlueprintReferences/BlueprintNodeReferences.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "BlueprintReferences/BlueprintReferenceNaming.h"
#include "Containers/Set.h"
#include "K2Node_EventNodeInterface.h"
#include "K2Node_ReferenceIdentityInterface.h"
#include "Misc/Char.h"
#include "Misc/Optional.h"
#include "UObject/Class.h"
#include "UObject/UObjectIterator.h"

namespace UE::BlueprintReferences::Private
{
	namespace
	{
		struct FEntryFamilyState
		{
			TArray<FEntryFamily> ValidEntries;
			TArray<FEntryFamily> ValidNodes;
			TArray<const UClass*> Excluded;
			TArray<FEntryFamilyProblem> Problems;
		};

		TOptional<FEntryFamilyState> State;
		TOptional<TArray<FEntryFamilyCandidate>> CandidateOverride;
		TSet<FString> LoggedProblems;
		int32 WalkCount = 0;

		// The word a prefix names, without the bar that says a value follows it.
		FString PrefixWord(const FString& Prefix)
		{
			return Prefix.EndsWith(PartSeparator, ESearchCase::CaseSensitive) ? Prefix.LeftChop(1) : Prefix;
		}

		FString NamesOf(TConstArrayView<const UClass*> Classes)
		{
			TArray<FString> Names;
			for (const UClass* Class : Classes)
			{
				Names.Add(Class ? Class->GetName() : FString(TEXT("(no class)")));
			}
			return FString::Join(Names, TEXT(", "));
		}

		// Why Prefix cannot name a family, or empty when it can.
		FString PrefixProblem(const FString& Prefix)
		{
			if (Prefix.IsEmpty())
			{
				return TEXT("it is empty");
			}
			const FString Word = PrefixWord(Prefix);
			if (Word.IsEmpty())
			{
				return TEXT("it has no word before its '|'");
			}
			for (const TCHAR Character : Word)
			{
				if (Character == PartSeparatorChar || Character == MemberSeparatorChar || Character == AssetPathMarkChar || FChar::IsWhitespace(Character))
				{
					return TEXT("before its final '|' it may not hold '|', '.', '/' or whitespace");
				}
			}
			for (const FVerbWord& Verb : VerbWords())
			{
				if (Word == Verb.Word)
				{
					return TEXT("it reads as the reference verb \"") + Word + TEXT("\"");
				}
			}
			if (IsReservedOwnerWord(Word))
			{
				return TEXT("it reads as the owner word \"") + Word + TEXT("\"");
			}
			for (const FBuiltInEntryPrefix& BuiltIn : BuiltInEntryPrefixes())
			{
				FString BuiltInWord = BuiltIn.Prefix;
				BuiltInWord.RemoveFromEnd(PartSeparator, ESearchCase::CaseSensitive);
				if (Word == BuiltInWord)
				{
					return TEXT("it is one of the library's own prefixes");
				}
			}
			return FString();
		}

		const TCHAR* KindWord(EFamilyKind Kind)
		{
			return Kind == EFamilyKind::Entry ? TEXT("entry point family") : TEXT("node family");
		}

		const FEntryFamily* FindFamilyForBody(TConstArrayView<FEntryFamily> Families, const FString& Body)
		{
			return Algo::FindByPredicate(Families, [&Body](const FEntryFamily& Family)
			{
				return Family.HasValue() ? Body.StartsWith(Family.Prefix, ESearchCase::CaseSensitive) : Body.Equals(Family.Prefix, ESearchCase::CaseSensitive);
			});
		}

		// One walk over the loaded classes gives the candidates, their problems and the families the queries use.
		FEntryFamilyState BuildState()
		{
			++WalkCount;
			const TArray<FEntryFamilyCandidate> Candidates = CandidateOverride.IsSet() ? CandidateOverride.GetValue() : DiscoverEntryFamilyCandidates();
			FEntryFamilyState Built;
			Built.Problems = ValidateEntryFamilies(Candidates);
			for (const FEntryFamilyProblem& Problem : Built.Problems)
			{
				for (const UClass* Class : Problem.Classes)
				{
					Built.Excluded.AddUnique(Class);
				}
			}
			for (const FEntryFamilyCandidate& Candidate : Candidates)
			{
				if (!Built.Excluded.Contains(Candidate.NodeClass))
				{
					(Candidate.Kind == EFamilyKind::Entry ? Built.ValidEntries : Built.ValidNodes).Add({ Candidate.NodeClass, Candidate.Prefix, Candidate.Kind });
				}
			}
			return Built;
		}

		const FEntryFamilyState& EnsureState()
		{
			if (!State.IsSet())
			{
				State.Emplace(BuildState());
			}
			return State.GetValue();
		}
	}

	TArray<FEntryFamilyProblem> ValidateEntryFamilies(TConstArrayView<FEntryFamilyCandidate> Candidates)
	{
		TArray<FEntryFamilyProblem> Problems;
		for (int32 Index = 0; Index < Candidates.Num(); ++Index)
		{
			const FEntryFamilyCandidate& Candidate = Candidates[Index];
			if (const FString Why = PrefixProblem(Candidate.Prefix); !Why.IsEmpty())
			{
				Problems.Add({ { Candidate.NodeClass }, FString::Printf(TEXT("\"%s\" cannot be %s %s prefix: %s."), *Candidate.Prefix, Candidate.Kind == EFamilyKind::Entry ? TEXT("an") : TEXT("a"), KindWord(Candidate.Kind), *Why) });
			}
			for (const FBuiltInNodeKind& Kind : BuiltInNodeKinds())
			{
				const UClass* BuiltIn = Kind.Role == EBuiltInRole::Plain ? nullptr : Kind.NodeClass();
				if (BuiltIn && Candidate.NodeClass && (Candidate.NodeClass == BuiltIn || BuiltIn->IsChildOf(Candidate.NodeClass)))
				{
					Problems.Add({ { Candidate.NodeClass },
						FString::Printf(TEXT("The %s \"%s\" cannot be read by %s: it is, or is a base of, %s, which the library reads itself."),
							KindWord(Candidate.Kind), *Candidate.Prefix, *Candidate.NodeClass->GetName(), *BuiltIn->GetName()) });
				}
			}
			for (int32 Other = Index + 1; Other < Candidates.Num(); ++Other)
			{
				const FEntryFamilyCandidate& Rival = Candidates[Other];
				if (Rival.NodeClass == Candidate.NodeClass)
				{
					Problems.Add({ { Candidate.NodeClass },
						FString::Printf(TEXT("%s declares more than one %s: \"%s\" and \"%s\"."), *GetNameSafe(Candidate.NodeClass),
							Rival.Kind == Candidate.Kind ? KindWord(Candidate.Kind) : TEXT("family"), *Candidate.Prefix, *Rival.Prefix) });
				}
				else if (PrefixWord(Rival.Prefix) == PrefixWord(Candidate.Prefix))
				{
					const bool bRivalDerives = Rival.NodeClass && Candidate.NodeClass && Rival.NodeClass->IsChildOf(Candidate.NodeClass);
					const bool bCandidateDerives = Rival.NodeClass && Candidate.NodeClass && Candidate.NodeClass->IsChildOf(Rival.NodeClass);
					if (bRivalDerives || bCandidateDerives)
					{
						const UClass* Derived = bRivalDerives ? Rival.NodeClass : Candidate.NodeClass;
						const UClass* Base = bRivalDerives ? Candidate.NodeClass : Rival.NodeClass;
						Problems.Add({ { Derived },
							FString::Printf(TEXT("%s inherits the %s \"%s\" of %s; override %s on it to give it a family of its own."),
								*Derived->GetName(), KindWord(Candidate.Kind), *Candidate.Prefix, *Base->GetName(),
								Candidate.Kind == EFamilyKind::Entry ? TEXT("GetReferenceFamily") : TEXT("GetReferenceFamilyWord")),
							/*bInheritedFamily*/ true });
					}
					else
					{
						Problems.Add({ { Candidate.NodeClass, Rival.NodeClass },
							FString::Printf(TEXT("The %s \"%s\" is claimed by more than one node class (%s)."), KindWord(Candidate.Kind), *Candidate.Prefix, *NamesOf({ Candidate.NodeClass, Rival.NodeClass })) });
					}
				}
			}
		}
		return Problems;
	}

	TArray<FEntryFamilyCandidate> DiscoverEntryFamilyCandidates()
	{
		TArray<FEntryFamilyCandidate> Candidates;
		for (TObjectIterator<UClass> It; It; ++It)
		{
			const UClass* Class = *It;
			if (!Class->IsNative() || Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				continue;
			}
			if (const IK2Node_EventNodeInterface* Defaults = Class->ImplementsInterface(UK2Node_EventNodeInterface::StaticClass())
				? Cast<IK2Node_EventNodeInterface>(Class->GetDefaultObject()) : nullptr)
			{
				if (const FString Prefix = Defaults->GetReferenceFamily(); !Prefix.IsEmpty())
				{
					Candidates.Add({ Class, Prefix, EFamilyKind::Entry });
				}
			}
			if (const IK2Node_ReferenceIdentityInterface* Defaults = Class->ImplementsInterface(UK2Node_ReferenceIdentityInterface::StaticClass())
				? Cast<IK2Node_ReferenceIdentityInterface>(Class->GetDefaultObject()) : nullptr)
			{
				if (const FString Prefix = Defaults->GetReferenceFamily(); !Prefix.IsEmpty())
				{
					Candidates.Add({ Class, Prefix, EFamilyKind::Node });
				}
			}
		}
		Candidates.Sort([](const FEntryFamilyCandidate& A, const FEntryFamilyCandidate& B) { return A.NodeClass->GetName() < B.NodeClass->GetName(); });
		return Candidates;
	}

	TConstArrayView<FEntryFamily> EntryFamilies()
	{
		return EnsureState().ValidEntries;
	}

	const FEntryFamily* FindEntryFamilyForClass(const UClass* Class)
	{
		return Algo::FindBy(EnsureState().ValidEntries, Class, &FEntryFamily::NodeClass);
	}

	const FEntryFamily* FindEntryFamilyForBody(const FString& Body)
	{
		return FindFamilyForBody(EnsureState().ValidEntries, Body);
	}

	TConstArrayView<FEntryFamily> NodeFamilies()
	{
		return EnsureState().ValidNodes;
	}

	const FEntryFamily* FindNodeFamilyForClass(const UClass* Class)
	{
		return Algo::FindBy(EnsureState().ValidNodes, Class, &FEntryFamily::NodeClass);
	}

	const FEntryFamily* FindNodeFamilyForBody(const FString& Body)
	{
		return FindFamilyForBody(EnsureState().ValidNodes, Body);
	}

	bool IsExcludedFamilyClass(const UClass* Class)
	{
		return EnsureState().Excluded.Contains(Class);
	}

	void MarkEntryFamiliesDirty()
	{
		State.Reset();
	}

	TArray<FEntryFamilyProblem> EntryFamilyProblems()
	{
		return EnsureState().Problems;
	}

	int32 EntryFamilyWalkCount()
	{
		return WalkCount;
	}

	void LogEntryFamilyProblems(TConstArrayView<FEntryFamilyProblem> Problems)
	{
		for (const FEntryFamilyProblem& Problem : Problems)
		{
			bool bAlreadyLogged = false;
			LoggedProblems.Add(Problem.Message, &bAlreadyLogged);
			if (bAlreadyLogged)
			{
				continue;
			}
			if (Problem.bInheritedFamily)
			{
				UE_LOGF(LogBlueprintEditorLib, Log, "%ls", *Problem.Message);
			}
			else
			{
				UE_LOGF(LogBlueprintEditorLib, Warning, "%ls", *Problem.Message);
			}
		}
	}

	void LogCurrentEntryFamilyProblems()
	{
		LogEntryFamilyProblems(EnsureState().Problems);
	}

	int32 LoggedEntryFamilyProblemCount()
	{
		return LoggedProblems.Num();
	}

	void ResetLoggedEntryFamilyProblems()
	{
		LoggedProblems.Reset();
	}

	FScopedEntryFamilyCandidates::FScopedEntryFamilyCandidates(TArray<FEntryFamilyCandidate> Candidates)
	{
		CandidateOverride = MoveTemp(Candidates);
		State.Reset();
	}

	FScopedEntryFamilyCandidates::~FScopedEntryFamilyCandidates()
	{
		CandidateOverride.Reset();
		State.Reset();
	}
}

namespace UE::BlueprintReferences
{
	bool IsAmbiguousCustomEventName(const FString& Name)
	{
		for (const TCHAR Mark : { MemberSeparatorChar, PartSeparatorChar, AssetPathMarkChar })
		{
			if (Name.Contains(FString::Chr(Mark)))
			{
				return true;
			}
		}
		return Algo::FindByPredicate(Private::EntryFamilies(),
			[&Name](const Private::FEntryFamily& Family) { return !Family.HasValue() && Name.Equals(Family.Prefix, ESearchCase::IgnoreCase); }) != nullptr;
	}
}
