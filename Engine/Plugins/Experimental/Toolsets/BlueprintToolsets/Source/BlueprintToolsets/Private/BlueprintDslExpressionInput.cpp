// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslGraphExpression.h"

#include "BlueprintDslDomainInternal.h"
#include "BlueprintDslErrorCodes.h"
#include "BlueprintDslLower.h"
#include "BlueprintDslOps.h"
#include "BlueprintDslRaise.h"
#include "BlueprintDslShared.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "K2Node.h"
#include "K2Node_CreateDelegate.h"
#include "K2Node_Knot.h"
#include "K2Node_Self.h"

namespace UE::GraphDsl::BlueprintDsl
{
	namespace
	{
		const FBlueprintDslPinInfo* FindInputPin(const FBlueprintDslNodeInfo& Info, const FString& Name)
		{
			return Info.InputPins.FindByPredicate([&Name](const FBlueprintDslPinInfo& Pin)
			{
				return Pin.Name.Equals(Name, ESearchCase::CaseSensitive);
			});
		}

		bool HasExecPin(const FBlueprintDslNodeInfo& Info)
		{
			return Info.InputPins.ContainsByPredicate([](const FBlueprintDslPinInfo& Pin) { return IsExecPin(Pin); })
				|| Info.OutputPins.ContainsByPredicate([](const FBlueprintDslPinInfo& Pin) { return IsExecPin(Pin); });
		}

		FString InputPinNames(const FBlueprintDslNodeInfo& Info)
		{
			TArray<FString> Names;
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				Names.Add(Pin.Name);
			}
			return Names.IsEmpty() ? FString(TEXT("none")) : FString::Join(Names, TEXT(", "));
		}

		// The refusal that applies to an expression input pin before any of its graph is read or written, or an empty error.
		FGraphDslError InputRefusal(const UEdGraphNode& InputNode, const UEdGraph* Graph, const FBlueprintDslNodeInfo& Info, const FString& PinName)
		{
			if (InputNode.GetGraph() != Graph)
			{
				return FGraphDslError::Make(ErrorCodes::ExpressionInputNotInGraph, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("\"%s\" is not a node of graph \"%s\"."), *InputNode.GetName(), Graph ? *Graph->GetName() : TEXT("None")));
			}
			if (HasExecPin(Info))
			{
				return FGraphDslError::Make(ErrorCodes::ExpressionInputHasExecPins, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("\"%s\" has execution pins, so it is not the end of a pure expression."), *InputNode.GetName()));
			}
			if (!FindInputPin(Info, PinName))
			{
				return FGraphDslError::Make(ErrorCodes::ExpressionInputPinMissing, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("\"%s\" has no input pin \"%s\". Its inputs are: %s."), *InputNode.GetName(), *PinName, *InputPinNames(Info)));
			}
			return FGraphDslError();
		}

		// The index of the output pin that a parameter names in Info, or INDEX_NONE with the refusal in OutError. A null Info has no pins.
		int32 FindParameterOutput(const FBlueprintDslNodeInfo* Info, const FBlueprintDslExpressionParameter& Parameter, FGraphDslError& OutError)
		{
			// A read through a reroute resolves to the node behind it, so a name given to the reroute would never match.
			if (Parameter.Node != nullptr && Parameter.Node->IsA<UK2Node_Knot>())
			{
				OutError = FGraphDslError::Make(ErrorCodes::ExpressionInputBadParameter, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("The parameter \"%s\" names a reroute. Name an output of the node behind it."), *Parameter.Name));
				return INDEX_NONE;
			}
			const int32 OutputIndex = Info != nullptr ? Info->OutputPins.IndexOfByPredicate([&Parameter](const FBlueprintDslPinInfo& Pin)
			{
				return Pin.Name.Equals(Parameter.PinName, ESearchCase::CaseSensitive);
			}) : INDEX_NONE;
			if (OutputIndex == INDEX_NONE)
			{
				OutError = FGraphDslError::Make(ErrorCodes::ExpressionInputPinMissing, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("\"%s\" has no output pin \"%s\"."), Parameter.Node != nullptr ? *Parameter.Node->GetName() : TEXT("None"), *Parameter.PinName));
			}
			return OutputIndex;
		}

		// The refusal for parameter names the text could not tell apart, or that it reads as something else, or an empty error.
		FGraphDslError ParameterNameRefusal(const TArray<FBlueprintDslExpressionParameter>& Parameters)
		{
			TSet<FDslName> Names;
			for (const FBlueprintDslExpressionParameter& Parameter : Parameters)
			{
				// The text reads these names as something else: a placeholder, this object, a literal, or a keyword, so a parameter of one would not wire.
				if (Parameter.Name.IsEmpty() || Parameter.Name.StartsWith(TEXT(":")) || Parameter.Name == TEXT("_") || Parameter.Name == TEXT("self")
					|| Parameter.Name == TEXT("null") || Parameter.Name == TEXT("true") || Parameter.Name == TEXT("false"))
				{
					return FGraphDslError::Make(ErrorCodes::ExpressionInputBadParameter, EGraphDslErrorKind::BadArgs,
						TEXT("A parameter name must not be empty, start with a colon, or be _, self, null, true or false."));
				}
				bool bAlreadyNamed = false;
				Names.Add(FDslName(Parameter.Name), &bAlreadyNamed);
				if (bAlreadyNamed)
				{
					return FGraphDslError::Make(ErrorCodes::ExpressionInputDuplicate, EGraphDslErrorKind::BadArgs,
						FString::Printf(TEXT("The parameter name \"%s\" is used more than once."), *Parameter.Name));
				}
			}
			return FGraphDslError();
		}

		bool HoldsHead(const FDslForm& Form, const TCHAR* Head)
		{
			if (Form.Kind == EDslFormKind::List && !Form.Items.IsEmpty() && Form.Items[0].Kind == EDslFormKind::Symbol
				&& Form.Items[0].StringValue.Equals(Head, ESearchCase::CaseSensitive))
			{
				return true;
			}
			for (const FDslForm& Item : Form.Items)
			{
				if (HoldsHead(Item, Head))
				{
					return true;
				}
			}
			return false;
		}
	}

	// How many times each pure output is read by the expressions that feed Pins, and by the pins themselves.
	// It is what the Blueprint dialect counts for an entry's statements (CountPureReads), restricted to the chosen pins.
	// The other inputs of the same node add nothing.
	TMap<FBlueprintDslRaise::FOutKey, int32> FBlueprintDslRaise::CountExpressionInputReads(const TArray<const FBlueprintDslPinInfo*>& Pins, const FBindings& Named)
	{
		TSet<FOutKey> Closure;
		for (const FBlueprintDslPinInfo* Pin : Pins)
		{
			WalkPureInputsOf(*Pin, Closure, nullptr, &Named);
		}
		TSet<FNodeKey> Consumers;
		for (const FOutKey& Key : Closure)
		{
			Consumers.Add(Key.Key);
		}
		TMap<FOutKey, int32> Counts = CountPureReads(Consumers);
		for (const FBlueprintDslPinInfo* Pin : Pins)
		{
			const FBlueprintDslDataSource* Source = Pin->ConnectedPins.IsEmpty() ? nullptr : Snapshot.DataSourceFor(*Pin);
			if (!Source || Source->Kind != FBlueprintDslDataSource::EKind::Producer)
			{
				continue;
			}
			const FBlueprintDslSnapNode& Record = SnapFor(Source->Node);
			const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(Record.Info);
			const bool bReadsAsAtom = NodeIsFixedKind(Record.Info, *UK2Node_Self::StaticClass())
				|| (IsMakeLiteralType(Record.Info.TypeId) && !Ins.IsEmpty() && Ins[0]->ConnectedPins.IsEmpty());
			if (!Record.bHasExecIn && !Record.bHasExecOut && !bReadsAsAtom)
			{
				++Counts.FindOrAdd(FOutKey(Source->Node, Source->OutputIdx), 0);
			}
		}
		return Counts;
	}

	bool FBlueprintDslRaise::RaiseExpressionInputs(TArray<FBlueprintDslExpressionInput>& Inputs, TArray<FDslForm>& OutBinds,
		FGraphDslError& OutError, const TArray<FBlueprintDslExpressionParameter>& Parameters)
	{
		// Every input starts with no result, so a refusal at any point leaves none.
		for (FBlueprintDslExpressionInput& Input : Inputs)
		{
			Input.bSpelled = false;
			Input.Expression = FDslForm();
			Input.Error = FGraphDslError();
		}
		OutBinds.Reset();
		ResetRunState();
		CurrentEntryLabel = TEXT("expression-input");

		Snapshot.Build(*Setup.Ops, Setup.Graph, Setup.bWithCommentBoxes,
			[this](FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message) { Fail(ErrorCode, Kind, Message); });
		if (bFailed && CollectRunError(OutError))
		{
			return false;
		}

		// The pins have to be the snapshot's own: its data sources are keyed by the pin's address.
		TArray<const FBlueprintDslPinInfo*> Pins;
		for (const FBlueprintDslExpressionInput& Input : Inputs)
		{
			if (Input.Node == nullptr)
			{
				OutError = FGraphDslError::Make(ErrorCodes::ExpressionInputNotInGraph, EGraphDslErrorKind::BadArgs, TEXT("An expression input names no node."));
				return false;
			}
			const FBlueprintDslNodeInfo& Info = InfoFor(Input.Node);
			const FGraphDslError Refusal = InputRefusal(*Input.Node, Setup.Graph, Info, Input.PinName);
			if (!Refusal.Items.IsEmpty())
			{
				OutError = Refusal;
				return false;
			}
			Pins.Add(FindInputPin(Info, Input.PinName));
		}

		const FGraphDslError NameRefusal = ParameterNameRefusal(Parameters);
		if (!NameRefusal.Items.IsEmpty())
		{
			OutError = NameRefusal;
			return false;
		}

		// An output the caller names reads as that name, as an entry's parameters do.
		FBindings ParameterBindings;
		for (const FBlueprintDslExpressionParameter& Parameter : Parameters)
		{
			if (Parameter.Node != nullptr && Parameter.Node->GetGraph() != Setup.Graph)
			{
				OutError = FGraphDslError::Make(ErrorCodes::ExpressionInputNotInGraph, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("The parameter \"%s\" names a node of another graph."), *Parameter.Name));
				return false;
			}
			const FBlueprintDslNodeInfo* ParameterInfo = Parameter.Node != nullptr ? &InfoFor(Parameter.Node) : nullptr;
			const int32 OutputIndex = FindParameterOutput(ParameterInfo, Parameter, OutError);
			if (OutputIndex == INDEX_NONE)
			{
				return false;
			}
			// A parameter names an output of the caller's own node, never a reroute.
			ParameterBindings.Add(FOutKey(Parameter.Node, OutputIndex), Parameter.Name);
		}

		// Spells the inputs in Which together: the shared binds, then one expression each.
		// It is false with Error set when any of them cannot be spelled.
		const auto Attempt = [this, &Pins, &Parameters, &ParameterBindings](const TArray<int32>& Which, TArray<FDslForm>& OutAttemptBinds,
			TArray<FDslForm>& OutExpressions, FGraphDslError& Error)
		{
			ResetRunState();
			CurrentEntryLabel = TEXT("expression-input");
			// A generated name never takes a name that the caller gave to an output.
			for (const FBlueprintDslExpressionParameter& Parameter : Parameters)
			{
				AllocatedTmpNames.Add(FDslName(Parameter.Name));
			}
			OutAttemptBinds.Reset();
			OutExpressions.Reset();

			TArray<const FBlueprintDslPinInfo*> Chosen;
			for (const int32 Index : Which)
			{
				Chosen.Add(Pins[Index]);
			}
			FBindings Bindings = ParameterBindings;

			// A Create Delegate node needs its function in the text, and lowering has no place for one in an expression, so a tree that holds one is refused.
			TSet<FOutKey> Reached;
			for (const FBlueprintDslPinInfo* Pin : Chosen)
			{
				WalkPureInputsOf(*Pin, Reached, nullptr, &ParameterBindings);
			}
			for (const FOutKey& Key : Reached)
			{
				if (Key.Key->IsA<UK2Node_CreateDelegate>())
				{
					Fail(ErrorCodes::ExpressionInputImpure, EGraphDslErrorKind::BadArgs,
						FString::Printf(TEXT("\"%s\" is a create-delegate node, which an expression input cannot spell."), *Key.Key->GetName()));
					break;
				}
			}
			if (bFailed && CollectRunError(Error))
			{
				return false;
			}

			// Shared pure sub-expressions bind first, in dependency order, as the Blueprint dialect does before an entry's statements.
			TSet<FOutKey> GroupedKeys;
			TSet<FOutKey> SingleKeys;
			PlanPureHoists(CountExpressionInputReads(Chosen, ParameterBindings), GroupedKeys, SingleKeys);
			// The outputs the caller names already have their names, so none of them is bound again as a shared sub-expression.
			for (TSet<FOutKey>* Keys : { &GroupedKeys, &SingleKeys })
			{
				for (TSet<FOutKey>::TIterator It(*Keys); It; ++It)
				{
					if (ParameterBindings.Contains(*It))
					{
						It.RemoveCurrent();
					}
				}
			}
			TSet<FNodeKey> EmittedGroups;
			for (const FOutKey& Key : TopoSortHoisted(GroupedKeys.Union(SingleKeys), &ParameterBindings))
			{
				// A hoist builds the call of its node, so a name the caller gave to an output of that node waits until the hoist is done.
				for (const TPair<FOutKey, FString>& Named : ParameterBindings)
				{
					if (Named.Key.Key == Key.Key)
					{
						Bindings.Remove(Named.Key);
					}
				}
				if (GroupedKeys.Contains(Key))
				{
					if (!EmittedGroups.Contains(Key.Key))
					{
						EmittedGroups.Add(Key.Key);
						OutAttemptBinds.Append(EmitGroupedHoist(Key.Key, GroupedKeys, Bindings));
					}
				}
				else
				{
					FDslForm Bind;
					if (EmitSingleHoist(Key, Bindings, Bind))
					{
						OutAttemptBinds.Add(MoveTemp(Bind));
					}
				}
				// A grouped hoist names every output of its node, so the names the caller gave come back after it.
				for (const TPair<FOutKey, FString>& Named : ParameterBindings)
				{
					Bindings.Add(Named.Key, Named.Value);
				}
			}
			TArray<FDslForm> All = MoveTemp(OutAttemptBinds);
			const int32 NumBinds = All.Num();
			for (const int32 Index : Which)
			{
				// A pin driven by a property binding reads as unconnected here, so only the default of the pin is spelled.
				FDslForm Expr = EmitExpr(*Pins[Index], Bindings, nullptr);
				// A pin that the compiler converts into is spelled inside that conversion, as an operator's operand is.
				All.Add(Pins[Index]->ImplicitConversion.IsEmpty() ? MoveTemp(Expr)
					: FDslForm::MakeList({ GraphName(Pins[Index]->ImplicitConversion), MoveTemp(Expr) }));
			}

			// A read of an output the text never binds resolves once every form has printed, and is refused if it cannot.
			ResolveStaleFixups(All);
			RemoveMetaKeywordPairs(All, Meta::PosToken);
			for (int32 Index = NumBinds; Index < All.Num(); ++Index)
			{
				OutExpressions.Add(All[Index]);
			}
			All.SetNum(NumBinds);
			OutAttemptBinds = MoveTemp(All);
			return !CollectRunError(Error);
		};

		TArray<int32> Every;
		for (int32 Index = 0; Index < Inputs.Num(); ++Index)
		{
			Every.Add(Index);
		}
		const auto Accept = [&Inputs](const TArray<int32>& Which, const TArray<FDslForm>& Expressions)
		{
			for (int32 Slot = 0; Slot < Which.Num(); ++Slot)
			{
				Inputs[Which[Slot]].Expression = Expressions[Slot];
				Inputs[Which[Slot]].bHasExpression = true;
				Inputs[Which[Slot]].bSpelled = true;
			}
		};

		TArray<FDslForm> Binds;
		TArray<FDslForm> Expressions;
		FGraphDslError Error;
		if (Attempt(Every, Binds, Expressions, Error))
		{
			Accept(Every, Expressions);
			OutBinds = MoveTemp(Binds);
			return true;
		}

		// One input that cannot be spelled fails the whole attempt.
		// Raising each alone finds which ones, and the rest are spelled together.
		TArray<int32> Spellable;
		bool bHaveFirstError = false;
		for (const int32 Index : Every)
		{
			TArray<FDslForm> AloneBinds;
			TArray<FDslForm> AloneExpressions;
			FGraphDslError AloneError;
			if (Attempt(TArray<int32>{ Index }, AloneBinds, AloneExpressions, AloneError))
			{
				Spellable.Add(Index);
			}
			else
			{
				Inputs[Index].Error = AloneError;
				if (!bHaveFirstError)
				{
					OutError = AloneError;
					bHaveFirstError = true;
				}
			}
		}
		if (!bHaveFirstError)
		{
			// Every input spells alone but not together.
			OutError = Error;
		}
		if (!Spellable.IsEmpty())
		{
			FGraphDslError TogetherError;
			if (Attempt(Spellable, Binds, Expressions, TogetherError))
			{
				Accept(Spellable, Expressions);
				OutBinds = MoveTemp(Binds);
			}
			else
			{
				for (const int32 Index : Spellable)
				{
					Inputs[Index].Error = TogetherError;
				}
			}
		}
		return false;
	}

	TSet<UEdGraphNode*> FBlueprintDslLower::DataTreeBehind(const TArray<FBlueprintDslPinRef>& Sources, const TSet<UEdGraphNode*>& Existing)
	{
		TSet<UEdGraphNode*> Reached;
		TArray<UEdGraphNode*> Queue;
		for (const FBlueprintDslPinRef& Source : Sources)
		{
			Queue.Add(Source.Node);
		}
		while (!Queue.IsEmpty() && !bFailed)
		{
			UEdGraphNode* Node = Queue.Pop();
			if (!Node || Reached.Contains(Node))
			{
				continue;
			}
			// An older node that is not a pure K2 node is left where it is, so a replaced node of another kind stays in the graph.
			if (Existing.Contains(Node))
			{
				const UK2Node* K2Node = Cast<UK2Node>(Node);
				if (K2Node == nullptr || !K2Node->IsNodePure())
				{
					continue;
				}
			}
			const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
			if (bFailed || HasExecPin(Info))
			{
				continue;
			}
			Reached.Add(Node);
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				for (const FBlueprintDslPinRef& Connected : Pin.ConnectedPins)
				{
					Queue.Add(Connected.Node);
				}
			}
		}
		return Reached;
	}

	void FBlueprintDslLower::PlaceLeftOf(UEdGraphNode& InputNode, const TArray<FBlueprintDslPinRef>& Sources, const TSet<UEdGraphNode*>& Placed,
		const TSet<UEdGraphNode*>& Tree, int32& InOutUsedHeight)
	{
		constexpr int32 FallbackWidth = 280;
		constexpr int32 ColumnGap = 60;
		constexpr int32 InputGap = 80;
		constexpr int32 RowGap = 30;
		constexpr int32 NodeHeaderHeight = 60;
		constexpr int32 PinRowHeight = 26;

		TMap<UEdGraphNode*, int32> Depth;
		TArray<TPair<UEdGraphNode*, int32>> Queue;
		for (const FBlueprintDslPinRef& Source : Sources)
		{
			Queue.Add({ Source.Node, 0 });
		}
		while (!Queue.IsEmpty() && !bFailed)
		{
			const TPair<UEdGraphNode*, int32> Item = Queue.Pop();
			// A path in an acyclic tree is shorter than the tree. A longer one is a data cycle, which K2 does not refuse.
			if (!Tree.Contains(Item.Key) || Item.Value >= Tree.Num())
			{
				continue;
			}
			int32& Known = Depth.FindOrAdd(Item.Key, -1);
			if (Known >= Item.Value)
			{
				continue;
			}
			Known = Item.Value;
			const FBlueprintDslNodeInfo Info = OpNodeInfo(Item.Key);
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				for (const FBlueprintDslPinRef& Connected : Pin.ConnectedPins)
				{
					Queue.Add({ Connected.Node, Item.Value + 1 });
				}
			}
		}

		TArray<TArray<UEdGraphNode*>> Columns;
		for (const TPair<UEdGraphNode*, int32>& Entry : Depth)
		{
			if (Entry.Value >= 0 && Placed.Contains(Entry.Key))
			{
				Columns.SetNum(FMath::Max(Columns.Num(), Entry.Value + 1));
				Columns[Entry.Value].Add(Entry.Key);
			}
		}
		const auto WidthOf = [](const UEdGraphNode* Node) { return Node->NodeWidth > 0 ? Node->NodeWidth : FallbackWidth; };
		const auto HeightOf = [](const UEdGraphNode* Node)
		{
			if (Node->NodeHeight > 0)
			{
				return Node->NodeHeight;
			}
			int32 Inputs = 0;
			int32 Outputs = 0;
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (!Pin->bHidden)
				{
					++(Pin->Direction == EGPD_Input ? Inputs : Outputs);
				}
			}
			return NodeHeaderHeight + PinRowHeight * FMath::Max(Inputs, Outputs);
		};

		const int32 StartHeight = InOutUsedHeight;
		int32 Right = InputNode.NodePosX - InputGap;
		for (TArray<UEdGraphNode*>& Column : Columns)
		{
			Column.Sort([](const UEdGraphNode& A, const UEdGraphNode& B) { return A.GetName() < B.GetName(); });
			int32 ColumnWidth = 0;
			for (const UEdGraphNode* Node : Column)
			{
				ColumnWidth = FMath::Max(ColumnWidth, WidthOf(Node));
			}
			int32 Y = InputNode.NodePosY + StartHeight;
			for (UEdGraphNode* Node : Column)
			{
				Node->Modify();
				Node->NodePosX = Right - ColumnWidth;
				Node->NodePosY = Y;
				Y += HeightOf(Node) + RowGap;
				InOutUsedHeight = FMath::Max(InOutUsedHeight, Y - InputNode.NodePosY);
			}
			Right -= ColumnWidth + ColumnGap;
		}
	}

	bool FBlueprintDslLower::LowerExpressionInputs(const TArray<FBlueprintDslExpressionInput>& ExpressionInputs, const TArray<FDslForm>& Binds,
		TArray<FString>& OutWarnings, FGraphDslError& OutError, const TArray<FBlueprintDslExpressionParameter>& Parameters)
	{
		FBlueprintDslOps& Ops = *Setup.Ops;
		if (ExpressionInputs.IsEmpty())
		{
			return true;
		}
		bExpressionInput = true;

		struct FInputState
		{
			FBlueprintDslNodeInfo Info;
			const FBlueprintDslPinInfo* Pin = nullptr;
			TArray<FBlueprintDslPinRef> OldSources;
			FString OldValue;
			TArray<FBlueprintDslPinRef> NewSources;
			TFunction<void()> Restore;
		};
		TArray<FInputState> States;
		States.SetNum(ExpressionInputs.Num());
		for (int32 Index = 0; Index < ExpressionInputs.Num(); ++Index)
		{
			UEdGraphNode* Node = ExpressionInputs[Index].Node;
			if (Node == nullptr)
			{
				OutError = FGraphDslError::Make(ErrorCodes::ExpressionInputNotInGraph, EGraphDslErrorKind::BadArgs, TEXT("An expression input names no node."));
				return false;
			}
			States[Index].Info = OpNodeInfo(Node);
			if (bFailed)
			{
				OutError = FirstError;
				return false;
			}
			const FGraphDslError Refusal = InputRefusal(*Node, Setup.Graph, States[Index].Info, ExpressionInputs[Index].PinName);
			if (!Refusal.Items.IsEmpty())
			{
				OutError = Refusal;
				return false;
			}
			// A pin listed twice would take its first expression and then a second one on top of it.
			for (int32 Earlier = 0; Earlier < Index; ++Earlier)
			{
				if (ExpressionInputs[Earlier].Node == Node && ExpressionInputs[Earlier].PinName == ExpressionInputs[Index].PinName)
				{
					OutError = FGraphDslError::Make(ErrorCodes::ExpressionInputDuplicate, EGraphDslErrorKind::BadArgs,
						FString::Printf(TEXT("The input \"%s\" is listed more than once."), *ExpressionInputs[Index].PinName));
					return false;
				}
			}
			States[Index].Pin = FindInputPin(States[Index].Info, ExpressionInputs[Index].PinName);
			States[Index].OldSources = States[Index].Pin->ConnectedPins;
			States[Index].OldValue = States[Index].Pin->Value;
		}

		// The text holds binds and expressions. A statement would leave nodes with execution pins in a pure graph.
		TArray<FDslForm> AllForms = Binds;
		for (const FBlueprintDslExpressionInput& Input : ExpressionInputs)
		{
			if (Input.bHasExpression)
			{
				AllForms.Add(Input.Expression);
			}
		}
		for (const FDslForm& Bind : Binds)
		{
			if (Bind.Kind != EDslFormKind::List || Bind.Head() != TEXT("bind"))
			{
				OutError = FGraphDslError::Make(ErrorCodes::ExpressionInputBadBind, EGraphDslErrorKind::BadArgs,
					TEXT("Only (bind Name expression) forms may come before the expression."));
				return false;
			}
		}
		for (const FDslForm& Form : AllForms)
		{
			if (HoldsHead(Form, TEXT("stale")))
			{
				OutError = FGraphDslError::Make(ErrorCodes::ExpressionInputBadBind, EGraphDslErrorKind::BadArgs,
					TEXT("A (stale ...) read refers to an output of an execution chain, and a pure expression has none."));
				return false;
			}
		}

		const FGraphDslError NameRefusal = ParameterNameRefusal(Parameters);
		if (!NameRefusal.Items.IsEmpty())
		{
			OutError = NameRefusal;
			return false;
		}

		// A parameter that names a missing output is refused here, so that the refusal leaves the graph as it was.
		TArray<FBlueprintDslPinInfo> ParameterOutputs;
		for (const FBlueprintDslExpressionParameter& Parameter : Parameters)
		{
			if (Parameter.Node != nullptr && Parameter.Node->GetGraph() != Setup.Graph)
			{
				OutError = FGraphDslError::Make(ErrorCodes::ExpressionInputNotInGraph, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("The parameter \"%s\" names a node of another graph."), *Parameter.Name));
				return false;
			}
			const FBlueprintDslNodeInfo ParameterInfo = Parameter.Node != nullptr ? OpNodeInfo(Parameter.Node) : FBlueprintDslNodeInfo();
			const int32 OutputIndex = FindParameterOutput(&ParameterInfo, Parameter, OutError);
			if (OutputIndex == INDEX_NONE)
			{
				return false;
			}
			ParameterOutputs.Add(ParameterInfo.OutputPins[OutputIndex]);
		}

		const TSet<UEdGraphNode*> NodesBefore(Setup.Graph->Nodes);
		for (UEdGraphNode* Existing : OpGetNodes())
		{
			if (IsCustomEventNode(Existing))
			{
				PreexistingCustomEvents.Add(Existing);
			}
		}
		CurrentEntryNode = ExpressionInputs[0].Node;
		CurrentLedgerKey = TEXT("expression-input");

		for (const FBlueprintDslExpressionInput& Input : ExpressionInputs)
		{
			Input.Node->Modify();
		}
		// The caller takes the state of each pin that a new value overrides, and gets it back if the write is rolled back.
		for (int32 Index = 0; Index < ExpressionInputs.Num(); ++Index)
		{
			if (ExpressionInputs[Index].ClaimPin)
			{
				States[Index].Restore = ExpressionInputs[Index].ClaimPin();
			}
		}

		// What feeds the pins now is replaced. The old expressions go once the new ones are wired, unless something else still reads them.
		TArray<FBlueprintDslPinRef> AllOldSources;
		for (const FInputState& State : States)
		{
			AllOldSources.Append(State.OldSources);
		}
		const TSet<UEdGraphNode*> OldTree = DataTreeBehind(AllOldSources, NodesBefore);
		for (int32 Index = 0; Index < States.Num() && !bFailed; ++Index)
		{
			if (States[Index].OldSources.IsEmpty())
			{
				continue;
			}
			// ClaimPin and an earlier disconnect can reshape the node, so the pin is found again by name.
			const FBlueprintDslNodeInfo Current = OpNodeInfo(ExpressionInputs[Index].Node);
			const FBlueprintDslPinInfo* Pin = FindInputPin(Current, ExpressionInputs[Index].PinName);
			if (Pin == nullptr)
			{
				Fail(ErrorCodes::ExpressionInputPinMissing, EGraphDslErrorKind::ApplyFailed,
					FString::Printf(TEXT("\"%s\" has no input pin \"%s\" any more, because an earlier input changed the node."), *ExpressionInputs[Index].Node->GetName(), *ExpressionInputs[Index].PinName));
				break;
			}
			for (const FBlueprintDslPinRef& Source : States[Index].OldSources)
			{
				OpDisconnect(Source, Pin->PinId);
			}
		}

		FBlueprintDslLower::FBindings Bindings;
		FBlueprintDslLower::FLowerCtx Ctx;
		if (!bFailed && UsesSymbol(AllForms, TEXT("self")))
		{
			// The write wires every self of the text to one Self node, as it does for an entry.
			const UEdGraphNode& First = *ExpressionInputs[0].Node;
			if (UEdGraphNode* SelfNode = OpCreateNode(SelfRefType(), FIntPoint(First.NodePosX - 400, First.NodePosY - 80)))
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
		for (int32 Index = 0; Index < Parameters.Num(); ++Index)
		{
			Bindings.Add(FDslName(Parameters[Index].Name), ParameterOutputs[Index].PinId);
		}
		if (!bFailed)
		{
			ProcessStmts(Binds, Bindings, Ctx);
		}
		for (int32 Index = 0; Index < ExpressionInputs.Num() && !bFailed; ++Index)
		{
			if (ExpressionInputs[Index].bHasExpression)
			{
				// An earlier input can reshape the node, for example by splitting a pin, so the pin is found again by name.
				const FBlueprintDslNodeInfo Current = OpNodeInfo(ExpressionInputs[Index].Node);
				if (bFailed)
				{
					break;
				}
				const FBlueprintDslPinInfo* Pin = FindInputPin(Current, ExpressionInputs[Index].PinName);
				if (Pin == nullptr)
				{
					// The old pin reference is by position, and after a reshape it can stand for another pin, so the write stops and rolls back.
					Fail(ErrorCodes::ExpressionInputPinMissing, EGraphDslErrorKind::ApplyFailed,
						FString::Printf(TEXT("\"%s\" has no input pin \"%s\" any more, because an earlier input changed the node."), *ExpressionInputs[Index].Node->GetName(), *ExpressionInputs[Index].PinName));
					break;
				}
				WireArg(ExpressionInputs[Index].Expression, *Pin, Bindings, Ctx);
			}
		}
		if (!bFailed)
		{
			DrainDeferredLiterals(/*bForce*/ true);
		}
		if (!bFailed)
		{
			ResolveStaleWires(/*bScopedWrite*/ false);
		}
		if (!bFailed && !DeferredCreateDelegate.IsEmpty())
		{
			Fail(ErrorCodes::NodeCreateFailed, EGraphDslErrorKind::ApplyFailed, TEXT("A create-delegate node has no place in a pure expression."));
		}
		if (!bFailed)
		{
			ReconcileAfterLower();
		}

		TSet<UEdGraphNode*> NewTree;
		TSet<UEdGraphNode*> Doomed;
		if (!bFailed)
		{
			// Nothing the text made may carry an execution pin.
			for (UEdGraphNode* Node : Setup.Graph->Nodes)
			{
				if (NodesBefore.Contains(Node))
				{
					continue;
				}
				const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
				if (!bFailed && HasExecPin(Info))
				{
					Fail(ErrorCodes::ExpressionInputImpure, EGraphDslErrorKind::BadArgs,
						FString::Printf(TEXT("\"%s\" has execution pins, which a pure expression cannot hold."), *Node->GetName()));
					break;
				}
			}
		}
		if (!bFailed)
		{
			// The new expressions are read back for the clean-up below.
			TArray<FBlueprintDslPinRef> AllNewSources;
			for (int32 Index = 0; Index < ExpressionInputs.Num(); ++Index)
			{
				const FBlueprintDslNodeInfo After = OpNodeInfo(ExpressionInputs[Index].Node);
				if (const FBlueprintDslPinInfo* Fed = FindInputPin(After, ExpressionInputs[Index].PinName))
				{
					States[Index].NewSources = Fed->ConnectedPins;
					AllNewSources.Append(Fed->ConnectedPins);
				}
			}
			NewTree = DataTreeBehind(AllNewSources, NodesBefore);
			for (UEdGraphNode* Node : OldTree)
			{
				if (!NewTree.Contains(Node))
				{
					Doomed.Add(Node);
				}
			}
			// A node the caller wrote an input on stays, even when another input of the call fed it.
			for (const FBlueprintDslExpressionInput& Input : ExpressionInputs)
			{
				Doomed.Remove(Input.Node);
			}
			// A node the caller supplied as a parameter stays too, and what feeds it stays because it still reads it.
			for (const FBlueprintDslExpressionParameter& Parameter : Parameters)
			{
				Doomed.Remove(Parameter.Node);
			}
			// A node that something outside the old expressions still reads stays, and so do the nodes that feed it.
			for (bool bChanged = true; bChanged && !bFailed;)
			{
				bChanged = false;
				for (TSet<UEdGraphNode*>::TIterator It(Doomed); It; ++It)
				{
					const FBlueprintDslNodeInfo Info = OpNodeInfo(*It);
					const bool bReadElsewhere = Info.OutputPins.ContainsByPredicate([&Doomed](const FBlueprintDslPinInfo& Pin)
					{
						return Pin.ConnectedPins.ContainsByPredicate([&Doomed](const FBlueprintDslPinRef& Reader) { return !Doomed.Contains(Reader.Node); });
					});
					if (bReadElsewhere)
					{
						It.RemoveCurrent();
						bChanged = true;
					}
				}
			}
		}

		if (bFailed)
		{
			// Put the graph back as it was: whatever the write made goes, and the old expressions and their defaults come back.
			TArray<UEdGraphNode*> Made;
			for (UEdGraphNode* Node : Setup.Graph->Nodes)
			{
				if (!NodesBefore.Contains(Node))
				{
					Made.Add(Node);
				}
			}
			for (UEdGraphNode* Node : Made)
			{
				const FBlueprintDslOpResult Deleted = Ops.DeleteNode(Node);
				if (!Deleted.bSuccess)
				{
					OutWarnings.Add(FString::Printf(TEXT("The new node \"%s\" was kept: %s"), *Node->GetName(), *Deleted.Error));
				}
			}
			// The rollback puts back each input pin and removes the nodes the text made.
			// A promotable operator that a connection retyped keeps its new type, and a pin that it split stays split, because the engine owns those conversions.
			for (int32 Index = 0; Index < States.Num(); ++Index)
			{
				const FInputState& State = States[Index];
				// A link the write made from a node that was already there is still on the pin.
				// The write may have reshaped the node, so the pin is found again by name.
				// The saved sources are outputs of nodes outside the write, which it did not reshape, so they go back as they were read.
				const FBlueprintDslNodeInfo Now = Ops.GetNodeInfo(ExpressionInputs[Index].Node);
				const FBlueprintDslPinInfo* Fed = FindInputPin(Now, ExpressionInputs[Index].PinName);
				if (Fed == nullptr)
				{
					// A split hides the pin, and the saved index may then name another pin, so it is not used.
					OutWarnings.Add(FString::Printf(TEXT("The input \"%s\" has no pin after the write changed the node, so its old links and default were not put back."), *ExpressionInputs[Index].PinName));
					if (State.Restore)
					{
						State.Restore();
					}
					continue;
				}
				const FBlueprintDslPinRef& PinRef = Fed->PinId;
				for (const FBlueprintDslPinRef& Source : Fed->ConnectedPins)
				{
					Ops.DisconnectPins(Source, PinRef);
				}
				for (const FBlueprintDslPinRef& Source : State.OldSources)
				{
					const FBlueprintDslOpResult Reconnect = Ops.ConnectPins(Source, PinRef);
					if (!Reconnect.bSuccess)
					{
						OutWarnings.Add(FString::Printf(TEXT("An old link of the input \"%s\" was not put back: %s"), *ExpressionInputs[Index].PinName, *Reconnect.Error));
					}
				}
				Ops.SetPinValue(PinRef, State.OldValue);
				if (State.Restore)
				{
					State.Restore();
				}
			}
			AppendRefusalHint();
			OutError = FirstError;
			return false;
		}

		// A node of the new expression that is like one of the replaced ones takes its place, so changing part of an expression does not rearrange the rest.
		// Like is the same class under the same title, and several of a kind pair up in order.
		const auto KeyOf = [](const UEdGraphNode* Node)
		{
			return Node->GetClass()->GetName() + TEXT("|") + Node->GetNodeTitle(ENodeTitleType::ListView).ToString();
		};
		TMap<FString, TArray<FIntPoint>> OldPlaces;
		for (const UEdGraphNode* Node : Doomed)
		{
			OldPlaces.FindOrAdd(KeyOf(Node)).Add(FIntPoint(Node->NodePosX, Node->NodePosY));
		}
		for (TPair<FString, TArray<FIntPoint>>& Pair : OldPlaces)
		{
			Pair.Value.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.Y != B.Y ? A.Y < B.Y : A.X < B.X; });
		}

		for (UEdGraphNode* Node : Doomed)
		{
			const FBlueprintDslOpResult Deleted = Ops.DeleteNode(Node);
			if (!Deleted.bSuccess)
			{
				OutWarnings.Add(FString::Printf(TEXT("The replaced node \"%s\" was kept: %s"), *Node->GetName(), *Deleted.Error));
			}
		}
		TSet<UEdGraphNode*> Fresh;
		// Several pins of one node stack their trees instead of sharing one spot.
		TMap<UEdGraphNode*, int32> UsedHeightByNode;
		// A bind the expressions never read, or a Self node nothing is wired to, would sit unused in the graph.
		TArray<UEdGraphNode*> Unused;
		for (UEdGraphNode* Node : Setup.Graph->Nodes)
		{
			if (NodesBefore.Contains(Node))
			{
				continue;
			}
			if (NewTree.Contains(Node))
			{
				Fresh.Add(Node);
			}
			else
			{
				Unused.Add(Node);
			}
		}
		for (UEdGraphNode* Node : Unused)
		{
			Ops.DeleteNode(Node);
		}
		{
			TArray<UEdGraphNode*> Ordered = Fresh.Array();
			Ordered.Sort([](const UEdGraphNode& A, const UEdGraphNode& B) { return A.GetName() < B.GetName(); });
			for (UEdGraphNode* Node : Ordered)
			{
				TArray<FIntPoint>* Places = OldPlaces.Find(KeyOf(Node));
				if (Places != nullptr && !Places->IsEmpty())
				{
					const FIntPoint Place = (*Places)[0];
					Places->RemoveAt(0);
					Node->Modify();
					Node->NodePosX = Place.X;
					Node->NodePosY = Place.Y;
					Fresh.Remove(Node);
				}
			}
		}
		for (int32 Index = 0; Index < ExpressionInputs.Num(); ++Index)
		{
			if (States[Index].NewSources.IsEmpty())
			{
				continue;
			}
			const TSet<UEdGraphNode*> Tree = DataTreeBehind(States[Index].NewSources, NodesBefore);
			TSet<UEdGraphNode*> Here;
			for (UEdGraphNode* Node : Tree)
			{
				if (Fresh.Contains(Node))
				{
					Here.Add(Node);
				}
			}
			PlaceLeftOf(*ExpressionInputs[Index].Node, States[Index].NewSources, Here, Tree, UsedHeightByNode.FindOrAdd(ExpressionInputs[Index].Node, 0));
			Fresh = Fresh.Difference(Here);
		}
		OutWarnings.Append(Warnings);
		return true;
	}

	bool IsExpressionForm(const FDslForm& Form)
	{
		// An array literal is a value, not a call.
		return Form.Kind == EDslFormKind::List && IsExprForm(Form);
	}

	bool RaiseExpressionInputs(UEdGraph& Graph, TArray<FBlueprintDslExpressionInput>& ExpressionInputs,
		TArray<FDslForm>& OutBinds, FGraphDslError& OutError, const TArray<FBlueprintDslExpressionParameter>& Parameters)
	{
		FBlueprintDslRaise::FSetup Setup;
		Setup.Ops = &NativeOps();
		Setup.Graph = &Graph;
		Setup.bWithTypePins = true;
		Setup.bWithCommentBoxes = false;
		Setup.bWithCreateDelegate = false;
		FBlueprintDslRaise Raiser(Setup);
		return Raiser.RaiseExpressionInputs(ExpressionInputs, OutBinds, OutError, Parameters);
	}

	bool LowerExpressionInputs(UEdGraph& Graph, const TArray<FBlueprintDslExpressionInput>& ExpressionInputs,
		const TArray<FDslForm>& Binds, TArray<FString>& OutWarnings, FGraphDslError& OutError, const TArray<FBlueprintDslExpressionParameter>& Parameters)
	{
		FBlueprintDslLower::FSetup Setup;
		Setup.Ops = &NativeOps();
		Setup.Graph = &Graph;
		// The clean-up of the old expressions is done here, and the caller's transaction covers the rest.
		// The snapshot and its stale-node pass belong to whole-entry writes.
		Setup.bWithDeleteNode = false;
		Setup.bWithCommentBoxes = false;
		Setup.bWithNotes = true;
		Setup.bWithPurity = true;
		Setup.bWithGrowPin = true;
		Setup.bWithCreateDelegate = false;
		FBlueprintDslLower Lowerer(Setup);
		return Lowerer.LowerExpressionInputs(ExpressionInputs, Binds, OutWarnings, OutError, Parameters);
	}

	bool RaiseExpressionInput(UEdGraph& Graph, UEdGraphNode& InputNode, const FString& PinName, FBlueprintDslExpressionBody& OutExpression,
		FGraphDslError& OutError, const TArray<FBlueprintDslExpressionParameter>& Parameters)
	{
		TArray<FBlueprintDslExpressionInput> ExpressionInputs;
		ExpressionInputs.Add(FBlueprintDslExpressionInput{ &InputNode, PinName });
		OutExpression = FBlueprintDslExpressionBody();
		if (!RaiseExpressionInputs(Graph, ExpressionInputs, OutExpression.Binds, OutError, Parameters))
		{
			return false;
		}
		OutExpression.Final = ExpressionInputs[0].Expression;
		return true;
	}

	bool LowerExpressionInput(UEdGraph& Graph, UEdGraphNode& InputNode, const FString& PinName, const FBlueprintDslExpressionBody& Expression,
		TArray<FString>& OutWarnings, FGraphDslError& OutError, const TArray<FBlueprintDslExpressionParameter>& Parameters)
	{
		TArray<FBlueprintDslExpressionInput> ExpressionInputs;
		ExpressionInputs.Add(FBlueprintDslExpressionInput{ &InputNode, PinName, Expression.Final, true });
		return LowerExpressionInputs(Graph, ExpressionInputs, Expression.Binds, OutWarnings, OutError, Parameters);
	}
}
