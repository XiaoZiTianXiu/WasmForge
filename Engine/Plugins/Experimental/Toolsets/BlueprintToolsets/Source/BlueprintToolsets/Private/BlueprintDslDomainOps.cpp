// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslDomain.h"

#include "BlueprintDslDomainInternal.h"
#include "BlueprintDslGraphForms.h"
#include "BlueprintDslLayout.h"
#include "BlueprintDslLower.h"
#include "BlueprintDslOps.h"
#include "BlueprintDslRaise.h"
#include "BlueprintDslShared.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraphNode_Comment.h"
#include "GraphDsl/DslCommentRuns.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslRefs.h"
#include "GraphDsl/DslValueForms.h"
#include "K2Node_Composite.h"
#include "K2Node_MathExpression.h"
#include "K2Node_Tunnel.h"

// The granular tier: per-delta edits that return NotImplemented whenever full lowering is safer.

namespace UE::GraphDsl::BlueprintDsl
{
	namespace
	{
		// Object-path node IDs may change during compilation without changing the DSL text.
		constexpr UE::GraphDsl::Granular::EUnresolvedIdPolicy UnresolvedIdPolicy =
			UE::GraphDsl::Granular::EUnresolvedIdPolicy::Escalate;

		UEdGraphNode* FindNodeById(FBlueprintDslOps& Ops, UObject* Asset, const FString& NodeId)
		{
			for (const FBlueprintDslGraphInfo& Info : Ops.GetGraphInfos(Asset))
			{
				for (UEdGraphNode* Node : Ops.GetNodes(Info.Graph))
				{
					// Object paths compare case-sensitively (FString's default == does not).
					if (Node && Node->GetPathName().Equals(NodeId, ESearchCase::CaseSensitive))
					{
						return Node;
					}
				}
			}
			return nullptr;
		}

		// Resolve an entry to one graph. An unscoped event/function name collision is ambiguous.
		UEdGraph* GraphForEntry(FBlueprintDslOps& Ops, UObject* Asset, const FString& Scope, const FString& Entry)
		{
			if (!Scope.IsEmpty())
			{
				const TArray<FString> Segments = Names::SplitScopeSegments(Scope);
				TArray<TPair<UEdGraph*, FString>> Targets;
				FGraphDslError Discard;
				// An empty first segment resolves to every graph; re-encode for the nested resolve.
				if (!ResolveScope(Ops, Asset, Names::EncodeScopeSegment(Segments[0]), Targets, Discard) || Targets.Num() != 1)
				{
					return nullptr;
				}
				return Targets[0].Key;
			}
			const FString& Name = Entry;
			const TArray<FBlueprintDslGraphInfo> Infos = Ops.GetGraphInfos(Asset);
			UEdGraph* EventGraph = FindEntryGraphIn(Ops, Infos, Name);
			UEdGraph* FnGraph = FindFunctionGraphIn(Ops, Infos, Name);
			if (EventGraph && FnGraph && EventGraph != FnGraph)
			{
				return nullptr;
			}
			return EventGraph ? EventGraph : FnGraph;
		}

		// Capture input and output names separately to detect node reshaping.
		TPair<TArray<FString>, TArray<FString>> PinNamesOf(FBlueprintDslOps& Ops, UEdGraphNode* Node)
		{
			const FBlueprintDslNodeInfo Info = Ops.GetNodeInfo(Node);
			TPair<TArray<FString>, TArray<FString>> Names;
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				Names.Key.Add(Pin.Name);
			}
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				Names.Value.Add(Pin.Name);
			}
			return Names;
		}

		// Pin names are case-sensitive.
		bool SamePinNames(const TPair<TArray<FString>, TArray<FString>>& A, const TPair<TArray<FString>, TArray<FString>>& B)
		{
			auto SameList = [](const TArray<FString>& L, const TArray<FString>& R)
			{
				if (L.Num() != R.Num())
				{
					return false;
				}
				for (int32 Index = 0; Index < L.Num(); ++Index)
				{
					if (!L[Index].Equals(R[Index], ESearchCase::CaseSensitive))
					{
						return false;
					}
				}
				return true;
			};
			return SameList(A.Key, B.Key) && SameList(A.Value, B.Value);
		}

		bool HasExecPins(const FBlueprintDslNodeInfo& Info)
		{
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				if (IsExecPin(Pin))
				{
					return true;
				}
			}
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				if (IsExecPin(Pin))
				{
					return true;
				}
			}
			return false;
		}

		// Symbols, lists, and arrays cannot be assigned directly to pins.
		TOptional<FString> LiteralPinText(const FDslForm& Value)
		{
			if (Value.Kind == EDslFormKind::Bool || Value.Kind == EDslFormKind::Int || Value.Kind == EDslFormKind::Float)
			{
				return FormatLiteral(Value);
			}
			if (Value.Kind == EDslFormKind::String)
			{
				return Value.StringValue;
			}
			return TOptional<FString>();
		}

		bool IsAllAsciiDigits(const FString& Token)
		{
			if (Token.IsEmpty())
			{
				return false;
			}
			for (const TCHAR Char : Token)
			{
				if (Char < TEXT('0') || Char > TEXT('9'))
				{
					return false;
				}
			}
			return true;
		}

		// Decimal tokens are positional data-input indices. Numeric names and self pins are ambiguous.
		const FBlueprintDslPinInfo* ResolveInputPin(const FBlueprintDslNodeInfo& Info, const FString& PinToken)
		{
			const TArray<const FBlueprintDslPinInfo*> Pins = DataIns(Info);
			const FString& Token = PinToken;
			if (IsAllAsciiDigits(Token))
			{
				for (const FBlueprintDslPinInfo* Pin : Pins)
				{
					if (Pin->Name.Equals(Token, ESearchCase::CaseSensitive))
					{
						return nullptr; // Numeric pin name or positional index.
					}
				}
				if (!Pins.IsEmpty() && Names::EqualsNoCase(Pins[0]->Name, TEXT("self")))
				{
					return nullptr;
				}
				// Strip leading zeros before bounding the conversion to int32.
				int32 FirstDigit = 0;
				while (FirstDigit < Token.Len() - 1 && Token[FirstDigit] == TEXT('0'))
				{
					++FirstDigit;
				}
				const FString Digits = Token.Mid(FirstDigit);
				if (Digits.Len() > 9)
				{
					return nullptr;
				}
				const int32 Index = FCString::Atoi(*Digits);
				return Index < Pins.Num() ? Pins[Index] : nullptr;
			}
			for (const FBlueprintDslPinInfo* Pin : Pins)
			{
				if (Pin->Name.Equals(Token, ESearchCase::CaseSensitive))
				{
					return Pin;
				}
			}
			return nullptr;
		}

		// A bare reference is unambiguous only for a node with one data output.
		const FBlueprintDslPinInfo* ResolveSourcePin(const FBlueprintDslNodeInfo& Info, const FString& PinToken)
		{
			if (!PinToken.IsEmpty())
			{
				return nullptr;
			}
			const TArray<const FBlueprintDslPinInfo*> Outs = DataOuts(Info);
			return Outs.Num() == 1 ? Outs[0] : nullptr;
		}
	}

	EGraphDslOpResult FBlueprintDslDomain::CreateNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& BindName, const FDslForm& NodeForm, FString& OutNodeId, FGraphDslError& OutError)
	{
		FBlueprintDslOps* Ops = GranularOps(Asset);
		if (!Ops)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		UEdGraph* Graph = GraphForEntry(*Ops, Asset, Ctx.Scope, Ctx.Entry);
		if (!Graph)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		// Argument comments require full lowering.
		const FDslForm& Form = NodeForm;
		if (IsArrayForm(Form))
		{
			return EGraphDslOpResult::NotImplemented;
		}
		if (!IsListForm(Form) || Form.Items.IsEmpty() || !IsSymbolForm(Form.Items[0])
			|| Form.Items[0].StringValue.StartsWith(TEXT(":"), ESearchCase::CaseSensitive))
		{
			return EGraphDslOpResult::NotImplemented;
		}
		const FString TypeId = Form.Items[0].StringValue;
		if (IsSugarCallHead(TypeId) || TypeId.StartsWith(TEXT("."), ESearchCase::CaseSensitive))
		{
			return EGraphDslOpResult::NotImplemented;
		}
		// Bind-level trailing comments are attached to the create form.
		TOptional<FString> Note;
		if (!Form.TrailingComment.IsEmpty())
		{
			Note = Refs::ResolveNodeNote(&Form, nullptr);
		}

		// Granular creation accepts keyword literals and :!pos only.
		TArray<TPair<FString, FString>> Literals;
		TOptional<FIntPoint> Pos;
		for (int32 Index = 1; Index < Form.Items.Num(); Index += 2)
		{
			const FDslForm& Arg = Form.Items[Index];
			if (!IsSymbolForm(Arg) || !Arg.StringValue.StartsWith(TEXT(":"), ESearchCase::CaseSensitive)
				|| Index + 1 >= Form.Items.Num())
			{
				return EGraphDslOpResult::NotImplemented;
			}
			const FString Key = Arg.KeywordBody();
			const FDslForm& Value = Form.Items[Index + 1];
			if (Arg.StringValue.Equals(UE::GraphDsl::Meta::PosToken, ESearchCase::IgnoreCase))
			{
				// :!pos requires an [x y] array whose values fit int32.
				FIntPoint Parsed;
				if (!Refs::TryParsePosValue(Value, Parsed))
				{
					return EGraphDslOpResult::NotImplemented;
				}
				Pos = Parsed;
			}
			else if (Key.StartsWith(TEXT("!"), ESearchCase::CaseSensitive))
			{
				return EGraphDslOpResult::NotImplemented;
			}
			else
			{
				const TOptional<FString> Text = LiteralPinText(Value);
				if (!Text.IsSet())
				{
					return EGraphDslOpResult::NotImplemented;
				}
				Literals.Emplace(Key, Text.GetValue());
			}
		}

		// Execution wiring is encoded by statement order and requires full lowering.
		const FBlueprintDslNodeInfoResult TypePins = Ops->GetNodeTypePins(Graph, TypeId);
		if (!TypePins.bSuccess || HasExecPins(TypePins.NodeInfo))
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Unpinned nodes are placed after connections reveal their upstream anchors.
		const FBlueprintDslNodeResult Created = Ops->CreateNode(
			Graph, TypeId, Pos.IsSet() ? Pos.GetValue() : FIntPoint::ZeroValue);
		if (!Created.bSuccess || !Created.Node)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		// Remove a partially configured node when this operation requests full lowering.
		UE::GraphDsl::Granular::FScopedOpCleanup DeleteHalfMade(
			[Ops, Node = Created.Node]() { Ops->DeleteNode(Node); });
		const FBlueprintDslNodeInfo NodeInfo = Ops->GetNodeInfo(Created.Node);
		// Duplicate case-sensitive pin names keep the last pin.
		TMap<FDslName, const FBlueprintDslPinInfo*> PinByName;
		for (const FBlueprintDslPinInfo* Pin : DataIns(NodeInfo))
		{
			PinByName.Add(FDslName(Pin->Name), Pin);
		}
		for (const TPair<FString, FString>& Literal : Literals)
		{
			const FBlueprintDslPinInfo* const* Pin = PinByName.Find(FDslName(Literal.Key));
			if (!Pin || (*Pin)->Facts.IsWildcard())
			{
				return EGraphDslOpResult::NotImplemented;
			}
			// null and reference prefixes are wire syntax, not pin values.
			FString Why;
			const FString PinText = ReferencePinText((*Pin)->Facts, Literal.Value, Why).Get(Literal.Value);
			if (!Why.IsEmpty())
			{
				return EGraphDslOpResult::NotImplemented;
			}
			if (!Ops->SetPinValue((*Pin)->PinId, PinText).bSuccess)
			{
				return EGraphDslOpResult::NotImplemented;
			}
		}
		if (Note.IsSet())
		{
			if (!Ops->SetNodeNote(Created.Node, Note.GetValue()).bSuccess)
			{
				return EGraphDslOpResult::NotImplemented;
			}
		}
		DeleteHalfMade.Dismiss();
		if (!Pos.IsSet())
		{
			ScratchFor(Asset).PendingPlacements.Add(Created.Node);
		}
		OutNodeId = Created.Node->GetPathName();
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FBlueprintDslDomain::DeleteNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, FGraphDslError& OutError)
	{
		FBlueprintDslOps* Ops = GranularOps(Asset);
		if (!Ops)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		UEdGraphNode* Node = FindNodeById(*Ops, Asset, NodeId);
		if (!Node)
		{
			return UE::GraphDsl::Granular::UnresolvedId(UnresolvedIdPolicy, NodeId, OutError);
		}
		const FBlueprintDslNodeInfo NodeInfo = Ops->GetNodeInfo(Node);
		if (HasExecPins(NodeInfo))
		{
			return EGraphDslOpResult::NotImplemented; // Removing it requires execution-flow layout.
		}
		if (!Ops->DeleteNode(Node).bSuccess)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FBlueprintDslDomain::Connect(UObject* Asset, const FGraphDslOpContext& Ctx, const FGraphDslEndpoint& Src, const FGraphDslEndpoint& Dst, FGraphDslError& OutError)
	{
		FBlueprintDslOps* Ops = GranularOps(Asset);
		if (!Ops)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		UEdGraphNode* SrcNode = FindNodeById(*Ops, Asset, Src.NodeId);
		UEdGraphNode* DstNode = FindNodeById(*Ops, Asset, Dst.NodeId);
		if (!SrcNode || !DstNode)
		{
			return UE::GraphDsl::Granular::UnresolvedId(UnresolvedIdPolicy, !SrcNode ? Src.NodeId : Dst.NodeId, OutError);
		}
		const FBlueprintDslNodeInfo SrcInfo = Ops->GetNodeInfo(SrcNode);
		const FBlueprintDslNodeInfo DstInfo = Ops->GetNodeInfo(DstNode);
		const FBlueprintDslPinInfo* SrcPin = ResolveSourcePin(SrcInfo, Src.Pin);
		const FBlueprintDslPinInfo* DstPin = ResolveInputPin(DstInfo, Dst.Pin);
		if (!SrcPin || !DstPin)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		if (!DstPin->ConnectedPins.IsEmpty())
		{
			// A changed destination is disconnected before it is reconnected.
			return EGraphDslOpResult::NotImplemented;
		}
		if (!Ops->ConnectPins(SrcPin->PinId, DstPin->PinId).bSuccess)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FBlueprintDslDomain::Disconnect(UObject* Asset, const FGraphDslOpContext& Ctx, const FGraphDslEndpoint& Src, const FGraphDslEndpoint& Dst, FGraphDslError& OutError)
	{
		FBlueprintDslOps* Ops = GranularOps(Asset);
		if (!Ops)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		UEdGraphNode* SrcNode = FindNodeById(*Ops, Asset, Src.NodeId);
		UEdGraphNode* DstNode = FindNodeById(*Ops, Asset, Dst.NodeId);
		if (!SrcNode || !DstNode)
		{
			return UE::GraphDsl::Granular::UnresolvedId(UnresolvedIdPolicy, !SrcNode ? Src.NodeId : Dst.NodeId, OutError);
		}
		const FBlueprintDslNodeInfo SrcInfo = Ops->GetNodeInfo(SrcNode);
		const FBlueprintDslNodeInfo DstInfo = Ops->GetNodeInfo(DstNode);
		const FBlueprintDslPinInfo* SrcPin = ResolveSourcePin(SrcInfo, Src.Pin);
		const FBlueprintDslPinInfo* DstPin = ResolveInputPin(DstInfo, Dst.Pin);
		if (!SrcPin || !DstPin)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		// Rerouted edges require full lowering because the live source is the knot.
		const FString SrcPath = SrcNode->GetPathName();
		bool bLinked = false;
		for (const FBlueprintDslPinRef& Connected : DstPin->ConnectedPins)
		{
			if (Connected.Node && Connected.Node->GetPathName().Equals(SrcPath, ESearchCase::CaseSensitive)
				&& Connected.IndexId == SrcPin->PinId.IndexId)
			{
				bLinked = true;
				break;
			}
		}
		if (!bLinked)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		if (!Ops->DisconnectPins(SrcPin->PinId, DstPin->PinId).bSuccess)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FBlueprintDslDomain::SetValue(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Key, const FDslForm& Value, FGraphDslError& OutError)
	{
		FBlueprintDslOps* Ops = GranularOps(Asset);
		if (!Ops)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		UEdGraphNode* Node = FindNodeById(*Ops, Asset, NodeId);
		if (!Node)
		{
			return UE::GraphDsl::Granular::UnresolvedId(UnresolvedIdPolicy, NodeId, OutError);
		}
		const FBlueprintDslNodeInfo NodeInfo = Ops->GetNodeInfo(Node);
		const FBlueprintDslPinInfo* Pin = ResolveInputPin(NodeInfo, Key);
		const TOptional<FString> Text = LiteralPinText(Value);
		if (!Pin || !Text.IsSet() || Pin->Facts.IsWildcard()
			|| !Pin->ConnectedPins.IsEmpty())
		{
			return EGraphDslOpResult::NotImplemented;
		}
		// null and reference prefixes are wire syntax, not pin values.
		FString Why;
		const FString PinText = ReferencePinText(Pin->Facts, Text.GetValue(), Why).Get(Text.GetValue());
		if (!Why.IsEmpty())
		{
			return EGraphDslOpResult::NotImplemented;
		}
		// Some values reshape a node; require full lowering if its pin names change.
		Node->Modify();
		return UE::GraphDsl::Granular::WriteCheckingShape<TPair<TArray<FString>, TArray<FString>>>(
			[&]() { return PinNamesOf(*Ops, Node); },
			[](const TPair<TArray<FString>, TArray<FString>>& A, const TPair<TArray<FString>, TArray<FString>>& B) { return SamePinNames(A, B); },
			[&]() -> bool
			{
				if (!Ops->SetPinValue(Pin->PinId, PinText).bSuccess)
				{
					return false;
				}
				return true;
			});
	}

	EGraphDslOpResult FBlueprintDslDomain::ClearValue(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Key, FGraphDslError& OutError)
	{
		FBlueprintDslOps* Ops = GranularOps(Asset);
		if (!Ops)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		UEdGraphNode* Node = FindNodeById(*Ops, Asset, NodeId);
		if (!Node)
		{
			return UE::GraphDsl::Granular::UnresolvedId(UnresolvedIdPolicy, NodeId, OutError);
		}
		const FBlueprintDslNodeInfo NodeInfo = Ops->GetNodeInfo(Node);
		const FBlueprintDslPinInfo* Pin = ResolveInputPin(NodeInfo, Key);
		if (!Pin || Pin->Facts.IsWildcard()
			|| !Pin->ConnectedPins.IsEmpty())
		{
			return EGraphDslOpResult::NotImplemented;
		}
		// Reset to the node type's initial value so the next read omits this key.
		UE::BlueprintReferences::EReferenceVerb TypeVerb;
		FString TypeHead;
		SplitTypeId(NodeInfo.TypeId, TypeVerb, TypeHead);
		const FBlueprintDslNodeInfoResult TypePins = Ops->GetNodeTypePins(Node->GetGraph(), TypeHead,
			MemberOpKindForTypeId(NodeInfo.TypeId));
		if (!TypePins.bSuccess)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		const FBlueprintDslPinInfo* Fresh = nullptr;
		for (const FBlueprintDslPinInfo& TypePin : TypePins.NodeInfo.InputPins)
		{
			if (TypePin.Name.Equals(Pin->Name, ESearchCase::CaseSensitive))
			{
				Fresh = &TypePin;
				break;
			}
		}
		if (!Fresh)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		// Some defaults reshape a node; require full lowering if its pin names change.
		Node->Modify();
		return UE::GraphDsl::Granular::WriteCheckingShape<TPair<TArray<FString>, TArray<FString>>>(
			[&]() { return PinNamesOf(*Ops, Node); },
			[](const TPair<TArray<FString>, TArray<FString>>& A, const TPair<TArray<FString>, TArray<FString>>& B) { return SamePinNames(A, B); },
			[&]() -> bool
			{
				if (!Ops->SetPinValue(Pin->PinId, Fresh->Value).bSuccess)
				{
					return false;
				}
				return true;
			});
	}

	EGraphDslOpResult FBlueprintDslDomain::SetPosition(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, int32 X, int32 Y, FGraphDslError& OutError)
	{
		FBlueprintDslOps* Ops = GranularOps(Asset);
		if (!Ops)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		UEdGraphNode* Node = FindNodeById(*Ops, Asset, NodeId);
		if (!Node)
		{
			return UE::GraphDsl::Granular::UnresolvedId(UnresolvedIdPolicy, NodeId, OutError);
		}
		Node->Modify();
		Node->NodePosX = X;
		Node->NodePosY = Y;
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FBlueprintDslDomain::SetNote(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Note, FGraphDslError& OutError)
	{
		FBlueprintDslOps* Ops = GranularOps(Asset);
		if (!Ops)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		UEdGraphNode* Node = FindNodeById(*Ops, Asset, NodeId);
		if (!Node)
		{
			return UE::GraphDsl::Granular::UnresolvedId(UnresolvedIdPolicy, NodeId, OutError);
		}
		if (!Ops->SetNodeNote(Node, Note).bSuccess)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FBlueprintDslDomain::ReconcileCommentBoxes(UObject* Asset, const FGraphDslOpContext& Ctx, TConstArrayView<FDslForm> Forms, FGraphDslError& OutError)
	{
		FBlueprintDslOps* Ops = GranularOps(Asset);
		if (!Ops || Forms.Num() != 1)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		const FDslForm& EntryForm = Forms[0];
		UEdGraph* Graph = GraphForEntry(*Ops, Asset, Ctx.Scope, Ctx.Entry);
		if (!Graph)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Only the canonical (bind Name (node ...)) shape carries a node ID.
		auto IsExactBind = [](const FDslForm& Form)
		{
			return Form.Kind == EDslFormKind::List
				&& Form.Head().Equals(TEXT("bind"), ESearchCase::CaseSensitive)
				&& Form.Items.Num() == 3
				&& Form.Items[1].Kind == EDslFormKind::Symbol
				&& Form.Items[2].Kind == EDslFormKind::List;
		};
		auto IsIdBind = [&IsExactBind](const FDslForm& Form)
		{
			return IsExactBind(Form) && !Form.InternalNodeId.IsEmpty();
		};

		/** A free-standing box prints as a header over _ and has no node to partition by, so an entry that writes one,
		 *  or holds one the edit may drop, takes the full lower. */
		for (const FDslForm& Item : EntryForm.Items)
		{
			if (IsSymbolNamed(Item, TEXT("_")) && !Item.LeadingCommentLines.IsEmpty())
			{
				return EGraphDslOpResult::NotImplemented;
			}
		}
		{
			const TArray<UEdGraphNode*> GraphNodes = Ops->GetNodes(Graph);
			const TArray<UEdGraphNode*> BodyEntries = FreeCommentBoxEntries(*Ops, Graph);
			for (UEdGraphNode* Box : Ops->ListCommentBoxes(Graph))
			{
				const UEdGraphNode* Owner = IsFreeCommentBox(Box, GraphNodes) ? FreeCommentBoxEntry(Box, BodyEntries) : nullptr;
				if (Owner && EntryLabelFor(Ops->GetNodeInfo(const_cast<UEdGraphNode*>(Owner))).Equals(Ctx.Entry, ESearchCase::IgnoreCase))
				{
					return EGraphDslOpResult::NotImplemented;
				}
			}
		}

		// Composite output can contain synthesized headers with no corresponding live box.
		for (UEdGraphNode* Node : Ops->GetNodes(Graph))
		{
			const FString NodeClass = Ops->GetNodeInfo(Node).NodeClass;
			if (NodeClassIs(NodeClass, *UK2Node_Composite::StaticClass())
				|| NodeClassIs(NodeClass, *UK2Node_MathExpression::StaticClass())
				|| NodeClassIs(NodeClass, *UK2Node_Tunnel::StaticClass()))
			{
				return EGraphDslOpResult::NotImplemented;
			}
		}

		// Map each top-level form to its nodes without including existing comment boxes.
		TArray<FBlueprintDslRaise::FFormNodeRecord> Records;
		FBlueprintDslRaise::FSetup RaiseSetup;
		RaiseSetup.Ops = Ops;
		RaiseSetup.Graph = Graph;
		RaiseSetup.bWithTypePins = true;
		RaiseSetup.bWithCommentBoxes = false;
		RaiseSetup.bWithCreateDelegate = true;
		RaiseSetup.OutFormNodes = &Records;
		FBlueprintDslRaise Raiser(RaiseSetup);
		TArray<FDslForm> RaisedForms;
		FGraphDslError RaiseError;
		if (!Raiser.Raise(FString(), /*bAllowUnresolved*/ true, RaisedForms, RaiseError))
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// A box containing nodes shared with another entry requires full lowering.
		int32 TargetIndex = INDEX_NONE;
		TSet<const UEdGraphNode*> ThisEntryNodes;
		TSet<const UEdGraphNode*> OtherEntryNodes;
		for (int32 Index = 0; Index < Records.Num(); ++Index)
		{
			// Entry names fold case everywhere in this module; a case-variant key must still match.
			TSet<const UEdGraphNode*>& Into =
				Records[Index].EntryLabel.Equals(Ctx.Entry, ESearchCase::IgnoreCase) ? ThisEntryNodes : OtherEntryNodes;
			if (Records[Index].EntryLabel.Equals(Ctx.Entry, ESearchCase::IgnoreCase))
			{
				TargetIndex = Index;
			}
			for (const TSet<const UEdGraphNode*>& FormSet : Records[Index].FormNodes)
			{
				Into.Append(FormSet);
			}
		}
		if (TargetIndex == INDEX_NONE || !RaisedForms.IsValidIndex(TargetIndex))
		{
			return EGraphDslOpResult::NotImplemented;
		}
		const FBlueprintDslRaise::FFormNodeRecord& Record = Records[TargetIndex];
		const FDslForm& RaisedEntry = RaisedForms[TargetIndex];

		// The body follows the head, name, and optional signature sections.
		int32 NewBodyStart = 2;
		while (EntryForm.Items.Num() > NewBodyStart && EntryForm.Items[NewBodyStart].Kind == EDslFormKind::List
			&& IsSignatureSectionHead(EntryForm.Items[NewBodyStart].Head()))
		{
			++NewBodyStart;
		}

		// Nested box headers cannot be partitioned without full lowering.
		{
			auto HasNestedHeader = [](const FDslForm& Form, auto&& Self) -> bool
			{
				for (const FDslForm& Item : Form.Items)
				{
					if (!Item.LeadingCommentLines.IsEmpty() || Self(Item, Self))
					{
						return true;
					}
				}
				return false;
			};
			for (int32 Index = NewBodyStart; Index < EntryForm.Items.Num(); ++Index)
			{
				if (HasNestedHeader(EntryForm.Items[Index], HasNestedHeader))
				{
					return EGraphDslOpResult::NotImplemented;
				}
			}
		}

		// Match binds by ID and other forms by content, ignoring positions.
		auto StatementsMatch = [](const FDslForm& A, const FDslForm& B)
		{
			TArray<FDslForm> StrippedA, StrippedB;
			StrippedA.Add(A);
			StrippedB.Add(B);
			RemoveMetaKeywordPairs(StrippedA, Meta::PosToken);
			RemoveMetaKeywordPairs(StrippedB, Meta::PosToken);
			return StrippedA[0].Equals(StrippedB[0], /*bIgnoreMetaKeywords*/ false);
		};
		TSet<FString> RaisedIds, NewIds;
		for (int32 Index = Record.BodyStartIndex; Index < RaisedEntry.Items.Num(); ++Index)
		{
			if (IsIdBind(RaisedEntry.Items[Index]))
			{
				RaisedIds.Add(RaisedEntry.Items[Index].InternalNodeId);
			}
		}
		for (int32 Index = NewBodyStart; Index < EntryForm.Items.Num(); ++Index)
		{
			if (IsIdBind(EntryForm.Items[Index]))
			{
				NewIds.Add(EntryForm.Items[Index].InternalNodeId);
			}
		}

		const int32 NewBodyCount = EntryForm.Items.Num() - NewBodyStart;
		TArray<TSet<const UEdGraphNode*>> MatchedNodes; // One node set per edited body form.
		MatchedNodes.SetNum(NewBodyCount);
		TArray<const UEdGraphNode*> Pooled; // Nodes from binds removed by inlining.
		TArray<TPair<int32, FString>> EditedExtraBinds; // Newly explicit bind by body index and node ID.
		{
			int32 RaisedIndex = Record.BodyStartIndex;
			int32 NewIndex = NewBodyStart;
			while (RaisedIndex < RaisedEntry.Items.Num() || NewIndex < EntryForm.Items.Num())
			{
				const FDslForm* Raised = RaisedIndex < RaisedEntry.Items.Num() ? &RaisedEntry.Items[RaisedIndex] : nullptr;
				const FDslForm* Edited = NewIndex < EntryForm.Items.Num() ? &EntryForm.Items[NewIndex] : nullptr;
				const int32 RecordIndex = RaisedIndex - Record.BodyStartIndex;
				if (Raised != nullptr && IsIdBind(*Raised) && !NewIds.Contains(Raised->InternalNodeId))
				{
					if (Record.FormNodes.IsValidIndex(RecordIndex))
					{
						for (const UEdGraphNode* Node : Record.FormNodes[RecordIndex])
						{
							Pooled.Add(Node);
						}
					}
					++RaisedIndex;
					continue;
				}
				if (Edited != nullptr && IsIdBind(*Edited) && !RaisedIds.Contains(Edited->InternalNodeId))
				{
					// A newly explicit bind owns its box membership.
					EditedExtraBinds.Emplace(NewIndex - NewBodyStart, Edited->InternalNodeId);
					++NewIndex;
					continue;
				}
				if (Raised == nullptr || Edited == nullptr)
				{
					return EGraphDslOpResult::NotImplemented;
				}
				const bool bBothIdBinds = IsIdBind(*Raised) && IsIdBind(*Edited);
				if (bBothIdBinds
					? !Raised->InternalNodeId.Equals(Edited->InternalNodeId, ESearchCase::CaseSensitive)
					: !StatementsMatch(*Raised, *Edited))
				{
					return EGraphDslOpResult::NotImplemented;
				}
				if (Record.FormNodes.IsValidIndex(RecordIndex))
				{
					MatchedNodes[NewIndex - NewBodyStart] = Record.FormNodes[RecordIndex];
				}
				++RaisedIndex;
				++NewIndex;
			}
		}

		// Move newly explicit nodes from their former consumer to their bind.
		for (const TPair<int32, FString>& Extra : EditedExtraBinds)
		{
			UEdGraphNode* ExtraNode = FindNodeById(*Ops, Asset, Extra.Value);
			if (ExtraNode == nullptr)
			{
				return EGraphDslOpResult::NotImplemented;
			}
			for (TSet<const UEdGraphNode*>& FormSet : MatchedNodes)
			{
				FormSet.Remove(ExtraNode);
			}
			if (MatchedNodes.IsValidIndex(Extra.Key))
			{
				MatchedNodes[Extra.Key].Add(ExtraNode);
			}
		}

		// Assign newly inlined nodes to their first downstream consumer.
		if (Pooled.Num() > 0)
		{
			TSet<const UEdGraphNode*> PooledSet(Pooled);
			for (int32 FormIndex = 0; FormIndex < MatchedNodes.Num() && PooledSet.Num() > 0; ++FormIndex)
			{
				TArray<const UEdGraphNode*> Frontier = MatchedNodes[FormIndex].Array();
				TSet<const UEdGraphNode*> Visited;
				while (Frontier.Num() > 0)
				{
					const UEdGraphNode* Node = Frontier.Pop();
					if (Node == nullptr || Visited.Contains(Node))
					{
						continue;
					}
					Visited.Add(Node);
					const FBlueprintDslNodeInfo NodeSummary = Ops->GetNodeInfo(const_cast<UEdGraphNode*>(Node));
					for (const FBlueprintDslPinInfo& Pin : NodeSummary.InputPins)
					{
						if (IsExecPin(Pin))
						{
							continue;
						}
						for (const FBlueprintDslPinRef& Far : Pin.ConnectedPins)
						{
							if (Far.Node != nullptr && PooledSet.Contains(Far.Node))
							{
								PooledSet.Remove(Far.Node);
								MatchedNodes[FormIndex].Add(Far.Node);
								Frontier.Add(Far.Node);
							}
							else if (Far.Node != nullptr && !Visited.Contains(Far.Node)
								&& ThisEntryNodes.Contains(Far.Node))
							{
								Frontier.Add(Far.Node);
							}
						}
					}
				}
			}
		}

		// Partition top-level forms into nested comment runs.
		TArray<const FDslForm*> BodyForms;
		for (int32 Index = NewBodyStart; Index < EntryForm.Items.Num(); ++Index)
		{
			BodyForms.Add(&EntryForm.Items[Index]);
		}
		TArray<CommentRuns::FDslCommentRun> Runs;
		TArray<int32> RunOf;
		CommentRuns::PartitionRuns(BodyForms, [](const FDslForm& Form)
		{
			return Form.Kind == EDslFormKind::List;
		}, Runs, RunOf);

		TArray<TArray<UEdGraphNode*>> RunMembers; // Direct node members of each run.
		RunMembers.SetNum(Runs.Num());
		for (int32 RunIndex = 0; RunIndex < Runs.Num(); ++RunIndex)
		{
			TSet<const UEdGraphNode*> Members;
			for (const int32 ItemIndex : Runs[RunIndex].Members)
			{
				if (MatchedNodes.IsValidIndex(ItemIndex))
				{
					Members.Append(MatchedNodes[ItemIndex]);
				}
			}
			for (const UEdGraphNode* Node : Members)
			{
				RunMembers[RunIndex].Add(const_cast<UEdGraphNode*>(Node));
			}
		}

		// Replace boxes owned by this entry; shared boxes require full lowering.
		const TArray<UEdGraphNode*> GraphNodes = Ops->GetNodes(Graph);
		const TArray<UEdGraphNode*> LiveBoxes = Ops->ListCommentBoxes(Graph);
		TSet<const UEdGraphNode*> BoxSet;
		for (UEdGraphNode* Box : LiveBoxes)
		{
			BoxSet.Add(Box);
		}
		TArray<UEdGraphNode*> DoomedBoxes;
		for (UEdGraphNode* Box : LiveBoxes)
		{
			TArray<UEdGraphNode*> BoxNodes = Ops->GetCommentInfo(Box).RegisteredMembers;
			if (BoxNodes.IsEmpty())
			{
				// Comment membership is not persisted, so infer it from geometry when absent.
				BoxNodes = NodesInBoxRect(Box, GraphNodes,
					[&BoxSet](const UEdGraphNode* Node) { return BoxSet.Contains(Node); });
			}
			bool bTouchesThis = false;
			bool bTouchesOther = false;
			for (const UEdGraphNode* Member : BoxNodes)
			{
				bTouchesThis |= ThisEntryNodes.Contains(Member);
				bTouchesOther |= OtherEntryNodes.Contains(Member);
			}
			if (bTouchesThis && bTouchesOther)
			{
				return EGraphDslOpResult::NotImplemented;
			}
			if (bTouchesThis)
			{
				DoomedBoxes.Add(Box);
			}
		}

		for (UEdGraphNode* Box : DoomedBoxes)
		{
			if (!Ops->RemoveCommentBox(Box).bSuccess)
			{
				return EGraphDslOpResult::NotImplemented;
			}
		}

		// Create children before parents; parent boxes include all descendant members.
		TArray<TArray<int32>> ChildRuns;
		ChildRuns.SetNum(Runs.Num());
		TArray<int32> RootRuns;
		for (int32 RunIndex = 0; RunIndex < Runs.Num(); ++RunIndex)
		{
			if (Runs[RunIndex].Parent == INDEX_NONE)
			{
				RootRuns.Add(RunIndex);
			}
			else
			{
				ChildRuns[Runs[RunIndex].Parent].Add(RunIndex);
			}
		}
		bool bBoxOpFailed = false;
		auto BuildRunBox = [&](int32 RunIndex, auto&& Self) -> TArray<UEdGraphNode*>
		{
			TArray<UEdGraphNode*> Members = RunMembers[RunIndex];
			for (const int32 Child : ChildRuns[RunIndex])
			{
				Members.Append(Self(Child, Self));
			}
			if (bBoxOpFailed)
			{
				return Members;
			}
			if (Members.IsEmpty())
			{
				ScratchFor(Asset).Warnings.Add(FString::Printf(
					TEXT("the ';' comment group \"%s\" wraps no statements, so it makes no comment box and is not preserved"),
					*Runs[RunIndex].Header.Text));
				return Members;
			}
			const FBlueprintDslNodeResult Made = Ops->AddCommentBox(Graph, Runs[RunIndex].Header.Text, Members);
		// Preserve the editor default color for untagged headers.
			if (!Made.bSuccess || Made.Node == nullptr
				|| (Runs[RunIndex].Header.bHasTag && !Ops->SetCommentColor(Made.Node, Runs[RunIndex].Header.Color).bSuccess)
				|| !Ops->SetCommentFontSize(Made.Node, Runs[RunIndex].Header.FontSize).bSuccess)
			{
				bBoxOpFailed = true;
			}
			return Members;
		};
		for (const int32 Root : RootRuns)
		{
			BuildRunBox(Root, BuildRunBox);
		}
		if (bBoxOpFailed)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Layout only this entry, preserving authored :!pos nodes by object-path ID.
		TSet<FString> Pinned;
		for (int32 Index = NewBodyStart; Index < EntryForm.Items.Num(); ++Index)
		{
			const FDslForm& Form = EntryForm.Items[Index];
			if (IsIdBind(Form) && Form.Items[2].FindKeywordValue(Meta::PosToken) != nullptr)
			{
				Pinned.Add(Form.InternalNodeId);
			}
		}
		if (UEdGraphNode* EntryNode = EntryNodeByLabel(*Ops, Graph, Ctx.Entry))
		{
			const TOptional<FIntPoint> Anchor(Ops->GetNodeInfo(EntryNode).Position);
			FString LayoutError;
			if (!LayoutGraph(*Ops, Graph, { EntryNode }, Pinned, EntryNode, Anchor, LayoutError))
			{
				ScratchFor(Asset).Warnings.Add(FString::Printf(
					TEXT("auto-layout skipped for graph \"%s\": %s"), *Graph->GetName(), *LayoutError));
			}
		}
		else
		{
			ScratchFor(Asset).Warnings.Add(FString::Printf(
				TEXT("auto-layout skipped for graph \"%s\": entry \"%s\" not found"),
				*Graph->GetName(), *Ctx.Entry));
		}
		return EGraphDslOpResult::Succeeded;
	}
	EGraphDslOpResult FBlueprintDslDomain::LowerEntryMatched(UObject* Asset, const FGraphDslOpContext& Ctx, const FDslForm& BaselineEntry,
		const FDslForm& EntryForm, TConstArrayView<FStatementMatch> Matches, TArray<FString>& OutWarnings, FGraphDslError& OutError)
	{
		if (const FGraphDslError* Refusal = FindMutationRefusal(Asset))
		{
			OutError = *Refusal;
			return EGraphDslOpResult::Failed;
		}
		FBlueprintDslOps* Ops = GranularOps(Asset);
		UEdGraph* Graph = Ops ? GraphForEntry(*Ops, Asset, Ctx.Scope, Ctx.Entry) : nullptr;
		if (!Graph)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Read the graph again, recording the nodes each top-level form was read from.
		TArray<FBlueprintDslRaise::FFormNodeRecord> Records;
		TArray<FDslForm> RaisedForms;
		{
			TGuardValue<bool> SuppressTracking(bSuppressChangeTracking, true);
			FBlueprintDslRaise::FSetup RaiseSetup;
			RaiseSetup.Ops = Ops;
			RaiseSetup.Graph = Graph;
			RaiseSetup.bWithTypePins = true;
			RaiseSetup.bWithCommentBoxes = false;
			RaiseSetup.bWithFreeCommentBoxes = true;
			RaiseSetup.bWithCreateDelegate = true;
			RaiseSetup.OutFormNodes = &Records;
			FBlueprintDslRaise Raiser(RaiseSetup);
			FGraphDslError RaiseError;
			if (!Raiser.Raise(FString(), /*bAllowUnresolved*/ true, RaisedForms, RaiseError))
			{
				return EGraphDslOpResult::NotImplemented;
			}
		}
		// Entry names fold case everywhere in this module; a label several entries share cannot be attributed.
		int32 TargetIndex = INDEX_NONE;
		for (int32 Index = 0; Index < Records.Num(); ++Index)
		{
			if (Records[Index].EntryLabel.Equals(Ctx.Entry, ESearchCase::IgnoreCase))
			{
				if (TargetIndex != INDEX_NONE)
				{
					return EGraphDslOpResult::NotImplemented;
				}
				TargetIndex = Index;
			}
		}
		if (TargetIndex == INDEX_NONE || !RaisedForms.IsValidIndex(TargetIndex))
		{
			return EGraphDslOpResult::NotImplemented;
		}
		const FBlueprintDslRaise::FFormNodeRecord& Record = Records[TargetIndex];
		const FDslForm& RaisedEntry = RaisedForms[TargetIndex];
		if (RaisedEntry.Items.Num() != BaselineEntry.Items.Num())
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// A matched statement takes back the nodes the fresh read attributes to the same baseline statement.
		FBpStatementClaims Claims;
		for (const FStatementMatch& Match : Matches)
		{
			if (Match.BaselineIndex == INDEX_NONE || !BaselineEntry.Items.IsValidIndex(Match.BaselineIndex))
			{
				continue;
			}
			const int32 RecordIndex = Match.BaselineIndex - Record.BodyStartIndex;
			if (!Record.FormNodes.IsValidIndex(RecordIndex))
			{
				return EGraphDslOpResult::NotImplemented;
			}
			// The asset has not changed since the baseline was read, so the fresh read must say the same.
			const TArray<FStatementMatch> Same = AlignStatements(
				MakeArrayView(&RaisedEntry.Items[Match.BaselineIndex], 1), MakeArrayView(&BaselineEntry.Items[Match.BaselineIndex], 1));
			if (Same.Num() != 1 || Same[0].Kind != EStatementMatchKind::Unchanged)
			{
				return EGraphDslOpResult::NotImplemented;
			}
			TArray<UEdGraphNode*> Nodes;
			for (const UEdGraphNode* Node : Record.FormNodes[RecordIndex])
			{
				/** Collapsed graphs and math expressions own nodes of another graph, which a rewrite cannot take back. A
				 *  collapsed node with exec pins is claimed by its name, so its statement still matches. */
				const FString NodeClass = Node ? Ops->GetNodeInfo(const_cast<UEdGraphNode*>(Node)).NodeClass : FString();
				if (!Node || Node->GetGraph() != Graph
					|| (NodeClassIs(NodeClass, *UK2Node_Composite::StaticClass()) && !IsCollapsedAnchor(Node))
					|| NodeClassIs(NodeClass, *UK2Node_MathExpression::StaticClass())
					|| NodeClassIs(NodeClass, *UK2Node_Tunnel::StaticClass()))
				{
					return EGraphDslOpResult::NotImplemented;
				}
				Nodes.Add(const_cast<UEdGraphNode*>(Node));
			}
			if (Match.DesiredIndex != INDEX_NONE)
			{
				Claims.Add(Match.DesiredIndex, MoveTemp(Nodes));
			}
		}

		TArray<UEdGraphNode*> Created;
		switch (LowerEntryBlueprintForms(Asset, Ctx.Scope, Ctx.Entry, EntryForm, OutWarnings, OutError, &Claims, &Created))
		{
		case EBpLowerEntryStatus::Succeeded:
			break;
		case EBpLowerEntryStatus::Failed:
			return EGraphDslOpResult::Failed;
		default:
			return EGraphDslOpResult::NotImplemented;
		}
		// Placed after verification wires them, beside the node that feeds or runs them; a rebuilt box then encloses its members.
		FBpMutationScratch& Scratch = ScratchFor(Asset);
		for (UEdGraphNode* Node : Created)
		{
			if (Cast<UEdGraphNode_Comment>(Node))
			{
				Scratch.PendingBoxFits.Add(Node);
			}
			else
			{
				Scratch.PendingPlacements.Add(Node);
			}
		}
		return EGraphDslOpResult::Succeeded;
	}
}
