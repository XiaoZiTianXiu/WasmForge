// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaSoundToolsetUtils.h"

#include "Engine/Engine.h"
#include "Kismet/KismetSystemLibrary.h"
#include "MetaSoundToolsetLibrary.h"
#include "MetaSoundToolsetSubsystem.h"
#include "MetasoundBuilderBase.h"
#include "MetasoundBuilderSubsystem.h"
#include "MetasoundEditorModule.h"
#include "Modules/ModuleManager.h"

namespace UE::MetaSoundToolset
{
	namespace Private
	{
		/** Strips a name to word characters, so a ref is one token an agent can echo back unquoted. */
		static FString StripToWordCharacters(const FString& Name)
		{
			FString Stripped;
			for (const TCHAR Char : Name)
			{
				if (FChar::IsAlnum(Char))
				{
					Stripped.AppendChar(Char);
				}
			}
			return Stripped;
		}

		/** The readable half of a node ref -- the class's short name, stripped to word characters. */
		static FString RefPrefix(const FMetasoundFrontendClassName& ClassName)
		{
			const FString Prefix = StripToWordCharacters(ClassName.Name.ToString());
			return Prefix.IsEmpty() ? TEXT("Node") : Prefix;
		}

		/**
		 * The stable half of a node ref, from the node's id. A counter would renumber siblings on
		 * every add or remove, invalidating refs a caller still holds; an id slice never moves.
		 */
		static FString RefSuffix(const FGuid& NodeId, int32 Length)
		{
			return NodeId.ToString(EGuidFormats::Digits).Left(Length).ToLower();
		}

		// Widen the id slice only for prefixes that collide, so the common ref stays short.
		static const int32 RefSuffixLengths[] = { 4, 8, 32 };

		/**
		 * A variable node's ref prefix. Its class names the access but not the variable, so every Get
		 * on a Float would otherwise read "Float" and say nothing about which variable it reads.
		 */
		static FString VariableRefPrefix(const Library::FVariableNodeBinding& Binding)
		{
			// Stripped like a class name is: nothing validates a variable name, so "Layer 1 Done"
			// would otherwise put spaces in a ref an agent has to echo back.
			FString Variable = StripToWordCharacters(Binding.Variable.ToString());
			if (Variable.IsEmpty())
			{
				Variable = TEXT("Unnamed");
			}

			if (!Binding.Kind.IsSet())
			{
				return FString::Printf(TEXT("Variable.%s"), *Variable);
			}

			const TCHAR* KindLabel = TEXT("Get");
			switch (*Binding.Kind)
			{
				case EMetaSoundToolsetVariableNodeKind::Set:
					KindLabel = TEXT("Set");
					break;

				case EMetaSoundToolsetVariableNodeKind::GetDelayed:
					KindLabel = TEXT("GetDelayed");
					break;

				case EMetaSoundToolsetVariableNodeKind::Get:
				default:
					break;
			}
			return FString::Printf(TEXT("Variable.%s.%s"), KindLabel, *Variable);
		}

		/**
		 * Renders a node's pins for an error message.
		 *
		 * The node's own list, because that is what exists and what the count beside it was taken
		 * from, with each description merged in from the class where one is declared. A node whose
		 * class does not resolve still lists its pins, just without the prose.
		 */
		static FString SummarizePins(const TArray<FMetaSoundToolsetInstancePin>& Pins,
			const TArray<FMetaSoundNodeClassPin>& Declared)
		{
			if (Pins.IsEmpty())
			{
				return TEXT("(none)");
			}

			TArray<FString> Summaries;
			Summaries.Reserve(Pins.Num());
			for (const FMetaSoundToolsetInstancePin& Pin : Pins)
			{
				FString Summary = FString::Printf(TEXT("'%s' (%s)"), *Pin.Name.ToString(), *Pin.TypeName.ToString());

				const FMetaSoundNodeClassPin* ClassPin = Declared.FindByPredicate(
					[&Pin](const FMetaSoundNodeClassPin& Candidate)
					{
						return Candidate.Name == Pin.Name;
					});
				if (ClassPin && !ClassPin->Description.IsEmpty())
				{
					Summary += FString::Printf(TEXT(" - %s"), *ClassPin->Description);
				}
				Summaries.Add(MoveTemp(Summary));
			}
			return FString::Join(Summaries, TEXT(", "));
		}
	}

	FNodeIndex::FNodeIndex(UMetaSoundBuilderBase* InBuilder, const FGuid& PageId)
		: Builder(InBuilder)
	{
		if (!Builder)
		{
			return;
		}

		for (const FMetaSoundToolsetGraphMember& Info : Library::GetGraphInputs(Builder))
		{
			EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
			const FMetaSoundNodeHandle Handle = Builder->FindGraphInputNode(Info.Name, Result);
			if (Result == EMetaSoundBuilderResult::Succeeded)
			{
				MemberById.Add(Library::GetNodeHandleId(Handle), Info.Name);
			}
		}

		for (const FMetaSoundToolsetGraphMember& Info : Library::GetGraphOutputs(Builder))
		{
			EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
			const FMetaSoundNodeHandle Handle = Builder->FindGraphOutputNode(Info.Name, Result);
			if (Result == EMetaSoundBuilderResult::Succeeded)
			{
				MemberById.Add(Library::GetNodeHandleId(Handle), Info.Name);
			}
		}

		// Before the ref pass: RefFor names variable nodes off these bindings.
		VariableById = Library::GetVariableNodeBindings(Builder, PageId);

		Nodes = Library::GetAllNodes(Builder, PageId);
		NodeIndexById.Reserve(Nodes.Num());
		for (int32 Position = 0; Position < Nodes.Num(); ++Position)
		{
			NodeIndexById.Add(Nodes[Position].NodeId, Position);
		}

		// A second pass, because RefFor resolves collisions against the refs already taken.
		for (FMetaSoundToolsetNode& Node : Nodes)
		{
			Node.Ref = RefFor(Node);
			ByRef.Add(Node.Ref, Node.NodeId);
		}
	}

	const FMetaSoundToolsetNode* FNodeIndex::FindNode(const FGuid& NodeId) const
	{
		const int32* Position = NodeIndexById.Find(NodeId);
		return Position ? &Nodes[*Position] : nullptr;
	}

	FString FNodeIndex::RefFor(const FMetaSoundToolsetNode& Node) const
	{
		if (const FName* Member = MemberById.Find(Node.NodeId))
		{
			return Member->ToString();
		}

		const Library::FVariableNodeBinding* Binding = VariableById.Find(Node.NodeId);
		const FString Prefix = Binding
			? Private::VariableRefPrefix(*Binding)
			: Private::RefPrefix(Node.ClassName);
		for (const int32 Length : Private::RefSuffixLengths)
		{
			const FString Candidate = FString::Printf(TEXT("%s_%s"), *Prefix, *Private::RefSuffix(Node.NodeId, Length));
			const FGuid* Existing = ByRef.Find(Candidate);
			if (!Existing || *Existing == Node.NodeId)
			{
				return Candidate;
			}
		}
		return FString::Printf(TEXT("%s_%s"), *Prefix, *Node.NodeId.ToString(EGuidFormats::DigitsWithHyphens));
	}

	bool FNodeIndex::Resolve(const FString& Token, FGuid& OutNodeId, FString& OutError) const
	{
		if (Token.IsEmpty())
		{
			OutError = TEXT("No node given. Address a node by the ref a read reported (e.g. 'WavePlayer_3f2a'), ")
				TEXT("by its id, or by a graph input/output name.");
			return false;
		}

		if (const FGuid* Found = ByRef.Find(Token))
		{
			OutNodeId = *Found;
			return true;
		}

		FGuid Parsed;
		const bool bParsed = FGuid::Parse(Token, Parsed);
		if (bParsed && NodeIndexById.Contains(Parsed))
		{
			OutNodeId = Parsed;
			return true;
		}

		// Separate message because the recovery differs: every other miss is a bad name the caller
		// can correct from the ref list.
		if (bParsed && !Parsed.IsValid())
		{
			OutError = TEXT("Node id is a zero GUID. A previous tool call returned an invalid node handle ")
				TEXT("that got threaded forward -- almost always from an engine-side failure that surfaced ")
				TEXT("as a warning instead of an error. Do not retry with this handle. Re-check the tool ")
				TEXT("that produced it and rediscover the node you actually want.");
			return false;
		}

		// Graph members added since the index was built.
		if (Builder)
		{
			EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
			FMetaSoundNodeHandle Handle = Builder->FindGraphInputNode(FName(*Token), Result);
			if (Result != EMetaSoundBuilderResult::Succeeded)
			{
				Handle = Builder->FindGraphOutputNode(FName(*Token), Result);
			}
			if (Result == EMetaSoundBuilderResult::Succeeded)
			{
				OutNodeId = Library::GetNodeHandleId(Handle);
				return true;
			}
		}

		TArray<FString> Known;
		ByRef.GenerateKeyArray(Known);
		Known.Sort();

		const int32 ShownCount = FMath::Min(Known.Num(), 20);
		FString Shown = FString::Join(TArrayView<const FString>(Known.GetData(), ShownCount), TEXT(", "));
		if (Known.Num() > ShownCount)
		{
			Shown += TEXT(", ...");
		}

		OutError = FString::Printf(
			TEXT("No node '%s' on this graph. Known refs: %s. An id or a graph input/output name works too."),
			*Token, Shown.IsEmpty() ? TEXT("(none)") : *Shown);
		return false;
	}

	bool ResolveInputPin(UMetaSoundBuilderBase* Builder, const FGuid& NodeId, FName PinName,
		FMetaSoundBuilderNodeInputHandle& OutHandle, FName& OutPinName, FString& OutError)
	{
		const FMetaSoundNodeHandle NodeHandle = Library::MakeNodeHandle(NodeId);

		// The build page, matching FindNodeInputByName below. Which pins exist comes from the node
		// itself, since a node whose class does not resolve still declares them; the class is read
		// only to put descriptions in an error.
		const FGuid BuildPageId = Library::GetBuildPageId(Builder);

		TArray<FMetaSoundToolsetInstancePin> Inputs;
		TArray<FMetaSoundToolsetInstancePin> Outputs;
		Library::GetNodeInstancePins(Builder, NodeId, BuildPageId, Inputs, Outputs);

		OutPinName = PinName;
		if (PinName.IsNone())
		{
			if (Inputs.Num() != 1)
			{
				OutError = FString::Printf(TEXT("node has %d input pins, so one must be named. Available: %s."),
					Inputs.Num(), *Private::SummarizePins(Inputs,
						Library::GetClassInterfaceForNode(Builder, NodeId, BuildPageId).Inputs));
				return false;
			}
			OutPinName = Inputs[0].Name;
		}

		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		OutHandle = Builder->FindNodeInputByName(NodeHandle, OutPinName, Result);
		if (Result != EMetaSoundBuilderResult::Succeeded)
		{
			OutError = FString::Printf(TEXT("no input pin '%s' on that node. Available inputs: %s."),
				*OutPinName.ToString(), *Private::SummarizePins(Inputs,
					Library::GetClassInterfaceForNode(Builder, NodeId, BuildPageId).Inputs));
			return false;
		}
		return true;
	}

	bool ResolveOutputPin(UMetaSoundBuilderBase* Builder, const FGuid& NodeId, FName PinName,
		FMetaSoundBuilderNodeOutputHandle& OutHandle, FName& OutPinName, FString& OutError)
	{
		const FMetaSoundNodeHandle NodeHandle = Library::MakeNodeHandle(NodeId);

		// The build page, matching FindNodeOutputByName below; see ResolveInputPin.
		const FGuid BuildPageId = Library::GetBuildPageId(Builder);

		TArray<FMetaSoundToolsetInstancePin> Inputs;
		TArray<FMetaSoundToolsetInstancePin> Outputs;
		Library::GetNodeInstancePins(Builder, NodeId, BuildPageId, Inputs, Outputs);

		OutPinName = PinName;
		if (PinName.IsNone())
		{
			if (Outputs.Num() != 1)
			{
				OutError = FString::Printf(TEXT("node has %d output pins, so one must be named. Available: %s."),
					Outputs.Num(), *Private::SummarizePins(Outputs,
						Library::GetClassInterfaceForNode(Builder, NodeId, BuildPageId).Outputs));
				return false;
			}
			OutPinName = Outputs[0].Name;
		}

		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		OutHandle = Builder->FindNodeOutputByName(NodeHandle, OutPinName, Result);
		if (Result != EMetaSoundBuilderResult::Succeeded)
		{
			OutError = FString::Printf(TEXT("no output pin '%s' on that node. Available outputs: %s."),
				*OutPinName.ToString(), *Private::SummarizePins(Outputs,
					Library::GetClassInterfaceForNode(Builder, NodeId, BuildPageId).Outputs));
			return false;
		}
		return true;
	}

	FName PinTypeOnNode(UMetaSoundBuilderBase* Builder, const FGuid& NodeId, FName PinName, bool bIsOutput)
	{
		// The node's own pins, not the class's: a wildcard pin reports the type it resolved to.
		TArray<FMetaSoundToolsetInstancePin> Inputs;
		TArray<FMetaSoundToolsetInstancePin> Outputs;
		Library::GetNodeInstancePins(Builder, NodeId, Library::GetBuildPageId(Builder), Inputs, Outputs);

		for (const FMetaSoundToolsetInstancePin& Pin : bIsOutput ? Outputs : Inputs)
		{
			if (Pin.Name == PinName)
			{
				return Pin.TypeName;
			}
		}
		return TEXT("unknown");
	}

	bool CheckNotPreset(UMetaSoundBuilderBase* Builder, const FString& BuilderName, const FString& Operation)
	{
		if (!Builder->IsPreset())
		{
			return true;
		}

		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Cannot %s on preset builder '%s'. Presets inherit topology from their parent MetaSound ")
			TEXT("and are structurally read-only -- only graph-input defaults can be overridden via ")
			TEXT("SetDefaults. If the user needs topology changes, create a non-preset Source or Patch ")
			TEXT("builder instead of a preset."),
			*Operation, *BuilderName));
		return false;
	}

	FMetaSoundToolsetBatchReport MakeBatchReport(UMetaSoundBuilderBase* Builder, FName BuilderName, int32 Applied,
		TArray<FString> Errors, TArray<FMetaSoundToolsetNode> Nodes)
	{
		if (Builder && !Nodes.IsEmpty())
		{
			// A new node carries no location, and the editor builds its graph view from stored
			// locations, so without this it never appears -- not even after reopening the asset.
			Library::PlaceUnpositionedNodes(Builder);
		}

		if (Builder && Applied > 0)
		{
			if (UMetaSoundToolsetSubsystem* Subsystem = UMetaSoundToolsetSubsystem::Get())
			{
				Subsystem->MarkDirty(BuilderName);
			}
			// An open editor's graph view rebuilds only on a registration event. No-ops when closed.
			Library::RefreshEditorGraph(Builder);
		}

		FMetaSoundToolsetBatchReport Report;
		Report.bOk = Errors.IsEmpty();
		Report.Applied = Applied;
		// Read here, not passed in: a caller that had to report its own page would forget.
		Report.BuildPage = Builder ? Library::GetPageName(Library::GetBuildPageId(Builder)) : NAME_None;
		Report.Errors = MoveTemp(Errors);
		Report.Nodes = MoveTemp(Nodes);
		return Report;
	}

	namespace Private
	{
		/** "Default, Mobile" for an error message, with unnamed pages shown as their raw id. */
		static FString SummarizePages(UMetaSoundBuilderBase* Builder)
		{
			TArray<FString> Labels;
			for (const FMetaSoundToolsetPageInfo& Page : Library::GetGraphPages(Builder))
			{
				Labels.Add(Page.Page.IsNone() ? Page.PageId : Page.Page.ToString());
			}
			return Labels.IsEmpty() ? TEXT("(none)") : FString::Join(Labels, TEXT(", "));
		}
	}

	bool ResolvePageOnAsset(UMetaSoundBuilderBase* Builder, const FString& Page, FGuid& OutPageId,
		FString& OutError)
	{
		if (!Builder)
		{
			OutError = TEXT("No builder.");
			return false;
		}

		if (Page.IsEmpty())
		{
			OutPageId = Library::GetBuildPageId(Builder);
			return true;
		}

		// GUID before name: a name never parses as a GUID, so the order is free.
		FGuid Parsed;
		if (FGuid::Parse(Page, Parsed))
		{
			OutPageId = Parsed;
		}
		else if (const FGuid* Found = Library::FindPageIdByName(FName(*Page)))
		{
			OutPageId = *Found;
		}
		else
		{
			OutError = FString::Printf(
				TEXT("No project page named '%s'. Call FindRegisteredPages for the declared set. Pages ")
				TEXT("on this asset: %s."),
				*Page, *Private::SummarizePages(Builder));
			return false;
		}

		if (!Library::AssetCarriesPage(Builder, OutPageId))
		{
			OutError = FString::Printf(
				TEXT("Page '%s' is declared by the project but this asset does not carry it. Call ")
				TEXT("AddGraphPage to adopt it. Pages on this asset: %s."),
				*Page, *Private::SummarizePages(Builder));
			return false;
		}
		return true;
	}

	bool ResolveProjectPage(const FString& Page, FGuid& OutPageId, FString& OutError)
	{
		if (Page.IsEmpty())
		{
			OutError = TEXT("No page named. This tool needs a page the asset does not carry yet, so there ")
				TEXT("is no build page to fall back on. Call FindRegisteredPages for the declared set.");
			return false;
		}

		const FGuid* Found = Library::FindPageIdByName(FName(*Page));
		if (!Found)
		{
			OutError = FString::Printf(
				TEXT("No project page named '%s'. Call FindRegisteredPages for the declared set. A page ")
				TEXT("must be declared in MetaSound settings before an asset can carry it."),
				*Page);
			return false;
		}

		OutPageId = *Found;
		return true;
	}

	bool CheckPageIsBuildPage(UMetaSoundBuilderBase* Builder, const FString& BuilderName, const FString& Page)
	{
		if (Page.IsEmpty() || !Builder)
		{
			return true;
		}

		FGuid PageId;
		FString Error;
		if (!ResolvePageOnAsset(Builder, Page, PageId, Error))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), *BuilderName, *Error));
			return false;
		}

		const FGuid BuildPageId = Library::GetBuildPageId(Builder);
		if (PageId == BuildPageId)
		{
			return true;
		}

		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Builder '%s' targets page '%s', not '%s'. Nothing was changed. Call SetBuildPage to ")
			TEXT("move the builder, then retry -- this tool will not switch pages for you, because the ")
			TEXT("builder is shared with the MetaSound editor and the switch would outlive this call."),
			*BuilderName, *Library::GetPageName(BuildPageId).ToString(), *Page));
		return false;
	}

	bool IsRestrictedMode()
	{
		const Metasound::Editor::IMetasoundEditorModule* EditorModule =
			FModuleManager::GetModulePtr<Metasound::Editor::IMetasoundEditorModule>(
				Metasound::Editor::IMetasoundEditorModule::ModuleName);
		return EditorModule && EditorModule->IsRestrictedMode();
	}

	UMetaSoundBuilderBase* FindBuilderOrRaise(const FString& BuilderName)
	{
		UMetaSoundBuilderSubsystem* Subsystem = GEngine ? GEngine->GetEngineSubsystem<UMetaSoundBuilderSubsystem>() : nullptr;
		if (!Subsystem)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("The MetaSound builder subsystem is unavailable."));
			return nullptr;
		}

		UMetaSoundBuilderBase* Builder = Subsystem->FindBuilder(FName(*BuilderName));
		if (!Builder)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("No MetaSound builder registered under name '%s'. Call CreateSourceBuilder or ")
				TEXT("CreatePatchBuilder first."),
				*BuilderName));
		}
		return Builder;
	}

	/**
	 * Everything a document carries except its nodes, plus the node listing both shapes start from.
	 * Split out so naming the nodes and detailing them share one projection.
	 */
	static void BuildDocumentBase(UMetaSoundBuilderBase* Builder, FName BuilderName, const FGuid& PageId,
		const FNodeIndex& Index, FMetaSoundToolsetDocumentBase& Graph)
	{
		TMap<FName, FString> DefaultsByInput;
		for (const FMetaSoundToolsetDefaultInfo& Entry : Library::GetGraphInputDefaults(Builder, PageId))
		{
			DefaultsByInput.Add(Entry.Pin, Entry.Value);
		}

		Graph.BuilderName = BuilderName;
		Graph.bIsPreset = Builder->IsPreset();
		Graph.Interfaces = Library::GetBuilderInterfaces(Builder);

		// Named even on a single-page asset: an agent never told its page cannot tell it is wrong.
		for (const FMetaSoundToolsetPageInfo& Page : Library::GetGraphPages(Builder))
		{
			Graph.Pages.Add(Page.Page);
			if (Page.bIsBuildPage)
			{
				Graph.BuildPage = Page.Page;
			}
		}

		Graph.Inputs = Library::GetGraphInputs(Builder);
		for (FMetaSoundToolsetGraphMember& Input : Graph.Inputs)
		{
			if (const FString* Default = DefaultsByInput.Find(Input.Name))
			{
				Input.Default = *Default;
			}
		}

		Graph.Outputs = Library::GetGraphOutputs(Builder);
		Graph.Variables = Library::GetGraphVariables(Builder, PageId);

		TMap<FGuid, FString> RefById;
		RefById.Reserve(Index.GetNodes().Num());
		for (const FMetaSoundToolsetNode& Node : Index.GetNodes())
		{
			RefById.Add(Node.NodeId, Node.Ref);
		}

		// Edges come back addressed by id; report them by ref so a read can be replayed.
		Graph.Connections = Library::GetAllEdges(Builder, PageId);
		for (FMetaSoundToolsetConnection& Connection : Graph.Connections)
		{
			FGuid FromId;
			if (FGuid::Parse(Connection.FromNode, FromId))
			{
				if (const FString* Ref = RefById.Find(FromId))
				{
					Connection.FromNode = *Ref;
				}
			}

			FGuid ToId;
			if (FGuid::Parse(Connection.ToNode, ToId))
			{
				if (const FString* Ref = RefById.Find(ToId))
				{
					Connection.ToNode = *Ref;
				}
			}
		}
	}

	FMetaSoundToolsetDocument BuildGraphRecord(UMetaSoundBuilderBase* Builder, FName BuilderName, const FGuid& PageId)
	{
		FMetaSoundToolsetDocument Graph;
		if (!Builder)
		{
			return Graph;
		}

		const FNodeIndex Index(Builder, PageId);
		BuildDocumentBase(Builder, BuilderName, PageId, Index, Graph);
		Graph.Nodes = Index.GetNodes();
		return Graph;
	}

	FMetaSoundToolsetDocumentDetails BuildGraphDetails(UMetaSoundBuilderBase* Builder, FName BuilderName,
		const FGuid& PageId)
	{
		FMetaSoundToolsetDocumentDetails Graph;
		if (!Builder)
		{
			return Graph;
		}

		const FNodeIndex Index(Builder, PageId);
		BuildDocumentBase(Builder, BuilderName, PageId, Index, Graph);
		Graph.Nodes = Library::GetNodeInstances(Builder, PageId, Index.GetNodes());
		return Graph;
	}

} // namespace UE::MetaSoundToolset
