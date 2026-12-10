// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Expression lowering, node creation, argument wiring, and literal pins.

#include "BlueprintDslLower.h"

#include "BlueprintDslGraphForms.h"
#include "BlueprintDslShared.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Engine/Blueprint.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/GraphDslPropertyCodec.h"
#include "GraphDsl/DslOperatorTokens.h"
#include "GraphDsl/DslValueForms.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CastByteToEnum.h"
#include "K2Node_ClassDynamicCast.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_Knot.h"
#include "K2Node_VariableSet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/DefaultValueHelper.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::GraphDsl::BlueprintDsl
{
	namespace
	{
		/** A pin by exact name. Retyping a node keeps its pins but may reorder them, so a pin
		 *  held across such a change must be found again by name rather than by index. */
		const FBlueprintDslPinInfo* PinNamed(const TArray<FBlueprintDslPinInfo>& Pins, const FString& PinName)
		{
			return Pins.FindByPredicate([&PinName](const FBlueprintDslPinInfo& Pin)
			{
				return Pin.Name.Equals(PinName, ESearchCase::CaseSensitive);
			});
		}

		// Component attribute -> (break-node type, output pin), from the shared descriptor list.
		bool ComponentAccessFor(const FString& Attr, FString& OutTypeId, FString& OutPinName)
		{
			static const TMap<FDslName, TPair<FString, FString>> Table = []
			{
				TMap<FDslName, TPair<FString, FString>> Map;
				for (const FBpComponentAttrDesc& Desc : ComponentAttrDescs())
				{
					Map.Add(FDslName(Desc.Attr), { Desc.BreakTypeId, Desc.PinName });
				}
				return Map;
			}();
			if (const TPair<FString, FString>* Found = Table.Find(FDslName(Attr)))
			{
				OutTypeId = Found->Key;
				OutPinName = Found->Value;
				return true;
			}
			return false;
		}

		const FString& SupportedComponentsRepr()
		{
			// The component-access attributes, in descriptor order (NameListText spelling).
			static const FString Repr = []
			{
				TArray<FString> Attrs;
				for (const FBpComponentAttrDesc& Desc : ComponentAttrDescs())
				{
					Attrs.Add(Desc.Attr);
				}
				return NameListText(Attrs);
			}();
			return Repr;
		}

		// The keys of a bindings map as a NameListText, insertion-ordered.
		FString BindingKeysRepr(const TMap<FDslName, FBlueprintDslPinRef>& Bindings, bool bSkipUnderscored)
		{
			TArray<FString> Keys;
			for (const TPair<FDslName, FBlueprintDslPinRef>& Pair : Bindings)
			{
				if (!bSkipUnderscored || !Pair.Key.Value.StartsWith(TEXT("_"), ESearchCase::CaseSensitive))
				{
					Keys.Add(Pair.Key.Value);
				}
			}
			return NameListText(Keys);
		}

		/** The pin an operand reads, or an unset reference when it reads none: a literal, a stale
		 *  cross-scope reference, or an unbound symbol. Mirrors WireWithPre's choice of source. */
		FBlueprintDslPinRef OperandSourceRef(const FDslForm& Arg,
			const TOptional<FBlueprintDslPinRef>& PreOut,
			const TMap<FDslName, FBlueprintDslPinRef>& Bindings)
		{
			if (PreOut.IsSet())
			{
				return PreOut.GetValue();
			}
			const FBlueprintDslPinRef* Src = IsSymbolForm(Arg)
				? Bindings.Find(FDslName(Arg.StringValue)) : nullptr;
			return Src != nullptr ? *Src : FBlueprintDslPinRef();
		}

		/** Whether `==` or `!=` compares String or Text: a Text operand or a string-table literal makes
		 *  it Text, then a String operand String. A string literal makes it String only when no operand
		 *  gives a type, so a Name compared with a literal keeps the promotable operator. */
		EBpPinCategory EqualityCategory(TConstArrayView<FDslForm> Operands, TConstArrayView<EBpPinCategory> Categories)
		{
			if (Operands.ContainsByPredicate([](const FDslForm& Operand) { return IsStringTableForm(Operand); }))
			{
				return EBpPinCategory::Text;
			}
			for (const EBpPinCategory Category : { EBpPinCategory::Text, EBpPinCategory::String })
			{
				if (Categories.Contains(Category))
				{
					return Category;
				}
			}
			const bool bUntyped = !Categories.ContainsByPredicate([](EBpPinCategory Category) { return Category != EBpPinCategory::Unknown; });
			const bool bStringLiteral = Operands.ContainsByPredicate([](const FDslForm& Operand) { return Operand.Kind == EDslFormKind::String; });
			return bUntyped && bStringLiteral ? EBpPinCategory::String : EBpPinCategory::Unknown;
		}

		// The pin a node yields as a value. DataOuts excludes OutputDelegate, but Create Event uses it as its value.
		const FBlueprintDslPinInfo* ValueOutPin(const FBlueprintDslNodeInfo& Info)
		{
			const TArray<const FBlueprintDslPinInfo*> Outs = DataOuts(Info);
			if (!Outs.IsEmpty())
			{
				return Outs[0];
			}
			return PinNamed(Info.OutputPins, OutputDelegatePin);
		}

		// For an undefined bare name that is a member variable of Graph's Blueprint, how to spell the member; empty otherwise.
		FString MemberSpellingHint(const FString& Name, const UEdGraph* Graph)
		{
			const UBlueprint* Blueprint = Graph ? FBlueprintEditorUtils::FindBlueprintForGraph(Graph) : nullptr;
			const UClass* Class = Blueprint ? Blueprint->SkeletonGeneratedClass.Get() : nullptr;
			FString Ignored;
			const FProperty* Property = Class && UE::BlueprintReferences::CheckNameLength(Name, Ignored)
				? FindFProperty<FProperty>(Class, FName(*Name)) : nullptr;
			if (!Property || !Property->HasAnyPropertyFlags(CPF_BlueprintVisible))
			{
				return FString();
			}
			return FString::Printf(TEXT(". A bare name is a local; \"%s\" is a member variable, read as (`self.%s`)"), *Name, *Name);
		}
	}

	const FBlueprintDslPinInfo* FBlueprintDslLower::SourcePinInfo(const FBlueprintDslPinRef& Src, FBlueprintDslNodeInfo& OutInfo)
	{
		if (!Src.Node)
		{
			return nullptr;
		}
		OutInfo = OpNodeInfo(Src.Node);
		if (bFailed)
		{
			return nullptr;
		}
		const TArray<FBlueprintDslPinInfo>& Pins = Src.Direction == EGPD_Input ? OutInfo.InputPins : OutInfo.OutputPins;
		return Pins.IsValidIndex(Src.IndexId) ? &Pins[Src.IndexId] : nullptr;
	}

	EBpPinCategory FBlueprintDslLower::OperandCategory(const FDslForm& Arg, const FBlueprintDslPinRef& Source)
	{
		FBlueprintDslNodeInfo Info;
		if (const FBlueprintDslPinInfo* Pin = SourcePinInfo(Source, Info))
		{
			return Pin->Facts.IsContainer() ? EBpPinCategory::Unknown : Pin->Facts.Category;
		}
		// An int literal takes whatever type the other operand settles on.
		return Arg.Kind == EDslFormKind::Float ? EBpPinCategory::Real : EBpPinCategory::Unknown;
	}

	bool IsSugarCallHead(const FString& Head)
	{
		/** Every core operator token, plus the named sugar forms. Binary tokens back the table;
		 * unary-only `not` lowers separately. */
		return FindOperatorToken(Head) != nullptr
			|| Head.Equals(TEXT("select"), ESearchCase::CaseSensitive)
			|| Head.Equals(TEXT("delegate"), ESearchCase::CaseSensitive)
			|| Head.Equals(TEXT("stale"), ESearchCase::CaseSensitive);
	}

	// Literal pins / argument wiring

	TOptional<FBlueprintDslPinRef> FBlueprintDslLower::MakeLiteralPin(const FDslForm& Value, FLowerCtx& Ctx)
	{
		const TCHAR* NodeType = nullptr;
		switch (Value.Kind)
		{
		case EDslFormKind::Bool: NodeType = TEXT("KismetSystemLibrary.MakeLiteralBool"); break;
		case EDslFormKind::Int: NodeType = TEXT("KismetSystemLibrary.MakeLiteralInt"); break;
		case EDslFormKind::Float: NodeType = TEXT("KismetSystemLibrary.MakeLiteralDouble"); break;
		default: NodeType = TEXT("KismetSystemLibrary.MakeLiteralString"); break;
		}
		UEdGraphNode* Node = Create(NodeType);
		if (bFailed || !Node)
		{
			return {};
		}
		const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
		const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(Info);
		if (!Ins.IsEmpty())
		{
			OpSetPinValue(Ins[0]->PinId, FormatLiteral(Value));
		}
		const TArray<const FBlueprintDslPinInfo*> Outs = DataOuts(Info);
		if (Outs.IsEmpty())
		{
			// A MakeLiteral node without a data output violates the node-catalog contract.
			Fail(ErrorCodes::InternalInvariant, EGraphDslErrorKind::Internal, FString::Printf(TEXT("MakeLiteral node %s has no data output pin"), NodeType));
			return {};
		}
		return Outs[0]->PinId;
	}

	void FBlueprintDslLower::DrainDeferredLiterals(bool bForce)
	{
		if (bFailed || bDraining || DeferredLiterals.IsEmpty())
		{
			return;
		}
		TGuardValue<bool> Guard(bDraining, true);
		auto WireLiteralNode = [this](const FDslForm& Value, const FBlueprintDslPinRef& Pin)
		{
			FLowerCtx LiteralCtx;
			const TOptional<FBlueprintDslPinRef> Literal = MakeLiteralPin(Value, LiteralCtx);
			if (Literal.IsSet())
			{
				OpConnect(Literal.GetValue(), Pin);
			}
		};
		for (int32 Index = DeferredLiterals.Num() - 1; Index >= 0 && !bFailed; --Index)
		{
			const FBlueprintDslNodeInfo Info = OpNodeInfo(DeferredLiterals[Index].Node);
			if (bFailed)
			{
				return;
			}
			// Re-locate by NAME: a retype keeps the pin but its index may drift.
			const FBlueprintDslPinInfo* Live = PinNamed(Info.InputPins, DeferredLiterals[Index].PinName);
			if (!Live)
			{
				Diags.Warn(FString::Printf(TEXT("The literal for pin \"%s\" was dropped - the pin no longer exists after the node reshaped."),
					*DeferredLiterals[Index].PinName));
				DeferredLiterals.RemoveAt(Index);
				continue;
			}
			/** A Float or Bool names its pin's type, so it applies once the node can retype a wildcard
			 *  pin for it. Any other literal on a wildcard pin waits for wiring to type the pin: an Int
			 *  for the width the other operand decides, until the forced drain lands it at the default. */
			const FDeferredLiteral Taken = DeferredLiterals[Index];
			const bool bStillWildcard = Live->Facts.IsWildcard();
			const bool bNamesType = Taken.Value.Kind == EDslFormKind::Float || Taken.Value.Kind == EDslFormKind::Bool;
			if (bStillWildcard && !bForce && !bNamesType)
			{
				continue;
			}
			const bool bValueForm = IsPinValueForm(Taken.Value);
			// A value form describes a struct and null an empty reference; neither can type a pin by itself.
			if (bStillWildcard && (bValueForm || Taken.Value.Kind == EDslFormKind::Symbol))
			{
				Fail(ErrorCodes::WildcardPinValue, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("%s cannot type the Wildcard pin \"%s\"; the other operand or a bound Make node must"),
					bValueForm ? TEXT("a value form") : TEXT("null"), *Taken.PinName));
				return;
			}
			if (IsStringTableForm(Taken.Value))
			{
				DeferredLiterals.RemoveAt(Index);
				SetStringTableText(Taken.Value, *Live);
				continue;
			}
			if (bValueForm && Live->Facts.bIsReference)
			{
				DeferredLiterals.RemoveAt(Index);
				FLowerCtx StructCtx;
				WireByRefStruct(Taken.Value, *Live, StructCtx);
				continue;
			}
			// A literal applies exactly as WireArg would for a typed pin, including reference spellings.
			FString Text;
			FString Why;
			if (!bValueForm)
			{
				Text = FormatLiteral(Taken.Value);
				Text = ReferencePinText(Live->Facts, Text, Why).Get(Text);
				if (!Why.IsEmpty())
				{
					Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::BadArgs, Why);
					return;
				}
			}
			/** Earlier wiring may promote every operator input before literals are applied, and a
			 * wildcard operand takes its type from the literal. Ask the operator to select an
			 * overload that accepts this literal (a bare tuple denotes the one vector-family struct
			 * of its arity), then reacquire the reshaped pin. */
			const UScriptStruct* TupleStruct = bValueForm && !Live->Facts.Struct && Values::IsTupleForm(Taken.Value)
				? Props::TupleStruct(Taken.Value.Items.Num()) : nullptr;
			FBlueprintDslPinRef Target = Live->PinId;
			FBlueprintDslNodeInfo Reshaped;
			const bool bRetyped = bValueForm ? TupleStruct && OpRetypePinForValue(Target, FString(), TupleStruct) : OpRetypePinForValue(Target, Text);
			if (bFailed || (!bRetyped && bStillWildcard && !bForce))
			{
				continue; // no node retypes this pin yet, so wiring still may
			}
			DeferredLiterals.RemoveAt(Index);
			if (!bRetyped && bStillWildcard)
			{
				// A pin no node retypes needs a typed literal node rather than a pin default.
				WireLiteralNode(Taken.Value, Live->PinId);
				continue;
			}
			if (bRetyped)
			{
				Reshaped = OpNodeInfo(Taken.Node);
				Live = bFailed ? nullptr : PinNamed(Reshaped.InputPins, Taken.PinName);
				if (!Live)
				{
					if (!bFailed)
					{
						Diags.Warn(FString::Printf(TEXT("The literal for pin \"%s\" was dropped - the pin no longer exists after the node retyped."),
							*Taken.PinName));
					}
					continue;
				}
				Target = Live->PinId;
			}
			if (bValueForm && !PinValueFormText(Taken.Value, Live->Facts, Live->TypeId, Text, Why))
			{
				Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::BadArgs, Why);
				return;
			}
			OpSetPinValue(Target, Text);
			/** A comparison with no wired or non-default input resets to wildcard when a value is
			 *  set, and its bool output cannot type it again. Its last literal arrives as a node. */
			const FString* Op = FindOpForTypeId(Info.TypeId);
			const FBlueprintDslNodeInfo After = bFailed || bValueForm || !Op || !IsComparisonOp(*Op) ? FBlueprintDslNodeInfo() : OpNodeInfo(Taken.Node);
			const FBlueprintDslPinInfo* Settled = PinNamed(After.InputPins, Taken.PinName);
			if (Settled && Settled->Facts.IsWildcard()
				&& !DeferredLiterals.ContainsByPredicate([&Taken](const FDeferredLiteral& Other) { return Other.Node == Taken.Node; }))
			{
				WireLiteralNode(Taken.Value, Settled->PinId);
			}
		}
	}

	TOptional<FBlueprintDslPinRef> FBlueprintDslLower::PreEvalArg(const FDslForm& Arg, FBindings& Bindings, FLowerCtx& Ctx)
	{
		if (IsExprForm(Arg))
		{
			return EvalExpr(Arg, Bindings, Ctx);
		}
		if (IsLinksForm(Arg))
		{
			TArray<TOptional<FBlueprintDslPinRef>> Outs;
			for (int32 Index = 1; Index < Arg.Items.Num() && !bFailed; ++Index)
			{
				Outs.Add(IsExprForm(Arg.Items[Index]) ? EvalExpr(Arg.Items[Index], Bindings, Ctx) : TOptional<FBlueprintDslPinRef>());
			}
			PreLinkSources.Add(&Arg, MoveTemp(Outs));
		}
		return {};
	}

	void FBlueprintDslLower::WireLinks(const FDslForm& Links, const FBlueprintDslPinInfo& Pin, FBindings& Bindings, FLowerCtx& Ctx)
	{
		TArray<TOptional<FBlueprintDslPinRef>> PreOuts;
		const bool bHasPreOuts = PreLinkSources.RemoveAndCopyValue(&Links, PreOuts);
		if (Links.Items.Num() < 3)
		{
			Fail(ErrorCodes::LinksFormInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("pin \"%s\": (links ...) takes two or more sources; write a single source without it"), *Pin.Name));
			return;
		}
		for (int32 Index = 1; Index < Links.Items.Num(); ++Index)
		{
			const FDslForm& Item = Links.Items[Index];
			const bool bNamesSource = (IsSymbolForm(Item) && !Item.StringValue.Equals(TEXT("_"), ESearchCase::CaseSensitive)
					&& !Item.StringValue.Equals(TEXT("null"), ESearchCase::CaseSensitive))
				|| IsStaleForm(Item) || IsExprForm(Item);
			if (!bNamesSource)
			{
				Fail(ErrorCodes::LinksFormInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("pin \"%s\": each (links ...) source is a wired value - a bound name, a call, or (stale ...) - not %s"),
					*Pin.Name, *DescribeForm(Item)));
				return;
			}
		}
		if (!Setup.Ops->AcceptsSeveralLinks(Pin.PinId))
		{
			Fail(ErrorCodes::SeveralLinksRefused, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("pin \"%s\" holds one link, so it cannot take the %d sources of (links ...); only a call's target pin takes several, running the call once per object"),
				*Pin.Name, Links.Items.Num() - 1));
			return;
		}
		// The pin's links now, read live: wiring a source can reshape the node.
		const auto LiveLinks = [this, &Pin]()
		{
			const FBlueprintDslNodeInfo Info = OpNodeInfo(ToRawPtr(Pin.PinId.Node));
			const FBlueprintDslPinInfo* Live = PinNamed(Info.InputPins, Pin.Name);
			return Live ? Live->ConnectedPins : TArray<FBlueprintDslPinRef>();
		};
		const auto SameRef = [](const FBlueprintDslPinRef& A, const FBlueprintDslPinRef& B)
		{
			return A.Node == B.Node && A.IndexId == B.IndexId && A.Direction == B.Direction;
		};
		/** A pin links to a source once, so a source named twice would wire one link where the text asks for
		 *  two. A bound name or a pre-evaluated call resolves here; any other call makes a node of its own. */
		TArray<TPair<FBlueprintDslPinRef, int32>> ResolvedSources;
		TArray<TPair<FString, int32>> StaleTexts;
		for (int32 Index = 1; Index < Links.Items.Num(); ++Index)
		{
			const FDslForm& Item = Links.Items[Index];
			int32 Earlier = INDEX_NONE;
			if (IsStaleForm(Item))
			{
				const FString Text = DescribeForm(Item);
				const TPair<FString, int32>* Same = StaleTexts.FindByPredicate([&Text](const TPair<FString, int32>& Other)
				{
					return Other.Key.Equals(Text, ESearchCase::CaseSensitive);
				});
				Earlier = Same ? Same->Value : INDEX_NONE;
				StaleTexts.Emplace(Text, Index);
			}
			else
			{
				const FBlueprintDslPinRef* Bound = IsSymbolForm(Item) ? Bindings.Find(FDslName(Item.StringValue)) : nullptr;
				const bool bPreEvaluated = bHasPreOuts && PreOuts.Num() == Links.Items.Num() - 1 && IsExprForm(Item) && PreOuts[Index - 1].IsSet();
				const FBlueprintDslPinRef* Source = Bound ? Bound : bPreEvaluated ? &PreOuts[Index - 1].GetValue() : nullptr;
				if (Source)
				{
					const TPair<FBlueprintDslPinRef, int32>* Same = ResolvedSources.FindByPredicate([&SameRef, Source](const TPair<FBlueprintDslPinRef, int32>& Other)
					{
						return SameRef(Other.Key, *Source);
					});
					Earlier = Same ? Same->Value : INDEX_NONE;
					ResolvedSources.Emplace(*Source, Index);
				}
			}
			if (Earlier != INDEX_NONE)
			{
				const FString Repeated = DescribeForm(Item);
				const FString First = DescribeForm(Links.Items[Earlier]);
				const FString SameAs = Repeated.Equals(First, ESearchCase::CaseSensitive) ? FString() : FString::Printf(TEXT(" (the same output as %s)"), *First);
				Fail(ErrorCodes::LinksFormInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("pin \"%s\": (links ...) repeats the source %s%s, but a pin links to a source once, so the write would make one link where the text asks for two; list each source once"),
					*Pin.Name, *Repeated, *SameAs));
				return;
			}
		}
		int32 StaleSources = 0;
		for (int32 Index = 1; Index < Links.Items.Num(); ++Index)
		{
			StaleSources += IsStaleForm(Links.Items[Index]) ? 1 : 0;
		}
		FPendingLinksOrder Order;
		Order.DstNode = ToRawPtr(Pin.PinId.Node);
		Order.DstPinName = Pin.Name;
		const int32 LinksBefore = LiveLinks().Num();
		for (int32 Index = 1; Index < Links.Items.Num() && !bFailed; ++Index)
		{
			const FDslForm& Item = Links.Items[Index];
			const TArray<FBlueprintDslPinRef> Before = StaleSources > 0 ? LiveLinks() : TArray<FBlueprintDslPinRef>();
			// A form lowered without pre-evaluation evaluates its sources here, after the consumer node.
			const bool bPreEvaluated = bHasPreOuts && PreOuts.Num() == Links.Items.Num() - 1 && IsExprForm(Item);
			if (bPreEvaluated)
			{
				if (PreOuts[Index - 1].IsSet())
				{
					OpConnect(PreOuts[Index - 1].GetValue(), Pin.PinId);
				}
			}
			else
			{
				WireArg(Item, Pin, Bindings, Ctx);
			}
			if (StaleSources > 0 && !bFailed)
			{
				TOptional<FBlueprintDslPinRef>& Source = Order.Sources.AddDefaulted_GetRef();
				for (const FBlueprintDslPinRef& Linked : IsStaleForm(Item) ? TArray<FBlueprintDslPinRef>() : LiveLinks())
				{
					if (!Before.ContainsByPredicate([&SameRef, &Linked](const FBlueprintDslPinRef& Old) { return SameRef(Old, Linked); }))
					{
						Source = Linked;
						break;
					}
				}
			}
		}
		/** A source can take the pin from the others, as an array does: it runs the call once per element and holds the
		 *  pin alone. The text would then lose a source without a word, so the write is refused. */
		const int32 Wired = LiveLinks().Num() - LinksBefore;
		if (!bFailed && Wired < Links.Items.Num() - 1 - StaleSources)
		{
			Fail(ErrorCodes::SeveralLinksRefused, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("pin \"%s\" kept %d of the %d sources of (links ...): a source that is an array runs the call once per element and holds the pin alone. Write the array as the pin's only source, or make one array of every target first"),
				*Pin.Name, Wired, Links.Items.Num() - 1 - StaleSources));
			return;
		}
		if (StaleSources > 0 && !bFailed)
		{
			PendingLinksOrders.Add(MoveTemp(Order));
		}
	}

	void FBlueprintDslLower::RestoreLinksOrder()
	{
		const auto SameRef = [](const FBlueprintDslPinRef& A, const FBlueprintDslPinRef& B)
		{
			return A.Node == B.Node && A.IndexId == B.IndexId && A.Direction == B.Direction;
		};
		for (const FPendingLinksOrder& Order : PendingLinksOrders)
		{
			if (bFailed)
			{
				return;
			}
			const FBlueprintDslNodeInfo Info = OpNodeInfo(Order.DstNode);
			const FBlueprintDslPinInfo* Dst = PinNamed(Info.InputPins, Order.DstPinName);
			if (!Dst)
			{
				continue;
			}
			// The links no source of the text wired at once came from its stale sources, in the order they were wired.
			const auto IsImmediate = [&Order, &SameRef](const FBlueprintDslPinRef& Linked)
			{
				return Order.Sources.ContainsByPredicate([&SameRef, &Linked](const TOptional<FBlueprintDslPinRef>& Source)
				{
					return Source.IsSet() && SameRef(Source.GetValue(), Linked);
				});
			};
			TArray<FBlueprintDslPinRef> Late;
			for (const FBlueprintDslPinRef& Linked : Dst->ConnectedPins)
			{
				if (!IsImmediate(Linked))
				{
					Late.Add(Linked);
				}
			}
			TArray<FBlueprintDslPinRef> Wanted;
			int32 NextLate = 0;
			for (const TOptional<FBlueprintDslPinRef>& Source : Order.Sources)
			{
				if (!Source.IsSet())
				{
					if (Late.IsValidIndex(NextLate))
					{
						Wanted.Add(Late[NextLate++]);
					}
				}
				else if (Dst->ConnectedPins.ContainsByPredicate([&SameRef, &Source](const FBlueprintDslPinRef& Linked) { return SameRef(Linked, Source.GetValue()); }))
				{
					Wanted.Add(Source.GetValue());
				}
			}
			for (; NextLate < Late.Num(); ++NextLate)
			{
				Wanted.Add(Late[NextLate]);
			}
			bool bInOrder = Wanted.Num() == Dst->ConnectedPins.Num();
			for (int32 Index = 0; bInOrder && Index < Wanted.Num(); ++Index)
			{
				bInOrder = SameRef(Wanted[Index], Dst->ConnectedPins[Index]);
			}
			if (bInOrder)
			{
				continue;
			}
			for (const FBlueprintDslPinRef& Linked : Dst->ConnectedPins)
			{
				OpDisconnect(Linked, Dst->PinId);
			}
			for (const FBlueprintDslPinRef& Source : Wanted)
			{
				OpConnect(Source, Dst->PinId);
			}
		}
	}

	void FBlueprintDslLower::WireWithPre(const FDslForm& Expr, const FBlueprintDslPinInfo& Pin, const TOptional<FBlueprintDslPinRef>& PreOut, FBindings& Bindings, FLowerCtx& Ctx)
	{
		// Value forms need the destination pin's type and therefore cannot be pre-evaluated.
		if (IsExprForm(Expr))
		{
			if (PreOut.IsSet())
			{
				OpConnect(PreOut.GetValue(), Pin.PinId);
			}
		}
		else
		{
			WireArg(Expr, Pin, Bindings, Ctx);
		}
	}

	void FBlueprintDslLower::WireCondition(const FBlueprintDslNodeInfo& Info, const FDslForm& Cond, FBindings& Bindings, const TOptional<FBlueprintDslPinRef>& PreOut)
	{
		// Only atom conditions bypass paths that already report unsupported comments.
		if (!IsListLike(Cond))
		{
			WarnDroppedComments(Cond,
				TEXT("is attached inside an expression and was dropped - comments label statement runs and node notes only"));
		}
		const FBlueprintDslPinInfo* CondPin = nullptr;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			if (Pin.Name.Equals(PinCondition, ESearchCase::CaseSensitive))
			{
				CondPin = &Pin;
				break;
			}
		}
		if (!CondPin)
		{
			return;
		}
		if (PreOut.IsSet())
		{
			OpConnect(PreOut.GetValue(), CondPin->PinId);
		}
		else if (IsLinksForm(Cond))
		{
			Fail(ErrorCodes::SeveralLinksRefused, EGraphDslErrorKind::BadArgs,
				TEXT("a condition holds one link, so it cannot take the sources of (links ...)"));
		}
		else if (IsStaleForm(Cond))
		{
			// A cross-scope condition read defers like any other stale reference.
			RecordStaleWire(Cond, *CondPin);
		}
		else if (!IsListLike(Cond) && !IsSymbolForm(Cond))
		{
			OpSetPinValue(CondPin->PinId, FormatLiteral(Cond));
		}
		else if (IsSymbolForm(Cond))
		{
			// An unbound symbol intentionally leaves the condition unwired.
			if (const FBlueprintDslPinRef* Src = Bindings.Find(FDslName(Cond.StringValue)))
			{
				OpConnect(*Src, CondPin->PinId);
			}
		}
		// A list with no PreOut means EvalExpr returned no output: nothing to wire.
	}

	void FBlueprintDslLower::WireArg(const FDslForm& Src, const FBlueprintDslPinInfo& Pin, FBindings& Bindings, FLowerCtx& Ctx)
	{
		// Atoms and value forms bypass EvalExpr, so report their comments before wiring.
		if (!IsListLike(Src) || IsPinValueForm(Src))
		{
			WarnDroppedComments(Src,
				TEXT("is attached inside an expression and was dropped - comments label statement runs and node notes only"));
		}
		if (Src.Kind == EDslFormKind::Bool || Src.Kind == EDslFormKind::Int || Src.Kind == EDslFormKind::Float)
		{
			if (Pin.Facts.IsWildcard())
			{
				// A later connection may determine the wildcard's type.
				DeferredLiterals.Add({ ToRawPtr(Pin.PinId.Node), Pin.Name, Src });
			}
			else if (Pin.Facts.bIsReference)
			{
				WireByRefLiteral(Src, Pin, Ctx);
			}
			else
			{
				OpSetPinValue(Pin.PinId, FormatLiteral(Src));
			}
		}
		else if (Src.Kind == EDslFormKind::String)
		{
			if (Pin.Facts.IsWildcard())
			{
				DeferredLiterals.Add({ ToRawPtr(Pin.PinId.Node), Pin.Name, Src });
			}
			else if (Pin.Facts.bIsReference && !IsReferencePin(Pin.Facts))
			{
				WireByRefLiteral(Src, Pin, Ctx);
			}
			else
			{
				// Reference spellings apply on reference-typed pins only; a plain String pin keeps its bytes.
				FString Why;
				const TOptional<FString> Reference = ReferencePinText(Pin.Facts, Src.StringValue, Why);
				if (!Why.IsEmpty())
				{
					Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("pin \"%s\": %s"), *Pin.Name, *Why));
					return;
				}
				OpSetPinValue(Pin.PinId, Reference.Get(Src.StringValue));
			}
		}
		else if (IsSymbolForm(Src))
		{
			/** '_' holds a positional slot for an argument with no spelling, such as an empty
			 *  struct default or a by-ref parameter. The pin keeps the default it already has. */
			if (Src.StringValue.Equals(TEXT("_"), ESearchCase::CaseSensitive))
			{
				return;
			}
			const FBlueprintDslPinRef* PinId = Bindings.Find(FDslName(Src.StringValue));
			if (!PinId)
			{
				// Bindings take precedence over the same spelling used as null or a reference prefix.
				if (Pin.Facts.IsWildcard() && Src.StringValue.Equals(TEXT("null"), ESearchCase::CaseSensitive))
				{
					// null is an empty reference default; the pin is a reference once the other operand types the node.
					DeferredLiterals.Add({ ToRawPtr(Pin.PinId.Node), Pin.Name, Src });
					return;
				}
				FString Why;
				if (const TOptional<FString> Reference = ReferencePinText(Pin.Facts, Src.StringValue, Why))
				{
					OpSetPinValue(Pin.PinId, Reference.GetValue());
					return;
				}
				if (Src.StringValue.StartsWith(TEXT("/"), ESearchCase::CaseSensitive))
				{
					Fail(ErrorCodes::ClassPathNeedsQuotes, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("\"%s\" looks like a class path or asset reference and must be a quoted string: \\\"%s\\\""),
						*Src.StringValue, *Src.StringValue));
					return;
				}
				const FString Available = BindingKeysRepr(Bindings, /*bSkipUnderscored*/ true);
				Fail(ErrorCodes::UnknownReference, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("Undefined variable \"%s\". Available: %s%s"), *Src.StringValue,
					*(Available.Equals(TEXT("[]"), ESearchCase::CaseSensitive) ? BindingKeysRepr(Bindings, false) : Available),
					*MemberSpellingHint(Src.StringValue, Setup.Graph)));
				return;
			}
			OpConnect(*PinId, Pin.PinId);
		}
		else if (IsStaleForm(Src))
		{
			// The producer may lower later, so defer this connection.
			RecordStaleWire(Src, Pin);
		}
		else if (IsLinksForm(Src))
		{
			WireLinks(Src, Pin, Bindings, Ctx);
		}
		else if (IsStringTableForm(Src))
		{
			// Text is the only type it fits, so it waits for wiring or literals to type a wildcard pin.
			if (Pin.Facts.IsWildcard())
			{
				DeferredLiterals.Add({ ToRawPtr(Pin.PinId.Node), Pin.Name, Src });
				return;
			}
			SetStringTableText(Src, Pin);
		}
		else if (IsPinValueForm(Src))
		{
			/** Value forms need a concrete destination type for schema import, and a wildcard pin has
			 * none yet; the other operand usually types the node first. A by-ref pin takes the value
			 * on split member pins, and the split shifts the index of every pin after it, so it waits
			 * until the node's other arguments are wired. */
			if (Pin.Facts.IsWildcard() || Pin.Facts.bIsReference)
			{
				DeferredLiterals.Add({ ToRawPtr(Pin.PinId.Node), Pin.Name, Src });
				return;
			}
			FString Text;
			FString Why;
			if (!PinValueFormText(Src, Pin.Facts, Pin.TypeId, Text, Why))
			{
				Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::BadArgs, Why);
				return;
			}
			OpSetPinValue(Pin.PinId, Text);
		}
		else
		{
			const TOptional<FBlueprintDslPinRef> Out = EvalExpr(Src, Bindings, Ctx);
			if (Out.IsSet())
			{
				OpConnect(Out.GetValue(), Pin.PinId);
			}
		}
	}

	void FBlueprintDslLower::WireByRefLiteral(const FDslForm& Src, const FBlueprintDslPinInfo& Pin, FLowerCtx& Ctx)
	{
		// K2 refuses a default on a by-ref pin; the literal arrives on a wire instead.
		if (const TOptional<FBlueprintDslPinRef> Out = MakeLiteralPin(Src, Ctx))
		{
			OpConnect(Out.GetValue(), Pin.PinId);
		}
	}

	void FBlueprintDslLower::SetStringTableText(const FDslForm& Src, const FBlueprintDslPinInfo& Pin)
	{
		FString TableId;
		FString Key;
		FString Why;
		if (!ParseStringTableForm(Src, TableId, Key, Why))
		{
			Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("pin \"%s\": %s"), *Pin.Name, *Why));
			return;
		}
		if (!Pin.Facts.IsScalar(EBpPinCategory::Text))
		{
			Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("pin \"%s\": (loctable ...) sets text, and this pin is %s - pass a plain value instead"), *Pin.Name, *Pin.TypeId));
			return;
		}
		if (Pin.Facts.bIsReference)
		{
			Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("pin \"%s\" is passed by reference and takes no default - wrap the text as (`KismetSystemLibrary.MakeLiteralText` %s)"),
				*Pin.Name, *DescribeForm(Src)));
			return;
		}
		OpSetPinStringTableText(Pin.PinId, TableId, Key);
	}

	void FBlueprintDslLower::WireByRefStruct(const FDslForm& Src, const FBlueprintDslPinInfo& Pin, FLowerCtx& Ctx)
	{
		/** K2 refuses a default on a by-ref pin but takes values on its split members, which is
		 *  how the editor fills one in. K2 names a member pin "<Pin>_<Member>" by the field's
		 *  authored name, the same name a (struct ...) form spells. */
		if (!Pin.Facts.Struct || Pin.Facts.IsContainer())
		{
			Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("a value form initializes a struct pin; this pin is %s"), *Pin.TypeId));
			return;
		}
		/** The value round-trips through the codec so the members come out spelled as the split
		 *  pins are: a struct form's members by name (a member the read omits is at its default),
		 *  a vector tuple's components in order. */
		Props::FStructScratch Value(*Pin.Facts.Struct);
		FString Why;
		FDslForm Members;
		if (!Props::WriteStructValue(Pin.Facts.Struct, Value.Get(), Src, Why)
			|| Props::ReadStructValue(Pin.Facts.Struct, Value.Get(), Members) != Props::EReadResult::Value)
		{
			Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::BadArgs, Why.IsEmpty()
				? FString::Printf(TEXT("by-ref pin \"%s\": %s has no member spelling"), *Pin.Name, *Pin.Facts.Struct->GetName()) : Why);
			return;
		}
		TArray<TPair<FString, const FDslForm*>> Pairs;
		const bool bNamed = Values::IsStructForm(Members) && Values::ParseStructPairs(Members, Pairs);
		TArray<FBlueprintDslPinRef> Leaves;
		const FBlueprintDslOpResult Split = Setup.Ops->SplitPin(Pin.PinId, Leaves);
		if (!Split.bSuccess)
		{
			Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::ApplyFailed, Split.Error);
			return;
		}
		// Member pins are by-value, so writing them never reshapes the node and Info stays current.
		const FBlueprintDslNodeInfo Info = OpNodeInfo(Pin.PinId.Node);
		// Member values come from the struct itself, never from a binding.
		FBindings None;
		for (int32 LeafIndex = 0; LeafIndex < Leaves.Num(); ++LeafIndex)
		{
			const FBlueprintDslPinInfo* Leaf = Info.InputPins.FindByPredicate(
				[&Leaves, LeafIndex](const FBlueprintDslPinInfo& Candidate) { return Candidate.PinId.IndexId == Leaves[LeafIndex].IndexId; });
			const FDslForm* MemberValue = nullptr;
			if (Leaf && bNamed)
			{
				const FString Member = Leaf->Name.Mid(Pin.Name.Len() + 1);
				const TPair<FString, const FDslForm*>* Pair = Pairs.FindByPredicate(
					[&Member](const TPair<FString, const FDslForm*>& Candidate) { return Candidate.Key == Member; });
				MemberValue = Pair ? Pair->Value : nullptr;
			}
			else if (Leaf && Members.Items.IsValidIndex(LeafIndex))
			{
				MemberValue = &Members.Items[LeafIndex];
			}
			if (MemberValue)
			{
				WireArg(*MemberValue, *Leaf, None, Ctx);
			}
			if (bFailed)
			{
				return;
			}
		}
	}

	void FBlueprintDslLower::RecordStaleWire(const FDslForm& Form, const FBlueprintDslPinInfo& DstPin)
	{
		// A stale reference creates no node that could own a comment.
		WarnDroppedComments(Form,
			TEXT("is attached inside an expression and was dropped - comments label statement runs and node notes only"));
		FString Qualifier;
		FString Name;
		bool bShapeOk = Form.Items.Num() == 2 || Form.Items.Num() == 3;
		if (bShapeOk && Form.Items.Num() == 3)
		{
			bShapeOk = Forms::TryNameText(Form.Items[1], Qualifier);
		}
		if (bShapeOk)
		{
			bShapeOk = Forms::TryNameText(Form.Items.Last(), Name);
		}
		if (!bShapeOk)
		{
			Fail(ErrorCodes::MalformedStaleRef, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(stale ...) takes (stale Name) for a value bound elsewhere in this entry, or (stale EntryName Name) for another entry's value, got: %s"),
				*DescribeForm(Form)), Form.Line);
			return;
		}
		FPendingStaleWire Wire;
		Wire.DstNode = ToRawPtr(DstPin.PinId.Node);
		Wire.DstPinName = DstPin.Name;
		Wire.Qualifier = MoveTemp(Qualifier);
		Wire.Name = MoveTemp(Name);
		Wire.OwnerEntryKey = CurrentLedgerKey;
		Wire.Line = Form.Line;
		PendingStaleWires.Add(MoveTemp(Wire));
	}

	FBlueprintDslPinRef FBlueprintDslLower::StaleSourceRef(const FDslForm& Form)
	{
		FString Qualifier;
		FString Name;
		if ((Form.Items.Num() != 2 && Form.Items.Num() != 3)
			|| (Form.Items.Num() == 3 && !Forms::TryNameText(Form.Items[1], Qualifier))
			|| !Forms::TryNameText(Form.Items.Last(), Name))
		{
			return FBlueprintDslPinRef();
		}
		UEdGraphNode* SourceNode = nullptr;
		FString SourcePinName;
		const FString TargetKey = (Qualifier.IsEmpty() ? CurrentLedgerKey : Qualifier).ToLower();
		if (const TMap<FDslName, FStaleSource>* Ledger = StaleLedgers.Find(TargetKey))
		{
			const FStaleSource* Source = Ledger->Find(FDslName(Name));
			if (Source && !Source->bAmbiguous)
			{
				SourceNode = Source->Node;
				SourcePinName = Source->PinName;
			}
		}
		else if (!Qualifier.IsEmpty())
		{
			SourceNode = FindEntryNode(Qualifier);
			SourcePinName = Name;
		}
		if (!SourceNode || bFailed)
		{
			return FBlueprintDslPinRef();
		}
		const FBlueprintDslNodeInfo Info = OpNodeInfo(SourceNode);
		const FBlueprintDslPinInfo* Pin = PinNamed(Info.OutputPins, SourcePinName);
		return Pin && !IsExecPin(*Pin) ? Pin->PinId : FBlueprintDslPinRef();
	}

	// Call node creation

	UEdGraphNode* FBlueprintDslLower::ClaimAnchorNode(EBpAnchorKind Kind, const FString& AnchorName, const FString& TypeId)
	{
		if (bExpressionInput)
		{
			Fail(ErrorCodes::ExpressionInputImpure, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("%s names a node that is already in the graph, which an expression cannot take over"), *TypeId));
			return nullptr;
		}
		const TCHAR* What = Kind == EBpAnchorKind::Timeline ? TEXT("timeline")
			: Kind == EBpAnchorKind::Collapsed ? TEXT("collapsed graph")
			: TEXT("add-component template");
		if (AnchorName.IsEmpty())
		{
			Fail(ErrorCodes::UnknownNodeType, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("%s names no %s"), *TypeId, What));
			return nullptr;
		}
		UEdGraphNode* Match = nullptr;
		bool bAllClaimed = false;
		TArray<FString> Available;
		for (UEdGraphNode* Node : OpGetNodes())
		{
			const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
			if (bFailed)
			{
				return nullptr;
			}
			if ((IsCollapsedAnchor(Node) ? EBpAnchorKind::Collapsed : AnchorKindOfClass(Info.NodeClass)) != Kind)
			{
				continue;
			}
			const FString LiveName = AnchorNodeName(Kind, Node);
			if (LiveName.IsEmpty())
			{
				continue;
			}
			Available.AddUnique(LiveName);
			if (!LiveName.Equals(AnchorName, ESearchCase::CaseSensitive) || Match)
			{
				continue;
			}
			if (DeletedAnchors.Contains(Node) && Kind == EBpAnchorKind::AddComponent)
			{
				// Another node of the same template may still be free.
				bAllClaimed = true;
				continue;
			}
			if (DeletedAnchors.Contains(Node))
			{
				Fail(ErrorCodes::AnchorDeleteInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(%s ...) and (%s %s) cannot both appear in one document; keep the node or delete it."),
					*TypeId, *TypeId, Meta::DeleteToken));
				return nullptr;
			}
			if (ClaimedAnchors.Contains(Node))
			{
				if (Kind == EBpAnchorKind::Timeline || Kind == EBpAnchorKind::Collapsed)
				{
					// One statement per node: another flow into the timeline or collapsed node is a goto.
					Fail(ErrorCodes::AnchorRestated, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("%s already has a statement in this document; enter another of its inputs with (goto _label %s `Pin`)"),
						*TypeId, Meta::ViaToken));
					return nullptr;
				}
				// Each add-component statement claims one node.
				bAllClaimed = true;
				continue;
			}
			Match = Node;
		}
		if (!Match)
		{
			Fail(bAllClaimed ? ErrorCodes::AddComponentExhausted : ErrorCodes::UnknownNodeType, EGraphDslErrorKind::BadArgs, bAllClaimed
				? FString::Printf(
					TEXT("Every existing add-component node for template \"%s\" is already used by an earlier statement in this document; add another component node in the Blueprint editor first."),
					*AnchorName)
				: FString::Printf(
					TEXT("%s does not match an existing %s node in this graph - anchored nodes are reused, never created from text. Create it in the Blueprint editor first. Available: %s"),
					*TypeId, What, *NameListText(Available)));
			return nullptr;
		}
		ClaimedAnchors.Add(Match);
		// The anchor's one statement owns all of its wiring.
		if (!SeveredAnchors.Contains(Match))
		{
			SeveredAnchors.Add(Match);
			SeverAnchorLinks(Match);
			if (bFailed)
			{
				return nullptr;
			}
		}
		return Match;
	}

	bool FBlueprintDslLower::CheckAnchorDeleteHead(const FDslForm& Form)
	{
		FString TypeId;
		FString AnchorName;
		const EBpAnchorKind Kind = Forms::TryNameText(Form.Items[0], TypeId) ? ParseAnchorHead(TypeId, AnchorName) : EBpAnchorKind::None;
		if (Kind != EBpAnchorKind::None && !AnchorName.IsEmpty())
		{
			return true;
		}
		Fail(ErrorCodes::AnchorDeleteInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
			TEXT("(%s %s): only an anchored statement takes %s: a timeline (`Timeline|Name`), an add-component call (`AddComponent|Name`) or a collapsed node (`Collapsed|Name`). To remove any other node, leave its statement out of the write."),
			*DescribeForm(Form.Items[0]), Meta::DeleteToken, Meta::DeleteToken));
		return false;
	}

	void FBlueprintDslLower::ProcessAnchorDelete(const FDslForm& Form, const FString* StmtNote)
	{
		if (!CheckAnchorDeleteHead(Form))
		{
			return;
		}
		FString TypeId;
		FString AnchorName;
		Forms::TryNameText(Form.Items[0], TypeId);
		const EBpAnchorKind Kind = ParseAnchorHead(TypeId, AnchorName);
		if (StmtNote != nullptr)
		{
			Diags.Warn(FString::Printf(TEXT("the note \"; %s\" on (%s %s) was dropped with the node"), **StmtNote, *TypeId, Meta::DeleteToken));
		}
		UEdGraphNode* Match = nullptr;
		bool bStated = false;
		for (UEdGraphNode* Node : OpGetNodes())
		{
			const EBpAnchorKind NodeKind = IsCollapsedAnchor(Node) ? EBpAnchorKind::Collapsed : AnchorKindOfClass(OpNodeInfo(Node).NodeClass);
			if (bFailed)
			{
				return;
			}
			if (NodeKind != Kind || !AnchorNodeName(Kind, Node).Equals(AnchorName, ESearchCase::CaseSensitive))
			{
				continue;
			}
			// Each delete takes one node, so two deletes of an add-component template remove two of its nodes.
			if (DeletedAnchors.Contains(Node))
			{
				continue;
			}
			if (ClaimedAnchors.Contains(Node))
			{
				bStated = true;
				continue;
			}
			Match = Node;
			break;
		}
		if (!Match)
		{
			if (bStated)
			{
				Fail(ErrorCodes::AnchorDeleteInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(%s ...) and (%s %s) cannot both appear in one document; keep the node or delete it."),
					*TypeId, *TypeId, Meta::DeleteToken));
				return;
			}
			// As with an entry tombstone, the node being gone already is the state the delete asks for.
			Diags.Warn(FString::Printf(TEXT("(%s %s): no such node in this graph, so nothing was deleted"), *TypeId, Meta::DeleteToken));
			return;
		}
		// A node another entry reaches is that entry's to delete; a node no entry reaches, or one this entry shares, is this one's too.
		if (UEdGraphNode* Owner = OtherEntryHolding(Match))
		{
			Fail(ErrorCodes::AnchorDeleteInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(%s %s) names a node of entry \"%s\", which this entry does not reach. Delete it in that entry's body."),
				*TypeId, Meta::DeleteToken, *EntryLabelFor(OpNodeInfo(Owner))));
			return;
		}
		if (Kind == EBpAnchorKind::Collapsed && Setup.WrittenGraphPaths != nullptr)
		{
			// Removing the node removes its graph and every graph nested in it, so none of them may be one this document writes.
			TArray<const UEdGraph*> Doomed;
			if (const UEdGraph* Collapsed = CollapsedGraphOf(Match))
			{
				Doomed.Add(Collapsed);
			}
			for (int32 Index = 0; Index < Doomed.Num(); ++Index)
			{
				const UEdGraph* Graph = Doomed[Index];
				if (Setup.WrittenGraphPaths->Contains(Graph->GetPathName()))
				{
					Fail(ErrorCodes::AnchorDeleteInvalid, EGraphDslErrorKind::BadArgs, Index == 0
						? FString::Printf(
							TEXT("(%s %s) and (%s `%s` ...) cannot both appear in one document: deleting the node removes its graph. Keep the collapsed graph or delete its node."),
							*TypeId, Meta::DeleteToken, CollapsedHead, *AnchorName)
						: FString::Printf(
							TEXT("(%s %s) and (%s `%s` ...) cannot both appear in one document: deleting the node removes the collapsed graph `%s` nested in its graph. Keep that graph or delete the node."),
							*TypeId, Meta::DeleteToken, CollapsedHead, *Graph->GetName(), *Graph->GetName()));
					return;
				}
				for (const UEdGraph* SubGraph : Graph->SubGraphs)
				{
					if (SubGraph)
					{
						Doomed.AddUnique(SubGraph);
					}
				}
			}
		}
		// Not a claim: a comment box open around the statement must not take a node the write removes.
		DeletedAnchors.Add(Match);
	}

	UEdGraphNode* FBlueprintDslLower::OtherEntryHolding(UEdGraphNode* Node) const
	{
		UEdGraphNode* Other = nullptr;
		for (const TPair<UEdGraphNode*, TSet<UEdGraphNode*>>& Entry : EntryFootprints)
		{
			if (!Entry.Value.Contains(Node))
			{
				continue;
			}
			if (Entry.Key == CurrentEntryNode)
			{
				return nullptr;
			}
			Other = Other ? Other : Entry.Key;
		}
		return Other;
	}

	void FBlueprintDslLower::RefuseNestedAnchorDelete(const FDslForm& Form)
	{
		Fail(ErrorCodes::AnchorDeleteInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
			TEXT("(%s %s) deletes a node only as a statement directly in an entry's body or one of its section bodies, not inside a control-flow body or a value. Put the delete there."),
			*DescribeForm(Form.Items[0]), Meta::DeleteToken));
	}

	void FBlueprintDslLower::DeleteAnchors()
	{
		/** DeleteNode runs the node's own destroy path: a timeline removes its template through
		 *  FBlueprintEditorUtils::RemoveTimeline, and a collapsed node removes its graph. */
		for (UEdGraphNode* Node : DeletedAnchors)
		{
			OpDeleteNode(Node);
			if (bFailed)
			{
				return;
			}
		}
		DeletedAnchors.Reset();
	}

	TSet<UEdGraphNode*> FBlueprintDslLower::DirectedFootprint(UEdGraphNode* Root)
	{
		TSet<UEdGraphNode*> Reached;
		TArray<UEdGraphNode*> Queue = { Root };
		while (!Queue.IsEmpty() && !bFailed)
		{
			UEdGraphNode* Node = Queue.Pop();
			if (!Node || Reached.Contains(Node))
			{
				continue;
			}
			Reached.Add(Node);
			const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				if (IsExecPin(Pin))
				{
					for (const FBlueprintDslPinRef& Connected : Pin.ConnectedPins)
					{
						Queue.Add(Connected.Node);
					}
				}
			}
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				if (!IsExecPin(Pin))
				{
					for (const FBlueprintDslPinRef& Connected : Pin.ConnectedPins)
					{
						Queue.Add(Connected.Node);
					}
				}
			}
		}
		return Reached;
	}

	bool FBlueprintDslLower::IsRootNode(UEdGraphNode* Node)
	{
		const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
		const auto HasExec = [](const TArray<FBlueprintDslPinInfo>& Pins)
		{
			return Pins.ContainsByPredicate([](const FBlueprintDslPinInfo& Pin) { return IsExecPin(Pin); });
		};
		return HasExec(Info.OutputPins) && !HasExec(Info.InputPins);
	}

	void FBlueprintDslLower::CollectReusableNodes(UEdGraphNode* Entry, const TSet<UEdGraphNode*>& Footprint)
	{
		TMap<FString, TArray<UEdGraphNode*>>& ReusableByReference = ReusableByEntry.FindOrAdd(Entry);
		for (UEdGraphNode* Node : PreexistingNodes)
		{
			if (!Footprint.Contains(Node))
			{
				continue;
			}
			const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
			if (bFailed)
			{
				return;
			}
			if (IsEntryNode(Info) || AnchorKindOfClass(Info.NodeClass) != EBpAnchorKind::None)
			{
				continue;
			}
			const FString Reference = UE::BlueprintReferences::GetNodeReference(*Node);
			if (!Reference.IsEmpty())
			{
				ReusableByReference.FindOrAdd(Reference).Add(Node);
			}
		}
		/** The read names the values it binds in node path order, so taking held nodes over in that order gives each form back the
		 *  node it was read from, and the text reads back unchanged. */
		for (TPair<FString, TArray<UEdGraphNode*>>& Pair : ReusableByReference)
		{
			Pair.Value.Sort([](const UEdGraphNode& A, const UEdGraphNode& B) { return NumericPathLess(A.GetPathName(), B.GetPathName()); });
		}
	}

	UEdGraphNode* FBlueprintDslLower::AdoptPreexisting(const FString& TypeId, EBpMemberOpKind Kind)
	{
		const FString Reference = Setup.Ops->ReferenceForForm(TypeId, Kind);
		const TMap<FString, TArray<UEdGraphNode*>>* EntryNodes = Reference.IsEmpty() ? nullptr : ReusableByEntry.Find(CurrentEntryNode);
		const TArray<UEdGraphNode*>* Candidates = EntryNodes ? EntryNodes->Find(Reference) : nullptr;
		if (!Candidates || bFailed)
		{
			return nullptr;
		}
		for (UEdGraphNode* Node : *Candidates)
		{
			if (AdoptedNodes.Contains(Node) || !Setup.Graph->Nodes.Contains(Node))
			{
				continue;
			}
			return TakeOver(Node);
		}
		return nullptr;
	}

	UEdGraphNode* FBlueprintDslLower::TakeOver(UEdGraphNode* Node)
	{
		AdoptedNodes.Add(Node);
		// The form's statement owns all of the node's wiring, as it would a fresh node's.
		SeverAnchorLinks(Node);
		if (bFailed)
		{
			return nullptr;
		}
		const FBlueprintDslOpResult Reset = Setup.Ops->ResetNodeForReuse(Node);
		if (!Reset.bSuccess)
		{
			Fail(ErrorCodes::NodeCreateFailed, EGraphDslErrorKind::ApplyFailed, Reset.Error);
			return nullptr;
		}
		return Node;
	}

	UEdGraphNode* FBlueprintDslLower::TakeStatementClaim(const FString& TypeId, EBpMemberOpKind Kind)
	{
		if (ActiveClaims == nullptr || bFailed)
		{
			return nullptr;
		}
		const FString Reference = Setup.Ops->ReferenceForForm(TypeId, Kind);
		for (UEdGraphNode* Node : *ActiveClaims)
		{
			if (AdoptedNodes.Contains(Node) || !Setup.Graph->Nodes.Contains(Node))
			{
				continue;
			}
			/** A form without a reference (an operator token) takes the node its read printed with that type id, so a node
			 *  the token stands for keeps its exact function, as a case-insensitive string comparison does. */
			const bool bSameNode = Reference.IsEmpty()
				? OpNodeInfo(Node).TypeId.Equals(TypeId, ESearchCase::CaseSensitive)
				: UE::BlueprintReferences::GetNodeReference(*Node).Equals(Reference, ESearchCase::CaseSensitive);
			if (bFailed)
			{
				return nullptr;
			}
			if (bSameNode)
			{
				return TakeOver(Node);
			}
		}
		// A class change on a matched statement keeps its node: a claimed node of the kind the form creates takes the new class.
		for (UEdGraphNode* Node : *ActiveClaims)
		{
			if (AdoptedNodes.Contains(Node) || !Setup.Graph->Nodes.Contains(Node))
			{
				continue;
			}
			const FBlueprintDslBoolResult Retargeted = Setup.Ops->RetargetNodeClass(Node, TypeId, Kind);
			if (!Retargeted.bSuccess)
			{
				Fail(ErrorCodes::NodeCreateFailed, EGraphDslErrorKind::ApplyFailed, Retargeted.Error);
				return nullptr;
			}
			if (Retargeted.bValue)
			{
				return TakeOver(Node);
			}
		}
		return nullptr;
	}

	void FBlueprintDslLower::RecordKnots()
	{
		HeldKnots.Reset();
		auto EndsOf = [](const UEdGraphPin* Pin)
		{
			TArray<FKnotEnd> Ends;
			for (const UEdGraphPin* Linked : Pin ? Pin->LinkedTo : TArray<UEdGraphPin*>())
			{
				if (Linked && Linked->GetOwningNode())
				{
					Ends.Add({ Linked->GetOwningNode(), Linked->PinName });
				}
			}
			return Ends;
		};
		for (UEdGraphNode* Node : PreexistingNodes)
		{
			if (UK2Node_Knot* Knot = Cast<UK2Node_Knot>(Node))
			{
				HeldKnots.Add({ Knot, EndsOf(Knot->GetInputPin()), EndsOf(Knot->GetOutputPin()) });
			}
		}
	}

	void FBlueprintDslLower::RestoreKnots()
	{
		const UEdGraphSchema* Schema = Setup.Graph->GetSchema();
		TMap<UEdGraphNode*, const FHeldKnot*> KnotByNode;
		for (const FHeldKnot& Held : HeldKnots)
		{
			KnotByNode.Add(Held.Knot, &Held);
		}
		auto PinOf = [this](const FKnotEnd& End, EEdGraphPinDirection Direction) -> UEdGraphPin*
		{
			if (!End.Node || !Setup.Graph->Nodes.Contains(End.Node))
			{
				return nullptr;
			}
			if (UK2Node_Knot* Knot = Cast<UK2Node_Knot>(End.Node))
			{
				return Direction == EGPD_Input ? Knot->GetInputPin() : Knot->GetOutputPin();
			}
			return End.Node->FindPin(End.PinName, Direction);
		};
		// Several merging exec paths restore the same knot links, which must not be made twice.
		auto LinkOnce = [Schema](UEdGraphPin* Out, UEdGraphPin* In)
		{
			if (Out && In && !Out->LinkedTo.Contains(In))
			{
				Schema->TryCreateConnection(Out, In);
			}
		};
		/** Restores Held's links toward every end Source now reaches directly, then the link into Held. True when any wire
		 *  went back through the knot. Source is a non-knot output the knot chain starts from. Pins are found afresh
		 *  after each break: breaking a link can reconstruct a macro instance at either end, replacing its pins. */
		auto Restore = [this, &KnotByNode, &PinOf, &LinkOnce, Schema](const FHeldKnot& Held, const FKnotEnd& SourceEnd, auto&& Self) -> bool
		{
			UK2Node_Knot* Knot = Cast<UK2Node_Knot>(Held.Knot);
			if (!Knot || !Setup.Graph->Nodes.Contains(Knot))
			{
				return false;
			}
			bool bRestored = false;
			for (const FKnotEnd& Target : Held.Targets)
			{
				if (const FHeldKnot* Next = KnotByNode.FindRef(Target.Node))
				{
					if (Self(*Next, SourceEnd, Self))
					{
						LinkOnce(Knot->GetOutputPin(), PinOf(Target, EGPD_Input));
						bRestored = true;
					}
					continue;
				}
				UEdGraphPin* Source = PinOf(SourceEnd, EGPD_Output);
				UEdGraphPin* TargetPin = PinOf(Target, EGPD_Input);
				if (Source && TargetPin && Source->LinkedTo.Contains(TargetPin))
				{
					Schema->BreakSinglePinLink(Source, TargetPin);
					LinkOnce(Knot->GetOutputPin(), PinOf(Target, EGPD_Input));
					bRestored = true;
				}
			}
			return bRestored;
		};
		for (const FHeldKnot& Held : HeldKnots)
		{
			// Each chain restores from its knot that non-knot outputs feed; merging exec paths feed one knot from several.
			const bool bFedByKnot = Held.Sources.ContainsByPredicate(
				[&KnotByNode](const FKnotEnd& End) { return KnotByNode.Contains(End.Node); });
			if (Held.Sources.IsEmpty() || bFedByKnot)
			{
				continue;
			}
			for (const FKnotEnd& SourceEnd : Held.Sources)
			{
				if (PinOf(SourceEnd, EGPD_Output) && Restore(Held, SourceEnd, Restore))
				{
					LinkOnce(PinOf(SourceEnd, EGPD_Output), Cast<UK2Node_Knot>(Held.Knot)->GetInputPin());
				}
			}
		}
	}

	FBlueprintDslNodeInfo FBlueprintDslLower::CreateCallNode(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const TArray<FString>* BindNames, const FString* StmtNote, EBpMemberOpKind MemberKind, const FString* SelectedOutput, bool bAsValue)
	{
		/** (set `X` ...), the delegate verbs (add/remove/clear `X` ...), (message `X` ...), the
		 *  struct verbs (make/break/setmembers `Struct` ...), and the casts (cast/castclass
		 *  `Class` ...) wrap a reference; the verb decides the node kind and the reference
		 *  becomes the head. */
		if (!Form.Items.IsEmpty() && IsSymbolForm(Form.Items[0]))
		{
			if (const EBpMemberOpKind* VerbKind = MemberVerbKind(Form.Items[0].StringValue))
			{
				if (Form.Items.Num() < 2 || !IsSymbolForm(Form.Items[1]))
				{
					const TCHAR* Example = TEXT("`self.Member` or `Owner.Member`");
					switch (*VerbKind)
					{
					case EBpMemberOpKind::MakeStruct:
					case EBpMemberOpKind::BreakStruct:
					case EBpMemberOpKind::SetMembersInStruct:
						Example = TEXT("a struct type: `StructName` or `/Package/StructAsset`");
						break;
					case EBpMemberOpKind::Cast:
						Example = TEXT("a class or enum: `ClassName`, `EnumName`, or `/Package/Asset`");
						break;
					case EBpMemberOpKind::ClassCast:
						Example = TEXT("a class: `ClassName` or `/Package/BlueprintAsset`");
						break;
					case EBpMemberOpKind::EnumLiteral:
					case EBpMemberOpKind::EnumCount:
					case EBpMemberOpKind::EnumForEach:
						Example = TEXT("an enum type: `EnumName` or `/Package/EnumAsset`");
						break;
					case EBpMemberOpKind::ClassDefaults:
						Example = TEXT("a class: `ClassName` or `/Package/BlueprintAsset`");
						break;
					case EBpMemberOpKind::Subsystem:
					case EBpMemberOpKind::SubsystemFromPC:
						Example = TEXT("a subsystem class: `ClassName` or `/Package/BlueprintAsset`");
						break;
					default:
						break;
					}
					Fail(ErrorCodes::NodeCreateFailed, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("(%s ...) takes a reference first: %s"),
						*Form.Items[0].StringValue, Example));
					return FBlueprintDslNodeInfo();
				}
				FDslForm Inner = Form;
				Inner.Items.RemoveAt(0);
				return CreateCallNode(Inner, Bindings, Ctx, BindNames, StmtNote, *VerbKind, SelectedOutput, bAsValue);
			}
		}
		// Reject stale references that reached node creation instead of a consuming pin.
		if (IsStaleForm(Form))
		{
			Fail(ErrorCodes::StaleRefMisplaced, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(stale ...) is a cross-scope pin reference and can only sit where a value is consumed (a call argument, a condition, a loop's array, a return value); it cannot be bound or stand alone: %s"),
				*DescribeForm(Form)));
			return FBlueprintDslNodeInfo();
		}
		const TArray<FDslForm>& Items = Form.Items;
		// Quoted heads are ordinary type ids; only symbol heads dispatch sugar forms.
		FString TypeId;
		if (Items.IsEmpty() || !Forms::TryNameText(Items[0], TypeId))
		{
			Fail(ErrorCodes::InvalidCallHead, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("Node call must start with a node type name, got: %s"), *DescribeForm(Form)));
			return FBlueprintDslNodeInfo();
		}
		TArray<FDslForm> PosArgs;
		TArray<TPair<FString, FDslForm>> KwArgs;
		TMap<FDslName, FDslForm> MetaArgs;
		TSet<FDslName> SeenKw;
		TArray<TPair<FString, TArray<FDslForm>>> ExecConts; // (pin name, stmts)
		// A timeline statement's (tracks ...) section, applied once the statement claims its node.
		FString TimelineName;
		const bool bTimelineHead = ParseAnchorHead(TypeId, TimelineName) == EBpAnchorKind::Timeline;
		const FDslForm* TracksSection = nullptr;
		int32 Index = 1;
		while (Index < Items.Num())
		{
			const FDslForm& Arg = Items[Index];
			if (bTimelineHead && IsTracksSection(Arg))
			{
				if (TracksSection)
				{
					Fail(ErrorCodes::TimelineTracksInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("(%s ...) carries more than one (tracks ...) section; list every track in one."), *TypeId));
					return FBlueprintDslNodeInfo();
				}
				TracksSection = &Arg;
				++Index;
			}
			else if (IsExecContForm(Arg))
			{
				ExecConts.Emplace(Arg.Items[0].KeywordBody(), SliceBody(Arg, 1));
				++Index;
			}
			else if (Arg.IsKeyword())
			{
				if (Arg.IsMetaKeyword())
				{
					const FString MetaKey = Arg.MetaName();
					if (Index + 1 >= Items.Num())
					{
						Fail(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("Metadata :!%s has no value in (%s ...)"), *MetaKey, *TypeId));
						return FBlueprintDslNodeInfo();
					}
					MetaArgs.Add(FDslName(MetaKey), Items[Index + 1]);
					Index += 2;
					continue;
				}
				const FString PinName = Arg.KeywordBody();
				if (Index + 1 >= Items.Num())
				{
					Fail(ErrorCodes::KeywordMissingValue, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("Keyword :%s has no value in (%s ...)"), *PinName, *TypeId));
					return FBlueprintDslNodeInfo();
				}
				if (SeenKw.Contains(FDslName(PinName)))
				{
					Fail(ErrorCodes::DuplicateKeyword, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("Duplicate keyword argument :%s in (%s ...)"), *PinName, *TypeId));
					return FBlueprintDslNodeInfo();
				}
				SeenKw.Add(FDslName(PinName));
				KwArgs.Emplace(PinName, Items[Index + 1]);
				Index += 2;
			}
			else
			{
				if (KwArgs.IsEmpty() && ExecConts.IsEmpty() && !MetaArgs.IsEmpty())
				{
					Fail(ErrorCodes::PositionalAfterKeyword, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("Positional arg after metadata in (%s ...); metadata keywords come after the arguments, so move each :!key value pair to the end of the form"),
						*TypeId));
					return FBlueprintDslNodeInfo();
				}
				if (!KwArgs.IsEmpty() || !ExecConts.IsEmpty() || !MetaArgs.IsEmpty())
				{
					Fail(ErrorCodes::PositionalAfterKeyword, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("Positional arg after keyword arg or exec continuation in (%s ...)"), *TypeId));
					return FBlueprintDslNodeInfo();
				}
				PosArgs.Add(Arg);
				++Index;
			}
		}

		// Pre-evaluate list expressions so their nodes are created before the call node.
		TArray<TOptional<FBlueprintDslPinRef>> PrePos;
		for (const FDslForm& Arg : PosArgs)
		{
			PrePos.Add(PreEvalArg(Arg, Bindings, Ctx));
			if (bFailed)
			{
				return FBlueprintDslNodeInfo();
			}
		}
		TMap<FDslName, TOptional<FBlueprintDslPinRef>> PreKw;
		for (const TPair<FString, FDslForm>& Kw : KwArgs)
		{
			PreKw.Add(FDslName(Kw.Key), PreEvalArg(Kw.Value, Bindings, Ctx));
			if (bFailed)
			{
				return FBlueprintDslNodeInfo();
			}
		}

		/** Remove and validate wiring metadata here; the remaining metadata applies after node
		 *  creation. Container terminal types are consumed while wiring operands. */
		TOptional<FString> ViaMeta;
		TOptional<FString> ElementTypeMeta;
		TOptional<FString> ValueTypeMeta;
		Meta::FDslMetaValue PureMeta;
		if (!TakeWiringMeta(MetaArgs, TypeId, ViaMeta, ElementTypeMeta, ValueTypeMeta)
			|| !TakeMeta(MetaArgs, TypeId, TEXT("pure"), PureMeta))
		{
			return FBlueprintDslNodeInfo();
		}

		/** Timeline and add-component heads reuse existing nodes; their arguments are keywords over
		 *  the live pin shape. */
		FString AnchorName;
		const EBpAnchorKind AnchorKind = ParseAnchorHead(TypeId, AnchorName);
		UEdGraphNode* Node = nullptr;
		if (AnchorKind != EBpAnchorKind::None)
		{
			if (!PosArgs.IsEmpty())
			{
				Fail(ErrorCodes::NodeRefTakesKeywordsOnly, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("%s references an existing node and takes keyword arguments only (:PinName value); got %d positional argument(s)"),
					*TypeId, PosArgs.Num()));
				return FBlueprintDslNodeInfo();
			}
			Node = ClaimAnchorNode(AnchorKind, AnchorName, TypeId);
			if (Node && TracksSection && !bFailed)
			{
				FBlueprintDslTimelineTracks Tracks;
				FString TracksError;
				if (!ParseTracksSection(*TracksSection, Tracks, TracksError))
				{
					Fail(ErrorCodes::TimelineTracksInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("%s: %s"), *TypeId, *TracksError));
					return FBlueprintDslNodeInfo();
				}
				const FBlueprintDslOpResult Applied = Setup.Ops->SetTimelineTracks(Node, Tracks);
				if (!Applied.bSuccess)
				{
					Fail(ErrorCodes::TimelineTracksInvalid, EGraphDslErrorKind::ApplyFailed, FString::Printf(TEXT("%s: %s"), *TypeId, *Applied.Error));
					return FBlueprintDslNodeInfo();
				}
			}
		}
		else
		{
			TGuardValue<bool> WrittenHead(bCreatingWrittenHead, true);
			Node = Create(TypeId, MemberKind);
		}
		if (bFailed || !Node)
		{
			return FBlueprintDslNodeInfo();
		}
		FBlueprintDslNodeInfo Info = OpNodeInfo(Node);

		// An annotated terminal type applies to the container before any operand connects.
		const EBpContainerKind ContainerKind = MakeContainerKindOfClass(Info.NodeClass);
		for (const bool bValueHalf : { false, true })
		{
			const TOptional<FString>& Wanted = bValueHalf ? ValueTypeMeta : ElementTypeMeta;
			const TCHAR* Token = bValueHalf ? Meta::ValueTypeToken : Meta::TypeToken;
			if (!Wanted.IsSet() || Setup.Ops->RetypeWildcardTerminal(Node, *Wanted, bValueHalf).bValue)
			{
				continue;
			}
			Fail(ErrorCodes::TypeMetaNotApplicable, EGraphDslErrorKind::BadArgs,
				ContainerKind == EBpContainerKind::None
					? FString::Printf(TEXT("%s cannot carry %s - it names a node with no wildcard terminal to resolve (Make Array, Make Set, Make Map, and a macro with wildcard pins do)"), *TypeId, Token)
				: bValueHalf && ContainerKind != EBpContainerKind::Map
					? FString::Printf(TEXT("%s has one terminal type, so %s applies only to Make Map"), *TypeId, Token)
					: FString::Printf(TEXT("%s \"%s\" on %s names no pin type"), Token, **Wanted, *TypeId));
			return FBlueprintDslNodeInfo();
		}
		if (ElementTypeMeta.IsSet() || ValueTypeMeta.IsSet())
		{
			Info = OpNodeInfo(Node);
			if (bFailed)
			{
				return FBlueprintDslNodeInfo();
			}
		}

		/** A cast's form is stated, never inferred from a bind or a selector: guessing would turn
		 *  an exec cast with an unwired failure into a pure one. It is set even when :!pure is
		 *  absent, because a fresh cast's purity follows an editor preference. */
		const bool bObjectCast = NodeClassIs(Info.NodeClass, *UK2Node_DynamicCast::StaticClass())
			|| NodeClassIs(Info.NodeClass, *UK2Node_ClassDynamicCast::StaticClass());
		const bool bPure = PureMeta.Keyword && PureMeta.bFlag;
		/** A call takes its function's purity unless :!pure states the other form; omitting it
		 *  returns a matched node to the function's own. */
		const UK2Node_CallFunction* Call = TogglableCall(Node);
		if (Call)
		{
			// Continuations need exec pins, which a pure call has none of; the written form is not overridden.
			if (bPure && !ExecConts.IsEmpty())
			{
				Fail(ErrorCodes::PureMetaNotApplicable, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("%s with %s true cannot take (:`%s` ...): a pure call has no exec pins. Drop %s true to call it with exec pins, or drop the continuation and use its value."),
					*TypeId, Meta::PureToken, *ExecConts[0].Key, Meta::PureToken));
				return FBlueprintDslNodeInfo();
			}
			const bool bWantPure = PureMeta.Keyword ? PureMeta.bFlag : static_cast<bool>(Call->bDefaultsToPureFunc);
			if (Call->IsNodePure() != bWantPure)
			{
				if (!OpSetPurity(Node, bWantPure))
				{
					if (!bFailed)
					{
						Fail(ErrorCodes::PureMetaNotApplicable, EGraphDslErrorKind::BadArgs, CallNodeRefusesPurityOverride(*Call)
							? FString::Printf(TEXT("%s cannot take %s %s: this node can't change form between pure and impure, unlike a plain function call. Drop %s from this call"),
								*TypeId, Meta::PureToken, bWantPure ? TEXT("true") : TEXT("false"), Meta::PureToken)
							: FString::Printf(TEXT("%s cannot take %s %s: only a call to a function with an output can change form, and a call to an impure function turns pure only when the project allows it. Drop %s from this call"),
								*TypeId, Meta::PureToken, bWantPure ? TEXT("true") : TEXT("false"), Meta::PureToken));
					}
					return FBlueprintDslNodeInfo();
				}
				Info = OpNodeInfo(Node);
				if (bFailed)
				{
					return FBlueprintDslNodeInfo();
				}
			}
		}
		else if (PureMeta.Keyword && !bObjectCast)
		{
			// A byte-to-enum cast has only the pure form, so stating it is redundant but true.
			const bool bByteToEnum = NodeClassIs(Info.NodeClass, *UK2Node_CastByteToEnum::StaticClass());
			if (!bByteToEnum || !bPure)
			{
				Fail(ErrorCodes::PureMetaNotApplicable, EGraphDslErrorKind::BadArgs, bByteToEnum
					? FString::Printf(TEXT("The cast to `%s` is a byte-to-enum cast, which is always pure; drop %s false"), *TypeId, Meta::PureToken)
					: FString::Printf(TEXT("%s cannot carry %s - only an object or class cast or a function call takes %s. Drop %s from this call"), *TypeId, Meta::PureToken, Meta::PureToken, Meta::PureToken));
				return FBlueprintDslNodeInfo();
			}
		}
		if (bObjectCast)
		{
			if (bPure && !ExecConts.IsEmpty())
			{
				Fail(ErrorCodes::CastPurityMismatch, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("The cast to `%s` with %s true cannot take (:`%s` ...): a pure cast has no exec pins. Drop %s true to handle failure with (:`CastFailed` ...)."),
					*TypeId, Meta::PureToken, *ExecConts[0].Key, Meta::PureToken));
				return FBlueprintDslNodeInfo();
			}
			OpSetPurity(Node, bPure);
			Info = OpNodeInfo(Node);
			if (bFailed)
			{
				return FBlueprintDslNodeInfo();
			}
			const TCHAR* PurityHint = TEXT("an exec cast has no success output; add :!pure true for value and success, or handle failure with (:`CastFailed` ...)");
			if (!bPure && BindNames && BindNames->Num() > DataOuts(Info).Num())
			{
				Fail(ErrorCodes::CastPurityMismatch, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(bind ...) names %d values for the cast to `%s`, but %s"), BindNames->Num(), *TypeId, PurityHint));
				return FBlueprintDslNodeInfo();
			}
			// The success pin exists hidden on an exec cast; any other missing name is an ordinary unknown output.
			const UK2Node_DynamicCast* CastNode = Cast<UK2Node_DynamicCast>(Node);
			const UEdGraphPin* SuccessPin = CastNode ? CastNode->GetBoolSuccessPin() : nullptr;
			if (!bPure && SelectedOutput && SuccessPin && !PinNamed(Info.OutputPins, *SelectedOutput)
				&& SelectedOutput->Equals(SuccessPin->PinName.ToString(), ESearchCase::CaseSensitive))
			{
				Fail(ErrorCodes::CastPurityMismatch, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(`.%s` ...) selects the success output of the cast to `%s`, but %s"), **SelectedOutput, *TypeId, PurityHint));
				return FBlueprintDslNodeInfo();
			}
		}

		// Execution continuations turn a pure variable getter into a validated getter.
		if (!ExecConts.IsEmpty() && Setup.bWithPurity)
		{
			bool bHasExecOut = false;
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				bHasExecOut |= IsExecPin(Pin);
			}
			if (!bHasExecOut && OpSetPurity(Node, false))
			{
				Info = OpNodeInfo(Node);
			}
			if (bFailed)
			{
				return FBlueprintDslNodeInfo();
			}
		}

		if (bAsValue && !ValueOutPin(Info))
		{
			TArray<FString> ExecOutNames;
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				if (IsExecPin(Pin))
				{
					ExecOutNames.Add(Pin.Name);
				}
			}
			if (!ExecOutNames.IsEmpty())
			{
				FailSchema(ErrorCodes::ExecNodeAsValue, FString::Printf(
					TEXT("%s has execution outputs %s but no value, so it cannot be used as one. Call it as a statement with a continuation per output, like (:`%s` ...), or use a pure node that returns the value."),
					*TypeId, *NameListText(ExecOutNames), *ExecOutNames[0]), Info);
				return FBlueprintDslNodeInfo();
			}
		}

		const bool bWired = WireExec(Info, Ctx, ViaMeta.Get(FString()));
		if (bFailed)
		{
			return FBlueprintDslNodeInfo();
		}
		if (!ExecConts.IsEmpty())
		{
			Ctx.PendingExec.Reset(); // Multi-exec calls terminate the enclosing flow.
		}
		else if (bWired)
		{
			const TOptional<FBlueprintDslPinRef> ThenPin = ExecOut(Info, PinThen);
			Ctx.PendingExec.Reset();
			if (ThenPin.IsSet())
			{
				Ctx.PendingExec.Add(ThenPin.GetValue());
			}
		}

		TArray<const FBlueprintDslPinInfo*> AllIns = DataIns(Info);
		/** Grow dynamic data inputs until all positional arguments fit. Nodes that cannot add
		 *  data inputs fall through to the arity error. */
		if (Setup.bWithGrowPin)
		{
			while (PosArgs.Num() > AllIns.Num())
			{
				const int32 Before = AllIns.Num();
				if (!OpGrowNodePin(Node) || bFailed)
				{
					break;
				}
				Info = OpNodeInfo(Node);
				if (bFailed)
				{
					return FBlueprintDslNodeInfo();
				}
				AllIns = DataIns(Info);
				if (AllIns.Num() <= Before)
				{
					break;
				}
			}
			if (bFailed)
			{
				return FBlueprintDslNodeInfo();
			}
		}
		// Apply concrete literals until pin reshaping settles; wildcard literals remain deferred.
		while (PosArgs.Num() > AllIns.Num())
		{
			const int32 Before = AllIns.Num();
			// Restore speculative defaults if this pass does not reshape the node.
			TArray<TPair<FBlueprintDslPinRef, FString>> Baked;
			for (int32 ArgIndex = 0; ArgIndex < AllIns.Num(); ++ArgIndex)
			{
				const FDslForm& Arg = PosArgs[ArgIndex];
				const FBlueprintDslPinInfo& Pin = *AllIns[ArgIndex];
				const bool bLiteral = Arg.Kind == EDslFormKind::Bool || Arg.Kind == EDslFormKind::Int
					|| Arg.Kind == EDslFormKind::Float || Arg.Kind == EDslFormKind::String;
				if (!bLiteral || Pin.Facts.IsWildcard())
				{
					continue;
				}
				Baked.Emplace(Pin.PinId, Pin.Value);
				if (Arg.Kind == EDslFormKind::String)
				{
					FString Path;
					OpSetPinValue(Pin.PinId,
						IsReferencePin(Pin.Facts) && Values::StripRefPrefix(Arg.StringValue, Path)
							? Path : Arg.StringValue);
				}
				else
				{
					OpSetPinValue(Pin.PinId, FormatLiteral(Arg));
				}
				if (bFailed)
				{
					return FBlueprintDslNodeInfo();
				}
			}
			Info = OpNodeInfo(Node);
			if (bFailed)
			{
				return FBlueprintDslNodeInfo();
			}
			AllIns = DataIns(Info);
			if (AllIns.Num() <= Before)
			{
				// A stale saved default may fail validation; preserve the primary arity error.
				for (const TPair<FBlueprintDslPinRef, FString>& Prior : Baked)
				{
					Setup.Ops->SetPinValue(Prior.Key, Prior.Value);
				}
				Info = OpNodeInfo(Node);
				if (bFailed)
				{
					return FBlueprintDslNodeInfo();
				}
				AllIns = DataIns(Info);
				break;
			}
		}
		/** Omit an implicit self pin only when the positional count leaves room for it. A shown
		 *  world context pin takes no position, as where its Blueprint hides it. */
		const bool bTargetLeads = NodeClassIs(Info.NodeClass, *UK2Node_VariableSet::StaticClass());
		auto PositionalPins = [&PosArgs, bTargetLeads](const TArray<const FBlueprintDslPinInfo*>& Ins)
		{
			TArray<const FBlueprintDslPinInfo*> Result = Ins.FilterByPredicate(
				[](const FBlueprintDslPinInfo* Pin) { return !Pin->bWorldContext; });
			// A variable set's pins list the value before the target; its text takes the target first.
			const int32 TargetIndex = bTargetLeads
				? Result.IndexOfByPredicate([](const FBlueprintDslPinInfo* Pin) { return Names::EqualsNoCase(Pin->Name, TEXT("self")); })
				: INDEX_NONE;
			if (TargetIndex > 0)
			{
				const FBlueprintDslPinInfo* Target = Result[TargetIndex];
				Result.RemoveAt(TargetIndex);
				Result.Insert(Target, 0);
			}
			if (!Result.IsEmpty() && Names::EqualsNoCase(Result[0]->Name, TEXT("self"))
				&& PosArgs.Num() < Result.Num())
			{
				Result.RemoveAt(0);
			}
			return Result;
		};
		TArray<const FBlueprintDslPinInfo*> PosIns = PositionalPins(AllIns);
		/** A self-context accessor hides its target pin. If the document supplies that positional
		 * target, expose the pin and recompute the positional inputs. */
		if (PosArgs.Num() > PosIns.Num() && OpExposeAccessorTarget(Node))
		{
			Info = OpNodeInfo(Node);
			if (bFailed)
			{
				return FBlueprintDslNodeInfo();
			}
			AllIns = DataIns(Info);
			PosIns = PositionalPins(AllIns);
		}
		/** Spawn nodes reveal Expose-on-Spawn pins after their class input is set. Wire available
		 * positional arguments and re-read the node until the remaining pins appear. */
		int32 ArgsBound = 0;
		while (PosArgs.Num() > PosIns.Num() && ArgsBound < PosIns.Num())
		{
			const int32 PinsBefore = AllIns.Num();
			const FString BoundName = PosIns[ArgsBound]->Name;
			WireWithPre(PosArgs[ArgsBound], *PosIns[ArgsBound], PrePos[ArgsBound], Bindings, Ctx);
			if (bFailed)
			{
				return FBlueprintDslNodeInfo();
			}
			++ArgsBound;
			Info = OpNodeInfo(Node);
			if (bFailed)
			{
				return FBlueprintDslNodeInfo();
			}
			AllIns = DataIns(Info);
			PosIns = PositionalPins(AllIns);
			// The class input may not be first, so continue while another existing pin can be wired.
			if (AllIns.Num() <= PinsBefore)
			{
				continue;
			}
			/** The engine appends the new pins, so what was just wired keeps its place. If it did
			 *  not, every later argument would land on the wrong pin, silently. */
			if (!PosIns.IsValidIndex(ArgsBound - 1)
				|| !PosIns[ArgsBound - 1]->Name.Equals(BoundName, ESearchCase::CaseSensitive))
			{
				FailSchema(ErrorCodes::ReshapeLostPin, FString::Printf(
					TEXT("%s reordered its pins when \"%s\" was wired, so the remaining arguments cannot be placed."),
					*TypeId, *BoundName), Info);
				return FBlueprintDslNodeInfo();
			}
		}
		if (PosArgs.Num() > PosIns.Num())
		{
			TArray<FString> Names;
			for (const FBlueprintDslPinInfo* Pin : PosIns)
			{
				Names.Add(Pin->Name);
			}
			FailSchema(ErrorCodes::TooManyPositionals, FString::Printf(TEXT("%s received %d positional arg(s) but has %d data input pin(s). Available: %s"),
				*TypeId, PosArgs.Num(), PosIns.Num(), *NameListText(Names)), Info);
			return FBlueprintDslNodeInfo();
		}
		TArray<int32> WireOrder;
		for (int32 ArgIndex = ArgsBound; ArgIndex < PosArgs.Num(); ++ArgIndex)
		{
			WireOrder.Add(ArgIndex);
		}
		/** Resolve what the operand source types imply before the first wire lands, for the nodes
		 *  that take their pin types from that wire and force the rest to match. Only operands
		 *  landing on wildcard pins vote: a half an authored type already decided is no longer
		 *  wildcard, and a macro's typed parameters never were. */
		TArray<FBlueprintDslPinRef> OrderedSources;
		TArray<FBlueprintDslPinRef> KeySources;
		TArray<FBlueprintDslPinRef> ValueSources;
		TArray<const FDslForm*> Literals[2];
		for (const int32 ArgIndex : WireOrder)
		{
			const FBlueprintDslPinRef Source = OperandSourceRef(PosArgs[ArgIndex], PrePos[ArgIndex], Bindings);
			OrderedSources.Add(Source);
			if (PosIns[ArgIndex]->Facts.Category != EBpPinCategory::Wildcard)
			{
				continue;
			}
			const bool bValueHalf = IsMapValuePinName(PosIns[ArgIndex]->Name);
			(bValueHalf ? ValueSources : KeySources).Add(Source);
			Literals[bValueHalf].Add(&PosArgs[ArgIndex]);
		}
		bool bResolved = Setup.Ops->ResolveWildcardTerminal(Node, KeySources, ValueSources).bValue;
		for (const bool bValueHalf : { false, true })
		{
			bResolved |= RetypeFromLiterals(Node, Literals[bValueHalf], bValueHalf);
		}
		if (bResolved)
		{
			// Resolving the terminal type reshapes the node, so its pins are read again.
			Info = OpNodeInfo(Node);
			if (bFailed)
			{
				return FBlueprintDslNodeInfo();
			}
			AllIns = DataIns(Info);
			PosIns = PositionalPins(AllIns);
		}
		const int32 Seed = Setup.Ops->PromotableSeedOperand(Node, OrderedSources);
		if (Seed != INDEX_NONE)
		{
			const int32 SeedArg = WireOrder[Seed];
			WireOrder.RemoveAt(Seed);
			WireOrder.Insert(SeedArg, 0);
		}
		for (const int32 ArgIndex : WireOrder)
		{
			WireWithPre(PosArgs[ArgIndex], *PosIns[ArgIndex], PrePos[ArgIndex], Bindings, Ctx);
			if (bFailed)
			{
				return FBlueprintDslNodeInfo();
			}
		}

		if (!KwArgs.IsEmpty())
		{
			TMap<FDslName, const FBlueprintDslPinInfo*> PinByName;
			// A user-defined struct member answers to its authored name as well as its raw pin name, which older text spells.
			TMap<FDslName, const FBlueprintDslPinInfo*> PinByAlias;
			auto RefreshPinNames = [this, Node, &Info, &PinByName, &PinByAlias]() -> bool
			{
				Info = OpNodeInfo(Node);
				if (bFailed)
				{
					return false;
				}
				PinByName.Reset();
				PinByAlias.Reset();
				for (const FBlueprintDslPinInfo* LivePin : DataIns(Info))
				{
					PinByName.Add(FDslName(LivePin->Name), LivePin);
					if (!LivePin->Alias.IsEmpty())
					{
						PinByAlias.Add(FDslName(LivePin->Alias), LivePin);
					}
				}
				return true;
			};
			auto FindKeywordPin = [&PinByName, &PinByAlias](const FString& Keyword)
			{
				const FBlueprintDslPinInfo* const* Pin = PinByName.Find(FDslName(Keyword));
				return Pin ? Pin : PinByAlias.Find(FDslName(Keyword));
			};
			// Positional wiring may have reshaped the node, as a Format Text's literal format does.
			if (!RefreshPinNames())
			{
				return FBlueprintDslNodeInfo();
			}
			/** A keyword-form unifier resolves its terminal before the first keyword operand wires,
			 *  like the positional path above. Sources vote when they aim at a wildcard pin or one
			 *  still to grow; typed pins keep their type and stay out. */
			TArray<FBlueprintDslPinRef> KwKeySources;
			TArray<FBlueprintDslPinRef> KwValueSources;
			for (const TPair<FString, FDslForm>& Kw : KwArgs)
			{
				const FBlueprintDslPinInfo* const* Target = FindKeywordPin(Kw.Key);
				if (Target && !(*Target)->Facts.IsWildcard())
				{
					continue;
				}
				(IsMapValuePinName(Kw.Key) ? KwValueSources : KwKeySources).Add(
					OperandSourceRef(Kw.Value, PreKw.FindChecked(FDslName(Kw.Key)), Bindings));
			}
			if (Setup.Ops->ResolveWildcardTerminal(Node, KwKeySources, KwValueSources).bValue && !RefreshPinNames())
			{
				return FBlueprintDslNodeInfo();
			}
			/** Keywords naming a live pin apply first, so one that reshapes the node takes effect
			 *  before the rest are looked up: a Format Text's :Format names its argument pins. */
			TArray<const TPair<FString, FDslForm>*> Misses;
			for (const TPair<FString, FDslForm>& Kw : KwArgs)
			{
				const FBlueprintDslPinInfo* const* Pin = FindKeywordPin(Kw.Key);
				if (!Pin)
				{
					Misses.Add(&Kw);
					continue;
				}
				WireWithPre(Kw.Value, **Pin, PreKw.FindChecked(FDslName(Kw.Key)), Bindings, Ctx);
				if (bFailed)
				{
					return FBlueprintDslNodeInfo();
				}
			}
			if (!Misses.IsEmpty())
			{
				// Reconstructing settles pins the applied arguments imply but the node has not built yet.
				Node->Modify();
				Node->ReconstructNode();
				if (!RefreshPinNames())
				{
					return FBlueprintDslNodeInfo();
				}
			}
			for (const TPair<FString, FDslForm>* KwPtr : Misses)
			{
				const TPair<FString, FDslForm>& Kw = *KwPtr;
				const FBlueprintDslPinInfo* const* Pin = FindKeywordPin(Kw.Key);
				// Reveal a hidden struct member, or name a new argument pin where the author chooses its name.
				if (!Pin && (OpSetOptionalPinShown(Node, Kw.Key, /*bShown*/ true) || OpAddNamedArgumentPin(Node, Kw.Key)))
				{
					if (!RefreshPinNames())
					{
						return FBlueprintDslNodeInfo();
					}
					Pin = FindKeywordPin(Kw.Key);
				}
				if (bFailed)
				{
					return FBlueprintDslNodeInfo();
				}
				/** Grow named dynamic pins, such as later Select options, before reporting an unknown
				 *  keyword. The engine's 25-pin limit bounds misses because each growth has a new name. */
				constexpr int32 MaxGrowthSteps = 25;
				for (int32 Step = 0; !Pin && Setup.bWithGrowPin && Step < MaxGrowthSteps; ++Step)
				{
					const int32 Before = PinByName.Num();
					if (!OpGrowNodePin(Node) || bFailed)
					{
						break;
					}
					if (!RefreshPinNames())
					{
						return FBlueprintDslNodeInfo();
					}
					if (PinByName.Num() <= Before)
					{
						break;
					}
					Pin = FindKeywordPin(Kw.Key);
				}
				if (!Pin)
				{
					TArray<FString> InNames;
					for (const TPair<FDslName, const FBlueprintDslPinInfo*>& Pair : PinByName)
					{
						InNames.Add(Pair.Value->KeywordSpelling());
					}
					TArray<FString> OutNames;
					for (const FBlueprintDslPinInfo* OutPin : DataOuts(Info))
					{
						OutNames.Add(OutPin->Name);
					}
					FailSchema(ErrorCodes::UnknownPin, FString::Printf(
						TEXT("Unknown input pin \"%s\" on %s. Input pins: %s. Output pins: %s (use positional bind to capture outputs)"),
						*Kw.Key, *TypeId, *NameListText(InNames), *NameListText(OutNames)), Info);
					return FBlueprintDslNodeInfo();
				}
				WireWithPre(Kw.Value, **Pin, PreKw.FindChecked(FDslName(Kw.Key)), Bindings, Ctx);
				if (bFailed)
				{
					return FBlueprintDslNodeInfo();
				}
			}
		}

		if (!ExecConts.IsEmpty())
		{
			// Continuations receive generated names for every data output.
			FBindings ContBindings = Bindings;
			// Collect dangling continuation ends for the statement after this call.
			TArray<FBlueprintDslPinRef> JoinPending;
			for (const FBlueprintDslPinInfo* Pin : DataOuts(Info))
			{
				const FDslName Key(TEXT("_") + SanitizePinName(Pin->Name, TEXT("out")));
				if (!ContBindings.Contains(Key))
				{
					ContBindings.Add(Key, Pin->PinId);
				}
			}
			if (BindNames)
			{
				// Explicit bind targets map positionally to data outputs.
				const TArray<const FBlueprintDslPinInfo*> Outs = DataOuts(Info);
				for (int32 NameIndex = 0; NameIndex < BindNames->Num() && NameIndex < Outs.Num(); ++NameIndex)
				{
					ContBindings.Add(FDslName((*BindNames)[NameIndex]), Outs[NameIndex]->PinId);
				}
			}
			// Body-created bindings escape; generated continuation bindings remain local.
			TSet<FDslName> PreContKeys;
			for (const TPair<FDslName, FBlueprintDslPinRef>& Pair : ContBindings)
			{
				PreContKeys.Add(Pair.Key);
			}
			for (const TPair<FString, TArray<FDslForm>>& Cont : ExecConts)
			{
				TOptional<FBlueprintDslPinRef> ExecPinId = ExecOut(Info, Cont.Key);
				if (!ExecPinId.IsSet() && Setup.bWithGrowPin)
				{
					ExecPinId = GrowExecOut(Node, Info, Cont.Key);
					if (bFailed)
					{
						return FBlueprintDslNodeInfo();
					}
				}
				if (!ExecPinId.IsSet())
				{
					TArray<FString> Available;
					for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
					{
						if (IsExecPin(Pin))
						{
							Available.Add(Pin.Name);
						}
					}
					FailSchema(ErrorCodes::UnknownExecOutput, FString::Printf(TEXT("Unknown exec output \"%s\" on %s. Available: %s"),
						*Cont.Key, *TypeId, *NameListText(Available)), Info);
					return FBlueprintDslNodeInfo();
				}
				if (!Cont.Value.IsEmpty())
				{
					FLowerCtx ContCtx;
					ContCtx.PendingExec.Add(ExecPinId.GetValue());
					ContCtx.BreakPin = Ctx.BreakPin;
					ContCtx.bInWhile = Ctx.bInWhile;
					ProcessStmts(Cont.Value, ContBindings, ContCtx);
					if (bFailed)
					{
						return FBlueprintDslNodeInfo();
					}
					JoinPending.Append(ContCtx.PendingExec);
				}
				// A bare (:name) continuation leaves its pin unwired.
			}
			for (const TPair<FDslName, FBlueprintDslPinRef>& Pair : ContBindings)
			{
				if (!PreContKeys.Contains(Pair.Key))
				{
					Bindings.Add(Pair.Key, Pair.Value);
				}
			}
			// No dangling continuation means execution terminates at this call.
			Ctx.PendingExec = MoveTemp(JoinPending);
		}

		ApplyMetaArgs(Node, MetaArgs, TypeId, /*bAllowEvent*/ true);
		if (bFailed)
		{
			return FBlueprintDslNodeInfo();
		}
		ApplyStmtNote(Node, StmtNote);
		if (bFailed)
		{
			return FBlueprintDslNodeInfo();
		}

		return Info;
	}

	// Expression evaluation

	TOptional<FBlueprintDslPinRef> FBlueprintDslLower::EvalExpr(const FDslForm& Expr, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote)
	{
		if (bFailed)
		{
			return {};
		}
		// Any remaining comment attachment is in an unsupported expression position.
		WarnDroppedComments(Expr,
			TEXT("is attached inside an expression and was dropped - comments label statement runs and node notes only"));
		switch (Expr.Kind)
		{
		case EDslFormKind::Bool:
		case EDslFormKind::Int:
		case EDslFormKind::Float:
		case EDslFormKind::String:
			return {};
		case EDslFormKind::Symbol:
		{
			/** '_' produces no output, the same as a literal above. A for-each iterable or a
			 *  component-access operand can be an unwired pin with no spelling, and every caller
			 *  here already reads "no output" as "leave it unwired". */
			if (Expr.StringValue.Equals(TEXT("_"), ESearchCase::CaseSensitive))
			{
				return {};
			}
			if (const FBlueprintDslPinRef* PinId = Bindings.Find(FDslName(Expr.StringValue)))
			{
				return *PinId;
			}
			const FString UserVars = BindingKeysRepr(Bindings, /*bSkipUnderscored*/ true);
			TArray<FString> ContVars;
			for (const TPair<FDslName, FBlueprintDslPinRef>& Pair : Bindings)
			{
				if (Pair.Key.Value.StartsWith(TEXT("_"), ESearchCase::CaseSensitive))
				{
					ContVars.Add(Pair.Key.Value);
				}
			}
			FString Message = FString::Printf(TEXT("Undefined variable \"%s\". Available: %s"), *Expr.StringValue,
				*(UserVars.Equals(TEXT("[]"), ESearchCase::CaseSensitive) ? BindingKeysRepr(Bindings, false) : UserVars));
			if (!ContVars.IsEmpty())
			{
				Message += FString::Printf(TEXT(". Continuation outputs in scope: %s"), *NameListText(ContVars));
			}
			Message += MemberSpellingHint(Expr.StringValue, Setup.Graph);
			Fail(ErrorCodes::UnknownReference, EGraphDslErrorKind::BadArgs, Message);
			return {};
		}
		case EDslFormKind::List:
		case EDslFormKind::Array:
		{
			if (Expr.Items.IsEmpty())
			{
				Fail(ErrorCodes::EmptyExpression, EGraphDslErrorKind::BadArgs, TEXT("Empty expression ()"));
				return {};
			}
			if (IsAnchorDeleteForm(Expr))
			{
				if (CheckAnchorDeleteHead(Expr))
				{
					RefuseNestedAnchorDelete(Expr);
				}
				return {};
			}
			if (IsLinksForm(Expr))
			{
				Fail(ErrorCodes::LinksFormInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(links ...) wires several sources into one input pin, so it can only be a call argument, not a value: %s"), *DescribeForm(Expr)));
				return {};
			}
			if (IsPinValueForm(Expr))
			{
				// Value forms require a destination pin and cannot stand alone as expressions.
				Fail(ErrorCodes::ValueFormMisplaced, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("A value form can only be a call argument or a pin default, not an expression: %s"), *DescribeForm(Expr)));
				return {};
			}
			const FDslForm& Head = Expr.Items[0];
			// Quoted heads bypass sugar dispatch and remain ordinary node type ids.
			if (IsSymbolForm(Head) && Head.StringValue.StartsWith(TEXT("."), ESearchCase::CaseSensitive))
			{
				return EvalComponentAccess(Expr, Bindings, Ctx, StmtNote);
			}
			if (IsSymbolNamed(Head, TEXT("select")))
			{
				return EvalSelect(Expr, Bindings, Ctx, StmtNote);
			}
			if (IsSymbolNamed(Head, TEXT("not")))
			{
				return EvalNot(Expr, Bindings, Ctx, StmtNote);
			}
			if (IsSymbolNamed(Head, TEXT("delegate")))
			{
				if (StmtNote)
				{
					// Delegate references create no node that could own the note.
					Diags.Warn(FString::Printf(
						TEXT("note \"; %s\" was dropped - (delegate ...) references an existing event's delegate pin, not a node"),
						**StmtNote));
				}
				return EvalDelegateRef(Expr, Bindings, Ctx);
			}
			if (IsSymbolForm(Head) && GenericTypeIdForOp(Head.StringValue))
			{
				return EvalBinop(Expr, Bindings, Ctx, StmtNote);
			}
			return EvalNodeCall(Expr, Bindings, Ctx, StmtNote, /*bAsValue*/ true);
		}
		}
		return {};
	}

	TOptional<FBlueprintDslPinRef> FBlueprintDslLower::EvalNodeCall(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote, bool bAsValue)
	{
		const FBlueprintDslNodeInfo Info = CreateCallNode(Form, Bindings, Ctx, nullptr, StmtNote, EBpMemberOpKind::CallOrGet, nullptr, bAsValue);
		if (bFailed)
		{
			return {};
		}
		if (const FBlueprintDslPinInfo* Out = ValueOutPin(Info))
		{
			return Out->PinId;
		}
		return {};
	}

	void FBlueprintDslLower::SplitMetaArgs(const FDslForm& Form, FDslForm& OutClean, TMap<FDslName, FDslForm>& OutMeta)
	{
		OutClean = Form;
		OutClean.Items.Reset();
		OutMeta.Reset();
		int32 Index = 0;
		while (Index < Form.Items.Num())
		{
			const FDslForm& Arg = Form.Items[Index];
			if (Arg.IsMetaKeyword() && Index + 1 < Form.Items.Num())
			{
				OutMeta.Add(FDslName(Arg.MetaName()), Form.Items[Index + 1]);
				Index += 2;
			}
			else
			{
				OutClean.Items.Add(Arg);
				++Index;
			}
		}
	}

	bool FBlueprintDslLower::RetypeFromLiterals(UEdGraphNode* Node, const TArray<const FDslForm*>& Forms, bool bValueHalf)
	{
		// A terminal still wildcard takes the type its literals spell when every operand agrees.
		const TCHAR* Spelled = nullptr;
		for (const FDslForm* Form : Forms)
		{
			const TCHAR* FormType = LiteralTerminalType(*Form);
			if (!FormType || (Spelled && FCString::Strcmp(Spelled, FormType) != 0))
			{
				return false;
			}
			Spelled = FormType;
		}
		return Spelled != nullptr && Setup.Ops->RetypeWildcardTerminal(Node, Spelled, bValueHalf).bValue;
	}

	bool FBlueprintDslLower::TakeWiringMeta(TMap<FDslName, FDslForm>& MetaArgs, const FString& TypeId, TOptional<FString>& OutVia,
		TOptional<FString>& OutElementType, TOptional<FString>& OutValueType)
	{
		auto Take = [this, &MetaArgs, &TypeId](const TCHAR* MetaName, TOptional<FString>& OutText)
		{
			Meta::FDslMetaValue Value;
			if (!TakeMeta(MetaArgs, TypeId, MetaName, Value))
			{
				return false;
			}
			if (Value.Keyword)
			{
				OutText = Value.Name;
			}
			return true;
		};
		return Take(TEXT("via"), OutVia) && Take(TEXT("type"), OutElementType) && Take(TEXT("valuetype"), OutValueType);
	}

	bool FBlueprintDslLower::TakeMeta(TMap<FDslName, FDslForm>& MetaArgs, const FString& TypeId, const TCHAR* MetaName,
		Meta::FDslMetaValue& OutValue)
	{
		// Metadata names match without case, so every case variant spells the same keyword.
		TArray<FDslName> Keys;
		for (const TPair<FDslName, FDslForm>& Pair : MetaArgs)
		{
			if (Pair.Key.Value.Equals(MetaName, ESearchCase::IgnoreCase))
			{
				Keys.Add(Pair.Key);
			}
		}
		if (Keys.IsEmpty())
		{
			return true;
		}
		if (Keys.Num() > 1)
		{
			Fail(ErrorCodes::DuplicateKeyword, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("Duplicate metadata :!%s in (%s ...)"), MetaName, *TypeId));
			return false;
		}
		FString Issue;
		const Meta::EDslMetaExtract Outcome = Meta::ExtractPair(
			Keys[0].Value, MetaArgs.FindChecked(Keys[0]), Meta::Keywords(), { MetaName }, OutValue, Issue);
		MetaArgs.Remove(Keys[0]);
		if (Outcome != Meta::EDslMetaExtract::Applied)
		{
			Fail(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, Issue);
			return false;
		}
		return true;
	}

	void FBlueprintDslLower::ApplyMetaArgs(UEdGraphNode* Node, const TMap<FDslName, FDslForm>& MetaArgs, const FString& ContextTypeId, bool bAllowEvent, bool bOwnsNode)
	{
		if (bFailed)
		{
			return;
		}
		/** Semantic metadata fails when unsupported; advisory metadata warns and drops.
		 *  Sugar forms cannot carry :!event because they create no delegate node, and only
		 *  the create-delegate op's availability gates :!event on real calls. */
		const bool bEventCapable = bAllowEvent && Setup.bWithCreateDelegate;
		TOptional<ENodeEnabledState> SpelledState;
		const TArray<FString>& Supported = bEventCapable
			? SupportedMetaKeywords()
			: (bAllowEvent ? CallMetaKeywords() : SugarMetaKeywords());
		for (const TPair<FDslName, FDslForm>& Pair : MetaArgs)
		{
			Meta::FDslMetaValue Value;
			FString Issue;
			switch (Meta::ExtractPair(Pair.Key.Value, Pair.Value, Meta::Keywords(), Supported, Value, Issue))
			{
			case Meta::EDslMetaExtract::Error:
				Fail(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, Issue);
				return;
			case Meta::EDslMetaExtract::Ignored:
				Warnings.Add(FString::Printf(TEXT("(%s ...): %s"), *ContextTypeId, *Issue));
				continue;
			case Meta::EDslMetaExtract::Applied:
				break;
			}
			if (Value.Is(Meta::PinnedToken) && Setup.bWithNotes)
			{
				OpSetNodeNotePinned(Node, Value.bFlag);
			}
			if (Value.Is(Meta::EventToken))
			{
				// Delegate binding requires OutputDelegate wiring first.
				DeferredCreateDelegate.Emplace(Node, Value.Name);
			}
			if (Value.Is(Meta::LabelToken))
			{
				// Call-shaped statements carry their (goto ...) label on the call form.
				RegisterLabel(Node, Value.Name, 0);
			}
			if (Value.Is(Meta::PosToken))
			{
				// The surrounding graph snapshot provides rollback for this direct write.
				Node->NodePosX = Value.Pos.X;
				Node->NodePosY = Value.Pos.Y;
				AuthoredPosPaths.Add(Node->GetPathName());
			}
			if (Value.Is(Meta::EnabledStateToken))
			{
				ENodeEnabledState State = ENodeEnabledState::Enabled;
				if (Meta::ParseEnabledState(Value.Name, State))
				{
					SpelledState = State;
				}
				else
				{
					Fail(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("(%s ...): %s takes Enabled, Disabled, or DevelopmentOnly, got `%s`"),
						*ContextTypeId, Meta::EnabledStateToken, *Value.Name));
					return;
				}
			}
			if (bFailed)
			{
				return; // an operation wrapper failed while applying pinned metadata
			}
		}
		/** A node an edit takes back for a matched statement keeps the state the statement does not spell, and so does the
		 *  collapsed node of a matched statement, which the statement claims by name rather than takes back. */
		const bool bKeepsState = !SpelledState.IsSet() && Setup.StatementClaims != nullptr
			&& (AdoptedNodes.Contains(Node) || (IsCollapsedAnchor(Node) && ActiveClaims != nullptr && ActiveClaims->Contains(Node)));
		if ((bOwnsNode || SpelledState.IsSet()) && !bKeepsState)
		{
			ApplyEnabledState(Node, SpelledState);
		}
	}

	void FBlueprintDslLower::ApplyEnabledState(UEdGraphNode* Node, const TOptional<ENodeEnabledState>& Spelled)
	{
		if (Spelled.IsSet())
		{
			// A user-set state is what stops a node from reading as an editor placeholder.
			if (Node->GetDesiredEnabledState() != Spelled.GetValue() || !Node->HasUserSetTheEnabledState())
			{
				Node->Modify();
				Node->SetEnabledState(Spelled.GetValue(), /*bUserAction*/ true);
			}
		}
		else if (Meta::SpellsEnabledState(*Node))
		{
			Node->Modify();
			Node->SetEnabledState(Meta::DefaultEnabledState(*Node), /*bUserAction*/ false);
		}
	}

	void FBlueprintDslLower::PlanGhostClaim(UEdGraphNode* Entry, const TOptional<ENodeEnabledState>& Spelled)
	{
		FGhostClaim Claim;
		Claim.Entry = Entry;
		Claim.Spelled = Spelled;
		TArray<const UEdGraphNode*> Pending = { Entry };
		while (!Pending.IsEmpty())
		{
			const UEdGraphNode* Node = Pending.Pop();
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				for (const UEdGraphPin* Linked : Pin->LinkedTo)
				{
					UEdGraphNode* Neighbor = Linked->GetOwningNode();
					if (Neighbor != Entry && Neighbor->IsAutomaticallyPlacedGhostNode() && !Claim.Ghosts.Contains(Neighbor))
					{
						Claim.Ghosts.Add(Neighbor);
						Pending.Add(Neighbor);
					}
				}
			}
		}
		GhostClaims.Add(MoveTemp(Claim));
	}

	void FBlueprintDslLower::CommitGhostClaims()
	{
		for (const FGhostClaim& Claim : GhostClaims)
		{
			if (Setup.bWithDeleteNode)
			{
				for (UEdGraphNode* Ghost : Claim.Ghosts)
				{
					// A body form can take a placeholder over, which makes it the author's.
					if (Ghost->IsAutomaticallyPlacedGhostNode() && Setup.Graph->Nodes.Contains(Ghost) && Ghost->CanUserDeleteNode())
					{
						OpDeleteNode(Ghost);
					}
				}
			}
			ApplyEnabledState(Claim.Entry, Claim.Spelled);
			if (Setup.bWithNotes)
			{
				OpSetNodeNote(Claim.Entry, FString());
			}
		}
		GhostClaims.Reset();
	}

	void FBlueprintDslLower::ApplyStmtNote(UEdGraphNode* Node, const FString* StmtNote)
	{
		// Notes apply only after successful node creation.
		if (!bFailed && Node && StmtNote && !StmtNote->IsEmpty() && Setup.bWithNotes)
		{
			OpSetNodeNote(Node, *StmtNote);
		}
	}

	TOptional<FBlueprintDslPinRef> FBlueprintDslLower::EvalBinop(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote)
	{
		FDslForm Clean;
		TMap<FDslName, FDslForm> MetaArgs;
		SplitMetaArgs(Form, Clean, MetaArgs);
		const FString Op = Clean.Items[0].StringValue; // dispatch guaranteed a Symbol head
		if (Op.Equals(TEXT("-"), ESearchCase::CaseSensitive) && Clean.Items.Num() == 2)
		{
			// Unary minus is subtraction from zero, so a literal operand types the node like any other.
			FDslForm Binary = Form;
			Binary.Items.Insert(FDslForm::MakeInt(0), 1);
			return EvalBinop(Binary, Bindings, Ctx, StmtNote);
		}
		// Operands are positional; a keyword names a further input, such as a comparison's tolerance.
		TArray<FDslForm> Operands;
		TArray<TPair<FString, FDslForm>> KwArgs;
		for (int32 Index = 1; Index < Clean.Items.Num(); ++Index)
		{
			const FDslForm& Item = Clean.Items[Index];
			if (!Item.IsKeyword())
			{
				if (!KwArgs.IsEmpty())
				{
					Fail(ErrorCodes::PositionalAfterKeyword, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("Positional arg after keyword arg in (%s ...)"), *Op));
					return {};
				}
				Operands.Add(Item);
			}
			else if (Index + 1 < Clean.Items.Num())
			{
				KwArgs.Emplace(Item.KeywordBody(), Clean.Items[++Index]);
			}
			else
			{
				Fail(ErrorCodes::KeywordMissingValue, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("Keyword :%s has no value in (%s ...)"), *Item.KeywordBody(), *Op));
				return {};
			}
		}
		auto FailArity = [this, &Op, &Operands]()
		{
			Fail(ErrorCodes::SugarArity, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("(%s ...) requires %s 2 arguments, got %d"),
				*Op, Operands.Num() < 2 ? TEXT("at least") : TEXT("exactly"), Operands.Num()));
		};
		if (Operands.Num() < 2 || (Operands.Num() > 2 && IsComparisonOp(Op)))
		{
			FailArity();
			return {};
		}
		TArray<TOptional<FBlueprintDslPinRef>> Pres;
		for (const FDslForm& Operand : Operands)
		{
			Pres.Add(PreEvalArg(Operand, Bindings, Ctx));
		}
		TArray<TOptional<FBlueprintDslPinRef>> KwPres;
		for (const TPair<FString, FDslForm>& Kw : KwArgs)
		{
			KwPres.Add(PreEvalArg(Kw.Value, Bindings, Ctx));
		}
		if (bFailed)
		{
			return {};
		}
		TArray<FBlueprintDslPinRef> Sources;
		TArray<EBpPinCategory> Categories;
		for (int32 Index = 0; Index < Operands.Num(); ++Index)
		{
			Sources.Add(OperandSourceRef(Operands[Index], Pres[Index], Bindings));
			Categories.Add(OperandCategory(Operands[Index],
				IsStaleForm(Operands[Index]) ? StaleSourceRef(Operands[Index]) : Sources[Index]));
		}
		// The promotable == and != refuse String and Text, so those compare through a library call.
		const FString EqualityTypeId = CaseInsensitiveEqualityTypeId(Op, EqualityCategory(Operands, Categories));
		const FString TypeId = EqualityTypeId.IsEmpty() ? BinOpTypeId(Op, Categories) : EqualityTypeId;
		UEdGraphNode* Node = Create(TypeId);
		if (bFailed || !Node)
		{
			return {};
		}
		FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
		TArray<const FBlueprintDslPinInfo*> Ins = DataIns(Info);
		// Operands past the node's two inputs each add one; a node that cannot add inputs refuses them.
		for (int32 Before = -1; Ins.Num() < Operands.Num() && Ins.Num() > Before && OpGrowNodePin(Node); )
		{
			Before = Ins.Num();
			Info = OpNodeInfo(Node);
			Ins = DataIns(Info);
		}
		if (bFailed)
		{
			return {};
		}
		if (Ins.Num() < Operands.Num())
		{
			FailArity();
			return {};
		}
		// A later operand leads when the operation has no overload for the first one's type.
		TArray<int32> WireOrder;
		for (int32 Index = 0; Index < Operands.Num(); ++Index)
		{
			WireOrder.Add(Index);
		}
		if (const int32 Seed = Setup.Ops->PromotableSeedOperand(Node, Sources); Seed != INDEX_NONE)
		{
			WireOrder.RemoveAt(Seed);
			WireOrder.Insert(Seed, 0);
		}
		for (const int32 Index : WireOrder)
		{
			WireWithPre(Operands[Index], *Ins[Index], Pres[Index], Bindings, Ctx);
		}
		// Wiring types the node, which is when a comparison's tolerance input appears.
		Info = OpNodeInfo(Node);
		TArray<const FBlueprintDslPinInfo*> Extras = DataIns(Info);
		Extras.RemoveAt(0, FMath::Min(Operands.Num(), Extras.Num()));
		for (int32 Index = 0; Index < KwArgs.Num() && !bFailed; ++Index)
		{
			const FBlueprintDslPinInfo* const* Pin = Extras.FindByPredicate([&Name = KwArgs[Index].Key](const FBlueprintDslPinInfo* Extra)
			{
				return Extra->Name.Equals(Name, ESearchCase::CaseSensitive);
			});
			if (!Pin)
			{
				TArray<FString> Names;
				for (const FBlueprintDslPinInfo* Extra : Extras)
				{
					Names.Add(Extra->Name);
				}
				Fail(ErrorCodes::UnknownPin, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("Unknown input pin \"%s\" on (%s ...). Inputs past the operands: %s"),
					*KwArgs[Index].Key, *Op, *NameListText(Names)));
				return {};
			}
			WireWithPre(KwArgs[Index].Value, **Pin, KwPres[Index], Bindings, Ctx);
		}
		/** The operator's type comes from its wired operands, then from its Float or Bool literals,
		 *  and only then from where its output goes. The engine picks an overload from the pins it
		 *  can score, but refuses one whose output is wider than the first it found: a literal
		 *  typing its pin ahead of an int link loses to int + int, while one arriving after the
		 *  links enters as a conversion and ties, and ties go to the wider type. A stale operand
		 *  wires only after the output connects, so its operator's literals wait for that wire. */
		if (!Operands.ContainsByPredicate([](const FDslForm& Operand) { return IsStaleForm(Operand); }))
		{
			DrainDeferredLiterals(/*bForce*/ false);
		}
		ApplyMetaArgs(Node, MetaArgs, TypeId, /*bAllowEvent*/ false);
		ApplyStmtNote(Node, StmtNote);
		const TArray<const FBlueprintDslPinInfo*> Outs = DataOuts(Info);
		return Outs.IsEmpty() ? TOptional<FBlueprintDslPinRef>() : Outs[0]->PinId;
	}

	TOptional<FBlueprintDslPinRef> FBlueprintDslLower::EvalComponentAccess(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote)
	{
		FDslForm Clean;
		TMap<FDslName, FDslForm> MetaArgs;
		SplitMetaArgs(Form, Clean, MetaArgs);
		const FString Attr = Clean.Items[0].StringValue.Mid(1); // dispatch required a '.'-Symbol head
		FString TypeId;
		FString PinName;
		if (!ComponentAccessFor(Attr, TypeId, PinName))
		{
			// General '.Name' selects an existing output and creates no node for a note.
			if (StmtNote)
			{
				Fail(ErrorCodes::MalformedComponent, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(.%s ...) selects an output pin, not a node, and takes no note"), *Attr));
				return {};
			}
			return EvalPinSelect(Attr, Clean, MetaArgs, Bindings, Ctx);
		}
		const FDslForm* Operand = Clean.Items.Num() > 1 ? &Clean.Items[1] : nullptr;
		const TOptional<FBlueprintDslPinRef> Src = (Operand && !IsStaleForm(*Operand))
			? EvalExpr(*Operand, Bindings, Ctx)
			: TOptional<FBlueprintDslPinRef>();
		if (bFailed)
		{
			return {};
		}
		UEdGraphNode* Node = Create(TypeId);
		if (bFailed || !Node)
		{
			return {};
		}
		const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
		if (Src.IsSet() || (Operand && IsStaleForm(*Operand)))
		{
			const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(Info);
			if (!Ins.IsEmpty() && Src.IsSet())
			{
				OpConnect(Src.GetValue(), Ins[0]->PinId);
			}
			else if (!Ins.IsEmpty() && Operand)
			{
				// (.x (stale ...)): the break node's input defers like any other stale read.
				RecordStaleWire(*Operand, *Ins[0]);
			}
		}
		ApplyMetaArgs(Node, MetaArgs, TypeId, /*bAllowEvent*/ false);
		ApplyStmtNote(Node, StmtNote);
		const FBlueprintDslPinInfo* Out = PinNamed(Info.OutputPins, PinName);
		return Out ? Out->PinId : TOptional<FBlueprintDslPinRef>();
	}

	TOptional<FBlueprintDslPinRef> FBlueprintDslLower::EvalPinSelect(const FString& Attr, const FDslForm& Clean, const TMap<FDslName, FDslForm>& MetaArgs, FBindings& Bindings, FLowerCtx& Ctx)
	{
		/** General '.Name' selects an exact-case output and creates no node, so only advisory
		 *  metadata has anything to describe: it belongs to the node the operand produced. A read
		 *  stamps the enclosing bind's position there when the selected output is the one it binds. */
		for (const TPair<FDslName, FDslForm>& Pair : MetaArgs)
		{
			const Meta::FDslMetaKeywordDesc* Desc = Meta::FindMetaKeyword(Pair.Key.Value, Meta::Keywords());
			if (!Desc || !Desc->bAdvisory)
			{
				Fail(ErrorCodes::MalformedComponent, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(.%s ...) selects an output pin, not a node, and takes no metadata beyond %s and %s"),
					*Attr, Meta::PosToken, Meta::PinnedToken));
				return {};
			}
		}
		if (Clean.Items.Num() != 2)
		{
			Fail(ErrorCodes::SugarArity, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(.%s ...) requires exactly 1 argument, got %d"), *Attr, Clean.Items.Num() - 1));
			return {};
		}
		const FDslForm& Operand = Clean.Items[1];
		if (Operand.Kind != EDslFormKind::Symbol && !IsExprForm(Operand))
		{
			Fail(ErrorCodes::MalformedComponent, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(.%s ...) expects a call or a bound name, got: %s"), *Attr, *DescribeForm(Operand)));
			return {};
		}
		// Sugar heads produce their own nodes; only a plain call head reaches CreateCallNode.
		auto IsSugarHead = [](const FDslForm& Form)
		{
			const FDslForm& Head = Form.Items[0];
			if (!IsSymbolForm(Head))
			{
				return false;
			}
			return Head.StringValue.StartsWith(TEXT("."), ESearchCase::CaseSensitive)
				|| IsSymbolNamed(Head, TEXT("select"))
				|| IsSymbolNamed(Head, TEXT("not"))
				|| IsSymbolNamed(Head, TEXT("delegate"))
				|| GenericTypeIdForOp(Head.StringValue) != nullptr;
		};
		UEdGraphNode* SrcNode = nullptr;
		if (IsExprForm(Operand) && !Operand.Items.IsEmpty() && !IsSugarHead(Operand))
		{
			/** Create the call directly so a node with no visible data outputs survives until the
			 *  selected optional member is revealed below. */
			const FBlueprintDslNodeInfo Created = CreateCallNode(Operand, Bindings, Ctx,
				/*BindNames*/ nullptr, /*StmtNote*/ nullptr, EBpMemberOpKind::CallOrGet, &Attr);
			if (bFailed)
			{
				return {};
			}
			SrcNode = Created.Node;
		}
		else
		{
			const TOptional<FBlueprintDslPinRef> Src = EvalExpr(Operand, Bindings, Ctx);
			if (bFailed)
			{
				return {};
			}
			SrcNode = Src.IsSet() ? Src.GetValue().Node : nullptr;
		}
		if (!SrcNode)
		{
			Fail(ErrorCodes::MalformedComponent, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(.%s ...): the operand produced no value to select a pin from"), *Attr));
			return {};
		}
		if (!MetaArgs.IsEmpty())
		{
			// The node owning the selected pin is the only one this form has to describe.
			ApplyMetaArgs(SrcNode, MetaArgs, TEXT(".") + Attr, /*bAllowEvent*/ false, /*bOwnsNode*/ false);
			if (bFailed)
			{
				return {};
			}
		}
		const FBlueprintDslNodeInfo NodeInfo = OpNodeInfo(SrcNode);
		if (bFailed)
		{
			return {};
		}
		// A user-defined struct member answers to the authored name its schema advertises, after any exact pin name.
		const FBlueprintDslPinInfo* AliasMatch = nullptr;
		TArray<FString> OutNames;
		for (const FBlueprintDslPinInfo& Pin : NodeInfo.OutputPins)
		{
			if (IsExecPin(Pin))
			{
				continue;
			}
			if (Pin.Name.Equals(Attr, ESearchCase::CaseSensitive))
			{
				return Pin.PinId;
			}
			if (!AliasMatch && Pin.Alias.Equals(Attr, ESearchCase::CaseSensitive))
			{
				AliasMatch = &Pin;
			}
			OutNames.Add(Pin.KeywordSpelling());
		}
		if (AliasMatch)
		{
			return AliasMatch->PinId;
		}
		/** A missing output may be a hidden member. Reveal it only on an inline call, before any
		 *  index-based output bindings could be invalidated by the reshape. */
		const bool bInlineCall = IsExprForm(Operand);
		if (bInlineCall && OpSetOptionalPinShown(SrcNode, Attr, /*bShown*/ true) && !bFailed)
		{
			const FBlueprintDslNodeInfo Revealed = OpNodeInfo(SrcNode);
			if (bFailed)
			{
				return {};
			}
			for (const FBlueprintDslPinInfo& Pin : Revealed.OutputPins)
			{
				if (!IsExecPin(Pin) && Pin.Name.Equals(Attr, ESearchCase::CaseSensitive))
				{
					return Pin.PinId;
				}
			}
		}
		Fail(ErrorCodes::UnsupportedComponent, EGraphDslErrorKind::BadArgs, FString::Printf(
			TEXT("Unsupported component \".%s\": not a component attribute (supported: %s) and %s has no output pin of that name. Output pins: %s"),
			*Attr, *SupportedComponentsRepr(), *NodeInfo.TypeId, *NameListText(OutNames)));
		return {};
	}

	TOptional<FBlueprintDslPinRef> FBlueprintDslLower::EvalSelect(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote)
	{
		/** (select `Type` value :`Case` result ...) spells a Select the way (switch ...) spells its
		 *  node: the head types the index pin, and each keyword names an option by SelectCaseKey.
		 *  An int or byte Select numbers every option from 0, so its case count sizes the node. */
		FDslForm Clean;
		TMap<FDslName, FDslForm> MetaArgs;
		SplitMetaArgs(Form, Clean, MetaArgs);
		FString IndexType;
		if (Clean.Items.Num() < 3 || Clean.Items.Num() % 2 == 0 || !Forms::TryNameText(Clean.Items[1], IndexType))
		{
			Fail(ErrorCodes::SugarArity, EGraphDslErrorKind::BadArgs, TEXT("(select) requires an index type, a value, and :`Case` result pairs: (select `bool` value :`false` a :`true` b)"));
			return {};
		}
		const bool bBoolIndex = IndexType.Equals(TEXT("bool"), ESearchCase::CaseSensitive);
		const bool bNumbered = IndexType.Equals(TEXT("int"), ESearchCase::CaseSensitive) || IndexType.Equals(TEXT("byte"), ESearchCase::CaseSensitive);
		const int32 CaseCount = (Clean.Items.Num() - 3) / 2;
		// A Select has at least two options, and a numbered one lists every option.
		if (bNumbered && CaseCount < 2)
		{
			Fail(ErrorCodes::MalformedCase, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(select `%s`) lists every option and a Select has at least two: :`0` a :`1` b"), *IndexType));
			return {};
		}
		TArray<TPair<FString, const FDslForm*>> Cases;
		for (int32 Index = 3; Index < Clean.Items.Num(); Index += 2)
		{
			const FDslForm& KeyForm = Clean.Items[Index];
			const FString Key = IsSymbolForm(KeyForm) && KeyForm.IsKeyword() ? KeyForm.KeywordBody() : FString();
			int32 Number = 0;
			const bool bInRange = FDefaultValueHelper::ParseInt(Key, Number) && Number >= 0 && Number < CaseCount;
			const bool bDuplicate = Cases.ContainsByPredicate([&Key](const TPair<FString, const FDslForm*>& Seen)
			{
				return Names::EqualsNoCase(Seen.Key, Key);
			});
			if (Key.IsEmpty() || bDuplicate || (bNumbered && !bInRange))
			{
				Fail(ErrorCodes::MalformedCase, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(select `%s`) cases are :`Case` result pairs naming each option once%s, got: %s"),
					*IndexType, bNumbered ? TEXT(", numbered from 0 with no gaps") : TEXT(""), *DescribeForm(KeyForm)));
				return {};
			}
			Cases.Emplace(Key, &Clean.Items[Index + 1]);
		}
		// Operands lower before the node exists, so their nodes never sit inside its pin refs.
		const FDslForm& ValueExpr = Clean.Items[2];
		const TOptional<FBlueprintDslPinRef> ValuePre = PreEvalArg(ValueExpr, Bindings, Ctx);
		TArray<const FDslForm*> CaseForms;
		TArray<TOptional<FBlueprintDslPinRef>> CasePre;
		for (const TPair<FString, const FDslForm*>& Case : Cases)
		{
			CaseForms.Add(Case.Value);
			CasePre.Add(PreEvalArg(*Case.Value, Bindings, Ctx));
		}
		if (bFailed)
		{
			return {};
		}
		// A matched statement keeps its Select, reset to a fresh one's two options.
		UEdGraphNode* Node = TakeStatementClaim(IndexType, EBpMemberOpKind::SelectOnType);
		if (bFailed)
		{
			return {};
		}
		if (!Node)
		{
			// The head's index type is the node's identity, so a type the library cannot index by is an unresolved head.
			const FBlueprintDslNodeResult Created = Setup.Ops->CreateMemberNode(Setup.Graph, IndexType, EBpMemberOpKind::SelectOnType, FIntPoint(0, 0));
			if (!Created.bSuccess)
			{
				Fail(ErrorCodes::UnresolvedNodeType, EGraphDslErrorKind::BadArgs, Created.Error);
				return {};
			}
			Node = Created.Node;
			RunCreatedNodes.Add(Node);
		}
		// A fresh Select carries two options; a numbered head grows it to the cases named.
		for (int32 Have = 2; bNumbered && Have < CaseCount && !bFailed; ++Have)
		{
			OpGrowNodePin(Node);
		}
		/** The options share one type: :!type names it, wired sources vote for it, and agreeing
		 *  literals spell it, exactly as for a Make container. */
		TOptional<FString> Via;
		TOptional<FString> ValueType;
		TOptional<FString> ValueHalf;
		if (!TakeWiringMeta(MetaArgs, TEXT("select"), Via, ValueType, ValueHalf))
		{
			return {};
		}
		if (Via.IsSet() || ValueHalf.IsSet()
			|| (ValueType.IsSet() && !Setup.Ops->RetypeWildcardTerminal(Node, *ValueType, /*bValueHalf*/ false).bValue))
		{
			Fail(ErrorCodes::TypeMetaNotApplicable, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(select) takes only :!type naming its option type, got %s"),
				ValueType.IsSet() ? **ValueType : Via.IsSet() ? TEXT(":!via") : TEXT(":!valuetype")));
			return {};
		}
		TArray<FBlueprintDslPinRef> OptionSources;
		for (int32 CaseIndex = 0; CaseIndex < Cases.Num(); ++CaseIndex)
		{
			OptionSources.Add(OperandSourceRef(*Cases[CaseIndex].Value, CasePre[CaseIndex], Bindings));
		}
		Setup.Ops->ResolveWildcardTerminal(Node, OptionSources, {});
		if (!ValueType.IsSet())
		{
			RetypeFromLiterals(Node, CaseForms, /*bValueHalf*/ false);
		}
		const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
		TArray<const FBlueprintDslPinInfo*> Options;
		if (const FBlueprintDslPinInfo* IndexPin = SplitSelectPins(DataIns(Info), Options))
		{
			WireWithPre(ValueExpr, *IndexPin, ValuePre, Bindings, Ctx);
		}
		TArray<FString> Keys;
		for (int32 OptionIndex = 0; OptionIndex < Options.Num(); ++OptionIndex)
		{
			Keys.Add(SelectCaseKey(Options[OptionIndex]->Name, OptionIndex, bBoolIndex));
		}
		for (int32 CaseIndex = 0; CaseIndex < Cases.Num() && !bFailed; ++CaseIndex)
		{
			const int32 OptionIndex = Keys.IndexOfByPredicate([&Cases, CaseIndex](const FString& Key)
			{
				return Names::EqualsNoCase(Key, Cases[CaseIndex].Key);
			});
			if (OptionIndex == INDEX_NONE)
			{
				Fail(ErrorCodes::MalformedCase, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(select `%s`) has no option \"%s\"; its options are [%s]"), *IndexType, *Cases[CaseIndex].Key, *FString::Join(Keys, TEXT(", "))));
				return {};
			}
			WireWithPre(*Cases[CaseIndex].Value, *Options[OptionIndex], CasePre[CaseIndex], Bindings, Ctx);
		}
		ApplyMetaArgs(Node, MetaArgs, TEXT("select"), /*bAllowEvent*/ false);
		ApplyStmtNote(Node, StmtNote);
		const TArray<const FBlueprintDslPinInfo*> Outs = DataOuts(Info);
		return Outs.IsEmpty() ? TOptional<FBlueprintDslPinRef>() : Outs[0]->PinId;
	}

	TOptional<FBlueprintDslPinRef> FBlueprintDslLower::EvalNot(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote)
	{
		FDslForm Clean;
		TMap<FDslName, FDslForm> MetaArgs;
		SplitMetaArgs(Form, Clean, MetaArgs);
		if (Clean.Items.Num() != 2)
		{
			Fail(ErrorCodes::SugarArity, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("(not ...) requires exactly 1 argument, got %d"), Clean.Items.Num() - 1));
			return {};
		}
		const FDslForm& Operand = Clean.Items[1];
		const TOptional<FBlueprintDslPinRef> Pre = PreEvalArg(Operand, Bindings, Ctx);
		const FString NotType = NotBooleanType();
		UEdGraphNode* Node = Create(NotType);
		if (bFailed || !Node)
		{
			return {};
		}
		const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
		const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(Info);
		if (!Ins.IsEmpty())
		{
			WireWithPre(Operand, *Ins[0], Pre, Bindings, Ctx);
		}
		ApplyMetaArgs(Node, MetaArgs, *NotType, /*bAllowEvent*/ false);
		ApplyStmtNote(Node, StmtNote);
		const TArray<const FBlueprintDslPinInfo*> Outs = DataOuts(Info);
		return Outs.IsEmpty() ? TOptional<FBlueprintDslPinRef>() : Outs[0]->PinId;
	}

	TOptional<FBlueprintDslPinRef> FBlueprintDslLower::EvalDelegateRef(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx)
	{
		/** Delegate references target a live OutputDelegate in this graph. All entries exist
		 *  before bodies lower, so forward references resolve. */
		FDslForm Clean;
		TMap<FDslName, FDslForm> MetaArgs;
		SplitMetaArgs(Form, Clean, MetaArgs);
		if (!MetaArgs.IsEmpty())
		{
			// Report metadata explicitly instead of misclassifying it as excess arguments.
			Fail(ErrorCodes::MalformedDelegate, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(delegate ...) takes no metadata - it references an existing event's delegate pin, not a node: %s"),
				*DescribeForm(Form)));
			return {};
		}
		FString Label;
		if (Clean.Items.Num() != 2 || !Forms::TryNameText(Clean.Items[1], Label))
		{
			Fail(ErrorCodes::MalformedDelegate, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(delegate ...) expects exactly one event name, got: %s"), *DescribeForm(Form)));
			return {};
		}
		UEdGraphNode* EntryNode = FindEntryNode(Label);
		if (bFailed)
		{
			return {};
		}
		if (!EntryNode)
		{
			Fail(ErrorCodes::UnknownDelegateEvent, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(delegate %s): no event or function named \"%s\" in this graph (a delegate reference cannot cross graphs)"),
				*Label, *Label));
			return {};
		}
		const FBlueprintDslNodeInfo Info = OpNodeInfo(EntryNode);
		if (bFailed)
		{
			return {};
		}
		for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
		{
			if (Pin.Name.Equals(OutputDelegatePin, ESearchCase::CaseSensitive))
			{
				return Pin.PinId;
			}
		}
		Fail(ErrorCodes::NoDelegateOutput, EGraphDslErrorKind::BadArgs, FString::Printf(
			TEXT("(delegate %s): \"%s\" has no delegate output (only event entries provide one)"),
			*Label, *Label));
		return {};
	}
}
