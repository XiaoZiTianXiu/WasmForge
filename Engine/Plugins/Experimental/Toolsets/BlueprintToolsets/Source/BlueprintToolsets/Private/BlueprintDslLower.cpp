// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslLower.h"

#include "BlueprintDslGraphForms.h"
#include "BlueprintDslShared.h"
#include "BlueprintDslSupport.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "BlueprintToolset.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslNames.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_Tunnel.h"

namespace UE::GraphDsl::BlueprintDsl
{
	namespace
	{
		const TCHAR* SectionHead(EBpSignatureSection Kind)
		{
			switch (Kind)
			{
			case EBpSignatureSection::Returns:
				return TEXT("returns");
			case EBpSignatureSection::Locals:
				return TEXT("locals");
			default:
				return TEXT("params");
			}
		}

		// What one item of the section is called in refusals and warnings.
		const TCHAR* SectionNoun(EBpSignatureSection Kind)
		{
			switch (Kind)
			{
			case EBpSignatureSection::Returns:
				return TEXT("output");
			case EBpSignatureSection::Locals:
				return TEXT("local");
			default:
				return TEXT("parameter");
			}
		}

		// Section items match by name as the engine's pin and variable names do, ignoring case.
		const FBlueprintDslPinInfo* FindItem(const TArray<FBlueprintDslPinInfo>& Items, const FString& Name)
		{
			return Items.FindByPredicate([&Name](const FBlueprintDslPinInfo& Item) { return Item.Name.Equals(Name, ESearchCase::IgnoreCase); });
		}

		bool NumericValue(const FDslForm& Form, double& Out)
		{
			if (Form.Kind == EDslFormKind::Int)
			{
				Out = static_cast<double>(Form.IntValue);
				return true;
			}
			if (Form.Kind == EDslFormKind::Float)
			{
				Out = Form.FloatValue;
				return true;
			}
			return false;
		}

		/** Whether a declared :default is what the item holds. Normalized forms compare, not stored text: 5
		 *  matches 5.0, and a string-table entry matches by table and key. OutLive is the form a read prints. */
		bool DeclaredDefaultMatches(const FDslForm& Declared, const FBlueprintDslPinInfo& Item, FDslForm& OutLive)
		{
			OutLive = Item.StringTableId.IsEmpty()
				? PinDefaultForm(Item.Value, Item.TypeId, Item.Facts)
				: MakeStringTableForm(Item.StringTableId, Item.StringTableKey);
			FDslForm Normalized = Declared;
			FString TableId;
			FString Key;
			FString Why;
			FString ValueText;
			if (ParseStringTableForm(Declared, TableId, Key, Why))
			{
				Normalized = MakeStringTableForm(TableId, Key);
			}
			else if (Forms::TryValueText(Declared, ValueText))
			{
				ValueText = ReferencePinText(Item.Facts, ValueText, Why).Get(ValueText);
				Normalized = PinDefaultForm(ValueText, Item.TypeId, Item.Facts);
			}
			else if (IsPinValueForm(Declared))
			{
				// An invalid value form stays a mismatch.
				FString Rendered;
				if (PinValueFormText(Declared, Item.Facts, Item.TypeId, Rendered, Why))
				{
					Normalized = PinDefaultForm(Rendered, Item.TypeId, Item.Facts);
				}
			}
			if (Normalized.Equals(OutLive))
			{
				return true;
			}
			// Two integers compare exactly; through a double, Int64 values past 2^53 would collide.
			if (Normalized.Kind == EDslFormKind::Int && OutLive.Kind == EDslFormKind::Int)
			{
				return Normalized.IntValue == OutLive.IntValue;
			}
			double DeclaredNumber = 0.0;
			double LiveNumber = 0.0;
			return NumericValue(Normalized, DeclaredNumber) && NumericValue(OutLive, LiveNumber) && DeclaredNumber == LiveNumber;
		}

		// The pin text a declared :default sets, or the string-table entry it names for text.
		bool DeclaredDefaultText(const FDslForm& Declared, const FBlueprintDslPinInfo& Item, FString& OutText,
			FString& OutTableId, FString& OutKey, FString& OutError)
		{
			if (IsStringTableForm(Declared))
			{
				if (!ParseStringTableForm(Declared, OutTableId, OutKey, OutError))
				{
					return false;
				}
				if (!Item.Facts.IsScalar(EBpPinCategory::Text))
				{
					OutError = FString::Printf(TEXT("(loctable ...) sets text, and this is %s - pass a plain value instead"), *Item.TypeId);
					return false;
				}
				return true;
			}
			if (IsPinValueForm(Declared))
			{
				return PinValueFormText(Declared, Item.Facts, Item.TypeId, OutText, OutError);
			}
			if (!Forms::TryValueText(Declared, OutText))
			{
				OutError = FString::Printf(TEXT("%s is not a value a default can hold"), *DescribeForm(Declared));
				return false;
			}
			OutText = ReferencePinText(Item.Facts, OutText, OutError).Get(OutText);
			return OutError.IsEmpty();
		}

		/** Whether a declared :type names the type the item has. Types compare parsed, so two spellings of
		 *  one type agree; a type the reader cannot parse agrees only when spelled alike. */
		bool DeclaredTypeMatches(const FDslForm& Declared, const FString& LiveTypeId)
		{
			FString Text;
			if (!Forms::TryValueText(Declared, Text))
			{
				return false;
			}
			FEdGraphPinType DeclaredType;
			FEdGraphPinType LiveType;
			FString Ignored;
			return Text.Equals(LiveTypeId, ESearchCase::IgnoreCase)
				|| (UE::BlueprintReferences::PinTypeFromText(Text, DeclaredType, Ignored)
					&& UE::BlueprintReferences::PinTypeFromText(LiveTypeId, LiveType, Ignored)
					&& DeclaredType == LiveType);
		}
	}

	// Top-level forms

	TArray<FDslForm> SliceBody(const FDslForm& Form, int32 Start)
	{
		TArray<FDslForm> Body(Form.Items.GetData() + Start, Form.Items.Num() - Start);
		if (Start > 0 && !Body.IsEmpty() && !Form.Items[Start - 1].TrailingComment.IsEmpty())
		{
			Body[0].LeadingCommentLines.Insert(Form.Items[Start - 1].TrailingComment, 0);
		}
		return Body;
	}

	bool ContainsBreak(const TArray<FDslForm>& Forms)
	{
		for (const FDslForm& Item : Forms)
		{
			if (!IsListLike(Item) || Item.Items.IsEmpty())
			{
				continue;
			}
			const FDslForm& Head = Item.Items[0];
			if (IsSymbolNamed(Head, TEXT("break")))
			{
				return true;
			}
			if (IsSymbolNamed(Head, TEXT("for")) || IsSymbolNamed(Head, TEXT("while")))
			{
				continue;
			}
			if (ContainsBreak(Item.Items))
			{
				return true;
			}
		}
		return false;
	}

	void CollectBreakGotoLabels(const TArray<FDslForm>& Forms, TSet<FDslName>& OutLabels)
	{
		for (const FDslForm& Item : Forms)
		{
			if (!IsListLike(Item) || Item.Items.IsEmpty())
			{
				continue;
			}
			const FDslForm* Via = IsSymbolNamed(Item.Items[0], TEXT("goto")) ? Item.FindKeywordValue(Meta::ViaToken) : nullptr;
			FString Label;
			FString Pin;
			if (Via && Item.Items.Num() > 1 && Forms::TryNameText(Item.Items[1], Label) && Forms::TryNameText(*Via, Pin)
				&& Pin.Equals(TEXT("Break"), ESearchCase::CaseSensitive))
			{
				OutLabels.Add(FDslName(Label));
			}
			CollectBreakGotoLabels(Item.Items, OutLabels);
		}
	}

	bool IsExecContForm(const FDslForm& Item)
	{
		return IsListLike(Item) && !Item.Items.IsEmpty()
			&& IsSymbolForm(Item.Items[0])
			&& Item.Items[0].StringValue.StartsWith(TEXT(":"), ESearchCase::CaseSensitive);
	}

	bool UsesSymbol(const TArray<FDslForm>& Forms, const TCHAR* Name)
	{
		for (const FDslForm& Item : Forms)
		{
			if (IsSymbolNamed(Item, Name))
			{
				return true;
			}
			if (IsListLike(Item) && UsesSymbol(Item.Items, Name))
			{
				return true;
			}
		}
		return false;
	}

	// Node creation and execution wiring

	FBlueprintDslLower::FBlueprintDslLower(const FSetup& InSetup)
		: Setup(InSetup)
	{
	}

	UEdGraphNode* FBlueprintDslLower::Create(const FString& TypeId, EBpMemberOpKind MemberKind)
	{
		/** Widget and animation variables are designer-owned, so only their getters are script; the
		 *  widget tree has no script member at all, and the generic lookup failure would hide that. */
		const UBlueprint* Blueprint = Setup.Graph ? Setup.Graph->GetTypedOuter<UBlueprint>() : nullptr;
		const TCHAR* SelfPrefix = TEXT("self.");
		if (!bFailed && Blueprint && TypeId.StartsWith(SelfPrefix, ESearchCase::CaseSensitive))
		{
			const FString MemberName = TypeId.RightChop(FCString::Strlen(SelfPrefix));
			const bool bDesignerMember = UE::BlueprintDsl::IsWidgetDesignerName(*Blueprint, MemberName)
				&& (MemberKind == EBpMemberOpKind::Set || MemberName.Equals(UE::BlueprintDsl::WidgetTreeName, ESearchCase::IgnoreCase));
			if (bDesignerMember)
			{
				Fail(ErrorCodes::WidgetDesignerUnsupported, EGraphDslErrorKind::BadArgs, WidgetDesignerRefusalMessage(MemberName));
				return nullptr;
			}
		}
		// Auto-layout owns placement unless :!pos overrides this origin.
		if (MemberKind != EBpMemberOpKind::CallOrGet)
		{
			if (bFailed)
			{
				return nullptr;
			}
			if (UEdGraphNode* Claimed = TakeStatementClaim(TypeId, MemberKind))
			{
				return Claimed;
			}
			if (bFailed)
			{
				return nullptr;
			}
			const FBlueprintDslNodeResult Result = Setup.Ops->CreateMemberNode(
				Setup.Graph, TypeId, MemberKind, FIntPoint(0, 0));
			if (!Result.bSuccess)
			{
				if (UEdGraphNode* Adopted = Result.bPlacementRefused ? AdoptPreexisting(TypeId, MemberKind) : nullptr)
				{
					return Adopted;
				}
				if (!bFailed)
				{
					Fail(ErrorCodes::NodeCreateFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
				}
				return nullptr;
			}
			RunCreatedNodes.Add(Result.Node);
			return Result.Node;
		}
		return OpCreateNode(TypeId, FIntPoint(0, 0));
	}

	TOptional<FBlueprintDslPinRef> FBlueprintDslLower::ExecOut(const FBlueprintDslNodeInfo& Info, const FString& Name)
	{
		for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
		{
			if (IsExecPin(Pin) && Pin.Name.Equals(Name, ESearchCase::CaseSensitive))
			{
				return Pin.PinId;
			}
		}
		return {};
	}

	bool FBlueprintDslLower::WireExec(const FBlueprintDslNodeInfo& Info, FLowerCtx& Ctx, const FString& ViaPin)
	{
		const FBlueprintDslPinInfo* ExecIn = nullptr;
		TArray<FString> Available;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			if (!IsExecPin(Pin))
			{
				continue;
			}
			Available.Add(Pin.Name);
			if (!ExecIn && (ViaPin.IsEmpty() || Pin.Name.Equals(ViaPin, ESearchCase::CaseSensitive)))
			{
				ExecIn = &Pin;
			}
		}
		if (!ExecIn && !ViaPin.IsEmpty())
		{
			FailSchema(ErrorCodes::UnknownArrivalPin, FString::Printf(TEXT("%s names no exec input \"%s\" on %s. Available: %s"),
				Meta::ViaToken, *ViaPin, *Info.TypeId, *NameListText(Available)), Info);
			return false;
		}
		if (ExecIn && !Ctx.PendingExec.IsEmpty())
		{
			for (const FBlueprintDslPinRef& ExecPin : Ctx.PendingExec)
			{
				OpConnect(ExecPin, ExecIn->PinId);
			}
			return true;
		}
		return false;
	}

	TOptional<FBlueprintDslPinRef> FBlueprintDslLower::GrowExecOut(UEdGraphNode* Node, FBlueprintDslNodeInfo& Info, const FString& PinName)
	{
		// Upper bound on dynamic pins grown for one node.
		for (int32 Attempt = 0; Attempt < 64; ++Attempt)
		{
			if (!OpGrowNodePin(Node) || bFailed)
			{
				break;
			}
			Info = OpNodeInfo(Node);
			const TOptional<FBlueprintDslPinRef> PinId = ExecOut(Info, PinName);
			if (PinId.IsSet())
			{
				return PinId;
			}
		}
		return ExecOut(Info, PinName);
	}

	// Graph lookup

	TArray<UEdGraphNode*> FBlueprintDslLower::FindEntryNodes(const FString& Name)
	{
		TArray<UEdGraphNode*> Matches;
		TMap<const UEdGraphNode*, FIntPoint> Positions;
		for (UEdGraphNode* Node : OpGetNodes())
		{
			const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
			if (bFailed)
			{
				return {};
			}
			/** An entry the library names, or a function entry; an entry shaped node the library cannot name reads
			 *  as unresolved and is left alone. */
			const bool bEntry = IsEntryTypeId(Info.TypeId) || (IsFunctionEntryInfo(Info) && IsEntryNode(Info)) || IsTunnelEntryInfo(Info);
			if (bEntry && Names::EqualsNoCase(EntryLabelFor(Info), Name))
			{
				Matches.Add(Node);
				Positions.Add(Node, Info.Position);
			}
		}
		SortEntryNodesInReadOrder(Matches, [&Positions](const UEdGraphNode* Node) { return Positions.FindChecked(Node); });
		return Matches;
	}

	UEdGraphNode* FBlueprintDslLower::FindEntryNode(const FString& Name, int32 Occurrence)
	{
		const TArray<UEdGraphNode*> Matches = FindEntryNodes(Name);
		if (bFailed)
		{
			return nullptr;
		}
		if (Matches.IsValidIndex(Occurrence))
		{
			return Matches[Occurrence];
		}
		if (Occurrence > 0)
		{
			return nullptr;
		}
		/** A custom event the text places in this graph but that sits in one of its collapsed graphs
		 *  moves here without changing its name or identity. */
		if (UEdGraphNode* Adopted = bFailed ? nullptr : Setup.Ops->AdoptCollapsedEvent(Setup.Graph, Name))
		{
			PreexistingCustomEvents.Add(Adopted);
			return Adopted;
		}
		return nullptr;
	}

	TSet<FString> FBlueprintDslLower::ReachableNodePaths(UEdGraphNode* StartNode)
	{
		// Object paths remain stable keys for snapshot cleanup.
		const TSet<const UEdGraphNode*> Nodes = UndirectedReachableNodes(StartNode,
			[this](const UEdGraphNode* Node) { return OpNodeInfo(const_cast<UEdGraphNode*>(Node)); });
		TSet<FString> Visited;
		for (const UEdGraphNode* Node : Nodes)
		{
			Visited.Add(Node->GetPathName());
		}
		return Visited;
	}

	bool FBlueprintDslLower::OtherEntryIn(const TSet<FString>& SubgraphPaths, UEdGraphNode* Target)
	{
		const FString TargetPath = Target->GetPathName();
		for (UEdGraphNode* Node : OpGetNodes())
		{
			const FString Path = Node->GetPathName();
			if (Path.Equals(TargetPath, ESearchCase::CaseSensitive) || !SubgraphPaths.Contains(Path))
			{
				continue;
			}
			if (IsEntryNode(OpNodeInfo(Node)))
			{
				return true;
			}
		}
		return false;
	}

	TArray<UEdGraphNode*> FBlueprintDslLower::CommentBoxMembers(UEdGraphNode* Box)
	{
		// Registered membership is authoritative when available; loaded assets fall back to geometry.
		TArray<UEdGraphNode*> Members = OpNodesInCommentBox(Box);
		if (!Members.IsEmpty())
		{
			return Members;
		}
		TSet<const UEdGraphNode*> BoxSet;
		for (UEdGraphNode* Other : OpListCommentBoxes())
		{
			BoxSet.Add(Other);
		}
		return NodesInBoxRect(Box, OpGetNodes(), [&BoxSet](const UEdGraphNode* Node)
		{
			return BoxSet.Contains(Node);
		});
	}

	TSet<FString> FBlueprintDslLower::OwnedBoxPaths(const TSet<FString>& NodePaths)
	{
		TSet<FString> Owned;
		if (!Setup.bWithCommentBoxes)
		{
			return Owned;
		}
		const TArray<UEdGraphNode*> Boxes = OpListCommentBoxes();
		TSet<UEdGraphNode*> BoxSet(Boxes);
		for (UEdGraphNode* Box : Boxes)
		{
			TSet<FString> MemberPaths;
			for (UEdGraphNode* Member : CommentBoxMembers(Box))
			{
				// Child boxes are not graph nodes in the entry footprint; ignore them for ownership.
				if (BoxSet.Contains(Member))
				{
					continue;
				}
				MemberPaths.Add(Member->GetPathName());
			}
			// Subset test: a box with any member outside this entry is never claimed.
			if (!MemberPaths.IsEmpty() && MemberPaths.Difference(NodePaths).IsEmpty())
			{
				Owned.Add(Box->GetPathName());
			}
		}
		return Owned;
	}

	UEdGraphNode* FBlueprintDslLower::FindReturnNode()
	{
		for (UEdGraphNode* Node : OpGetNodes())
		{
			if (NodeIsFixedKind(OpNodeInfo(Node), *UK2Node_FunctionResult::StaticClass()))
			{
				return Node;
			}
			if (bFailed)
			{
				return nullptr;
			}
		}
		return nullptr;
	}

	// Cross-scope pin references

	void FBlueprintDslLower::RegisterBinding(FBindings& Bindings, const FString& Name, const FBlueprintDslPinRef& Pin)
	{
		Bindings.Add(FDslName(Name), Pin);
		if (CurrentLedgerKey.IsEmpty() || Name.Equals(TEXT("_"), ESearchCase::CaseSensitive))
		{
			return;
		}
		TMap<FDslName, FStaleSource>& Ledger = StaleLedgers.FindOrAdd(CurrentLedgerKey);
		if (FStaleSource* Existing = Ledger.Find(FDslName(Name)))
		{
			// A stale reference cannot choose between duplicate names from sibling scopes.
			Existing->bAmbiguous = true;
			return;
		}
		FStaleSource Source;
		Source.Node = ToRawPtr(Pin.Node);
		// Store the pin name because reshaping can change its index.
		const FBlueprintDslNodeInfo Info = OpNodeInfo(ToRawPtr(Pin.Node));
		if (Pin.Direction == EGPD_Output && Info.OutputPins.IsValidIndex(Pin.IndexId))
		{
			Source.PinName = Info.OutputPins[Pin.IndexId].Name;
		}
		Ledger.Add(FDslName(Name), MoveTemp(Source));
	}

	void FBlueprintDslLower::ResolveStaleWires(bool bScopedWrite)
	{
		for (const FPendingStaleWire& Wire : PendingStaleWires)
		{
			if (bFailed)
			{
				return;
			}
			const FString Spelled = Wire.Qualifier.IsEmpty()
				? FString::Printf(TEXT("(stale %s)"), *Wire.Name)
				: FString::Printf(TEXT("(stale %s %s)"), *Wire.Qualifier, *Wire.Name);
			// Re-locate by name after any argument-driven pin reshaping.
			const FBlueprintDslNodeInfo DstInfo = OpNodeInfo(Wire.DstNode);
			if (bFailed)
			{
				return;
			}
			const FBlueprintDslPinInfo* Dst = nullptr;
			for (const FBlueprintDslPinInfo& Pin : DstInfo.InputPins)
			{
				if (Pin.Name.Equals(Wire.DstPinName, ESearchCase::CaseSensitive))
				{
					Dst = &Pin;
					break;
				}
			}
			if (!Dst)
			{
				Fail(ErrorCodes::ReshapeLostPin, EGraphDslErrorKind::Internal, FString::Printf(
					TEXT("%s: the consuming pin \"%s\" no longer exists after its node reshaped"),
					*Spelled, *Wire.DstPinName), Wire.Line);
				return;
			}
			// OutputDelegate uses (delegate EntryName), not stale-reference syntax.
			auto ConnectFromOutput = [this, Dst](UEdGraphNode* Node, const FString& PinName) -> bool
			{
				const FBlueprintDslNodeInfo SrcInfo = OpNodeInfo(Node);
				for (const FBlueprintDslPinInfo& Pin : SrcInfo.OutputPins)
				{
					if (!IsExecPin(Pin) && !Pin.Name.Equals(OutputDelegatePin, ESearchCase::CaseSensitive)
						&& Pin.Name.Equals(PinName, ESearchCase::CaseSensitive))
					{
						OpConnect(Pin.PinId, Dst->PinId);
						return true;
					}
				}
				return false;
			};
			const FString TargetKey = (Wire.Qualifier.IsEmpty() ? Wire.OwnerEntryKey : Wire.Qualifier).ToLower();
			if (const TMap<FDslName, FStaleSource>* Ledger = StaleLedgers.Find(TargetKey))
			{
				const FStaleSource* Source = Ledger->Find(FDslName(Wire.Name));
				if (!Source)
				{
					TArray<FString> Known;
					for (const TPair<FDslName, FStaleSource>& Pair : *Ledger)
					{
						Known.Add(Pair.Key.Value);
					}
					Fail(ErrorCodes::StaleUnknownBinding, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("%s: no binding named \"%s\" in %s. Available: %s"),
						*Spelled, *Wire.Name,
						Wire.Qualifier.IsEmpty()
							? TEXT("this entry")
							: *FString::Printf(TEXT("entry \"%s\""), *Wire.Qualifier),
						*NameListText(Known)), Wire.Line);
					return;
				}
				if (Source->bAmbiguous)
				{
					Fail(ErrorCodes::StaleAmbiguousBinding, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("%s: \"%s\" is bound more than once in the entry (sibling scopes); a (stale ...) reference needs a unique name"),
						*Spelled, *Wire.Name), Wire.Line);
					return;
				}
				if (!ConnectFromOutput(Source->Node, Source->PinName) && !bFailed)
				{
					Fail(ErrorCodes::ReshapeLostPin, EGraphDslErrorKind::Internal, FString::Printf(
						TEXT("%s: the bound pin \"%s\" no longer exists after its node reshaped"),
						*Spelled, *Source->PinName), Wire.Line);
				}
				if (bFailed)
				{
					return;
				}
				continue;
			}
			// Entries outside this document expose parameters but not body bindings.
			if (Wire.Qualifier.IsEmpty())
			{
				Fail(ErrorCodes::InternalInvariant, EGraphDslErrorKind::Internal, FString::Printf(
					TEXT("%s: the owning entry has no bind ledger - lower bookkeeping bug"), *Spelled), Wire.Line);
				return;
			}
			UEdGraphNode* EntryNode = FindEntryNode(Wire.Qualifier);
			if (bFailed)
			{
				return;
			}
			if (!EntryNode)
			{
				Fail(ErrorCodes::UnknownEntry, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("%s: no entry named \"%s\" in this graph"), *Spelled, *Wire.Qualifier), Wire.Line);
				return;
			}
			if (ConnectFromOutput(EntryNode, Wire.Name))
			{
				if (bFailed)
				{
					return;
				}
				continue;
			}
			if (bFailed)
			{
				return;
			}
			if (bScopedWrite)
			{
				// Whole-document lowering can resolve body bindings outside the requested entry.
				bScopedEntryOverlap = true;
				Fail(ErrorCodes::StaleEntryOutsideScope, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("%s: entry \"%s\" is outside this scoped write and \"%s\" is not one of its parameters; only a whole-graph write can wire this reference"),
					*Spelled, *Wire.Qualifier, *Wire.Name), Wire.Line);
			}
			else
			{
				Fail(ErrorCodes::StaleNotAParameter, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("%s: \"%s\" is not a parameter of entry \"%s\", and the entry's body is not part of this document - include the (event/fn %s ...) form so its binds are in scope"),
					*Spelled, *Wire.Name, *Wire.Qualifier, *Wire.Qualifier), Wire.Line);
			}
			return;
		}
	}

	// Statement labels and (goto ...) wires

	void FBlueprintDslLower::RegisterLabel(UEdGraphNode* Node, const FString& Name, int32 Line)
	{
		if (!Node || CurrentLedgerKey.IsEmpty())
		{
			Fail(ErrorCodes::InternalInvariant, EGraphDslErrorKind::Internal,
				TEXT("':!label' registered outside an entry body - lower bookkeeping bug"), Line);
			return;
		}
		if (Labels.Contains(FDslName(Name)))
		{
			Fail(ErrorCodes::DuplicateLabel, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("':!label %s' appears more than once; labels must be unique within the graph"),
				*Name), Line);
			return;
		}
		Labels.Add(FDslName(Name), Node);
	}

	FString FBlueprintDslLower::ConsumeStmtMeta(UEdGraphNode* Node)
	{
		if (!PendingStmtLabel.IsEmpty() && !bFailed)
		{
			RegisterLabel(Node, PendingStmtLabel, PendingStmtLabelLine);
		}
		PendingStmtLabel.Reset();
		FString Via = MoveTemp(PendingStmtVia);
		PendingStmtVia.Reset();
		return Via;
	}

	void FBlueprintDslLower::ResolveGotoWires()
	{
		for (const FPendingGotoWire& Wire : PendingGotoWires)
		{
			if (bFailed)
			{
				return;
			}
			const FString Spelled = Wire.PinName.IsEmpty()
				? FString::Printf(TEXT("(goto %s)"), *Wire.Label)
				: FString::Printf(TEXT("(goto %s %s `%s`)"), *Wire.Label, Meta::ViaToken, *Wire.PinName);
			UEdGraphNode* const* Target = Labels.Find(FDslName(Wire.Label));
			if (!Target)
			{
				TArray<FString> Known;
				for (const TPair<FDslName, UEdGraphNode*>& Pair : Labels)
				{
					Known.Add(Pair.Key.Value);
				}
				Fail(ErrorCodes::GotoUnknownLabel, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("%s: no statement carries ':!label %s'. Available: %s"),
					*Spelled, *Wire.Label, *NameListText(Known)), Wire.Line);
				return;
			}
			// Re-read the target because argument-driven reshaping can change pin indices.
			const FBlueprintDslNodeInfo DstInfo = OpNodeInfo(*Target);
			if (bFailed)
			{
				return;
			}
			const FBlueprintDslPinInfo* Dst = nullptr;
			for (const FBlueprintDslPinInfo& Pin : DstInfo.InputPins)
			{
				if (!IsExecPin(Pin))
				{
					continue;
				}
				if (Wire.PinName.IsEmpty() || Pin.Name.Equals(Wire.PinName, ESearchCase::CaseSensitive))
				{
					Dst = &Pin;
					break;
				}
			}
			if (!Dst)
			{
				TArray<FString> Available;
				for (const FBlueprintDslPinInfo& Pin : DstInfo.InputPins)
				{
					if (IsExecPin(Pin))
					{
						Available.Add(Pin.Name);
					}
				}
				Fail(ErrorCodes::GotoNoExecInput, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("%s: the labeled statement's node has no exec input%s%s. Available: %s"),
					*Spelled,
					Wire.PinName.IsEmpty() ? TEXT("") : TEXT(" named "),
					Wire.PinName.IsEmpty() ? TEXT("") : *FString::Printf(TEXT("\"%s\""), *Wire.PinName),
					*NameListText(Available)), Wire.Line);
				return;
			}
			for (const FPendingGotoWire::FSrc& Src : Wire.Sources)
			{
				const FBlueprintDslNodeInfo SrcInfo = OpNodeInfo(Src.Node);
				if (bFailed)
				{
					return;
				}
				const FBlueprintDslPinInfo* Out = nullptr;
				for (const FBlueprintDslPinInfo& Pin : SrcInfo.OutputPins)
				{
					if (IsExecPin(Pin) && Pin.Name.Equals(Src.PinName, ESearchCase::CaseSensitive))
					{
						Out = &Pin;
						break;
					}
				}
				if (!Out)
				{
					Fail(ErrorCodes::ReshapeLostPin, EGraphDslErrorKind::Internal, FString::Printf(
						TEXT("%s: the pending exec output \"%s\" no longer exists after its node reshaped"),
						*Spelled, *Src.PinName), Wire.Line);
					return;
				}
				OpConnect(Out->PinId, Dst->PinId);
				if (bFailed)
				{
					return;
				}
			}
		}
	}

	bool FBlueprintDslLower::ValidateSectionDecls(const FDslForm& Section)
	{
		const FString Head = Section.Head();
		const bool bOutputs = Head.Equals(TEXT("returns"), ESearchCase::CaseSensitive);
		// Declared names become FNames, so declarations differing only in case collide.
		TSet<FString> DeclNames;
		for (int32 DeclIndex = 1; DeclIndex < Section.Items.Num(); ++DeclIndex)
		{
			const FDslForm& Decl = Section.Items[DeclIndex];
			const int32 Line = Decl.Line > 0 ? Decl.Line : Section.Line;
			FString DeclName;
			if (Decl.Kind != EDslFormKind::List || Decl.Items.IsEmpty()
				|| Decl.Items[0].IsKeyword() || !Forms::TryNameText(Decl.Items[0], DeclName))
			{
				Fail(ErrorCodes::MalformedParamDecl, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(%s ...) entries must be (Name :type T :default V) declarations, got: %s"),
					*Head, *DescribeForm(Decl)), Line);
				return false;
			}
			FString TooLong;
			if (!UE::BlueprintReferences::CheckNameLength(DeclName, TooLong))
			{
				Fail(ErrorCodes::MalformedParamDecl, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(%s ...) declaration %s"), *Head, *TooLong), Line);
				return false;
			}
			if (DeclNames.Contains(DeclName))
			{
				Fail(ErrorCodes::DuplicateParam, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("duplicate (%s ...) declaration \"%s\""), *Head, *DeclName), Line);
				return false;
			}
			DeclNames.Add(DeclName);
			// ParseDecl ignores positional tokens, so warn about them explicitly.
			for (int32 TokIndex = 1; TokIndex < Decl.Items.Num(); ++TokIndex)
			{
				if (Decl.Items[TokIndex].IsKeyword())
				{
					if (bOutputs && Decl.Items[TokIndex].KeywordBody().Equals(TEXT("default"), ESearchCase::CaseSensitive))
					{
						Fail(ErrorCodes::MalformedParamDecl, EGraphDslErrorKind::BadArgs, FString::Printf(
							TEXT("(returns ...) declaration \"%s\" takes no :default - an output's value comes from (return ...)"),
							*DeclName), Line);
						return false;
					}
					if (TokIndex + 1 < Decl.Items.Num() && !Decl.Items[TokIndex + 1].IsKeyword())
					{
						++TokIndex;
					}
				}
				else
				{
					Diags.Warn(FString::Printf(
						TEXT("(%s ...) declaration \"%s\": stray token %s ignored (declarations are (Name :type T :default V) - did you forget a ':'?)"),
						*Head, *DeclName, *DescribeForm(Decl.Items[TokIndex])));
				}
			}
			// Sections are regenerated from the live signature and cannot retain comments.
			WarnDroppedComments(Decl,
				TEXT("is attached to a declaration and was dropped - the raise regenerates the section from the live signature"));
			for (const FDslForm& DeclItem : Decl.Items)
			{
				WarnDroppedComments(DeclItem,
					TEXT("is attached to a declaration and was dropped - the raise regenerates the section from the live signature"));
			}
		}
		// SliceBody preserves a section's trailing comment; leading comments drop.
		for (const FString& Line : Section.LeadingCommentLines)
		{
			Diags.Warn(FString::Printf(
				TEXT("comment \"; %s\" labels a (%s ...) section and was dropped - own-line comments label statement runs inside a body"),
				*Line, *Head));
		}
		// A comment on the section's head symbol is separate from the section's own comment.
		WarnDroppedComments(Section.Items[0],
			TEXT("is attached inside a signature section and was dropped - the raise regenerates the section from the live signature"));
		return true;
	}

	bool FBlueprintDslLower::DeclareSignature(UEdGraphNode* EntryNode, const FDslForm& Form, const FString& EntryHead,
		const FString& EntryName, const FString& SignatureSpelling, const FSignatureSections& Sections)
	{
		// A macro's or collapsed graph's pins are edited in the editor; its (params ...) only describes them.
		const bool bEditable = SignatureSpelling.IsEmpty() && !IsTunnelEntryHead(EntryHead) && Setup.Ops->IsSignatureEditable(EntryNode);
		// An override's label is the reference of the function it overrides.
		const FString InheritedFrom = SignatureSpelling.IsEmpty() ? EntryName : SignatureSpelling;
		const TPair<int32, EBpSignatureSection> Present[] = {
			{ Sections.Params, EBpSignatureSection::Params },
			{ Sections.Returns, EBpSignatureSection::Returns },
			{ Sections.Locals, EBpSignatureSection::Locals },
		};
		bool bChanged = false;
		for (const TPair<int32, EBpSignatureSection>& Section : Present)
		{
			if (Section.Key == INDEX_NONE || bFailed)
			{
				continue;
			}
			// Locals belong to the function body rather than its signature, so an override declares its own.
			if (bEditable || Section.Value == EBpSignatureSection::Locals)
			{
				bChanged |= ApplySection(EntryNode, Form.Items[Section.Key], Section.Value, EntryHead, EntryName);
			}
			else
			{
				VerifySection(EntryNode, Form.Items[Section.Key], Section.Value, EntryHead, EntryName, InheritedFrom,
					Setup.Ops->GetSectionItems(EntryNode, Section.Value));
			}
		}
		return bChanged;
	}

	bool FBlueprintDslLower::ApplySection(UEdGraphNode* EntryNode, const FDslForm& Section, EBpSignatureSection Kind,
		const FString& EntryHead, const FString& EntryName)
	{
		const TArray<FBlueprintDslPinInfo> Before = Setup.Ops->GetSectionItems(EntryNode, Kind);
		TArray<FBlueprintDslDeclaration> Declarations;
		TArray<TPair<FString, const FDslForm*>> Defaults;
		TMap<FString, TArray<FString>> SplitMembers;
		for (int32 Index = 1; Index < Section.Items.Num(); ++Index)
		{
			const FDslForm& Decl = Section.Items[Index];
			FString DeclName;
			TMap<FDslName, const FDslForm*> Spec;
			TSet<FDslName> Flags;
			Forms::ParseDecl(Decl, DeclName, Spec, Flags);
			// A split member stands for its split pin, which keeps its place and is never added or removed for it.
			const FString SplitParent = SplitParentOf(EntryNode, Kind, Before, DeclName);
			if (!SplitParent.IsEmpty())
			{
				if (!SplitMembers.Contains(SplitParent) && !Declarations.ContainsByPredicate(
					[&SplitParent](const FBlueprintDslDeclaration& Listed) { return FName(*Listed.Name) == FName(*SplitParent); }))
				{
					Declarations.AddDefaulted_GetRef().Name = SplitParent;
				}
				SplitMembers.FindOrAdd(SplitParent).Add(DeclName);
				continue;
			}
			// A split pin listed after its members takes the place they gave it.
			FBlueprintDslDeclaration* Placeholder = SplitMembers.Contains(DeclName) ? Declarations.FindByPredicate(
				[&DeclName](const FBlueprintDslDeclaration& Candidate) { return FName(*Candidate.Name) == FName(*DeclName); }) : nullptr;
			FBlueprintDslDeclaration& Declaration = Placeholder ? *Placeholder : Declarations.AddDefaulted_GetRef();
			Declaration.Name = DeclName;
			const FString Context = FString::Printf(TEXT("(%s %s) %s \"%s\""), *EntryHead, *EntryName, SectionNoun(Kind), *Declaration.Name);
			WarnUnknownDeclKeys(Context, Spec, Flags);
			const FDslForm* const* TypeForm = Spec.Find(FDslName(TEXT("type")));
			FString TypeText;
			const FBlueprintDslPinInfo* Live = FindItem(Before, Declaration.Name);
			/** Older reads printed types the type words cannot spell, such as a Self reference; that spelling of the item's
			 *  own type keeps it as it is. */
			if (TypeForm && Live && Forms::TryValueText(**TypeForm, TypeText) && !IsWritableTypeText(TypeText)
				&& TypeText.Equals(Live->TypeId, ESearchCase::CaseSensitive))
			{
				TypeForm = nullptr;
			}
			if (TypeForm)
			{
				FString Why;
				FEdGraphPinType Type;
				if (!Forms::TryValueText(**TypeForm, TypeText) || !UE::BlueprintReferences::PinTypeFromText(TypeText, Type, Why))
				{
					Fail(ErrorCodes::TypeMetaNotApplicable, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("%s declares :type %s, which %s - spell a pin type as a read prints one, such as \"Integer\" or \"Actor Object Reference\""),
						*Context, *DescribeForm(**TypeForm), Why.IsEmpty() ? TEXT("names no pin type") : *Why), Decl.Line);
					return false;
				}
				// The toolset's type refusals; an item keeping its live type, however the text spells it, is left as it is.
				const bool bKeepsLiveType = Live && DeclaredTypeMatches(**TypeForm, Live->TypeId);
				const FString Refusal = bKeepsLiveType ? FString() : UBlueprintToolset::FindVariableTypeRefusal(Type, TypeText);
				if (!Refusal.IsEmpty())
				{
					Fail(ErrorCodes::TypeMetaNotApplicable, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("%s declares :type %s: %s"), *Context, *DescribeForm(**TypeForm), *Refusal), Decl.Line);
					return false;
				}
				Declaration.Type = Type;
			}
			else if (!Live)
			{
				Fail(ErrorCodes::DeclarationNeedsType, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("%s is new, and a new %s needs a type - declare it as (%s :type \"Integer\")"),
					*Context, SectionNoun(Kind), *Declaration.Name), Decl.Line);
				return false;
			}
			if (const FDslForm* const* Default = Spec.Find(FDslName(TEXT("default"))))
			{
				Defaults.Emplace(Declaration.Name, *Default);
			}
		}

		WarnSplitMembers(SplitMembers, Kind, EntryHead, EntryName);

		const FBlueprintDslBoolResult Declared = Setup.Ops->DeclareSection(EntryNode, Kind, Declarations);
		if (!Declared.bSuccess)
		{
			Fail(ErrorCodes::SignatureEditFailed, EGraphDslErrorKind::ApplyFailed, FString::Printf(
				TEXT("(%s %s) (%s ...): %s"), *EntryHead, *EntryName, SectionHead(Kind), *Declared.Error), Section.Line);
			return false;
		}

		// Defaults compare against the refreshed items: a retyped one lost its old default, and a new one has none.
		bool bChanged = Declared.bValue;
		const TArray<FBlueprintDslPinInfo> After = Defaults.IsEmpty() ? TArray<FBlueprintDslPinInfo>() : Setup.Ops->GetSectionItems(EntryNode, Kind);
		for (const TPair<FString, const FDslForm*>& Default : Defaults)
		{
			const FBlueprintDslPinInfo* Item = FindItem(After, Default.Key);
			if (Item && Kind == EBpSignatureSection::Locals && Item->Facts.IsContainer())
			{
				Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(%s %s) %s \"%s\" :default: %s has no value form a default can take - leave :default out to keep the stored default"),
					*EntryHead, *EntryName, SectionNoun(Kind), *Default.Key, *Item->TypeId));
				return false;
			}
			FDslForm Live;
			// A local that sets no default reads without one, so declaring its type's zero still sets it.
			const bool bUnsetLocal = Kind == EBpSignatureSection::Locals && Item && Item->bAtDefault;
			if (!Item || (!bUnsetLocal && DeclaredDefaultMatches(*Default.Value, *Item, Live)))
			{
				continue;
			}
			FString Text;
			FString TableId;
			FString Key;
			FString Why;
			if (!DeclaredDefaultText(*Default.Value, *Item, Text, TableId, Key, Why))
			{
				Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(%s %s) %s \"%s\" :default: %s"), *EntryHead, *EntryName, SectionNoun(Kind), *Default.Key, *Why));
				return false;
			}
			const FBlueprintDslOpResult Set = Setup.Ops->SetDeclaredDefault(EntryNode, Kind, Item->Name, Text, TableId, Key);
			if (!Set.bSuccess)
			{
				Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(%s %s) %s \"%s\" :default: %s"), *EntryHead, *EntryName, SectionNoun(Kind), *Default.Key, *Set.Error));
				return false;
			}
			bChanged = true;
		}
		return bChanged;
	}

	void FBlueprintDslLower::VerifySection(UEdGraphNode* EntryNode, const FDslForm& Section, EBpSignatureSection Kind,
		const FString& EntryHead, const FString& EntryName, const FString& InheritedFrom, const TArray<FBlueprintDslPinInfo>& Items)
	{
		const FString GraphWins = FString::Printf(
			TEXT("the graph wins (the signature is inherited from `%s` and is not editable from text)"), *InheritedFrom);
		TArray<FString> Missing;
		TMap<FString, TArray<FString>> SplitMembers;
		for (int32 Index = 1; Index < Section.Items.Num(); ++Index)
		{
			FString Name;
			TMap<FDslName, const FDslForm*> Spec;
			TSet<FDslName> Flags;
			Forms::ParseDecl(Section.Items[Index], Name, Spec, Flags);
			const FString SplitParent = SplitParentOf(EntryNode, Kind, Items, Name);
			if (!SplitParent.IsEmpty())
			{
				SplitMembers.FindOrAdd(SplitParent).Add(Name);
				continue;
			}
			const FBlueprintDslPinInfo* Item = FindItem(Items, Name);
			if (!Item)
			{
				Missing.Add(Name);
				continue;
			}
			const FString Context = FString::Printf(TEXT("(%s %s) %s \"%s\""), *EntryHead, *EntryName, SectionNoun(Kind), *Name);
			WarnUnknownDeclKeys(Context, Spec, Flags);
			const FDslForm* const* TypeForm = Spec.Find(FDslName(TEXT("type")));
			if (TypeForm && !DeclaredTypeMatches(**TypeForm, Item->TypeId))
			{
				Diags.Warn(FString::Printf(TEXT("%s declares :type %s but the entry has %s; %s"),
					*Context, *DescribeForm(**TypeForm), *Item->TypeId, *GraphWins));
			}
			FDslForm Live;
			const FDslForm* const* Default = Spec.Find(FDslName(TEXT("default")));
			if (Default && !DeclaredDefaultMatches(**Default, *Item, Live))
			{
				Diags.Warn(FString::Printf(TEXT("%s declares :default %s but the entry's default is %s; %s"),
					*Context, *DescribeForm(**Default), *DescribeForm(Live), *GraphWins));
			}
		}
		WarnSplitMembers(SplitMembers, Kind, EntryHead, EntryName);
		if (!Missing.IsEmpty())
		{
			Fail(ErrorCodes::SignatureNotEditable, EGraphDslErrorKind::Schema, FString::Printf(
				TEXT("(%s %s) declares %s(s) it does not have: %s. Its signature is inherited from `%s`, so text cannot add to it - declare only the %ss it has."),
				*EntryHead, *EntryName, SectionNoun(Kind), *NameListText(Missing), *InheritedFrom, SectionNoun(Kind)), Section.Line);
		}
	}

	FString FBlueprintDslLower::SplitParentOf(UEdGraphNode* EntryNode, EBpSignatureSection Kind,
		const TArray<FBlueprintDslPinInfo>& Items, const FString& Name)
	{
		return FindItem(Items, Name) ? FString() : Setup.Ops->SplitParentName(EntryNode, Kind, Name);
	}

	void FBlueprintDslLower::WarnSplitMembers(const TMap<FString, TArray<FString>>& SplitMembers, EBpSignatureSection Kind,
		const FString& EntryHead, const FString& EntryName)
	{
		for (const TPair<FString, TArray<FString>>& Split : SplitMembers)
		{
			Diags.Warn(FString::Printf(
				TEXT("(%s %s) lists %s, the members of the split %s \"%s\", which stand for it and leave it as it is - declare (%s ...) instead"),
				*EntryHead, *EntryName, *NameListText(Split.Value), SectionNoun(Kind), *Split.Key, *Split.Key));
		}
	}

	void FBlueprintDslLower::WarnUnknownDeclKeys(const FString& Context, const TMap<FDslName, const FDslForm*>& Spec,
		const TSet<FDslName>& Flags)
	{
		// Keyword keys compare case-insensitively (FString equality ignores case).
		for (const TPair<FDslName, const FDslForm*>& Pair : Spec)
		{
			if (Pair.Key.Value != TEXT("type") && Pair.Key.Value != TEXT("default"))
			{
				Diags.Warn(FString::Printf(TEXT("%s: unknown declaration keyword ':%s' ignored"), *Context, *Pair.Key.Value));
			}
		}
		for (const FDslName& Flag : Flags)
		{
			Diags.Warn(FString::Printf(TEXT("%s: unknown declaration flag ':%s' ignored"), *Context, *Flag.Value));
		}
	}

	bool FBlueprintDslLower::IsCustomEventNode(UEdGraphNode* Node)
	{
		/** The class, read straight off the node: the type id carries the event's name, and going
		 *  through the ops seam for this would cost a full pin read per node and could fail before
		 *  the rollback snapshot exists. */
		return Node != nullptr && Node->GetClass() == UK2Node_CustomEvent::StaticClass();
	}

	void FBlueprintDslLower::ReconcileAfterLower()
	{
		if (bFailed)
		{
			return;
		}
		/** Wiring can retype an operator after its defaults were set. Revalidate affected nodes so
		 * an incompatible final value fails this write. */
		for (UEdGraphNode* Valued : RunValuedNodes)
		{
			OpRevalidateNodeDefaults(Valued);
			if (bFailed)
			{
				return;
			}
		}

		/** Delegate-assignment actions create provisional custom events. Remove any that were not
		 * present before the write or explicitly created by the document. */
		for (UEdGraphNode* Node : OpGetNodes())
		{
			if (bFailed)
			{
				return;
			}
			if (Node == nullptr || RunCreatedNodes.Contains(Node) || PreexistingCustomEvents.Contains(Node)
				|| !IsCustomEventNode(Node))
			{
				continue;
			}
			OpDeleteNode(Node);
		}
	}

	bool FBlueprintDslLower::LowerForms(const TArray<FDslForm>& Forms, const FString& EntryName, FGraphDslError& OutError)
	{
		check(Setup.Ops);
		bFailed = false;
		FirstError = FGraphDslError();
		PlacedEntries.Reset();
		FreeBoxes.Reset();
		ReusedFreeBoxes.Reset();
		HeldFreeBoxes.Reset();
		AuthoredPosPaths.Reset();
		UnreadPaths.Reset();
		Warnings.Reset();
		bScopedEntryOverlap = false;
		DeferredCreateDelegate.Reset();
		DeferredLiterals.Reset();
		StaleLedgers.Reset();
		CurrentLedgerKey.Reset();
		PendingStaleWires.Reset();
		PendingLinksOrders.Reset();
		Labels.Reset();
		PendingGotoWires.Reset();
		PendingStmtLabel.Reset();
		PendingStmtVia.Reset();
		LabelsEnteredViaBreak.Reset();
		CollectBreakGotoLabels(Forms, LabelsEnteredViaBreak);
		RunCreatedNodes.Reset();
		RunValuedNodes.Reset();
		GhostClaims.Reset();
		PreexistingCustomEvents.Reset();
		AdoptedNodes.Reset();
		ExitOutputValues.Reset();
		ActiveClaims = nullptr;
		StmtDepth = 0;
		HeldKnots.Reset();
		ReusableByEntry.Reset();
		EntryFootprints.Reset();
		CurrentEntryNode = nullptr;
		PreexistingNodes = OpGetNodes();
		if (Setup.bWithCommentBoxes)
		{
			for (UEdGraphNode* Entry : StatementBodyEntries())
			{
				TArray<UEdGraphNode*> Boxes = FreeCommentBoxesOf(Entry);
				if (!Boxes.IsEmpty())
				{
					SortFreeCommentBoxes(*Entry, Boxes);
					HeldFreeBoxes.Add(Entry, MoveTemp(Boxes));
				}
			}
		}
		for (UEdGraphNode* Existing : PreexistingNodes)
		{
			if (IsCustomEventNode(Existing))
			{
				PreexistingCustomEvents.Add(Existing);
			}
		}

		// Top-level comments cannot represent statement-run boxes and are dropped explicitly.
		for (const FDslForm& Form : Forms)
		{
			WarnDroppedComments(Form,
				TEXT("sits on a top-level form and was dropped - own-line comments label statement runs inside a body"));
		}

		TOptional<FGraphSnapshot> Snapshot;
		if (Setup.bWithDeleteNode)
		{
			Snapshot.Emplace();
			BuildSnapshot(Snapshot.GetValue());
			UnreadPaths = Snapshot->UnreadPaths;
		}
		if (Setup.StatementClaims != nullptr)
		{
			RecordKnots();
		}

		/** For a scoped single-entry write, capture the target's existing footprint before
		 *  processing so cleanup can be restricted to it. */
		TOptional<TSet<FString>> RestrictPaths;
		TOptional<TSet<FString>> RestrictBoxPaths;
		if (!EntryName.IsEmpty() && FindEntryNodes(EntryName).Num() > 1)
		{
			OutError = FGraphDslError::Make(ErrorCodes::DuplicateEntryLabel, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("Several entries in this graph share the label \"%s\", so a scoped write cannot pick one. Write the whole graph (drop the entry from the scope) instead."),
				*EntryName));
			return false;
		}
		if (!EntryName.IsEmpty() && Snapshot.IsSet())
		{
			UEdGraphNode* Target = FindEntryNode(EntryName);
			if (Target)
			{
				RestrictPaths = ReachableNodePaths(Target);
				if (OtherEntryIn(RestrictPaths.GetValue(), Target))
				{
					bScopedEntryOverlap = true; // typed flag: LowerEntry escalates on this
					OutError = FGraphDslError::Make(ErrorCodes::EntrySharesNodes, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("Entry \"%s\" shares nodes with another entry in this graph, so a scoped per-entry write is not safe. Write the whole graph (drop the entry from the scope) instead."),
						*EntryName));
					return false;
				}
				RestrictBoxPaths = OwnedBoxPaths(RestrictPaths.GetValue());
				// The entry's free-standing boxes print in its body, so its write owns them too.
				if (Setup.bWithCommentBoxes)
				{
					for (UEdGraphNode* Box : FreeCommentBoxesOf(Target))
					{
						RestrictBoxPaths->Add(Box->GetPathName());
					}
				}
			}
			else
			{
				RestrictPaths.Emplace();
				RestrictBoxPaths.Emplace();
			}
			if (bFailed)
			{
				OutError = FirstError;
				return false;
			}
		}

		struct FPreparedEntry
		{
			FString Head;
			FString Name;
			TArray<FDslForm> BodyStmts;
			FDslForm Form;
			UEdGraphNode* EventNode = nullptr;
			FSignatureSections Sections;
			// The item index of the first body statement.
			int32 BodyStart = 0;
			// The function whose signature the entry borrows through :!signature, or empty.
			FString SignatureSpelling;
			// Entry keyword arguments; applied as node configuration on every write.
			TArray<TPair<FString, FString>> Config;
			// Which form of a repeatable label this is, counted from zero; zero for any other label.
			int32 Occurrence = 0;
		};

		auto FailAndRollback = [this, &Snapshot, &OutError]()
		{
			if (Snapshot.IsSet())
			{
				RollbackSnapshot(Snapshot.GetValue());
			}
			AppendRefusalHint();
			OutError = FirstError;
			return false;
		};

		// Create every entry before processing bodies so forward references are available.
		TArray<FPreparedEntry> Prepared;
		int32 EventY = 0;
		// How many earlier forms named each repeatable label (lowercase), so each occurrence takes its own node.
		TMap<FString, int32> RepeatedLabelCounts;
		for (const FDslForm& Form : Forms)
		{
			if (!IsListLike(Form) || Form.Items.Num() < 2)
			{
				Fail(ErrorCodes::UnknownTopLevelForm, EGraphDslErrorKind::UnknownHead, FString::Printf(TEXT("Top-level form must be (event ...) or (fn ...): %s"), *DescribeForm(Form)), Form.Line);
				return FailAndRollback();
			}
			const FDslForm& Head = Form.Items[0];
			if (!IsSymbolNamed(Head, TEXT("event")) && !IsSymbolNamed(Head, TEXT("fn")) && !(IsSymbolForm(Head) && IsTunnelEntryHead(Head.StringValue)))
			{
				Fail(ErrorCodes::UnknownTopLevelForm, EGraphDslErrorKind::UnknownHead, FString::Printf(TEXT("Top-level form must start with \"event\", \"fn\", \"macro\" or \"collapsed\", got: %s"), *DescribeForm(Head)), Form.Line);
				return FailAndRollback();
			}

			// Entry names accept symbols or quoted strings only.
			FString Name;
			if (!Forms::TryNameText(Form.Items[1], Name))
			{
				Fail(ErrorCodes::InvalidDocumentName, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("(%s ...) name must be a name, got: %s"),
					*Form.Items[0].StringValue, *DescribeForm(Form.Items[1])), Form.Line);
				return FailAndRollback();
			}
			if (!EntryName.IsEmpty() && !Names::EqualsNoCase(Name, EntryName))
			{
				Fail(ErrorCodes::ScopedWriteRenamed, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("entry_name \"%s\" does not match the form (%s %s). A scoped write must contain only that one entry."),
					*EntryName, *Head.StringValue, *Name), Form.Line);
				return FailAndRollback();
			}
			/** Entry metadata sits between the label and the keyword arguments. :!signature names
			 *  the function whose parameters the entry borrows; it is what makes a dotted label the
			 *  handler's own function name rather than a member path. */
			FString SignatureSpelling;
			TOptional<ENodeEnabledState> SpelledState;
			int32 AfterMeta = 2;
			while (Form.Items.Num() > AfterMeta && Form.Items[AfterMeta].IsMetaKeyword())
			{
				const FString MetaName = Form.Items[AfterMeta].MetaName();
				if (Form.Items.Num() <= AfterMeta + 1)
				{
					Fail(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("(%s %s ...): metadata :!%s has no value"), *Head.StringValue, *Name, *MetaName),
						Form.Items[AfterMeta].Line);
					return FailAndRollback();
				}
				Meta::FDslMetaValue Value;
				FString Issue;
				const Meta::EDslMetaExtract Outcome = Meta::ExtractPair(
					MetaName, Form.Items[AfterMeta + 1], Meta::Keywords(), EntryMetaKeywords(), Value, Issue);
				if (Outcome == Meta::EDslMetaExtract::Error)
				{
					Fail(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs,
						FString::Printf(TEXT("(%s %s ...): %s"), *Head.StringValue, *Name, *Issue), Form.Line);
					return FailAndRollback();
				}
				if (Outcome == Meta::EDslMetaExtract::Ignored)
				{
					Diags.Warn(FString::Printf(TEXT("(%s %s ...): %s"), *Head.StringValue, *Name, *Issue));
				}
				if (Value.Is(Meta::SignatureToken))
				{
					if (!SignatureSpelling.IsEmpty())
					{
						Fail(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, FString::Printf(
							TEXT("(%s %s ...) carries more than one %s"),
							*Head.StringValue, *Name, Meta::SignatureToken), Form.Line);
						return FailAndRollback();
					}
					SignatureSpelling = Value.Name;
				}
				if (Value.Is(Meta::EnabledStateToken))
				{
					ENodeEnabledState State = ENodeEnabledState::Enabled;
					if (SpelledState.IsSet())
					{
						Fail(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, FString::Printf(
							TEXT("(%s %s ...) carries more than one %s"), *Head.StringValue, *Name, Meta::EnabledStateToken), Form.Line);
						return FailAndRollback();
					}
					if (!Meta::ParseEnabledState(Value.Name, State))
					{
						Fail(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, FString::Printf(
							TEXT("(%s %s ...): %s takes Enabled, Disabled, or DevelopmentOnly, got `%s`"),
							*Head.StringValue, *Name, Meta::EnabledStateToken, *Value.Name), Form.Line);
						return FailAndRollback();
					}
					SpelledState = State;
				}
				AfterMeta += 2;
			}
			if (!SignatureSpelling.IsEmpty()
				&& !Head.StringValue.Equals(TEXT("event"), ESearchCase::CaseSensitive))
			{
				Fail(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(%s %s ...): %s belongs to an (event ...) entry; a function's parameters are its own."),
					*Head.StringValue, *Name, Meta::SignatureToken), Form.Line);
				return FailAndRollback();
			}
			/** Keyword arguments after the entry name write node configuration (input event
			 *  flags). They precede any (params ...) section. */
			TArray<TPair<FString, FString>> ConfigPairs;
			int32 AfterConfig = AfterMeta;
			while (Form.Items.Num() > AfterConfig
				&& Form.Items[AfterConfig].Kind == EDslFormKind::Symbol
				&& Form.Items[AfterConfig].IsKeyword() && !Form.Items[AfterConfig].IsMetaKeyword())
			{
				const FString Key = Form.Items[AfterConfig].KeywordBody();
				if (Form.Items.Num() <= AfterConfig + 1)
				{
					Fail(ErrorCodes::EntryConfigInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("entry keyword :%s has no value"), *Key), Form.Items[AfterConfig].Line);
					return FailAndRollback();
				}
				const FDslForm& Value = Form.Items[AfterConfig + 1];
				FString ValueText;
				if (Value.Kind == EDslFormKind::Bool)
				{
					ValueText = Value.bBoolValue ? TEXT("true") : TEXT("false");
				}
				else if (!Forms::TryNameText(Value, ValueText))
				{
					Fail(ErrorCodes::EntryConfigInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("entry keyword :%s takes a plain value, got: %s"), *Key, *DescribeForm(Value)),
						Value.Line > 0 ? Value.Line : Form.Line);
					return FailAndRollback();
				}
				ConfigPairs.Emplace(Key, ValueText);
				AfterConfig += 2;
			}
			// Signature sections follow the entry keywords, each at most once and in this order.
			FSignatureSections Sections;
			int32 BodyStart = AfterConfig;
			const TPair<const TCHAR*, int32*> SectionSlots[] = {
				{ TEXT("params"), &Sections.Params },
				{ TEXT("returns"), &Sections.Returns },
				{ TEXT("locals"), &Sections.Locals },
			};
			for (const TPair<const TCHAR*, int32*>& Slot : SectionSlots)
			{
				if (Form.Items.Num() <= BodyStart || Form.Items[BodyStart].Kind != EDslFormKind::List
					|| !Form.Items[BodyStart].Head().Equals(Slot.Key, ESearchCase::CaseSensitive))
				{
					continue;
				}
				if (!ValidateSectionDecls(Form.Items[BodyStart]))
				{
					return FailAndRollback();
				}
				*Slot.Value = BodyStart++;
			}
			if (!Head.StringValue.Equals(TEXT("fn"), ESearchCase::CaseSensitive))
			{
				// An event returns nothing, and only a function graph holds local variables.
				for (const int32 SectionIndex : { Sections.Returns, Sections.Locals })
				{
					if (SectionIndex != INDEX_NONE)
					{
						Fail(ErrorCodes::SectionNotApplicable, EGraphDslErrorKind::BadArgs, FString::Printf(
							TEXT("(%s %s ...) cannot carry a (%s ...) section - outputs and local variables belong to a function, so declare them on (fn ...)"),
							*Head.StringValue, *Name, *Form.Items[SectionIndex].Head()), Form.Items[SectionIndex].Line);
						return FailAndRollback();
					}
				}
			}
			// The section heads are reserved and cannot be node calls elsewhere in the body.
			for (int32 Index = BodyStart; Index < Form.Items.Num(); ++Index)
			{
				const FDslForm& Item = Form.Items[Index];
				if (Item.Kind == EDslFormKind::List && IsSignatureSectionHead(Item.Head()))
				{
					const bool bParams = Item.Head().Equals(TEXT("params"), ESearchCase::CaseSensitive);
					Fail(bParams ? ErrorCodes::ParamsMisplaced : ErrorCodes::SectionMisplaced, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("(%s ...) must be a single section of the entry's header: (params ...), (returns ...) and (locals ...) follow the entry name in that order, before the body"),
						*Item.Head()), Item.Line);
					return FailAndRollback();
				}
			}
			TArray<FDslForm> BodyStmts = SliceBody(Form, BodyStart);

			int32 Occurrence = 0;
			if (IsRepeatableEntryLabel(Name))
			{
				Occurrence = RepeatedLabelCounts.FindOrAdd(Name.ToLower())++;
			}
			UEdGraphNode* EventNode = FindEntryNode(Name, Occurrence);
			// A macro's or collapsed graph's entry tunnel answers only to its own head.
			if (EventNode && !bFailed && !IsTunnelEntryHead(Head.StringValue) && IsTunnelEntryInfo(OpNodeInfo(EventNode)))
			{
				const TCHAR* TunnelHead = TunnelEntryHead(*Setup.Graph);
				Fail(ErrorCodes::UnsupportedGraph, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(%s `%s` ...) names the entry of the %s \"%s\"; write (%s `%s` ...)."),
					*Head.StringValue, *Name, FCString::Strcmp(TunnelHead, MacroHead) == 0 ? TEXT("macro") : TEXT("collapsed graph"),
					*Setup.Graph->GetName(), TunnelHead, *Name), Form.Line);
				return FailAndRollback();
			}
			if (EventNode && !bFailed)
			{
				/** One spelling per node: the entry and the node it adopts must agree on the
				 *  borrowed signature, so a missing key never edits a handler and a present one
				 *  never edits another entry kind that happens to share the label. */
				FString FoundSpelling, FoundName;
				const FBlueprintDslNodeInfo FoundInfo = OpNodeInfo(EventNode);
				const bool bFoundSignature = SplitSignatureEntry(FoundInfo.TypeId, FoundSpelling, FoundName);
				/** A dispatcher's handler is a custom event whose pins happen to match the dispatcher, so the
				 *  plain custom event text describes the same node and may edit it. */
				const bool bPlainCustomEvent = bFoundSignature && SignatureSpelling.IsEmpty()
					&& FoundInfo.NodeClass.Equals(UK2Node_CustomEvent::StaticClass()->GetName(), ESearchCase::CaseSensitive);
				if (!bFailed && !bPlainCustomEvent && bFoundSignature == SignatureSpelling.IsEmpty())
				{
					Fail(ErrorCodes::EntryCreateFailed, EGraphDslErrorKind::Schema, bFoundSignature
						? FString::Printf(
							TEXT("the entry \"%s\" borrows the signature `%s`; write (event `%s` %s `%s` ...)."),
							*Name, *FoundSpelling, *Name, Meta::SignatureToken, *FoundSpelling)
						: FString::Printf(
							TEXT("the entry \"%s\" borrows no signature, so it takes no %s."),
							*Name, Meta::SignatureToken), Form.Line);
				}
				else if (!bFailed && !bPlainCustomEvent && bFoundSignature
					&& !Names::EqualsNoCase(FoundSpelling, SignatureSpelling))
				{
					Fail(ErrorCodes::EntryCreateFailed, EGraphDslErrorKind::Schema, FString::Printf(
						TEXT("the entry \"%s\" borrows the signature `%s`, not `%s`; a signature is not editable from text."),
						*Name, *FoundSpelling, *SignatureSpelling), Form.Line);
				}
				if (bFailed)
				{
					WrapEntryContext(Head.StringValue, Name);
					return FailAndRollback();
				}
			}
			if (!EventNode && !bFailed)
			{
				const FString MarkedName = Name.StartsWith(UE::BlueprintReferences::CustomEventPrefix, ESearchCase::CaseSensitive)
					? Name.Mid(FCString::Strlen(UE::BlueprintReferences::CustomEventPrefix)) : FString();
				if (IsTunnelEntryHead(Head.StringValue))
				{
					// A macro or collapsed graph is made in the editor; its text only fills it.
					Fail(ErrorCodes::EntryCreateFailed, EGraphDslErrorKind::ApplyFailed, FString::Printf(
						TEXT("(%s `%s` ...) found no entry tunnel in the graph \"%s\"; create the %s in the Blueprint editor first."),
						*Head.StringValue, *Name, *Setup.Graph->GetName(), Head.StringValue.Equals(MacroHead, ESearchCase::CaseSensitive) ? TEXT("macro") : TEXT("collapsed graph")));
				}
				else if (!Head.StringValue.Equals(TEXT("event"), ESearchCase::CaseSensitive))
				{
					// A function graph exists before its text is written, so its entry is never created here.
					Fail(ErrorCodes::EntryCreateFailed, EGraphDslErrorKind::ApplyFailed, FString::Printf(
						TEXT("(fn `%s` ...) found no entry node in its function graph."), *Name));
				}
				else if (!MarkedName.IsEmpty() && SignatureSpelling.IsEmpty() && !NeedsCustomEventMarker(MarkedName))
				{
					Fail(ErrorCodes::EntryCreateFailed, EGraphDslErrorKind::Schema, FString::Printf(
						TEXT("custom event labels are bare; write (event `%s` ...)"), *MarkedName));
				}
				else
				{
					const FBlueprintDslNodeResult Result = Setup.Ops->CreateMemberNode(Setup.Graph,
						EntryIdentityForLabel(Name, SignatureSpelling), EBpMemberOpKind::EntryPoint, FIntPoint(0, EventY));
					if (!Result.bSuccess)
					{
						Fail(ErrorCodes::EntryCreateFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
					}
					else
					{
						RunCreatedNodes.Add(Result.Node);
						EventNode = Result.Node;
					}
				}
			}
			if (!bFailed && !EventNode)
			{
				Fail(ErrorCodes::EntryCreateFailed, EGraphDslErrorKind::ApplyFailed, FString::Printf(TEXT("Could not find or create entry node for \"%s\""), *Name));
			}
			if (!bFailed)
			{
				const FBlueprintDslNodeInfo EventInfo = OpNodeInfo(EventNode);
				// Remember where this entry sits so the caller can restore it after compiling.
				PlacedEntries.Emplace(EventNode, EventInfo.Position);
				// A placeholder is taken over whatever state the text spells; the claim applies that state.
				if (EventNode->IsAutomaticallyPlacedGhostNode())
				{
					PlanGhostClaim(EventNode, SpelledState);
				}
				else
				{
					ApplyEnabledState(EventNode, SpelledState);
				}
			}
			if (bFailed)
			{
				WrapEntryContext(Head.StringValue, Name);
				return FailAndRollback();
			}

			FPreparedEntry Entry;
			Entry.Head = Head.StringValue;
			Entry.Name = Name;
			Entry.BodyStmts = MoveTemp(BodyStmts);
			Entry.Form = Form;
			Entry.EventNode = EventNode;
			Entry.Sections = Sections;
			Entry.BodyStart = BodyStart;
			Entry.SignatureSpelling = SignatureSpelling;
			Entry.Config = MoveTemp(ConfigPairs);
			Entry.Occurrence = Occurrence;
			Prepared.Add(MoveTemp(Entry));
			EventY += 600; // vertical stride between newly created entry nodes
		}

		// Declarations apply before any body lowers, so a body can bind a parameter or read a local the write declares.
		bool bDeclared = false;
		for (const FPreparedEntry& Entry : Prepared)
		{
			bDeclared |= DeclareSignature(Entry.EventNode, Entry.Form, Entry.Head, Entry.Name, Entry.SignatureSpelling, Entry.Sections);
			if (bFailed)
			{
				WrapEntryContext(Entry.Head, Entry.Name);
				return FailAndRollback();
			}
		}
		if (bDeclared)
		{
			Setup.Ops->RefreshSkeleton(Setup.Graph);
			// Removing a local removes the nodes that read it, which the rest of the write must not visit.
			const TArray<UEdGraphNode*> LiveNodes = OpGetNodes();
			PreexistingNodes = PreexistingNodes.FilterByPredicate([&LiveNodes](UEdGraphNode* Node) { return LiveNodes.Contains(Node); });
			/** A result node made for the first output is the function's own, like one the write found, so the
			 *  cleanup removes it once the body's (return ...) places the one it reaches instead. A scoped write's
			 *  cleanup reaches only the entry's footprint, which was captured before this node existed. */
			if (Snapshot.IsSet())
			{
				for (UEdGraphNode* Node : LiveNodes)
				{
					if (!PreexistingNodes.Contains(Node) && NodeIsFixedKind(OpNodeInfo(Node), *UK2Node_FunctionResult::StaticClass()))
					{
						Snapshot->PreExistingPaths.Add(Node->GetPathName());
						if (RestrictPaths.IsSet())
						{
							RestrictPaths->Add(Node->GetPathName());
						}
					}
				}
			}
		}

		if (Setup.bDeclareOnly)
		{
			return true;
		}

		/** The held nodes a form may take over are those of its own entry, found before any body severs a link: never another
		 *  entry's, and never one that an existing root the document leaves out also reaches, since the write keeps that root and
		 *  taking the node over would cut it off. */
		TSet<UEdGraphNode*> KeptReach;
		{
			TSet<UEdGraphNode*> Written;
			for (const FPreparedEntry& Entry : Prepared)
			{
				Written.Add(Entry.EventNode);
			}
			for (UEdGraphNode* Node : PreexistingNodes)
			{
				if (IsRootNode(Node))
				{
					// A delete in a body may name only what its own entry reaches, measured before any body rewires.
					TSet<UEdGraphNode*> Footprint = DirectedFootprint(Node);
					if (!Written.Contains(Node))
					{
						KeptReach.Append(Footprint);
					}
					EntryFootprints.Emplace(Node, MoveTemp(Footprint));
				}
			}
			if (bFailed)
			{
				return FailAndRollback();
			}
		}
		for (const FPreparedEntry& Entry : Prepared)
		{
			TSet<UEdGraphNode*> Footprint;
			if (RestrictPaths.IsSet())
			{
				for (UEdGraphNode* Node : PreexistingNodes)
				{
					if (RestrictPaths->Contains(Node->GetPathName()))
					{
						Footprint.Add(Node);
					}
				}
			}
			else if (PreexistingNodes.Contains(Entry.EventNode))
			{
				Footprint = DirectedFootprint(Entry.EventNode);
			}
			CollectReusableNodes(Entry.EventNode, Footprint.Difference(KeptReach));
			if (bFailed)
			{
				return FailAndRollback();
			}
		}

		// Re-read entry pins because skeleton compilation may reconstruct them.
		for (const FPreparedEntry& Entry : Prepared)
		{
			// An entry present in the document owns a binding table even when it is empty.
			/** Each occurrence of a repeatable label is its own entry with its own bindings. A qualified (stale ...) names
			 *  the label, so the first occurrence keeps the bare key. */
			CurrentLedgerKey = Entry.Occurrence > 0
				? FString::Printf(TEXT("%s\x1f%d"), *Entry.Name.ToLower(), Entry.Occurrence)
				: Entry.Name.ToLower();
			CurrentEntryNode = Entry.EventNode;
			StaleLedgers.FindOrAdd(CurrentLedgerKey);

			const FBlueprintDslNodeInfo EventInfo = OpNodeInfo(Entry.EventNode);
			const FIntPoint EventPos = EventInfo.Position;

			// Configuration applies on every write: unnamed keys return to their defaults.
			if (!bFailed)
			{
				const FBlueprintDslOpResult ConfigResult = Setup.Ops->SetNodeConfig(Entry.EventNode, Entry.Config);
				if (!ConfigResult.bSuccess)
				{
					Fail(ErrorCodes::EntryConfigInvalid, EGraphDslErrorKind::BadArgs, ConfigResult.Error);
				}
			}

			const TOptional<FBlueprintDslPinRef> ThenPin = ExecOut(EventInfo, PinThen);
			FLowerCtx ChildCtx;
			if (ThenPin.IsSet())
			{
				ChildCtx.PendingExec.Add(ThenPin.GetValue());
			}

			// Parameter bindings use the decoded live pin names, including those this write declared.
			FBindings Bindings;
			for (const FBlueprintDslPinInfo& Pin : EventInfo.OutputPins)
			{
				if (!IsExecPin(Pin) && !Pin.Name.Equals(OutputDelegatePin, ESearchCase::CaseSensitive))
				{
					RegisterBinding(Bindings, Pin.Name, Pin.PinId);
				}
			}

			if (!bFailed && !Bindings.Contains(FDslName(TEXT("self"))) && UsesSymbol(Entry.BodyStmts, TEXT("self")))
			{
				UEdGraphNode* SelfNode = OpCreateNode(SelfRefType(), FIntPoint(EventPos.X, EventPos.Y - 80));
				if (SelfNode && !bFailed)
				{
					const FBlueprintDslNodeInfo SelfInfo = OpNodeInfo(SelfNode);
					for (const FBlueprintDslPinInfo& Pin : SelfInfo.OutputPins)
					{
						if (Pin.Name.Equals(TEXT("self"), ESearchCase::CaseSensitive))
						{
							Bindings.Add(FDslName(TEXT("self")), Pin.PinId);
							break;
						}
					}
				}
			}

			/** A held entry's old flow goes, whatever the body runs now: an empty body would otherwise leave it wired, and
			 *  the first statement relinks the then pin in any case. A then-less entry takes its flow in sections, and a
			 *  section the text leaves out or leaves bare runs nothing. */
			if (!bFailed && PreexistingNodes.Contains(Entry.EventNode))
			{
				for (const FBlueprintDslPinInfo& Pin : EventInfo.OutputPins)
				{
					if (IsExecPin(Pin) && (!ThenPin.IsSet() || Pin.Name.Equals(PinThen, ESearchCase::CaseSensitive)))
					{
						for (const FBlueprintDslPinRef& Linked : Pin.ConnectedPins)
						{
							OpDisconnect(Pin.PinId, Linked);
						}
					}
				}
			}

			if (!bFailed)
			{
				CurrentBodyStart = Entry.BodyStart;
				bCurrentBodyClaims = Setup.StatementClaims != nullptr && ThenPin.IsSet();
				bCurrentBodyTakesFreeBoxes = ThenPin.IsSet();
				if (ThenPin.IsSet())
				{
					ProcessStmts(Entry.BodyStmts, Bindings, ChildCtx);
				}
				else
				{
					// A then-less entry (input events) takes its flow in named sections.
					ProcessSectionedEntryBody(Entry.BodyStmts, EventInfo, Bindings, ChildCtx);
				}
			}
			if (!bFailed)
			{
				// Nothing after this entry can resolve its remaining deferred literals.
				DrainDeferredLiterals(/*bForce*/ true);
			}
			if (bFailed)
			{
				WrapEntryContext(Entry.Head, Entry.Name);
				return FailAndRollback();
			}
		}
		CurrentLedgerKey.Reset();
		CurrentEntryNode = nullptr;

		// Resolve deferred wires after all producer bindings are known.
		ResolveStaleWires(/*bScopedWrite*/ !EntryName.IsEmpty());
		RestoreLinksOrder();
		if (bFailed)
		{
			return FailAndRollback();
		}

		// Goto wires resolve once every labeled statement's node exists.
		ResolveGotoWires();
		if (bFailed)
		{
			return FailAndRollback();
		}

		// Create Event binding requires OutputDelegate wiring to exist first.
		for (const TPair<UEdGraphNode*, FString>& Deferred : DeferredCreateDelegate)
		{
			OpSetCreateDelegateEvent(Deferred.Key, CustomEventFuncNameForLabel(Deferred.Value));
			if (bFailed)
			{
				return FailAndRollback();
			}
		}

		ReconcileAfterLower();
		if (bFailed)
		{
			return FailAndRollback();
		}

		CommitGhostClaims();
		if (bFailed)
		{
			return FailAndRollback();
		}

		if (Setup.StatementClaims != nullptr)
		{
			RestoreKnots();
		}

		DeleteAnchors();
		if (bFailed)
		{
			return FailAndRollback();
		}

		if (Snapshot.IsSet())
		{
			DeleteStale(Snapshot.GetValue(), RestrictPaths.IsSet() ? &RestrictPaths.GetValue() : nullptr);
			if (Setup.bWithCommentBoxes && !Snapshot->PreExistingCommentPaths.IsEmpty())
			{
				TSet<UEdGraphNode*> WrittenEntries;
				for (const FPreparedEntry& Entry : Prepared)
				{
					WrittenEntries.Add(Entry.EventNode);
				}
				DeleteStaleComments(Snapshot.GetValue(), RestrictBoxPaths.IsSet() ? &RestrictBoxPaths.GetValue() : nullptr, WrittenEntries);
			}
			if (bFailed)
			{
				OutError = FirstError;
				return false;
			}
		}
		return true;
	}

	// Snapshot

	void FBlueprintDslLower::BuildSnapshot(FGraphSnapshot& OutSnapshot)
	{
		for (UEdGraphNode* Node : OpGetNodes())
		{
			const FString Path = Node->GetPathName();
			OutSnapshot.PreExistingPaths.Add(Path);
			const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
			// Capture exec and data links because anchored nodes are rewired in place.
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				if (!Pin.ConnectedPins.IsEmpty())
				{
					FGraphSnapshot::FExecConnection Connection;
					Connection.SrcNodePath = Path;
					Connection.SrcPinName = Pin.Name;
					for (const FBlueprintDslPinRef& Connected : Pin.ConnectedPins)
					{
						FGraphSnapshot::FStablePinRef Target;
						Target.NodePath = Connected.Node ? Connected.Node->GetPathName() : FString();
						Target.IndexId = Connected.IndexId;
						Target.bIsInput = true;
						Connection.Targets.Add(MoveTemp(Target));
					}
					OutSnapshot.Connections.Add(MoveTemp(Connection));
				}
			}
			// An anchor has its pin defaults rewritten in place, and a node a form takes over is reset first.
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				if (!IsExecPin(Pin))
				{
					FGraphSnapshot::FAnchorPinValue Value;
					Value.NodePath = Path;
					Value.IndexId = Pin.PinId.IndexId;
					Value.Value = Pin.Value;
					Value.StringTableId = Pin.StringTableId;
					Value.StringTableKey = Pin.StringTableKey;
					OutSnapshot.AnchorPinValues.Add(MoveTemp(Value));
				}
			}
			OutSnapshot.NodeNotes.Add(Path, { Info.Note, Info.bNotePinned });
			OutSnapshot.EnabledStates.Add(Path, { Node->GetDesiredEnabledState(), Node->HasUserSetTheEnabledState() });
		}
		/** A read shows what an entry reaches, so a node no root reaches and a box around none of those nodes are not in the
		 *  text: a write cannot have deleted them, and they stay. */
		TSet<UEdGraphNode*> Reached;
		for (UEdGraphNode* Node : OpGetNodes())
		{
			if (IsRootNode(Node))
			{
				Reached.Append(DirectedFootprint(Node));
			}
		}
		for (UEdGraphNode* Node : OpGetNodes())
		{
			if (!Reached.Contains(Node))
			{
				OutSnapshot.UnreadPaths.Add(Node->GetPathName());
			}
		}
		if (Setup.bWithCommentBoxes)
		{
			// A box is in the text only when it holds a reached node the read prints it for.
			const auto PrintsBox = [this, &Reached](UEdGraphNode* Member)
			{
				return Reached.Contains(Member) && PrintsCommentBox(OpNodeInfo(Member));
			};
			// A free-standing box prints in the body of the entry it belongs to, when there is one.
			const TArray<UEdGraphNode*> Nodes = OpGetNodes();
			const TArray<UEdGraphNode*> Entries = StatementBodyEntries();
			for (UEdGraphNode* Box : OpListCommentBoxes())
			{
				OutSnapshot.PreExistingCommentPaths.Add(Box->GetPathName());
				UEdGraphNode* FreeOwner = IsFreeCommentBox(Box, Nodes) ? FreeCommentBoxEntry(Box, Entries) : nullptr;
				const bool bPrintedFree = FreeOwner != nullptr;
				if (bPrintedFree)
				{
					OutSnapshot.FreeBoxOwners.Add(Box->GetPathName(), FreeOwner);
				}
				if (!bPrintedFree && !CommentBoxMembers(Box).ContainsByPredicate(PrintsBox))
				{
					OutSnapshot.UnreadCommentPaths.Add(Box->GetPathName());
				}
			}
		}
	}

	void FBlueprintDslLower::RollbackSnapshot(const FGraphSnapshot& Snapshot)
	{
		// Temporarily clear the first failure so wrappers can perform rollback; restore it after.
		const bool bWasFailed = bFailed;
		const FGraphDslError SavedError = FirstError;
		bFailed = false;
		FirstError = FGraphDslError();
		for (UEdGraphNode* Node : OpGetNodes())
		{
			if (!Snapshot.PreExistingPaths.Contains(Node->GetPathName()))
			{
				/** A refused delete must not abort the remaining restores. The failed write drops
				 * its warnings, so report through the log instead. */
				const FBlueprintDslOpResult Deleted = Setup.Ops->DeleteNode(Node);
				if (!Deleted.bSuccess)
				{
					UE_LOGF(LogTemp, Warning,
						"BlueprintDsl: rollback could not delete a node created by the failed write: %ls",
						*Deleted.Error);
				}
			}
		}
		TMap<FString, UEdGraphNode*> PathToNode;
		for (UEdGraphNode* Node : OpGetNodes())
		{
			PathToNode.Add(Node->GetPathName(), Node);
		}
		for (const FGraphSnapshot::FExecConnection& Connection : Snapshot.Connections)
		{
			UEdGraphNode* const* SrcNode = PathToNode.Find(Connection.SrcNodePath);
			if (!SrcNode)
			{
				continue;
			}
			const FBlueprintDslNodeInfo SrcInfo = Setup.Ops->GetNodeInfo(*SrcNode);
			const FBlueprintDslPinInfo* SrcPin = nullptr;
			for (const FBlueprintDslPinInfo& Pin : SrcInfo.OutputPins)
			{
				if (Pin.Name.Equals(Connection.SrcPinName, ESearchCase::CaseSensitive))
				{
					SrcPin = &Pin;
					break;
				}
			}
			if (!SrcPin)
			{
				continue;
			}
			for (const FGraphSnapshot::FStablePinRef& Target : Connection.Targets)
			{
				UEdGraphNode* const* TgtNode = PathToNode.Find(Target.NodePath);
				if (!TgtNode)
				{
					continue;
				}
				// Reconnecting a live link would duplicate it.
				bool bStillLinked = false;
				for (const FBlueprintDslPinRef& Live : SrcPin->ConnectedPins)
				{
					bStillLinked |= Live.Node == *TgtNode && Live.IndexId == Target.IndexId;
				}
				if (bStillLinked)
				{
					continue;
				}
				const FBlueprintDslNodeInfo TgtInfo = Setup.Ops->GetNodeInfo(*TgtNode);
				const TArray<FBlueprintDslPinInfo>& TgtPins = Target.bIsInput ? TgtInfo.InputPins : TgtInfo.OutputPins;
				for (const FBlueprintDslPinInfo& Pin : TgtPins)
				{
					if (Pin.PinId.IndexId == Target.IndexId)
					{
						Setup.Ops->ConnectPins(SrcPin->PinId, Pin.PinId);
						break;
					}
				}
			}
		}
		// The user-set flag is part of the state: it is what separates a placeholder from a node the user disabled.
		for (const TPair<FString, FGraphSnapshot::FEnabledState>& Saved : Snapshot.EnabledStates)
		{
			UEdGraphNode* const* Node = PathToNode.Find(Saved.Key);
			if (Node && ((*Node)->GetDesiredEnabledState() != Saved.Value.State || (*Node)->HasUserSetTheEnabledState() != Saved.Value.bUserSet))
			{
				(*Node)->SetEnabledState(Saved.Value.State, Saved.Value.bUserSet);
			}
		}
		for (const TPair<FString, FGraphSnapshot::FNodeNote>& Saved : Snapshot.NodeNotes)
		{
			UEdGraphNode* const* Node = PathToNode.Find(Saved.Key);
			if (Node && AdoptedNodes.Contains(*Node))
			{
				Setup.Ops->SetNodeNote(*Node, Saved.Value.Text);
				Setup.Ops->SetNodeNotePinned(*Node, Saved.Value.bPinned);
			}
		}
		// Restore defaults an anchor rewrote in place or a taken-over node was reset from.
		for (const FGraphSnapshot::FAnchorPinValue& Saved : Snapshot.AnchorPinValues)
		{
			UEdGraphNode* const* Node = PathToNode.Find(Saved.NodePath);
			if (!Node)
			{
				continue;
			}
			const FBlueprintDslNodeInfo Info = Setup.Ops->GetNodeInfo(*Node);
			if (!AdoptedNodes.Contains(*Node) && AnchorKindOfClass(Info.NodeClass) == EBpAnchorKind::None)
			{
				continue;
			}
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				if (Pin.PinId.IndexId == Saved.IndexId)
				{
					const bool bSameValue = Pin.Value.Equals(Saved.Value, ESearchCase::CaseSensitive)
						&& Pin.StringTableId.Equals(Saved.StringTableId, ESearchCase::CaseSensitive)
						&& Pin.StringTableKey.Equals(Saved.StringTableKey, ESearchCase::CaseSensitive);
					if (bSameValue)
					{
						break;
					}
					if (Saved.StringTableId.IsEmpty())
					{
						Setup.Ops->SetPinValue(Pin.PinId, Saved.Value);
					}
					else
					{
						Setup.Ops->SetPinStringTableText(Pin.PinId, Saved.StringTableId, Saved.StringTableKey);
					}
					break;
				}
			}
		}
		bFailed = bWasFailed;
		FirstError = SavedError;
	}

	void FBlueprintDslLower::DeleteStaleComments(const FGraphSnapshot& Snapshot, const TSet<FString>* RestrictBoxPaths, const TSet<UEdGraphNode*>& WrittenEntries)
	{
		for (UEdGraphNode* Box : OpListCommentBoxes())
		{
			const FString Path = Box->GetPathName();
			if (!Snapshot.PreExistingCommentPaths.Contains(Path) || Snapshot.UnreadCommentPaths.Contains(Path))
			{
				continue;
			}
			if ((RestrictBoxPaths && !RestrictBoxPaths->Contains(Path)) || ReusedFreeBoxes.Contains(Box))
			{
				continue;
			}
			// A free-standing box prints in its entry's body, so only a write that holds that entry can leave it out.
			UEdGraphNode* const* FreeOwner = Snapshot.FreeBoxOwners.Find(Path);
			if (FreeOwner && !WrittenEntries.Contains(*FreeOwner))
			{
				continue;
			}
			OpRemoveCommentBox(Box);
		}
	}

	void FBlueprintDslLower::DeleteStale(const FGraphSnapshot& Snapshot, const TSet<FString>* RestrictPaths)
	{
		// Directed reachability: exec outputs forward, data inputs back to their producers.
		TMap<FString, FString> TypeIdByPath;
		TMap<FString, bool> IsRootByPath;
		TMap<FString, TArray<FString>> NeighborsByPath;
		TSet<FString> AnchorPaths;
		for (UEdGraphNode* Node : OpGetNodes())
		{
			const FString Path = Node->GetPathName();
			const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
			TypeIdByPath.Add(Path, Info.TypeId);
			/** Anchors cannot be recreated, so they are never deleted. They are not roots: an anchor
			 *  the document omits keeps none of its old producers or successors. A macro's or collapsed
			 *  graph's tunnels are its boundary, which only the editor changes, so they are kept too, and
			 *  so is a pure collapsed node holding a collapsed graph that reads as an entry of its own. */
			if (AnchorKindOfClass(Info.NodeClass) != EBpAnchorKind::None || IsCollapsedAnchor(Node) || HoldsCollapsedAnchor(Node)
				|| NodeClassIs(Info.NodeClass, *UK2Node_Tunnel::StaticClass()))
			{
				AnchorPaths.Add(Path);
			}
			bool bHasExecOut = false;
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				bHasExecOut |= IsExecPin(Pin);
			}
			bool bHasExecIn = false;
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				bHasExecIn |= IsExecPin(Pin);
			}
			IsRootByPath.Add(Path, bHasExecOut && !bHasExecIn);
			TArray<FString>& Neighbors = NeighborsByPath.Add(Path);
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				if (IsExecPin(Pin))
				{
					for (const FBlueprintDslPinRef& Connected : Pin.ConnectedPins)
					{
						if (Connected.Node)
						{
							Neighbors.Add(Connected.Node->GetPathName());
						}
					}
				}
			}
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				if (!IsExecPin(Pin))
				{
					for (const FBlueprintDslPinRef& Connected : Pin.ConnectedPins)
					{
						if (Connected.Node)
						{
							Neighbors.Add(Connected.Node->GetPathName());
						}
					}
				}
			}
		}

		/** Exclude existing entry nodes whose type this lowerer has just recreated. An entry a form wrote stays a
		 *  root: a repeatable label's later occurrence makes a node with the same type as the one an earlier occurrence kept. */
		TSet<FString> WrittenEntryPaths;
		for (const TPair<UEdGraphNode*, FIntPoint>& Placed : PlacedEntries)
		{
			WrittenEntryPaths.Add(Placed.Key->GetPathName());
		}
		TSet<FDslName> NewRootTypeIds;
		for (const TPair<FString, bool>& Pair : IsRootByPath)
		{
			if (Pair.Value && !Snapshot.PreExistingPaths.Contains(Pair.Key))
			{
				NewRootTypeIds.Add(FDslName(TypeIdByPath.FindChecked(Pair.Key)));
			}
		}
		TArray<FString> RootPaths;
		for (const TPair<FString, bool>& Pair : IsRootByPath)
		{
			if (Pair.Value && (WrittenEntryPaths.Contains(Pair.Key) || !(Snapshot.PreExistingPaths.Contains(Pair.Key)
				&& NewRootTypeIds.Contains(FDslName(TypeIdByPath.FindChecked(Pair.Key))))))
			{
				RootPaths.Add(Pair.Key);
			}
		}
		/** A node the read did not show stays, so what it runs and the values it reads stay with it, even when a written
		 *  entry reached them before and reaches them no longer. An anchor is no root even then, as above. */
		for (const FString& Path : Snapshot.UnreadPaths)
		{
			if (NeighborsByPath.Contains(Path) && !AnchorPaths.Contains(Path))
			{
				RootPaths.Add(Path);
			}
		}

		TSet<FString> Visited;
		TArray<FString> Queue = RootPaths; // Pop() takes from the end: depth-first order
		while (!Queue.IsEmpty())
		{
			const FString Path = Queue.Pop();
			if (Visited.Contains(Path))
			{
				continue;
			}
			Visited.Add(Path);
			if (const TArray<FString>* Neighbors = NeighborsByPath.Find(Path))
			{
				Queue.Append(*Neighbors);
			}
		}

		TSet<FString> StalePaths;
		for (const FString& Path : Snapshot.PreExistingPaths)
		{
			if (!Visited.Contains(Path) && !AnchorPaths.Contains(Path) && TypeIdByPath.Contains(Path) && !Snapshot.UnreadPaths.Contains(Path))
			{
				StalePaths.Add(Path);
			}
		}
		if (RestrictPaths)
		{
			StalePaths = StalePaths.Intersect(*RestrictPaths);
		}

		/** Outputs belong to the function rather than to a node execution reaches, so the last result node stays
		 *  while it carries any, even when no statement runs into it. */
		int32 ResultNodesLeft = 0;
		for (UEdGraphNode* Node : OpGetNodes())
		{
			ResultNodesLeft += NodeIsFixedKind(OpNodeInfo(Node), *UK2Node_FunctionResult::StaticClass()) ? 1 : 0;
		}
		for (UEdGraphNode* Node : OpGetNodes())
		{
			if (!StalePaths.Contains(Node->GetPathName()))
			{
				continue;
			}
			// Placeholder nodes never read, so a write that omits them has not dropped them.
			if (Node->IsAutomaticallyPlacedGhostNode())
			{
				continue;
			}
			/** Keep undeletable nodes, such as a function Return Node, without treating them as roots.
			 *  Omitted upstream producers can then be removed, leaving their inputs disconnected. */
			if (!Node->CanUserDeleteNode())
			{
				Diags.Warn(FString::Printf(
					TEXT("node \"%s\" is not referenced by the document but cannot be deleted, so it was kept"),
					*Node->GetName()));
				continue;
			}
			const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
			if (NodeIsFixedKind(Info, *UK2Node_FunctionResult::StaticClass()))
			{
				const bool bCarriesOutputs = Info.InputPins.ContainsByPredicate([](const FBlueprintDslPinInfo& Pin) { return !IsExecPin(Pin); });
				if (ResultNodesLeft == 1 && bCarriesOutputs)
				{
					continue;
				}
				--ResultNodesLeft;
			}
			OpDeleteNode(Node);
		}
	}
}
