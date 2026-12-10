// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDslScopeDiff.h"

#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslRefs.h"
#include "GraphDsl/GraphDslStatementMatch.h"

namespace UE::GraphDsl::Private
{
	namespace
	{
		// Bind lifecycle and endpoint identity shared by every emitted delta.
		struct FScopeMatch
		{
			TMap<FDslName, FDslName> RenamedOldToNew;
			TMap<FDslName, FDslName> RenamedNewToOld;
			TArray<FDslName> Created;          // added binds not consumed by a rename, document order
			TArray<FDslName> Removed;          // removed binds not consumed by a rename, document order
			TSet<FDslName> RemovedSet;
			TMap<FDslName, FString> NewNameToBaselineId; // new-side name -> baseline InternalNodeId
			TSet<FDslName> CreatedSet;

			// Edited names resolve either to baseline IDs or tagged created-name references.
			bool ResolveNew(const FString& Name, FGraphDslNodeRef& OutRef) const
			{
				if (const FString* Id = NewNameToBaselineId.Find(FDslName(Name)))
				{
					OutRef = FGraphDslNodeRef::BaselineId(*Id);
					return true;
				}
				if (CreatedSet.Contains(FDslName(Name)))
				{
					OutRef = FGraphDslNodeRef::CreatedName(Name);
					return true;
				}
				return false;
			}

			// Removed baseline nodes still resolve so Disconnect deltas can target live IDs.
			bool ResolveBase(const FScopeModel& Base, const FString& Name, FGraphDslNodeRef& OutRef) const
			{
				if (const FScopeBind* Bind = Base.FindBind(FDslName(Name)))
				{
					OutRef = FGraphDslNodeRef::BaselineId(Bind->Bind->InternalNodeId);
					return true;
				}
				return false;
			}

			// Baseline edge source under its post-rename name, used only for comparison.
			FEdgeRef RemapBaseEdge(const FEdgeRef& Edge) const
			{
				if (const FDslName* Renamed = RenamedOldToNew.Find(FDslName(Edge.SourceNodeName)))
				{
					return FEdgeRef{ Renamed->Value, Edge.SourcePin };
				}
				return Edge;
			}
		};

		// Inputs and accumulated reconciliation state for one scope diff.
		struct FScopeDiffContext
		{
			const FString& EntryName;
			const FString& EntryHead;
			const FScopeModel& Base;
			const FScopeModel& New;
			const TArray<FString>& ValueFormHeads;
			TFunctionRef<bool(const FString& NodeType, const FString& Key)> IsDeterminingKey;
			const bool bBaselineHadPositions;
			// Structural, ordering, and position changes under comment groups require reconciliation.
			const bool bCommentGroupsPresent;
			// Exec dialects require textual order and reject forward references.
			const bool bExecStatementBodies;
			// The dialect lowers (wire Ref...) keyword values as edges.
			const bool bWireValueForms;
			FScopeMatch Match;

			// Incremental operations may need a subsequent comment-box redraw.
			bool bNeedsReconcile = false;
			FString ReconcileReason;

			void FlagReconcile(const FString& Reason)
			{
				if (!bNeedsReconcile)
				{
					bNeedsReconcile = true;
					ReconcileReason = Reason;
				}
			}
		};

		bool AnyCommentGroups(const FScopeModel& Model)
		{
			for (const FScopeBind& Bind : Model.Binds)
			{
				if (Bind.Bind->LeadingCommentLines.Num() > 0) { return true; }
			}
			for (const FScopeStatement& Statement : Model.Statements)
			{
				if (Statement.Form->LeadingCommentLines.Num() > 0) { return true; }
			}
			return false;
		}

		bool OrderChanged(const TArray<FDslName>& BaseOrder, const TArray<FDslName>& NewOrder, const TSet<FDslName>& Common)
		{
			TArray<FDslName> BaseFiltered;
			for (const FDslName& Key : BaseOrder) { if (Common.Contains(Key)) { BaseFiltered.Add(Key); } }
			TArray<FDslName> NewFiltered;
			for (const FDslName& Key : NewOrder) { if (Common.Contains(Key)) { NewFiltered.Add(Key); } }
			if (BaseFiltered.Num() != NewFiltered.Num())
			{
				return true;
			}
			for (int32 Index = 0; Index < BaseFiltered.Num(); ++Index)
			{
				if (BaseFiltered[Index] != NewFiltered[Index])
				{
					return true;
				}
			}
			return false;
		}

		// Renames pair structurally equal removed and added binds; baseline IDs are mandatory.
		bool BuildMatch(FScopeDiffContext& Ctx, FString& OutFallbackReason)
		{
			const FScopeModel& Base = Ctx.Base;
			const FScopeModel& New = Ctx.New;
			FScopeMatch& Out = Ctx.Match;

			TArray<FDslName> RemovedNames; // base names not on the new side, document order
			for (const FScopeBind& Bind : Base.Binds)
			{
				if (!New.BindIndex.Contains(Bind.Name)) { RemovedNames.Add(Bind.Name); }
			}
			TArray<FDslName> AddedNames;   // new names not on the base side, document order
			for (const FScopeBind& Bind : New.Binds)
			{
				if (!Base.BindIndex.Contains(Bind.Name)) { AddedNames.Add(Bind.Name); }
			}

			TSet<FDslName> ConsumedAdded;
			for (const FDslName& OldName : RemovedNames)
			{
				const FScopeBind* OldBind = Base.FindBind(OldName);
				for (const FDslName& NewName : AddedNames)
				{
					if (ConsumedAdded.Contains(NewName)) { continue; }
					const FScopeBind* NewBind = New.FindBind(NewName);
					if (OldBind->Node->Equals(*NewBind->Node, /*bIgnoreMetaKeywords*/ true))
					{
						if (OldBind->Bind->InternalNodeId.IsEmpty())
						{
							OutFallbackReason = FString::Printf(TEXT("baseline bind '%s' lacks a node id"), *OldName.Value);
							return false;
						}
						Out.RenamedOldToNew.Add(OldName, NewName);
						Out.RenamedNewToOld.Add(NewName, OldName);
						ConsumedAdded.Add(NewName);
						break;
					}
				}
			}

			for (const FDslName& NewName : AddedNames)
			{
				if (!ConsumedAdded.Contains(NewName)) { Out.Created.Add(NewName); Out.CreatedSet.Add(NewName); }
			}
			for (const FDslName& OldName : RemovedNames)
			{
				if (!Out.RenamedOldToNew.Contains(OldName)) { Out.Removed.Add(OldName); Out.RemovedSet.Add(OldName); }
			}

			for (const FScopeBind& Bind : New.Binds)
			{
				if (const FScopeBind* BaseBind = Base.FindBind(Bind.Name))
				{
					Out.NewNameToBaselineId.Add(Bind.Name, BaseBind->Bind->InternalNodeId);
				}
			}
			for (const TPair<FDslName, FDslName>& R : Out.RenamedOldToNew)
			{
				Out.NewNameToBaselineId.Add(R.Value, Base.FindBind(R.Key)->Bind->InternalNodeId);
			}
			return true;
		}

		/** Statements are opaque: content and referenced bind lifecycles must remain unchanged.
		 * Leading-comment changes are handled by box reconciliation. */
		bool CheckStatementGuards(FScopeDiffContext& Ctx, FString& OutFallbackReason)
		{
			const FScopeModel& Base = Ctx.Base;
			const FScopeModel& New = Ctx.New;

			// Statements have no names, so their identity comes from aligning the two lists.
			TArray<FDslForm> BaseStatements, NewStatements;
			for (const FScopeStatement& Statement : Base.Statements) { BaseStatements.Add(*Statement.Form); }
			for (const FScopeStatement& Statement : New.Statements) { NewStatements.Add(*Statement.Form); }
			const TArray<FStatementMatch> Matches = AlignStatements(BaseStatements, NewStatements);
			for (const FStatementMatch& Match : Matches)
			{
				if (Match.Kind == EStatementMatchKind::Added || Match.Kind == EStatementMatchKind::Removed)
				{
					OutFallbackReason = TEXT("statement forms were added or removed (statement edits re-lower)");
					return false;
				}
			}
			if (Matches.Num() != New.Statements.Num())
			{
				OutFallbackReason = TEXT("statement forms changed in a way matching could not decide (statement edits re-lower)");
				return false;
			}
			for (const FStatementMatch& Match : Matches)
			{
				// Compare against the displayed baseline, stripping hidden raise-side positions only.
				const FDslForm& NewForm = *New.Statements[Match.DesiredIndex].Form;
				TArray<FDslForm> DisplayBase;
				DisplayBase.Add(*Base.Statements[Match.BaselineIndex].Form);
				if (!Ctx.bBaselineHadPositions)
				{
					RemoveMetaKeywordPairs(DisplayBase, Meta::PosToken);
				}
				const FDslForm& BaseForm = DisplayBase[0];
				if (FormIdenticalWithComments(BaseForm, NewForm))
				{
					continue;
				}
				// Only leading comments are box headers; trailing comments on opaque statements escalate.
				if (BaseForm.Equals(NewForm, /*bIgnoreMetaKeywords*/ false)
					&& TrailingCommentsEqual(BaseForm, NewForm))
				{
					Ctx.FlagReconcile(TEXT("a comment-box header changed on a statement"));
					continue;
				}
				OutFallbackReason = FString::Printf(TEXT("statement form '(%s ...)' changed (statement edits re-lower)"),
					*NewForm.Head());
				return false;
			}

			// Lifecycle changes can capture, dangle, or retarget names inside opaque statements.
			TSet<FDslName> ChangedNames;
			for (const FDslName& Name : Ctx.Match.Created) { ChangedNames.Add(Name); }
			for (const FDslName& Name : Ctx.Match.Removed) { ChangedNames.Add(Name); }
			for (const TPair<FDslName, FDslName>& R : Ctx.Match.RenamedOldToNew)
			{
				ChangedNames.Add(R.Key);
				ChangedNames.Add(R.Value);
			}
			if (ChangedNames.Num() > 0)
			{
				for (const FScopeStatement& Statement : New.Statements)
				{
					FString Matched;
					if (FormReferencesAnyName(*Statement.Form, ChangedNames, &Matched))
					{
						OutFallbackReason = FString::Printf(TEXT("statement form '(%s ...)' mentions structurally changed bind '%s'"),
							*Statement.Form->Head(), *Matched);
						return false;
					}
				}
			}
			return true;
		}

		/** Exec dialects resolve names and execute forms in text order. Reordering common forms,
		 * forward references, and created binds after statements therefore escalate. */
		bool CheckExecOrderGuards(const FScopeDiffContext& Ctx, FString& OutFallbackReason)
		{
			const FScopeModel& Base = Ctx.Base;
			const FScopeModel& New = Ctx.New;
			const FScopeMatch& Match = Ctx.Match;

			// Compare common binds by post-rename name and statements by validated ordinal.
			{
				TSet<FDslName> CommonBinds;
				for (const FScopeBind& Bind : Base.Binds)
				{
					const FDslName* Renamed = Match.RenamedOldToNew.Find(Bind.Name);
					const FDslName Post = Renamed != nullptr ? *Renamed : Bind.Name;
					if (New.BindIndex.Contains(Post)) { CommonBinds.Add(Post); }
				}

				auto BuildTokens = [&](const FScopeModel& Model, bool bIsBase, TArray<FString>& OutTokens)
				{
					int32 StatementOrdinal = 0;
					for (const TPair<EScopeBodyKind, int32>& Entry : Model.BodyOrder)
					{
						if (Entry.Key == EScopeBodyKind::Bind)
						{
							FDslName Name = Model.Binds[Entry.Value].Name;
							if (bIsBase)
							{
								if (const FDslName* Renamed = Match.RenamedOldToNew.Find(Name)) { Name = *Renamed; }
							}
							if (CommonBinds.Contains(Name))
							{
								OutTokens.Add(TEXT("b:") + Name.Value);
							}
						}
						else if (Entry.Key == EScopeBodyKind::Statement)
						{
							OutTokens.Add(FString::Printf(TEXT("s:%d"), StatementOrdinal++));
						}
					}
				};
				TArray<FString> BaseTokens, NewTokens;
				BuildTokens(Base, /*bIsBase*/ true, BaseTokens);
				BuildTokens(New, /*bIsBase*/ false, NewTokens);
				bool bMoved = BaseTokens.Num() != NewTokens.Num();
				for (int32 Index = 0; !bMoved && Index < BaseTokens.Num(); ++Index)
				{
					bMoved = !BaseTokens[Index].Equals(NewTokens[Index], ESearchCase::CaseSensitive);
				}
				if (bMoved)
				{
					OutFallbackReason = TEXT("a form moved (statement order is execution order for this dialect)");
					return false;
				}
			}

			// A bind created after a statement may be unreachable during a full rebuild.
			{
				TMap<FDslName, int32> BindPos;
				int32 Position = 0;
				int32 FirstStatementPos = MAX_int32;
				TArray<int32> BindPositions; // parallel to New.Binds
				BindPositions.SetNumZeroed(New.Binds.Num());
				for (const TPair<EScopeBodyKind, int32>& Entry : New.BodyOrder)
				{
					if (Entry.Key == EScopeBodyKind::Bind)
					{
						BindPos.Add(New.Binds[Entry.Value].Name, Position);
						BindPositions[Entry.Value] = Position;
					}
					else if (Entry.Key == EScopeBodyKind::Statement && FirstStatementPos == MAX_int32)
					{
						FirstStatementPos = Position;
					}
					++Position;
				}

				for (const FDslName& Created : Match.Created)
				{
					const int32* CreatedPos = BindPos.Find(Created);
					if (CreatedPos != nullptr && *CreatedPos > FirstStatementPos)
					{
						OutFallbackReason = FString::Printf(
							TEXT("created bind '%s' is placed among the statements (create it before the first statement)"),
							*Created.Value);
						return false;
					}
				}

				// Inspect nested references too; conservative escalation is safe here.
				auto WalkForwardRefs = [&](const FDslForm& Form, int32 ConsumerPos, FString& OutName, auto&& Self) -> bool
				{
					if (Refs::IsPlainNodeRef(Form, New.BindNames))
					{
						FString NodePart, PinPart;
						Refs::SplitDottedRef(Form.StringValue, NodePart, PinPart);
						const int32* SourcePos = BindPos.Find(FDslName(NodePart));
						if (SourcePos != nullptr && *SourcePos >= ConsumerPos)
						{
							OutName = NodePart;
							return true;
						}
					}
					for (const FDslForm& Item : Form.Items)
					{
						if (Self(Item, ConsumerPos, OutName, Self))
						{
							return true;
						}
					}
					return false;
				};
				for (int32 BindIndex = 0; BindIndex < New.Binds.Num(); ++BindIndex)
				{
					const FScopeBind& Bind = New.Binds[BindIndex];
					for (int32 ItemIndex = 1; ItemIndex < Bind.Node->Items.Num(); ++ItemIndex)
					{
						FString ForwardName;
						if (WalkForwardRefs(Bind.Node->Items[ItemIndex], BindPositions[BindIndex], ForwardName, WalkForwardRefs))
						{
							OutFallbackReason = FString::Printf(
								TEXT("bind '%s' references bind '%s' before it is defined (names resolve in text order for this dialect)"),
								*Bind.Name.Value, *ForwardName);
							return false;
						}
					}
				}
			}
			return true;
		}

		// Checks metadata, comments, and ordering that rename matching does not preserve by itself.
		bool CheckScopeGuards(FScopeDiffContext& Ctx, FString& OutFallbackReason)
		{
			const FScopeModel& Base = Ctx.Base;
			const FScopeModel& New = Ctx.New;
			const FScopeMatch& Match = Ctx.Match;

			/** Box runs are text-ordered but raised from geometric containment, so structural, ordering,
			 * and position changes require a redraw. */
			if (Ctx.bCommentGroupsPresent)
			{
				if (Match.Created.Num() > 0 || Match.Removed.Num() > 0)
				{
					Ctx.FlagReconcile(TEXT("a structural change alongside own-line comment groups (box membership is positional)"));
				}

				// Incremental creates append, so only tail creation preserves a boxed run's order.
				if (Match.Created.Num() > 0)
				{
					bool bSeenCreated = false;
					for (const TPair<EScopeBodyKind, int32>& Entry : New.BodyOrder)
					{
						if (Entry.Key != EScopeBodyKind::Bind)
						{
							continue;
						}
						const FDslName& Name = New.Binds[Entry.Value].Name;
						if (Match.CreatedSet.Contains(Name))
						{
							bSeenCreated = true;
						}
						else if (bSeenCreated)
						{
							OutFallbackReason = FString::Printf(
								TEXT("bind '%s' was created ahead of surviving binds alongside own-line comment groups (a granular create cannot reproduce the run's order)"),
								*Name.Value);
							return false;
						}
					}
				}

				// Form movement changes which following binds a header owns, despite producing no node delta.
				bool bMoved = Base.BodyOrder.Num() != New.BodyOrder.Num();
				for (int32 Index = 0; !bMoved && Index < Base.BodyOrder.Num(); ++Index)
				{
					const TPair<EScopeBodyKind, int32>& BaseEntry = Base.BodyOrder[Index];
					const TPair<EScopeBodyKind, int32>& NewEntry = New.BodyOrder[Index];
					if (BaseEntry.Key != NewEntry.Key)
					{
						bMoved = true;
					}
					else if (BaseEntry.Key == EScopeBodyKind::Bind)
					{
						const FDslName& BaseName = Base.Binds[BaseEntry.Value].Name;
						const FDslName* Renamed = Match.RenamedOldToNew.Find(BaseName);
						bMoved = (Renamed != nullptr ? *Renamed : BaseName) != New.Binds[NewEntry.Value].Name;
					}
				}
				if (bMoved)
				{
					Ctx.FlagReconcile(TEXT("a form moved across an own-line comment group (box membership is positional)"));
				}

				/** Position changes can move nodes across geometric box boundaries. Hidden baseline
				 * positions do not count as authored removals. */
				for (const FScopeBind& NewBind : New.Binds)
				{
					const FScopeBind* BaseBind = Base.FindBind(NewBind.Name);
					if (BaseBind == nullptr) { continue; }
					if (HasDuplicateKeyword(*BaseBind->Node, Meta::PosToken)
						|| HasDuplicateKeyword(*NewBind.Node, Meta::PosToken))
					{
						continue;
					}
					const FDslForm* BasePosForm = BaseBind->Node->FindKeywordValue(Meta::PosToken);
					const FDslForm* NewPosForm = NewBind.Node->FindKeywordValue(Meta::PosToken);
					FIntPoint BasePos = FIntPoint::ZeroValue, NewPos = FIntPoint::ZeroValue;
					const bool bBaseHas = BasePosForm != nullptr && Refs::TryParsePosValue(*BasePosForm, BasePos);
					const bool bNewHas = NewPosForm != nullptr && Refs::TryParsePosValue(*NewPosForm, NewPos);
					if ((BasePosForm != nullptr && !bBaseHas) || (NewPosForm != nullptr && !bNewHas))
					{
						continue;
					}
					const bool bPosChanged =
						(bBaseHas != bNewHas && (bNewHas || Ctx.bBaselineHadPositions))
						|| (bBaseHas && bNewHas && BasePos != NewPos);
					if (bPosChanged)
					{
						Ctx.FlagReconcile(FString::Printf(TEXT("bind '%s' changed its position alongside own-line comment groups (box membership is geometric)"), *NewBind.Name.Value));
						break;
					}
				}
			}

			// Bind trailing comments are notes; leading comments are box headers.
			for (const FScopeBind& Bind : New.Binds)
			{
				if (const FScopeBind* BaseBind = Base.FindBind(Bind.Name))
				{
					if (!CommentLinesEqual(BaseBind->Bind->LeadingCommentLines, Bind.Bind->LeadingCommentLines))
					{
						Ctx.FlagReconcile(TEXT("an own-line comment (box header) changed"));
						break;
					}
				}
			}
			// Rename matching ignores comments and metadata, so validate them separately.
			for (const TPair<FDslName, FDslName>& R : Match.RenamedOldToNew)
			{
				const FScopeBind* OldBind = Base.FindBind(R.Key);
				const FScopeBind* NewBind = New.FindBind(R.Value);
				if (!CommentLinesEqual(OldBind->Bind->LeadingCommentLines, NewBind->Bind->LeadingCommentLines))
				{
					Ctx.FlagReconcile(TEXT("an own-line comment (box header) changed"));
				}
				if (!Refs::ResolveNodeNote(OldBind->Node, OldBind->Bind).Equals(
					Refs::ResolveNodeNote(NewBind->Node, NewBind->Bind), ESearchCase::CaseSensitive))
				{
					OutFallbackReason = FString::Printf(TEXT("bind '%s' changed its note across a rename"), *R.Value.Value);
					return false;
				}
				/** Duplicate positions and position changes across a rename require a rebuild; the survivor
				 * loop does not visit renamed binds. */
				if (HasDuplicateKeyword(*OldBind->Node, Meta::PosToken)
					|| HasDuplicateKeyword(*NewBind->Node, Meta::PosToken))
				{
					OutFallbackReason = FString::Printf(TEXT("bind '%s' duplicates :!pos"), *R.Value.Value);
					return false;
				}
				const FDslForm* OldPos = OldBind->Node->FindKeywordValue(Meta::PosToken);
				const FDslForm* NewPos = NewBind->Node->FindKeywordValue(Meta::PosToken);
				const bool bPosChanged = NewPos != nullptr
					? (OldPos == nullptr || !OldPos->Equals(*NewPos))
					: (OldPos != nullptr && Ctx.bBaselineHadPositions);
				if (bPosChanged)
				{
					OutFallbackReason = FString::Printf(TEXT("bind '%s' changed its position across a rename"), *R.Value.Value);
					return false;
				}
				/** Renamed binds bypass the survivor loop, so validate :!pinned here. Absence is
				 * equivalent to false, unlike a hidden :!pos in the session baseline. */
				if (HasDuplicateKeyword(*OldBind->Node, Meta::PinnedToken)
					|| HasDuplicateKeyword(*NewBind->Node, Meta::PinnedToken))
				{
					OutFallbackReason = FString::Printf(TEXT("bind '%s' duplicates :!pinned"), *R.Value.Value);
					return false;
				}
				auto EffectivePinned = [](const FDslForm* Form) -> bool
				{
					return Form != nullptr && Form->Kind == EDslFormKind::Bool && Form->bBoolValue;
				};
				if (EffectivePinned(OldBind->Node->FindKeywordValue(Meta::PinnedToken))
					!= EffectivePinned(NewBind->Node->FindKeywordValue(Meta::PinnedToken)))
				{
					OutFallbackReason = FString::Printf(TEXT("bind '%s' changed :!pinned across a rename"), *R.Value.Value);
					return false;
				}
			}
			{
				TArray<FDslName> BaseOrder, NewOrder;
				TSet<FDslName> Common;
				for (const FScopeBind& Bind : Base.Binds)
				{
					const FDslName* Renamed = Match.RenamedOldToNew.Find(Bind.Name);
					const FDslName Post = Renamed != nullptr ? *Renamed : Bind.Name;
					BaseOrder.Add(Post);
					if (New.BindIndex.Contains(Post)) { Common.Add(Post); }
				}
				for (const FScopeBind& Bind : New.Binds) { NewOrder.Add(Bind.Name); }
				if (OrderChanged(BaseOrder, NewOrder, Common))
				{
					OutFallbackReason = TEXT("structural order changed");
					return false;
				}
			}
			return true;
		}

		bool EmitBindLifecycle(const FScopeDiffContext& Ctx, FDeltaBuckets& Out, FString& OutFallbackReason)
		{
			const FScopeModel& Base = Ctx.Base;
			const FScopeModel& New = Ctx.New;
			const FScopeMatch& Match = Ctx.Match;

			for (const TPair<FDslName, FDslName>& R : Match.RenamedOldToNew)
			{
				const FScopeBind* NewBind = New.FindBind(R.Value);
				FGraphDslDelta D;
				D.Kind = EGraphDslDeltaKind::RenameNode;
				D.Entry = Ctx.EntryName;
				D.EntryHead = Ctx.EntryHead;
				D.NodeId = Base.FindBind(R.Key)->Bind->InternalNodeId;
				D.BindName = R.Value.Value;
				D.Line = NewBind->Bind->Line;
				Out.Renames.Add(MoveTemp(D));
			}

			for (const FDslName& NewName : Match.Created)
			{
				const FScopeBind* Bind = New.FindBind(NewName);
				const FNodeInfo Info = ClassifyNode(*Bind->Node, *Bind->Bind, New.BindNames, Match.RemovedSet, Ctx.ValueFormHeads, Ctx.bWireValueForms);
				if (Info.bSugar)
				{
					OutFallbackReason = FString::Printf(TEXT("new bind '%s' references a removed or unclassifiable node"), *NewName.Value);
					return false;
				}

				if (Info.OpaqueEdges.Num() > 0)
				{
					// Opaque sources require a full rebuild to resolve.
					OutFallbackReason = FString::Printf(TEXT("new bind '%s' wires sources that are not binds"), *NewName.Value);
					return false;
				}

				FGraphDslDelta Create;
				Create.Kind = EGraphDslDeltaKind::CreateNode;
				Create.Entry = Ctx.EntryName;
				Create.EntryHead = Ctx.EntryHead;
				Create.BindName = NewName.Value;
				Create.Form = Info.Stripped;
				// Create carries only the node form, so transfer a bind-level note onto it.
				if (Create.Form.TrailingComment.IsEmpty() && !Bind->Bind->TrailingComment.IsEmpty())
				{
					Create.Form.TrailingComment = Bind->Bind->TrailingComment;
				}
				Create.Line = Bind->Bind->Line;
				Out.Creates.Add(MoveTemp(Create));

				for (const TPair<FDslName, TArray<FEdgeRef>>& Edge : Info.Edges)
				{
					for (const FEdgeRef& Source : Edge.Value)
					{
						FGraphDslDelta C;
						C.Kind = EGraphDslDeltaKind::Connect;
						C.Entry = Ctx.EntryName;
						C.EntryHead = Ctx.EntryHead;
						if (!Match.ResolveNew(Source.SourceNodeName, C.Src))
						{
							OutFallbackReason = FString::Printf(TEXT("new bind '%s' references unknown node '%s'"), *NewName.Value, *Source.SourceNodeName);
							return false;
						}
						C.SrcPin = Source.SourcePin;
						C.Dst = FGraphDslNodeRef::CreatedName(NewName.Value);
						C.DstPin = Edge.Key.Value;
						C.Line = Bind->Bind->Line;
						Out.Connects.Add(MoveTemp(C));
					}
				}
			}

			for (const FDslName& OldName : Match.Removed)
			{
				const FScopeBind* Bind = Base.FindBind(OldName);
				if (Bind->Bind->InternalNodeId.IsEmpty())
				{
					OutFallbackReason = FString::Printf(TEXT("baseline bind '%s' lacks a node id"), *OldName.Value);
					return false;
				}
				FGraphDslDelta D;
				D.Kind = EGraphDslDeltaKind::DeleteNode;
				D.Entry = Ctx.EntryName;
				D.EntryHead = Ctx.EntryHead;
				D.NodeId = Bind->Bind->InternalNodeId;
				D.BindName = OldName.Value;
				D.Line = Bind->Bind->Line;
				Out.Deletes.Add(MoveTemp(D));
			}
			return true;
		}

		// Diff each surviving bind's values, edges, position, and note.
		bool EmitSurvivorDeltas(const FScopeDiffContext& Ctx, FDeltaBuckets& Out, FString& OutFallbackReason)
		{
			const FScopeModel& Base = Ctx.Base;
			const FScopeModel& New = Ctx.New;
			const FScopeMatch& Match = Ctx.Match;

			for (const FScopeBind& NewBind : New.Binds)
			{
				const FScopeBind* BaseBind = Base.FindBind(NewBind.Name);
				if (BaseBind == nullptr) { continue; } // created or renamed-to; handled in lifecycle

				const FString& NodeId = BaseBind->Bind->InternalNodeId;
				if (NodeId.IsEmpty())
				{
					OutFallbackReason = FString::Printf(TEXT("baseline bind '%s' lacks a node id"), *NewBind.Name.Value);
					return false;
				}

				const FNodeInfo BaseInfo = ClassifyNode(*BaseBind->Node, *BaseBind->Bind, Base.BindNames, /*DanglingRefs*/ TSet<FDslName>(), Ctx.ValueFormHeads, Ctx.bWireValueForms);
				const FNodeInfo NewInfo = ClassifyNode(*NewBind.Node, *NewBind.Bind, New.BindNames, Match.RemovedSet, Ctx.ValueFormHeads, Ctx.bWireValueForms);
				if (BaseInfo.bSugar || NewInfo.bSugar)
				{
					OutFallbackReason = FString::Printf(TEXT("bind '%s' has an unclassifiable arg"), *NewBind.Name.Value);
					return false;
				}
				if (!BaseInfo.Type.Equals(NewInfo.Type, ESearchCase::CaseSensitive))
				{
					OutFallbackReason = FString::Printf(TEXT("bind '%s' changed node type"), *NewBind.Name.Value);
					return false;
				}

				// Determining-key changes can reshape the node and therefore require re-lowering.
				TSet<FDslName> AllKeys;
				for (const TPair<FDslName, FDslForm>& KV : BaseInfo.Baked) { AllKeys.Add(KV.Key); }
				for (const TPair<FDslName, FDslForm>& KV : NewInfo.Baked) { AllKeys.Add(KV.Key); }
				for (const FDslName& Key : AllKeys)
				{
					const FDslForm* BaseVal = BaseInfo.Baked.Find(Key);
					const FDslForm* NewVal = NewInfo.Baked.Find(Key);
					const bool bChanged = (BaseVal == nullptr) != (NewVal == nullptr)
						|| (BaseVal != nullptr && NewVal != nullptr && !BaseVal->Equals(*NewVal));
					if (!bChanged) { continue; }

					if (Ctx.IsDeterminingKey(NewInfo.Type, Key.Value))
					{
						OutFallbackReason = FString::Printf(TEXT("bind '%s' changed determining key '%s'"), *NewBind.Name.Value, *Key.Value);
						return false;
					}

					FGraphDslDelta D;
					D.Entry = Ctx.EntryName;
					D.EntryHead = Ctx.EntryHead;
					D.NodeId = NodeId;
					D.BindName = NewBind.Name.Value;
					D.Key = Key.Value;
					D.Line = NewBind.Bind->Line;
					if (NewVal != nullptr)
					{
						D.Kind = EGraphDslDeltaKind::SetValue;
						D.Form = *NewVal;
					}
					else
					{
						D.Kind = EGraphDslDeltaKind::ClearValue;
					}
					Out.Values.Add(MoveTemp(D));
				}

				/** Opaque sources compare verbatim. Any change requires a full rebuild because
				 * incremental operations cannot resolve them. */
				{
					TSet<FDslName> OpaquePins;
					for (const TPair<FDslName, FDslForm>& E : BaseInfo.OpaqueEdges) { OpaquePins.Add(E.Key); }
					for (const TPair<FDslName, FDslForm>& E : NewInfo.OpaqueEdges) { OpaquePins.Add(E.Key); }
					for (const FDslName& Pin : OpaquePins)
					{
						const FDslForm* BaseOpaque = BaseInfo.OpaqueEdges.Find(Pin);
						const FDslForm* NewOpaque = NewInfo.OpaqueEdges.Find(Pin);
						if (BaseOpaque == nullptr || NewOpaque == nullptr
							|| !BaseOpaque->Equals(*NewOpaque, /*bIgnoreMetaKeywords*/ false)
							|| BaseInfo.Edges.Contains(Pin) || NewInfo.Edges.Contains(Pin))
						{
							OutFallbackReason = FString::Printf(
								TEXT("bind '%s' changed a reference on pin '%s' that names sources other than binds"),
								*NewBind.Name.Value, *Pin.Value);
							return false;
						}
					}
				}

				// Compare baseline sources after renaming so endpoint renames do not churn edges.
				TSet<FDslName> AllPins;
				for (const TPair<FDslName, TArray<FEdgeRef>>& E : BaseInfo.Edges) { AllPins.Add(E.Key); }
				for (const TPair<FDslName, TArray<FEdgeRef>>& E : NewInfo.Edges) { AllPins.Add(E.Key); }
				for (const FDslName& Pin : AllPins)
				{
					// A pin's sources compare post-rename; classification guarantees list uniqueness.
					TArray<FEdgeRef> BaseSources;
					if (const TArray<FEdgeRef>* Found = BaseInfo.Edges.Find(Pin))
					{
						for (const FEdgeRef& Source : *Found) { BaseSources.Add(Match.RemapBaseEdge(Source)); }
					}
					const TArray<FEdgeRef>* NewSources = NewInfo.Edges.Find(Pin);
					const TArray<FEdgeRef> Empty;
					const TArray<FEdgeRef>& NewList = NewSources != nullptr ? *NewSources : Empty;
					if (BaseSources == NewList) { continue; }

					/** A dialect may read a bare symbol and a wire list differently on one key (a
					 * baked property value vs its override pin), so spelling changes re-lower. */
					if (BaseSources.Num() > 0 && NewList.Num() > 0
						&& BaseInfo.WireSpelledPins.Contains(Pin) != NewInfo.WireSpelledPins.Contains(Pin))
					{
						OutFallbackReason = FString::Printf(TEXT("bind '%s' changed pin '%s' between a bare reference and a wire list"), *NewBind.Name.Value, *Pin.Value);
						return false;
					}

					/** Fan-in wiring order is the pin's connection order and incremental connects only
					 * append: survivors must keep their base order and additions must trail. */
					{
						TArray<FEdgeRef> Expected;
						for (const FEdgeRef& Source : BaseSources)
						{
							if (NewList.Contains(Source)) { Expected.Add(Source); }
						}
						for (const FEdgeRef& Source : NewList)
						{
							if (!BaseSources.Contains(Source)) { Expected.Add(Source); }
						}
						if (Expected != NewList)
						{
							OutFallbackReason = FString::Printf(TEXT("bind '%s' changed the source order on pin '%s' (fan-in order is wiring order)"), *NewBind.Name.Value, *Pin.Value);
							return false;
						}
					}

					for (const FEdgeRef& Source : BaseSources)
					{
						if (NewList.Contains(Source)) { continue; }
						// Disconnects target the original baseline name, before rename remapping.
						FString BaselineName = Source.SourceNodeName;
						if (const FDslName* OldName = Match.RenamedNewToOld.Find(FDslName(BaselineName)))
						{
							BaselineName = OldName->Value;
						}
						FGraphDslDelta D;
						D.Kind = EGraphDslDeltaKind::Disconnect;
						D.Entry = Ctx.EntryName;
						D.EntryHead = Ctx.EntryHead;
						if (!Match.ResolveBase(Base, BaselineName, D.Src))
						{
							OutFallbackReason = FString::Printf(TEXT("bind '%s' has an edge from unknown node '%s'"), *NewBind.Name.Value, *Source.SourceNodeName);
							return false;
						}
						D.SrcPin = Source.SourcePin;
						D.Dst = FGraphDslNodeRef::BaselineId(NodeId);
						D.DstPin = Pin.Value;
						D.Line = NewBind.Bind->Line;
						Out.Disconnects.Add(MoveTemp(D));
					}
					for (const FEdgeRef& Source : NewList)
					{
						if (BaseSources.Contains(Source)) { continue; }
						FGraphDslDelta D;
						D.Kind = EGraphDslDeltaKind::Connect;
						D.Entry = Ctx.EntryName;
						D.EntryHead = Ctx.EntryHead;
						if (!Match.ResolveNew(Source.SourceNodeName, D.Src))
						{
							OutFallbackReason = FString::Printf(TEXT("bind '%s' has an edge from unknown node '%s'"), *NewBind.Name.Value, *Source.SourceNodeName);
							return false;
						}
						D.SrcPin = Source.SourcePin;
						D.Dst = FGraphDslNodeRef::BaselineId(NodeId);
						D.DstPin = Pin.Value;
						D.Line = NewBind.Bind->Line;
						Out.Connects.Add(MoveTemp(D));
					}
				}

				// Removing a displayed position requests auto-layout, which incremental operations cannot express.
				if (BaseInfo.bHasPos && !NewInfo.bHasPos && Ctx.bBaselineHadPositions)
				{
					OutFallbackReason = FString::Printf(TEXT("bind '%s' removed its position"), *NewBind.Name.Value);
					return false;
				}
				const bool bPosChanged =
					(BaseInfo.bHasPos != NewInfo.bHasPos && (NewInfo.bHasPos || Ctx.bBaselineHadPositions))
					|| (BaseInfo.bHasPos && NewInfo.bHasPos && BaseInfo.Pos != NewInfo.Pos);
				if (bPosChanged && NewInfo.bHasPos)
				{
					FGraphDslDelta D;
					D.Kind = EGraphDslDeltaKind::SetPosition;
					D.Entry = Ctx.EntryName;
					D.EntryHead = Ctx.EntryHead;
					D.NodeId = NodeId;
					D.BindName = NewBind.Name.Value;
					D.Position = NewInfo.Pos;
					D.Line = NewBind.Bind->Line;
					Out.Values.Add(MoveTemp(D));
				}

				if (!BaseInfo.Note.Equals(NewInfo.Note, ESearchCase::CaseSensitive))
				{
					FGraphDslDelta D;
					D.Kind = EGraphDslDeltaKind::SetNote;
					D.Entry = Ctx.EntryName;
					D.EntryHead = Ctx.EntryHead;
					D.NodeId = NodeId;
					D.BindName = NewBind.Name.Value;
					D.Text = NewInfo.Note;
					D.Line = NewBind.Bind->Line;
					Out.Values.Add(MoveTemp(D));
				}

				// Absent is always effectively unpinned; compare the defaulted value, not presence.
				if (BaseInfo.Pinned.Get(false) != NewInfo.Pinned.Get(false))
				{
					FGraphDslDelta D;
					D.Kind = EGraphDslDeltaKind::SetNotePinned;
					D.Entry = Ctx.EntryName;
					D.EntryHead = Ctx.EntryHead;
					D.NodeId = NodeId;
					D.BindName = NewBind.Name.Value;
					D.bPinned = NewInfo.Pinned.Get(false);
					D.Line = NewBind.Bind->Line;
					Out.Values.Add(MoveTemp(D));
				}
			}
			return true;
		}

	}

	bool DiffScope(
		const FString& EntryName,
		const FString& EntryHead,
		const FScopeModel& Base,
		const FScopeModel& New,
		const TArray<FString>& ValueFormHeads,
		TFunctionRef<bool(const FString& NodeType, const FString& Key)> IsDeterminingKey,
		bool bBaselineHadPositions,
		bool bExecStatementBodies,
		bool bWireValueForms,
		FDeltaBuckets& OutBuckets,
		FGraphDslEntryReconcile& OutReconcile,
		bool& bOutNeedsReconcile,
		FString& OutFallbackReason)
	{
		bOutNeedsReconcile = false;
		FScopeDiffContext Ctx{
			EntryName, EntryHead, Base, New, ValueFormHeads, IsDeterminingKey, bBaselineHadPositions,
			AnyCommentGroups(Base) || AnyCommentGroups(New), bExecStatementBodies, bWireValueForms };
		if (!BuildMatch(Ctx, OutFallbackReason)) { return false; }
		if (!CheckStatementGuards(Ctx, OutFallbackReason)) { return false; }
		if (Ctx.bExecStatementBodies && !CheckExecOrderGuards(Ctx, OutFallbackReason)) { return false; }
		if (!CheckScopeGuards(Ctx, OutFallbackReason)) { return false; }
		if (!EmitBindLifecycle(Ctx, OutBuckets, OutFallbackReason)) { return false; }
		if (!EmitSurvivorDeltas(Ctx, OutBuckets, OutFallbackReason)) { return false; }
		if (Ctx.bNeedsReconcile)
		{
			// Reconciliation needs live IDs for survivors and tagged names for new nodes.
			bOutNeedsReconcile = true;
			OutReconcile.Entry = EntryName;
			OutReconcile.EntryHead = EntryHead;
			OutReconcile.Reason = Ctx.ReconcileReason;
			for (const FScopeBind& Bind : New.Binds)
			{
				FGraphDslNodeRef Ref;
				if (Ctx.Match.ResolveNew(Bind.Name.Value, Ref))
				{
					OutReconcile.BindRefs.Add(Bind.Name.Value, Ref);
				}
			}
		}
		return true;
	}
}
