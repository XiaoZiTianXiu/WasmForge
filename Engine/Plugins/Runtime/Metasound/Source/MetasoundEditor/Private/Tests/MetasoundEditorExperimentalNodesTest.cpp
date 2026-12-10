// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/Ticker.h"
#include "CoreGlobals.h"
#include "EdGraph/EdGraphSchema.h"
#include "Editor.h"
#include "HAL/IConsoleManager.h"
#include "Metasound.h"
#include "MetasoundAssetKey.h"
#include "MetasoundBuilderSubsystem.h"
#include "MetasoundDocumentBuilderRegistry.h"
#include "MetasoundEditorGraphBuilder.h"
#include "MetasoundEditorGraphNode.h"
#include "MetasoundEditorGraphSchema.h"
#include "MetasoundEditorGraphValidation.h"
#include "MetasoundEditorModule.h"
#include "MetasoundEditorSubsystem.h"
#include "MetasoundExecutableOperator.h"
#include "MetasoundFacade.h"
#include "MetasoundFrontendRegistryKey.h"
#include "MetasoundFrontendSearchEngine.h"
#include "MetasoundNodeInterface.h"
#include "MetasoundNodeRegistrationMacro.h"
#include "MetasoundUObjectRegistry.h"
#include "Modules/ModuleManager.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace Metasound::Editor::ExperimentalNodesTestPrivate
{
	const Frontend::FModuleInfo ModuleInfo{ TEXT("Metasound"), TEXT("MetasoundEditor") };

	template<ENodeClassAccessFlags Flag>
	class TFlaggedOperator : public FNoOpOperator
	{
	public:
		static FName GetName()
		{
			return Flag == ENodeClassAccessFlags::Experimental ? FName("ExperimentalFlagged") : FName("HiddenFlagged");
		}

		static FNodeClassMetadata CreateNodeClassMetadata()
		{
			FNodeClassMetadata Metadata
			{
				FNodeClassName{ "Test", GetName(), "" },
				1, // Major Version
				0, // Minor Version
				INVTEXT("Flagged Test Node"),
				INVTEXT("Gated by au.MetaSound.Editor.ShowExperimentalNodes."),
				{}, // Author
				{}, // Prompt if missing
				{} // Default interface
			};
			EnumAddFlags(Metadata.AccessFlags, Flag);
			return Metadata;
		}

		static const FNodeClassMetadata& GetNodeInfo()
		{
			static const FNodeClassMetadata Info = CreateNodeClassMetadata();
			return Info;
		}

		static TUniquePtr<IOperator> CreateOperator(const FBuildOperatorParams& InParams, FBuildResults& OutResults)
		{
			return MakeUnique<TFlaggedOperator>();
		}

		virtual void BindInputs(FInputVertexInterfaceData& InOutVertexData) override {}
		virtual void BindOutputs(FOutputVertexInterfaceData& InOutVertexData) override {}
	};

	using FExperimentalOperator = TFlaggedOperator<ENodeClassAccessFlags::Experimental>;
	using FHiddenOperator = TFlaggedOperator<ENodeClassAccessFlags::Hidden>;
	using FExperimentalNode = TNodeFacade<FExperimentalOperator>;
	using FHiddenNode = TNodeFacade<FHiddenOperator>;

	const FName VersionedName("VersionedFlagged");

	// One class name at three major versions: 1 offered, 2 Experimental, 3 Hidden.
	template<int32 MajorVersion, ENodeClassAccessFlags Flag>
	class TVersionedOperator : public FNoOpOperator
	{
	public:
		static FNodeClassMetadata CreateNodeClassMetadata()
		{
			FNodeClassMetadata Metadata
			{
				FNodeClassName{ "Test", VersionedName, "" },
				MajorVersion,
				0, // Minor Version
				INVTEXT("Versioned Test Node"),
				INVTEXT("Each major version carries different access flags."),
				{}, // Author
				{}, // Prompt if missing
				{} // Default interface
			};
			EnumAddFlags(Metadata.AccessFlags, Flag);
			return Metadata;
		}

		static const FNodeClassMetadata& GetNodeInfo()
		{
			static const FNodeClassMetadata Info = CreateNodeClassMetadata();
			return Info;
		}

		static TUniquePtr<IOperator> CreateOperator(const FBuildOperatorParams& InParams, FBuildResults& OutResults)
		{
			return MakeUnique<TVersionedOperator>();
		}

		virtual void BindInputs(FInputVertexInterfaceData& InOutVertexData) override {}
		virtual void BindOutputs(FOutputVertexInterfaceData& InOutVertexData) override {}
	};

	using FVersionedV1Node = TNodeFacade<TVersionedOperator<1, ENodeClassAccessFlags::None>>;
	using FVersionedV2Node = TNodeFacade<TVersionedOperator<2, ENodeClassAccessFlags::Experimental>>;
	using FVersionedV3Node = TNodeFacade<TVersionedOperator<3, ENodeClassAccessFlags::Hidden>>;
}

BEGIN_DEFINE_SPEC(
	FMetasoundEditorExperimentalNodesSpec,
	TEXT("Audio.Metasound.Editor.ExperimentalNodes"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	IConsoleVariable* CVar = nullptr;
	FString OriginalValue;
	UMetaSoundEditorSubsystem* Subsystem = nullptr;
	bool bWasRestricted = false;

	Metasound::Editor::IMetasoundEditorModule& GetEditorModule() const
	{
		return FModuleManager::GetModuleChecked<Metasound::Editor::IMetasoundEditorModule>(
			Metasound::Editor::IMetasoundEditorModule::ModuleName);
	}

	/** Whether the add menus offer the experimental and the hidden test node. */
	TPair<bool, bool> GetPaletteOffers() const
	{
		using namespace Metasound;
		using namespace Metasound::Editor::ExperimentalNodesTestPrivate;

		const FMetaSoundAssetKey ExperimentalKey{ Frontend::FNodeClassRegistryKey(FExperimentalOperator::GetNodeInfo()) };
		const FMetaSoundAssetKey HiddenKey{ Frontend::FNodeClassRegistryKey(FHiddenOperator::GetNodeInfo()) };

		FGraphActionMenuBuilder Builder;
		GetDefault<UMetasoundEditorGraphSchema>()->GetPaletteActions(Builder);

		TPair<bool, bool> Offered{ false, false };
		for (int32 Index = 0; Index < Builder.GetNumActions(); ++Index)
		{
			// Without a graph the palette adds no comment action, so every action is a new-node action.
			const FMetasoundGraphSchemaAction_NewNode* Action = static_cast<const FMetasoundGraphSchemaAction_NewNode*>(Builder.GetSchemaAction(Index).Get());
			if (Action && Action->QueryResult.IsValid())
			{
				const FMetaSoundAssetKey Key = Action->QueryResult->GetAssetKey();
				Offered.Key |= Key == ExperimentalKey;
				Offered.Value |= Key == HiddenKey;
			}
		}
		return Offered;
	}

	/** Whether a search result lists the experimental and the hidden test node. */
	static TPair<bool, bool> GetSearchOffers(const UMetaSoundNodeClassSearchAsyncResult& Result)
	{
		using namespace Metasound::Editor::ExperimentalNodesTestPrivate;

		TPair<bool, bool> Offered{ false, false };
		for (const FMetaSoundNodeClassGroup& Group : Result.Value.Results)
		{
			Offered.Key |= Group.Name == FExperimentalOperator::GetName().ToString();
			Offered.Value |= Group.Name == FHiddenOperator::GetName().ToString();
		}
		return Offered;
	}

	// Asks for non-addable classes too, which must not bring gated ones back.
	UMetaSoundNodeClassSearchAsyncResult* Search() const
	{
		return Subsystem->FindNodeClasses(TEXT("Flagged"), {}, {}, /*bIncludeNonAddable*/ true, /*MaxResults*/ 0);
	}

	// Polls rather than binding OnCompleted, which is a dynamic delegate and needs a UFUNCTION target.
	void WhenComplete(UMetaSoundNodeClassSearchAsyncResult* Result, const FDoneDelegate& Done, TFunction<void(const UMetaSoundNodeClassSearchAsyncResult&)>&& Check)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Pending = TStrongObjectPtr<UMetaSoundNodeClassSearchAsyncResult>(Result), Done, Check = MoveTemp(Check)](float) -> bool
			{
				if (!Pending->bIsComplete)
				{
					return true;
				}
				Check(*Pending);
				Done.Execute();
				return false;
			}));
	}

	FString DescribeAndCaptureError(FName InName)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext([this, InName]()
		{
			Subsystem->DescribeNodeClass(FMetasoundFrontendClassName(TEXT("Test"), InName));
		});
		return Capture.GetCapturedMessage();
	}

	/** Adds the test node through the builder and checks the result and the graph agree. */
	bool AddThroughBuilder(FName InName)
	{
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		UMetaSoundPatchBuilder* Builder = UMetaSoundBuilderSubsystem::GetChecked().CreatePatchBuilder(FName(*FString::Printf(TEXT("GatedBuilder_%s"), *InName.ToString())), Result);
		if (!TestNotNull(TEXT("Patch builder"), Builder))
		{
			return false;
		}
		const TStrongObjectPtr<UMetaSoundPatchBuilder> KeepBuilder(Builder);

		const int32 NodesBefore = Builder->GetConstBuilder().GetConstDocumentChecked().RootGraph.GetConstDefaultGraph().Nodes.Num();
		const FMetaSoundNodeHandle Node = Builder->AddNodeByClassName(FMetasoundFrontendClassName(TEXT("Test"), InName), Result, 1);
		const int32 NodesAfter = Builder->GetConstBuilder().GetConstDocumentChecked().RootGraph.GetConstDefaultGraph().Nodes.Num();

		const bool bAdded = Result == EMetaSoundBuilderResult::Succeeded;
		TestEqual(*FString::Printf(TEXT("%s handle matches the result"), *InName.ToString()), Node.IsSet(), bAdded);
		TestEqual(*FString::Printf(TEXT("%s node count matches the result"), *InName.ToString()), NodesAfter, NodesBefore + (bAdded ? 1 : 0));
		return bAdded;
	}

	void ExpectRefused(FName InName)
	{
		const FString Expected = FString::Printf(TEXT("Failed to add new node by name of class 'Test.%s': Class is Hidden, or Experimental"), *InName.ToString());
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		TestFalse(*FString::Printf(TEXT("The builder refuses %s"), *InName.ToString()), AddThroughBuilder(InName));
	}

	TStrongObjectPtr<UPackage> Package;
	TStrongObjectPtr<UMetaSoundPatch> Patch;

	// The editor graph paths need a saved asset with an editor graph bound to it.
	UMetaSoundPatch* CreateSavedPatch()
	{
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		UMetaSoundPatchBuilder* SourceBuilder = UMetaSoundBuilderSubsystem::GetChecked().CreatePatchBuilder("ExperimentalNodesTestSource", Result);
		if (!TestNotNull(TEXT("Source builder"), SourceBuilder))
		{
			return nullptr;
		}

		const FName AssetName(FString::Printf(TEXT("ExperimentalNodesTest_%s"), *FGuid::NewGuid().ToString()));
		Package.Reset(CreatePackage(*FString::Printf(TEXT("/Temp/MetasoundEditorExperimentalNodesTest/%s"), *AssetName.ToString())));
		Patch.Reset(NewObject<UMetaSoundPatch>(Package.Get(), AssetName, RF_Public | RF_Standalone | RF_Transactional));

		FMetaSoundBuilderOptions Options;
		Options.Name = AssetName;
		Options.ExistingMetaSound = Patch.Get();
		Options.bForceUniqueClassName = true;
		Options.bAddToRegistry = true;
		SourceBuilder->Build(Options);

		const UMetaSoundBuilderBase& Builder = Metasound::Engine::FDocumentBuilderRegistry::GetChecked().FindOrBeginBuilding(*Patch);
		Metasound::Editor::FGraphBuilder::BindEditorGraph(Builder.GetConstBuilder());
		return Patch.Get();
	}

	void DestroySavedPatch()
	{
		using namespace Metasound::Frontend;

		if (Patch)
		{
			TScriptInterface<IMetaSoundDocumentInterface> DocInterface(Patch.Get());
			IDocumentBuilderRegistry::GetChecked().FinishBuilding(DocInterface->GetConstDocument().RootGraph.Metadata.GetClassName());
			if (FMetasoundAssetBase* AssetBase = Metasound::IMetasoundUObjectRegistry::Get().GetObjectAsAssetBase(Patch.Get()))
			{
				INodeClassRegistry::Get()->WaitForAsyncGraphRegistration(AssetBase->GetGraphRegistryKey());
				AssetBase->UnregisterGraphWithFrontend();
			}
			Patch->ClearFlags(RF_Public | RF_Standalone);
			Patch->MarkAsGarbage();
		}
		if (Package)
		{
			Package->MarkAsGarbage();
		}
		Patch.Reset();
		Package.Reset();
	}

	static FMetasoundFrontendClassMetadata FindRegisteredMetadata(FName InName, int32 InMajorVersion)
	{
		const TArray<FMetasoundFrontendClass> Classes = Metasound::Frontend::ISearchEngine::Get().FindClassesWithName({ "Test", InName, "" }, true /* bSortByVersion */);
		const FMetasoundFrontendClass* Match = Classes.FindByPredicate([InMajorVersion](const FMetasoundFrontendClass& Class)
		{
			return Class.Metadata.GetVersion().Major == InMajorVersion;
		});
		return Match ? Match->Metadata : FMetasoundFrontendClassMetadata();
	}

	void ExpectUnknown(FName InName)
	{
		const FString Expected = FString::Printf(TEXT("No registered MetaSound class 'Test.%s.'"), *InName.ToString());
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		// Expected stays out of the description: the filter above would swallow the failure.
		TestTrue(*FString::Printf(TEXT("DescribeNodeClass hides %s"), *InName.ToString()), DescribeAndCaptureError(InName).Contains(Expected));
	}

END_DEFINE_SPEC(FMetasoundEditorExperimentalNodesSpec)

void FMetasoundEditorExperimentalNodesSpec::Define()
{
	using namespace Metasound;
	using namespace Metasound::Editor::ExperimentalNodesTestPrivate;

	BeforeEach([this]()
	{
		CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("au.MetaSound.Editor.ShowExperimentalNodes"));
		TestNotNull(TEXT("au.MetaSound.Editor.ShowExperimentalNodes exists"), CVar);
		OriginalValue = CVar ? CVar->GetString() : FString();

		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UMetaSoundEditorSubsystem>() : nullptr;
		TestNotNull(TEXT("Subsystem"), Subsystem);
		bWasRestricted = GetEditorModule().IsRestrictedMode();
		GetEditorModule().SetRestrictedMode(false);

		// Registered only for this test so nothing else ever sees them.
		TestTrue(TEXT("Registered the test nodes"), Frontend::RegisterNode<FExperimentalNode>(ModuleInfo) && Frontend::RegisterNode<FHiddenNode>(ModuleInfo));
		TestTrue(TEXT("Registered the versioned test nodes"), Frontend::RegisterNode<FVersionedV1Node>(ModuleInfo)
			&& Frontend::RegisterNode<FVersionedV2Node>(ModuleInfo) && Frontend::RegisterNode<FVersionedV3Node>(ModuleInfo));
	});

	AfterEach([this]()
	{
		DestroySavedPatch();
		Frontend::UnregisterNode<FVersionedV1Node>(ModuleInfo);
		Frontend::UnregisterNode<FVersionedV2Node>(ModuleInfo);
		Frontend::UnregisterNode<FVersionedV3Node>(ModuleInfo);
		Frontend::UnregisterNode<FExperimentalNode>(ModuleInfo);
		Frontend::UnregisterNode<FHiddenNode>(ModuleInfo);
		GetEditorModule().SetRestrictedMode(bWasRestricted);
		if (CVar)
		{
			CVar->Set(*OriginalValue, ECVF_SetByCode);
		}
	});

	It(TEXT("keeps experimental nodes out of the add menus until the CVar is set, and hidden ones always"), [this]()
	{
		CVar->Set(TEXT("0"), ECVF_SetByCode);
		TPair<bool, bool> Offered = GetPaletteOffers();
		TestFalse(TEXT("CVar off hides the experimental node"), Offered.Key);
		TestFalse(TEXT("CVar off hides the hidden node"), Offered.Value);

		CVar->Set(TEXT("1"), ECVF_SetByCode);
		Offered = GetPaletteOffers();
		TestTrue(TEXT("CVar on shows the experimental node"), Offered.Key);
		TestFalse(TEXT("CVar on still hides the hidden node"), Offered.Value);
	});

	LatentIt(TEXT("keeps them out of FindNodeClasses the same way"), [this](const FDoneDelegate& Done)
	{
		CVar->Set(TEXT("0"), ECVF_SetByCode);
		WhenComplete(Search(), Done, [this](const UMetaSoundNodeClassSearchAsyncResult& Result)
		{
			// A search that errored lists nothing, which would pass the checks below for the wrong reason.
			if (!TestEqual(TEXT("First search error"), Result.Error, FString()))
			{
				return;
			}
			const TPair<bool, bool> Offered = GetSearchOffers(Result);
			TestFalse(TEXT("CVar off hides the experimental node"), Offered.Key);
			TestFalse(TEXT("CVar off hides the hidden node"), Offered.Value);

			// The listing settled above, so this one completes on return.
			CVar->Set(TEXT("1"), ECVF_SetByCode);
			const UMetaSoundNodeClassSearchAsyncResult* Shown = Search();
			if (TestTrue(TEXT("Second search complete"), Shown->bIsComplete) && TestEqual(TEXT("Second search error"), Shown->Error, FString()))
			{
				const TPair<bool, bool> ShownOffered = GetSearchOffers(*Shown);
				TestTrue(TEXT("CVar on shows the experimental node"), ShownOffered.Key);
				TestFalse(TEXT("CVar on still hides the hidden node"), ShownOffered.Value);
			}
		});
	});

	It(TEXT("keeps the builder from adding them by class name the same way"), [this]()
	{
		CVar->Set(TEXT("0"), ECVF_SetByCode);
		ExpectRefused(FExperimentalOperator::GetName());
		ExpectRefused(FHiddenOperator::GetName());

		CVar->Set(TEXT("1"), ECVF_SetByCode);
		TestTrue(TEXT("CVar on lets the builder add the experimental node"), AddThroughBuilder(FExperimentalOperator::GetName()));
		ExpectRefused(FHiddenOperator::GetName());
	});

	// Game code in PIE must build what a cooked game builds.
	It(TEXT("leaves the builder ungated for game code in PIE"), [this]()
	{
		CVar->Set(TEXT("0"), ECVF_SetByCode);
		TGuardValue<bool> PlayInEditorWorld(GIsPlayInEditorWorld, true);
		TestTrue(TEXT("PIE adds the experimental node"), AddThroughBuilder(FExperimentalOperator::GetName()));
		TestTrue(TEXT("PIE adds the hidden node"), AddThroughBuilder(FHiddenOperator::GetName()));
	});

	// Converter insertion adds through FGraphBuilder::AddExternalNode, picking the class itself.
	It(TEXT("lets the editor's own node creation add an experimental class with the CVar off"), [this]()
	{
		CVar->Set(TEXT("0"), ECVF_SetByCode);
		UMetaSoundPatch* SavedPatch = CreateSavedPatch();
		if (!SavedPatch)
		{
			return;
		}
		const FMetasoundFrontendClassMetadata Metadata = FindRegisteredMetadata(FExperimentalOperator::GetName(), 1);
		TestNotNull(TEXT("AddExternalNode adds the experimental class"), Editor::FGraphBuilder::AddExternalNode(*SavedPatch, Metadata, false));
	});

	It(TEXT("doesn't offer Update Node Class onto a gated version"), [this]()
	{
		CVar->Set(TEXT("0"), ECVF_SetByCode);
		UMetaSoundPatch* SavedPatch = CreateSavedPatch();
		if (!SavedPatch)
		{
			return;
		}
		const UMetasoundEditorGraphExternalNode* Node = Editor::FGraphBuilder::AddExternalNode(*SavedPatch, FindRegisteredMetadata(VersionedName, 1), false);
		if (!TestNotNull(TEXT("Version 1 node"), Node))
		{
			return;
		}

		TestEqual(TEXT("CVar off: no upgrade past version 1"), Node->FindHighestVersionInRegistry().Major, 1);

		CVar->Set(TEXT("1"), ECVF_SetByCode);
		TestEqual(TEXT("CVar on: upgrade to the experimental version 2, never the hidden version 3"), Node->FindHighestVersionInRegistry().Major, 2);
	});

	It(TEXT("validates nodes against offered versions only"), [this]()
	{
		CVar->Set(TEXT("0"), ECVF_SetByCode);
		UMetaSoundPatch* SavedPatch = CreateSavedPatch();
		if (!SavedPatch)
		{
			return;
		}
		UMetasoundEditorGraphExternalNode* VersionedNode = Editor::FGraphBuilder::AddExternalNode(*SavedPatch, FindRegisteredMetadata(VersionedName, 1), false);
		UMetasoundEditorGraphExternalNode* GatedNode = Editor::FGraphBuilder::AddExternalNode(*SavedPatch, FindRegisteredMetadata(FExperimentalOperator::GetName(), 1), false);
		if (!TestNotNull(TEXT("Version 1 node"), VersionedNode) || !TestNotNull(TEXT("Experimental node"), GatedNode))
		{
			return;
		}

		const FMetaSoundFrontendDocumentBuilder& DocBuilder = Engine::FDocumentBuilderRegistry::GetChecked().FindOrBeginBuilding(*SavedPatch).GetConstBuilder();
		const auto Validate = [&DocBuilder](UMetasoundEditorGraphExternalNode& Node)
		{
			Editor::FGraphNodeValidationResult Result(Node);
			Node.Validate(DocBuilder, Result);
			return Node.ErrorMsg;
		};

		TestFalse(TEXT("CVar off: no upgrade onto a gated version"), Validate(*VersionedNode).Contains(TEXT("Eligible for upgrade")));
		// Its only version is gated, so no version is offered at all.
		TestFalse(TEXT("CVar off: an all-gated node isn't reported newer than the registry"), Validate(*GatedNode).Contains(TEXT("higher than that of highest")));

		CVar->Set(TEXT("1"), ECVF_SetByCode);
		TestTrue(TEXT("CVar on: upgrade to the experimental version 2"), Validate(*VersionedNode).Contains(TEXT("Eligible for upgrade to v2.0")));
	});

	It(TEXT("keeps them out of DescribeNodeClass the same way"), [this]()
	{
		CVar->Set(TEXT("0"), ECVF_SetByCode);
		ExpectUnknown(FExperimentalOperator::GetName());
		ExpectUnknown(FHiddenOperator::GetName());

		CVar->Set(TEXT("1"), ECVF_SetByCode);
		TestEqual(TEXT("CVar on describes the experimental node"), DescribeAndCaptureError(FExperimentalOperator::GetName()), FString());
		ExpectUnknown(FHiddenOperator::GetName());
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
