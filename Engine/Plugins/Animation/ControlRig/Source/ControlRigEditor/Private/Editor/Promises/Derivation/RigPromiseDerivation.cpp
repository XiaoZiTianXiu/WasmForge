// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigPromiseDerivation.h"

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "ControlRig.h"
#include "Misc/Char.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "ModularRig.h"
#include "Promises/Derivation/RigPromiseByteCodeDerivation.h"
#include "Editor/Promises/Derivation/RigPromisePostConstructDerivation.h"
#include "RigVMCore/RigVM.h"
#include "Rigs/RigHierarchy.h"
#include "Templates/Function.h"
#include "UObject/Class.h"
#include "UObject/SoftObjectPath.h"

namespace UE::ControlRigEditor::Promises
{
	namespace RigPromiseDerivationDetails
	{
		/**
		 * Returns the label identity hashes over.
		 *
		 * DerivedName rather than Label, which qualification moves. Falls back to Label so a store written
		 * before that field existed keeps its identities.
		 */
		[[nodiscard]] static FName GetIdentityName(const FRigPromise& InPromise)
		{
			return InPromise.DerivedName.IsNone() ? InPromise.Label : InPromise.DerivedName;
		}

		/**
		 * Returns the identity every promise ID is built on, before what produced the promise is folded in.
		 *
		 * Incomplete on its own: a caller combines the spawn nodes reaching the promise, or the branch node
		 * its alternatives merged over, so two promises alike in these terms still differ.
		 *
		 * Over the same terms the contract matches on, or two promises differing only by control type would
		 * take one ID and resolution would drop the second.
		 */
		[[nodiscard]] static FGuid GetIdentityBase(const FRigPromise& InPromise)
		{
			const FString IdentityName = GetIdentityName(InPromise).ToString();

			FGuid IdentityBase = FGuid::NewDeterministicGuid(IdentityName, static_cast<uint64>(InPromise.ElementType));

			if (InPromise.ControlType.IsSet())
			{
				IdentityBase = FGuid::Combine(
					IdentityBase,
					FGuid::NewDeterministicGuid(IdentityName, static_cast<uint64>(InPromise.ControlType.GetValue())));
			}

			return IdentityBase;
		}

		/**
		 * Returns a node's path within its asset, without the package or asset name, which is what promise IDs hash so
		 * that moving, renaming or copying the asset keeps them. The whole path where it carries no sub-path.
		 *
		 * The asset name is also cut from the object holding an asset's editor-only data, the asset's direct subobject
		 * "<Asset>_EditorOnly" (see URigVMRuntimeAsset) that holds every graph. Only that outermost segment: a deeper node
		 * that happens to carry the name keeps it, or two copies named differently would disagree.
		 */
		[[nodiscard]] static FString GetAssetRelativeNodePath(const FSoftObjectPath& InNodePath)
		{
			const FString SubPath(InNodePath.GetSubPathUtf8String());
			if (SubPath.IsEmpty())
			{
				return InNodePath.ToString();
			}

			const FString EditorOnlyName = InNodePath.GetAssetName() + TEXT("_EditorOnly");
			FString Outermost;
			FString Rest;
			if (!SubPath.Split(TEXT("."), &Outermost, &Rest, ESearchCase::CaseSensitive))
			{
				Outermost = SubPath;
			}
			if (!Outermost.Equals(EditorOnlyName, ESearchCase::CaseSensitive))
			{
				return SubPath;
			}
			return Rest.IsEmpty() ? FString(TEXT("_EditorOnly")) : FString(TEXT("_EditorOnly.")) + Rest;
		}

		/**
		 * Returns the ID a merged promise takes on every derivation, or an invalid ID where nothing merged.
		 *
		 * A promise that merged is keyed from what the alternatives have in common rather than from the store,
		 * since none of the spawns it absorbed is the one it stood for before.
		 */
		[[nodiscard]] static FGuid GetMergedIdentity(const FRigPromise& InPromise)
		{
			if (InPromise.MergedBranchNode.IsNull())
			{
				return FGuid();
			}

			return FGuid::Combine(
				GetIdentityBase(InPromise),
				FGuid::NewDeterministicGuid(GetAssetRelativeNodePath(InPromise.MergedBranchNode)));
		}

		/** Files one promise as tenable or untenable. */
		static void FileDerivedPromise(
			const FRigPromise& InPromise,
			TArray<FRigPromise>& OutTenablePromises,
			TArray<FRigPromise>& OutUntenablePromises)
		{
			TArray<FRigPromise>& FiledSide = InPromise.IsConditional() ?
				OutUntenablePromises :
				OutTenablePromises;

			FiledSide.Add(InPromise);
		}

		/** Files every promise a spawn site produced. */
		static void FileSpawnedPromises(
			TConstArrayView<FRigPromise> InPromises,
			TArray<FRigPromise>& OutTenablePromises,
			TArray<FRigPromise>& OutUntenablePromises)
		{
			for (const FRigPromise& Promise : InPromises)
			{
				FileDerivedPromise(Promise, OutTenablePromises, OutUntenablePromises);
			}
		}

		/** Returns true where the derived promise guarantees less than the stored one did, weakening the promise. */
		[[nodiscard]] static bool IsPromiseWeakened(
			const FRigPromise& InStoredPromise,
			const FRigPromise& InDerivedPromise)
		{
			// Not the label: the caller matched these two on Key already, and qualification moves a label
			// when an unrelated promise starts or stops colliding with it, which weakens nothing.
			const bool bCoversTheSameThing = InDerivedPromise.ElementType == InStoredPromise.ElementType;

			if (!bCoversTheSameThing || InDerivedPromise.MinCount < InStoredPromise.MinCount)
			{
				return true;
			}

			// An unset ceiling is unbounded, so it holds whatever ceiling the stored promise carried.
			if (!InDerivedPromise.MaxCount.IsSet())
			{
				return false;
			}

			return !InStoredPromise.MaxCount.IsSet() ||
				InDerivedPromise.MaxCount.GetValue() < InStoredPromise.MaxCount.GetValue();
		}

		/**
		 * Returns the node's own name out of its soft object path, for use as a label qualifier.
		 *
		 * Not GetAssetName: every node in one rig shares the asset name, so it separates nothing.
		 */
		[[nodiscard]] static FString FindNodeNameSegment(const FSoftObjectPath& InNodePath)
		{
			const FString SubPath(InNodePath.GetSubPathUtf8String());
			if (SubPath.IsEmpty())
			{
				return FString();
			}

			FString NodeName = SubPath;

			int32 LastSeparator = INDEX_NONE;
			if (SubPath.FindLastChar(TEXT('.'), LastSeparator) && LastSeparator + 1 < SubPath.Len())
			{
				NodeName = SubPath.RightChop(LastSeparator + 1);
			}

			return NodeName;
		}

		/**
		 * Qualifies the labels of promises sharing one, so every label in the set addresses exactly one.
		 *
		 * Qualifies only what collides, rather than qualifying everything and shortening back: a label
		 * nothing else carries is already its own shortest unique form.
		 *
		 * Prepends context and never touches the leaf, so the Name pin's authored string survives verbatim
		 * as the last segment. Identity hashes DerivedName, which this leaves alone.
		 */
		static void QualifyCollidingLabels(TArrayView<FRigPromise> InOutPromises)
		{
			// By label alone, not label and type: the address grammar carries no type, so two promises of
			// different types under one label still collide.
			TMap<FName, TArray<int32>> ByLabel;
			for (int32 PromiseIndex = 0; PromiseIndex < InOutPromises.Num(); PromiseIndex++)
			{
				ByLabel.FindOrAdd(InOutPromises[PromiseIndex].Label).Add(PromiseIndex);
			}

			const UEnum* const ElementTypeEnum = StaticEnum<ERigElementType>();

			for (const TPair<FName, TArray<int32>>& Group : ByLabel)
			{
				if (Group.Value.Num() < 2)
				{
					continue;
				}

				// A group whose members share every segment stays colliding, and its address is refused as
				// it is today rather than made wrong.
				const TArray<TFunction<FString(const FRigPromise&)>> Candidates =
				{
					[ElementTypeEnum](const FRigPromise& InPromise)
					{
						return ElementTypeEnum ?
							ElementTypeEnum->GetNameStringByValue(static_cast<int64>(InPromise.ElementType)) :
							FString();
					},
					[](const FRigPromise& InPromise)
					{
						if (InPromise.SpawnSites.IsEmpty())
						{
							return FString();
						}

						const TConstArrayView<FSoftObjectPath> Nodes =
							InPromise.SpawnSites[0].GetNodePath().GetNodes();

						return Nodes.Num() >= 2 ?
							FindNodeNameSegment(Nodes[Nodes.Num() - 2]) :
							FString();
					},
					[](const FRigPromise& InPromise)
					{
						if (InPromise.SpawnSites.IsEmpty())
						{
							return FString();
						}

						// Last because it names a node rather than anything an author would recognise. Not a
						// fallback that always works: two call sites into one function share a spawn node,
						// so a group the candidates cannot separate stays colliding.
						return FindNodeNameSegment(InPromise.SpawnSites[0].GetSpawnNode());
					},
				};

				TArray<FString> Qualifiers;
				Qualifiers.SetNum(Group.Value.Num());

				for (const TFunction<FString(const FRigPromise&)>& Candidate : Candidates)
				{
					TSet<FString> Distinct;
					bool bEverySegmentPresent = true;

					for (int32 GroupIndex = 0; GroupIndex < Group.Value.Num(); GroupIndex++)
					{
						const FString Segment = Candidate(InOutPromises[Group.Value[GroupIndex]]);
						if (Segment.IsEmpty())
						{
							bEverySegmentPresent = false;
							break;
						}

						Qualifiers[GroupIndex] = Segment;
						Distinct.Add(Segment);
					}

					if (bEverySegmentPresent && Distinct.Num() == Group.Value.Num())
					{
						for (int32 GroupIndex = 0; GroupIndex < Group.Value.Num(); GroupIndex++)
						{
							FRigPromise& Promise = InOutPromises[Group.Value[GroupIndex]];

							Promise.Label = FName(*FString::Printf(
								TEXT("%s/%s"), *Qualifiers[GroupIndex], *Promise.Label.ToString()));
						}

						break;
					}
				}
			}
		}

		/** Returns the ID a promise takes on every derivation. Stable across sessions. */
		[[nodiscard]] static FGuid DeriveStablePromiseID(const FRigPromise& InPromise)
		{
			// A merged promise is keyed from the branch instead: none of the spawns it absorbed is the one
			// it stood for, so folding its first site in would tie it to whichever arm happened to be first.
			if (const FGuid MergedID = GetMergedIdentity(InPromise); MergedID.IsValid())
			{
				return MergedID;
			}

			// Every site, sorted: the sites' order is the walk's, which a compiled and an uncompiled module need not share.
			TArray<FGuid> SiteIDs;
			SiteIDs.Reserve(InPromise.SpawnSites.Num());
			for (const FRigPromiseSpawnSite& SpawnSite : InPromise.SpawnSites)
			{
				// FGuid::Combine folds in node order, so a site reaching one node through different outer nodes differs.
				FGuid SiteID;
				for (const FSoftObjectPath& SpawnNode : SpawnSite.GetNodePath().GetNodes())
				{
					const FGuid SpawnNodeID = FGuid::NewDeterministicGuid(GetAssetRelativeNodePath(SpawnNode));
					SiteID = SiteID.IsValid() ? FGuid::Combine(SiteID, SpawnNodeID) : SpawnNodeID;
				}
				SiteIDs.Add(SiteID);
			}
			SiteIDs.Sort();

			FGuid PromiseID = GetIdentityBase(InPromise);
			for (const FGuid& SiteID : SiteIDs)
			{
				PromiseID = FGuid::Combine(PromiseID, SiteID);
			}
			return PromiseID;
		}

		/**
		 * Gives every spawned promise its stable ID, the one rule for a rig's own spawns and a module instance's alike.
		 * A static promise, carrying no spawn site, keeps the ID its element's metadata holds.
		 */
		static void AssignStablePromiseIDs(TArrayView<FRigPromise> InOutPromises)
		{
			TSet<FRigPromiseKey> TakenKeys;
			TakenKeys.Reserve(InOutPromises.Num());

			for (FRigPromise& Promise : InOutPromises)
			{
				if (Promise.SpawnSites.IsEmpty() && Promise.MergedBranchNode.IsNull())
				{
					TakenKeys.Add(Promise.Key);
					continue;
				}

				const FGuid StableID = DeriveStablePromiseID(Promise);

				// Promises alike in identity and nodes would share an ID, so a later one is told apart by its count.
				FRigPromiseKey Key(Promise.Key.ModuleName, StableID);
				for (uint32 Occurrence = 1; TakenKeys.Contains(Key); ++Occurrence)
				{
					Key.ID = FGuid::Combine(StableID, FGuid(Occurrence, 0, 0, 0));
				}

				Promise.Key.ID = Key.ID;
				TakenKeys.Add(Key);
			}
		}

		/** Replaces every character but letters and digits with an underscore, then trims underscores from both ends. */
		[[nodiscard]] static FString SanitizeLabelToken(const FString& InText)
		{
			FString Token;
			Token.Reserve(InText.Len());
			for (const TCHAR Character : InText)
			{
				Token.AppendChar(FChar::IsAlnum(Character) ? Character : TEXT('_'));
			}
			Token.TrimCharInline(TEXT('_'), nullptr);
			return Token;
		}

		/**
		 * Splits a node name's copy counters off ("Item_1_1" is "Item" copied twice) and returns the name. The counters
		 * read as one count where every copy counted one ("Item_x2"), and stay as they are otherwise. The "x" keeps a
		 * count apart from a node really named "Item_2".
		 */
		[[nodiscard]] static FString CollapseCopyCounters(const FString& InToken, FString& OutBase)
		{
			TArray<FString> Parts;
			InToken.ParseIntoArray(Parts, TEXT("_"));
			int32 FirstCounter = Parts.Num();
			while (FirstCounter > 1 && Parts[FirstCounter - 1].IsNumeric())
			{
				--FirstCounter;
			}
			OutBase = FString::Join(TArrayView<const FString>(Parts.GetData(), FirstCounter), TEXT("_"));
			if (FirstCounter == Parts.Num())
			{
				return InToken;
			}

			bool bAllOnes = true;
			for (int32 Index = FirstCounter; Index < Parts.Num(); ++Index)
			{
				bAllOnes &= Parts[Index] == TEXT("1");
			}
			if (bAllOnes)
			{
				return FString::Printf(TEXT("%s_x%d"), *OutBase, Parts.Num() - FirstCounter);
			}
			return InToken;
		}

		/** True where a spawn node still has its default name ("Spawn...", "HierarchyAdd..."), so it names nothing. */
		[[nodiscard]] static bool IsGenericSpawnNodeName(const FString& InBase)
		{
			return InBase.StartsWith(TEXT("Spawn"), ESearchCase::CaseSensitive) || InBase.StartsWith(TEXT("HierarchyAdd"), ESearchCase::CaseSensitive);
		}

		/** Appends the element type as the last part, unless the label already ends with it. */
		[[nodiscard]] static FString WithTypeSuffix(const FString& InLabel, const FString& InTypeToken)
		{
			if (InLabel.IsEmpty())
			{
				return InTypeToken;
			}
			if (InTypeToken.IsEmpty() || InLabel.EndsWith(InTypeToken, ESearchCase::IgnoreCase))
			{
				return InLabel;
			}
			return InLabel + TEXT("_") + InTypeToken;
		}

		/** True where the label is one a reader can use as it is: no node path, no qualifier, nothing to shorten. */
		[[nodiscard]] static bool IsCleanLabel(const FName InLabel)
		{
			const FString Text = InLabel.ToString();
			return !InLabel.IsNone() && !Text.Contains(TEXT("|")) && !Text.Contains(FRigHierarchyModulePath::ModuleNameSuffix);
		}

		/**
		 * The labels a promise may take, preferred first. A generated label is the node path reaching the spawn, so
		 * each node is cut to its last word ("Control Stack at Item_2" reads "Item_2"), and the outermost node, which
		 * names what the spawn is for, is joined with as many of the innermost as it takes to tell promises apart.
		 */
		[[nodiscard]] static TArray<FString> MakeLabelCandidates(const FRigPromise& InPromise, const bool bInIdentityShared)
		{
			const UEnum* const ElementTypeEnum = StaticEnum<ERigElementType>();
			const FString TypeToken = ElementTypeEnum
				? ElementTypeEnum->GetNameStringByValue(static_cast<int64>(InPromise.ElementType)).ToLower()
				: FString();
			const FString Identity = GetIdentityName(InPromise).ToString();

			// A name several promises share goes to none of them bare: which one it meant would be a guess.
			TArray<FString> Candidates;
			if (IsCleanLabel(InPromise.Label) && !(bInIdentityShared && InPromise.Label.ToString() == Identity))
			{
				Candidates.Add(InPromise.Label.ToString());
			}

			// Qualification already found what tells colliding promises apart; keep it as a suffix on the short form.
			FString Qualifier;
			FString QualifiedLeaf;
			InPromise.Label.ToString().Split(FRigHierarchyModulePath::ModuleNameSuffix, &Qualifier, &QualifiedLeaf, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
			const auto AddQualified = [&Candidates, &Qualifier](const FString& InShortForm)
			{
				if (!Qualifier.IsEmpty())
				{
					Candidates.AddUnique(FString::Printf(TEXT("%s_%s"), *InShortForm, *SanitizeLabelToken(Qualifier)));
				}
			};

			if (!Identity.Contains(TEXT("|")))
			{
				AddQualified(SanitizeLabelToken(Identity));
				if (!bInIdentityShared)
				{
					Candidates.Add(Identity);
				}
				Candidates.AddUnique(WithTypeSuffix(SanitizeLabelToken(Identity), TypeToken));
				return Candidates;
			}

			TArray<FString> Segments;
			Identity.ParseIntoArray(Segments, TEXT("|"));
			TArray<FString> Tokens;
			for (const FString& Segment : Segments)
			{
				int32 LastSpace = INDEX_NONE;
				const FString Word = Segment.FindLastChar(TEXT(' '), LastSpace) ? Segment.RightChop(LastSpace + 1) : Segment;
				FString Base;
				const FString Token = SanitizeLabelToken(CollapseCopyCounters(SanitizeLabelToken(Word), Base));
				if (!Token.IsEmpty() && !IsGenericSpawnNodeName(Base))
				{
					Tokens.Add(Token);
				}
			}
			if (Tokens.IsEmpty())
			{
				AddQualified(TypeToken);
				Candidates.Add(TypeToken);
				return Candidates;
			}
			const FString& OuterToken = Tokens[0];
			AddQualified(WithTypeSuffix(OuterToken, TypeToken));

			for (int32 NumInner = 0; NumInner < Tokens.Num(); ++NumInner)
			{
				TArray<FString> Parts = { OuterToken };
				for (int32 Index = Tokens.Num() - NumInner; Index < Tokens.Num(); ++Index)
				{
					Parts.Add(Tokens[Index]);
				}
				Candidates.AddUnique(WithTypeSuffix(FString::Join(Parts, TEXT("_")), TypeToken));
			}
			return Candidates;
		}

		/**
		 * Gives every promise a short label, unique among the promises of its module instance, and returns every short
		 * label given, for the store to remember. The rig's own promises also stay apart from its element names, which
		 * share their unqualified addresses; a module's promise is addressed through its module, so it need not.
		 *
		 * A static element keeps its own name. A promise the store remembers a label for takes it again, so a
		 * derivation never renames what an earlier one named; otherwise the first free candidate, then a count. An
		 * identity without a node path is free only to the promises that carry it. DerivedName keeps the long name,
		 * which addresses still resolve.
		 */
		[[nodiscard]] static TMap<FRigPromiseKey, FName> AssignShortLabels(
			TArrayView<FRigPromise> InOutPromises,
			const URigHierarchy& InAssetHierarchy,
			const TMap<FRigPromiseKey, FName>& InRememberedLabels)
		{
			// FName compares ignoring case, as an address resolves.
			TMap<FName, TSet<FName>> TakenByModule;
			TSet<FName>& RigTaken = TakenByModule.FindOrAdd(NAME_None);
			for (const FRigElementKey& ElementKey : InAssetHierarchy.GetAllKeys())
			{
				RigTaken.Add(ElementKey.Name);
			}

			const auto IsStatic = [](const FRigPromise& InPromise)
			{
				return InPromise.SpawnSites.IsEmpty() && InPromise.MergedBranchNode.IsNull();
			};

			TArray<FRigPromise*> Pending;
			for (FRigPromise& Promise : InOutPromises)
			{
				TSet<FName>& Taken = TakenByModule.FindOrAdd(Promise.Key.ModuleName);
				const FName* const Remembered = InRememberedLabels.Find(Promise.Key);
				if (IsStatic(Promise))
				{
					Taken.Add(Promise.Label);
				}
				else if (Remembered && !Taken.Contains(*Remembered))
				{
					Promise.Label = *Remembered;
					Taken.Add(Promise.Label);
				}
				else
				{
					Pending.Add(&Promise);
				}
			}

			// Reserve each identity without a node path for the promises that carry it, since MakeLabelCandidates offers
			// it to them as it is. The loop below then gives it to no other promise, so an address written with it resolves
			// to those promises. A label remembered above keeps its name, even where another promise carries that identity.
			TMap<FName, TSet<FName>> BareIdentitiesByModule;
			for (const FRigPromise* const Promise : Pending)
			{
				const FName IdentityName = GetIdentityName(*Promise);
				if (!IdentityName.ToString().Contains(TEXT("|")))
				{
					BareIdentitiesByModule.FindOrAdd(Promise->Key.ModuleName).Add(IdentityName);
				}
			}

			TMap<FName, TMap<FName, int32>> IdentityCountsByModule;
			for (const FRigPromise& Promise : InOutPromises)
			{
				if (!IsStatic(Promise))
				{
					++IdentityCountsByModule.FindOrAdd(Promise.Key.ModuleName).FindOrAdd(GetIdentityName(Promise));
				}
			}

			for (FRigPromise* const Promise : Pending)
			{
				TSet<FName>& Taken = TakenByModule.FindOrAdd(Promise->Key.ModuleName);
				const FName IdentityName = GetIdentityName(*Promise);
				const bool bIdentityShared = IdentityCountsByModule.FindChecked(Promise->Key.ModuleName).FindChecked(IdentityName) > 1;
				const TArray<FString> Candidates = MakeLabelCandidates(*Promise, bIdentityShared);

				const TSet<FName>* const BareIdentities = BareIdentitiesByModule.Find(Promise->Key.ModuleName);
				const auto IsFree = [&Taken, BareIdentities, IdentityName](const FName InName)
				{
					const bool bReservedForAnother = BareIdentities && BareIdentities->Contains(InName) && InName != IdentityName;
					return !InName.IsNone() && !Taken.Contains(InName) && !bReservedForAnother;
				};

				FName Chosen = NAME_None;
				for (const FString& Candidate : Candidates)
				{
					const FName CandidateName(*Candidate);
					if (IsFree(CandidateName))
					{
						Chosen = CandidateName;
						break;
					}
				}
				for (int32 Count = 2; Chosen.IsNone(); ++Count)
				{
					const FName CountedName(*FString::Printf(TEXT("%s_%d"), *Candidates.Last(), Count));
					if (IsFree(CountedName))
					{
						Chosen = CountedName;
					}
				}

				Promise->Label = Chosen;
				Taken.Add(Chosen);
			}

			// Only promises derived this time are remembered: renaming a spawn node changes the ID, and a label held
			// for the old ID would push the renamed promise off its own authored name.
			TMap<FRigPromiseKey, FName> GivenLabels;
			for (const FRigPromise& Promise : InOutPromises)
			{
				if (!IsStatic(Promise))
				{
					GivenLabels.Add(Promise.Key, Promise.Label);
				}
			}
			return GivenLabels;
		}

		/**
		 * True where two promises come from the same spawn, which is how an ID from before stable IDs is matched. A
		 * merged promise stands for alternatives rather than any one spawn, so it matches only a merge of the same
		 * identity at the same branch.
		 */
		[[nodiscard]] static bool IsSameSpawn(const FRigPromise& InA, const FRigPromise& InB)
		{
			if (InA.ElementType != InB.ElementType || InA.ControlType != InB.ControlType ||
				InA.Key.ModuleName != InB.Key.ModuleName)
			{
				return false;
			}
			if (!InA.MergedBranchNode.IsNull() || !InB.MergedBranchNode.IsNull())
			{
				return InA.MergedBranchNode == InB.MergedBranchNode &&
					GetIdentityBase(InA) == GetIdentityBase(InB);
			}
			return !InA.SpawnSites.IsEmpty() && !InB.SpawnSites.IsEmpty() &&
				!InA.SpawnSites[0].GetNodePath().IsEmpty() &&
				InA.SpawnSites[0].GetNodePath() == InB.SpawnSites[0].GetNodePath();
		}

		/** 
		 * Derives what one module instance promises from its own byte code. 
		 * Static elements (e.g. curves) from the module are currently note considered.
		 */
		[[nodiscard]] static TArray<FRigPromise> DerivePromisesFromInstance(UControlRig& InModuleRig)
		{
			// The instance ran, so its own VM holds the byte code the construction executed.
			const URigVM* const ModuleVM = InModuleRig.GetVM();
			if (!ModuleVM)
			{
				return {};
			}

			const FRigPromiseByteCodeDerivationResult ModuleResult =
				FRigPromiseByteCodeDerivation(ModuleVM->GetByteCode()).Compute();

			TArray<FRigPromise> Promises = ModuleResult.Promises;
			AssignStablePromiseIDs(Promises);
			return Promises;
		}

		/**
		 * Derives what the module instances of a modular rig promise, each promise carryies the instance which
		 * promises it. Note tenability is not deduced here, it is deduced from what is connected in the modular rig.
		 */
		[[nodiscard]] static TArray<FRigPromise> DeriveModulePromises(const UModularRig& InConstructedRig)
		{
			TArray<FRigPromise> Promises;

			InConstructedRig.ForEachModule([&Promises](const FRigModuleInstance* InModuleInstance) -> bool
				{
					UControlRig* const ModuleRig = InModuleInstance ? InModuleInstance->GetRig() : nullptr;
					if (!ModuleRig)
					{
						return true;
					}

					// An unresolved required connector stops the module before any event runs, so it promises nothing.
					if (!ModuleRig->AllConnectorsAreResolved())
					{
						return true;
					}

					// A compiled module asset has already stored its promises with their short labels. The IDs of the
					// spawned ones are derived again here, as for an uncompiled module, so compiling a module does not
					// change its instances' IDs, and a store written before stable IDs gets the same IDs too.
					const FRigPromiseStore& InstanceStore = ModuleRig->HierarchySettings.PromiseStore;

					const bool bInstanceCarriesStore =
						!InstanceStore.GetTenablePromises().IsEmpty() || !InstanceStore.GetUntenablePromises().IsEmpty();

					TArray<FRigPromise> InstancePromises;
					if (bInstanceCarriesStore)
					{
						InstancePromises.Reserve(
							InstanceStore.GetTenablePromises().Num() + InstanceStore.GetUntenablePromises().Num());

						InstancePromises.Append(InstanceStore.GetTenablePromises());
						InstancePromises.Append(InstanceStore.GetUntenablePromises());
						AssignStablePromiseIDs(InstancePromises);
					}
					else
					{
						InstancePromises = DerivePromisesFromInstance(*ModuleRig);
					}

					for (FRigPromise& InstancePromise : InstancePromises)
					{
						InstancePromise.Key.ModuleName = InModuleInstance->Name;
					}

					Promises.Append(InstancePromises);

					return true;
				});

			return Promises;
		}
	}

	FRigPromiseDerivation::FRigPromiseDerivation(
		UControlRig& InConstructedRig,
		URigHierarchy& InAssetHierarchy,
		FRigPromiseStore& InOutPromiseStore)
		: ConstructedRig(InConstructedRig)
		, AssetHierarchy(InAssetHierarchy)
		, PromiseStore(InOutPromiseStore)
	{
	}

	FRigPromiseDerivationResult FRigPromiseDerivation::ComputeAfterConstruction()
	{
		using namespace UE::ControlRigEditor::Promises::RigPromiseDerivationDetails;

		const URigVM* const VM = ConstructedRig.GetVM();
		const URigHierarchy* const Hierarchy = ConstructedRig.GetHierarchy();
		if (!VM || !Hierarchy)
		{
			// Clear the store explicitly, if the rig was fully emptied. Its remembered labels outlive the promises.
			FRigPromiseStore ClearedStore;
			ClearedStore.SetPromises({}, {});
			ClearedStore.SetShortLabels(PromiseStore.GetShortLabels());
			ClearedStore.MarkStableIDs();

			return MergePromises(ClearedStore);
		}		

		// Derive promises for dynamic elements from byte code
		const FRigPromiseByteCodeDerivationResult ByteCodeDerivationResult =
			FRigPromiseByteCodeDerivation(ConstructedRig.GetVM()->GetByteCode()).Compute();

		const FRigPromisePostConstructDerivationResult PostConstructDerivationResult =
			FRigPromisePostConstructDerivation(ConstructedRig).Compute();

		TArray<FRigPromise> SpawnedPromises = ByteCodeDerivationResult.Promises;
		AssignSpawnedPromiseIdentities(SpawnedPromises);

		// Derive promises for static elements from the constructed rig
		TArray<FRigPromise> StaticPromises = PostConstructDerivationResult.Promises;
		AssignStaticPromiseIdentities(StaticPromises);

		// Over every promise at once, because a label is ambiguous against the whole contract rather than
		// within one of its parts. Last, so a moved label cannot disturb an assigned identity.
		SpawnedPromises.Append(StaticPromises);
		QualifyCollidingLabels(SpawnedPromises);

		// For Modular Rigs, derive its dynamic elements from its module instance
		if (const UModularRig* const ConstructedModularRig = Cast<UModularRig>(&ConstructedRig))
		{
			SpawnedPromises.Append(DeriveModulePromises(*ConstructedModularRig));
		}

		// Last before filing, over the rig's promises and its modules' alike, once every promise has its final key.
		TMap<FRigPromiseKey, FName> ShortLabels = AssignShortLabels(SpawnedPromises, AssetHierarchy, PromiseStore.GetShortLabels());

		TArray<FRigPromise> DerivedTenablePromises;
		TArray<FRigPromise> DerivedUntenablePromises;
		FileSpawnedPromises(SpawnedPromises, DerivedTenablePromises, DerivedUntenablePromises);

		FRigPromiseStore DerivedStore;
		DerivedStore.SetPromises(DerivedTenablePromises, DerivedUntenablePromises);
		DerivedStore.SetShortLabels(MoveTemp(ShortLabels));
		DerivedStore.MarkStableIDs();

		return MergePromises(DerivedStore);
	}

	FRigPromiseDerivationResult FRigPromiseDerivation::MergePromises(const FRigPromiseStore& InDerivedStore)
	{
		using namespace UE::ControlRigEditor::Promises::RigPromiseDerivationDetails;

		FRigPromiseDerivationResult Result;
		Result.bPromisesChanged = !InDerivedStore.ArePromisesEqual(PromiseStore);

		TSet<FRigPromiseKey> DerivedPromiseKeys;
		DerivedPromiseKeys.Reserve(
			InDerivedStore.GetTenablePromises().Num() + InDerivedStore.GetUntenablePromises().Num());

		TMap<FRigPromiseKey, const FRigPromise*> DerivedTenablePromises;
		DerivedTenablePromises.Reserve(InDerivedStore.GetTenablePromises().Num());

		for (const FRigPromise& DerivedPromise : InDerivedStore.GetTenablePromises())
		{
			DerivedPromiseKeys.Add(DerivedPromise.Key);
			DerivedTenablePromises.Add(DerivedPromise.Key, &DerivedPromise);
		}

		for (const FRigPromise& DerivedPromise : InDerivedStore.GetUntenablePromises())
		{
			DerivedPromiseKeys.Add(DerivedPromise.Key);
		}

		// Each stored promise's counterpart, by key. A store written before stable IDs holds other IDs for the same
		// spawns, so only there a promise is matched by its spawn site or branch, each derived promise claimed once.
		const bool bStoredIDsStable = EnumHasAnyFlags(PromiseStore.GetFlags(), ERigPromiseStoreFlags::CRP_StableIDs);
		TMap<FRigPromiseKey, FRigPromiseKey> DerivedKeyByStoredKey;
		TSet<FRigPromiseKey> ClaimedDerivedKeys;
		for (const TArray<FRigPromise>* const StoredSide :
			{ &PromiseStore.GetTenablePromises(), &PromiseStore.GetUntenablePromises() })
		{
			for (const FRigPromise& StoredPromise : *StoredSide)
			{
				if (DerivedPromiseKeys.Contains(StoredPromise.Key))
				{
					DerivedKeyByStoredKey.Add(StoredPromise.Key, StoredPromise.Key);
					ClaimedDerivedKeys.Add(StoredPromise.Key);
				}
			}
		}
		if (!bStoredIDsStable)
		{
			for (const TArray<FRigPromise>* const StoredSide :
				{ &PromiseStore.GetTenablePromises(), &PromiseStore.GetUntenablePromises() })
			{
				for (const FRigPromise& StoredPromise : *StoredSide)
				{
					if (DerivedKeyByStoredKey.Contains(StoredPromise.Key))
					{
						continue;
					}
					for (const TArray<FRigPromise>* const DerivedSide :
						{ &InDerivedStore.GetTenablePromises(), &InDerivedStore.GetUntenablePromises() })
					{
						const FRigPromise* const Counterpart = DerivedSide->FindByPredicate(
							[&StoredPromise, &ClaimedDerivedKeys](const FRigPromise& InDerivedPromise)
							{
								return !ClaimedDerivedKeys.Contains(InDerivedPromise.Key) && IsSameSpawn(StoredPromise, InDerivedPromise);
							});
						if (Counterpart)
						{
							DerivedKeyByStoredKey.Add(StoredPromise.Key, Counterpart->Key);
							ClaimedDerivedKeys.Add(Counterpart->Key);
							break;
						}
					}
				}
			}
		}

		// Remember those promises that are in the old store but no longer derived as lost promises.
		for (const TArray<FRigPromise>* const StoredSide :
			{ &PromiseStore.GetTenablePromises(), &PromiseStore.GetUntenablePromises() })
		{
			for (const FRigPromise& StoredPromise : *StoredSide)
			{
				if (!DerivedKeyByStoredKey.Contains(StoredPromise.Key))
				{
					Result.LostPromises.Add(StoredPromise);
				}
			}
		}

		// Remember those promises that weakened their condition as weakened promises.
		for (const FRigPromise& StoredPromise : PromiseStore.GetTenablePromises())
		{
			const FRigPromiseKey* const DerivedKey = DerivedKeyByStoredKey.Find(StoredPromise.Key);
			if (!DerivedKey)
			{
				continue;
			}

			const FRigPromise* const* const DerivedPromise = DerivedTenablePromises.Find(*DerivedKey);

			const bool bWeakened = !DerivedPromise ||
				IsPromiseWeakened(StoredPromise, **DerivedPromise);

			if (bWeakened)
			{
				Result.WeakenedPromises.Add(*DerivedKey);
			}
		}

		PromiseStore = InDerivedStore;

		return Result;
	}

	void FRigPromiseDerivation::AssignSpawnedPromiseIdentities(TArrayView<FRigPromise> InOutPromises) const
	{
		// Derived rather than looked up in the store, so two assets built from one graph agree.
		RigPromiseDerivationDetails::AssignStablePromiseIDs(InOutPromises);
	}

	void FRigPromiseDerivation::AssignStaticPromiseIdentities(TArrayView<FRigPromise> InOutPromises)
	{
		// The store still holds the last derivation here, so a promise covering the same nodes keeps its identity.
		TSet<FGuid> TakenPromiseIDs;
		TakenPromiseIDs.Reserve(InOutPromises.Num());

		// Reserve every carried ID before a new one is derived, so a new element taking a renamed element's old name
		// cannot take the renamed element's ID.
		// Duplicating an element duplicates its metadata, so the first promise using an ID keeps it,
		// a second promise with same ID gets a new one.
		TArray<bool> CarriedIDKept;
		CarriedIDKept.Reserve(InOutPromises.Num());
		for (const FRigPromise& StaticPromise : InOutPromises)
		{
			const bool bKeepsCarriedID =
				StaticPromise.Key.ID.IsValid() && !TakenPromiseIDs.Contains(StaticPromise.Key.ID);

			CarriedIDKept.Add(bKeepsCarriedID);
			if (bKeepsCarriedID)
			{
				TakenPromiseIDs.Add(StaticPromise.Key.ID);
			}
		}

		// A store that never derived holds no promise a new ID could take over, so the ID is derived from the promise's
		// identity and a cook, which never saves the ID back, writes the same one every time. Once the store derived,
		// a new element draws a new ID, so a deleted element's promise reports as lost and doesn't move to its replacement.
		const bool bStoreEverDerived = EnumHasAnyFlags(PromiseStore.GetFlags(), ERigPromiseStoreFlags::CRP_Initialized);

		for (int32 PromiseIndex = 0; PromiseIndex < InOutPromises.Num(); ++PromiseIndex)
		{
			FRigPromise& StaticPromise = InOutPromises[PromiseIndex];
			if (!CarriedIDKept[PromiseIndex])
			{
				FGuid AssignedID = FGuid::NewGuid();
				if (!bStoreEverDerived)
				{
					const FGuid IdentityID = RigPromiseDerivationDetails::GetIdentityBase(StaticPromise);
					AssignedID = IdentityID;
					for (uint32 Occurrence = 1; TakenPromiseIDs.Contains(AssignedID); ++Occurrence)
					{
						AssignedID = FGuid::Combine(IdentityID, FGuid(Occurrence, 0, 0, 0));
					}
				}
				StaticPromise.Key.ID = AssignedID;

				const FRigElementKey StaticElementKey(StaticPromise.Label, StaticPromise.ElementType);
				const FName PromiseIDMetadataName = UE::ControlRig::Promises::GetPromiseIDMetadataName();

				// A compile copies the asset hierarchy over every other one, so only this write survives it.
				const bool bIDWritten = AssetHierarchy.SetNameMetadata(
					StaticElementKey,
					PromiseIDMetadataName,
					FName(*StaticPromise.Key.ID.ToString(EGuidFormats::Digits)));

				// The class default object's hierarchy listens to the asset's and each instance listens to
				// that, so the fresh ID reaches the elements this derivation just read.
				if (ensureMsgf(
					bIDWritten,
					TEXT("failed to set the promise ID metadata on %s"),
					*StaticElementKey.ToString()))
				{
					AssetHierarchy.PropagateMetadata(StaticElementKey, PromiseIDMetadataName);
				}

				TakenPromiseIDs.Add(StaticPromise.Key.ID);
			}
		}
	}

}
