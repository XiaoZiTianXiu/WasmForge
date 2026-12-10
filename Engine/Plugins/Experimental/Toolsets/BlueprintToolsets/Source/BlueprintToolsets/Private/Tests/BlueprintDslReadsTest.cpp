// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslDocs.h"
#include "BlueprintDslErrorCodes.h"
#include "BlueprintDslSupport.h"
#include "BlueprintDslTestBlueprint.h"
#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"

#include "Editor/Transactor.h"
#include "Factories/Factory.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/GraphDslErrorCodes.h"
#include "HAL/FileManager.h"
#include "Internationalization/Regex.h"
#include "K2Node_Literal.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ToolsetRegistry/ToolAccessMode.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslReadsTestScope
{

using namespace BlueprintDslTest;

// What UBlueprintDslToolset's reading tools return and refuse.
BEGIN_DEFINE_SPEC(FBlueprintDslReadsSpec, "GraphDsl.Blueprint.Reads", BlueprintDslTest::SpecFlags)
	FTempBlueprints Temp;
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> Errors;
	TUniquePtr<FLevelScriptFixture> LevelScript;

	UBlueprint* Make(const TCHAR* Name) { return Temp.Make(TEXT("GraphDslReads"), Name); }

	FString Diff(const FString& OldPath, const FString& NewPath)
	{
		FString Result;
		Errors->CaptureErrorsIn([&Result, &OldPath, &NewPath]()
		{
			Result = UBlueprintDslToolset::Diff(OldPath, NewPath);
		});
		return Result;
	}

	FString Diff(UBlueprint* Old, UBlueprint* New) { return Diff(Old->GetPathName(), New->GetPathName()); }

	void Write(UBlueprint& Blueprint, const FString& Doc)
	{
		const TValueOrError<UE::GraphDsl::FGraphDslResult, UE::GraphDsl::FGraphDslError> Written = WriteDoc(Blueprint, Doc);
		TestFalse(FString::Printf(TEXT("the seed document writes to %s (got: %s)"), *Blueprint.GetName(),
			Written.HasError() ? *Written.GetError().FormatForModel() : TEXT("")), Written.HasError());
	}

	UBlueprint* MakeObjectBlueprint(const TCHAR* Name)
	{
		Temp.Assets.Add(MakeUnique<UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprint>>(
			*FString::Printf(TEXT("/Temp/GraphDslReads_%s"), Name), Name,
			[this](UPackage* Package, const TCHAR* AssetName) { return Temp.Fixtures.Make(Package, AssetName, UObject::StaticClass()); }));
		return Temp.Assets.Last()->Asset;
	}

	static UEdGraph* AddMacro(UBlueprint& Blueprint, const TCHAR* Name)
	{
		UEdGraph* Macro = FBlueprintEditorUtils::CreateNewGraph(&Blueprint, FName(Name), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		FBlueprintEditorUtils::AddMacroGraph(&Blueprint, Macro, /*bIsUserCreated*/ true, /*SignatureFromClass*/ nullptr);
		return Macro;
	}

	static void AddPrintString(UEdGraph& Graph)
	{
		FGraphNodeCreator<UK2Node_CallFunction> Creator(Graph);
		UK2Node_CallFunction* Call = Creator.CreateNode(/*bSelectNewNode*/ false);
		Call->SetFromFunction(UKismetSystemLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, PrintString)));
		Creator.Finalize();
	}

	FString Read(UBlueprint* Blueprint, const FString& Scope = FString())
	{
		FString Result;
		Errors->CaptureErrorsIn([&Result, Blueprint, &Scope]()
		{
			Result = UBlueprintDslToolset::Read(Blueprint->GetPathName(), Scope).Dsl;
		});
		return Result;
	}

	FString FindReferences(const FString& AssetPath, const FString& Query)
	{
		FString Result;
		Errors->CaptureErrorsIn([&Result, &AssetPath, &Query]()
		{
			Result = UBlueprintDslToolset::FindNodeReferences(AssetPath, Query);
		});
		return Result;
	}
END_DEFINE_SPEC(FBlueprintDslReadsSpec)

void FBlueprintDslReadsSpec::Define()
{
	BeforeEach([this]()
	{
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
	});

	AfterEach([this]()
	{
		TestEqualSensitive(TEXT("no unexpected tool error"), Errors->GetException(), FString());
		Errors.Reset();
		LevelScript.Reset();
		Temp.Release();
	});

	It(TEXT("declares Read access on the reading tools and Write access on Write and Edit"), [this]()
	{
#if WITH_METADATA
		const TPair<const TCHAR*, EToolAccessMode> Expected[] =
		{
			{ TEXT("Read"), EToolAccessMode::Read },
			{ TEXT("Docs"), EToolAccessMode::Read },
			{ TEXT("Schema"), EToolAccessMode::Read },
			{ TEXT("Diff"), EToolAccessMode::Read },
			{ TEXT("FindNodeReferences"), EToolAccessMode::Read },
			{ TEXT("Write"), EToolAccessMode::Write },
			{ TEXT("Edit"), EToolAccessMode::Write },
		};
		for (const TPair<const TCHAR*, EToolAccessMode>& Tool : Expected)
		{
			const UFunction* Function = UBlueprintDslToolset::StaticClass()->FindFunctionByName(Tool.Key);
			if (!TestNotNull(FString::Printf(TEXT("%s is a tool function"), Tool.Key), Function))
			{
				continue;
			}
			TestEqual(FString::Printf(TEXT("%s access mode"), Tool.Key),
				FString(UE::ToolsetRegistry::ToAccessModeString(UToolsetDefinition::GetFunctionAccessMode(Function))),
				FString(UE::ToolsetRegistry::ToAccessModeString(Tool.Value)));
		}
#else
		AddInfo(TEXT("Function metadata is not compiled into this build; skipped."));
#endif
	});

	It(TEXT("refuses a map path in Diff and FindNodeReferences with the path of its Level Blueprint"), [this]()
	{
		LevelScript = MakeUnique<FLevelScriptFixture>();
		const FString WorldPath = LevelScript->World->GetPathName();
		const FString OtherPath = Make(TEXT("MapOther"))->GetPathName();
		const FString Expected = FString::Printf(TEXT("is a map; its Level Blueprint is at '%s'."), *LevelScript->Blueprint->GetPathName());
		auto ExpectRefusal = [this, &Expected](const TCHAR* What, TFunctionRef<void()> Call)
		{
			Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
			Call();
			// The assertion texts leave the refusal out: the expected-error pattern would swallow a failure quoting it.
			const FString Message = Errors->GetException();
			AddInfo(FString::Printf(TEXT("%s refusal: %s"), What, *Message));
			TestTrue(FString::Printf(TEXT("%s is refused as wrong-asset-class"), What),
				Message.Contains(FName(UE::GraphDsl::ErrorCodes::WrongAssetClass).ToString(), ESearchCase::CaseSensitive));
			TestTrue(FString::Printf(TEXT("%s names the Level Blueprint path"), What), Message.Contains(Expected, ESearchCase::CaseSensitive));
		};

		AddExpectedErrorPlain(TEXT("its Level Blueprint is at"), EAutomationExpectedErrorFlags::Contains, -1);
		ExpectRefusal(TEXT("Diff from a map"), [this, &WorldPath, &OtherPath]() { Diff(WorldPath, OtherPath); });
		ExpectRefusal(TEXT("Diff to a map"), [this, &WorldPath, &OtherPath]() { Diff(OtherPath, WorldPath); });
		ExpectRefusal(TEXT("FindNodeReferences on a map"), [this, &WorldPath]() { FindReferences(WorldPath, TEXT("print")); });
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
	});

	It(TEXT("searches another event graph page in FindNodeReferences when the main event graph is not served"), [this]()
	{
		UBlueprint* Blueprint = Make(TEXT("FilteredMain"));
		UEdGraph* MainPage = FBlueprintEditorUtils::FindEventGraph(Blueprint);
		if (!TestNotNull(TEXT("the Blueprint has a main event graph"), MainPage))
		{
			return;
		}
		check(MainPage);
		// A schema the Blueprint Graph DSL does not serve filters the main page out.
		MainPage->Schema = UBlueprintDslNonScriptTestSchema::StaticClass();
		ON_SCOPE_EXIT { MainPage->Schema = UEdGraphSchema_K2::StaticClass(); };
		UEdGraph* SecondPage = FBlueprintEditorUtils::CreateNewGraph(
			Blueprint, TEXT("SecondPage"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		FBlueprintEditorUtils::AddUbergraphPage(Blueprint, SecondPage);

		// Delay is latent, so a function graph's palette, the construction script's included, leaves it out.
		const FString Result = FindReferences(Blueprint->GetPathName(), TEXT("delay"));
		TestTrue(FString::Printf(TEXT("the event page's Delay is offered (got: %s)"), *Result),
			Result.Contains(TEXT("`KismetSystemLibrary.Delay`"), ESearchCase::CaseSensitive));
	});

	It(TEXT("names only the graph it refuses for a level actor reference"), [this]()
	{
		LevelScript = MakeUnique<FLevelScriptFixture>();
		const UE::BlueprintDsl::Private::FScopedOpenLevelOverride OpenLevel(LevelScript->World->PersistentLevel);
		ClearEventGraphs(*LevelScript->Blueprint);
		UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(LevelScript->Blueprint);
		if (!TestNotNull(TEXT("the Level Blueprint has an event graph"), EventGraph))
		{
			return;
		}
		check(EventGraph);
		FGraphNodeCreator<UK2Node_Literal> Creator(*EventGraph);
		UK2Node_Literal* Literal = Creator.CreateNode(/*bSelectNewNode*/ false);
		Literal->SetObjectRef(LevelScript->Actor);
		Creator.Finalize();

		AddExpectedErrorPlain(TEXT("Level actor references"), EAutomationExpectedErrorFlags::Contains, -1);
		const FString Path = LevelScript->Blueprint->GetPathName();
		Errors->CaptureErrorsIn([&Path]() { UBlueprintDslToolset::Read(Path); });
		// The assertion texts leave the refusal out: the expected-error pattern would swallow a failure quoting it.
		const FString Message = Errors->GetException();
		AddInfo(FString::Printf(TEXT("Refusal: %s"), *Message));
		TestTrue(TEXT("the read is refused as level-actor-reference"),
			Message.Contains(FName(UE::GraphDsl::BlueprintDsl::ErrorCodes::LevelActorReference).ToString(), ESearchCase::CaseSensitive));
		TestTrue(TEXT("the refusal names the one graph to edit"),
			Message.Contains(FString::Printf(TEXT("edit graph \"%s\" in the Blueprint editor"), *EventGraph->GetName()), ESearchCase::CaseSensitive));
		TestFalse(TEXT("the refusal speaks of no other graphs"), Message.Contains(TEXT("these graphs")));
		Errors = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
	});

	Describe(TEXT("Diff"), [this]()
	{
		It(TEXT("shows a change made only in a macro graph"), [this]()
		{
			UBlueprint* Old = Make(TEXT("MacroOld"));
			UBlueprint* New = Make(TEXT("MacroNew"));
			AddMacro(*Old, TEXT("DiffMacro"));
			UEdGraph* NewMacro = AddMacro(*New, TEXT("DiffMacro"));
			TestEqualSensitive(TEXT("matching macros diff empty"), Diff(Old, New), FString());

			AddPrintString(*NewMacro);
			const FString Changed = Diff(Old, New);
			TestTrue(FString::Printf(TEXT("the changed macro is named (got: %s)"), *Changed), Changed.Contains(TEXT("macro DiffMacro\n"), ESearchCase::CaseSensitive));
			TestTrue(FString::Printf(TEXT("the added node is shown (got: %s)"), *Changed), Changed.Contains(TEXT("Print"), ESearchCase::CaseSensitive));

			AddMacro(*New, TEXT("NewOnlyMacro"));
			const FString Added = Diff(Old, New);
			TestTrue(FString::Printf(TEXT("a macro only one side has is named (got: %s)"), *Added), Added.Contains(TEXT("macro NewOnlyMacro\n"), ESearchCase::CaseSensitive));
		});

		It(TEXT("shows a string literal change in whitespace or letter case only"), [this]()
		{
			const TCHAR* const Literals[][2] =
			{
				{ TEXT("a b"), TEXT("a  b") },
				{ TEXT("hello"), TEXT("Hello") },
			};
			for (const TCHAR* const* Pair : Literals)
			{
				UBlueprint* Old = Make(TEXT("LiteralOld"));
				UBlueprint* New = Make(TEXT("LiteralNew"));
				Write(*Old, FString::Printf(TEXT("(event DoThing\n\t(KismetSystemLibrary.PrintString \"%s\"))\n"), Pair[0]));
				Write(*New, FString::Printf(TEXT("(event DoThing\n\t(KismetSystemLibrary.PrintString \"%s\"))\n"), Pair[1]));
				const FString Result = Diff(Old, New);
				TestTrue(FString::Printf(TEXT("\"%s\" to \"%s\" names the graph (got: %s)"), Pair[0], Pair[1], *Result),
					Result.Contains(TEXT("graph ") + UEdGraphSchema_K2::GN_EventGraph.ToString(), ESearchCase::CaseSensitive));
				TestTrue(FString::Printf(TEXT("\"%s\" to \"%s\" shows the old line"), Pair[0], Pair[1]),
					Result.Contains(FString::Printf(TEXT("\"%s\")"), Pair[0]), ESearchCase::CaseSensitive));
				TestTrue(FString::Printf(TEXT("\"%s\" to \"%s\" shows the new line"), Pair[0], Pair[1]),
					Result.Contains(FString::Printf(TEXT("\"%s\")"), Pair[1]), ESearchCase::CaseSensitive));
			}
		});

		It(TEXT("is empty for two matching Blueprints that are not actors"), [this]()
		{
			UBlueprint* Old = MakeObjectBlueprint(TEXT("ObjectOld"));
			UBlueprint* New = MakeObjectBlueprint(TEXT("ObjectNew"));
			Write(*Old, TEXT("(event DoThing\n\t(KismetSystemLibrary.CollectGarbage))\n"));
			Write(*New, TEXT("(event DoThing\n\t(KismetSystemLibrary.CollectGarbage))\n"));
			TestEqualSensitive(TEXT("diff"), Diff(Old, New), FString());
		});
	});

	It(TEXT("reads the graphs of a Gameplay Ability Blueprint the editor's factory creates"), [this]()
	{
		UClass* FactoryClass = FindObject<UClass>(FTopLevelAssetPath(TEXT("/Script/GameplayAbilitiesEditor"), TEXT("GameplayAbilitiesBlueprintFactory")));
		if (!FactoryClass)
		{
			AddInfo(TEXT("GameplayAbilitiesEditor is not loaded; skipped."));
			return;
		}
		UFactory* Factory = NewObject<UFactory>(GetTransientPackage(), FactoryClass);
		UClass* BlueprintClass = Factory->GetSupportedClass();
		if (!TestNotNull(TEXT("the factory names the Blueprint class it creates"), BlueprintClass))
		{
			return;
		}
		Temp.Assets.Add(MakeUnique<UE::GraphDsl::TestKit::TGraphDslAssetFixture<UBlueprint>>(
			TEXT("/Temp/GraphDslReads_GameplayAbility"), TEXT("GameplayAbility"),
			[this, Factory, BlueprintClass](UPackage* Package, const TCHAR* AssetName)
			{
				Package->ClearFlags(RF_Transient);
				UBlueprint* Created = CastChecked<UBlueprint>(Factory->FactoryCreateNew(BlueprintClass, Package,
					MakeUniqueObjectName(Package, BlueprintClass, FName(AssetName)), RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
				Temp.Fixtures.Fixtures.Add(Created);
				return Created;
			}));
		UBlueprint* Blueprint = Temp.Assets.Last()->Asset;
		TestTrue(TEXT("the toolset serves the class"), UE::BlueprintDsl::IsServedBlueprintClass(Blueprint->GetClass()));
		if (!TestEqual(TEXT("the factory gives the ability one event graph page"), Blueprint->UbergraphPages.Num(), 1))
		{
			return;
		}
		const FString PageScope = UE::GraphDsl::Names::EncodeScopeSegment(Blueprint->UbergraphPages[0]->GetName());

		Read(Blueprint);
		TestEqualSensitive(TEXT("a new ability reads"), Errors->GetException(), FString());
		Write(*Blueprint, TEXT("(event self.K2_ActivateAbility\n\t(self.K2_EndAbility))\n"));
		const FString Whole = Read(Blueprint);
		TestTrue(FString::Printf(TEXT("the whole read has the written event (got: %s)"), *Whole),
			Whole.Contains(TEXT("(event `self.K2_ActivateAbility`"), ESearchCase::CaseSensitive));
		const FString Page = Read(Blueprint, PageScope);
		TestTrue(FString::Printf(TEXT("the page read %s has the written event (got: %s)"), *PageScope, *Page),
			Page.Contains(TEXT("(event `self.K2_ActivateAbility`"), ESearchCase::CaseSensitive));
		const FString References = FindReferences(Blueprint->GetPathName(), TEXT("delay"));
		TestTrue(FString::Printf(TEXT("FindNodeReferences searches the ability page (got: %s)"), *References),
			References.Contains(TEXT("`KismetSystemLibrary.Delay`"), ESearchCase::CaseSensitive));
	});

	It(TEXT("documents the construction script and the collapsed graphs Read refuses, within 100 columns"), [this]()
	{
		const FString Docs = UBlueprintDslToolset::Docs();
		TestTrue(TEXT("the construction script's entry is named"), Docs.Contains(TEXT("(fn `UserConstructionScript`"), ESearchCase::CaseSensitive));
		TestTrue(TEXT("the collapsed graphs Read refuses are named"), Docs.Contains(TEXT("Read refuses a collapsed graph"), ESearchCase::CaseSensitive));
		TestFalse(TEXT("no promise that Read expands every collapsed graph"), Docs.Contains(TEXT("If Read expands a collapsed graph"), ESearchCase::CaseSensitive));
		TArray<FString> Lines;
		UE::GraphDsl::BlueprintDsl::UsageDocs().ParseIntoArrayLines(Lines, /*bCullEmpty*/ false);
		for (const FString& Line : Lines)
		{
			if (Line.Len() > 100)
			{
				AddError(FString::Printf(TEXT("A dialect docs line is %d columns, over 100: %s"), Line.Len(), *Line));
			}
		}
	});

	Describe(TEXT("Localization"), [this]()
	{
		It(TEXT("names the undo transactions of Write and Edit with localizable text"), [this]()
		{
			if (!GEditor || !GEditor->Trans)
			{
				AddInfo(TEXT("No editor transaction buffer; skipped."));
				return;
			}
			auto ExpectLocalizableTitle = [this](const TCHAR* What, const FString& AssetPath)
			{
				const int32 Newest = GEditor->Trans->GetQueueLength() - 1;
				const FTransaction* Transaction = Newest >= 0 ? GEditor->Trans->GetTransaction(Newest) : nullptr;
				if (!TestNotNull(FString::Printf(TEXT("%s recorded a transaction"), What), Transaction))
				{
					return;
				}
				check(Transaction);
				const FText Title = Transaction->GetContext().Title;
				TestFalse(FString::Printf(TEXT("%s's transaction title is localizable text (got: %s)"), What, *Title.ToString()), Title.IsInitializedFromString());
				TestTrue(FString::Printf(TEXT("%s's transaction title names the asset (got: %s)"), What, *Title.ToString()), Title.ToString().Contains(AssetPath));
			};

			UBlueprint* Blueprint = Make(TEXT("Transactions"));
			const FString Path = Blueprint->GetPathName();
			FGraphDslWriteResult Written;
			Errors->CaptureErrorsIn([&Written, &Path]()
			{
				Written = UBlueprintDslToolset::Write(Path, TEXT("(event DoThing\n\t(KismetSystemLibrary.PrintString \"hello\"))\n"));
			});
			ExpectLocalizableTitle(TEXT("Write"), Path);

			FGraphDslTextReplacement Replacement;
			Replacement.OldString = TEXT("\"hello\"");
			Replacement.NewString = TEXT("\"goodbye\"");
			Errors->CaptureErrorsIn([&Written, &Path, &Replacement]()
			{
				UBlueprintDslToolset::Edit(Path, { Replacement }, Written.Revision);
			});
			ExpectLocalizableTitle(TEXT("Edit"), Path);
		});

		It(TEXT("creates each string table and entry in one place in this module's source"), [this]()
		{
			// The localization gather warns on a string table or entry it finds defined twice.
			const FString SourceDir = FPaths::Combine(FPaths::EnginePluginsDir(), TEXT("Experimental/Toolsets/BlueprintToolsets/Source/BlueprintToolsets"));
			TArray<FString> Files;
			IFileManager::Get().FindFilesRecursive(Files, *SourceDir, TEXT("*.cpp"), /*Files*/ true, /*Directories*/ false);
			IFileManager::Get().FindFilesRecursive(Files, *SourceDir, TEXT("*.h"), /*Files*/ true, /*Directories*/ false, /*bClearFileNames*/ false);
			if (Files.IsEmpty())
			{
				AddInfo(FString::Printf(TEXT("No source under %s; skipped."), *SourceDir));
				return;
			}
			const FRegexPattern Tables(TEXT(R"RE(LOCTABLE_NEW\(\s*"([^"]*)")RE"));
			const FRegexPattern Entries(TEXT(R"RE(LOCTABLE_SETSTRING\(\s*"([^"]*)"\s*,\s*"([^"]*)")RE"));
			TMap<FString, TArray<FString>> Definitions;
			for (const FString& File : Files)
			{
				FString Text;
				if (!FFileHelper::LoadFileToString(Text, *File))
				{
					continue;
				}
				const FString FileName = FPaths::GetCleanFilename(File);
				FRegexMatcher TableMatcher(Tables, Text);
				while (TableMatcher.FindNext())
				{
					Definitions.FindOrAdd(FString::Printf(TEXT("string table '%s'"), *TableMatcher.GetCaptureGroup(1))).Add(FileName);
				}
				FRegexMatcher EntryMatcher(Entries, Text);
				while (EntryMatcher.FindNext())
				{
					Definitions.FindOrAdd(FString::Printf(TEXT("entry '%s' of string table '%s'"), *EntryMatcher.GetCaptureGroup(2), *EntryMatcher.GetCaptureGroup(1))).Add(FileName);
				}
			}
			for (const TPair<FString, TArray<FString>>& Definition : Definitions)
			{
				TestEqual(FString::Printf(TEXT("definitions of %s (in: %s)"), *Definition.Key, *FString::Join(Definition.Value, TEXT(", "))), Definition.Value.Num(), 1);
			}
		});
	});
}
} // namespace BlueprintDslReadsTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
