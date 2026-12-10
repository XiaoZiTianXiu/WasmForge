// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "IAssetTools.h"
#include "MetasoundAssetBase.h"
#include "MetasoundBuilderBase.h"
#include "MetasoundBuilderSubsystem.h"
#include "MetasoundDocumentBuilderRegistry.h"
#include "MetasoundDocumentInterface.h"
#include "MetasoundEditorModule.h"
#include "MetasoundEditorSettings.h"
#include "MetasoundEditorSubsystem.h"
#include "MetasoundFrontendDataTypeRegistry.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendLiteral.h"
#include "MetasoundFrontendNodeClassRegistry.h"
#include "MetasoundSettings.h"
#include "MetasoundSource.h"
#include "MetasoundUObjectRegistry.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/PerPlatformProperties.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

BEGIN_DEFINE_SPEC(
	FMetaSoundEditorSubsystemAssetSpec,
	TEXT("Audio.Editor.MetaSoundEditorSubsystem.Asset"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	const FName InputName = "Gain";
	const FName LowPage = "AssetTestLow";
	const FName HighPage = "AssetTestHigh";
	const FName Android = "Android";

	TStrongObjectPtr<UPackage> Package;
	TStrongObjectPtr<UObject> MetaSound;
	TArray<FMetaSoundPageSettings> SavedPageSettings;

	static FMetasoundFrontendLiteral FloatLiteral(float Value)
	{
		FMetasoundFrontendLiteral Literal;
		Literal.Set(Value);
		return Literal;
	}

	static float FloatOf(const FString& Value)
	{
		return FCString::Atof(*Value);
	}

	// PageSettings and the per-page platform flags are private; set them the way the settings panel does.
	static FProperty& PageSettingsProperty()
	{
		FProperty* Property = FindFProperty<FProperty>(UMetaSoundSettings::StaticClass(), "PageSettings");
		check(Property);
		return *Property;
	}

	static TArray<FMetaSoundPageSettings>& MutablePageSettings()
	{
		return *PageSettingsProperty().ContainerPtrToValuePtr<TArray<FMetaSoundPageSettings>>(GetMutableDefault<UMetaSoundSettings>());
	}

	static FPerPlatformBool& PerPlatformFlag(FMetaSoundPageSettings& Page, FName FlagName)
	{
		FProperty* Property = FindFProperty<FProperty>(FMetaSoundPageSettings::StaticStruct(), FlagName);
		check(Property);
		return *Property->ContainerPtrToValuePtr<FPerPlatformBool>(&Page);
	}

	static void ConformPageSettings()
	{
		FPropertyChangedEvent Event(&PageSettingsProperty());
		static_cast<UObject*>(GetMutableDefault<UMetaSoundSettings>())->PostEditChangeProperty(Event);
	}

	// Project pages, in order: Default, Low, High. Android can't target Low and excludes it from cook.
	void DeclareTestPages()
	{
		TArray<FMetaSoundPageSettings>& Pages = MutablePageSettings();
		SavedPageSettings = Pages;
		Pages.Reset();

		FMetaSoundPageSettings& Low = Pages.AddDefaulted_GetRef();
		Low.UniqueId = FGuid::NewGuid();
		Low.Name = LowPage;
		PerPlatformFlag(Low, "CanTarget").PerPlatform.Add(Android, false);
		PerPlatformFlag(Low, "ExcludeFromCook").PerPlatform.Add(Android, true);

		FMetaSoundPageSettings& High = Pages.AddDefaulted_GetRef();
		High.UniqueId = FGuid::NewGuid();
		High.Name = HighPage;
		PerPlatformFlag(High, "CanTarget").PerPlatform.Add(Android, true);

		ConformPageSettings();
	}

	void RestorePageSettings()
	{
		MutablePageSettings() = MoveTemp(SavedPageSettings);
		ConformPageSettings();
	}

	void CreateSavedSource()
	{
		FMetaSoundBuilderNodeOutputHandle OnPlayOutput;
		FMetaSoundBuilderNodeInputHandle OnFinishedInput;
		TArray<FMetaSoundBuilderNodeInputHandle> AudioOutInputs;
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		UMetaSoundSourceBuilder* SourceBuilder = UMetaSoundBuilderSubsystem::GetChecked().CreateSourceBuilder(
			"MetaSoundEditorSubsystemAssetTest", OnPlayOutput, OnFinishedInput, AudioOutInputs, Result);
		if (!TestNotNull(TEXT("Source builder"), SourceBuilder))
		{
			return;
		}

		SourceBuilder->AddGraphInputNode(InputName, "Float", FloatLiteral(1.0f), Result);
		TestEqual(TEXT("Added the float input"), Result, EMetaSoundBuilderResult::Succeeded);
		constexpr bool bIsConstructorInput = true;
		SourceBuilder->AddGraphInputNode("Seed", "Int32", FMetasoundFrontendLiteral(), Result, bIsConstructorInput);
		TestEqual(TEXT("Added the constructor input"), Result, EMetaSoundBuilderResult::Succeeded);
		SourceBuilder->AddGraphOutputNode("Level", "Float", FMetasoundFrontendLiteral(), Result);
		TestEqual(TEXT("Added the output"), Result, EMetaSoundBuilderResult::Succeeded);
		SourceBuilder->AddGraphVariable("Count", "Int32", FMetasoundFrontendLiteral(), Result);
		TestEqual(TEXT("Added the variable"), Result, EMetaSoundBuilderResult::Succeeded);

		// Builders are named after their asset and can outlive the previous test.
		const FName AssetName(FString::Printf(TEXT("AssetMetaSound_%s"), *FGuid::NewGuid().ToString()));
		Package.Reset(CreatePackage(*FString::Printf(TEXT("/Temp/MetaSoundEditorSubsystemAssetTest/%s"), *AssetName.ToString())));
		// AssetTools' flags; RF_Transactional lets Modify() record undo.
		MetaSound.Reset(NewObject<UMetaSoundSource>(Package.Get(), AssetName, RF_Public | RF_Standalone | RF_Transactional));

		FMetaSoundBuilderOptions Options;
		Options.Name = AssetName;
		Options.ExistingMetaSound = MetaSound.Get();
		Options.bForceUniqueClassName = true;
		Options.bAddToRegistry = true;
		SourceBuilder->Build(Options);
		TestTrue(TEXT("MetaSound is an asset"), MetaSound->IsAsset());
	}

	static void DestroySavedAsset(TStrongObjectPtr<UPackage>& AssetPackage, TStrongObjectPtr<UObject>& Asset)
	{
		using namespace Metasound::Frontend;

		if (Asset)
		{
			TScriptInterface<IMetaSoundDocumentInterface> DocInterface(Asset.Get());
			IDocumentBuilderRegistry::GetChecked().FinishBuilding(DocInterface->GetConstDocument().RootGraph.Metadata.GetClassName());
			if (FMetasoundAssetBase* AssetBase = Metasound::IMetasoundUObjectRegistry::Get().GetObjectAsAssetBase(Asset.Get()))
			{
				INodeClassRegistry::Get()->WaitForAsyncGraphRegistration(AssetBase->GetGraphRegistryKey());
				AssetBase->UnregisterGraphWithFrontend();
			}
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->MarkAsGarbage();
		}
		if (AssetPackage)
		{
			AssetPackage->MarkAsGarbage();
		}
		Asset.Reset();
		AssetPackage.Reset();
	}

	// A preset references its parent, so it goes first.
	void DestroySavedSource()
	{
		DestroySavedAsset(PresetPackage, Preset);
		DestroySavedAsset(Package, MetaSound);
	}

	// A direct C++ call has no script frame, so RaiseError only reports inside one.
	void ExpectRaise(const FString& Expected, TFunction<void()>&& Call)
	{
		constexpr int32 AtLeastOnce = 0;
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, AtLeastOnce);
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		const FString Raised = Capture.GetCapturedMessage();
		// Logged separately: the expected-message filter would swallow it in the test description.
		if (!TestTrue(TEXT("Raised the expected error"), Raised.Contains(Expected)))
		{
			AddInfo(FString::Printf(TEXT("Raised: '%s'"), *Raised));
		}
	}

	void ExpectNoRaise(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		const FString Raised = Capture.GetCapturedMessage();
		if (!TestTrue(TEXT("Raised nothing"), Raised.IsEmpty()))
		{
			AddInfo(FString::Printf(TEXT("Raised: '%s'"), *Raised));
		}
	}

	void TestDefault(const TCHAR* What, const FMetaSoundGraphInputPageDefault* Default, float ExpectedValue, FName ExpectedPage)
	{
		if (!TestNotNull(What, Default))
		{
			return;
		}
		TestEqual(FString::Printf(TEXT("%s: input"), What), Default->InputName, InputName);
		TestEqual(FString::Printf(TEXT("%s: data type"), What), Default->DataType, FName("Float"));
		TestEqual(FString::Printf(TEXT("%s: value"), What), FloatOf(Default->Value), ExpectedValue);
		TestEqual(FString::Printf(TEXT("%s: page"), What), Default->PageName, ExpectedPage);
	}

	const FMetaSoundGraphInputPageDefault* FindResolved(const TArray<FMetaSoundGraphInputPageDefault>& Defaults)
	{
		return Defaults.FindByPredicate([this](const FMetaSoundGraphInputPageDefault& Default) { return Default.InputName == InputName; });
	}

	void SetDefault(FName Page, float Value)
	{
		ExpectNoRaise([this, Page, Value]() { UMetaSoundEditorSubsystem::SetGraphInputPageDefault(MetaSound.Get(), InputName, Page, FString::SanitizeFloat(Value)); });
	}

	UMetaSoundBuilderBase& AssetBuilder()
	{
		return Metasound::Engine::FDocumentBuilderRegistry::GetChecked().FindOrBeginBuilding(*MetaSound);
	}

	TMap<FGuid, TMap<FGuid, FVector2D>> ReadLocations(FName PageName = Metasound::Frontend::DefaultPageName)
	{
		TMap<FGuid, TMap<FGuid, FVector2D>> Locations;
		const FMetaSoundPageSettings* PageSettings = GetDefault<UMetaSoundSettings>()->FindPageSettings(PageName);
		const FMetasoundFrontendGraph* Graph = PageSettings
			? AssetBuilder().GetConstBuilder().GetConstDocumentChecked().RootGraph.FindConstGraph(PageSettings->UniqueId)
			: nullptr;
		if (!Graph)
		{
			AddError(FString::Printf(TEXT("No graph for page '%s'"), *PageName.ToString()));
			return Locations;
		}
		for (const FMetasoundFrontendNode& Node : Graph->Nodes)
		{
			Locations.Add(Node.GetID(), Node.Style.Display.Locations);
		}
		return Locations;
	}

	FGuid AddSineNode()
	{
		const FMetasoundFrontendClassName SineClass(TEXT("UE"), TEXT("Sine"), TEXT("Audio"));
		const TOptional<FMetasoundFrontendClass> Class = UMetaSoundEditorSubsystem::GetConstChecked().FindOrRegisterHighestClass(SineClass);
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		const FMetaSoundNodeHandle Node = AssetBuilder().AddNodeByClassName(SineClass, Result, Class.IsSet() ? Class->Metadata.GetVersion().Major : 1);
		TestEqual(TEXT("Added the sine node"), Result, EMetaSoundBuilderResult::Succeeded);
		return Node.NodeID;
	}

	FVector2D LocationOf(const FGuid& NodeID)
	{
		const TMap<FGuid, FVector2D> Locations = ReadLocations().FindRef(NodeID);
		return Locations.IsEmpty() ? FVector2D::ZeroVector : Locations.CreateConstIterator()->Value;
	}

	// Reuses the stored location GUID: a second one empties the node's location map.
	void SetLocation(const FGuid& NodeID, const FVector2D& Location)
	{
		FMetaSoundFrontendDocumentBuilder& DocBuilder = AssetBuilder().GetBuilder();
		const FMetasoundFrontendNode* Node = DocBuilder.FindConstBuildGraphChecked().Nodes.FindByPredicate(
			[&NodeID](const FMetasoundFrontendNode& Candidate) { return Candidate.GetID() == NodeID; });
		if (!Node || Node->Style.Display.Locations.IsEmpty())
		{
			AddError(TEXT("Node to move is missing or has no location"));
			return;
		}
		const FGuid LocationGuid = Node->Style.Display.Locations.CreateConstIterator()->Key;
		DocBuilder.SetNodeLocation(NodeID, Location, &LocationGuid);
	}

	void PlaceUnplacedNodes()
	{
		ExpectNoRaise([this]() { UMetaSoundEditorSubsystem::PlaceUnplacedNodes(MetaSound.Get(), Metasound::Frontend::DefaultPageName); });
	}

	void ArrangeMetaSound()
	{
		ExpectNoRaise([this]() { UMetaSoundEditorSubsystem::ArrangeMetaSound(MetaSound.Get(), Metasound::Frontend::DefaultPageName); });
	}

	TStrongObjectPtr<UPackage> PresetPackage;
	TStrongObjectPtr<UObject> Preset;

	void CreateSavedPreset()
	{
		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		UMetaSoundSourceBuilder* PresetBuilder = UMetaSoundBuilderSubsystem::GetChecked().CreateSourcePresetBuilder(
			"MetaSoundEditorSubsystemAssetPresetTest", TScriptInterface<IMetaSoundDocumentInterface>(MetaSound.Get()), Result);
		if (!TestNotNull(TEXT("Preset builder"), PresetBuilder))
		{
			return;
		}

		const FName AssetName(FString::Printf(TEXT("AssetPreset_%s"), *FGuid::NewGuid().ToString()));
		PresetPackage.Reset(CreatePackage(*FString::Printf(TEXT("/Temp/MetaSoundEditorSubsystemAssetTest/%s"), *AssetName.ToString())));
		Preset.Reset(NewObject<UMetaSoundSource>(PresetPackage.Get(), AssetName, RF_Public | RF_Standalone | RF_Transactional));

		FMetaSoundBuilderOptions Options;
		Options.Name = AssetName;
		Options.ExistingMetaSound = Preset.Get();
		Options.bForceUniqueClassName = true;
		Options.bAddToRegistry = true;
		PresetBuilder->Build(Options);
	}

END_DEFINE_SPEC(FMetaSoundEditorSubsystemAssetSpec)

void FMetaSoundEditorSubsystemAssetSpec::Define()
{
	BeforeEach([this]()
	{
		DeclareTestPages();
		CreateSavedSource();
	});

	AfterEach([this]()
	{
		DestroySavedSource();
		RestorePageSettings();
	});

	Describe(TEXT("Members"), [this]()
	{
		It(TEXT("GetGraphInputs lists name, data type, constructor flag and interface"), [this]()
		{
			const TArray<FMetaSoundGraphMember> Inputs = UMetaSoundEditorSubsystem::GetGraphInputs(MetaSound.Get());
			const FMetaSoundGraphMember* Gain = Inputs.FindByPredicate([this](const FMetaSoundGraphMember& Member) { return Member.Name == InputName; });
			const FMetaSoundGraphMember* Seed = Inputs.FindByPredicate([](const FMetaSoundGraphMember& Member) { return Member.Name == "Seed"; });
			const FMetaSoundGraphMember* OnPlay = Inputs.FindByPredicate([](const FMetaSoundGraphMember& Member) { return Member.Name == "UE.Source.OnPlay"; });
			if (TestNotNull(TEXT("Gain listed"), Gain) && TestNotNull(TEXT("Seed listed"), Seed) && TestNotNull(TEXT("On Play listed"), OnPlay))
			{
				TestEqual(TEXT("Gain type"), Gain->DataType, FName("Float"));
				TestFalse(TEXT("Gain read every block"), Gain->bIsConstructor);
				TestTrue(TEXT("Seed read at construction"), Seed->bIsConstructor);
				TestTrue(TEXT("Authored input has no interface"), Gain->InterfaceName.IsNone());
				TestEqual(TEXT("On Play comes from the source interface"), OnPlay->InterfaceName, FName("UE.Source"));
			}
		});

		It(TEXT("GetGraphOutputs lists outputs, naming the interface each comes from"), [this]()
		{
			const TArray<FMetaSoundGraphMember> Outputs = UMetaSoundEditorSubsystem::GetGraphOutputs(MetaSound.Get());
			TestTrue(TEXT("Source interface outputs listed"), Outputs.Num() > 1);
			TestTrue(TEXT("Authored output listed"), Outputs.ContainsByPredicate([](const FMetaSoundGraphMember& Output) { return Output.Name == "Level"; }));
			for (const FMetaSoundGraphMember& Output : Outputs)
			{
				if (Output.Name == "Level")
				{
					TestEqual(TEXT("Level type"), Output.DataType, FName("Float"));
					TestTrue(TEXT("Authored output has no interface"), Output.InterfaceName.IsNone());
				}
				else
				{
					TestFalse(FString::Printf(TEXT("'%s' names its interface"), *Output.Name.ToString()), Output.InterfaceName.IsNone());
				}
			}
		});

		It(TEXT("GetGraphVariables lists the page's variables"), [this]()
		{
			const TArray<FMetaSoundGraphMember> Variables = UMetaSoundEditorSubsystem::GetGraphVariables(MetaSound.Get(), Metasound::Frontend::DefaultPageName);
			if (TestEqual(TEXT("One variable"), Variables.Num(), 1))
			{
				TestEqual(TEXT("Name"), Variables[0].Name, FName("Count"));
				TestEqual(TEXT("Type"), Variables[0].DataType, FName("Int32"));
			}
		});

		It(TEXT("GetGraphVariables raises when the page has no graph"), [this]()
		{
			ExpectRaise(FString::Printf(TEXT("has no graph for page '%s'"), *LowPage.ToString()),
				[this]() { UMetaSoundEditorSubsystem::GetGraphVariables(MetaSound.Get(), LowPage); });
		});
	});

	Describe(TEXT("Asset checks"), [this]()
	{
		It(TEXT("raise on None"), [this]()
		{
			ExpectRaise(TEXT("GetGraphInputs: MetaSound must not be None"), []() { UMetaSoundEditorSubsystem::GetGraphInputs(nullptr); });
		});

		It(TEXT("raise on an object that isn't a MetaSound"), [this]()
		{
			ExpectRaise(TEXT("not a MetaSound"), [this]() { UMetaSoundEditorSubsystem::GetGraphInputs(Package.Get()); });
		});

		It(TEXT("raise on a transient MetaSound"), [this]()
		{
			UMetaSoundPatch* Transient = NewObject<UMetaSoundPatch>(GetTransientPackage());
			ExpectRaise(TEXT("is not an asset"), [Transient]() { UMetaSoundEditorSubsystem::GetGraphInputs(Transient); });
		});
	});

	Describe(TEXT("Graph pages"), [this]()
	{
		It(TEXT("GetGraphPageNames lists Default only on a new MetaSound"), [this]()
		{
			TestEqual(TEXT("Pages"), UMetaSoundEditorSubsystem::GetGraphPageNames(MetaSound.Get()), TArray<FName>{ Metasound::Frontend::DefaultPageName });
		});

		It(TEXT("AddGraphPage adds graphs, listed in project page order"), [this]()
		{
			ExpectNoRaise([this]() { UMetaSoundEditorSubsystem::AddGraphPage(MetaSound.Get(), HighPage); });
			ExpectNoRaise([this]() { UMetaSoundEditorSubsystem::AddGraphPage(MetaSound.Get(), LowPage); });
			TestEqual(TEXT("Pages"), UMetaSoundEditorSubsystem::GetGraphPageNames(MetaSound.Get()),
				TArray<FName>{ Metasound::Frontend::DefaultPageName, LowPage, HighPage });
		});

		It(TEXT("AddGraphPage gives the new page the interface's input and output nodes"), [this]()
		{
			UMetaSoundEditorSubsystem::AddGraphPage(MetaSound.Get(), LowPage);
			const TMap<FGuid, TMap<FGuid, FVector2D>> LowNodes = ReadLocations(LowPage);
			const FMetasoundFrontendClassInterface& Interface = AssetBuilder().GetConstBuilder().GetConstDocumentChecked().RootGraph.GetDefaultInterface();
			for (const FMetasoundFrontendClassInput& Input : Interface.Inputs)
			{
				TestTrue(FString::Printf(TEXT("Low page has input '%s'"), *Input.Name.ToString()), LowNodes.Contains(Input.NodeID));
			}
			for (const FMetasoundFrontendClassOutput& Output : Interface.Outputs)
			{
				TestTrue(FString::Printf(TEXT("Low page has output '%s'"), *Output.Name.ToString()), LowNodes.Contains(Output.NodeID));
			}
		});

		It(TEXT("edits raise in restricted (preset-only) mode, reads don't"), [this]()
		{
			Metasound::Editor::IMetasoundEditorModule& EditorModule =
				FModuleManager::GetModuleChecked<Metasound::Editor::IMetasoundEditorModule>(Metasound::Editor::IMetasoundEditorModule::ModuleName);
			const bool bWasRestricted = EditorModule.IsRestrictedMode();
			EditorModule.SetRestrictedMode(true);
			ON_SCOPE_EXIT { EditorModule.SetRestrictedMode(bWasRestricted); };

			ExpectRaise(TEXT("AddGraphPage: MetaSound graphs can't be edited in restricted (preset-only) mode"),
				[this]() { UMetaSoundEditorSubsystem::AddGraphPage(MetaSound.Get(), LowPage); });
			ExpectNoRaise([this]() { UMetaSoundEditorSubsystem::GetGraphPageNames(MetaSound.Get()); });
		});

		It(TEXT("RemoveGraphPage removes a graph"), [this]()
		{
			UMetaSoundEditorSubsystem::AddGraphPage(MetaSound.Get(), LowPage);
			ExpectNoRaise([this]() { UMetaSoundEditorSubsystem::RemoveGraphPage(MetaSound.Get(), LowPage); });
			TestEqual(TEXT("Pages"), UMetaSoundEditorSubsystem::GetGraphPageNames(MetaSound.Get()), TArray<FName>{ Metasound::Frontend::DefaultPageName });
		});

		It(TEXT("AddGraphPage leaves the build page alone"), [this]()
		{
			UMetaSoundEditorSubsystem::AddGraphPage(MetaSound.Get(), LowPage);
			TestEqual(TEXT("Build page"), AssetBuilder().GetConstBuilder().GetBuildPageID(), Metasound::Frontend::DefaultPageID);
		});

		It(TEXT("AddGraphPage raises on an undeclared page"), [this]()
		{
			ExpectRaise(TEXT("AddGraphPage: 'Nowhere' is not a page declared in the MetaSound project settings"),
				[this]() { UMetaSoundEditorSubsystem::AddGraphPage(MetaSound.Get(), "Nowhere"); });
		});

		It(TEXT("AddGraphPage raises when the page already has a graph"), [this]()
		{
			ExpectRaise(TEXT("already has a graph for page 'Default'"),
				[this]() { UMetaSoundEditorSubsystem::AddGraphPage(MetaSound.Get(), Metasound::Frontend::DefaultPageName); });
		});

		It(TEXT("RemoveGraphPage raises on Default"), [this]()
		{
			ExpectRaise(TEXT("RemoveGraphPage: The Default page's graph can't be removed"),
				[this]() { UMetaSoundEditorSubsystem::RemoveGraphPage(MetaSound.Get(), Metasound::Frontend::DefaultPageName); });
		});

		It(TEXT("RemoveGraphPage raises when the page has no graph"), [this]()
		{
			ExpectRaise(FString::Printf(TEXT("has no graph for page '%s'"), *LowPage.ToString()),
				[this]() { UMetaSoundEditorSubsystem::RemoveGraphPage(MetaSound.Get(), LowPage); });
		});

		It(TEXT("AddGraphPage raises on a preset"), [this]()
		{
			CreateSavedPreset();
			ExpectRaise(TEXT("is a preset; its graph is rebuilt from its parent, so it can't be edited"), [this]() { UMetaSoundEditorSubsystem::AddGraphPage(Preset.Get(), LowPage); });
			TestEqual(TEXT("Pages"), UMetaSoundEditorSubsystem::GetGraphPageNames(Preset.Get()), TArray<FName>{ Metasound::Frontend::DefaultPageName });
		});

		It(TEXT("RemoveGraphPage raises on a preset"), [this]()
		{
			CreateSavedPreset();
			ExpectRaise(TEXT("is a preset; its graph is rebuilt from its parent, so it can't be edited"), [this]() { UMetaSoundEditorSubsystem::RemoveGraphPage(Preset.Get(), LowPage); });
		});

		It(TEXT("SetGraphInputPageDefault raises on a preset"), [this]()
		{
			CreateSavedPreset();
			ExpectRaise(TEXT("is a preset; its graph is rebuilt from its parent, so it can't be edited"),
				[this]() { UMetaSoundEditorSubsystem::SetGraphInputPageDefault(Preset.Get(), InputName, Metasound::Frontend::DefaultPageName, TEXT("1")); });
		});
	});

	Describe(TEXT("Input page defaults"), [this]()
	{
		It(TEXT("GetGraphInputPageDefaults lists the Default page on a new input"), [this]()
		{
			const TArray<FMetaSoundGraphInputPageDefault> Defaults = UMetaSoundEditorSubsystem::GetGraphInputPageDefaults(MetaSound.Get(), InputName);
			if (TestEqual(TEXT("One default"), Defaults.Num(), 1))
			{
				TestDefault(TEXT("Default"), &Defaults[0], 1.0f, Metasound::Frontend::DefaultPageName);
			}
		});

		It(TEXT("SetGraphInputPageDefault adds and overwrites, listed in project page order"), [this]()
		{
			SetDefault(HighPage, 3.0f);
			SetDefault(LowPage, 2.0f);
			SetDefault(LowPage, 2.5f);
			const TArray<FMetaSoundGraphInputPageDefault> Defaults = UMetaSoundEditorSubsystem::GetGraphInputPageDefaults(MetaSound.Get(), InputName);
			if (TestEqual(TEXT("Three defaults"), Defaults.Num(), 3))
			{
				TestDefault(TEXT("First"), &Defaults[0], 1.0f, Metasound::Frontend::DefaultPageName);
				TestDefault(TEXT("Second"), &Defaults[1], 2.5f, LowPage);
				TestDefault(TEXT("Third"), &Defaults[2], 3.0f, HighPage);
			}
		});

		It(TEXT("RemoveGraphInputPageDefault removes one page's default"), [this]()
		{
			SetDefault(LowPage, 2.0f);
			ExpectNoRaise([this]() { UMetaSoundEditorSubsystem::RemoveGraphInputPageDefault(MetaSound.Get(), InputName, LowPage); });
			TestEqual(TEXT("Defaults left"), UMetaSoundEditorSubsystem::GetGraphInputPageDefaults(MetaSound.Get(), InputName).Num(), 1);
		});

		It(TEXT("SetGraphInputPageDefault undoes in one step"), [this]()
		{
			SetDefault(LowPage, 2.0f);
			if (TestNotNull(TEXT("Editor"), GEditor))
			{
				GEditor->UndoTransaction();
			}
			TestEqual(TEXT("Defaults after undo"), UMetaSoundEditorSubsystem::GetGraphInputPageDefaults(MetaSound.Get(), InputName).Num(), 1);
		});

		It(TEXT("raise on an unknown input"), [this]()
		{
			ExpectRaise(TEXT("GetGraphInputPageDefaults: '"), [this]() { UMetaSoundEditorSubsystem::GetGraphInputPageDefaults(MetaSound.Get(), "Missing"); });
			ExpectRaise(TEXT("has no graph input 'Missing'"),
				[this]() { UMetaSoundEditorSubsystem::SetGraphInputPageDefault(MetaSound.Get(), "Missing", LowPage, TEXT("1")); });
		});

		It(TEXT("SetGraphInputPageDefault raises on an undeclared page"), [this]()
		{
			ExpectRaise(TEXT("'Nowhere' is not a page declared"),
				[this]() { UMetaSoundEditorSubsystem::SetGraphInputPageDefault(MetaSound.Get(), InputName, "Nowhere", TEXT("1")); });
		});

		It(TEXT("SetGraphInputPageDefault raises on a value the input's type can't read"), [this]()
		{
			ExpectRaise(TEXT("'loud' can't be the default of 'Gain', a Float input: expected a number"),
				[this]() { UMetaSoundEditorSubsystem::SetGraphInputPageDefault(MetaSound.Get(), InputName, LowPage, TEXT("loud")); });
		});

		It(TEXT("reads a value back as the text that sets it"), [this]()
		{
			ExpectNoRaise([this]() { UMetaSoundEditorSubsystem::SetGraphInputPageDefault(MetaSound.Get(), InputName, LowPage, TEXT("0.1")); });
			const TArray<FMetaSoundGraphInputPageDefault> Defaults = UMetaSoundEditorSubsystem::GetGraphInputPageDefaults(MetaSound.Get(), InputName);
			const FMetaSoundGraphInputPageDefault* Low = Defaults.FindByPredicate([this](const FMetaSoundGraphInputPageDefault& Default) { return Default.PageName == LowPage; });
			if (TestNotNull(TEXT("Low page default"), Low))
			{
				TestEqual(TEXT("Value text"), Low->Value, FString(TEXT("0.1")));
			}
		});

		It(TEXT("SetGraphInputPageDefault with empty text stores no value"), [this]()
		{
			ExpectNoRaise([this]() { UMetaSoundEditorSubsystem::SetGraphInputPageDefault(MetaSound.Get(), InputName, LowPage, FString()); });
			const TArray<FMetaSoundGraphInputPageDefault> Defaults = UMetaSoundEditorSubsystem::GetGraphInputPageDefaults(MetaSound.Get(), InputName);
			const FMetaSoundGraphInputPageDefault* Low = Defaults.FindByPredicate([this](const FMetaSoundGraphInputPageDefault& Default) { return Default.PageName == LowPage; });
			if (TestNotNull(TEXT("Low page default"), Low))
			{
				TestTrue(TEXT("Value empty"), Low->Value.IsEmpty());
			}
		});

		It(TEXT("SetGraphInputPageDefault raises on empty text for a type that needs a value"), [this]()
		{
			using namespace Metasound::Frontend;
			const IDataTypeRegistry& Registry = IDataTypeRegistry::Get();
			TArray<FName> DataTypes;
			Registry.GetRegisteredDataTypeNames(DataTypes);
			const FName* NeedsValueType = DataTypes.FindByPredicate([&Registry](FName DataType)
			{
				FDataTypeRegistryInfo Info;
				return Registry.GetDataTypeInfo(DataType, Info) && Info.bIsParsable && !Info.bIsDefaultParsable && !Info.bIsArrayType;
			});
			if (!NeedsValueType)
			{
				AddInfo(TEXT("No registered data type rejects an empty default; nothing to check"));
				return;
			}

			FMetasoundFrontendLiteral InitialDefault;
			InitialDefault.SetFromLiteral(Registry.CreateDefaultLiteral(*NeedsValueType));
			EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
			AssetBuilder().AddGraphInputNode("NeedsValue", *NeedsValueType, InitialDefault, Result);
			if (!TestEqual(FString::Printf(TEXT("Added a %s input"), *NeedsValueType->ToString()), Result, EMetaSoundBuilderResult::Succeeded))
			{
				return;
			}
			ExpectRaise(FString::Printf(TEXT("a %s input can't store an empty default"), *NeedsValueType->ToString()),
				[this]() { UMetaSoundEditorSubsystem::SetGraphInputPageDefault(MetaSound.Get(), "NeedsValue", LowPage, FString()); });
		});

		It(TEXT("RemoveGraphInputPageDefault raises on Default"), [this]()
		{
			ExpectRaise(TEXT("The Default page's value is what other pages fall back to"),
				[this]() { UMetaSoundEditorSubsystem::RemoveGraphInputPageDefault(MetaSound.Get(), InputName, Metasound::Frontend::DefaultPageName); });
		});

		It(TEXT("RemoveGraphInputPageDefault raises when the page stores no default"), [this]()
		{
			ExpectRaise(FString::Printf(TEXT("'Gain' stores no default on page '%s'"), *LowPage.ToString()),
				[this]() { UMetaSoundEditorSubsystem::RemoveGraphInputPageDefault(MetaSound.Get(), InputName, LowPage); });
		});
	});

	Describe(TEXT("ResolveGraphInputDefaults"), [this]()
	{
		It(TEXT("plays the target page's own default"), [this]()
		{
			SetDefault(LowPage, 2.0f);
			SetDefault(HighPage, 3.0f);
			const TArray<FMetaSoundGraphInputPageDefault> Defaults = UMetaSoundEditorSubsystem::ResolveGraphInputDefaults(
				MetaSound.Get(), HighPage, UMetasoundEditorSettings::EditorAuditionPlatform);
			TestDefault(TEXT("High"), FindResolved(Defaults), 3.0f, HighPage);
		});

		It(TEXT("falls back to the nearest earlier page with a default"), [this]()
		{
			SetDefault(LowPage, 2.0f);
			const TArray<FMetaSoundGraphInputPageDefault> Defaults = UMetaSoundEditorSubsystem::ResolveGraphInputDefaults(
				MetaSound.Get(), HighPage, UMetasoundEditorSettings::EditorAuditionPlatform);
			TestDefault(TEXT("Fallback"), FindResolved(Defaults), 2.0f, LowPage);
		});

		It(TEXT("skips a page the platform can't target and excludes from cook"), [this]()
		{
			SetDefault(LowPage, 2.0f);
			const TArray<FMetaSoundGraphInputPageDefault> Defaults = UMetaSoundEditorSubsystem::ResolveGraphInputDefaults(MetaSound.Get(), HighPage, Android);
			TestDefault(TEXT("Excluded page skipped"), FindResolved(Defaults), 1.0f, Metasound::Frontend::DefaultPageName);
		});

		It(TEXT("raises on an undeclared target page"), [this]()
		{
			ExpectRaise(TEXT("ResolveGraphInputDefaults: 'Nowhere' is not a page declared"),
				[this]() { UMetaSoundEditorSubsystem::ResolveGraphInputDefaults(MetaSound.Get(), "Nowhere", UMetasoundEditorSettings::EditorAuditionPlatform); });
		});

		It(TEXT("raises on an unknown platform"), [this]()
		{
			ExpectRaise(TEXT("'Atari' is not a platform the MetaSound page settings know"),
				[this]() { UMetaSoundEditorSubsystem::ResolveGraphInputDefaults(MetaSound.Get(), HighPage, "Atari"); });
		});
	});

	Describe(TEXT("PlaceUnplacedNodes and ArrangeMetaSound"), [this]()
	{
		It(TEXT("places a node a script added and moves nothing else"), [this]()
		{
			PlaceUnplacedNodes();
			const TMap<FGuid, TMap<FGuid, FVector2D>> Before = ReadLocations();
			const FGuid Added = AddSineNode();
			TestTrue(TEXT("Added node starts with no location"), ReadLocations().FindRef(Added).IsEmpty());

			PlaceUnplacedNodes();
			const TMap<FGuid, TMap<FGuid, FVector2D>> After = ReadLocations();
			TestFalse(TEXT("Added node placed"), After.FindRef(Added).IsEmpty());
			for (const TPair<FGuid, TMap<FGuid, FVector2D>>& Pair : Before)
			{
				TestTrue(FString::Printf(TEXT("Node %s kept its location"), *Pair.Key.ToString()), Pair.Value.OrderIndependentCompareEqual(After.FindRef(Pair.Key)));
			}
		});

		It(TEXT("marks the placed nodes modified, so an open editor redraws"), [this]()
		{
			const FGuid Added = AddSineNode();
			FMetasoundAssetBase* AssetBase = Metasound::IMetasoundUObjectRegistry::Get().GetObjectAsAssetBase(MetaSound.Get());
			if (!TestNotNull(TEXT("Asset base"), AssetBase))
			{
				return;
			}
			AssetBase->GetModifyContext().Reset();

			PlaceUnplacedNodes();
			TestTrue(TEXT("Document modified"), AssetBase->GetConstModifyContext().GetDocumentModified());
			TestTrue(TEXT("Added node modified"), AssetBase->GetConstModifyContext().GetNodeIDsModified().Contains(Added));
		});

		It(TEXT("ArrangeMetaSound moves a placed node back into the arrangement"), [this]()
		{
			const FGuid Added = AddSineNode();
			ArrangeMetaSound();
			const FVector2D Arranged = LocationOf(Added);
			const FVector2D Away(99999.0, 99999.0);
			SetLocation(Added, Away);

			PlaceUnplacedNodes();
			TestEqual(TEXT("Placed node left alone by PlaceUnplacedNodes"), LocationOf(Added), Away);
			ArrangeMetaSound();
			TestEqual(TEXT("Placed node rearranged"), LocationOf(Added), Arranged);
		});

		It(TEXT("undoes in one step"), [this]()
		{
			const FGuid Added = AddSineNode();
			PlaceUnplacedNodes();
			const FVector2D Away(99999.0, 99999.0);
			SetLocation(Added, Away);

			ArrangeMetaSound();
			TestNotEqual(TEXT("Arranged"), LocationOf(Added), Away);
			if (TestNotNull(TEXT("Editor"), GEditor))
			{
				GEditor->UndoTransaction();
			}
			TestEqual(TEXT("Location after undo"), LocationOf(Added), Away);
		});

		It(TEXT("leaves no undo entry or unsaved change when nothing needs a location"), [this]()
		{
			PlaceUnplacedNodes();
			if (!TestNotNull(TEXT("Editor"), GEditor) || !TestNotNull(TEXT("Transaction buffer"), GEditor->Trans.Get()))
			{
				return;
			}
			const int32 QueueLength = GEditor->Trans->GetQueueLength();
			Package->SetDirtyFlag(false);

			PlaceUnplacedNodes();
			TestEqual(TEXT("Undo queue length"), GEditor->Trans->GetQueueLength(), QueueLength);
			TestFalse(TEXT("Package dirty"), Package->IsDirty());
		});

		It(TEXT("PlaceUnplacedNodes edits only the named page"), [this]()
		{
			const FGuid Added = AddSineNode();
			UMetaSoundEditorSubsystem::AddGraphPage(MetaSound.Get(), LowPage);
			const TMap<FGuid, TMap<FGuid, FVector2D>> Before = ReadLocations();
			const TMap<FGuid, TMap<FGuid, FVector2D>> LowBefore = ReadLocations(LowPage);

			ExpectNoRaise([this]() { UMetaSoundEditorSubsystem::PlaceUnplacedNodes(MetaSound.Get(), LowPage); });
			const TMap<FGuid, TMap<FGuid, FVector2D>> After = ReadLocations();
			const TMap<FGuid, TMap<FGuid, FVector2D>> LowAfter = ReadLocations(LowPage);
			TestTrue(TEXT("Low page had an unplaced node"), LowBefore.Contains(Added) && LowBefore.FindRef(Added).IsEmpty());
			TestFalse(TEXT("Low page's copy placed"), LowAfter.FindRef(Added).IsEmpty());
			TestTrue(TEXT("Default page's added node still unplaced"), After.FindRef(Added).IsEmpty());
			for (const TPair<FGuid, TMap<FGuid, FVector2D>>& Pair : Before)
			{
				TestTrue(FString::Printf(TEXT("Default page node %s kept its location"), *Pair.Key.ToString()), Pair.Value.OrderIndependentCompareEqual(After.FindRef(Pair.Key)));
			}
		});

		It(TEXT("PlaceUnplacedNodes raises when the page has no graph"), [this]()
		{
			ExpectRaise(FString::Printf(TEXT("has no graph for page '%s'"), *LowPage.ToString()),
				[this]() { UMetaSoundEditorSubsystem::PlaceUnplacedNodes(MetaSound.Get(), LowPage); });
		});

		It(TEXT("PlaceUnplacedNodes raises on a preset"), [this]()
		{
			CreateSavedPreset();
			ExpectRaise(TEXT("is a preset; its graph is rebuilt from its parent, so it can't be edited"), [this]() { UMetaSoundEditorSubsystem::PlaceUnplacedNodes(Preset.Get(), Metasound::Frontend::DefaultPageName); });
		});

		It(TEXT("ArrangeMetaSound raises on a preset"), [this]()
		{
			CreateSavedPreset();
			ExpectRaise(TEXT("is a preset; its graph is rebuilt from its parent, so it can't be edited"), [this]() { UMetaSoundEditorSubsystem::ArrangeMetaSound(Preset.Get(), Metasound::Frontend::DefaultPageName); });
		});

		It(TEXT("PlaceUnplacedNodes raises on a read-only MetaSound"), [this]()
		{
			const FName PermissionOwner("MetaSoundEditorSubsystemAssetLayoutTest");
			const TSharedRef<FPathPermissionList> WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			WritableFolders->AddDenyListItem(PermissionOwner, TEXT("/Temp/MetaSoundEditorSubsystemAssetTest"));
			ON_SCOPE_EXIT { WritableFolders->UnregisterOwner(PermissionOwner); };

			ExpectRaise(TEXT("is read-only"), [this]() { UMetaSoundEditorSubsystem::PlaceUnplacedNodes(MetaSound.Get(), Metasound::Frontend::DefaultPageName); });
		});

		It(TEXT("ArrangeMetaSound raises on a read-only MetaSound"), [this]()
		{
			const FName PermissionOwner("MetaSoundEditorSubsystemAssetLayoutTest");
			const TSharedRef<FPathPermissionList> WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			WritableFolders->AddDenyListItem(PermissionOwner, TEXT("/Temp/MetaSoundEditorSubsystemAssetTest"));
			ON_SCOPE_EXIT { WritableFolders->UnregisterOwner(PermissionOwner); };

			ExpectRaise(TEXT("is read-only"), [this]() { UMetaSoundEditorSubsystem::ArrangeMetaSound(MetaSound.Get(), Metasound::Frontend::DefaultPageName); });
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
