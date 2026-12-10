// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/GraphDslDiffPlanner.h"

#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslReservedHeads.h"
#include "GraphDsl/GraphDslStatementMatch.h"
#include "GraphDslScopeDiff.h"
#include "GraphDslScopeModel.h"

namespace UE::GraphDsl
{
	namespace
	{
		FString ContainerName(const FDslForm& Form)
		{
			if (Form.Items.Num() >= 2 && Form.Items[1].Kind == EDslFormKind::Symbol)
			{
				return Form.Items[1].StringValue;
			}
			return FString();
		}

		FDslName EntryKey(const FDslForm& Form)
		{
			return FDslName(FString::Printf(TEXT("%s\x1f%s"), *Form.Head(), *ContainerName(Form)));
		}

		/** Exec dialects begin their body at the first non-signature list because they cannot enumerate
		 * statement heads. Reserved signature sections remain outside the body in every dialect. */
		int32 BodyStart(const FDslForm& Entry, const TSet<FDslName>& StatementHeads, bool bExecStatementBodies)
		{
			for (int32 Index = 0; Index < Entry.Items.Num(); ++Index)
			{
				const FDslForm& Item = Entry.Items[Index];
				const FString Head = Item.Head();
				if (Head.Equals(TEXT("bind"), ESearchCase::CaseSensitive)
					|| StatementHeads.Contains(FDslName(Head)))
				{
					return Index;
				}
				if (bExecStatementBodies)
				{
					if (Item.IsKeyword() && Index + 1 < Entry.Items.Num())
					{
						++Index; // a keyword and its value are signature, even a list-shaped value
					}
					else if (Item.Kind == EDslFormKind::List)
					{
						const FDslReservedHead* ReservedHead = FindReservedHead(Head);
						if (!ReservedHead || !ReservedHead->bSignatureSection)
						{
							return Index;
						}
					}
				}
			}
			return Entry.Items.Num();
		}

		bool BuildScopeModels(
			const TArray<const FDslForm*>& BaseForms, const TArray<const FDslForm*>& NewForms,
			const TSet<FDslName>& StatementHeads, bool bExecStatementBodies,
			Private::FScopeModel& OutBase, Private::FScopeModel& OutNew, FString& OutReason)
		{
			return Private::FScopeModel::Build(BaseForms, StatementHeads, bExecStatementBodies, OutBase, OutReason)
				&& Private::FScopeModel::Build(NewForms, StatementHeads, bExecStatementBodies, OutNew, OutReason);
		}

		struct FParamDecl
		{
			FString Name;
			TArray<TPair<FString, const FDslForm*>> Pairs; // keyword text (with ':') -> value form
			const FDslForm* Form = nullptr;
			bool bMalformed = false;
		};

		FParamDecl SplitParamDecl(const FDslForm& Decl)
		{
			// Comments on names or keywords are outside the pairwise comparison and must escalate.
			auto CarriesComments = [](const FDslForm& Form)
			{
				return !Form.LeadingCommentLines.IsEmpty() || !Form.TrailingComment.IsEmpty();
			};

			FParamDecl Out;
			Out.Form = &Decl;
			if (Decl.Kind != EDslFormKind::List || Decl.Items.Num() == 0
				|| Decl.Items[0].Kind != EDslFormKind::Symbol || Decl.Items[0].IsKeyword()
				|| CarriesComments(Decl.Items[0]))
			{
				Out.bMalformed = true;
				return Out;
			}
			Out.Name = Decl.Items[0].StringValue;
			for (int32 Index = 1; Index < Decl.Items.Num(); Index += 2)
			{
				// The argument reader treats a following keyword as a flag, not as this key's value.
				if (!Decl.Items[Index].IsKeyword() || Index + 1 >= Decl.Items.Num()
					|| Decl.Items[Index + 1].IsKeyword()
					|| CarriesComments(Decl.Items[Index]))
				{
					Out.bMalformed = true; // a stray positional, a valueless keyword, or a flag
					return Out;
				}
				Out.Pairs.Emplace(Decl.Items[Index].StringValue, &Decl.Items[Index + 1]);
			}
			return Out;
		}

		/** Only :default values may differ; every structural, ordering, spelling, and comment change
		 * escalates so parameter declaration edits remain atomic. */
		bool DiffParamsForms(const FString& EntryName, const FString& EntryHead, const FDslForm& Base, const FDslForm& New, Private::FDeltaBuckets& OutBuckets)
		{
			if (!Private::CommentsEqualShallow(Base, New) || Base.Items.Num() != New.Items.Num()
				|| !Private::CommentsEqualShallow(Base.Items[0], New.Items[0]))
			{
				return false;
			}
			TArray<FGraphDslDelta> Pending;
			for (int32 Index = 1; Index < Base.Items.Num(); ++Index)
			{
				const FParamDecl BaseDecl = SplitParamDecl(Base.Items[Index]);
				const FParamDecl NewDecl = SplitParamDecl(New.Items[Index]);
				if (BaseDecl.bMalformed || NewDecl.bMalformed
					|| !BaseDecl.Name.Equals(NewDecl.Name, ESearchCase::CaseSensitive)
					|| !Private::CommentsEqualShallow(*BaseDecl.Form, *NewDecl.Form))
				{
					return false;
				}

				// Duplicate defaults are ambiguous and cannot be diffed safely.
				const FDslForm* BaseDefault = nullptr;
				const FDslForm* NewDefault = nullptr;
				TArray<TPair<FString, const FDslForm*>> BaseRest, NewRest;
				auto Split = [](const FParamDecl& Decl, const FDslForm*& OutDefault, TArray<TPair<FString, const FDslForm*>>& OutRest) -> bool
				{
					for (const TPair<FString, const FDslForm*>& Pair : Decl.Pairs)
					{
						if (Pair.Key == TEXT(":default"))
						{
							if (OutDefault != nullptr)
							{
								return false; // duplicate :default
							}
							OutDefault = Pair.Value;
						}
						else
						{
							OutRest.Add(Pair);
						}
					}
					return true;
				};
				if (!Split(BaseDecl, BaseDefault, BaseRest) || !Split(NewDecl, NewDefault, NewRest))
				{
					return false;
				}
				if (BaseRest.Num() != NewRest.Num())
				{
					return false;
				}
				for (int32 PairIndex = 0; PairIndex < BaseRest.Num(); ++PairIndex)
				{
					// Case-only keyword rewrites escalate instead of relying on coarse map folding.
					if (!BaseRest[PairIndex].Key.Equals(NewRest[PairIndex].Key, ESearchCase::CaseSensitive)
						|| !Private::FormIdenticalWithComments(*BaseRest[PairIndex].Value, *NewRest[PairIndex].Value))
					{
						return false; // a :type (or any other) change escalates
					}
				}

				const bool bChanged = (BaseDefault == nullptr) != (NewDefault == nullptr)
					|| (BaseDefault != nullptr && NewDefault != nullptr
						&& !Private::FormIdenticalWithComments(*BaseDefault, *NewDefault));
				if (!bChanged)
				{
					continue;
				}
				FGraphDslDelta D;
				D.Entry = EntryName;
				D.EntryHead = EntryHead;
				D.Key = NewDecl.Name;
				D.BindName = NewDecl.Name; // for error text
				D.Line = NewDecl.Form->Line;
				if (NewDefault != nullptr)
				{
					D.Kind = EGraphDslDeltaKind::SetParamDefault;
					D.Form = *NewDefault;
				}
				else
				{
					D.Kind = EGraphDslDeltaKind::ClearParamDefault;
				}
				Pending.Add(MoveTemp(D));
			}
			OutBuckets.Values.Append(MoveTemp(Pending));
			return true;
		}

		/** Hands the domain the body alignment with entry-item indices and the baseline it indexes,
		 * or marks the entry as a matching fallback when the alignment is undecidable. The service strips
		 * textual :!id pairs before the domain sees the entry, so indices are taken on the stripped forms. */
		void AlignEntryBodies(const FDslForm& InBaseEntry, const FDslForm& InNewEntry,
			const TSet<FDslName>& StatementHeads, bool bExecStatementBodies, FGraphDslDelta& OutDelta)
		{
			TArray<FDslForm> Stripped;
			Stripped.Add(InBaseEntry);
			Stripped.Add(InNewEntry);
			RemoveMetaKeywordPairs(Stripped, Meta::IdToken);
			const FDslForm& BaseEntry = Stripped[0];
			const FDslForm& NewEntry = Stripped[1];
			const int32 BaseBody = BodyStart(BaseEntry, StatementHeads, bExecStatementBodies);
			const int32 NewBody = BodyStart(NewEntry, StatementHeads, bExecStatementBodies);
			const TConstArrayView<FDslForm> BaseItems = MakeArrayView(BaseEntry.Items).RightChop(BaseBody);
			const TConstArrayView<FDslForm> NewItems = MakeArrayView(NewEntry.Items).RightChop(NewBody);
			TArray<FStatementMatch> Matches = AlignStatements(BaseItems, NewItems);
			if (Matches.IsEmpty())
			{
				if (!BaseItems.IsEmpty() || !NewItems.IsEmpty())
				{
					OutDelta.bMatchUndecided = true;
					OutDelta.Text = FString::Printf(TEXT("statement matching could not decide how '%s' changed (%s)"),
						*ContainerName(NewEntry), *OutDelta.Text);
				}
				return;
			}
			for (FStatementMatch& Match : Matches)
			{
				if (Match.BaselineIndex != INDEX_NONE) { Match.BaselineIndex += BaseBody; }
				if (Match.DesiredIndex != INDEX_NONE) { Match.DesiredIndex += NewBody; }
			}
			OutDelta.StatementMatches = MoveTemp(Matches);
			OutDelta.Form = BaseEntry;
		}
	}

	FGraphDslEditPlan Plan(
		const TArray<FDslForm>& BaselineAnnotated,
		const TArray<FDslForm>& NewForms,
		const FGraphDslDomainInfo& Info,
		TFunctionRef<bool(const FString& NodeType, const FString& Key)> IsDeterminingKey,
		bool bBaselineHadPositions)
	{
		FGraphDslEditPlan OutPlan;
		Private::FDeltaBuckets Buckets;

		auto Escalate = [&OutPlan](FString Reason) -> FGraphDslEditPlan&
		{
			OutPlan.bFullReLower = true;
			OutPlan.FallbackReason = MoveTemp(Reason);
			OutPlan.Deltas.Reset();
			OutPlan.Reconciles.Reset(); // the whole-document rebuild redraws every box itself
			return OutPlan;
		};

		TSet<FDslName> StatementHeads;
		for (const FString& Head : Info.StatementHeads) { StatementHeads.Add(FDslName(Head)); }
		const TArray<FString>& ValueFormHeads = Info.ValueFormHeads;

		const bool bHasHeads = Info.ContainerHeads.Num() > 0;
		if (!bHasHeads)
		{
			// A headless document is one unnamed scope.
			TArray<const FDslForm*> Base, New;
			for (const FDslForm& F : BaselineAnnotated) { Base.Add(&F); }
			for (const FDslForm& F : NewForms) { New.Add(&F); }

			Private::FScopeModel BaseModel, NewModel;
			FString Reason;
			FGraphDslEntryReconcile Reconcile;
			bool bNeedsReconcile = false;
			if (!BuildScopeModels(Base, New, StatementHeads, Info.bExecStatementBodies, BaseModel, NewModel, Reason)
				|| !Private::DiffScope(FString(), FString(), BaseModel, NewModel, ValueFormHeads, IsDeterminingKey, bBaselineHadPositions, Info.bExecStatementBodies, Info.bWireValueForms, Buckets, Reconcile, bNeedsReconcile, Reason))
			{
				return Escalate(MoveTemp(Reason));
			}
			if (bNeedsReconcile)
			{
				Reconcile.Line = NewForms.Num() > 0 ? NewForms[0].Line : 0;
				OutPlan.Reconciles.Add(MoveTemp(Reconcile));
			}
			Buckets.AppendTo(OutPlan.Deltas);
			return OutPlan;
		}

		// Whole-entry additions and removals require a document rebuild.
		auto SplitByName = [&Info, &OutPlan](const TArray<FDslForm>& Forms, TMap<FDslName, const FDslForm*>& OutMap) -> bool
		{
			// Domains may fold entry names, so names that differ only in case are left to the full lower to judge.
			TSet<FString> FoldedKeys;
			for (const FDslForm& F : Forms)
			{
				const FString Head = F.Head();
				if (!Info.ContainerHeads.Contains(Head))
				{
					OutPlan.FallbackReason = FString::Printf(TEXT("top-level form '%s' is not a container or entry"),
						Head.IsEmpty() ? TEXT("(non-list)") : *Head);
					return false;
				}
				const FDslName Key = EntryKey(F);
				bool bFoldedDuplicate = false;
				FoldedKeys.Add(FString::Printf(TEXT("%s\x1f%s"), *Head, *ContainerName(F).ToLower()), &bFoldedDuplicate);
				if (OutMap.Contains(Key) || bFoldedDuplicate)
				{
					OutPlan.FallbackReason = FString::Printf(TEXT("duplicate top-level entry '%s'"), *Head);
					return false;
				}
				OutMap.Add(Key, &F);
			}
			return true;
		};

		TMap<FDslName, const FDslForm*> BaseEntries, NewEntries;
		if (!SplitByName(BaselineAnnotated, BaseEntries) || !SplitByName(NewForms, NewEntries))
		{
			return Escalate(MoveTemp(OutPlan.FallbackReason));
		}

		// A node ID shared by entries cannot be mutated safely from either entry in isolation.
		TSet<FDslName> SharedNodeEntries;
		{
			TMap<FDslName, FDslName> IdToEntry; // node id -> first owning entry key
			auto CollectIds = [](const FDslForm& Form, TSet<FDslName>& Out, auto&& Self) -> void
			{
				if (!Form.InternalNodeId.IsEmpty()) { Out.Add(FDslName(Form.InternalNodeId)); }
				for (const FDslForm& Item : Form.Items) { Self(Item, Out, Self); }
			};
			for (const TPair<FDslName, const FDslForm*>& Pair : BaseEntries)
			{
				TSet<FDslName> Ids;
				CollectIds(*Pair.Value, Ids, CollectIds);
				for (const FDslName& Id : Ids)
				{
					if (const FDslName* Owner = IdToEntry.Find(Id))
					{
						SharedNodeEntries.Add(*Owner);
						SharedNodeEntries.Add(Pair.Key);
					}
					else
					{
						IdToEntry.Add(Id, Pair.Key);
					}
				}
			}
		}
		for (const TPair<FDslName, const FDslForm*>& Pair : NewEntries)
		{
			if (!BaseEntries.Contains(Pair.Key) && !Info.bStatementMatching)
			{
				return Escalate(TEXT("a top-level container/entry was added"));
			}
		}
		for (const TPair<FDslName, const FDslForm*>& Pair : BaseEntries)
		{
			if (!NewEntries.Contains(Pair.Key))
			{
				return Escalate(TEXT("a top-level container/entry was removed"));
			}
		}

		// Incremental operations cannot reproduce entry order changes.
		{
			TArray<FDslName> BaseOrder, NewOrder;
			// Added entries have no baseline place to keep, so only surviving entries are compared.
			for (const FDslForm& F : BaselineAnnotated) { BaseOrder.Add(EntryKey(F)); }
			for (const FDslForm& F : NewForms)
			{
				const FDslName Key = EntryKey(F);
				if (BaseEntries.Contains(Key)) { NewOrder.Add(Key); }
			}
			bool bReordered = BaseOrder.Num() != NewOrder.Num();
			for (int32 Index = 0; !bReordered && Index < BaseOrder.Num(); ++Index)
			{
				bReordered = BaseOrder[Index] != NewOrder[Index];
			}
			if (bReordered)
			{
				return Escalate(TEXT("structural order changed"));
			}
		}

		/** Per-entry lowering declares one entry at a time, so an entry that is added or changes its signature
		 * cannot be lowered beside another rebuilt entry that may reference it. */
		bool bDeclaresEntry = false;
		for (const TPair<FDslName, const FDslForm*>& Pair : NewEntries)
		{
			const FDslForm& NewEntry = *Pair.Value;
			const FString EntryName = ContainerName(NewEntry);
			const FString EntryHead = NewEntry.Head();

			const FDslForm* const* FoundBase = BaseEntries.Find(Pair.Key);
			if (FoundBase == nullptr)
			{
				bDeclaresEntry = true;
				// Only bStatementMatching domains get here; LowerEntry upserts the new entry.
				FGraphDslDelta D;
				D.Kind = EGraphDslDeltaKind::ReLowerEntry;
				D.Entry = EntryName;
				D.EntryHead = EntryHead;
				D.Text = FString::Printf(TEXT("entry '%s' was added"), *EntryName);
				D.Line = NewEntry.Line;
				Buckets.ReLowers.Add(MoveTemp(D));
				continue;
			}
			const FDslForm& BaseEntry = **FoundBase;

			/** Skip unchanged displayed text before classification so opaque sibling entries stay untouched.
			 * Strip baseline positions only when they were hidden from the displayed text. */
			{
				bool bIdentical;
				if (bBaselineHadPositions)
				{
					bIdentical = Private::FormIdenticalWithComments(BaseEntry, NewEntry);
				}
				else
				{
					TArray<FDslForm> DisplayBase;
					DisplayBase.Add(BaseEntry);
					RemoveMetaKeywordPairs(DisplayBase, Meta::PosToken);
					bIdentical = Private::FormIdenticalWithComments(DisplayBase[0], NewEntry);
				}
				if (bIdentical)
				{
					continue;
				}
			}

			if (SharedNodeEntries.Contains(Pair.Key))
			{
				FGraphDslDelta D;
				D.Kind = EGraphDslDeltaKind::ReLowerEntry;
				D.Entry = EntryName;
				D.EntryHead = EntryHead;
				D.Text = FString::Printf(TEXT("entry '%s' shares a node with another entry (granular ops would mutate it out from under the sibling)"), *EntryName);
				D.Line = NewEntry.Line;
				Buckets.ReLowers.Add(MoveTemp(D));
				continue;
			}

			const int32 BaseBody = BodyStart(BaseEntry, StatementHeads, Info.bExecStatementBodies);
			const int32 NewBody = BodyStart(NewEntry, StatementHeads, Info.bExecStatementBodies);
			bool bSignatureChanged = (BaseBody != NewBody);
			Private::FDeltaBuckets ParamBuckets;
			for (int32 Index = 0; !bSignatureChanged && Index < BaseBody; ++Index)
			{
				// Signature comments can define boxes around the body and therefore affect the graph.
				const bool bItemDiffers = !Private::FormIdenticalWithComments(BaseEntry.Items[Index], NewEntry.Items[Index]);
				if (!bItemDiffers)
				{
					continue;
				}
				// Parameter defaults are the only signature fields with incremental operations.
				if (BaseEntry.Items[Index].Head().Equals(TEXT("params"), ESearchCase::CaseSensitive)
					&& NewEntry.Items[Index].Head().Equals(TEXT("params"), ESearchCase::CaseSensitive)
					&& DiffParamsForms(EntryName, EntryHead, BaseEntry.Items[Index], NewEntry.Items[Index], ParamBuckets))
				{
					continue;
				}
				bSignatureChanged = true;
			}
			if (bSignatureChanged)
			{
				bDeclaresEntry = true;
				FGraphDslDelta D;
				D.Kind = EGraphDslDeltaKind::ReLowerEntry;
				D.Entry = EntryName;
				D.EntryHead = EntryHead;
				D.Line = NewEntry.Line;
				Buckets.ReLowers.Add(MoveTemp(D));
				continue;
			}

			TArray<const FDslForm*> Base, New;
			for (int32 Index = BaseBody; Index < BaseEntry.Items.Num(); ++Index) { Base.Add(&BaseEntry.Items[Index]); }
			for (int32 Index = NewBody; Index < NewEntry.Items.Num(); ++Index) { New.Add(&NewEntry.Items[Index]); }

			/** Build local buckets so an unclassifiable change discards every partial delta and reconcile
			 * for this entry before emitting one ReLowerEntry. */
			Private::FScopeModel BaseModel, NewModel;
			Private::FDeltaBuckets EntryBuckets;
			FString Reason;
			FGraphDslEntryReconcile Reconcile;
			bool bNeedsReconcile = false;
			if (!BuildScopeModels(Base, New, StatementHeads, Info.bExecStatementBodies, BaseModel, NewModel, Reason)
				|| !Private::DiffScope(EntryName, EntryHead, BaseModel, NewModel, ValueFormHeads, IsDeterminingKey, bBaselineHadPositions, Info.bExecStatementBodies, Info.bWireValueForms, EntryBuckets, Reconcile, bNeedsReconcile, Reason))
			{
				FGraphDslDelta D;
				D.Kind = EGraphDslDeltaKind::ReLowerEntry;
				D.Entry = EntryName;
				D.EntryHead = EntryHead;
				D.Text = MoveTemp(Reason);
				D.Line = NewEntry.Line;
				if (Info.bStatementMatching)
				{
					AlignEntryBodies(BaseEntry, NewEntry, StatementHeads, Info.bExecStatementBodies, D);
				}
				Buckets.ReLowers.Add(MoveTemp(D));
				continue;
			}
			if (bNeedsReconcile)
			{
				Reconcile.Line = NewEntry.Line;
				OutPlan.Reconciles.Add(MoveTemp(Reconcile));
			}
			Buckets.Values.Append(MoveTemp(ParamBuckets.Values)); // param deltas are Values by construction
			Buckets.Absorb(MoveTemp(EntryBuckets));
		}

		if (bDeclaresEntry && Buckets.ReLowers.Num() > 1)
		{
			return Escalate(TEXT("an added entry or a changed signature is rebuilt beside another entry, which may depend on it"));
		}

		Buckets.AppendTo(OutPlan.Deltas);
		return OutPlan;
	}
}
