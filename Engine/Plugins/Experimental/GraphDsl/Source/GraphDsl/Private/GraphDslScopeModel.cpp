// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDslScopeModel.h"

#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslRefs.h"

namespace UE::GraphDsl::Private
{
	namespace
	{
		const TCHAR* const BindHead = TEXT("bind");
		const TCHAR* const WireHead = TEXT("wire");

		// Planner classification uses the same case-sensitive heads as a full rebuild.
		bool HeadIs(const FDslForm& Form, const TCHAR* Head)
		{
			return Form.Head().Equals(Head, ESearchCase::CaseSensitive);
		}

		FString BindNameOf(const FDslForm& Form)
		{
			if (HeadIs(Form, BindHead) && Form.Items.Num() >= 2
				&& Form.Items[1].Kind == EDslFormKind::Symbol && !Form.Items[1].IsKeyword())
			{
				return Form.Items[1].StringValue;
			}
			return FString();
		}

		const FDslForm* NodeFormOf(const FDslForm& Bind)
		{
			if (Bind.Items.Num() == 3 && Bind.Items[2].Kind == EDslFormKind::List)
			{
				return &Bind.Items[2];
			}
			return nullptr;
		}
	}

	bool FormReferencesAnyName(const FDslForm& Form, const TSet<FDslName>& Names, FString* OutMatched)
	{
		if (Names.Num() == 0)
		{
			return false;
		}
		// External and local spellings both count because either may require a rebuild.
		if (Refs::MatchesAnyName(Form, Names))
		{
			if (OutMatched != nullptr)
			{
				FString NodePart, PinPart;
				Refs::SplitDottedRef(Form.StringValue, NodePart, PinPart);
				*OutMatched = NodePart;
			}
			return true;
		}
		for (const FDslForm& Item : Form.Items)
		{
			if (FormReferencesAnyName(Item, Names, OutMatched))
			{
				return true;
			}
		}
		return false;
	}

	bool CommentLinesEqual(const TArray<FString>& A, const TArray<FString>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			if (!A[Index].Equals(B[Index], ESearchCase::CaseSensitive))
			{
				return false;
			}
		}
		return true;
	}

	bool CommentsEqualShallow(const FDslForm& A, const FDslForm& B)
	{
		return A.TrailingComment.Equals(B.TrailingComment, ESearchCase::CaseSensitive)
			&& CommentLinesEqual(A.LeadingCommentLines, B.LeadingCommentLines);
	}

	bool FormCommentsEqual(const FDslForm& A, const FDslForm& B)
	{
		if (!CommentsEqualShallow(A, B) || A.Items.Num() != B.Items.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Items.Num(); ++Index)
		{
			if (!FormCommentsEqual(A.Items[Index], B.Items[Index]))
			{
				return false;
			}
		}
		return true;
	}

	bool FormIdenticalWithComments(const FDslForm& A, const FDslForm& B)
	{
		return A.Equals(B, /*bIgnoreMetaKeywords*/ false) && FormCommentsEqual(A, B);
	}

	bool LeadingCommentsEqual(const FDslForm& A, const FDslForm& B)
	{
		if (!CommentLinesEqual(A.LeadingCommentLines, B.LeadingCommentLines) || A.Items.Num() != B.Items.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Items.Num(); ++Index)
		{
			if (!LeadingCommentsEqual(A.Items[Index], B.Items[Index]))
			{
				return false;
			}
		}
		return true;
	}

	bool TrailingCommentsEqual(const FDslForm& A, const FDslForm& B)
	{
		if (!A.TrailingComment.Equals(B.TrailingComment, ESearchCase::CaseSensitive) || A.Items.Num() != B.Items.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Items.Num(); ++Index)
		{
			if (!TrailingCommentsEqual(A.Items[Index], B.Items[Index]))
			{
				return false;
			}
		}
		return true;
	}

	bool HasDuplicateKeyword(const FDslForm& Form, const TCHAR* Keyword)
	{
		int32 Count = 0;
		for (const FDslForm& Item : Form.Items)
		{
			// Metadata matching is case-insensitive in both incremental edits and full rebuilds.
			if (Item.Kind == EDslFormKind::Symbol && Item.StringValue == Keyword && ++Count > 1)
			{
				return true;
			}
		}
		return false;
	}

	namespace
	{
		/** Recursively detects external names used as values. External keyword forms label fields and
		 * are not themselves references. */
		bool FormReferencesExternalName(const FDslForm& Form)
		{
			if (Form.Kind == EDslFormKind::Symbol)
			{
				return Form.bExternalName && !Form.IsKeyword();
			}
			for (const FDslForm& Item : Form.Items)
			{
				if (FormReferencesExternalName(Item))
				{
					return true;
				}
			}
			return false;
		}

		// Domain-declared literal head with exact or trailing-colon prefix matching.
		bool MatchesValueFormHead(const FString& Head, const TArray<FString>& ValueFormHeads)
		{
			for (const FString& ValueHead : ValueFormHeads)
			{
				const bool bMatch = ValueHead.EndsWith(TEXT(":"))
					? Head.StartsWith(ValueHead, ESearchCase::CaseSensitive)
					: Head.Equals(ValueHead, ESearchCase::CaseSensitive);
				if (bMatch)
				{
					return true;
				}
			}
			return false;
		}
	}

	FNodeInfo ClassifyNode(
		const FDslForm& NodeForm,
		const FDslForm& BindForm,
		const TSet<FDslName>& Scope,
		const TSet<FDslName>& DanglingRefs,
		const TArray<FString>& ValueFormHeads,
		bool bWireValueForms)
	{
		FNodeInfo Info;
		Info.Type = NodeForm.Head();
		Info.Note = Refs::ResolveNodeNote(&NodeForm, &BindForm);

		// Rebuild the creation form without edge arguments.
		Info.Stripped = NodeForm;
		Info.Stripped.Items.Reset();
		if (NodeForm.Items.Num() > 0)
		{
			Info.Stripped.Items.Add(NodeForm.Items[0]); // the head symbol
		}

		/** A map cannot preserve repeated occurrences of the same key. One literal plus one wire list
		 * remains valid because they represent a property and its override pin in separate maps. */
		auto IsDuplicateBaked = [&Info](const FDslName& Key) -> bool
		{
			if (Info.Baked.Contains(Key))
			{
				Info.bSugar = true;
				return true;
			}
			return false;
		};
		auto IsDuplicateEdge = [&Info](const FDslName& Key) -> bool
		{
			if (Info.Edges.Contains(Key) || Info.OpaqueEdges.Contains(Key))
			{
				Info.bSugar = true;
				return true;
			}
			return false;
		};

		// Classifies one (wire Ref...) value; unresolved non-node sources remain opaque.
		enum class EWireKind : uint8 { Sugar, BindEdges, Opaque };
		auto ClassifyWire = [&Scope, &DanglingRefs](const FDslForm& Value, TArray<FEdgeRef>& OutRefs) -> EWireKind
		{
			if (Value.Items.Num() < 2)
			{
				return EWireKind::Sugar; // A full rebuild rejects an empty wire list.
			}
			bool bAllBinds = true;
			for (int32 RefIndex = 1; RefIndex < Value.Items.Num(); ++RefIndex)
			{
				const FDslForm& Ref = Value.Items[RefIndex];
				if (Ref.Kind != EDslFormKind::Symbol || Ref.IsKeyword())
				{
					return EWireKind::Sugar; // A full rebuild rejects a non-name source.
				}
				FString NodePart, PinPart;
				Refs::SplitDottedRef(Ref.StringValue, NodePart, PinPart);
				if (DanglingRefs.Contains(FDslName(NodePart)))
				{
					return EWireKind::Sugar; // names a removed baseline node
				}
				if (!Refs::IsPlainNodeRef(Ref, Scope))
				{
					/** External names, parameters, input pins, and reroutes require a full rebuild.
					 * Keep the list opaque so any later change triggers a rebuild. */
					bAllBinds = false;
					continue;
				}
				const FEdgeRef Edge{ NodePart, PinPart };
				if (OutRefs.Contains(Edge))
				{
					return EWireKind::Sugar; // a repeated source has ambiguous occurrence semantics
				}
				OutRefs.Add(Edge);
			}
			return bAllBinds ? EWireKind::BindEdges : EWireKind::Opaque;
		};

		int32 PositionalIndex = 0;
		bool bSeenKeyword = false;
		for (int32 Index = 1; Index < NodeForm.Items.Num(); ++Index)
		{
			const FDslForm& Item = NodeForm.Items[Index];
			if (Item.IsKeyword())
			{
				bSeenKeyword = true;
				const FDslForm* Value = (Index + 1 < NodeForm.Items.Num()) ? &NodeForm.Items[Index + 1] : nullptr;
				if (Value == nullptr)
				{
					Info.bSugar = true;
					break;
				}
				const FDslName Key(Item.KeywordBody());
				// Numeric pin names collide with the positional-edge keyspace.
				{
					bool bAllDigits = !Key.Value.IsEmpty();
					for (int32 CharIndex = 0; bAllDigits && CharIndex < Key.Value.Len(); ++CharIndex)
					{
						bAllDigits = Key.Value[CharIndex] >= TEXT('0') && Key.Value[CharIndex] <= TEXT('9');
					}
					if (bAllDigits)
					{
						Info.bSugar = true;
					}
				}
				bool bKeepInStripped = true;
				if (Item.StringValue == Meta::PosToken)
				{
					// Use the same coercion as Lower; duplicate positions have ambiguous occurrence semantics.
					if (Info.bHasPos)
					{
						Info.bSugar = true;
					}
					else if (Refs::TryParsePosValue(*Value, Info.Pos))
					{
						Info.bHasPos = true;
					}
					else
					{
						Info.bSugar = true;
					}
				}
				else if (Item.StringValue == Meta::PinnedToken)
				{
					// Like :!pos, repeated :!pinned values have ambiguous occurrence semantics.
					if (Info.Pinned.IsSet())
					{
						Info.bSugar = true;
					}
					else if (Value->Kind == EDslFormKind::Bool)
					{
						Info.Pinned = Value->bBoolValue;
					}
					else
					{
						Info.bSugar = true;
					}
				}
				else if (Item.IsMetaKeyword())
				{
					Info.bSugar = true;
				}
				else if (Value->Kind == EDslFormKind::Symbol && !Value->IsKeyword())
				{
					/** A bare symbol names a live bind, a removed bind, or a literal value. External names
					 * require graph lookup, so they remain opaque: unchanged references stay incremental,
					 * while changed references trigger a rebuild. */
					FString NodePart, PinPart;
					Refs::SplitDottedRef(Value->StringValue, NodePart, PinPart);
					if (Value->bExternalName)
					{
						if (DanglingRefs.Contains(FDslName(NodePart)))
						{
							Info.bSugar = true;
						}
						else if (!IsDuplicateEdge(Key))
						{
							Info.OpaqueEdges.Add(Key, *Value);
						}
						bKeepInStripped = false; // an edge arg never rides on the create form
					}
					else if (Refs::IsPlainNodeRef(*Value, Scope))
					{
						if (!IsDuplicateEdge(Key))
						{
							Info.Edges.Add(Key, { FEdgeRef{ NodePart, PinPart } });
						}
						bKeepInStripped = false; // an edge arg never rides on the create form
					}
					else if (DanglingRefs.Contains(FDslName(NodePart)))
					{
						Info.bSugar = true;
					}
					else if (!IsDuplicateBaked(Key))
					{
						Info.Baked.Add(Key, *Value);
					}
				}
				else if (Value->Kind == EDslFormKind::List && HeadIs(*Value, WireHead))
				{
					// Explicit edge lists are classifiable only for dialects that lower them.
					TArray<FEdgeRef> WireRefs;
					const EWireKind Wire = bWireValueForms ? ClassifyWire(*Value, WireRefs) : EWireKind::Sugar;
					if (Wire == EWireKind::Sugar)
					{
						Info.bSugar = true;
					}
					else if (!IsDuplicateEdge(Key))
					{
						Info.WireSpelledPins.Add(Key);
						if (Wire == EWireKind::BindEdges)
						{
							Info.Edges.Add(Key, MoveTemp(WireRefs));
						}
						else
						{
							Info.OpaqueEdges.Add(Key, *Value);
						}
					}
					bKeepInStripped = false; // an edge arg never rides on the create form
				}
				else if (Value->Kind == EDslFormKind::List)
				{
					/** Only declared value forms and tuples without references are safe baked literals.
					 * An external name anywhere inside makes the value a lookup. */
					const FString ValueHead = Value->Head();
					if ((!ValueHead.IsEmpty() && !MatchesValueFormHead(ValueHead, ValueFormHeads))
						|| FormReferencesExternalName(*Value)
						|| FormReferencesAnyName(*Value, Scope)
						|| FormReferencesAnyName(*Value, DanglingRefs))
					{
						Info.bSugar = true;
					}
					else if (!IsDuplicateBaked(Key))
					{
						Info.Baked.Add(Key, *Value);
					}
				}
				else if (!IsDuplicateBaked(Key))
				{
					Info.Baked.Add(Key, *Value);
				}
				if (bKeepInStripped)
				{
					Info.Stripped.Items.Add(Item);
					Info.Stripped.Items.Add(*Value);
				}
				++Index; // consume the value
			}
			else if (bSeenKeyword)
			{
				// A full rebuild rejects positional arguments after keywords.
				Info.bSugar = true;
			}
			else
			{
				// Only plain references and external names support incremental positional edits.
				const FDslName Key(FString::FromInt(PositionalIndex));
				if (Refs::IsPlainNodeRef(Item, Scope))
				{
					if (!IsDuplicateEdge(Key))
					{
						FString NodePart, PinPart;
						Refs::SplitDottedRef(Item.StringValue, NodePart, PinPart);
						Info.Edges.Add(Key, { FEdgeRef{ NodePart, PinPart } });
					}
				}
				else if (Item.Kind == EDslFormKind::Symbol && !Item.IsKeyword() && Item.bExternalName)
				{
					// Keep an external positional reference opaque, like the same reference under a keyword.
					FString NodePart, PinPart;
					Refs::SplitDottedRef(Item.StringValue, NodePart, PinPart);
					if (DanglingRefs.Contains(FDslName(NodePart)))
					{
						Info.bSugar = true;
					}
					else if (!IsDuplicateEdge(Key))
					{
						Info.OpaqueEdges.Add(Key, Item);
					}
				}
				else
				{
					Info.bSugar = true;
				}
				++PositionalIndex;
			}
		}
		return Info;
	}

	bool FScopeModel::Build(const TArray<const FDslForm*>& Forms, const TSet<FDslName>& StatementHeads, bool bExecStatementBodies, FScopeModel& Out, FString& OutReason)
	{
		auto AddStatement = [&Out](const FDslForm* Form)
		{
			Out.BodyOrder.Emplace(EScopeBodyKind::Statement, Out.Statements.Num());
			Out.Statements.Add(FScopeStatement{ Form });
		};

		for (const FDslForm* Form : Forms)
		{
			const FString Name = BindNameOf(*Form);
			if (Name.IsEmpty() && HeadIs(*Form, BindHead) && Form->Items.Num() >= 2
				&& Form->Items[1].Kind == EDslFormKind::List)
			{
				/** Tuple binds remain opaque, but their target names still enter BindNames. Later
				 * references then classify as connections and safely force a rebuild because tuple
				 * targets have no independently addressable node IDs. */
				for (const FDslForm& Target : Form->Items[1].Items)
				{
					if (Target.Kind == EDslFormKind::Symbol && !Target.IsKeyword())
					{
						Out.BindNames.Add(FDslName(Target.StringValue));
					}
				}
			}
			if (!Name.IsEmpty())
			{
				if (NodeFormOf(*Form) == nullptr)
				{
					// Execution-continuation binds are opaque statements; other dialects require the exact bind shape.
					if (bExecStatementBodies)
					{
						AddStatement(Form);
						continue;
					}
					OutReason = FString::Printf(TEXT("bind '%s' is malformed"), *Name);
					return false;
				}
				const FDslName Key(Name);
				if (Out.BindIndex.Contains(Key))
				{
					OutReason = FString::Printf(TEXT("duplicate bind name '%s'"), *Name);
					return false;
				}
				Out.BindIndex.Add(Key, Out.Binds.Num());
				Out.BindNames.Add(Key);
				Out.BodyOrder.Emplace(EScopeBodyKind::Bind, Out.Binds.Num());
				Out.Binds.Add(FScopeBind{ Key, Form, NodeFormOf(*Form) });
			}
			else if (StatementHeads.Contains(FDslName(Form->Head())))
			{
				// Domain statements are opaque; any change escalates.
				AddStatement(Form);
			}
			else if (bExecStatementBodies)
			{
				// Exec statements are opaque; sequence changes require a rebuild.
				AddStatement(Form);
			}
			else
			{
				OutReason = FString::Printf(TEXT("unclassifiable top-level form '%s'"),
					Form->Head().IsEmpty() ? TEXT("(non-list)") : *Form->Head());
				return false;
			}
		}
		return true;
	}
}
