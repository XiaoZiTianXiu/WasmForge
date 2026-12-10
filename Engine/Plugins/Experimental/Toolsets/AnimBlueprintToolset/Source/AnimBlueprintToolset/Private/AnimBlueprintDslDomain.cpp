// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintDslDomain.h"

#include "AnimBlueprintDslDocs.h"
#include "AnimBlueprintDslErrorCodes.h"
#include "AnimBlueprintDslAnimGraph.h"
#include "AnimBlueprintDslProps.h"
#include "AnimBlueprintDslShared.h"
#include "AnimBlueprintDslStateMachine.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimNodeBase.h"
#include "AnimGraphNode_Base.h"
#include "AnimGraphNode_StateMachineBase.h"
#include "EdGraph/EdGraph.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslValueForms.h"
#include "GraphDsl/GraphDslLowerKit.h"
#include "GraphDsl/GraphDslSchemaForms.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Logging/TokenizedMessage.h"

namespace UE::GraphDsl::AnimBlueprintDsl
{
	namespace
	{
		FString EntryNamesText(const TArray<FEntry>& Entries)
		{
			TArray<FString> Names;
			for (const FEntry& Entry : Entries)
			{
				Names.Add(Entry.Name);
			}
			return NameListText(Names);
		}

		UAnimBlueprint* RequireAnimBlueprint(UObject* Asset, FGraphDslError& OutError)
		{
			UAnimBlueprint* Blueprint = Cast<UAnimBlueprint>(Asset);
			if (Blueprint == nullptr)
			{
				OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("Asset is not an Animation Blueprint: %s"), Asset != nullptr ? *Asset->GetPathName() : TEXT("None")));
			}
			return Blueprint;
		}

		// A scope names at most one entry; the empty scope is every entry.
		bool ResolveScopedEntry(const TArray<FEntry>& Entries, const FString& Scope, FString& OutEntryName, FGraphDslError& OutError)
		{
			OutEntryName.Reset();
			if (Scope.IsEmpty())
			{
				return true;
			}
			// An entry is named by one name or, for a nested state machine, by a path of names.
			const FString Wanted = FString::Join(Names::SplitScopeSegments(Scope), TEXT("/"));
			if (FindEntry(Entries, Wanted) == nullptr)
			{
				OutError = FGraphDslError::Make(ErrorCodes::UnknownScopeSegment, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("No entry named \"%s\" in this Animation Blueprint. Available: %s"), *Wanted, *EntryNamesText(Entries)));
				return false;
			}
			OutEntryName = Wanted;
			return true;
		}

		int32 CompileAndCountErrors(UAnimBlueprint* Blueprint, FCompilerResultsLog& Results)
		{
			Results.bSilentMode = true;
			FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection | EBlueprintCompileOptions::SkipSave, &Results);
			return Results.NumErrors;
		}

		// How many levels deep a document name is: each '/' is one level.
		int32 NameDepth(const FString& Name)
		{
			int32 Count = 0;
			for (const TCHAR Char : Name)
			{
				if (Char == TEXT('/'))
				{
					++Count;
				}
			}
			return Count;
		}
	}

	FAnimBlueprintDslDomain& FAnimBlueprintDslDomain::Get()
	{
		static FAnimBlueprintDslDomain Domain;
		return Domain;
	}

	FAnimBlueprintDslDomain::FAnimBlueprintDslDomain()
	{
		Info.DomainName = TEXT("animblueprint");
		Info.AssetClasses.Add(UAnimBlueprint::StaticClass());
		Info.ContainerHeads = { Heads::AnimGraph, Heads::StateMachine, Heads::BlendStack, Heads::Inherits };
		// The machine's own forms are statements the planner passes through or rebuilds as a unit.
		Info.StatementHeads = { Heads::Entry, Heads::State, TEXT("conduit"), TEXT("alias"), Heads::Transition, TEXT("comment") };
		Info.Vocabulary = { Heads::AnimGraph, Heads::StateMachine, Heads::BlendStack, Heads::Inherits, Heads::Override, Heads::Entry, Heads::State, TEXT("conduit"), TEXT("alias"), TEXT("of"), Heads::Transition, Heads::Rule, Heads::Opaque, TEXT("comment") };
		Info.DisplayBlockHeads = { Heads::AnimGraph, Heads::StateMachine, Heads::BlendStack, Heads::Inherits, Heads::State };
		Info.AcceptedCoreMetaKeywords = { TEXT("pos"), TEXT("pinned") };
		Info.DialectDocs = UsageDocs();
		// Nodes sit inside states and rules, deeper than the core's automatic layout reaches.
		Info.bDomainOwnsLayout = true;
	}

	const FGraphDslDomainInfo& FAnimBlueprintDslDomain::GetInfo() const
	{
		return Info;
	}

	bool FAnimBlueprintDslDomain::Raise(UObject* Asset, const FString& Scope, TArray<FDslForm>& OutForms, FGraphDslError& OutError)
	{
		UAnimBlueprint* Blueprint = RequireAnimBlueprint(Asset, OutError);
		if (Blueprint == nullptr)
		{
			return false;
		}
		const TArray<FEntry> Entries = CollectEntries(Blueprint);
		FString ScopedName;
		if (!ResolveScopedEntry(Entries, Scope, ScopedName, OutError))
		{
			return false;
		}

		FDiagnostics Diagnostics;
		OutForms.Reset();
		FDslForm InheritsForm;
		if (ScopedName.IsEmpty() && TryMakeInheritsForm(*Blueprint, InheritsForm))
		{
			OutForms.Add(MoveTemp(InheritsForm));
		}
		for (const FEntry& Entry : Entries)
		{
			if (!ScopedName.IsEmpty() && !Entry.Name.Equals(ScopedName, ESearchCase::IgnoreCase))
			{
				continue;
			}
			if (Entry.Kind == EEntryKind::AnimGraph || Entry.Kind == EEntryKind::BlendStack)
			{
				TArray<FDslForm> Items;
				Items.Add(FDslForm::MakeSymbol(Entry.Kind == EEntryKind::BlendStack ? Heads::BlendStack : Heads::AnimGraph));
				Items.Add(Values::GraphName(Entry.Name));
				TArray<FDslForm> Binds;
				RaiseAnimGraph(Entry.Graph, Binds, Diagnostics);
				Items.Append(MoveTemp(Binds));
				OutForms.Add(FDslForm::MakeList(MoveTemp(Items)));
			}
			else
			{
				FDslForm Form;
				if (RaiseStateMachine(Entry, Form, Diagnostics))
				{
					OutForms.Add(MoveTemp(Form));
				}
			}
		}
		if (Diagnostics.HasErrors())
		{
			OutError = Diagnostics.TakeError();
			return false;
		}
		return true;
	}

	bool FAnimBlueprintDslDomain::Lower(UObject* Asset, const FString& Scope, const TArray<FDslForm>& Forms, TArray<FString>& OutWarnings, FGraphDslError& OutError)
	{
		UAnimBlueprint* Blueprint = RequireAnimBlueprint(Asset, OutError);
		if (Blueprint == nullptr)
		{
			return false;
		}
		TArray<FEntry> Entries = CollectEntries(Blueprint);
		FString ScopedName;
		if (!ResolveScopedEntry(Entries, Scope, ScopedName, OutError))
		{
			return false;
		}

		TArray<Forms::FDslDocument> Documents;
		if (!Forms::PartitionDocuments(Forms, Info.ContainerHeads, Documents, OutError))
		{
			return false;
		}
		if (!ScopedName.IsEmpty() && Forms::MatchScopedDocument(Documents, Scope, ScopedName, FString(), OutError) == nullptr)
		{
			return false;
		}

		// The overrides are shown for reading. A write that changes them would otherwise be dropped without a word.
		for (const Forms::FDslDocument& Document : Documents)
		{
			if (Document.Head != Heads::Inherits)
			{
				continue;
			}
			FDslForm Current;
			const bool bHasParent = TryMakeInheritsForm(*Blueprint, Current);
			if (!bHasParent || !Current.Equals(*Document.Form))
			{
				const TCHAR* Message = bHasParent
					? TEXT("The (inherits ...) form is read-only: it differs from what Read returns for this Animation Blueprint. Read it again and write the form back as it was read, or leave it out.")
					: TEXT("This Animation Blueprint is not a child of another Animation Blueprint, so it has no (inherits ...) form. Leave the form out.");
				OutError = FGraphDslError::Make(ErrorCodes::InheritsReadOnly, EGraphDslErrorKind::BadArgs, Message, Document.Name, Document.Form->Line);
				return false;
			}
		}

		Blueprint->Modify();
		FDiagnostics Diagnostics;

		// AnimGraphs first: a state machine node written there creates the machine its own entry describes.
		for (const Forms::FDslDocument& Document : Documents)
		{
			if (Document.Head != Heads::AnimGraph)
			{
				continue;
			}
			const FEntry* Entry = FindEntry(Entries, Document.Name);
			if (Entry == nullptr || Entry->Kind != EEntryKind::AnimGraph)
			{
				Diagnostics.Add(ErrorCodes::UnknownEntry, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("No AnimGraph named '%s'. AnimGraphs are edited in place and cannot be created here. Entries: %s"),
						*Document.Name, *EntryNamesText(Entries)), Document.Name, Document.Form->Line);
				continue;
			}
			TArray<const FDslForm*> BindForms;
			for (int32 Index = 2; Index < Document.Form->Items.Num(); ++Index)
			{
				BindForms.Add(&Document.Form->Items[Index]);
			}
			Diagnostics.ExpectSuccess(LowerAnimGraph(Entry->Graph, BindForms, Diagnostics), Document.Name);
		}
		if (Diagnostics.HasErrors())
		{
			OutError = Diagnostics.TakeError();
			return false;
		}

		// A machine inside a state exists once the machine around it is written, so outer machines go first and the entries are read again
		// before each.
		TArray<const Forms::FDslDocument*> MachineDocuments;
		for (const Forms::FDslDocument& Document : Documents)
		{
			if (Document.Head == Heads::StateMachine)
			{
				MachineDocuments.Add(&Document);
			}
		}
		MachineDocuments.StableSort([](const Forms::FDslDocument& A, const Forms::FDslDocument& B)
		{
			return NameDepth(A.Name) < NameDepth(B.Name);
		});
		for (const Forms::FDslDocument* MachineDocument : MachineDocuments)
		{
			const Forms::FDslDocument& Document = *MachineDocument;
			Entries = CollectEntries(Blueprint);
			const FEntry* Entry = FindEntry(Entries, Document.Name);
			if (Entry == nullptr || Entry->Kind != EEntryKind::StateMachine)
			{
				Diagnostics.Add(ErrorCodes::UnknownStateMachine, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("No state machine named '%s'. Create it with a (`StateMachine` :`Machine` `%s`) node in an AnimGraph. Entries: %s"),
						*Document.Name, *Document.Name, *EntryNamesText(Entries)), Document.Name, Document.Form->Line);
				continue;
			}
			Diagnostics.ExpectSuccess(LowerStateMachine(*Entry, *Document.Form, Diagnostics), Document.Name);
		}
		if (Diagnostics.HasErrors())
		{
			OutError = Diagnostics.TakeError();
			return false;
		}

		// The graph of a blend stack node exists once the node does, so these come last, outer ones first.
		TArray<const Forms::FDslDocument*> StackDocuments;
		for (const Forms::FDslDocument& Document : Documents)
		{
			if (Document.Head == Heads::BlendStack)
			{
				StackDocuments.Add(&Document);
			}
		}
		StackDocuments.StableSort([](const Forms::FDslDocument& A, const Forms::FDslDocument& B)
		{
			return NameDepth(A.Name) < NameDepth(B.Name);
		});
		for (const Forms::FDslDocument* StackDocument : StackDocuments)
		{
			Entries = CollectEntries(Blueprint);
			const FEntry* Entry = FindEntry(Entries, StackDocument->Name);
			if (Entry == nullptr || Entry->Kind != EEntryKind::BlendStack)
			{
				Diagnostics.Add(ErrorCodes::UnknownEntry, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("No blend stack graph named '%s'. It belongs to a blend stack or motion matching node: its name is the graph that holds the node, a '/', and the node's bind. Entries: %s"),
						*StackDocument->Name, *EntryNamesText(Entries)), StackDocument->Name, StackDocument->Form->Line);
				continue;
			}
			TArray<const FDslForm*> BindForms;
			for (int32 Index = 2; Index < StackDocument->Form->Items.Num(); ++Index)
			{
				BindForms.Add(&StackDocument->Form->Items[Index]);
			}
			Diagnostics.ExpectSuccess(LowerAnimGraph(Entry->Graph, BindForms, Diagnostics), StackDocument->Name);
		}
		if (Diagnostics.HasErrors())
		{
			OutError = Diagnostics.TakeError();
			return false;
		}

		OutWarnings.Append(Diagnostics.Warnings);
		if (ScopedName.IsEmpty())
		{
			for (const FEntry& Entry : CollectEntries(Blueprint))
			{
				const bool bWritten = Documents.ContainsByPredicate([&Entry](const Forms::FDslDocument& Document)
				{
					return Names::EqualsNoCase(Document.Name, Entry.Name);
				});
				if (!bWritten)
				{
					const bool bIsAnimGraph = Entry.Kind == EEntryKind::AnimGraph;
					const bool bIsStack = Entry.Kind == EEntryKind::BlendStack;
					OutWarnings.Add(UpsertKeptWarning(
						FString::Printf(TEXT("The %s '%s'"), bIsAnimGraph ? TEXT("AnimGraph") : bIsStack ? TEXT("blend stack graph") : TEXT("state machine"), *Entry.Name),
						bIsAnimGraph ? Heads::AnimGraph : bIsStack ? Heads::BlendStack : Heads::StateMachine, Entry.Name));
				}
			}
		}
		return true;
	}

	void FAnimBlueprintDslDomain::OnBeginMutation(UAnimBlueprint* Asset, const FString& Scope)
	{
		if (Asset != nullptr)
		{
			FCompilerResultsLog Baseline;
			ScratchFor(Asset).BaselineErrorCount = CompileAndCountErrors(Asset, Baseline);
		}
	}

	bool FAnimBlueprintDslDomain::VerifyAfterMutation(UObject* Asset, const FString& Scope, FGraphDslError& OutError)
	{
		UAnimBlueprint* Blueprint = Cast<UAnimBlueprint>(Asset);
		const FAnimBlueprintMutationScratch* Scratch = Blueprint != nullptr ? FindScratch(Blueprint) : nullptr;
		if (Blueprint == nullptr || Scratch == nullptr)
		{
			return true;
		}
		FCompilerResultsLog Results;
		const int32 ErrorCount = CompileAndCountErrors(Blueprint, Results);
		if (ErrorCount <= Scratch->BaselineErrorCount)
		{
			return true;
		}
		FDiagnostics Diagnostics;
		for (const TSharedRef<FTokenizedMessage>& Message : Results.Messages)
		{
			if (Message->GetSeverity() == EMessageSeverity::Error)
			{
				Diagnostics.Add(ErrorCodes::CompileErrors, EGraphDslErrorKind::ApplyFailed, Message->ToText().ToString());
			}
		}
		OutError = Diagnostics.TakeError();
		OutError.Items.Insert(FGraphDslErrorItem{ ErrorCodes::CompileErrors,
			FString::Printf(TEXT("the write leaves the Animation Blueprint with %d compile error(s) it did not have before, so it was rolled back."),
				ErrorCount - Scratch->BaselineErrorCount), FString(), 0 }, 0);
		return false;
	}

	bool FAnimBlueprintDslDomain::GetNodeSchema(UObject* Asset, const FString& NodeType, FGraphDslNodeSchema& OutSchema, FGraphDslError& OutError) const
	{
		UClass* NodeClass = FindAnimNodeClass(NodeType);
		if (NodeClass == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeType, EGraphDslErrorKind::Schema,
				FString::Printf(TEXT("'%s' is not an animation graph node type. Types are the anim graph node class names without AnimGraphNode_, such as `Slot` or `SequencePlayer`."), *NodeType));
			return false;
		}
		const UAnimGraphNode_Base* Defaults = NodeClass->GetDefaultObject<UAnimGraphNode_Base>();
		const FStructProperty* NodeProperty = Defaults->GetFNodeProperty();

		TArray<FDslForm> Inputs;
		TArray<FDslForm> Outputs;
		TArray<FDslForm> Params;
		if (NodeProperty != nullptr)
		{
			for (TFieldIterator<FProperty> It(NodeProperty->Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
			{
				const FStructProperty* StructProperty = CastField<FStructProperty>(*It);
				if (StructProperty != nullptr && StructProperty->Struct->IsChildOf(FPoseLinkBase::StaticStruct()))
				{
					Inputs.Add(Schema::MakeDecl(It->GetName(), TEXT("pose")));
				}
				// An array of poses has one input per element, named <Name>_<Index>; writing an index past the end grows the array.
				const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(*It);
				const FStructProperty* ElementProperty = ArrayProperty != nullptr ? CastField<FStructProperty>(ArrayProperty->Inner) : nullptr;
				if (ElementProperty != nullptr && ElementProperty->Struct->IsChildOf(FPoseLinkBase::StaticStruct()))
				{
					Inputs.Add(Schema::MakeDecl(It->GetName() + TEXT("_N"), TEXT("pose")));
				}
			}
			for (const FProperty* Property : Props::DialectProperties(NodeProperty->Struct, TSet<FName>()))
			{
				Params.Add(Schema::MakeDecl(Property->GetName(), Schema::PropertyTypeForm(*Property)));
			}
		}
		if (!Defaults->IsSinkNode())
		{
			Outputs.Add(Schema::MakeDecl(TEXT("Pose"), TEXT("pose")));
		}
		if (NodeClass->IsChildOf(UAnimGraphNode_StateMachineBase::StaticClass()))
		{
			Params.Add(Schema::MakeDecl(TEXT("Machine"), TEXT("name")));
		}
		OutSchema = Schema::MakeNodeSchema(NodeType, MoveTemp(Inputs), MoveTemp(Outputs), MoveTemp(Params), {});
		return true;
	}
}
