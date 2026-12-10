// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslRaise.h"

#include "BlueprintDslShared.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "EdGraph/EdGraphNode.h"
#include "GraphDsl/GraphDslDomain.h"
#include "GraphDsl/GraphDslPropertyCodec.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslNames.h"
#include "K2Node_CallFunction.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_FormatText.h"
#include "K2Node_GetClassDefaults.h"
#include "K2Node_Select.h"
#include "K2Node_Self.h"
#include "K2Node_SetFieldsInStruct.h"
#include "K2Node_VariableSet.h"

// Expression emission: pin sources, shorthand forms, split-pin collapse, and call arguments.

namespace UE::GraphDsl::BlueprintDsl
{
	namespace
	{
		/** Whether an unconnected pin has no literal spelling, so emitting one would produce text
		 *  a write cannot apply. An empty struct or container default has no literal, and K2
		 *  refuses any default on a by-ref parameter (EdGraphSchema_K2's BadRefDefaultVal). */
		bool HasNoDefaultSpelling(const FBlueprintDslPinInfo& Pin)
		{
			return Pin.Facts.bIsReference
				|| (!Pin.HasValue() && Pin.Facts.IsEmptyDefaultInexpressible());
		}
	}

	FDslForm FBlueprintDslRaise::DefaultForm(const FBlueprintDslPinInfo& Pin)
	{
		if (!Pin.StringTableId.IsEmpty())
		{
			return MakeStringTableForm(Pin.StringTableId, Pin.StringTableKey);
		}
		FString Error;
		FDslForm Form = PinDefaultForm(Pin.Value, Pin.TypeId, Pin.Facts, &Error);
		if (!Error.IsEmpty())
		{
			Fail(ErrorCodes::PinDefaultUnreadable, EGraphDslErrorKind::Schema, FString::Printf(
				TEXT("Pin \"%s\": %s; fix the value in the editor."), *Pin.Name, *Error));
		}
		return Form;
	}

	FDslForm FBlueprintDslRaise::EmitExpr(const FBlueprintDslPinInfo& PinInfo, FBindings& Bindings, TSet<FOutKey>* Visiting)
	{
		if (PinInfo.ConnectedPins.IsEmpty())
		{
			/** A positional slot cannot be dropped without shifting the arguments after it, so an
			 *  unspellable default becomes '_' and the pin keeps the default it already has. */
			if (HasNoDefaultSpelling(PinInfo))
			{
				return Placeholder();
			}
			return DefaultForm(PinInfo);
		}

		/** The snapshot resolves reroutes and composite boundaries before emission. Dead ends
		 *  become literals, and malformed cycles retain an error result. Emission may read nodes on
		 *  demand, which can invalidate the snapshot's view, so the sources are copied. */
		const TArray<FBlueprintDslDataSource> Sources(Snapshot.DataSourcesFor(PinInfo));
		if (Sources.Num() < 2)
		{
			return EmitResolvedSource(PinInfo, Sources.IsEmpty() ? nullptr : &Sources[0], Bindings, Visiting);
		}
		// A pin with several links, such as a call's target, reads every source so a write keeps them all.
		FDslForm Links = FDslForm::MakeList({ FDslForm::MakeSymbol(LinksHead) });
		for (const FBlueprintDslDataSource& Source : Sources)
		{
			Links.Items.Add(EmitResolvedSource(PinInfo, &Source, Bindings, Visiting));
		}
		return Links;
	}

	FDslForm FBlueprintDslRaise::EmitResolvedSource(const FBlueprintDslPinInfo& PinInfo, const FBlueprintDslDataSource* Source, FBindings& Bindings, TSet<FOutKey>* Visiting)
	{
		if (!Source)
		{
			// Every connected pin should have a resolved snapshot source.
			Fail(ErrorCodes::NodeInfoUnreadable, EGraphDslErrorKind::Internal, TEXT("Could not read node info - graph may be in a bad state."));
		}
		else if (Source->Kind == FBlueprintDslDataSource::EKind::KnotCycle)
		{
			Fail(ErrorCodes::KnotCycle, EGraphDslErrorKind::Internal, TEXT("Cycle detected in reroute (knot) nodes - graph is malformed."));
		}
		else if (Source->Kind == FBlueprintDslDataSource::EKind::TunnelCycle)
		{
			Fail(ErrorCodes::TunnelCycle, EGraphDslErrorKind::Internal, TEXT("Cycle detected across collapsed-graph boundaries - graph is malformed."));
		}
		if (bFailed || !Source)
		{
			return Placeholder();
		}
		if (Source->Kind == FBlueprintDslDataSource::EKind::Literal)
		{
			// A dead end with no pin of its own reads as this pin's empty default.
			return Source->LiteralPin ? DefaultForm(*Source->LiteralPin) : PinDefaultForm(FString(), PinInfo.TypeId, PinInfo.Facts);
		}

		const FNodeKey SrcNode = Source->Node;
		const int32 OutputIdx = Source->OutputIdx;
		const FBlueprintDslNodeInfo& SrcInfo = InfoFor(SrcNode);
		// Treat malformed connection indices as recoverable graph errors.
		if (OutputIdx < 0 || OutputIdx >= SrcInfo.OutputPins.Num())
		{
			Fail(ErrorCodes::PinIndexOutOfRange, EGraphDslErrorKind::Internal, FString::Printf(
				TEXT("Pin index %d out of range on \"%s\" (has %d output pins) - graph may be malformed."),
				OutputIdx, *SrcInfo.TypeId, SrcInfo.OutputPins.Num()));
			return Placeholder();
		}

		return EmitSourceExprResolved(SrcNode, SrcInfo, OutputIdx, Bindings, Visiting,
			/*bAsSplitSource*/ false, /*bReadsSingleOutput*/ true);
	}

	FDslForm FBlueprintDslRaise::EmitBinopExpr(const FString& Op, const FBlueprintDslNodeInfo& SrcInfo, FBindings& Bindings, TSet<FOutKey>& Visiting)
	{
		/** A split operand reads as one value, like a split call argument. A comparison compares its
		 *  first two inputs, and any further input (its tolerance) is named like a call's pin. */
		const TArray<FInputSlot> Slots = InputSlots(SrcInfo, DataIns(SrcInfo));
		const int32 NumOperands = IsComparisonOp(Op) ? 2 : Slots.Num();
		FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(Op) });
		for (int32 Index = 0; Index < Slots.Num(); ++Index)
		{
			const FBlueprintDslPinInfo* Pin = Slots[Index].Pin;
			if (Index >= NumOperands)
			{
				if (Pin && (!Pin->ConnectedPins.IsEmpty() || (Pin->HasValue() && !HasNoDefaultSpelling(*Pin))))
				{
					Form.Items.Add(KeywordName(Pin->KeywordSpelling()));
					Form.Items.Add(EmitExpr(*Pin, Bindings, &Visiting));
				}
				continue;
			}
			FDslForm Expr = SlotForm(SrcInfo, Slots[Index], Bindings, &Visiting);
			/** An operand the compiler converts on its way into the pin is spelled inside that
			 *  conversion; wiring the bare source would type the operator from the source instead. */
			Form.Items.Add(!Pin || Pin->ImplicitConversion.IsEmpty() ? MoveTemp(Expr)
				: FDslForm::MakeList({ GraphName(Pin->ImplicitConversion), MoveTemp(Expr) }));
		}
		// Vector subtraction can also have a zero-valued A pin, but only scalars support unary minus.
		auto IsScalarNumeric = [](const FBpPinFacts& Facts)
		{
			return Facts.IsScalar(EBpPinCategory::Int) || Facts.IsScalar(EBpPinCategory::Int64)
				|| Facts.IsScalar(EBpPinCategory::Real) || Facts.IsScalar(EBpPinCategory::Byte)
				|| Facts.IsWildcard();
		};
		// The zero the write puts on A spells in A's own form: 0 on an int pin, 0.0 on a real pin.
		const bool bZeroA = (Form.Items[1].Kind == EDslFormKind::Int && Form.Items[1].IntValue == 0)
			|| (Form.Items[1].Kind == EDslFormKind::Float && Form.Items[1].FloatValue == 0.0);
		if (Op.Equals(TEXT("-"), ESearchCase::CaseSensitive) && Slots.Num() == 2 && Slots[0].Pin
			&& bZeroA && IsScalarNumeric(Slots[0].Pin->Facts))
		{
			Form.Items.RemoveAt(1);
		}
		AppendEnabledStateMeta(SrcInfo, Form);
		return Form;
	}

	FDslForm FBlueprintDslRaise::EmitNotExpr(const FBlueprintDslNodeInfo& SrcInfo, FBindings& Bindings, TSet<FOutKey>& Visiting)
	{
		const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(SrcInfo);
		FDslForm Operand = Ins.Num() > 0 ? EmitExpr(*Ins[0], Bindings, &Visiting) : Placeholder();
		FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("not")), MoveTemp(Operand) });
		AppendEnabledStateMeta(SrcInfo, Form);
		return Form;
	}

	namespace
	{
		// A memberless struct means every split member is at its default.
		bool IsBareStructForm(const FDslForm& Form)
		{
			return Form.Kind == EDslFormKind::List && Form.Items.Num() == 1
				&& IsSymbolNamed(Form.Items[0], TEXT("struct"));
		}
	}

	FDslForm FBlueprintDslRaise::EmitSelectExpr(const FBlueprintDslNodeInfo& SrcInfo, FBindings& Bindings, TSet<FOutKey>& Visiting)
	{
		/** (select `Type` value :`Case` result ...): the head spells the index type and each option
		 *  pin is a keyword argument named by SelectCaseKey, in pin order. An int or byte Select
		 *  lists every option, because the case list is what sizes the node; a bool or enum index
		 *  fixes the count, so their options at default stay unwritten. A split option reads as
		 *  one value, the way a split argument does. */
		UE::BlueprintReferences::EReferenceVerb SelectVerb;
		FString IndexType;
		SplitTypeId(SrcInfo.TypeId, SelectVerb, IndexType);
		if (SelectVerb != UE::BlueprintReferences::EReferenceVerb::Select)
		{
			IndexType.Reset();
		}
		if (IndexType.IsEmpty())
		{
			Fail(ErrorCodes::UnresolvedNodeType, EGraphDslErrorKind::Schema,
				TEXT("Select's index pin is untyped; wire it or change its type in the editor."));
			return Placeholder();
		}
		TArray<const FBlueprintDslPinInfo*> Options;
		const FBlueprintDslPinInfo* IndexPin = SplitSelectPins(DataIns(SrcInfo), Options);
		FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("select")), GraphName(IndexType),
			IndexPin ? EmitExpr(*IndexPin, Bindings, &Visiting) : Placeholder() });
		const bool bBoolIndex = IndexType.Equals(TEXT("bool"), ESearchCase::CaseSensitive);
		const bool bNumbered = IndexType.Equals(TEXT("int"), ESearchCase::CaseSensitive) || IndexType.Equals(TEXT("byte"), ESearchCase::CaseSensitive);
		const TArray<FInputSlot> Slots = InputSlots(SrcInfo, Options);
		for (int32 Index = 0; Index < Slots.Num(); ++Index)
		{
			const FInputSlot& Slot = Slots[Index];
			FDslForm Result = SlotForm(SrcInfo, Slot, Bindings, &Visiting);
			if (!bNumbered && (Slot.Pin ? Slot.Pin->ConnectedPins.IsEmpty() && Slot.Pin->bAtDefault : IsBareStructForm(Result)))
			{
				continue;
			}
			Form.Items.Add(KeywordName(SelectCaseKey(Slot.Pin ? Slot.Pin->Name : Slot.SplitParent->PinName, Index, bBoolIndex)));
			Form.Items.Add(MoveTemp(Result));
		}
		AppendTerminalTypeMeta(SrcInfo, Form, Bindings);
		AppendEnabledStateMeta(SrcInfo, Form);
		return Form;
	}

	FDslForm FBlueprintDslRaise::EmitComponentExpr(const FString& Attr, const FBlueprintDslNodeInfo& SrcInfo, FBindings& Bindings, TSet<FOutKey>& Visiting)
	{
		const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(SrcInfo);
		FDslForm ObjExpr = Ins.Num() > 0 ? EmitExpr(*Ins[0], Bindings, &Visiting) : Placeholder();
		FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT(".") + Attr), MoveTemp(ObjExpr) });
		AppendEnabledStateMeta(SrcInfo, Form);
		return Form;
	}

	FDslForm FBlueprintDslRaise::EmitSourceExprResolved(FNodeKey SrcNode, const FBlueprintDslNodeInfo& SrcInfo, int32 OutputIdx, FBindings& Bindings, TSet<FOutKey>* Visiting, bool bAsSplitSource, bool bReadsSingleOutput)
	{
		// Attribute the resolved producer to the enclosing form.
		Touch(SrcNode);
		// Hoist planning can pass an unchecked connection index from a malformed graph.
		if (OutputIdx < 0 || OutputIdx >= SrcInfo.OutputPins.Num())
		{
			Fail(ErrorCodes::PinIndexOutOfRange, EGraphDslErrorKind::Internal, FString::Printf(
				TEXT("Pin index %d out of range on \"%s\" (has %d output pins) - graph may be malformed."),
				OutputIdx, *SrcInfo.TypeId, SrcInfo.OutputPins.Num()));
			return Placeholder();
		}
		const FBlueprintDslPinInfo& SrcPin = SrcInfo.OutputPins[OutputIdx];
		const FOutKey Key(SrcNode, OutputIdx);
		if (const FString* Bound = Bindings.Find(Key))
		{
			return LocalName(*Bound);
		}
		/** Split leaves can be read only through a Break binding. Break planning either binds each
		 *  reachable leaf or reports BreakUnspellable. Reaching this point would incorrectly select
		 *  the producer's default output, so it indicates an internal error rather than invalid DSL. */
		if (!bAsSplitSource && IsSplitLeafOutput(SrcNode, OutputIdx))
		{
			Fail(ErrorCodes::InternalInvariant, EGraphDslErrorKind::Internal, FString::Printf(
				TEXT("Split-leaf output \"%s\" of %s escaped Break planning - graph raise bookkeeping bug."),
				*SrcPin.Name, *SrcInfo.TypeId));
			return Placeholder();
		}

		// Event-entry delegate outputs reference the entry because entry nodes cannot be inlined.
		if (SrcPin.Name.Equals(OutputDelegatePin, ESearchCase::CaseSensitive) && IsEntryNode(SrcInfo)
			&& IsEntryTypeId(SrcInfo.TypeId))
		{
			return FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("delegate")),
				GraphName(EntryLabel(SrcNode)) });
		}

		// Unbound impure outputs use deferred references; inlining would duplicate execution.
		if (ReadsStale(Key, Bindings))
		{
			return EmitStaleRead(Key, SrcPin.Name, SrcInfo.TypeId);
		}

		TSet<FOutKey> LocalVisiting;
		if (Visiting)
		{
			LocalVisiting = *Visiting;
		}
		if (LocalVisiting.Contains(Key))
		{
			Fail(ErrorCodes::DataflowCycle, EGraphDslErrorKind::Internal, FString::Printf(
				TEXT("Cycle detected in data-flow graph at \"%s\" - graph is malformed."), *SrcInfo.TypeId));
			return Placeholder();
		}
		LocalVisiting.Add(Key);

		const FString TypeId = ResolveEmitTypeId(SrcInfo);

		if (NodeIsFixedKind(SrcInfo, *UK2Node_Self::StaticClass()))
		{
			return FDslForm::MakeSymbol(TEXT("self"));
		}

		if (IsMakeLiteralType(TypeId))
		{
			const TArray<const FBlueprintDslPinInfo*> LiteralIns = DataIns(SrcInfo);
			if (!LiteralIns.IsEmpty() && LiteralIns[0]->ConnectedPins.IsEmpty())
			{
				return DefaultForm(*LiteralIns[0]);
			}
		}

		if (const FString* Op = FindOpForTypeId(TypeId))
		{
			return EmitBinopExpr(*Op, SrcInfo, Bindings, LocalVisiting);
		}

		// Split inputs shift operand indices and cannot use fixed-shape shorthand.
		const bool bHasSplitInputs = SnapFor(SrcNode).bHasSplitInputs;

		if (!bHasSplitInputs && TypeId.Equals(NotBooleanType(), ESearchCase::CaseSensitive))
		{
			return EmitNotExpr(SrcInfo, Bindings, LocalVisiting);
		}

		if (NodeIsFixedKind(SrcInfo, *UK2Node_Select::StaticClass()) || IsSelectTypeId(SrcInfo.TypeId))
		{
			return EmitSelectExpr(SrcInfo, Bindings, LocalVisiting);
		}

		if (const FString* Attr = !bHasSplitInputs ? FindComponentAttr(TypeId, SrcPin.Name) : nullptr)
		{
			return EmitComponentExpr(*Attr, SrcInfo, Bindings, LocalVisiting);
		}

		TArray<FDslForm> Args = BuildArgForms(SrcInfo, Bindings, &LocalVisiting);
		FDslForm Form = FDslForm::MakeList({ GraphName(TypeId) });
		Form.Items.Append(MoveTemp(Args));
		// A struct make/break or a pure cast is a verb over its type reference, like statements.
		if (const TCHAR* Verb = EmitVerbFor(SrcInfo))
		{
			Form.Items.Insert(FDslForm::MakeSymbol(Verb), 0);
		}
		AppendCreateDelegateMeta(SrcInfo, Form);
		AppendTerminalTypeMeta(SrcInfo, Form, Bindings);
		AppendPureMeta(SrcInfo, Form);
		AppendEnabledStateMeta(SrcInfo, Form);
		/** Select non-first outputs explicitly. Do the same for nodes with hidden optional members,
		 *  because a fresh node may expose a different member as its first output. */
		const TArray<const FBlueprintDslPinInfo*> Outs = DataOuts(SrcInfo);
		TArray<FString> OptionalMembers;
		const bool bNeedsSelector = (!Outs.IsEmpty() && Outs[0] != &SrcPin)
			|| (bReadsSingleOutput && HidesOptionalPins(SrcInfo, EGPD_Output, OptionalMembers));
		if (bFailed)
		{
			return Placeholder();
		}
		if (bNeedsSelector)
		{
			if (IsComponentAttrName(SrcPin.Name))
			{
				// Component attributes reserve the same dotted syntax used by output selectors.
				Fail(ErrorCodes::ComponentAttrCollision, EGraphDslErrorKind::Schema, FString::Printf(
					TEXT("Data output \"%s\" of %s cannot be selected: its name spells the component-access attribute \".%s\", whose write meaning is fixed by the dialect table; this cannot round-trip."),
					*SrcPin.Name, *SrcInfo.TypeId, *SrcPin.Name));
				return Placeholder();
			}
			return FDslForm::MakeList({ GraphName(TEXT(".") + SrcPin.Name), MoveTemp(Form) });
		}
		return Form;
	}

	void FBlueprintDslRaise::AppendCreateDelegateMeta(const FBlueprintDslNodeInfo& Info, FDslForm& CallForm)
	{
		if (!Setup.bWithCreateDelegate || !Info.Node)
		{
			return;
		}
		const FBlueprintDslStringResult Result = Setup.Ops->GetCreateDelegateEventName(Info.Node);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::DelegateEventFailed, EGraphDslErrorKind::Internal, Result.Error);
			return;
		}
		if (Result.Value.IsEmpty())
		{
			return;
		}
		const FString* Label = EntryLabelByFunc.Find(FDslName(Result.Value));
		Meta::AppendEvent(CallForm.Items, Label ? *Label : Result.Value);
	}

	void FBlueprintDslRaise::AppendPureMeta(const FBlueprintDslNodeInfo& Info, FDslForm& CallForm)
	{
		// The class cast derives from the object cast; the byte-to-enum cast has no exec form to tell apart.
		const UK2Node_DynamicCast* CastNode = Cast<UK2Node_DynamicCast>(Info.Node);
		if (CastNode && CastNode->IsNodePure())
		{
			Meta::AppendPure(CallForm.Items);
		}
		// A call prints its purity only when it differs from the function's own.
		const UK2Node_CallFunction* Call = TogglableCall(Info.Node);
		const bool bCallIsPure = Call && Call->IsNodePure();
		if (Call && bCallIsPure != static_cast<bool>(Call->bDefaultsToPureFunc))
		{
			Meta::AppendPure(CallForm.Items, bCallIsPure);
		}
	}

	void FBlueprintDslRaise::AppendEnabledStateMeta(const FBlueprintDslNodeInfo& Info, FDslForm& Form)
	{
		if (Info.Node && Meta::SpellsEnabledState(*Info.Node))
		{
			Meta::AppendEnabledState(Form.Items, Info.Node->GetDesiredEnabledState());
		}
	}

	bool FBlueprintDslRaise::ReadsStale(const FOutKey& Key, const FBindings& Bindings)
	{
		const FBlueprintDslSnapNode& Record = SnapFor(Key.Key);
		return !Bindings.Contains(Key) && (Record.bHasExecIn || Record.bHasExecOut);
	}

	void FBlueprintDslRaise::AppendTerminalTypeMeta(const FBlueprintDslNodeInfo& Info, FDslForm& CallForm, const FBindings& Bindings)
	{
		if (!Info.Node)
		{
			return;
		}
		/** The pins a node's wildcard terminal types together (a Make node's element pins, a
		 *  Select's options, a macro's wildcard pins) all carry its resolved terminal type. Annotate
		 *  it only where the write's replay of the operands would settle on another type or on
		 *  none: the write derives the type by the same rule, so a healthy graph reads unannotated.
		 *  Both replay the same sources: each operand's producer as the printer resolves it, less a
		 *  stale read or a dead end, which the write has no pin for when it types the node.
		 *  A split element with a wired member replays as a Make of the struct itself, which names
		 *  the type exactly; a half with no wired source is decided by its literals when one of them
		 *  spells the type. */
		TFunction<bool(const FBlueprintDslSplitPin&)> AnyMemberWired = [&AnyMemberWired](const FBlueprintDslSplitPin& Split)
		{
			return (Split.SeamPin && !Split.SeamPin->ConnectedPins.IsEmpty())
				|| Split.Children.ContainsByPredicate([&AnyMemberWired](const TUniquePtr<FBlueprintDslSplitPin>& Child) { return AnyMemberWired(*Child); });
		};
		const TArray<FInputSlot> Slots = InputSlots(Info, DataIns(Info));
		for (const bool bValueHalf : { false, true })
		{
			const TArray<FString> Terminal = Setup.Ops->TerminalInputNames(Info.Node, bValueHalf);
			if (Terminal.IsEmpty())
			{
				continue;
			}
			FString TerminalType;
			TArray<FBlueprintDslPinRef> Sources;
			bool bSplitWired = false;
			bool bAllStringTable = true;
			for (const FInputSlot& Slot : Slots)
			{
				const FString& Name = Slot.Pin ? Slot.Pin->Name : Slot.SplitParent->PinName;
				if (!Terminal.ContainsByPredicate([&Name](const FString& Pin) { return Pin.Equals(Name, ESearchCase::CaseSensitive); }))
				{
					continue;
				}
				// A pin whose own category is still wildcard, a macro's Array of Wildcard included.
				if (Slot.Pin && Slot.Pin->Facts.Category == EBpPinCategory::Wildcard)
				{
					// An unresolved terminal has no type to preserve.
					TerminalType.Reset();
					break;
				}
				if (TerminalType.IsEmpty())
				{
					TerminalType = Slot.Pin ? Setup.Ops->PinTerminalTypeText(Slot.Pin->PinId) : Slot.SplitParent->TypeId;
				}
				if (!Slot.Pin)
				{
					bSplitWired |= AnyMemberWired(*Slot.SplitParent);
					bAllStringTable = false;
					continue;
				}
				bAllStringTable &= Slot.Pin->ConnectedPins.IsEmpty() && !Slot.Pin->StringTableId.IsEmpty();
				const FBlueprintDslDataSource* Source = Slot.Pin->ConnectedPins.IsEmpty() ? nullptr : Snapshot.DataSourceFor(*Slot.Pin);
				if (Source && Source->Kind == FBlueprintDslDataSource::EKind::Producer
					&& !ReadsStale(FOutKey(Source->Node, Source->OutputIdx), Bindings))
				{
					Sources.Add({ const_cast<UEdGraphNode*>(Source->Node), Source->OutputIdx, EGPD_Output });
				}
			}
			if (TerminalType.IsEmpty())
			{
				continue;
			}
			FString Replayed = Setup.Ops->ReplayedTerminalTypeText(Info.Node, Sources);
			if (Replayed.IsEmpty() && bSplitWired)
			{
				Replayed = TerminalType;
			}
			// Only (loctable ...) literals spell Text; a plain string on a text pin spells String.
			const bool bReplays = Replayed.IsEmpty()
				? LiteralSpellsTerminalType(TerminalType)
					|| (bAllStringTable && TerminalType.Equals(TEXT("Text"), ESearchCase::CaseSensitive))
				: Replayed.Equals(TerminalType, ESearchCase::CaseSensitive);
			if (bReplays)
			{
				continue;
			}
			if (bValueHalf)
			{
				Meta::AppendValueTerminalType(CallForm.Items, TerminalType);
			}
			else
			{
				Meta::AppendTerminalType(CallForm.Items, TerminalType);
			}
		}
	}

	FDslForm FBlueprintDslRaise::UnwrapDec(const FBlueprintDslPinInfo& LastPin, FBindings& Bindings, bool& bOutUnwrapped)
	{
		bOutUnwrapped = false;
		if (LastPin.ConnectedPins.IsEmpty())
		{
			return FDslForm();
		}
		const FBlueprintDslPinRef& SrcPid = LastPin.ConnectedPins[0];
		const FBlueprintDslNodeInfo& SrcInfo = InfoFor(SrcPid.Node);
		if (!IsSubtractTypeId(SrcInfo.TypeId))
		{
			return FDslForm();
		}
		const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(SrcInfo);
		if (Ins.Num() < 2)
		{
			return FDslForm();
		}
		const FBlueprintDslPinInfo& BPin = *Ins[1];
		bool bIsOne = false;
		if (BPin.ConnectedPins.IsEmpty())
		{
			bIsOne = BPin.Value.Equals(TEXT("1"), ESearchCase::CaseSensitive);
		}
		else
		{
			const FBlueprintDslNodeInfo& BSrcInfo = InfoFor(BPin.ConnectedPins[0].Node);
			if (IsMakeLiteralType(BSrcInfo.TypeId))
			{
				const TArray<const FBlueprintDslPinInfo*> BIns = DataIns(BSrcInfo);
				bIsOne = !BIns.IsEmpty() && BIns[0]->ConnectedPins.IsEmpty()
					&& BIns[0]->Value.Equals(TEXT("1"), ESearchCase::CaseSensitive);
			}
		}
		if (!bIsOne)
		{
			return FDslForm();
		}
		bOutUnwrapped = true;
		return EmitExpr(*Ins[0], Bindings);
	}

	namespace
	{
		/** The call a split pin's members spell as. The editor splits a struct through the native
		 *  make or break function its metadata names when it has one, so the member pins are that
		 *  function's parameters; otherwise through the struct node, which the verb over the type
		 *  reference recreates. */
		FBlueprintDslSplitCallId SplitCallId(const FBlueprintDslSplitPin& Pin, bool bBreak)
		{
			const FName& Meta = bBreak ? FBlueprintMetadata::MD_NativeBreakFunction : FBlueprintMetadata::MD_NativeMakeFunction;
			const UFunction* Native = Pin.Struct && Pin.Struct->HasMetaData(Meta)
				? FindObject<UFunction>(nullptr, *Pin.Struct->GetMetaData(Meta), EFindObjectFlags::ExactClass) : nullptr;
			return Native ? FBlueprintDslSplitCallId{ UE::BlueprintReferences::GetMemberReference(*Native, nullptr), false }
				: FBlueprintDslSplitCallId{ Pin.StructSpelling, true };
		}
	}

	const FBlueprintDslNodeInfo* FBlueprintDslRaise::FreshTypeInfoFor(const FString& TypeId, EBpMemberOpKind Kind)
	{
		// Kinds share a reference spelling, so the cache key carries the kind itself.
		const FDslName Key(Kind == EBpMemberOpKind::CallOrGet
			? TypeId : FString::Printf(TEXT("%u %s"), static_cast<uint32>(Kind), *TypeId));
		if (const TSharedPtr<FBlueprintDslNodeInfo>* Found = FreshTypeInfos.Find(Key))
		{
			return Found->Get();
		}
		TSharedPtr<FBlueprintDslNodeInfo> Fresh;
		if (Setup.bWithTypePins && !TypeId.IsEmpty())
		{
			FBlueprintDslNodeInfoResult Result = Setup.Ops->GetNodeTypePins(Setup.Graph, TypeId, Kind);
			if (Result.bSuccess)
			{
				Fresh = MakeShared<FBlueprintDslNodeInfo>(MoveTemp(Result.NodeInfo));
			}
		}
		return FreshTypeInfos.Add(Key, MoveTemp(Fresh)).Get();
	}

	const FBlueprintDslNodeInfo* FBlueprintDslRaise::FreshSplitCallInfo(const FBlueprintDslSplitCallId& Id, EBpMemberOpKind Kind)
	{
		if (Id.Id.IsEmpty())
		{
			return nullptr;
		}
		/** A struct-verb spelling resolves on the type alone; a table spelling is a member
		 *  reference that resolves on its owner. Neither consults the palette. */
		return FreshTypeInfoFor(Id.Id, Id.bStructVerb ? Kind : EBpMemberOpKind::CallOrGet);
	}

	TArray<FBlueprintDslRaise::FTopSlot> FBlueprintDslRaise::CollectTopDataOutputs(FNodeKey Node, const FBlueprintDslNodeInfo& Info)
	{
		// Each split root occupies its first child's position in the visible pin order.
		const FBlueprintDslSnapNode& Record = SnapFor(Node);
		TArray<FTopSlot> Tops;
		TSet<const FBlueprintDslSplitPin*> SeenRoots;
		for (int32 Index = 0; Index < Info.OutputPins.Num(); ++Index)
		{
			const FBlueprintDslPinInfo& Pin = Info.OutputPins[Index];
			if (IsExecPin(Pin) || Pin.Name.Equals(OutputDelegatePin, ESearchCase::CaseSensitive))
			{
				continue;
			}
			const FBlueprintDslSplitPin* const* Root = Record.OutputLeafRoot.Find(Index);
			if (!Root)
			{
				Tops.Add({ &Pin, Index, nullptr });
			}
			else if (!SeenRoots.Contains(*Root))
			{
				SeenRoots.Add(*Root);
				Tops.Add({ nullptr, INDEX_NONE, *Root });
			}
		}
		return Tops;
	}

	bool FBlueprintDslRaise::AnySplitLeafNeeded(const FBlueprintDslSplitPin& RootPin, TFunctionRef<bool(int32)> IsNeededSeamIdx)
	{
		TArray<const FBlueprintDslSplitPin*> Stack = { &RootPin };
		while (!Stack.IsEmpty())
		{
			const FBlueprintDslSplitPin* Cursor = Stack.Pop();
			if (!Cursor->Children.IsEmpty())
			{
				for (const TUniquePtr<FBlueprintDslSplitPin>& Child : Cursor->Children)
				{
					Stack.Add(Child.Get());
				}
				continue;
			}
			if (Cursor->SeamIdx != INDEX_NONE && IsNeededSeamIdx(Cursor->SeamIdx))
			{
				return true;
			}
		}
		return false;
	}

	bool FBlueprintDslRaise::IsSplitLeafOutput(FNodeKey Node, int32 SeamIdx)
	{
		return SnapFor(Node).OutputLeafRoot.Contains(SeamIdx);
	}

	bool FBlueprintDslRaise::AppendBreakChain(FNodeKey Node, const FBlueprintDslNodeInfo& Info, const FBlueprintDslSplitPin& RootPin,
		FDslForm RootSrc, TFunctionRef<bool(int32)> IsNeededSeamIdx, FBindings& Bindings,
		TArray<FDslForm>& OutBinds)
	{
		/** One '(bind (members...) (BreakX src))' per split level, breadth-first: nested
		 *  split members get their own name and a follow-up break of their own. */
		TArray<TPair<const FBlueprintDslSplitPin*, FDslForm>> Queue;
		Queue.Emplace(&RootPin, MoveTemp(RootSrc));
		int32 QueueHead = 0;
		while (QueueHead < Queue.Num())
		{
			const FBlueprintDslSplitPin* Parent = Queue[QueueHead].Key;
			FDslForm SrcForm = MoveTemp(Queue[QueueHead].Value);
			++QueueHead;
			FBlueprintDslSplitCallId BreakId = SplitCallId(*Parent, /*bBreak*/ true);
			const FBlueprintDslNodeInfo* Fresh = FreshSplitCallInfo(BreakId, EBpMemberOpKind::BreakStruct);
			if (!Fresh)
			{
				Fail(ErrorCodes::BreakUnspellable, EGraphDslErrorKind::Schema, FString::Printf(
					TEXT("Output pin \"%s\" of %s is split and its struct has no creatable Break spelling (\"%s\"); recombine the struct pin in the editor."),
					*Parent->PinName, *Info.TypeId, *BreakId.Id));
				return false;
			}
			// Tuple bindings require names through the last needed Break output.
			struct FBreakSlot
			{
				const FBlueprintDslSplitPin* Sub = nullptr;
				int32 SeamIdx = INDEX_NONE;
				bool bNeeded = false;
				FString FreshName;
			};
			TArray<FBreakSlot> BreakSlots;
			for (const FBlueprintDslPinInfo& FreshOut : Fresh->OutputPins)
			{
				if (IsExecPin(FreshOut))
				{
					continue;
				}
				FBreakSlot Slot;
				Slot.FreshName = FreshOut.Name;
				for (const TUniquePtr<FBlueprintDslSplitPin>& Candidate : Parent->Children)
				{
					if (Candidate->MemberName.Equals(FreshOut.Name, ESearchCase::CaseSensitive))
					{
						Slot.Sub = Candidate.Get();
						break;
					}
				}
				if (Slot.Sub && !Slot.Sub->Children.IsEmpty())
				{
					Slot.bNeeded = AnySplitLeafNeeded(*Slot.Sub, IsNeededSeamIdx);
				}
				else if (Slot.Sub)
				{
					Slot.SeamIdx = Slot.Sub->SeamIdx;
					Slot.bNeeded = Slot.SeamIdx != INDEX_NONE && IsNeededSeamIdx(Slot.SeamIdx);
				}
				BreakSlots.Add(MoveTemp(Slot));
			}
			int32 LastNeeded = INDEX_NONE;
			for (int32 SlotIdx = 0; SlotIdx < BreakSlots.Num(); ++SlotIdx)
			{
				if (BreakSlots[SlotIdx].bNeeded)
				{
					LastNeeded = SlotIdx;
				}
			}
			if (LastNeeded == INDEX_NONE)
			{
				continue;
			}
			TArray<FDslForm> Slots;
			for (int32 SlotIdx = 0; SlotIdx <= LastNeeded; ++SlotIdx)
			{
				const FBreakSlot& Slot = BreakSlots[SlotIdx];
				FString SlotName;
				if (Slot.Sub && !Slot.Sub->Children.IsEmpty())
				{
					SlotName = AllocTmpNamed(Slot.Sub->PinName, Bindings);
					if (Slot.bNeeded)
					{
						Queue.Emplace(Slot.Sub, LocalName(SlotName));
					}
				}
				else if (Slot.SeamIdx != INDEX_NONE)
				{
					SlotName = AllocTmp(Info.OutputPins[Slot.SeamIdx], Bindings);
					Bindings.Add(FOutKey(Node, Slot.SeamIdx), SlotName);
					RecordStaleName(FOutKey(Node, Slot.SeamIdx), SlotName);
				}
				else
				{
					// Preserve an unexposed template output so later binding slots stay aligned.
					SlotName = AllocTmpNamed(Slot.FreshName, Bindings);
				}
				Slots.Add(LocalName(SlotName));
			}
			FDslForm Call = BreakId.bStructVerb
				? FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("break")), GraphName(BreakId.Id), MoveTemp(SrcForm) })
				: FDslForm::MakeList({ GraphName(BreakId.Id), MoveTemp(SrcForm) });
			FDslForm Lhs = Slots.Num() > 1
				? FDslForm::MakeList(MoveTemp(Slots))
				: MoveTemp(Slots[0]);
			OutBinds.Add(FDslForm::MakeList({
				FDslForm::MakeSymbol(TEXT("bind")), MoveTemp(Lhs), MoveTemp(Call) }));
		}
		return true;
	}

	FDslForm FBlueprintDslRaise::CollapseSplitPin(const FBlueprintDslNodeInfo& Info, const FBlueprintDslSplitPin& ParentPin, FBindings& Bindings, TSet<FOutKey>* Visiting, bool* bOutHasConnections)
	{
		const FString& ParentName = ParentPin.PinName;
		struct FMemberValue
		{
			FString Name;
			FDslForm Form;
			// Empty aggregate members have no valid scalar spelling.
			bool bSkip = false;
			bool bConnected = false;
		};
		TArray<FMemberValue> Members;
		bool bAnyConnected = false;
		for (const TUniquePtr<FBlueprintDslSplitPin>& Sub : ParentPin.Children)
		{
			const FString& Member = Sub->MemberName;
			if (!Sub->Children.IsEmpty())
			{
				bool bNestedConnected = false;
				FDslForm Nested = CollapseSplitPin(Info, *Sub, Bindings, Visiting, &bNestedConnected);
				if (bFailed)
				{
					return Placeholder();
				}
				const bool bNestedDefault = !bNestedConnected && IsBareStructForm(Nested);
				bAnyConnected |= bNestedConnected;
				Members.Add({ Member, MoveTemp(Nested), bNestedDefault, bNestedConnected });
				continue;
			}
			const FBlueprintDslPinInfo* Seam = Sub->SeamPin;
			if (!Seam)
			{
				Fail(ErrorCodes::SplitPinModelMismatch, EGraphDslErrorKind::Internal, FString::Printf(
					TEXT("Split sub-pin \"%s\" of %s did not cross the pin model - graph may be malformed."),
					*Sub->PinName, *Info.TypeId));
				return Placeholder();
			}
			if (!Seam->ConnectedPins.IsEmpty())
			{
				// A wired member requires an explicit Make call.
				FDslForm Expr = EmitExpr(*Seam, Bindings, Visiting);
				if (bFailed)
				{
					return Placeholder();
				}
				bAnyConnected = true;
				Members.Add({ Member, MoveTemp(Expr), false, true });
				continue;
			}
			const bool bSkip = !Seam->HasValue() && Seam->Facts.IsEmptyDefaultInexpressible();
			Members.Add({ Member, DefaultForm(*Seam), bSkip });
		}
		if (Members.IsEmpty())
		{
			Fail(ErrorCodes::SplitPinModelMismatch, EGraphDslErrorKind::Internal, FString::Printf(
				TEXT("Split pin \"%s\" of %s has no sub-pins - graph may be malformed."), *ParentName, *Info.TypeId));
			return Placeholder();
		}
		if (bOutHasConnections)
		{
			*bOutHasConnections = bAnyConnected;
		}
		/** Literal members spell the value the shared codec prints for the whole struct, so a split
		 *  Vector reads as the same tuple an unsplit one does. A bare struct marks the parent as
		 *  default-valued. */
		FDslForm Form = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("struct")) });
		bool bStructValue = !bAnyConnected;
		if (bStructValue)
		{
			for (const FMemberValue& Member : Members)
			{
				if (!Member.bSkip)
				{
					Form.Items.Add(KeywordName(Member.Name));
					Form.Items.Add(Member.Form);
				}
			}
			if (!ParentPin.Struct)
			{
				Fail(ErrorCodes::SplitStructInvalid, EGraphDslErrorKind::Schema, FString::Printf(
					TEXT("Split pin \"%s\" of %s has an unresolved struct type (%s); recombine the struct pin in the editor."),
					*ParentName, *Info.TypeId, *ParentPin.StructName));
				return Placeholder();
			}
			if (Form.Items.Num() > 1)
			{
				Props::FStructScratch Scratch(*ParentPin.Struct);
				FString Error;
				bStructValue = Props::WriteStructValue(ParentPin.Struct, Scratch.Get(), Form, Error)
					&& Props::ReadStructValue(ParentPin.Struct, Scratch.Get(), Form) == Props::EReadResult::Value;
			}
		}
		if (!bStructValue)
		{
			// Make arguments follow the action template, matched by member name.
			FBlueprintDslSplitCallId MakeId = SplitCallId(ParentPin, /*bBreak*/ false);
			const FBlueprintDslNodeInfo* Fresh = FreshSplitCallInfo(MakeId, EBpMemberOpKind::MakeStruct);
			if (!Fresh)
			{
				Fail(ErrorCodes::MakeUnspellable, EGraphDslErrorKind::Schema, FString::Printf(
					TEXT("Input pin \"%s\" of %s is split into sub-pins that do not spell a %s value and its struct has no creatable Make spelling (\"%s\"); recombine the struct pin in the editor and wire a Make node instead."),
					*ParentName, *Info.TypeId, *ParentPin.StructName, *MakeId.Id));
				return Placeholder();
			}
			TArray<const FBlueprintDslPinInfo*> FreshIns = DataIns(*Fresh);
			for (const FMemberValue& Member : Members)
			{
				const bool bKnown = FreshIns.ContainsByPredicate([&Member](const FBlueprintDslPinInfo* FreshIn)
				{
					return FreshIn->Name.Equals(Member.Name, ESearchCase::CaseSensitive);
				});
				if (!bKnown)
				{
					Fail(ErrorCodes::SplitStructInvalid, EGraphDslErrorKind::Schema, FString::Printf(
						TEXT("Split pin \"%s\" of %s has a sub-pin \"%s\" that is neither a %s field nor a %s parameter; recombine the struct pin in the editor."),
						*ParentName, *Info.TypeId, *Member.Name, *ParentPin.StructName, *MakeId.Id));
					return Placeholder();
				}
			}
			// Split pins may expose optional members hidden by the corresponding Make action.
			for (const FMemberValue& Member : Members)
			{
				const bool bHasFreshPin = FreshIns.ContainsByPredicate(
					[&Member](const FBlueprintDslPinInfo* Pin)
					{
						return Pin->Name.Equals(Member.Name, ESearchCase::CaseSensitive);
					});
				if (!bHasFreshPin && (Member.bConnected || !Member.bSkip))
				{
					Fail(ErrorCodes::MakeUnspellable, EGraphDslErrorKind::Schema, FString::Printf(
						TEXT("Input pin \"%s\" of %s is split and its sub-pin \"%s\" has no matching pin on %s; recombine the struct pin in the editor and wire a Make node instead."),
						*ParentName, *Info.TypeId, *Member.Name, *MakeId.Id));
					return Placeholder();
				}
			}
			// Use keywords when a retained slot has no positional spelling.
			TArray<FDslForm> Slots;
			TArray<bool> Droppable;
			TArray<bool> NeedsKeyword;
			for (const FBlueprintDslPinInfo* FreshIn : FreshIns)
			{
				FMemberValue* Member = Members.FindByPredicate(
					[FreshIn](const FMemberValue& Candidate)
					{
						return Candidate.Name.Equals(FreshIn->Name, ESearchCase::CaseSensitive);
					});
				if (!Member)
				{
					// The action template supplies members absent from the split pin.
					Slots.Add(DefaultForm(*FreshIn));
					Droppable.Add(true);
					NeedsKeyword.Add(!FreshIn->HasValue() && FreshIn->Facts.IsEmptyDefaultInexpressible());
					continue;
				}
				if (Member->bSkip)
				{
					Slots.Add(DefaultForm(*FreshIn));
					Droppable.Add(true);
					NeedsKeyword.Add(true);
					continue;
				}
				const bool bAtDefault = !Member->bConnected && Member->Form.Equals(DefaultForm(*FreshIn));
				Slots.Add(MoveTemp(Member->Form));
				Droppable.Add(bAtDefault);
				NeedsKeyword.Add(false);
				Member->Form = FDslForm();
			}
			int32 Kept = Slots.Num();
			while (Kept > 0 && Droppable[Kept - 1])
			{
				--Kept;
			}
			bool bKeywords = false;
			for (int32 Index = 0; Index < Kept; ++Index)
			{
				bKeywords |= NeedsKeyword[Index];
			}
			FDslForm Call = MakeId.bStructVerb
				? FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("make")), GraphName(MakeId.Id) })
				: FDslForm::MakeList({ GraphName(MakeId.Id) });
			if (!bKeywords)
			{
				for (int32 Index = 0; Index < Kept; ++Index)
				{
					Call.Items.Add(MoveTemp(Slots[Index]));
				}
			}
			else
			{
				for (int32 Index = 0; Index < Slots.Num(); ++Index)
				{
					if (Droppable[Index] || NeedsKeyword[Index])
					{
						continue;
					}
					Call.Items.Add(KeywordName(FreshIns[Index]->KeywordSpelling()));
					Call.Items.Add(MoveTemp(Slots[Index]));
				}
			}
			return Call;
		}
		return Form;
	}

	TArray<FBlueprintDslRaise::FInputSlot> FBlueprintDslRaise::InputSlots(const FBlueprintDslNodeInfo& Info, const TArray<const FBlueprintDslPinInfo*>& Ins)
	{
		const FBlueprintDslSnapNode* Record = Info.Node ? &SnapFor(Info.Node) : nullptr;
		TArray<FInputSlot> Slots;
		TSet<const FBlueprintDslSplitPin*> SeenParents;
		for (const FBlueprintDslPinInfo* Pin : Ins)
		{
			const FBlueprintDslSplitPin* const* TopParent = Record ? Record->InputLeafRoot.Find(Pin) : nullptr;
			if (!TopParent)
			{
				Slots.Add({ Pin, nullptr });
			}
			else if (!SeenParents.Contains(*TopParent))
			{
				SeenParents.Add(*TopParent);
				Slots.Add({ nullptr, *TopParent });
			}
		}
		return Slots;
	}

	FDslForm FBlueprintDslRaise::SlotForm(const FBlueprintDslNodeInfo& Info, const FInputSlot& Slot, FBindings& Bindings, TSet<FOutKey>* Visiting)
	{
		return Slot.Pin ? EmitExpr(*Slot.Pin, Bindings, Visiting) : CollapseSplitPin(Info, *Slot.SplitParent, Bindings, Visiting);
	}

	TArray<FDslForm> FBlueprintDslRaise::BuildArgForms(const FBlueprintDslNodeInfo& Info, FBindings& Bindings, TSet<FOutKey>* Visiting)
	{
		const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(Info);

		// Fold each split group into one slot at its hidden parent's position.
		struct FArgSlot
		{
			const FBlueprintDslPinInfo* Pin = nullptr; // Null for a collapsed split parent.
			const FBlueprintDslSplitPin* SplitParent = nullptr;
			FDslForm Collapsed;
			bool bAtDefault = false;
		};
		TArray<FArgSlot> Slots;
		/** The defaults verb's head already names the class, so an unwired Class pin restates it
		 *  and is dropped; a wired one rides as the single argument. */
		const bool bClassDefaults = NodeClassIs(Info.NodeClass, *UK2Node_GetClassDefaults::StaticClass());
		// A shown world context pin takes no position; a wired or set one rides as a keyword.
		TArray<const FBlueprintDslPinInfo*> WorldContextPins;
		for (const FInputSlot& Input : InputSlots(Info, Ins))
		{
			if (Input.Pin && Input.Pin->bWorldContext)
			{
				WorldContextPins.Add(Input.Pin);
				continue;
			}
			if (bClassDefaults && Input.Pin && Input.Pin->ConnectedPins.IsEmpty()
				&& Input.Pin->Name.Equals(TEXT("Class"), ESearchCase::CaseSensitive))
			{
				continue;
			}
			FArgSlot Slot{ Input.Pin, Input.SplitParent };
			if (Input.SplitParent)
			{
				Slot.Collapsed = SlotForm(Info, Input, Bindings, Visiting);
				if (bFailed)
				{
					return {};
				}
				Slot.bAtDefault = IsBareStructForm(Slot.Collapsed) && !Input.SplitParent->bIsReference;
			}
			Slots.Add(MoveTemp(Slot));
		}
		/** A wired format has no placeholders to name the argument pins, so each argument is a
		 *  keyword that recreates its pin, and `_` keeps an unwired one. */
		const FBlueprintDslPinInfo* FormatPin = NodeClassIs(Info.NodeClass, *UK2Node_FormatText::StaticClass()) && !Slots.IsEmpty()
			? Slots[0].Pin : nullptr;
		if (FormatPin && !FormatPin->ConnectedPins.IsEmpty())
		{
			TArray<FDslForm> Args;
			Args.Add(EmitExpr(*FormatPin, Bindings, Visiting));
			for (int32 Index = 1; Index < Slots.Num() && !bFailed; ++Index)
			{
				const FBlueprintDslPinInfo* Pin = Slots[Index].Pin;
				if (!Pin)
				{
					continue;
				}
				const bool bSpelled = !Pin->ConnectedPins.IsEmpty() || (Pin->HasValue() && !HasNoDefaultSpelling(*Pin));
				Args.Add(KeywordName(Pin->KeywordSpelling()));
				Args.Add(bSpelled ? EmitExpr(*Pin, Bindings, Visiting) : FDslForm::MakeSymbol(TEXT("_")));
			}
			return Args;
		}
		// A variable set's pins list the value before the target; its text takes the target first.
		if (NodeClassIs(Info.NodeClass, *UK2Node_VariableSet::StaticClass()))
		{
			const int32 TargetIndex = Slots.IndexOfByPredicate([](const FArgSlot& Slot)
			{
				return Slot.Pin && Names::EqualsNoCase(Slot.Pin->Name, TEXT("self"));
			});
			if (TargetIndex > 0)
			{
				FArgSlot Target = MoveTemp(Slots[TargetIndex]);
				Slots.RemoveAt(TargetIndex);
				Slots.Insert(MoveTemp(Target), 0);
			}
		}
		/** Fresh-node defaults are empty when type pins are off. A copy, because emitting a nested
		 *  argument can add to the cache the lookup returns into. */
		const TMap<FDslName, FString> Defaults = GetSchemaDefaults(ResolveEmitTypeId(Info),
			MemberOpKindForTypeId(Info.TypeId));
		// Keep self when the live slot list is longer than the template, preserving positional alignment.
		const bool bKeepImplicitSelf = !Defaults.IsEmpty() && Slots.Num() > Defaults.Num();
		if (!bKeepImplicitSelf && !Slots.IsEmpty() && Slots[0].Pin && IsImplicitSelf(*Slots[0].Pin))
		{
			Slots.RemoveAt(0);
		}
		const bool bSelfLed = !Slots.IsEmpty() && Slots[0].Pin && Names::EqualsNoCase(Slots[0].Pin->Name, TEXT("self"));
		// An unwired pin holding what a fresh node of this type holds says nothing a write would not recreate.
		auto AtFreshDefault = [this, &Defaults](const FBlueprintDslPinInfo* Pin)
		{
			const FString* SchemaDefault = Pin && Pin->ConnectedPins.IsEmpty() ? Defaults.Find(FDslName(Pin->Name)) : nullptr;
			return SchemaDefault && DefaultForm(*Pin).Equals(PinDefaultForm(*SchemaDefault, Pin->TypeId, Pin->Facts));
		};

		// Strip trailing defaults only while positional alignment remains unambiguous.
		int32 Kept = Slots.Num();
		while (!bSelfLed && Kept > 1 && AtFreshDefault(Slots[Kept - 1].Pin))
		{
			--Kept;
		}

		/** Struct setters use keywords because pin presence identifies the members being written. A
		 *  node that hides input members reshapes when lowering recreates it, so it names them too. */
		const bool bStructSetter = NodeClassIs(Info.NodeClass, *UK2Node_SetFieldsInStruct::StaticClass());
		TArray<FString> OptionalMembers;
		bool bKeywords = bStructSetter || HidesOptionalPins(Info, EGPD_Input, OptionalMembers);
		// Empty struct or container slots force keywords so later arguments cannot shift.
		for (int32 Index = 0; Index < Kept && !bKeywords; ++Index)
		{
			const FArgSlot& Slot = Slots[Index];
			bKeywords = Slot.bAtDefault
				|| (Slot.Pin && Slot.Pin->ConnectedPins.IsEmpty() && !Slot.Pin->HasValue()
					&& Slot.Pin->Facts.IsEmptyDefaultInexpressible());
		}

		TArray<FDslForm> Args;
		auto AddWorldContext = [this, &WorldContextPins, &Args, &Bindings, Visiting]()
		{
			for (const FBlueprintDslPinInfo* Pin : WorldContextPins)
			{
				if (bFailed)
				{
					break;
				}
				if (!Pin->ConnectedPins.IsEmpty() || (Pin->HasValue() && !HasNoDefaultSpelling(*Pin)))
				{
					Args.Add(KeywordName(Pin->KeywordSpelling()));
					Args.Add(EmitExpr(*Pin, Bindings, Visiting));
				}
			}
		};
		if (!bKeywords)
		{
			for (int32 Index = 0; Index < Kept && !bFailed; ++Index)
			{
				FArgSlot& Slot = Slots[Index];
				Args.Add(Slot.Pin ? EmitExpr(*Slot.Pin, Bindings, Visiting) : MoveTemp(Slot.Collapsed));
			}
			AddWorldContext();
			return Args;
		}
		// Once keywords are required, emit every non-default slot by name, positional or not.
		AddWorldContext();
		for (FArgSlot& Slot : Slots)
		{
			if (bFailed)
			{
				break;
			}
			/** A shown struct-setter member remains meaningful at its default. Omit it only when
			 * that default has no DSL spelling. */
			const bool bKeepDefault = bStructSetter && Slot.Pin != nullptr
				&& !Slot.Pin->Facts.IsEmptyDefaultInexpressible();
			if ((Slot.bAtDefault || AtFreshDefault(Slot.Pin)) && !bKeepDefault)
			{
				continue;
			}
			if (Slot.SplitParent)
			{
				Args.Add(KeywordName(Slot.SplitParent->PinName));
				Args.Add(MoveTemp(Slot.Collapsed));
			}
			/** A named argument can be left out entirely, so an unspellable default needs no '_'
			 *  here to hold its place. */
			else if (Slot.Pin && (!Slot.Pin->ConnectedPins.IsEmpty()
				|| (Slot.Pin->HasValue() && !HasNoDefaultSpelling(*Slot.Pin))))
			{
				Args.Add(KeywordName(Slot.Pin->KeywordSpelling()));
				Args.Add(EmitExpr(*Slot.Pin, Bindings, Visiting));
			}
		}
		return Args;
	}
}
