// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/Find.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "Animation/AnimInstance.h"
#include "AnimationGraphSchema.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "BlueprintActionDatabase.h"
#include "BlueprintActionFilter.h"
#include "BlueprintEditorLibrary.h"
#include "BlueprintDelegateNodeSpawner.h"
#include "BlueprintEditorLibrary/BlueprintGraphPin.h"
#include "BlueprintEventNodeSpawner.h"
#include "BlueprintNodeBinder.h"
#include "BlueprintNodeSpawner.h"
#include "BlueprintReferences/BlueprintEntryFamilies.h"
#include "BlueprintReferences/BlueprintNodeReferences.h"
#include "BlueprintReferences/BlueprintPaletteIndex.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "BlueprintReferences/BlueprintReferenceNaming.h"
#include "Components/StaticMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "Editor.h"
#include "EditorSubsystem.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/TimelineTemplate.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Factories/AnimBlueprintFactory.h"
#include "Factories/BlueprintFactory.h"
#include "Factories/CurveFactory.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/InputSettings.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerInput.h"
#include "IAssetTools.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "K2Node_ActorBoundEvent.h"
#include "K2Node_AddComponent.h"
#include "K2Node_AddDelegate.h"
#include "K2Node_AnimGetter.h"
#include "K2Node_AnimNodeReference.h"
#include "K2Node_AssignDelegate.h"
#include "K2Node_BaseMCDelegate.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CallDelegate.h"
#include "K2Node_ClearDelegate.h"
#include "K2Node_CommutativeAssociativeBinaryOperator.h"
#include "K2Node_Composite.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_EnumLiteral.h"
#include "K2Node_Event.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_GeneratedBoundEvent.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_EventNodeInterface.h"
#include "K2Node_GetClassDefaults.h"
#include "K2Node_GetInputAxisValue.h"
#include "K2Node_GetSubsystem.h"
#include "K2Node_InputAction.h"
#include "K2Node_InputAxisEvent.h"
#include "K2Node_InputAxisKeyEvent.h"
#include "K2Node_InputActionEvent.h"
#include "K2Node_InputKey.h"
#include "K2Node_InputKeyEvent.h"
#include "K2Node_InputTouchEvent.h"
#include "K2Node_InputTouch.h"
#include "K2Node_InputVectorAxisEvent.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MakeArray.h"
#include "K2Node_PromotableOperator.h"
#include "K2Node_ReferenceIdentityInterface.h"
#include "K2Node_RemoveDelegate.h"
#include "K2Node_Select.h"
#include "K2Node_SpawnActorFromClass.h"
#include "K2Node_Self.h"
#include "K2Node_Switch.h"
#include "K2Node_Timeline.h"
#include "K2Node_Variable.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet/BlueprintInstancedStructLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreDelegates.h"
#include "Interfaces/IPluginManager.h"
#include "Interfaces/IProjectManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ModuleDescriptor.h"
#include "Modules/ModuleManager.h"
#include "ObjectEditorUtils.h"
#include "ProjectDescriptor.h"
#include "Misc/ScopeExit.h"
#include "Subsystems/AudioEngineSubsystem.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "Subsystems/EngineSubsystem.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "Templates/UniquePtr.h"
#include "Tests/TestAssetSandbox.h"
#include "UObject/Interface.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"

namespace UE::BlueprintReferences::Tests
{
	constexpr EAutomationTestFlags SpecFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	// Member names allow any character, which is why the Python DSL needed backticks. Real assets
	// are unlikely to use names like these, but they're allowed, so the parser has to handle them.
	const TCHAR* const HostileNames[] = {
		TEXT("Sky material"), TEXT("My.Var"), TEXT("a|b"), TEXT("tick`ed"), TEXT("  padded  "), TEXT("(paren) [bracket]"),
		TEXT("set"), TEXT("cast Pawn"), TEXT("set self.Health"),
		TEXT("self"), TEXT("parent"), TEXT("local"), TEXT("Actor"), TEXT("self.Health"),
		TEXT("Actor.K2_DestroyActor"), TEXT("KismetSystemLibrary.PrintString"),
		TEXT("/Script/Engine.Actor"), TEXT("/Game/BP_Thing.BP_Thing"),
		TEXT("Key|F5"), TEXT("Custom|Fire"), TEXT("|Token"), TEXT("Timeline|Fade"),
	};

	// Tests that pick "the first native class found" stay on engine classes, so what they find does not depend on the plugins loaded.
	bool IsEngineClass(const UClass* Class)
	{
		const FString Package = Class ? Class->GetOutermost()->GetName() : FString();
		return Package == AActor::StaticClass()->GetOutermost()->GetName() || Package == UObject::StaticClass()->GetOutermost()->GetName();
	}

	// "entry <Body>", the spelling GetNodeReference returns for an entry point.
	FString EntrySpelling(const FString& Body)
	{
		return UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Entry, Body);
	}

	// The family prefix a node class declares, asked of its class default object.
	FString FamilyOf(const UClass* NodeClass)
	{
		const IK2Node_EventNodeInterface* Defaults = NodeClass ? Cast<IK2Node_EventNodeInterface>(NodeClass->GetDefaultObject()) : nullptr;
		return Defaults ? Defaults->GetReferenceFamily() : FString();
	}

	// Spellings the grammar's own tables and the engine's symbols make, so a test never re-types what a table owns.
	FString SelfMember(const FString& Member)
	{
		return FString(UE::BlueprintReferences::SelfOwner) + UE::BlueprintReferences::MemberSeparator + Member;
	}

	FString MemberOfClass(const UClass* Owner, const TCHAR* Member)
	{
		return Owner->GetName() + UE::BlueprintReferences::MemberSeparator + Member;
	}

	FString CustomEvent(const FString& Name)
	{
		return UE::BlueprintReferences::CustomEventPrefix + Name;
	}

	FString SignatureEvent(const FString& Function, const FString& Name)
	{
		return UE::BlueprintReferences::SignatureEventPrefix + Function + UE::BlueprintReferences::PartSeparator + Name;
	}

	FString TokenOf(const UClass* NodeClass)
	{
		return UE::BlueprintReferences::Private::NodeTokenForClassName(*NodeClass);
	}

	FString StandardMacro(const FString& Name)
	{
		return FString(UE::BlueprintGraph::StandardMacrosLibraryPath) + UE::BlueprintReferences::MemberSeparator + Name;
	}

	// Our own library functions as the messages name them.
	FString CreateEntryPointName()
	{
		return GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, CreateEntryPoint).ToString();
	}

	FString CreateNodeFromReferenceName()
	{
		return GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, CreateNodeFromReference).ToString();
	}

	FString AddTimelineName()
	{
		return GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, AddTimeline).ToString();
	}

	FString AddComponentNodeName()
	{
		return GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, AddComponentNode).ToString();
	}

	FString AddFunctionGraphName()
	{
		return GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, AddFunctionGraph).ToString();
	}

	// What a key node spells for Key and the modifiers set, so no test spells a modifier word itself.
	FString KeyIdentity(const FKey& Key, bool bControl = false, bool bAlt = false, bool bShift = false, bool bCommand = false)
	{
		UK2Node_InputKey* Node = NewObject<UK2Node_InputKey>(GetTransientPackage());
		Node->InputKey = Key;
		Node->bControl = bControl;
		Node->bAlt = bAlt;
		Node->bShift = bShift;
		Node->bCommand = bCommand;
		return Node->GetReferenceIdentity();
	}

	// The same chord with its modifiers written in the opposite order.
	FString ReversedModifiers(const FString& Identity)
	{
		const FString Family = FamilyOf(UK2Node_InputKey::StaticClass());
		TArray<FString> Words;
		Identity.Mid(Family.Len()).ParseIntoArray(Words, TEXT("+"), false);
		const FString KeyName = Words.Pop();
		Algo::Reverse(Words);
		Words.Add(KeyName);
		return Family + FString::Join(Words, TEXT("+"));
	}

	// A class made by a module of the engine: one that an engine plugin owns, or a module outside any plugin that the project does not list. Sweeps over every
	// loaded class stay on those, so game modules never decide them.
	bool IsEngineModuleClass(const UClass* Class)
	{
		const FName ModuleName(*FPackageName::GetShortName(Class->GetOutermost()->GetName()));
		if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().GetModuleOwnerPlugin(ModuleName))
		{
			return Plugin->GetLoadedFrom() == EPluginLoadedFrom::Engine;
		}
		const FProjectDescriptor* Project = IProjectManager::Get().GetCurrentProject();
		return !Project || !Project->Modules.ContainsByPredicate([ModuleName](const FModuleDescriptor& Module) { return Module.Name == ModuleName; });
	}

BEGIN_DEFINE_SPEC(FBlueprintReferencesSpec, "Editor.BlueprintEditorLibrary.References", SpecFlags)
	UBlueprint* FixtureBlueprint = nullptr;
	UEdGraph* FixtureGraph = nullptr;
	FString FixtureOwnType;
	// Mounted for the whole run; each fixture's unique name keeps tests apart, and the mount is deleted as a whole in AfterAll.
	TUniquePtr<FTestAssetSandbox> Sandbox;
	UObject* NewSandboxAsset(const FString& Name, UClass* AssetClass, UFactory* Factory)
	{
		return IAssetTools::Get().CreateAsset(Name, Sandbox->Folder(), AssetClass, Factory);
	}
	// For a fixture whose asset name must differ from its package name, which CreateAsset cannot make. Register the asset once it exists so it is deleted with the others.
	UPackage* NewSandboxPackage(const TCHAR* Prefix)
	{
		return CreatePackage(*(Sandbox->Folder() / FTestAssetSandbox::UniqueName(Prefix)));
	}
	UBlueprint* NewBlueprint(const TCHAR* Prefix, UClass* ParentClass = AActor::StaticClass(), EBlueprintType BlueprintType = BPTYPE_Normal)
	{
		UBlueprintFactory* Factory = NewObject<UBlueprintFactory>();
		Factory->ParentClass = ParentClass;
		Factory->BlueprintType = BlueprintType;
		return Cast<UBlueprint>(NewSandboxAsset(FTestAssetSandbox::UniqueName(Prefix), UBlueprint::StaticClass(), Factory));
	}

	// Input settings a test changed; AfterEach puts them back. Mapping names are unique, so the project's own mappings are never touched.
	TArray<FInputActionKeyMapping> AddedActionMappings;
	TArray<FInputAxisKeyMapping> AddedAxisMappings;
	TArray<FName> DeprecatedMappingNames;
	TOptional<bool> SavedDeprecationWarnings;
	FName UniqueMappingName(const TCHAR* Prefix)
	{
		return FName(*FString::Printf(TEXT("%s_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	}
	FName AddActionMapping(const TCHAR* Prefix)
	{
		const FInputActionKeyMapping Mapping(UniqueMappingName(Prefix), EKeys::F5);
		GetMutableDefault<UInputSettings>()->AddActionMapping(Mapping, /*bForceRebuildKeymaps*/ false);
		AddedActionMappings.Add(Mapping);
		return Mapping.ActionName;
	}
	FName AddAxisMapping(const TCHAR* Prefix)
	{
		const FInputAxisKeyMapping Mapping(UniqueMappingName(Prefix), EKeys::MouseX);
		GetMutableDefault<UInputSettings>()->AddAxisMapping(Mapping, /*bForceRebuildKeymaps*/ false);
		AddedAxisMappings.Add(Mapping);
		return Mapping.AxisName;
	}
	void DeprecateMapping(FName Name)
	{
		GetMutableDefault<UInputSettings>()->SetActionMappingDeprecated(Name, true);
		DeprecatedMappingNames.Add(Name);
	}
	void SetDeprecationWarnings(bool bEnabled)
	{
		UInputSettings* Settings = GetMutableDefault<UInputSettings>();
		if (!SavedDeprecationWarnings.IsSet())
		{
			SavedDeprecationWarnings = (bool)Settings->bEnabledLegacyMappingDeprecationWarnings;
		}
		Settings->bEnabledLegacyMappingDeprecationWarnings = bEnabled;
	}
	void RestoreInputSettings()
	{
		UInputSettings* Settings = GetMutableDefault<UInputSettings>();
		const bool bMappingsChanged = !AddedActionMappings.IsEmpty() || !AddedAxisMappings.IsEmpty() || !DeprecatedMappingNames.IsEmpty() || SavedDeprecationWarnings.IsSet();
		for (const FInputActionKeyMapping& Mapping : AddedActionMappings)
		{
			Settings->RemoveActionMapping(Mapping, /*bForceRebuildKeymaps*/ false);
		}
		for (const FInputAxisKeyMapping& Mapping : AddedAxisMappings)
		{
			Settings->RemoveAxisMapping(Mapping, /*bForceRebuildKeymaps*/ false);
		}
		for (const FName Name : DeprecatedMappingNames)
		{
			Settings->SetActionMappingDeprecated(Name, false);
		}
		if (SavedDeprecationWarnings.IsSet())
		{
			Settings->bEnabledLegacyMappingDeprecationWarnings = SavedDeprecationWarnings.GetValue();
		}
		AddedActionMappings.Reset();
		AddedAxisMappings.Reset();
		DeprecatedMappingNames.Reset();
		SavedDeprecationWarnings.Reset();
		if (bMappingsChanged)
		{
			// The palette lists mappings as of its last refresh, so it is refreshed for the next test.
			FBlueprintActionDatabase::Get().RefreshClassActions(UK2Node_InputAction::StaticClass());
			FBlueprintActionDatabase::Get().RefreshClassActions(UK2Node_InputAxisEvent::StaticClass());
		}
	}
END_DEFINE_SPEC(FBlueprintReferencesSpec)

void FBlueprintReferencesSpec::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("BlueprintReferencesTest"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	AfterEach([this]()
	{
		RestoreInputSettings();
	});

	It(TEXT("wiring: creates an actor Blueprint"), [this]()
	{
		TestNotNull(TEXT("Blueprint"), NewBlueprint(TEXT("BP_RefWiring")));
	});

	Describe(TEXT("Naming"), [this]()
	{
		It(TEXT("parses an optional verb and refuses an empty body"), [this]()
		{
			using namespace UE::BlueprintReferences;
			EReferenceVerb Verb;
			FString Body, Error;
			TestTrue(TEXT("plain"), ParseReference(TEXT("KismetSystemLibrary.PrintString"), Verb, Body, Error));
			TestTrue(TEXT("plain verb"), Verb == EReferenceVerb::None);
			TestTrue(TEXT("cast"), ParseReference(TEXT("  ") + MakeReference(EReferenceVerb::Cast, APawn::StaticClass()->GetName()), Verb, Body, Error));
			TestTrue(TEXT("cast verb"), Verb == EReferenceVerb::Cast && Body == APawn::StaticClass()->GetName());
			TestTrue(TEXT("trailing whitespace is part of the body"), ParseReference(TEXT("set self.Name  "), Verb, Body, Error));
			TestEqual(TEXT("body keeps trailing spaces"), Body, FString(TEXT("self.Name  ")));
			TestFalse(TEXT("empty"), ParseReference(TEXT("   "), Verb, Body, Error));
			TestFalse(TEXT("verb only"), ParseReference(TEXT("cast "), Verb, Body, Error));
			TestTrue(TEXT("error names the verb"), Error.Contains(TEXT("cast")));
			TestFalse(TEXT("bare verb"), ParseReference(TEXT("cast"), Verb, Body, Error));
			TestTrue(TEXT("bare verb error names the verb"), Error.Contains(TEXT("cast")));
			TestEqual(TEXT("round trip"), MakeReference(EReferenceVerb::Set, TEXT("self.Health")), FString(TEXT("set self.Health")));

			const FString EntryWord = VerbWord(EReferenceVerb::Entry);
			FString Capitalized = EntryWord;
			Capitalized[0] = FChar::ToUpper(Capitalized[0]);
			TestTrue(TEXT("entry parses like a verb"), ParseReference(EntrySpelling(CustomEvent(TEXT("Fire"))), Verb, Body, Error));
			TestTrue(TEXT("entry verb and body"), Verb == EReferenceVerb::Entry && Body == CustomEvent(TEXT("Fire")));
			TestTrue(TEXT("entry is case-sensitive"), ParseReference(Capitalized + TEXT(" ") + SelfMember(TEXT("X")), Verb, Body, Error) && Verb == EReferenceVerb::None);
			TestTrue(TEXT("entry is the first word only"), ParseReference(FString(SelfOwner) + MemberSeparator + EntryWord + TEXT(" x"), Verb, Body, Error) && Verb == EReferenceVerb::None);
			TestFalse(TEXT("entry alone"), ParseReference(EntryWord, Verb, Body, Error));
			TestEqual(TEXT("entry round trip"), MakeReference(EReferenceVerb::Entry, SelfMember(TEXT("ReceiveBeginPlay"))), EntryWord + TEXT(" ") + SelfMember(TEXT("ReceiveBeginPlay")));
		});

		It(TEXT("spells native members by authored name and resolves them back"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UFunction* SetLocation = AActor::StaticClass()->FindFunctionByName(TEXT("K2_SetActorLocation"));
			if (!TestNotNull(TEXT("K2_SetActorLocation exists"), SetLocation))
			{
				return;
			}
			TestEqual(TEXT("authored name is the FName"), MemberSpelling(*SetLocation), FString(TEXT("K2_SetActorLocation")));
			FString Error;
			TestTrue(TEXT("resolves authored"), FindMemberFunction(AActor::StaticClass(), TEXT("K2_SetActorLocation"), Error) == SetLocation);
			TestNull(TEXT("display name is not resolved"), FindMemberFunction(AActor::StaticClass(), TEXT("SetActorLocation"), Error));
			TestTrue(TEXT("but the error names the reference"), Error.Contains(TEXT("Actor.K2_SetActorLocation")));
		});

		It(TEXT("spells an owner by short name, or by path when the short name is duplicated"), [this]()
		{
			using namespace UE::BlueprintReferences;
			FString Error;
			TestEqual(TEXT("short"), GetTypeReference(*UKismetSystemLibrary::StaticClass()), FString(TEXT("KismetSystemLibrary")));
			TestTrue(TEXT("resolves short"), ResolveOwnerReference(TEXT("KismetSystemLibrary"), Error) == UKismetSystemLibrary::StaticClass());
			const TSet<FString>& Duplicated = DuplicatedNativeNames(*UClass::StaticClass());
			if (Duplicated.IsEmpty())
			{
				AddInfo(TEXT("No native class name is duplicated in this build, so the path-spelling branch was not exercised."));
				return;
			}
			// The census is keyed by name, so find the real classes behind one duplicated name.
			const FString Name = *Duplicated.CreateConstIterator();
			TArray<UClass*> Duplicates;
			for (TObjectIterator<UClass> It; It; ++It)
			{
				if (It->GetName() == Name && FPackageName::IsScriptPackage(It->GetOutermost()->GetName()))
				{
					Duplicates.Add(*It);
				}
			}
			Duplicates.Sort([](const UClass& A, const UClass& B) { return A.GetPathName() < B.GetPathName(); });
			if (!TestTrue(TEXT("the census names at least two classes"), Duplicates.Num() >= 2))
			{
				return;
			}
			const UClass* Duplicate = Duplicates[0];
			const FString Path = Duplicate->GetPathName();
			TestEqual(TEXT("a duplicated short name spells by path"), GetTypeReference(*Duplicate), Path);
			TestTrue(TEXT("and the path resolves back"), ResolveOwnerReference(Path, Error) == Duplicate);
			TestNull(TEXT("an ambiguous short name refuses"), ResolveOwnerReference(Name, Error));
			TestTrue(TEXT("and lists the real paths"), Error.Contains(Path));
		});

		It(TEXT("keeps member names that look like other references intact"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefHostile"));
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			for (const TCHAR* Name : HostileNames)
			{
				const FString Getter = FString(TEXT("self.")) + Name;
				const FString Setter = FString(TEXT("set ")) + Getter;

				EReferenceVerb Verb;
				FString Body, Error, Owner, Member;
				TestTrue(FString::Printf(TEXT("getter parses: %s"), *Getter), ParseReference(Getter, Verb, Body, Error));
				TestTrue(FString::Printf(TEXT("getter has no verb: %s"), *Getter), Verb == EReferenceVerb::None);
				TestTrue(FString::Printf(TEXT("getter splits: %s"), *Getter), SplitMemberReference(Body, Owner, Member, Error));
				TestEqual(FString::Printf(TEXT("owner: %s"), *Getter), Owner, FString(SelfOwner));
				TestEqual(FString::Printf(TEXT("member verbatim: %s"), *Getter), Member, FString(Name));

				TestTrue(FString::Printf(TEXT("setter parses: %s"), *Setter), ParseReference(Setter, Verb, Body, Error));
				TestTrue(FString::Printf(TEXT("setter verb: %s"), *Setter), Verb == EReferenceVerb::Set);
				TestEqual(FString::Printf(TEXT("setter body verbatim: %s"), *Setter), Body, Getter);

				// The engine reserves "self" for every class, so no variable can carry it; parsing is still checked above.
				if (FName(Name) == UEdGraphSchema_K2::PN_Self)
				{
					TestFalse(TEXT("the engine refuses a variable named self"), FBlueprintEditorUtils::AddMemberVariable(Blueprint, FName(Name), IntType));
					continue;
				}
				// The library wrapper would rewrite '.' to '_' through FindUniqueKismetName and hide the names under test.
				if (!TestTrue(FString::Printf(TEXT("adds '%s'"), Name), FBlueprintEditorUtils::AddMemberVariable(Blueprint, FName(Name), IntType)))
				{
					continue;
				}
				TestNotNull(FString::Printf(TEXT("resolves: %s"), Name),
					FindMemberProperty(Blueprint->SkeletonGeneratedClass, Name, Error));
			}
		});

		It(TEXT("ends path owners by their own grammar"), [this]()
		{
			using namespace UE::BlueprintReferences;
			FString Owner, Member, SplitError;
			const FString ActorPath = AActor::StaticClass()->GetPathName();
			TestTrue(TEXT("script path splits"), SplitMemberReference(ActorPath + MemberSeparator + TEXT("K2_SetActorLocation"), Owner, Member, SplitError));
			TestEqual(TEXT("script owner"), Owner, ActorPath);
			TestEqual(TEXT("script member"), Member, FString(TEXT("K2_SetActorLocation")));
			TestTrue(TEXT("native member with dots"), SplitMemberReference(TEXT("Actor.My.Odd Name"), Owner, Member, SplitError));
			TestEqual(TEXT("native owner"), Owner, FString(TEXT("Actor")));
			TestEqual(TEXT("native member verbatim"), Member, FString(TEXT("My.Odd Name")));
		});

		It(TEXT("strips the _C suffix from classes only"), [this]()
		{
			using namespace UE::BlueprintReferences;
			const FString Name = FString::Printf(TEXT("Thing_%s_C"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
			UCurveFloat* Asset = Cast<UCurveFloat>(NewSandboxAsset(Name, UCurveFloat::StaticClass(), NewObject<UCurveFloatFactory>()));
			if (!TestNotNull(TEXT("the curve"), Asset))
			{
				return;
			}
			TestEqual(TEXT("a non-class asset keeps its name"), GetTypeReference(*Asset), Asset->GetOutermost()->GetName());
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefSuffix"));
			TestEqual(TEXT("a Blueprint class spells its package"), GetTypeReference(*Blueprint->GeneratedClass.Get()), Blueprint->GetOutermost()->GetName());
		});

		It(TEXT("splits an asset-path owner without loading noise or throwing"), [this]()
		{
			using namespace UE::BlueprintReferences;
			FString Owner, Member, SplitError;
			// Two dots, so both candidate owners are probed; neither exists, and the first split is kept.
			TestTrue(TEXT("splits"), SplitMemberReference(TEXT("/Game/NoSuchReferenceAsset.Inner.Member Name"), Owner, Member, SplitError));
			TestEqual(TEXT("first split owner"), Owner, FString(TEXT("/Game/NoSuchReferenceAsset")));
			TestEqual(TEXT("first split member"), Member, FString(TEXT("Inner.Member Name")));
			FString Error;
			TestNull(TEXT("the missing owner does not resolve"), ResolveOwnerReference(Owner, Error));
			TestTrue(TEXT("and the error names it"), Error.Contains(TEXT("/Game/NoSuchReferenceAsset")));
		});

		It(TEXT("resolves a Blueprint variable by its name on the skeleton"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefNaming"));
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddMemberVariable(Blueprint, TEXT("Health"), IntType);
			FString Error;
			FProperty* Property = FindMemberProperty(Blueprint->SkeletonGeneratedClass, TEXT("Health"), Error);
			TestNotNull(TEXT("found"), Property);
			TestEqual(TEXT("authored"), Property ? MemberSpelling(*Property) : FString(), FString(TEXT("Health")));
		});

		It(TEXT("looks up a member name nothing has without adding it to the name table"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefNameTable"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			if (!TestNotNull(TEXT("event graph"), Graph))
			{
				return;
			}
			check(Graph);
			// Built from a fresh guid so no earlier code can have made this name.
			const FString Unseen = TEXT("NoSuchMember") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
			const auto IsInNameTable = [&Unseen]() { return !FName(*Unseen, FNAME_Find).IsNone(); };
			if (!TestFalse(TEXT("the name starts out unknown"), IsInNameTable()))
			{
				return;
			}
			FString Error;
			TestNull(TEXT("no function"), FindMemberFunction(AActor::StaticClass(), Unseen, Error));
			TestFalse(TEXT("the function lookup leaves the name table alone"), IsInNameTable());
			TestNull(TEXT("no property"), FindMemberProperty(AActor::StaticClass(), Unseen, Error));
			TestFalse(TEXT("the property lookup leaves the name table alone"), IsInNameTable());
			for (const FString& Reference : { SelfMember(Unseen), MakeReference(EReferenceVerb::Set, SelfMember(Unseen)), MemberOfClass(AActor::StaticClass(), *Unseen) })
			{
				TestNull(FString::Printf(TEXT("'%s' creates nothing"), *Reference), CreateNodeFromReference(*Graph, Reference, FVector2D::ZeroVector, Error));
				TestTrue(FString::Printf(TEXT("the refusal of '%s' names the member"), *Reference), Error.Contains(Unseen));
				TestFalse(FString::Printf(TEXT("creating '%s' leaves the name table alone"), *Reference), IsInNameTable());
			}
		});
	});

	Describe(TEXT("PinTypeText"), [this]()
	{
		It(TEXT("round-trips basic, object, struct, enum and container types"), [this]()
		{
			const TCHAR* Cases[] = {
				TEXT("Integer"), TEXT("Boolean"), TEXT("String"), TEXT("Name"), TEXT("Text"),
				TEXT("Actor Object Reference"), TEXT("Actor Class Reference"), TEXT("Vector Structure"),
				TEXT("EEndPlayReason Enum"), TEXT("Array of Actor Object Reference"),
				TEXT("Set of Name"), TEXT("Map of Name to Integer"),
				TEXT("Integer (by ref)"), TEXT("Array of Integer (by ref)"),
			};
			for (const TCHAR* Text : Cases)
			{
				FEdGraphPinType Type;
				if (TestTrue(FString::Printf(TEXT("parses %s"), Text), UBlueprintEditorLibrary::PinTypeFromText(Text, Type)))
				{
					TestEqual(FString::Printf(TEXT("round trip %s"), Text), UBlueprintEditorLibrary::PinTypeToText(Type), FString(Text));
				}
			}
			FEdGraphPinType Unused;
			AddExpectedMessage(TEXT("PinTypeFromText"), EAutomationExpectedMessageFlags::Contains, 1);
			TestFalse(TEXT("unknown type refuses"), UBlueprintEditorLibrary::PinTypeFromText(TEXT("NoSuchType Structure"), Unused));
		});

		It(TEXT("refuses a container inside a container instead of dropping a level"), [this]()
		{
			for (const TCHAR* Text : { TEXT("Array of Array of Integer"), TEXT("Set of Array of Name"), TEXT("Map of Integer to Array of Integer"),
				TEXT("Map of Array of Integer to Name") })
			{
				FEdGraphPinType Type;
				FString Error;
				TestFalse(FString::Printf(TEXT("refuses %s"), Text), UE::BlueprintReferences::PinTypeFromText(Text, Type, Error));
				TestTrue(FString::Printf(TEXT("naming the input: %s"), Text), Error.Contains(Text));
				TestTrue(FString::Printf(TEXT("and the reason: %s"), Text), Error.Contains(TEXT("container inside a container")));
			}
		});

		It(TEXT("reports an ambiguous native struct name instead of just 'names no pin type'"), [this]()
		{
			using namespace UE::BlueprintReferences;
			const TSet<FString>& Duplicated = DuplicatedNativeNames(*UScriptStruct::StaticClass());
			if (Duplicated.IsEmpty())
			{
				AddInfo(TEXT("No native struct name is duplicated in this build, so the ambiguity message was not exercised."));
				return;
			}
			FEdGraphPinType Type;
			FString Error;
			const FString Name = *Duplicated.CreateConstIterator();
			TestFalse(TEXT("refuses"), UE::BlueprintReferences::PinTypeFromText(Name + TEXT(" Structure"), Type, Error));
			TestTrue(TEXT("keeps the prefix"), Error.Contains(TEXT("names no pin type")));
			TestTrue(TEXT("carries the resolution reason"), Error.Contains(TEXT("More than one native struct")));
		});

		It(TEXT("builds the hint for malformed asset text without loading anything"), [this]()
		{
			// Leading whitespace keeps the spelling from starting with '/', and joining its spaces for the native-name hint used to make it an asset path.
			TArray<FString> LoadedPackages;
			const FDelegateHandle Handle = FCoreDelegates::OnSyncLoadPackage.AddLambda([&LoadedPackages](const FString& PackageName) { LoadedPackages.Add(PackageName); });
			for (const TCHAR* Text : { TEXT(" /Game/PinTypeTextHintProbe/NoSuchAsset Object Reference"), TEXT("  /Game/PinTypeTextHintProbe/No Such Asset Class Reference") })
			{
				FEdGraphPinType Type;
				FString Error;
				TestFalse(FString::Printf(TEXT("refuses '%s'"), Text), UE::BlueprintReferences::PinTypeFromText(Text, Type, Error));
			}
			FCoreDelegates::OnSyncLoadPackage.Remove(Handle);
			TestEqual(FString::Printf(TEXT("no package is loaded (loaded: %s)"), *FString::Join(LoadedPackages, TEXT(", "))), LoadedPackages.Num(), 0);
		});
	});

	Describe(TEXT("GetNodeReference"), [this]()
	{
		It(TEXT("spells calls, getters, setters and casts with verbs where the DSL uses them"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefIdentity"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddMemberVariable(Blueprint, TEXT("Health"), IntType);

			UK2Node_CallFunction* Call = NewObject<UK2Node_CallFunction>(Graph);
			Call->SetFromFunction(UKismetSystemLibrary::StaticClass()->FindFunctionByName(TEXT("PrintString")));
			Graph->AddNode(Call, false, false);
			Call->AllocateDefaultPins();
			TestEqual(TEXT("call"), UBlueprintEditorLibrary::GetNodeReference(Call), FString(TEXT("KismetSystemLibrary.PrintString")));

			// The variable was added moments ago and nothing has compiled, so the read cannot depend on the compiled class.
			UK2Node_VariableGet* Get = NewObject<UK2Node_VariableGet>(Graph);
			Get->VariableReference.SetSelfMember(TEXT("Health"));
			Graph->AddNode(Get, false, false);
			Get->AllocateDefaultPins();
			TestEqual(TEXT("getter before compile"), UBlueprintEditorLibrary::GetNodeReference(Get), FString(TEXT("self.Health")));

			UK2Node_VariableSet* Set = NewObject<UK2Node_VariableSet>(Graph);
			Set->VariableReference.SetSelfMember(TEXT("Health"));
			Graph->AddNode(Set, false, false);
			Set->AllocateDefaultPins();
			TestEqual(TEXT("setter"), UBlueprintEditorLibrary::GetNodeReference(Set), FString(TEXT("set self.Health")));

			UK2Node_DynamicCast* Cast = NewObject<UK2Node_DynamicCast>(Graph);
			Cast->TargetType = APawn::StaticClass();
			Graph->AddNode(Cast, false, false);
			Cast->AllocateDefaultPins();
			TestEqual(TEXT("cast"), UBlueprintEditorLibrary::GetNodeReference(Cast), FString(TEXT("cast Pawn")));
		});

		It(TEXT("gives anchors a type reference and a separate anchor name"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefAnchor"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UK2Node_Timeline* Timeline = NewObject<UK2Node_Timeline>(Graph);
			Timeline->TimelineName = TEXT("FadeTimeline");
			Graph->AddNode(Timeline, false, false);
			TestEqual(TEXT("type"), UBlueprintEditorLibrary::GetNodeReference(Timeline), TokenOf(UK2Node_Timeline::StaticClass()));
			TestEqual(TEXT("anchor"), UBlueprintEditorLibrary::GetNodeAnchorName(Timeline), FString(TEXT("FadeTimeline")));
			UK2Node_CallFunction* Call = NewObject<UK2Node_CallFunction>(Graph);
			Call->SetFromFunction(UKismetSystemLibrary::StaticClass()->FindFunctionByName(TEXT("PrintString")));
			Graph->AddNode(Call, false, false);
			TestTrue(TEXT("other nodes have no anchor"), UBlueprintEditorLibrary::GetNodeAnchorName(Call).IsEmpty());
			TestTrue(TEXT("null node has no anchor"), UBlueprintEditorLibrary::GetNodeAnchorName(nullptr).IsEmpty());
		});

		It(TEXT("spells a call node only when creation would spawn the same node class"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefCallClasses"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UFunction* AddInts = UKismetMathLibrary::StaticClass()->FindFunctionByName(TEXT("Add_IntInt"));
			UFunction* AxisValue = AActor::StaticClass()->FindFunctionByName(TEXT("GetInputAxisValue"));
			if (!TestNotNull(TEXT("Add_IntInt"), AddInts) || !TestNotNull(TEXT("GetInputAxisValue"), AxisValue))
			{
				return;
			}
			struct FCase
			{
				UClass* NodeClass;
				UFunction* Function;
			};
			const FCase Cases[] = {
				{ UK2Node_CallFunction::StaticClass(), AddInts },
				{ UK2Node_CommutativeAssociativeBinaryOperator::StaticClass(), AddInts },
				{ UK2Node_GetInputAxisValue::StaticClass(), AxisValue },
			};
			for (const FCase& Case : Cases)
			{
				UK2Node_CallFunction* Call = NewObject<UK2Node_CallFunction>(Graph, Case.NodeClass);
				Call->SetFromFunction(Case.Function);
				Graph->AddNode(Call, false, false);
				Call->AllocateDefaultPins();
				const FString Reference = UBlueprintEditorLibrary::GetNodeReference(Call);
				if (Reference.IsEmpty())
				{
					continue;
				}
				UEdGraphNode* Recreated = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, Reference, FVector2D::ZeroVector);
				if (TestNotNull(FString::Printf(TEXT("creates %s"), *Reference), Recreated))
				{
					check(Recreated);
					TestTrue(FString::Printf(TEXT("%s recreates %s"), *Reference, *Case.NodeClass->GetName()), Recreated->GetClass() == Call->GetClass());
				}
			}
			UK2Node_CallFunction* Legacy = NewObject<UK2Node_CallFunction>(Graph, UK2Node_CommutativeAssociativeBinaryOperator::StaticClass());
			Legacy->SetFromFunction(AddInts);
			Graph->AddNode(Legacy, false, false);
			Legacy->AllocateDefaultPins();
			TestTrue(TEXT("a legacy operator node spells nothing, since creation makes a promotable operator"), UBlueprintEditorLibrary::GetNodeReference(Legacy).IsEmpty());
		});

		It(TEXT("returns empty for nodes with no spelling and never lists a palette-derived string as a reference"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefUnresolved"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UK2Node_EnumLiteral* EnumLiteral = NewObject<UK2Node_EnumLiteral>(Graph);
			Graph->AddNode(EnumLiteral, false, false);
			TestTrue(TEXT("enum literal without an enum"), UBlueprintEditorLibrary::GetNodeReference(EnumLiteral).IsEmpty());
			UK2Node_GetSubsystem* Subsystem = NewObject<UK2Node_GetSubsystem>(Graph);
			Graph->AddNode(Subsystem, false, false);
			TestTrue(TEXT("unconfigured subsystem getter"), UBlueprintEditorLibrary::GetNodeReference(Subsystem).IsEmpty());
			UK2Node_PromotableOperator* Operator = NewObject<UK2Node_PromotableOperator>(Graph);
			Graph->AddNode(Operator, false, false);
			TestTrue(TEXT("promotable operator"), UBlueprintEditorLibrary::GetNodeReference(Operator).IsEmpty());
			UK2Node_Select* Select = NewObject<UK2Node_Select>(Graph);
			Graph->AddNode(Select, false, false);
			TestTrue(TEXT("select whose pins were never allocated"), UBlueprintEditorLibrary::GetNodeReference(Select).IsEmpty());
			// A key event with no key would read back as a key family identity that creation refuses.
			UK2Node_InputKey* KeyNode = NewObject<UK2Node_InputKey>(Graph);
			Graph->AddNode(KeyNode, false, false);
			TestTrue(TEXT("key event without a key"), UBlueprintEditorLibrary::GetNodeReference(KeyNode).IsEmpty());
			KeyNode->InputKey = EKeys::F5;
			TestEqual(TEXT("the same node with a key reads back as its key"), UBlueprintEditorLibrary::GetNodeReference(KeyNode),
				EntrySpelling(FamilyOf(UK2Node_InputKey::StaticClass()) + EKeys::F5.GetFName().ToString()));

			TArray<FString> EventPrefixes;
			for (const UE::BlueprintReferences::Private::FBuiltInEntryPrefix& BuiltIn : UE::BlueprintReferences::Private::BuiltInEntryPrefixes())
			{
				EventPrefixes.Add(BuiltIn.Prefix);
			}
			for (const UE::BlueprintReferences::Private::FEntryFamily& Family : UE::BlueprintReferences::Private::EntryFamilies())
			{
				EventPrefixes.Add(Family.Prefix);
			}
			for (const UE::BlueprintReferences::Private::FEntryFamily& Family : UE::BlueprintReferences::Private::NodeFamilies())
			{
				EventPrefixes.Add(Family.Prefix);
			}
			const FString EntryKeyword = FString(UE::BlueprintReferences::VerbWord(UE::BlueprintReferences::EReferenceVerb::Entry)) + TEXT(" ");
			for (const FBlueprintNodeReferenceMatch& Match : UBlueprintEditorLibrary::FindNodeReferences(Graph, TEXT("e")))
			{
				const FString Spelled = Match.Reference.StartsWith(EntryKeyword) ? Match.Reference.Mid(EntryKeyword.Len()) : Match.Reference;
				bool bAllowed = !Spelled.Contains(UE::BlueprintReferences::PartSeparator) || Spelled.StartsWith(UE::BlueprintReferences::Private::NodeTokenMark);
				for (const FString& Prefix : EventPrefixes)
				{
					bAllowed |= Spelled.StartsWith(Prefix);
				}
				// A member of an earlier test's fixture can carry a separator in its name; one that creates a node reading back as itself is a reference.
				if (!bAllowed)
				{
					UEdGraphNode* Created = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, Match.Reference, FVector2D::ZeroVector);
					bAllowed = Created && UBlueprintEditorLibrary::GetNodeReference(Created) == Match.Reference;
				}
				TestTrue(FString::Printf(TEXT("'%s' is a reference"), *Match.Reference), bAllowed);
			}
		});
	});

	Describe(TEXT("Palette"), [this]()
	{
		It(TEXT("walks the registry to the end while a visit changes it"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefRegistryChange"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			int32 OwnVisits = 0;
			int32 Visits = 0;
			// A listing that loads an asset meets the same change: the database registers the loaded asset's actions at once.
			UE::BlueprintReferences::Private::ForEachRegistryAction(*Graph, *Blueprint,
				[Blueprint, &OwnVisits, &Visits](FBlueprintActionFilter&, UObject* ActionObject, UBlueprintNodeSpawner*)
				{
					++Visits;
					if (ActionObject == Blueprint && OwnVisits++ == 0)
					{
						FEdGraphPinType IntType;
						IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
						UBlueprintEditorLibrary::AddMemberVariable(Blueprint, TEXT("AddedDuringWalk"), IntType);
						FBlueprintActionDatabase::Get().RefreshAssetActions(Blueprint);
					}
					return false;
				});
			TestTrue(TEXT("the Blueprint's own actions were visited"), OwnVisits > 0);
			TestTrue(TEXT("and the walk went on past them"), Visits > OwnVisits);
		});

		It(TEXT("lists only selects that read back as the reference that created them"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefSelectListing"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindNodeReferences(Graph, TEXT("select"));
			TestTrue(TEXT("a select is listed"), Matches.ContainsByPredicate([](const FBlueprintNodeReferenceMatch& Match) { return Match.Reference.StartsWith(TEXT("select ")); }));
			for (const FBlueprintNodeReferenceMatch& Match : Matches)
			{
				UEdGraphNode* Node = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, Match.Reference, FVector2D::ZeroVector);
				if (TestNotNull(FString::Printf(TEXT("creates %s"), *Match.Reference), Node))
				{
					check(Node);
					TestEqual(FString::Printf(TEXT("reads back %s"), *Match.Reference), UBlueprintEditorLibrary::GetNodeReference(Node), Match.Reference);
				}
			}
		});

		It(TEXT("finds every reference for displayed palette text, and maps a reference back"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefPalette"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindNodeReferences(Graph, TEXT("print string"));
			TestTrue(TEXT("finds PrintString"), Matches.ContainsByPredicate([](const FBlueprintNodeReferenceMatch& M)
				{ return M.Reference == TEXT("KismetSystemLibrary.PrintString"); }));
			const TArray<FBlueprintNodeReferenceMatch> Entries = UBlueprintEditorLibrary::GetPaletteEntriesForReference(Graph, TEXT("KismetSystemLibrary.PrintString"));
			TestTrue(TEXT("has a palette entry"), Entries.Num() >= 1);
			TestTrue(TEXT("displayed name"), Entries.Num() >= 1 && Entries[0].PaletteName.ToString().Contains(TEXT("Print")));
		});

		It(TEXT("lists the nodes a query names first, then the names it starts"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefPaletteRank"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindNodeReferences(Graph, TEXT("delay"));
			auto Rank = [](const FBlueprintNodeReferenceMatch& Match)
			{
				const FString MenuName = Match.PaletteName.ToString().Replace(TEXT(" "), TEXT("")).ToLower();
				return MenuName == TEXT("delay") ? 0 : MenuName.StartsWith(TEXT("delay")) ? 1 : 2;
			};
			const int32 DelayIndex = Matches.IndexOfByPredicate([](const FBlueprintNodeReferenceMatch& Match) { return Match.Reference == TEXT("KismetSystemLibrary.Delay"); });
			if (TestTrue(TEXT("Delay is listed"), DelayIndex != INDEX_NONE))
			{
				TestEqual(TEXT("Delay is among the exact names"), Rank(Matches[DelayIndex]), 0);
			}
			for (int32 Index = 1; Index < Matches.Num(); ++Index)
			{
				TestTrue(FString::Printf(TEXT("'%s' does not follow the weaker match '%s'"), *Matches[Index].Reference, *Matches[Index - 1].Reference),
					Rank(Matches[Index - 1]) <= Rank(Matches[Index]));
			}

			const TArray<FBlueprintNodeReferenceMatch> ByReference = UBlueprintEditorLibrary::FindNodeReferences(Graph, TEXT("KismetSystemLibrary.Delay"));
			TestTrue(TEXT("a query that is a reference lists that reference first"),
				ByReference.Num() > 0 && ByReference[0].Reference == TEXT("KismetSystemLibrary.Delay"));
		});

		It(TEXT("finds the references for exact palette text, with or without the category path"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefPaletteEntry"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			auto HasPrintString = [](const TArray<FBlueprintNodeReferenceMatch>& Matches)
			{
				return Matches.ContainsByPredicate([](const FBlueprintNodeReferenceMatch& Match) { return Match.Reference == TEXT("KismetSystemLibrary.PrintString"); });
			};
			for (const TCHAR* MenuText : { TEXT("Development|PrintString"), TEXT("print string"), TEXT("DEVELOPMENT | print string") })
			{
				const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindReferencesForPaletteEntry(Graph, MenuText);
				TestTrue(FString::Printf(TEXT("'%s' finds PrintString"), MenuText), HasPrintString(Matches));
				for (const FBlueprintNodeReferenceMatch& Match : Matches)
				{
					TestFalse(FString::Printf(TEXT("'%s' names %s"), MenuText, *Match.Reference), Match.PaletteName.IsEmpty());
					TestFalse(FString::Printf(TEXT("'%s' categorizes %s"), MenuText, *Match.Reference), Match.Category.IsEmpty());
				}
			}
			TestEqual(TEXT("a partial name matches nothing"), UBlueprintEditorLibrary::FindReferencesForPaletteEntry(Graph, TEXT("Print")).Num(), 0);
			for (const TCHAR* ToolsetOnlyId : { TEXT("AddEvent|Custom|Foo"), TEXT("Default|EventDispatcherFoo"), TEXT("|CallParentFunction"), TEXT("Variables|/Script/Engine.Actor|GetFoo") })
			{
				const TArray<FBlueprintNodeReferenceMatch> ToolsetOnlyMatches = UBlueprintEditorLibrary::FindReferencesForPaletteEntry(Graph, ToolsetOnlyId);
				TestEqual(FString::Printf(TEXT("the toolset-only id %s matches nothing (matched: %s)"), ToolsetOnlyId,
					*FString::JoinBy(ToolsetOnlyMatches, TEXT(", "), [](const FBlueprintNodeReferenceMatch& Match) { return Match.Reference; })), ToolsetOnlyMatches.Num(), 0);
			}
			TestTrue(TEXT("a category path keeps its own separators"),
				UBlueprintEditorLibrary::FindReferencesForPaletteEntry(Graph, TEXT("Utilities|String|Append")).Num() >= 1);

			const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindReferencesForPaletteEntry(Graph, TEXT("Development|PrintString"));
			if (TestTrue(TEXT("has a match to create"), Matches.Num() >= 1))
			{
				UEdGraphNode* Node = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, Matches[0].Reference, FVector2D::ZeroVector);
				if (TestNotNull(TEXT("creates the first match"), Node))
				{
					check(Node);
					TestEqual(TEXT("reads back as the match"), UBlueprintEditorLibrary::GetNodeReference(Node), Matches[0].Reference);
				}
			}
		});

		It(TEXT("finds no palette entry for a null graph"), [this]()
		{
			AddExpectedMessage(TEXT("FindReferencesForPaletteEntry"), EAutomationExpectedMessageFlags::Contains, 1);
			TestEqual(TEXT("empty"), UBlueprintEditorLibrary::FindReferencesForPaletteEntry(nullptr, TEXT("print string")).Num(), 0);
		});

		It(TEXT("restricts references to nodes that can connect to the context pins"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefContextPins"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			auto HasActorLocation = [](const TArray<FBlueprintNodeReferenceMatch>& Matches)
			{
				// A Blueprint deriving from Actor spells its inherited members against self.
				return Matches.ContainsByPredicate([](const FBlueprintNodeReferenceMatch& Match) { return Match.Reference == TEXT("self.K2_GetActorLocation"); });
			};
			FGraphNodeCreator<UK2Node_Self> SelfCreator(*Graph);
			UK2Node_Self* SelfNode = SelfCreator.CreateNode();
			SelfCreator.Finalize();
			UEdGraphPin* SelfPin = SelfNode->FindPin(UEdGraphSchema_K2::PN_Self, EGPD_Output);
			UEdGraphNode* SqrtNode = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, TEXT("KismetMathLibrary.Sqrt"), FVector2D::ZeroVector);
			if (!TestNotNull(TEXT("self pin"), SelfPin) || !TestNotNull(TEXT("sqrt node"), SqrtNode))
			{
				return;
			}
			check(SelfPin);
			check(SqrtNode);
			UEdGraphPin* FloatPin = SqrtNode->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output);
			if (!TestNotNull(TEXT("float pin"), FloatPin))
			{
				return;
			}
			check(FloatPin);

			const int32 UnpinnedCount = UE::BlueprintReferences::FindNodeReferences(*Graph, TEXT("get actor location")).Num();
			TestTrue(TEXT("unpinned finds the call"), HasActorLocation(UE::BlueprintReferences::FindNodeReferences(*Graph, TEXT("get actor location"))));

			TArray<UEdGraphPin*> ActorPins = { SelfPin };
			TestTrue(TEXT("an actor pin finds the call"), HasActorLocation(UE::BlueprintReferences::FindNodeReferences(*Graph, TEXT("get actor location"), ActorPins)));
			TArray<UEdGraphPin*> FloatPins = { FloatPin };
			TestFalse(TEXT("a float pin does not"), HasActorLocation(UE::BlueprintReferences::FindNodeReferences(*Graph, TEXT("get actor location"), FloatPins)));
			TestEqual(TEXT("an unpinned query after pinned ones returns the full set"),
				UE::BlueprintReferences::FindNodeReferences(*Graph, TEXT("get actor location")).Num(), UnpinnedCount);
			TestEqual(TEXT("no pins behaves as the two-argument form"),
				UE::BlueprintReferences::FindNodeReferences(*Graph, TEXT("get actor location"), TConstArrayView<UEdGraphPin*>()).Num(), UnpinnedCount);

			const TArray<FBlueprintGraphPin> ScriptPins = UBlueprintEditorLibrary::ListAllPins(SelfNode, EGPD_Output);
			TestTrue(TEXT("the script form finds the call from an actor pin"),
				HasActorLocation(UBlueprintEditorLibrary::FindNodeReferencesFromPins(Graph, TEXT("get actor location"), ScriptPins)));
		});

		It(TEXT("returns the full unpinned set after a pinned query on a cold cache"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefContextPinsCold"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UEdGraphNode* SqrtNode = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, TEXT("KismetMathLibrary.Sqrt"), FVector2D::ZeroVector);
			UEdGraphPin* FloatPin = SqrtNode ? SqrtNode->FindPin(UEdGraphSchema_K2::PN_ReturnValue, EGPD_Output) : nullptr;
			if (!TestNotNull(TEXT("float pin"), FloatPin))
			{
				return;
			}
			check(FloatPin);
			TArray<UEdGraphPin*> FloatPins = { FloatPin };
			const int32 PinnedCount = UE::BlueprintReferences::FindNodeReferences(*Graph, TEXT("get actor location"), FloatPins).Num();
			const int32 UnpinnedCount = UE::BlueprintReferences::FindNodeReferences(*Graph, TEXT("get actor location")).Num();
			TestTrue(TEXT("the pins narrow the result"), PinnedCount < UnpinnedCount);
			UBlueprint* Reference = NewBlueprint(TEXT("BP_RefContextPinsColdRef"));
			TestEqual(TEXT("the unpinned query matches a never-pinned graph's"),
				UE::BlueprintReferences::FindNodeReferences(*UBlueprintEditorLibrary::FindEventGraph(Reference), TEXT("get actor location")).Num(), UnpinnedCount);
		});

		It(TEXT("refuses context pins from another graph or a null pin"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefContextPinsHome"));
			UBlueprint* Other = NewBlueprint(TEXT("BP_RefContextPinsOther"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UEdGraph* OtherGraph = UBlueprintEditorLibrary::FindEventGraph(Other);
			FGraphNodeCreator<UK2Node_Self> SelfCreator(*OtherGraph);
			UK2Node_Self* SelfNode = SelfCreator.CreateNode();
			SelfCreator.Finalize();
			TArray<UEdGraphPin*> ForeignPins = { SelfNode->FindPin(UEdGraphSchema_K2::PN_Self, EGPD_Output) };
			TArray<UEdGraphPin*> NullPins = { nullptr };
			AddExpectedMessage(TEXT("FindNodeReferences"), EAutomationExpectedMessageFlags::Contains, 4);
			TestEqual(TEXT("a pin from another graph"), UE::BlueprintReferences::FindNodeReferences(*Graph, TEXT("get actor location"), ForeignPins).Num(), 0);
			TestEqual(TEXT("a null pin"), UE::BlueprintReferences::FindNodeReferences(*Graph, TEXT("get actor location"), NullPins).Num(), 0);
			TestEqual(TEXT("a script pin that does not resolve"),
				UBlueprintEditorLibrary::FindNodeReferencesFromPins(Graph, TEXT("get actor location"), { FBlueprintGraphPin() }).Num(), 0);
			TestEqual(TEXT("a bad pin is reported even for an empty query"), UE::BlueprintReferences::FindNodeReferences(*Graph, FString(), NullPins).Num(), 0);
		});

		It(TEXT("lists no bound-event or timeline stub function"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefStubListing"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			for (const TCHAR* Query : { TEXT("BndEvt"), TEXT("Selector"), TEXT("Timeline"), TEXT("UpdateFunc"), TEXT("FinishedFunc"), TEXT("Delegate") })
			{
				for (const FBlueprintNodeReferenceMatch& Match : UBlueprintEditorLibrary::FindNodeReferences(Graph, Query))
				{
					const bool bStub = Match.Reference.Contains(TEXT("BndEvt__")) || Match.Reference.Contains(TEXT("__UpdateFunc")) || Match.Reference.Contains(TEXT("__FinishedFunc"));
					TestFalse(FString::Printf(TEXT("'%s' is not a stub"), *Match.Reference), bStub);
				}
			}
		});

		It(TEXT("lists and creates an event of an interface the native parent implements"), [this]()
		{
			UClass* ParentClass = nullptr;
			UFunction* InterfaceEvent = nullptr;
			for (TObjectIterator<UClass> ClassIt; ClassIt; ++ClassIt)
			{
				// An engine class wins over one a plugin adds, so the pick does not depend on what is loaded; a plugin class only fills in when the engine has none.
				if (InterfaceEvent && (IsEngineClass(ParentClass) || !IsEngineClass(*ClassIt)))
				{
					continue;
				}
				if (!ClassIt->IsNative() || !ClassIt->IsChildOf(AActor::StaticClass()) || !FKismetEditorUtilities::CanCreateBlueprintOfClass(*ClassIt))
				{
					continue;
				}
				for (const FImplementedInterface& Interface : ClassIt->Interfaces)
				{
					if (!Interface.Class)
					{
						continue;
					}
					for (TFieldIterator<UFunction> FunctionIt(Interface.Class, EFieldIteratorFlags::ExcludeSuper); FunctionIt; ++FunctionIt)
					{
						if (FunctionIt->HasAnyFunctionFlags(FUNC_BlueprintEvent) && !FunctionIt->HasAnyFunctionFlags(FUNC_BlueprintCallable)
							&& UEdGraphSchema_K2::FunctionCanBePlacedAsEvent(*FunctionIt))
						{
							ParentClass = *ClassIt;
							InterfaceEvent = *FunctionIt;
							break;
						}
					}
					if (InterfaceEvent)
					{
						break;
					}
				}
			}
			if (!InterfaceEvent)
			{
				AddInfo(TEXT("no native actor class implements an interface with an overridable event in this build; skipped"));
				return;
			}
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefInterfaceEvent"), ParentClass);
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			if (!TestNotNull(TEXT("event graph"), Graph))
			{
				return;
			}
			const FString Suffix = TEXT(".") + InterfaceEvent->GetName();
			const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindNodeReferences(Graph, InterfaceEvent->GetName());
			const FBlueprintNodeReferenceMatch* Listed = Matches.FindByPredicate([&Suffix](const FBlueprintNodeReferenceMatch& Match)
				{ return Match.Reference.StartsWith(TEXT("entry ")) && Match.Reference.EndsWith(Suffix); });
			if (TestNotNull(FString::Printf(TEXT("%s is listed as an entry point"), *InterfaceEvent->GetName()), Listed))
			{
				check(Listed);
				UEdGraphNode* Node = UBlueprintEditorLibrary::CreateEntryPoint(Graph, Listed->Reference, FVector2D::ZeroVector);
				if (TestNotNull(FString::Printf(TEXT("creates %s"), *Listed->Reference), Node))
				{
					check(Node);
					TestTrue(TEXT("an event node"), Cast<UK2Node_Event>(Node) != nullptr);
					TestEqual(TEXT("reads back"), UBlueprintEditorLibrary::GetNodeReference(Node), Listed->Reference);
				}
			}
		});

		It(TEXT("reflects a new member variable without a manual refresh"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefPaletteCache"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UBlueprintEditorLibrary::FindNodeReferences(Graph, TEXT("Get"));
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddMemberVariable(Blueprint, TEXT("Stamina"), IntType);
			const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindNodeReferences(Graph, TEXT("Stamina"));
			TestTrue(TEXT("getter listed"), Matches.ContainsByPredicate([](const FBlueprintNodeReferenceMatch& M) { return M.Reference == TEXT("self.Stamina"); }));
			TestTrue(TEXT("setter listed"), Matches.ContainsByPredicate([](const FBlueprintNodeReferenceMatch& M) { return M.Reference == TEXT("set self.Stamina"); }));
		});

		// The palette matches displayed text, which changes with the culture.
		It(TEXT("matches displayed text under another culture"), [this]()
		{
			const FString Original = FInternationalization::Get().GetCurrentCulture()->GetName();
			if (!FInternationalization::Get().SetCurrentCulture(TEXT("ja")))
			{
				AddInfo(TEXT("ja culture unavailable in this build; skipped"));
				return;
			}
			ON_SCOPE_EXIT { FInternationalization::Get().SetCurrentCulture(Original); };
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefPaletteCulture"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			const TArray<FBlueprintNodeReferenceMatch> Entries = UBlueprintEditorLibrary::GetPaletteEntriesForReference(Graph, TEXT("KismetSystemLibrary.PrintString"));
			if (TestTrue(TEXT("entry"), Entries.Num() >= 1))
			{
				const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindNodeReferences(Graph, Entries[0].PaletteName.ToString());
				TestTrue(TEXT("displayed text finds it"), Matches.ContainsByPredicate([](const FBlueprintNodeReferenceMatch& M)
					{ return M.Reference == TEXT("KismetSystemLibrary.PrintString"); }));
			}
		});

		// A game mode hides the category an actor's instigator is declared in, so the same inherited variable is open on one Blueprint and hidden on the other.
		It(TEXT("lists a member exactly where creation accepts it, judged on the Blueprint that holds the graph"), [this]()
		{
			const FProperty* Instigator = FindFProperty<FProperty>(AActor::StaticClass(), TEXT("Instigator"));
			if (!TestNotNull(TEXT("the actor's instigator"), Instigator))
			{
				return;
			}
			check(Instigator);
			const FString Get = SelfMember(UE::BlueprintReferences::MemberSpelling(*Instigator));
			const FString Set = UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Set, Get);
			for (UClass* ParentClass : { AActor::StaticClass(), AGameModeBase::StaticClass() })
			{
				UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefAccessScope"), ParentClass);
				UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
				const bool bOpen = UBlueprintEditorLibrary::CanUserAccessVariable(Instigator, Blueprint->SkeletonGeneratedClass, /*bForWrite*/ false);
				TestEqual(FString::Printf(TEXT("the instigator is open on a %s Blueprint"), *ParentClass->GetName()), bOpen, ParentClass == AActor::StaticClass());
				const TArray<FBlueprintNodeReferenceMatch> Matches = UE::BlueprintReferences::FindNodeReferences(*Graph, Instigator->GetName());
				for (const FString& Reference : { Get, Set })
				{
					const bool bListed = Matches.ContainsByPredicate([&Reference](const FBlueprintNodeReferenceMatch& Match) { return Match.Reference == Reference; });
					FString Error;
					UEdGraphNode* Node = UE::BlueprintReferences::CreateNodeFromReference(*Graph, Reference, FVector2D::ZeroVector, Error);
					TestEqual(FString::Printf(TEXT("on a %s Blueprint, '%s' is listed only when it is created (%s)"), *ParentClass->GetName(), *Reference, *Error), bListed, Node != nullptr);
					TestEqual(FString::Printf(TEXT("on a %s Blueprint, '%s' is listed"), *ParentClass->GetName(), *Reference), bListed, bOpen);
				}
			}

			// Every variable and dispatcher the game mode's palette lists under self creates.
			UBlueprint* GameMode = NewBlueprint(TEXT("BP_RefAccessListed"), AGameModeBase::StaticClass());
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(GameMode);
			const FString SelfPrefix = SelfMember(FString());
			int32 Members = 0;
			for (const FBlueprintNodeReferenceMatch& Match : UE::BlueprintReferences::FindNodeReferences(*Graph, SelfPrefix))
			{
				UE::BlueprintReferences::EReferenceVerb Verb = UE::BlueprintReferences::EReferenceVerb::None;
				FString Body, Error;
				if (!UE::BlueprintReferences::ParseReference(Match.Reference, Verb, Body, Error) || !Body.StartsWith(SelfPrefix, ESearchCase::CaseSensitive)
					|| !FindFProperty<FProperty>(GameMode->SkeletonGeneratedClass, FName(*Body.Mid(SelfPrefix.Len()))))
				{
					continue;
				}
				++Members;
				UEdGraphNode* Node = UE::BlueprintReferences::CreateNodeFromReference(*Graph, Match.Reference, FVector2D::ZeroVector, Error);
				TestNotNull(FString::Printf(TEXT("the listed '%s' creates (%s)"), *Match.Reference, *Error), Node);
				if (Node)
				{
					FBlueprintEditorUtils::RemoveNode(GameMode, Node, /*bDontRecompile*/ true);
				}
			}
			TestTrue(TEXT("the game mode lists members under self"), Members > 0);
		});
	});

	Describe(TEXT("CreateNodeFromReference"), [this]()
	{
		It(TEXT("says whether a placement rule refused, the token path included"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefRefusalKind"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			const FString ResultToken = UE::BlueprintReferences::GetNodeToken(*UK2Node_FunctionResult::StaticClass());
			if (!TestFalse(TEXT("the function result node has a token"), ResultToken.IsEmpty()))
			{
				return;
			}
			const auto RefusalFor = [Graph](const FString& Reference)
			{
				FString Error;
				UE::BlueprintReferences::ECreateRefusal Refusal = UE::BlueprintReferences::ECreateRefusal::None;
				UE::BlueprintReferences::CreateNodeFromReference(*Graph, Reference, FVector2D::ZeroVector, Error, Refusal);
				return Refusal;
			};
			TestTrue(TEXT("a result node refuses an event graph by a placement rule"), RefusalFor(ResultToken) == UE::BlueprintReferences::ECreateRefusal::Placement);
			TestTrue(TEXT("a token that names nothing is another refusal"), RefusalFor(TEXT("|DslNoSuchNodeToken")) == UE::BlueprintReferences::ECreateRefusal::Other);
			TestTrue(TEXT("a member that names nothing is another refusal"), RefusalFor(SelfMember(TEXT("DslNoSuchMember"))) == UE::BlueprintReferences::ECreateRefusal::Other);
			TestTrue(TEXT("a created node is no refusal"), RefusalFor(TEXT("KismetSystemLibrary.PrintString")) == UE::BlueprintReferences::ECreateRefusal::None);
		});

		It(TEXT("creates every reference kind and reads it back unchanged"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefCreate"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddMemberVariable(Blueprint, TEXT("Health"), IntType);
			UBlueprintEditorLibrary::AddEventDispatcher(Blueprint, TEXT("OnDied"));
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			using UE::BlueprintReferences::EReferenceVerb;
			using UE::BlueprintReferences::MakeReference;
			const FString References[] = {
				MemberOfClass(UKismetSystemLibrary::StaticClass(), TEXT("PrintString")), MemberOfClass(USceneComponent::StaticClass(), TEXT("K2_SetRelativeLocation")),
				SelfMember(TEXT("Health")), MakeReference(EReferenceVerb::Set, SelfMember(TEXT("Health"))), SelfMember(TEXT("OnDied")),
				MakeReference(EReferenceVerb::Add, SelfMember(TEXT("OnDied"))), MakeReference(EReferenceVerb::Clear, SelfMember(TEXT("OnDied"))),
				MakeReference(EReferenceVerb::Cast, APawn::StaticClass()->GetName()), MakeReference(EReferenceVerb::Make, TEXT("Margin")),
				MakeReference(EReferenceVerb::Break, TEXT("Margin")), MakeReference(EReferenceVerb::EnumLiteral, StaticEnum<EEndPlayReason::Type>()->GetName()),
				MakeReference(EReferenceVerb::Defaults, AActor::StaticClass()->GetName()), TokenOf(UK2Node_MakeArray::StaticClass()),
				StandardMacro(TEXT("Gate")),
			};
			for (const FString& Reference : References)
			{
				UEdGraphNode* Node = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, Reference, FVector2D::ZeroVector);
				if (TestNotNull(FString::Printf(TEXT("creates %s"), *Reference), Node))
				{
					check(Node);
					TestEqual(FString::Printf(TEXT("reads back %s"), *Reference), UBlueprintEditorLibrary::GetNodeReference(Node), Reference);
				}
			}

			// An actor Blueprint is its own Actor, so a member of its parent class is spelled on self.
			UEdGraphNode* ParentMember = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, TEXT("Actor.K2_SetActorLocation"), FVector2D::ZeroVector);
			if (TestNotNull(TEXT("creates a parent-class member by its owner"), ParentMember))
			{
				check(ParentMember);
				TestEqual(TEXT("reads back on self"), UBlueprintEditorLibrary::GetNodeReference(ParentMember), FString(TEXT("self.K2_SetActorLocation")));
			}
		});

		It(TEXT("creates typed selects"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefSelect"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			for (const TCHAR* Reference : { TEXT("select bool"), TEXT("select int"), TEXT("select byte"), TEXT("select EEndPlayReason") })
			{
				UEdGraphNode* Node = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, Reference, FVector2D::ZeroVector);
				if (TestNotNull(FString::Printf(TEXT("creates %s"), Reference), Node))
				{
					check(Node);
					TestEqual(FString::Printf(TEXT("reads back %s"), Reference), UBlueprintEditorLibrary::GetNodeReference(Node), FString(Reference));
				}
			}
		});

		// Whatever a creator accepts must round-trip and must not resolve to what it imitates.
		It(TEXT("round-trips hostile names for every declaration kind"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefHostileCreate"));
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UEdGraph* FunctionGraph = UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, TEXT("HostileHost"));
			if (!TestNotNull(TEXT("function graph"), FunctionGraph))
			{
				return;
			}
			check(EventGraph);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddMemberVariable(Blueprint, TEXT("Health"), IntType);

			// The engine refuses these as variable names.
			const TCHAR* const EngineReservedNames[] = { TEXT("self") };

			TArray<FString> AcceptedVariables, AcceptedLocals, AcceptedFunctions, AcceptedDispatchers;
			TArray<FString> RefusedVariables;
			for (const TCHAR* Name : HostileNames)
			{
				const FName DeclaredName(Name);
				if (FBlueprintEditorUtils::AddMemberVariable(Blueprint, DeclaredName, IntType)
					&& FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, DeclaredName) != INDEX_NONE)
				{
					AcceptedVariables.Add(Name);
				}
				else if (!Algo::Find(EngineReservedNames, FString(Name)))
				{
					RefusedVariables.Add(Name);
				}
				if (FBlueprintEditorUtils::AddLocalVariable(Blueprint, FunctionGraph, DeclaredName, IntType)
					&& FBlueprintEditorUtils::FindLocalVariable(Blueprint, FunctionGraph, DeclaredName))
				{
					AcceptedLocals.Add(Name);
				}
				const FString FunctionName = FString(TEXT("Fn ")) + Name;
				UEdGraph* NewGraph = UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, FunctionName);
				if (NewGraph && NewGraph->GetName() == FunctionName)
				{
					AcceptedFunctions.Add(FunctionName);
				}
				const FString DispatcherName = FString(TEXT("On ")) + Name;
				UBlueprintEditorLibrary::AddEventDispatcher(Blueprint, FName(DispatcherName));
				if (Blueprint->DelegateSignatureGraphs.ContainsByPredicate([&DispatcherName](const UEdGraph* Signature) { return Signature && Signature->GetName() == DispatcherName; }))
				{
					AcceptedDispatchers.Add(DispatcherName);
				}
			}
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			TestTrue(FString::Printf(TEXT("every non-reserved hostile variable name is accepted (refused: %s)"), *FString::Join(RefusedVariables, TEXT(", "))),
				RefusedVariables.IsEmpty());

			auto RoundTrip = [this](UEdGraph& Graph, const FString& Reference, FName ExpectedMember)
			{
				FString Error;
				UEdGraphNode* Node = CreateNodeFromReference(Graph, Reference, FVector2D::ZeroVector, Error);
				if (!TestNotNull(FString::Printf(TEXT("creates %s (%s)"), *Reference, *Error), Node))
				{
					return;
				}
				check(Node);
				TestEqual(FString::Printf(TEXT("reads back %s"), *Reference), UBlueprintEditorLibrary::GetNodeReference(Node), Reference);
				if (const UK2Node_Variable* VariableNode = Cast<UK2Node_Variable>(Node))
				{
					TestEqual(FString::Printf(TEXT("binds the named variable, not a look-alike: %s"), *Reference), VariableNode->GetVarName(), ExpectedMember);
				}
				else if (const UK2Node_CallFunction* CallNode = Cast<UK2Node_CallFunction>(Node))
				{
					TestEqual(FString::Printf(TEXT("calls the named function, not a look-alike: %s"), *Reference), CallNode->FunctionReference.GetMemberName(), ExpectedMember);
				}
				else if (const UK2Node_BaseMCDelegate* DelegateNode = Cast<UK2Node_BaseMCDelegate>(Node))
				{
					TestEqual(FString::Printf(TEXT("binds the named dispatcher, not a look-alike: %s"), *Reference), DelegateNode->GetPropertyName(), ExpectedMember);
				}
			};
			for (const FString& Name : AcceptedVariables)
			{
				RoundTrip(*EventGraph, TEXT("self.") + Name, FName(Name));
				RoundTrip(*EventGraph, TEXT("set self.") + Name, FName(Name));
			}
			for (const FString& Name : AcceptedLocals)
			{
				RoundTrip(*FunctionGraph, TEXT("local.") + Name, FName(Name));
				RoundTrip(*FunctionGraph, TEXT("set local.") + Name, FName(Name));
			}
			for (const FString& Name : AcceptedFunctions)
			{
				RoundTrip(*EventGraph, TEXT("self.") + Name, FName(Name));
			}
			for (const FString& Name : AcceptedDispatchers)
			{
				RoundTrip(*EventGraph, TEXT("self.") + Name, FName(Name));
			}
		});

		// The declarations of the previous test make every hostile name a taken name, so events get a Blueprint of their own.
		It(TEXT("round-trips hostile custom event names"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefHostileEvents"));
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(EventGraph);
			int32 Accepted = 0;
			for (const TCHAR* Name : HostileNames)
			{
				const FString Identity = CustomEvent(Name);
				FString Error;
				if (UEdGraphNode* Node = CreateEntryPoint(*EventGraph, Identity, FVector2D::ZeroVector, Error))
				{
					++Accepted;
					TestEqual(FString::Printf(TEXT("custom event reads back %s"), *Identity), UBlueprintEditorLibrary::GetNodeReference(Node), FString(TEXT("entry ")) + Identity);
					FString Refusal;
					TestNull(FString::Printf(TEXT("a reference refuses %s"), *Identity), CreateNodeFromReference(*EventGraph, Identity, FVector2D::ZeroVector, Refusal));
					TestTrue(FString::Printf(TEXT("and names the creator: %s"), *Identity), Refusal.Contains(TEXT("CreateEntryPoint")));
				}
			}
			TestTrue(TEXT("the kismet name validator accepts some hostile names"), Accepted > 0);
		});

		// A call and an event override of a callable function would spell alike without the entry keyword.
		It(TEXT("reads a callable function's event override as an entry point and still creates the call"), [this]()
		{
			UClass* ParentClass = nullptr;
			UFunction* CallableEvent = nullptr;
			for (TObjectIterator<UClass> ClassIt; ClassIt; ++ClassIt)
			{
				if (CallableEvent && (IsEngineClass(ParentClass) || !IsEngineClass(*ClassIt)))
				{
					continue;
				}
				if (!ClassIt->IsNative() || !ClassIt->IsChildOf(AActor::StaticClass()) || !FKismetEditorUtilities::CanCreateBlueprintOfClass(*ClassIt))
				{
					continue;
				}
				for (TFieldIterator<UFunction> FunctionIt(*ClassIt, EFieldIteratorFlags::ExcludeSuper); FunctionIt; ++FunctionIt)
				{
					if (FunctionIt->HasAllFunctionFlags(FUNC_BlueprintCallable | FUNC_BlueprintEvent) && UEdGraphSchema_K2::FunctionCanBePlacedAsEvent(*FunctionIt))
					{
						ParentClass = *ClassIt;
						CallableEvent = *FunctionIt;
						break;
					}
				}
			}
			if (!CallableEvent)
			{
				AddInfo(TEXT("no engine actor class has a callable function that can be placed as an event; skipped"));
				return;
			}
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefCallableEvent"), ParentClass);
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			if (!TestNotNull(TEXT("event graph"), EventGraph))
			{
				return;
			}
			const FString Identity = TEXT("self.") + CallableEvent->GetName();
			UEdGraphNode* EventNode = UBlueprintEditorLibrary::CreateEntryPoint(EventGraph, Identity, FVector2D::ZeroVector);
			if (TestTrue(TEXT("event node created"), Cast<UK2Node_Event>(EventNode) != nullptr))
			{
				check(EventNode);
				TestEqual(TEXT("the event reads back as an entry point"), UBlueprintEditorLibrary::GetNodeReference(EventNode), FString(TEXT("entry ")) + Identity);
			}
			UEdGraphNode* CallNode = UBlueprintEditorLibrary::CreateNodeFromReference(EventGraph, Identity, FVector2D::ZeroVector);
			if (TestTrue(TEXT("the plain reference creates a call"), Cast<UK2Node_CallFunction>(CallNode) != nullptr))
			{
				check(CallNode);
				TestEqual(TEXT("and reads back plain"), UBlueprintEditorLibrary::GetNodeReference(CallNode), Identity);
			}
			const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindNodeReferences(EventGraph, CallableEvent->GetName());
			TestTrue(TEXT("lists the call"), Matches.ContainsByPredicate([&Identity](const FBlueprintNodeReferenceMatch& M) { return M.Reference == Identity; }));
			TestTrue(TEXT("and the entry point"), Matches.ContainsByPredicate([&Identity](const FBlueprintNodeReferenceMatch& M) { return M.Reference == FString(TEXT("entry ")) + Identity; }));
		});

		It(TEXT("lists candidate variables when a member name misses"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefMiss"));
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddMemberVariable(Blueprint, TEXT("Health"), IntType);
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			FString Error;
			TestNull(TEXT("typo refused"), UE::BlueprintReferences::CreateNodeFromReference(*EventGraph, TEXT("self.Helth"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("the miss names the input"), Error.Contains(TEXT("Helth")));
			TestTrue(TEXT("the miss lists the variable"), Error.Contains(TEXT("Health")));
			Error.Reset();
			TestNull(TEXT("set typo refused"), UE::BlueprintReferences::CreateNodeFromReference(*EventGraph, TEXT("set self.Helth"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("the set refusal lists the variable"), Error.Contains(TEXT("Health")));
		});

		// Events and timelines need an event graph, and a malformed reference fails with a message instead of crashing.
		It(TEXT("refuses anchors, malformed references, misapplied verbs and events outside event graphs"), [this]()
		{
			AddExpectedMessage(TEXT("CreateNodeFromReference"), EAutomationExpectedMessageFlags::Contains, 0);
			AddExpectedMessage(TEXT("CreateEntryPoint"), EAutomationExpectedMessageFlags::Contains, 0);
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefRefuse"));
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UEdGraph* Function = UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, TEXT("DoThing"));
			check(EventGraph && Function);
			for (const FString& Bad : { TokenOf(UK2Node_Timeline::StaticClass()), TokenOf(UK2Node_AddComponent::StaticClass()), FString(), FString(TEXT("   ")),
				FString(UE::BlueprintReferences::VerbWord(UE::BlueprintReferences::EReferenceVerb::Cast)), FString(UE::BlueprintReferences::VerbWord(UE::BlueprintReferences::EReferenceVerb::Cast)) + TEXT(" "),
				AActor::StaticClass()->GetName() + UE::BlueprintReferences::MemberSeparator, FString(UE::BlueprintReferences::MemberSeparator) + TEXT("Foo"),
				UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Set, MemberOfClass(UKismetSystemLibrary::StaticClass(), TEXT("PrintString"))) })
			{
				TestNull(FString::Printf(TEXT("refuses '%s'"), *Bad),
					UBlueprintEditorLibrary::CreateNodeFromReference(EventGraph, Bad, FVector2D::ZeroVector));
			}
			TestNull(TEXT("event in a function graph"),
				UBlueprintEditorLibrary::CreateEntryPoint(Function, EntrySpelling(SelfMember(TEXT("ReceiveBeginPlay"))), FVector2D::ZeroVector));
			TestNull(TEXT("null graph"), UBlueprintEditorLibrary::CreateNodeFromReference(nullptr, TEXT("KismetSystemLibrary.PrintString"), FVector2D::ZeroVector));

			auto Refusal = [EventGraph](const FString& Reference, UEdGraph* Graph = nullptr)
			{
				FString Error;
				UE::BlueprintReferences::CreateNodeFromReference(Graph ? *Graph : *EventGraph, Reference, FVector2D::ZeroVector, Error);
				return Error;
			};
			auto EntryRefusal = [](UEdGraph& Graph, const FString& Identity)
			{
				FString Error;
				UE::BlueprintReferences::CreateEntryPoint(Graph, Identity, FVector2D::ZeroVector, Error);
				return Error;
			};
			TestTrue(TEXT("event message names the event graph"), EntryRefusal(*Function, EntrySpelling(SelfMember(TEXT("ReceiveBeginPlay")))).Contains(TEXT("event graph")));
			TestTrue(TEXT("custom event message names the event graph"), EntryRefusal(*Function, CustomEvent(TEXT("Nope"))).Contains(TEXT("event graph")));
			TestTrue(TEXT("input event message names the event graph"), EntryRefusal(*Function, EntrySpelling(FamilyOf(UK2Node_InputKey::StaticClass()) + EKeys::F5.GetFName().ToString())).Contains(TEXT("event graph")));
			TestTrue(TEXT("misapplied verb is explained"), Refusal(TEXT("set KismetSystemLibrary.PrintString")).Contains(TEXT("needs a variable")));
			TestTrue(TEXT("timeline anchor names its creator"), Refusal(TokenOf(UK2Node_Timeline::StaticClass())).Contains(AddTimelineName()));
			TestTrue(TEXT("component anchor names its creator"), Refusal(TokenOf(UK2Node_AddComponent::StaticClass())).Contains(AddComponentNodeName()));
			TestTrue(TEXT("verb-only message says what is missing"), Refusal(FString(UE::BlueprintReferences::VerbWord(UE::BlueprintReferences::EReferenceVerb::Cast)) + TEXT(" ")).Contains(TEXT("after the verb")));
		});

		It(TEXT("creates a function of another Blueprint that has not been compiled"), [this]()
		{
			UBlueprint* Other = NewBlueprint(TEXT("BP_RefOtherUncompiled"));
			UBlueprint* Host = NewBlueprint(TEXT("BP_RefHostOfOther"));
			UEdGraph* HostGraph = UBlueprintEditorLibrary::FindEventGraph(Host);
			if (!TestNotNull(TEXT("host graph"), HostGraph))
			{
				return;
			}
			// Fixtures of earlier tests stay loaded, and one of them may hold a function of this name already.
			const FString FunctionName = FTestAssetSandbox::UniqueName(TEXT("UncompiledFoo"));
			const FString MemberSuffix = TEXT(".") + FunctionName;
			const auto IsTheFunction = [&MemberSuffix](const FBlueprintNodeReferenceMatch& Match) { return Match.Reference.EndsWith(MemberSuffix); };
			// Query first so the host graph's palette is cached; the new function in another Blueprint must still show up.
			TestFalse(TEXT("nothing is listed before the function exists"), UBlueprintEditorLibrary::FindNodeReferences(HostGraph, TEXT("UncompiledFoo")).ContainsByPredicate(IsTheFunction));
			if (!TestNotNull(TEXT("function graph"), UBlueprintEditorLibrary::AddFunctionGraph(Other, FunctionName)))
			{
				return;
			}
			// The action database refreshes a Blueprint on its own schedule, which the new function has not met yet.
			FBlueprintActionDatabase::Get().RefreshAssetActions(Other);
			const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindNodeReferences(HostGraph, TEXT("UncompiledFoo"));
			const FBlueprintNodeReferenceMatch* Listed = Matches.FindByPredicate(IsTheFunction);
			if (TestNotNull(TEXT("the function is listed in the other Blueprint"), Listed))
			{
				check(Listed);
				FString Error;
				UEdGraphNode* Node = UE::BlueprintReferences::CreateNodeFromReference(*HostGraph, Listed->Reference, FVector2D::ZeroVector, Error);
				if (TestNotNull(FString::Printf(TEXT("creates %s (%s)"), *Listed->Reference, *Error), Node))
				{
					TestEqual(TEXT("reads back"), UBlueprintEditorLibrary::GetNodeReference(Node), Listed->Reference);
				}
			}
		});

		It(TEXT("names the reference to use when given a display-name spelling"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefDisplay"));
			FString Error;
			TestNull(TEXT("refused"), UE::BlueprintReferences::CreateNodeFromReference(*UBlueprintEditorLibrary::FindEventGraph(Blueprint),
				TEXT("Actor.SetActorLocation"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("suggests"), Error.Contains(TEXT("Actor.K2_SetActorLocation")));
		});
	});

	Describe(TEXT("EntryPoints"), [this]()
	{
		It(TEXT("refuses a widget animation event part too long for a name, naming the part"), [this]()
		{
			using namespace UE::BlueprintReferences;
			using namespace UE::BlueprintReferences::Private;
			const FString Longest = FString::ChrN(NAME_SIZE - 1, TEXT('A'));
			const FString TooLong = FString::ChrN(NAME_SIZE, TEXT('B'));
			FWidgetAnimationEventFields Fields;
			FString Error;
			if (TestTrue(TEXT("parts of the longest name parse"), ParseWidgetAnimationEventIdentity(
				FString(WidgetAnimationEventPrefix) + Longest + PartSeparator + TEXT("Started") + PartSeparator + Longest, Fields, Error)))
			{
				TestEqual(TEXT("the animation keeps its name"), Fields.Animation.ToString(), Longest);
				TestEqual(TEXT("the user tag keeps its name"), Fields.UserTag.ToString(), Longest);
			}
			const TPair<FString, const TCHAR*> Cases[] = {
				{ FString(WidgetAnimationEventPrefix) + TooLong + PartSeparator + TEXT("Started"), TEXT("animation name") },
				{ FString(WidgetAnimationEventPrefix) + TEXT("FadeIn") + PartSeparator + TEXT("Started") + PartSeparator + TooLong, TEXT("user tag") },
			};
			for (const TPair<FString, const TCHAR*>& Case : Cases)
			{
				Error.Reset();
				TestFalse(FString::Printf(TEXT("an overlong %s is refused"), Case.Value), ParseWidgetAnimationEventIdentity(Case.Key, Fields, Error));
				TestTrue(FString::Printf(TEXT("the refusal names the %s (got: %s)"), Case.Value, *Error.Left(200)), Error.Contains(Case.Value));
				TestTrue(FString::Printf(TEXT("and says it is too long (got: %s)"), *Error.Left(200)), Error.Contains(TEXT("characters long")));
			}
		});

		It(TEXT("replaces the ghost BeginPlay of a fresh actor Blueprint with a real node, then refuses a second creation"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefGhostEvent"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			if (!TestNotNull(TEXT("event graph"), Graph))
			{
				return;
			}
			auto CountBeginPlay = [Graph]()
			{
				int32 Count = 0;
				for (const UEdGraphNode* Node : Graph->Nodes)
				{
					const UK2Node_Event* EventNode = Cast<UK2Node_Event>(Node);
					Count += EventNode && EventNode->GetFunctionName() == TEXT("ReceiveBeginPlay") ? 1 : 0;
				}
				return Count;
			};

			FString Error;
			UEdGraphNode* First = UE::BlueprintReferences::CreateEntryPoint(*Graph, TEXT("entry self.ReceiveBeginPlay"), FVector2D(100.0, 200.0), Error);
			if (TestNotNull(FString::Printf(TEXT("the first creation succeeds (%s)"), *Error), First))
			{
				check(First);
				TestTrue(TEXT("an event node"), Cast<UK2Node_Event>(First) != nullptr);
				TestTrue(TEXT("enabled"), First->IsNodeEnabled());
				TestFalse(TEXT("not a ghost"), First->IsAutomaticallyPlacedGhostNode());
				TestEqual(TEXT("reads back"), UBlueprintEditorLibrary::GetNodeReference(First), FString(TEXT("entry self.ReceiveBeginPlay")));
				TestEqual(TEXT("placed at the requested location"), FIntPoint(First->NodePosX, First->NodePosY), FIntPoint(100, 200));
			}
			TestEqual(TEXT("one BeginPlay node"), CountBeginPlay(), 1);

			// A compile gives the skeleton a stub of the same name, which must not turn the second request into a call.
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			Error.Reset();
			for (const TCHAR* Identity : { TEXT("entry self.ReceiveBeginPlay"), TEXT("self.ReceiveBeginPlay") })
			{
				UEdGraphNode* Second = UE::BlueprintReferences::CreateEntryPoint(*Graph, Identity, FVector2D::ZeroVector, Error);
				TestNull(FString::Printf(TEXT("a second creation of '%s' is refused"), Identity), Second);
				TestTrue(TEXT("the message names the identity"), Error.Contains(Identity));
				TestTrue(TEXT("the message names the graph holding the node"), Error.Contains(FString::Printf(TEXT("graph \"%s\""), *Graph->GetName())));
				TestEqual(TEXT("still one BeginPlay node"), CountBeginPlay(), 1);
			}

			UEdGraphNode* Tick = UBlueprintEditorLibrary::CreateEntryPoint(Graph, TEXT("self.ReceiveTick"), FVector2D::ZeroVector);
			if (TestNotNull(TEXT("the entry keyword is optional"), Tick))
			{
				check(Tick);
				TestEqual(TEXT("and the read-back always has it"), UBlueprintEditorLibrary::GetNodeReference(Tick), FString(TEXT("entry self.ReceiveTick")));
			}
		});

		It(TEXT("creates custom and classic input events, refuses a taken custom name, and reads them back as entry points"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefInputEntries"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			const FString KeyF5 = FamilyOf(UK2Node_InputKey::StaticClass()) + EKeys::F5.GetFName().ToString();
			const FString KeyChord = KeyIdentity(EKeys::F6, true, true, true, true);
			const FString Identities[] = {
				CustomEvent(TEXT("Fire")), KeyF5, KeyIdentity(EKeys::F5, true), KeyIdentity(EKeys::F5, false, false, true), KeyChord,
				FamilyOf(UK2Node_InputAction::StaticClass()) + AddActionMapping(TEXT("RefJump")).ToString(),
				FamilyOf(UK2Node_InputAxisEvent::StaticClass()) + AddAxisMapping(TEXT("RefMoveForward")).ToString(),
				FamilyOf(UK2Node_InputAxisKeyEvent::StaticClass()) + EKeys::MouseX.GetFName().ToString(),
				FamilyOf(UK2Node_InputVectorAxisEvent::StaticClass()) + EKeys::Tilt.GetFName().ToString(), FamilyOf(UK2Node_InputTouch::StaticClass()),
			};
			for (const FString& Identity : Identities)
			{
				FString Error;
				UEdGraphNode* Node = CreateEntryPoint(*Graph, EntrySpelling(Identity), FVector2D::ZeroVector, Error);
				if (TestNotNull(FString::Printf(TEXT("creates %s (%s)"), *Identity, *Error), Node))
				{
					check(Node);
					TestEqual(FString::Printf(TEXT("reads back %s"), *Identity), UBlueprintEditorLibrary::GetNodeReference(Node), EntrySpelling(Identity));
				}
			}
			FString Error;
			const FString KeyFamily = FamilyOf(UK2Node_InputKey::StaticClass());
			for (const FString& Identity : Identities)
			{
				// The editor places any number of events for one key and binds each of them; every other entry is one per identity.
				if (Identity.StartsWith(KeyFamily, ESearchCase::CaseSensitive))
				{
					UEdGraphNode* Second = CreateEntryPoint(*Graph, EntrySpelling(Identity), FVector2D::ZeroVector, Error);
					if (TestNotNull(FString::Printf(TEXT("a second %s is created (%s)"), *Identity, *Error), Second))
					{
						check(Second);
						TestEqual(FString::Printf(TEXT("the second reads back %s"), *Identity), UBlueprintEditorLibrary::GetNodeReference(Second), EntrySpelling(Identity));
					}
					continue;
				}
				TestNull(FString::Printf(TEXT("a second %s is refused"), *Identity), CreateEntryPoint(*Graph, Identity, FVector2D::ZeroVector, Error));
				TestTrue(FString::Printf(TEXT("naming the graph for %s"), *Identity), Error.Contains(FString::Printf(TEXT("already implemented in graph \"%s\""), *Graph->GetName())) || Error.Contains(TEXT("Fire")));
			}
			TestNull(TEXT("a taken custom event name is refused"), CreateEntryPoint(*Graph, CustomEvent(TEXT("Fire")), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("the message names the event"), Error.Contains(TEXT("Fire")));
			UEdGraphNode* SameChord = CreateEntryPoint(*Graph, EntrySpelling(ReversedModifiers(KeyChord)), FVector2D::ZeroVector, Error);
			if (TestNotNull(TEXT("the same chord in another modifier order is one more event for that chord"), SameChord))
			{
				check(SameChord);
				TestEqual(TEXT("and reads back in the fixed order"), UBlueprintEditorLibrary::GetNodeReference(SameChord), EntrySpelling(KeyChord));
			}
			const FString Written = ReversedModifiers(KeyIdentity(EKeys::F7, true, true));
			UEdGraphNode* Reordered = CreateEntryPoint(*Graph, EntrySpelling(Written), FVector2D::ZeroVector, Error);
			if (TestNotNull(TEXT("modifiers may be written in any order"), Reordered))
			{
				check(Reordered);
				TestEqual(TEXT("and read back in the fixed order"), UBlueprintEditorLibrary::GetNodeReference(Reordered), EntrySpelling(KeyIdentity(EKeys::F7, true, true)));
			}
			TestNull(TEXT("an unknown modifier is refused"), CreateEntryPoint(*Graph, EntrySpelling(KeyFamily + TEXT("Hyper+") + EKeys::F5.GetFName().ToString()), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("naming the word"), Error.Contains(TEXT("\"Hyper\"")));
			TestTrue(TEXT("and listing the valid ones"), Error.Contains(TEXT("Ctrl, Alt, Shift and Cmd")));
			TestNull(TEXT("a key that does not exist is refused"), CreateEntryPoint(*Graph, EntrySpelling(KeyFamily + TEXT("NoSuchKey")), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("and named"), Error.Contains(TEXT("NoSuchKey")));
		});

		It(TEXT("reads a function's entry node as an entry point and refuses to create it again"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefFunctionEntry"));
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UEdGraph* Function = UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, TEXT("OwnHelper"));
			if (!TestNotNull(TEXT("function graph"), Function))
			{
				return;
			}
			check(EventGraph);
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			TArray<UK2Node_FunctionEntry*> EntryNodes;
			Function->GetNodesOfClass(EntryNodes);
			if (TestEqual(TEXT("one entry node"), EntryNodes.Num(), 1))
			{
				TestEqual(TEXT("reads back"), UBlueprintEditorLibrary::GetNodeReference(EntryNodes[0]), FString(TEXT("entry self.OwnHelper")));
			}
			FString Error;
			for (const TCHAR* Identity : { TEXT("entry self.OwnHelper"), TEXT("self.OwnHelper") })
			{
				TestNull(FString::Printf(TEXT("refuses '%s'"), Identity), CreateEntryPoint(*EventGraph, Identity, FVector2D::ZeroVector, Error));
				TestTrue(TEXT("naming the graph that holds the entry node"), Error.Contains(TEXT("graph \"OwnHelper\"")));
			}
			TestNull(TEXT("an unknown function is refused"), CreateEntryPoint(*EventGraph, TEXT("entry self.NoSuchFunction"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("pointing to AddFunctionGraph"), Error.Contains(AddFunctionGraphName()));
			TestTrue(TEXT("and naming the input"), Error.Contains(TEXT("NoSuchFunction")));
			TestNull(TEXT("a display-name spelling is refused"), CreateEntryPoint(*EventGraph, TEXT("entry Actor.ActorBeginOverlap"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("and names the spelling to use"), Error.Contains(TEXT("Actor.ReceiveActorBeginOverlap")));
			UBlueprintEditorLibrary::CreateEntryPoint(EventGraph, CustomEvent(TEXT("Spark")), FVector2D::ZeroVector);
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			TestNull(TEXT("an existing custom event is refused"), CreateEntryPoint(*EventGraph, EntrySpelling(SelfMember(TEXT("Spark"))), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("and spelled as a custom event"), Error.Contains(EntrySpelling(CustomEvent(TEXT("Spark")))));
			TestNull(TEXT("a callable function from elsewhere is refused"), CreateEntryPoint(*EventGraph, TEXT("entry KismetSystemLibrary.PrintString"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("pointing to the call creator"), Error.Contains(FString::Printf(TEXT("%s(\"%s\")"), *CreateNodeFromReferenceName(), *MemberOfClass(UKismetSystemLibrary::StaticClass(), TEXT("PrintString")))));
			TestNull(TEXT("an inherited callable function is refused"), CreateEntryPoint(*EventGraph, TEXT("entry self.K2_SetActorLocation"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("pointing to the call creator as well"), Error.Contains(FString::Printf(TEXT("%s(\"%s\")"), *CreateNodeFromReferenceName(), *SelfMember(TEXT("K2_SetActorLocation")))));
			TestNull(TEXT("a timeline anchor is refused"), CreateEntryPoint(*EventGraph, TokenOf(UK2Node_Timeline::StaticClass()), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("naming AddTimeline"), Error.Contains(AddTimelineName()));
			TestNull(TEXT("an add-component anchor is refused"), CreateEntryPoint(*EventGraph, EntrySpelling(TokenOf(UK2Node_AddComponent::StaticClass())), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("naming AddComponentNode"), Error.Contains(AddComponentNodeName()));
			TestNull(TEXT("a token node is refused"), CreateEntryPoint(*EventGraph, TokenOf(UK2Node_MakeArray::StaticClass()), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("naming CreateNodeFromReference"), Error.Contains(CreateNodeFromReferenceName()));
			TestNull(TEXT("a signature naming a function by its display name is refused"), CreateEntryPoint(*EventGraph, SignatureEvent(TEXT("Actor.ActorBeginOverlap"), TEXT("Handler")), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("and names the spelling to use"), Error.Contains(TEXT("Actor.ReceiveActorBeginOverlap")));
			TestNull(TEXT("a node verb is not an entry point"), CreateEntryPoint(*EventGraph, TEXT("set self.Health"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("pointing to CreateNodeFromReference"), Error.Contains(CreateNodeFromReferenceName()));
		});

		It(TEXT("reads a handler of a class that registers custom-named spawners only for a registered name"), [this]()
		{
			using namespace UE::BlueprintReferences;
			const UBlueprintEventNodeSpawner* Registered = nullptr;
			const FBlueprintActionDatabase::FActionRegistry& Registry = FBlueprintActionDatabase::Get().GetAllActions();
			for (auto It(Registry.CreateConstIterator()); It && !Registered; ++It)
			{
				for (const TObjectPtr<UBlueprintNodeSpawner>& Candidate : It->Value)
				{
					const UBlueprintEventNodeSpawner* EventSpawner = Cast<UBlueprintEventNodeSpawner>(Candidate.Get());
					if (!EventSpawner || !EventSpawner->IsForCustomEvent() || !EventSpawner->NodeClass || EventSpawner->NodeClass == UK2Node_Event::StaticClass()
						|| !EventSpawner->NodeClass->IsChildOf(UK2Node_Event::StaticClass()) || EventSpawner->NodeClass->IsChildOf(UK2Node_CustomEvent::StaticClass()))
					{
						continue;
					}
					const UK2Node_Event* Template = Cast<UK2Node_Event>(EventSpawner->GetTemplateNode());
					if (Template && Template->FindEventSignatureFunction() && !Template->CustomFunctionName.IsNone())
					{
						Registered = EventSpawner;
						break;
					}
				}
			}
			if (!Registered)
			{
				AddInfo(TEXT("no loaded node class registers custom-named handler spawners (such as the gameplay cue event); skipped"));
				return;
			}
			const UK2Node_Event* Template = Cast<UK2Node_Event>(Registered->GetTemplateNode());
			check(Template);
			AddInfo(FString::Printf(TEXT("using %s registered for '%s'"), *Registered->NodeClass->GetName(), *Template->CustomFunctionName.ToString()));
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefRegisteredHandler"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			const auto MakeHandler = [Graph, Registered, Template](FName Name)
			{
				UK2Node_Event* Handler = NewObject<UK2Node_Event>(Graph, Registered->NodeClass);
				Handler->EventReference = Template->EventReference;
				Handler->CustomFunctionName = Name;
				Handler->bOverrideFunction = false;
				Graph->AddNode(Handler, false, false);
				return Handler;
			};
			UK2Node_Event* Known = MakeHandler(Template->CustomFunctionName);
			// Adding the node may dirty the package; only the read is under test.
			Blueprint->GetOutermost()->SetDirtyFlag(false);
			const FString Reference = GetNodeReference(*Known);
			TestTrue(TEXT("a node for a registered name reads as a signature entry point"), Reference.StartsWith(EntrySpelling(UE::BlueprintReferences::SignatureEventPrefix)));
			TestTrue(TEXT("naming the handler"), Reference.EndsWith(FString(UE::BlueprintReferences::PartSeparator) + Template->CustomFunctionName.ToString()));
			TestEqual(TEXT("and reads the same again"), GetNodeReference(*Known), Reference);
			TestFalse(TEXT("without dirtying the package"), Blueprint->GetOutermost()->IsDirty());
			TestTrue(TEXT("a node whose name no spawner registers reads as nothing"), GetNodeReference(*MakeHandler(TEXT("NoSuchRegisteredHandler"))).IsEmpty());

			// The gameplay cue registration also covers the bare root tag, and a plain event carrying that signature and name would be made as
			// the registered class, so it reads as nothing.
			const FString RootReference = GetNodeReference(*MakeHandler(TEXT("GameplayCue")));
			UK2Node_Event* PlainRoot = NewObject<UK2Node_Event>(Graph);
			PlainRoot->EventReference = Template->EventReference;
			PlainRoot->CustomFunctionName = TEXT("GameplayCue");
			PlainRoot->bOverrideFunction = false;
			Graph->AddNode(PlainRoot, false, false);
			if (RootReference.IsEmpty())
			{
				AddInfo(TEXT("the root tag is not registered here; the plain-event and refusal cases were skipped"));
			}
			else
			{
				TestTrue(TEXT("a plain event with a registered name reads as nothing"), GetNodeReference(*PlainRoot).IsEmpty());
				UEdGraph* OrdinaryGraph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefRegisteredOrdinary")));
				check(OrdinaryGraph);
				FString Error;
				TestNull(TEXT("a registered handler in a graph whose filter rejects it is refused"), CreateEntryPoint(*OrdinaryGraph, RootReference, FVector2D::ZeroVector, Error));
				TestTrue(TEXT("saying the handler is not allowed there"), Error.Contains(TEXT("not allowed there")) && Error.Contains(RootReference));
			}

			// With the interface the registration's filter accepts the graph, and creation makes the registered class.
			const UClass* CueInterface = FindObject<UClass>(nullptr, TEXT("/Script/GameplayAbilities.GameplayCueInterface"));
			if (!CueInterface)
			{
				AddInfo(TEXT("GameplayAbilities is not loaded; the creation round trip was skipped"));
				return;
			}
			UBlueprint* Implementer = NewBlueprint(TEXT("BP_RefCueImplementer"));
			UEdGraph* ImplementerGraph = UBlueprintEditorLibrary::FindEventGraph(Implementer);
			check(ImplementerGraph);
			if (!TestTrue(TEXT("the Blueprint implements the cue interface"), FBlueprintEditorUtils::ImplementNewInterface(Implementer, CueInterface->GetClassPathName())))
			{
				return;
			}
			UBlueprintEditorLibrary::CompileBlueprint(Implementer);
			FString CreateError;
			UEdGraphNode* CueNode = CreateEntryPoint(*ImplementerGraph, Reference, FVector2D::ZeroVector, CreateError);
			if (TestNotNull(FString::Printf(TEXT("a registered handler is created (%s)"), *CreateError), CueNode))
			{
				check(CueNode);
				TestTrue(TEXT("as the registered class"), CueNode->GetClass() == Registered->NodeClass);
				TestEqual(TEXT("and reads back unchanged"), GetNodeReference(*CueNode), Reference);
			}
		});

		It(TEXT("refuses a node kind its graph does not allow, whichever creator makes the node"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefGate"));
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UEdGraph* Function = UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, TEXT("GateFunction"));
			UEdGraph* Construction = FBlueprintEditorUtils::FindUserConstructionScript(Blueprint);
			if (!TestNotNull(TEXT("function graph"), Function) || !TestNotNull(TEXT("event graph"), EventGraph))
			{
				return;
			}
			check(Function && EventGraph);
			FString Error;
			TestNull(TEXT("a latent call is refused in a function graph"), CreateNodeFromReference(*Function, TEXT("KismetSystemLibrary.Delay"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("saying the node is not allowed there"), Error.Contains(TEXT("not allowed there")));
			TestTrue(TEXT("naming the input"), Error.Contains(TEXT("KismetSystemLibrary.Delay")));
			TestTrue(TEXT("and the graph"), Error.Contains(TEXT("GateFunction")));
			TestNotNull(TEXT("and allowed in an event graph"), CreateNodeFromReference(*EventGraph, TEXT("KismetSystemLibrary.Delay"), FVector2D::ZeroVector, Error));
			TestNotNull(TEXT("an ordinary call works in a function graph"), CreateNodeFromReference(*Function, TEXT("KismetSystemLibrary.PrintString"), FVector2D::ZeroVector, Error));
			TestNotNull(TEXT("a token node works in an event graph"), CreateNodeFromReference(*EventGraph, TokenOf(UK2Node_SpawnActorFromClass::StaticClass()), FVector2D::ZeroVector, Error));
			if (!TestNotNull(TEXT("construction script"), Construction))
			{
				return;
			}
			check(Construction);
			TestNull(TEXT("a node barred from construction scripts is refused there"), CreateNodeFromReference(*Construction, TokenOf(UK2Node_SpawnActorFromClass::StaticClass()), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("with the same wording"), Error.Contains(TEXT("not allowed")));
			TestNotNull(TEXT("an ordinary call still works in the construction script"), CreateNodeFromReference(*Construction, TEXT("KismetSystemLibrary.PrintString"), FVector2D::ZeroVector, Error));
		});

		It(TEXT("refuses the calls and macros the editor would not place in a graph"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefPlacement"));
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UEdGraph* Function = UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, TEXT("PlacementFunction"));
			if (!TestNotNull(TEXT("function graph"), Function) || !TestNotNull(TEXT("event graph"), EventGraph))
			{
				return;
			}
			check(Function && EventGraph);
			FString Error;

			// A latent macro: a macro graph that holds a latent call.
			UEdGraph* Macro = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("LatentMacro"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddMacroGraph(Blueprint, Macro, /*bIsUserCreated*/ true, nullptr);
			TestNotNull(TEXT("a latent call is allowed in a macro graph"), CreateNodeFromReference(*Macro, TEXT("KismetSystemLibrary.Delay"), FVector2D::ZeroVector, Error));
			TestNull(TEXT("a latent macro is refused in a function graph"), CreateNodeFromReference(*Function, TEXT("self.LatentMacro"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("saying it is not allowed there"), Error.Contains(TEXT("not allowed there")));
			TestTrue(TEXT("naming the input and the graph"), Error.Contains(TEXT("self.LatentMacro")) && Error.Contains(TEXT("PlacementFunction")));
			TestNotNull(TEXT("and allowed in an event graph"), CreateNodeFromReference(*EventGraph, TEXT("self.LatentMacro"), FVector2D::ZeroVector, Error));
			TestNull(TEXT("a macro is refused in its own graph"), CreateNodeFromReference(*Macro, TEXT("self.LatentMacro"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("with the same wording"), Error.Contains(TEXT("not allowed there")));

			// Another Blueprint's macro and private function.
			UBlueprint* Other = NewBlueprint(TEXT("BP_RefPlacementOther"));
			UEdGraph* OtherMacro = FBlueprintEditorUtils::CreateNewGraph(Other, TEXT("OtherMacro"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddMacroGraph(Other, OtherMacro, /*bIsUserCreated*/ true, nullptr);
			UEdGraph* PrivateGraph = UBlueprintEditorLibrary::AddFunctionGraph(Other, TEXT("PrivateFunction"));
			if (!TestNotNull(TEXT("the other Blueprint's function"), PrivateGraph))
			{
				return;
			}
			TArray<UK2Node_FunctionEntry*> EntryNodes;
			PrivateGraph->GetNodesOfClass(EntryNodes);
			if (TestEqual(TEXT("one entry node"), EntryNodes.Num(), 1))
			{
				EntryNodes[0]->AddExtraFlags(FUNC_Private);
			}
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Other);
			UBlueprintEditorLibrary::CompileBlueprint(Other);
			FBlueprintActionDatabase::Get().RefreshAssetActions(Other);
			const FString OtherPackage = Other->GetOutermost()->GetName();
			TestNull(TEXT("a macro of another Blueprint is refused"), CreateNodeFromReference(*EventGraph, OtherPackage + TEXT(".OtherMacro"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("saying it is not allowed there"), Error.Contains(TEXT("not allowed there")));
			TestNull(TEXT("a private function of another Blueprint is refused"), CreateNodeFromReference(*EventGraph, OtherPackage + TEXT(".PrivateFunction"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("saying so"), Error.Contains(TEXT("not allowed there")) && Error.Contains(TEXT("private or protected")));
			TestNotNull(TEXT("an ordinary call works in a function graph"), CreateNodeFromReference(*Function, TEXT("KismetSystemLibrary.PrintString"), FVector2D::ZeroVector, Error));
		});

		It(TEXT("refuses another Blueprint's private variable and lists it only on its own Blueprint"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Owner = NewBlueprint(TEXT("BP_RefPrivateOwner"));
			UBlueprint* Host = NewBlueprint(TEXT("BP_RefPrivateHost"));
			UEdGraph* OwnerGraph = UBlueprintEditorLibrary::FindEventGraph(Owner);
			UEdGraph* HostGraph = UBlueprintEditorLibrary::FindEventGraph(Host);
			if (!TestNotNull(TEXT("owner graph"), OwnerGraph) || !TestNotNull(TEXT("host graph"), HostGraph))
			{
				return;
			}
			check(OwnerGraph && HostGraph);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			// Fixtures of earlier tests stay loaded, so the names are unique to this test.
			const FString PrivateName = FTestAssetSandbox::UniqueName(TEXT("SecretValue"));
			const FString PublicName = FTestAssetSandbox::UniqueName(TEXT("OpenValue"));
			UBlueprintEditorLibrary::AddMemberVariable(Owner, FName(*PrivateName), IntType);
			UBlueprintEditorLibrary::AddMemberVariable(Owner, FName(*PublicName), IntType);
			FBlueprintEditorUtils::SetBlueprintVariableMetaData(Owner, FName(*PrivateName), nullptr, FBlueprintMetadata::MD_Private, TEXT("true"));
			UBlueprintEditorLibrary::CompileBlueprint(Owner);
			FBlueprintActionDatabase::Get().RefreshAssetActions(Owner);
			const FString OwnerPackage = Owner->GetOutermost()->GetName();
			FString Error;
			for (const FString& Reference : { OwnerPackage + TEXT(".") + PrivateName, MakeReference(EReferenceVerb::Set, OwnerPackage + TEXT(".") + PrivateName) })
			{
				TestNull(FString::Printf(TEXT("'%s' is refused on another Blueprint"), *Reference), CreateNodeFromReference(*HostGraph, Reference, FVector2D::ZeroVector, Error));
				TestTrue(FString::Printf(TEXT("saying the variable is private (%s)"), *Error), Error.Contains(PrivateName) && Error.Contains(TEXT("is private")));
			}
			TestNotNull(FString::Printf(TEXT("a public variable of the same Blueprint is still created (%s)"), *Error),
				CreateNodeFromReference(*HostGraph, OwnerPackage + TEXT(".") + PublicName, FVector2D::ZeroVector, Error));
			const auto ListsPrivate = [&PrivateName](const TArray<FBlueprintNodeReferenceMatch>& Matches)
			{
				return Matches.ContainsByPredicate([&PrivateName](const FBlueprintNodeReferenceMatch& Match) { return Match.Reference.EndsWith(TEXT(".") + PrivateName); });
			};
			TestFalse(TEXT("the host's palette does not list the private variable"), ListsPrivate(FindNodeReferences(*HostGraph, PrivateName)));
			TestTrue(TEXT("the owner's palette lists it"), ListsPrivate(FindNodeReferences(*OwnerGraph, PrivateName)));
			TestNotNull(FString::Printf(TEXT("the owner's own graph creates it (%s)"), *Error), CreateNodeFromReference(*OwnerGraph, SelfMember(PrivateName), FVector2D::ZeroVector, Error));
		});

		It(TEXT("refuses a classic input event in a Blueprint that does not support input events"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UAnimBlueprintFactory* Factory = NewObject<UAnimBlueprintFactory>();
			Factory->ParentClass = UAnimInstance::StaticClass();
			UBlueprint* AnimBlueprint = Cast<UBlueprint>(NewSandboxAsset(FTestAssetSandbox::UniqueName(TEXT("ABP_RefNoInput")), UAnimBlueprint::StaticClass(), Factory));
			if (!TestNotNull(TEXT("animation Blueprint"), AnimBlueprint))
			{
				return;
			}
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(AnimBlueprint);
			if (!Graph)
			{
				AddInfo(TEXT("the animation Blueprint has no event graph in this build; skipped"));
				return;
			}
			FString Error;
			const FString SpaceBarIdentity = FamilyOf(UK2Node_InputKey::StaticClass()) + EKeys::SpaceBar.GetFName().ToString();
			TestNull(TEXT("a key event is refused"), CreateEntryPoint(*Graph, EntrySpelling(SpaceBarIdentity), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("saying it is not allowed there"), Error.Contains(TEXT("not allowed there")));
			TestTrue(TEXT("naming the input and the graph"), Error.Contains(SpaceBarIdentity) && Error.Contains(Graph->GetName()));
			TestNull(TEXT("an action event is refused"), CreateEntryPoint(*Graph, FamilyOf(UK2Node_InputAction::StaticClass()) + TEXT("Jump"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("the same way"), Error.Contains(TEXT("not allowed there")));
		});

		It(TEXT("lists every function with the references that call it and implement it"), [this]()
		{
			using namespace UE::BlueprintReferences;

			// Creates every listed call and unimplemented entry point and checks that each reads back as listed. Implemented entry points are
			// checked against the read-back of the Blueprint's nodes by the caller.
			const auto RoundTripAll = [this](UEdGraph& Graph, const TArray<FBlueprintFunctionReference>& References)
			{
				FString Error;
				for (const FBlueprintFunctionReference& Reference : References)
				{
					if (!Reference.CallReference.IsEmpty())
					{
						UEdGraphNode* Call = CreateNodeFromReference(Graph, Reference.CallReference, FVector2D::ZeroVector, Error);
						if (TestNotNull(FString::Printf(TEXT("creates the call %s (%s)"), *Reference.CallReference, *Error), Call))
						{
							check(Call);
							TestEqual(FString::Printf(TEXT("the call reads back %s"), *Reference.CallReference), GetNodeReference(*Call), Reference.CallReference);
						}
					}
					if (!Reference.EntryReference.IsEmpty() && !Reference.bIsImplemented)
					{
						UEdGraphNode* Entry = CreateEntryPoint(Graph, Reference.EntryReference, FVector2D::ZeroVector, Error);
						if (TestNotNull(FString::Printf(TEXT("implements %s (%s)"), *Reference.EntryReference, *Error), Entry))
						{
							check(Entry);
							TestEqual(FString::Printf(TEXT("%s reads back"), *Reference.EntryReference), GetNodeReference(*Entry), Reference.EntryReference);
							TestEqual(FString::Printf(TEXT("%s came out as the listed form"), *Reference.EntryReference), Cast<UK2Node_FunctionEntry>(Entry) != nullptr,
								Reference.ImplementedAs == EBlueprintImplementationForm::FunctionGraph);
						}
					}
				}
			};
			const auto NodeReadBacks = [](UBlueprint& Blueprint)
			{
				TSet<FString> ReadBacks;
				TArray<UEdGraph*> AllGraphs;
				Blueprint.GetAllGraphs(AllGraphs);
				for (const UEdGraph* BlueprintGraph : AllGraphs)
				{
					for (const UEdGraphNode* Node : BlueprintGraph->Nodes)
					{
						ReadBacks.Add(GetNodeReference(*Node));
					}
				}
				return ReadBacks;
			};
			const auto EntryReferences = [](const TArray<FBlueprintFunctionReference>& References)
			{
				TSet<FString> Entries;
				for (const FBlueprintFunctionReference& Reference : References)
				{
					if (!Reference.EntryReference.IsEmpty())
					{
						Entries.Add(Reference.EntryReference);
					}
				}
				return Entries;
			};

			UBlueprint* Parent = NewBlueprint(TEXT("BP_RefListParent"));
			if (!TestNotNull(TEXT("the parent implements an event as a function graph"), UBlueprintEditorLibrary::AddFunctionOverride(Parent, TEXT("ReceiveDestroyed"))))
			{
				return;
			}
			UBlueprintEditorLibrary::CompileBlueprint(Parent);
			UBlueprint* Child = NewBlueprint(TEXT("BP_RefListChild"), Parent->GeneratedClass);
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Child);
			if (!TestNotNull(TEXT("event graph"), Graph) || !TestNotNull(TEXT("local function"), UBlueprintEditorLibrary::AddFunctionGraph(Child, TEXT("LocalFn"))))
			{
				return;
			}
			check(Graph);
			FString Error;
			TestNotNull(TEXT("a custom event"), CreateEntryPoint(*Graph, EntrySpelling(CustomEvent(TEXT("Fire"))), FVector2D::ZeroVector, Error));
			FEdGraphPinType ListedIntType;
			ListedIntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddEventDispatcher(Child, TEXT("OnListed"));
			UBlueprintEditorLibrary::AddEventDispatcherParameter(Child, TEXT("OnListed"), TEXT("Damage"), ListedIntType);
			UBlueprintEditorLibrary::CompileBlueprint(Child);
			TestNotNull(TEXT("a dispatcher handler"), CreateEntryPoint(*Graph, EntrySpelling(SignatureEvent(SelfMember(TEXT("OnListed")), TEXT("HandleListed"))), FVector2D::ZeroVector, Error));
			TestNotNull(TEXT("an implemented native event"), CreateEntryPoint(*Graph, TEXT("entry self.ReceiveBeginPlay"), FVector2D::ZeroVector, Error));
			UBlueprintEditorLibrary::CompileBlueprint(Child);

			const TArray<FBlueprintFunctionReference> References = UBlueprintEditorLibrary::ListFunctionReferences(Child);
			struct FExpected
			{
				FString Entry;
				EBlueprintImplementationForm Form;
				bool bImplemented;
				FString Call;
			};
			const FExpected Expected[] = {
				{ EntrySpelling(SelfMember(TEXT("LocalFn"))), EBlueprintImplementationForm::FunctionGraph, true, SelfMember(TEXT("LocalFn")) },
				{ EntrySpelling(CustomEvent(TEXT("Fire"))), EBlueprintImplementationForm::EventNode, true, SelfMember(TEXT("Fire")) },
				{ EntrySpelling(SignatureEvent(SelfMember(TEXT("OnListed")), TEXT("HandleListed"))), EBlueprintImplementationForm::EventNode, true, SelfMember(TEXT("HandleListed")) },
				{ EntrySpelling(SelfMember(TEXT("ReceiveBeginPlay"))), EBlueprintImplementationForm::EventNode, true, FString() },
				{ EntrySpelling(SelfMember(TEXT("ReceiveActorOnClicked"))), EBlueprintImplementationForm::EventNode, false, FString() },
				{ EntrySpelling(SelfMember(TEXT("ReceiveDestroyed"))), EBlueprintImplementationForm::FunctionGraph, false, FString() },
			};
			for (const FExpected& Case : Expected)
			{
				const FBlueprintFunctionReference* Found = References.FindByPredicate([&Case](const FBlueprintFunctionReference& Reference) { return Reference.EntryReference == Case.Entry; });
				if (!TestNotNull(FString::Printf(TEXT("lists %s"), *Case.Entry), Found))
				{
					continue;
				}
				check(Found);
				TestTrue(FString::Printf(TEXT("%s is implemented as the expected form"), *Case.Entry), Found->ImplementedAs == Case.Form);
				TestEqual(FString::Printf(TEXT("%s implemented"), *Case.Entry), Found->bIsImplemented, Case.bImplemented);
				TestEqual(FString::Printf(TEXT("%s call reference"), *Case.Entry), Found->CallReference, Case.Call);
			}

			// Every reference the listing gives round trips, and implementing things does not change any entry reference.
			const TSet<FString> EntriesBefore = EntryReferences(References);
			TestTrue(TEXT("the listing is not empty"), EntriesBefore.Num() > 0);
			RoundTripAll(*Graph, References);
			const TArray<FBlueprintFunctionReference> After = UBlueprintEditorLibrary::ListFunctionReferences(Child);
			const TSet<FString> EntriesAfter = EntryReferences(After);
			TestTrue(TEXT("the same entry references are listed after implementing them"), EntriesBefore.Num() == EntriesAfter.Num() && EntriesBefore.Includes(EntriesAfter));
			const TSet<FString> ReadBacks = NodeReadBacks(*Child);
			for (const FBlueprintFunctionReference& Reference : After)
			{
				if (!Reference.EntryReference.IsEmpty())
				{
					TestTrue(FString::Printf(TEXT("%s is implemented now"), *Reference.EntryReference), Reference.bIsImplemented);
					TestTrue(FString::Printf(TEXT("and an implemented node reads back %s"), *Reference.EntryReference), ReadBacks.Contains(Reference.EntryReference));
				}
			}
			AddInfo(FString::Printf(TEXT("%d references round tripped"), References.Num()));

			// Interface members: a Blueprint interface with an event-shaped member and one with an output, implemented by a child Blueprint.
			UBlueprint* Interface = NewBlueprint(TEXT("BPI_RefList"), UInterface::StaticClass(), BPTYPE_Interface);
			UEdGraph* EventMember = UBlueprintEditorLibrary::AddFunctionGraph(Interface, TEXT("InterfaceEvent"));
			UEdGraph* ValueMember = UBlueprintEditorLibrary::AddFunctionGraph(Interface, TEXT("InterfaceValue"));
			if (!TestNotNull(TEXT("the interface's members"), EventMember) || !TestNotNull(TEXT("and its second member"), ValueMember))
			{
				return;
			}
			TArray<UK2Node_FunctionEntry*> ValueEntries;
			ValueMember->GetNodesOfClass(ValueEntries);
			if (!TestEqual(TEXT("one entry node"), ValueEntries.Num(), 1))
			{
				return;
			}
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UK2Node_FunctionResult* Result = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(ValueEntries[0]);
			if (!TestNotNull(TEXT("a result node"), Result))
			{
				return;
			}
			check(Result);
			Result->CreateUserDefinedPin(TEXT("Value"), IntType, EGPD_Input);
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Interface);
			UBlueprintEditorLibrary::CompileBlueprint(Interface);

			UBlueprint* Implementer = NewBlueprint(TEXT("BP_RefListImplementer"));
			UEdGraph* ImplementerGraph = UBlueprintEditorLibrary::FindEventGraph(Implementer);
			check(ImplementerGraph);
			if (!TestTrue(TEXT("the child implements the interface"), FBlueprintEditorUtils::ImplementNewInterface(Implementer, Interface->GeneratedClass->GetClassPathName())))
			{
				return;
			}
			UBlueprintEditorLibrary::CompileBlueprint(Implementer);
			const TArray<FBlueprintFunctionReference> InterfaceReferences = UBlueprintEditorLibrary::ListFunctionReferences(Implementer);
			const FBlueprintFunctionReference* EventListed = nullptr;
			const FBlueprintFunctionReference* ValueListed = nullptr;
			for (const FBlueprintFunctionReference& Reference : InterfaceReferences)
			{
				if (Reference.EntryReference.EndsWith(TEXT(".InterfaceEvent")))
				{
					TestNull(TEXT("the event member is listed once"), EventListed);
					EventListed = &Reference;
				}
				else if (Reference.EntryReference.EndsWith(TEXT(".InterfaceValue")))
				{
					TestNull(TEXT("the member with an output is listed once"), ValueListed);
					ValueListed = &Reference;
				}
			}
			if (TestNotNull(TEXT("the event member is listed"), EventListed))
			{
				check(EventListed);
				TestTrue(TEXT("as an event node"), EventListed->ImplementedAs == EBlueprintImplementationForm::EventNode);
				TestFalse(TEXT("not yet implemented"), EventListed->bIsImplemented);
			}
			if (TestNotNull(TEXT("the member with an output is listed"), ValueListed))
			{
				check(ValueListed);
				TestTrue(TEXT("as a function graph"), ValueListed->ImplementedAs == EBlueprintImplementationForm::FunctionGraph);
			}
			RoundTripAll(*ImplementerGraph, InterfaceReferences);
			const TSet<FString> ImplementerReadBacks = NodeReadBacks(*Implementer);
			for (const FBlueprintFunctionReference& Reference : UBlueprintEditorLibrary::ListFunctionReferences(Implementer))
			{
				if (Reference.EntryReference.EndsWith(TEXT(".InterfaceEvent")) || Reference.EntryReference.EndsWith(TEXT(".InterfaceValue")))
				{
					TestTrue(FString::Printf(TEXT("%s is implemented now"), *Reference.EntryReference), Reference.bIsImplemented);
					TestTrue(FString::Printf(TEXT("and reads back from its node: %s"), *Reference.EntryReference), ImplementerReadBacks.Contains(Reference.EntryReference));
				}
			}
		});

		It(TEXT("implements a function a parent Blueprint implemented as a function graph the same way"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Parent = NewBlueprint(TEXT("BP_RefParentImpl"));
			if (!TestNotNull(TEXT("the parent implements the event as a function graph"), UBlueprintEditorLibrary::AddFunctionOverride(Parent, TEXT("ReceiveDestroyed"))))
			{
				return;
			}
			UBlueprintEditorLibrary::CompileBlueprint(Parent);
			UBlueprint* Child = NewBlueprint(TEXT("BP_RefChildImpl"), Parent->GeneratedClass);
			UEdGraph* ChildGraph = UBlueprintEditorLibrary::FindEventGraph(Child);
			if (!TestNotNull(TEXT("child event graph"), ChildGraph))
			{
				return;
			}
			check(ChildGraph);
			// The editor files such a function with the functions, so the lists follow.
			const auto Find = [](const TArray<FBlueprintFunctionInfo>& Infos) -> const FBlueprintFunctionInfo*
			{
				return Infos.FindByPredicate([](const FBlueprintFunctionInfo& Info) { return Info.Name == TEXT("ReceiveDestroyed"); });
			};
			TArray<FBlueprintFunctionInfo> Functions = UBlueprintEditorLibrary::ListFunctions(Child);
			const FBlueprintFunctionInfo* Listed = Find(Functions);
			if (TestNotNull(TEXT("the child lists it among the functions"), Listed))
			{
				check(Listed);
				TestFalse(TEXT("not yet implemented"), Listed->bIsImplemented);
			}
			const TArray<FBlueprintFunctionInfo> Events = UBlueprintEditorLibrary::ListEvents(Child);
			TestNull(TEXT("and not among the events"), Find(Events));
			FString Error;
			UEdGraphNode* Node = CreateEntryPoint(*ChildGraph, TEXT("entry self.ReceiveDestroyed"), FVector2D::ZeroVector, Error);
			if (TestNotNull(FString::Printf(TEXT("creates an override graph (%s)"), *Error), Node))
			{
				check(Node);
				TestTrue(TEXT("a function entry node, not an event"), Cast<UK2Node_FunctionEntry>(Node) != nullptr);
				TestEqual(TEXT("reads back"), GetNodeReference(*Node), FString(TEXT("entry self.ReceiveDestroyed")));
				// The editor's own rule gives the same answer, so a parent call works in the new graph.
				UEdGraphNode* ParentCall = CreateNodeFromReference(*Node->GetGraph(), TEXT("parent.ReceiveDestroyed"), FVector2D::ZeroVector, Error);
				if (TestNotNull(FString::Printf(TEXT("a parent call works in the override graph (%s)"), *Error), ParentCall))
				{
					check(ParentCall);
					TestEqual(TEXT("and reads back"), GetNodeReference(*ParentCall), FString(TEXT("parent.ReceiveDestroyed")));
				}
			}
			Functions = UBlueprintEditorLibrary::ListFunctions(Child);
			Listed = Find(Functions);
			if (TestNotNull(TEXT("the override stays among the functions"), Listed))
			{
				check(Listed);
				TestTrue(TEXT("and shows as implemented"), Listed->bIsImplemented);
			}
			TestNull(TEXT("a second creation is refused"), CreateEntryPoint(*ChildGraph, TEXT("entry self.ReceiveDestroyed"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("naming the graph"), Error.Contains(TEXT("already implemented in graph")));
			UEdGraph* PlainGraph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefPlainImpl")));
			check(PlainGraph);
			UEdGraphNode* PlainNode = CreateEntryPoint(*PlainGraph, TEXT("entry self.ReceiveBeginPlay"), FVector2D::ZeroVector, Error);
			TestTrue(TEXT("a native event still becomes an event node"), Cast<UK2Node_Event>(PlainNode) != nullptr);
			const TArray<FBlueprintFunctionInfo> PlainEvents = UBlueprintEditorLibrary::ListEvents(PlainGraph->GetTypedOuter<UBlueprint>());
			const FBlueprintFunctionInfo* PlainListed = PlainEvents.FindByPredicate([](const FBlueprintFunctionInfo& Info) { return Info.Name == TEXT("ReceiveBeginPlay"); });
			if (TestNotNull(TEXT("and stays among the events"), PlainListed))
			{
				check(PlainListed);
				TestTrue(TEXT("as implemented"), PlainListed->bIsImplemented);
			}
		});

		It(TEXT("calls the parent from an event override and refuses an unknown parent member with candidates"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefParentCall"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			FString Error;
			if (!TestNotNull(TEXT("event override"), CreateEntryPoint(*Graph, TEXT("entry self.ReceiveBeginPlay"), FVector2D::ZeroVector, Error)))
			{
				return;
			}
			UEdGraphNode* ParentCall = CreateNodeFromReference(*Graph, TEXT("parent.ReceiveBeginPlay"), FVector2D::ZeroVector, Error);
			if (TestNotNull(FString::Printf(TEXT("a parent call works in the event graph (%s)"), *Error), ParentCall))
			{
				check(ParentCall);
				TestEqual(TEXT("and reads back"), GetNodeReference(*ParentCall), FString(TEXT("parent.ReceiveBeginPlay")));
			}
			TestNull(TEXT("an unknown parent member is refused"), CreateNodeFromReference(*Graph, TEXT("parent.NoSuchThing"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("naming the input"), Error.Contains(TEXT("NoSuchThing")));
			TestTrue(TEXT("and listing candidates"), Error.Contains(TEXT("Functions include")));
		});

		It(TEXT("lists only the standard macros a graph accepts, and every listed one creates"), [this]()
		{
			using namespace UE::BlueprintReferences;
			const UBlueprint* Library = LoadObject<UBlueprint>(nullptr, *StandardMacro(FPackageName::GetShortName(UE::BlueprintGraph::StandardMacrosLibraryPath)), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!TestNotNull(TEXT("the standard macro library"), Library))
			{
				return;
			}
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefMacroListing"));
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UEdGraph* Function = UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, TEXT("MacroListingFunction"));
			UEdGraph* OwnMacro = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("OwnMacroGraph"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddMacroGraph(Blueprint, OwnMacro, /*bIsUserCreated*/ true, nullptr);
			if (!TestNotNull(TEXT("graphs"), EventGraph) || !TestNotNull(TEXT("function graph"), Function))
			{
				return;
			}
			check(EventGraph && Function);
			int32 Listed = 0;
			int32 Unlisted = 0;
			for (UEdGraph* Graph : { EventGraph, Function, OwnMacro })
			{
				for (const UEdGraph* MacroGraph : Library->MacroGraphs)
				{
					if (!MacroGraph || MacroGraph->HasAnyFlags(RF_Transient))
					{
						continue;
					}
					const FString Reference = StandardMacro(MacroGraph->GetName());
					if (UBlueprintEditorLibrary::GetPaletteEntriesForReference(Graph, Reference).IsEmpty())
					{
						++Unlisted;
						continue;
					}
					++Listed;
					FString Error;
					UEdGraphNode* Node = CreateNodeFromReference(*Graph, Reference, FVector2D::ZeroVector, Error);
					TestNotNull(FString::Printf(TEXT("the listed macro %s creates in %s (%s)"), *Reference, *Graph->GetName(), *Error), Node);
				}
			}
			AddInfo(FString::Printf(TEXT("%d standard macro listings created, %d not listed for their graph"), Listed, Unlisted));
			TestTrue(TEXT("standard macros are listed"), Listed > 0);
		});

		It(TEXT("creates nodes the way the editor does, so they validate and compile"), [this]()
		{
			using namespace UE::BlueprintReferences;
			const auto CheckBlueprint = [this](UBlueprint& Blueprint)
			{
				TArray<UEdGraph*> Graphs;
				Blueprint.GetAllGraphs(Graphs);
				TSet<FGuid> Guids;
				int32 NodeCount = 0;
				FCompilerResultsLog Validation;
				Validation.bSilentMode = true;
				for (const UEdGraph* Graph : Graphs)
				{
					for (UEdGraphNode* Node : Graph->Nodes)
					{
						++NodeCount;
						TestTrue(FString::Printf(TEXT("%s in %s has a guid"), *Node->GetClass()->GetName(), *Graph->GetName()), Node->NodeGuid.IsValid());
						TestFalse(FString::Printf(TEXT("%s in %s has a unique guid"), *Node->GetClass()->GetName(), *Graph->GetName()), Guids.Contains(Node->NodeGuid));
						Guids.Add(Node->NodeGuid);
						if (UK2Node* K2Node = Cast<UK2Node>(Node))
						{
							K2Node->ValidateNodeDuringCompilation(Validation);
						}
					}
				}
				TestEqual(TEXT("no node fails its own validation"), Validation.NumErrors, 0);
				FCompilerResultsLog Results;
				Results.bSilentMode = true;
				FKismetEditorUtilities::CompileBlueprint(&Blueprint, EBlueprintCompileOptions::None, &Results);
				for (const TSharedRef<FTokenizedMessage>& Message : Results.Messages)
				{
					if (Message->GetSeverity() == EMessageSeverity::Error)
					{
						AddInfo(FString::Printf(TEXT("compile error: %s"), *Message->ToText().ToString()));
					}
				}
				TestEqual(TEXT("the Blueprint compiles without errors"), Results.NumErrors, 0);
				TestTrue(TEXT("and is not in an error state"), Blueprint.Status != BS_Error);
				AddInfo(FString::Printf(TEXT("%s: %d nodes checked"), *Blueprint.GetName(), NodeCount));
			};

			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefSweep"));
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UEdGraph* Function = UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, TEXT("SweepFunction"));
			if (!TestNotNull(TEXT("event graph"), EventGraph) || !TestNotNull(TEXT("function graph"), Function))
			{
				return;
			}
			check(EventGraph && Function);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddMemberVariable(Blueprint, TEXT("Health"), IntType);
			UBlueprintEditorLibrary::AddEventDispatcher(Blueprint, TEXT("OnDied"));
			FBlueprintEditorUtils::AddLocalVariable(Blueprint, Function, TEXT("Count"), IntType);
			USCS_Node* ComponentNode = Blueprint->SimpleConstructionScript->CreateNode(UStaticMeshComponent::StaticClass(), TEXT("SweepMesh"));
			Blueprint->SimpleConstructionScript->AddNode(ComponentNode);
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);

			FString Error;
			const TCHAR* EventGraphReferences[] = {
				TEXT("KismetSystemLibrary.PrintString"), TEXT("Actor.K2_SetActorLocation"), TEXT("self.Health"), TEXT("set self.Health"), TEXT("self.OnDied"),
				TEXT("add self.OnDied"), TEXT("remove self.OnDied"), TEXT("clear self.OnDied"), TEXT("cast Pawn"), TEXT("make Margin"), TEXT("break Margin"),
				TEXT("enumliteral EEndPlayReason"), TEXT("defaults Actor"), TEXT("select bool"), TEXT("select int"), TEXT("switch EEndPlayReason"),
			};
			for (const TCHAR* Reference : EventGraphReferences)
			{
				UEdGraphNode* CreatedNode = CreateNodeFromReference(*EventGraph, Reference, FVector2D::ZeroVector, Error);
				TestNotNull(FString::Printf(TEXT("creates %s (%s)"), Reference, *Error), CreatedNode);
			}
			for (const FString& Reference : { TokenOf(UK2Node_MakeArray::StaticClass()), StandardMacro(TEXT("Gate")), StandardMacro(TEXT("ForLoop")) })
			{
				UEdGraphNode* CreatedNode = CreateNodeFromReference(*EventGraph, Reference, FVector2D::ZeroVector, Error);
				TestNotNull(FString::Printf(TEXT("creates %s (%s)"), *Reference, *Error), CreatedNode);
			}
			for (const TCHAR* Reference : { TEXT("local.Count"), TEXT("set local.Count"), TEXT("KismetSystemLibrary.PrintString") })
			{
				UEdGraphNode* CreatedNode = CreateNodeFromReference(*Function, Reference, FVector2D::ZeroVector, Error);
				TestNotNull(FString::Printf(TEXT("creates %s in the function graph (%s)"), Reference, *Error), CreatedNode);
			}
			const FString EntryPoints[] = {
				CustomEvent(TEXT("Fire")), FamilyOf(UK2Node_InputKey::StaticClass()) + EKeys::F5.GetFName().ToString(), KeyIdentity(EKeys::F5, true),
				FamilyOf(UK2Node_InputAction::StaticClass()) + AddActionMapping(TEXT("RefSweepJump")).ToString(),
				FamilyOf(UK2Node_InputAxisEvent::StaticClass()) + AddAxisMapping(TEXT("RefSweepMoveForward")).ToString(),
				FamilyOf(UK2Node_InputAxisKeyEvent::StaticClass()) + EKeys::MouseX.GetFName().ToString(),
				FamilyOf(UK2Node_InputVectorAxisEvent::StaticClass()) + EKeys::Tilt.GetFName().ToString(), FamilyOf(UK2Node_InputTouch::StaticClass()),
				SelfMember(TEXT("ReceiveBeginPlay")), SelfMember(TEXT("ReceiveActorOnClicked")), SelfMember(TEXT("ReceiveDestroyed")),
				SignatureEvent(MemberOfClass(AActor::StaticClass(), TEXT("ReceiveActorBeginOverlap")), TEXT("SweepHandler")), SelfMember(TEXT("SweepMesh.OnComponentHit")),
			};
			for (const FString& Identity : EntryPoints)
			{
				UEdGraphNode* CreatedNode = CreateEntryPoint(*EventGraph, Identity, FVector2D::ZeroVector, Error);
				TestNotNull(FString::Printf(TEXT("creates entry %s (%s)"), *Identity, *Error), CreatedNode);
			}
			TestNotNull(TEXT("a parent call in an event override"), CreateNodeFromReference(*EventGraph, TEXT("parent.ReceiveBeginPlay"), FVector2D::ZeroVector, Error));
			TestNotNull(TEXT("a timeline"), AddTimeline(*EventGraph, TEXT("SweepTimeline"), FVector2D::ZeroVector, Error));
			TestNotNull(TEXT("an add-component node"), AddComponentNode(*EventGraph, UStaticMeshComponent::StaticClass(), FVector2D::ZeroVector, Error));
			CheckBlueprint(*Blueprint);

			// Override graphs, and a parent call inside one.
			UBlueprint* Character = NewBlueprint(TEXT("BP_RefSweepCharacter"), ACharacter::StaticClass());
			UEdGraph* CharacterGraph = UBlueprintEditorLibrary::FindEventGraph(Character);
			check(CharacterGraph);
			UEdGraphNode* Override = CreateEntryPoint(*CharacterGraph, TEXT("entry self.CanJumpInternal"), FVector2D::ZeroVector, Error);
			if (TestNotNull(FString::Printf(TEXT("an override graph (%s)"), *Error), Override))
			{
				check(Override);
				UEdGraphNode* ParentCall = CreateNodeFromReference(*Override->GetGraph(), TEXT("parent.CanJumpInternal"), FVector2D::ZeroVector, Error);
				TestNotNull(FString::Printf(TEXT("a parent call in the override graph (%s)"), *Error), ParentCall);
			}
			CheckBlueprint(*Character);
		});

		It(TEXT("round-trips a class owner whose name does not end in _C"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Owner = NewBlueprint(TEXT("BP_RefNoSuffix"));
			UBlueprintEditorLibrary::AddFunctionGraph(Owner, TEXT("SuffixFn"));
			UBlueprintEditorLibrary::CompileBlueprint(Owner);
			UClass* OwnerClass = Owner->GeneratedClass;
			if (!TestNotNull(TEXT("the generated class"), OwnerClass))
			{
				return;
			}
			check(OwnerClass);
			// Classes generated outside Blueprints (Verse, Python) carry no _C suffix.
			// A package holds either an asset named after it or a differently named class, so the asset steps aside first.
			Owner->Rename(TEXT("OwnerAssetRenamed"), Owner->GetOutermost(), REN_DontCreateRedirectors | REN_NonTransactional);
			OwnerClass->Rename(TEXT("NoSuffixGen"), Owner->GetOutermost(), REN_DontCreateRedirectors | REN_NonTransactional);
			const FString Spelled = GetTypeReference(*OwnerClass);
			TestEqual(TEXT("the class spells its package and name"), Spelled, Owner->GetOutermost()->GetName() + TEXT(".NoSuffixGen"));
			FString Error;
			TestTrue(TEXT("the spelling resolves back"), ResolveOwnerReference(Spelled, Error) == OwnerClass);
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefNoSuffixHost")));
			check(Graph);
			UEdGraphNode* Call = CreateNodeFromReference(*Graph, Spelled + TEXT(".SuffixFn"), FVector2D::ZeroVector, Error);
			if (TestNotNull(FString::Printf(TEXT("a member of it creates (%s)"), *Error), Call))
			{
				check(Call);
				TestEqual(TEXT("and reads back the same spelling"), GetNodeReference(*Call), Spelled + TEXT(".SuffixFn"));
			}
		});

		It(TEXT("empties the creation class cache whenever the palette caches reset"), [this]()
		{
			using namespace UE::BlueprintReferences::Private;
			const UFunction* Function = UKismetSystemLibrary::StaticClass()->FindFunctionByName(TEXT("PrintString"));
			check(Function);
			CreationNodeClassForFunction(*Function);
			TestTrue(TEXT("the cache holds the function"), CreationClassCacheCount() > 0);
			ResetPaletteCaches();
			TestEqual(TEXT("a reset empties it"), CreationClassCacheCount(), 0);
			CreationNodeClassForFunction(*Function);
			TestTrue(TEXT("it fills again on use"), CreationClassCacheCount() > 0);
		});

		It(TEXT("refuses variables and dispatcher operations Blueprints cannot use, and lists none of them"), [this]()
		{
			using namespace UE::BlueprintReferences;
			TArray<const FProperty*> Hidden;
			TArray<const FProperty*> ReadOnly;
			for (TFieldIterator<FProperty> It(AActor::StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
			{
				const bool bDelegate = CastField<FMulticastDelegateProperty>(*It) != nullptr;
				if (!bDelegate && !It->HasAnyPropertyFlags(CPF_BlueprintVisible | CPF_Parm | CPF_Deprecated))
				{
					Hidden.Add(*It);
				}
				else if (!bDelegate && It->HasAllPropertyFlags(CPF_BlueprintVisible | CPF_BlueprintReadOnly) && !It->HasAnyPropertyFlags(CPF_Parm | CPF_Deprecated))
				{
					ReadOnly.Add(*It);
				}
			}
			const auto ByName = [](const FProperty& A, const FProperty& B) { return A.GetName() < B.GetName(); };
			Hidden.Sort(ByName);
			ReadOnly.Sort(ByName);
			const FMulticastDelegateProperty* Unassignable = nullptr;
			for (TObjectIterator<UClass> ClassIt; ClassIt; ++ClassIt)
			{
				if (!ClassIt->IsNative() || !IsEngineClass(*ClassIt))
				{
					continue;
				}
				for (TFieldIterator<FMulticastDelegateProperty> It(*ClassIt, EFieldIteratorFlags::ExcludeSuper); It; ++It)
				{
					const bool bBetter = !Unassignable || ClassIt->GetName() < Unassignable->GetOwnerClass()->GetName();
					if (!It->HasAnyPropertyFlags(CPF_BlueprintAssignable | CPF_BlueprintCallable) && bBetter)
					{
						Unassignable = *It;
					}
				}
			}
			if (!TestTrue(TEXT("Actor has a property Blueprints cannot see"), !Hidden.IsEmpty()) || !TestTrue(TEXT("and a read-only one"), !ReadOnly.IsEmpty())
				|| !TestNotNull(TEXT("and an engine class has a dispatcher that is neither assignable nor callable"), Unassignable))
			{
				return;
			}
			check(Unassignable && Unassignable->GetOwnerClass());
			const FString HiddenName = Hidden[0]->GetName();
			const FString ReadOnlyName = ReadOnly[0]->GetName();
			const FString DelegateReference = GetTypeReference(*Unassignable->GetOwnerClass()) + TEXT(".") + Unassignable->GetName();
			AddInfo(FString::Printf(TEXT("hidden property AActor.%s, read-only property AActor.%s, unassignable dispatcher %s"), *HiddenName, *ReadOnlyName, *DelegateReference));

			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefAccess"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddMemberVariable(Blueprint, TEXT("Health"), IntType);
			UBlueprintEditorLibrary::AddEventDispatcher(Blueprint, TEXT("OnDied"));
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			FString Error;

			TestNull(TEXT("a property Blueprints cannot see has no getter"), CreateNodeFromReference(*Graph, TEXT("Actor.") + HiddenName, FVector2D::ZeroVector, Error));
			TestTrue(TEXT("saying it is not accessible to Blueprints"), Error.Contains(TEXT("not accessible to Blueprints")) && Error.Contains(HiddenName));
			TestNull(TEXT("and no setter"), CreateNodeFromReference(*Graph, TEXT("set Actor.") + HiddenName, FVector2D::ZeroVector, Error));
			TestTrue(TEXT("for the same reason"), Error.Contains(TEXT("not accessible to Blueprints")));

			UEdGraphNode* Getter = CreateNodeFromReference(*Graph, TEXT("self.") + ReadOnlyName, FVector2D::ZeroVector, Error);
			TestNotNull(FString::Printf(TEXT("a read-only property reads (%s)"), *Error), Getter);
			TestNull(TEXT("but cannot be set"), CreateNodeFromReference(*Graph, TEXT("set self.") + ReadOnlyName, FVector2D::ZeroVector, Error));
			TestTrue(TEXT("because it is read-only"), Error.Contains(TEXT("read-only")) && Error.Contains(ReadOnlyName));

			TestNull(TEXT("a dispatcher that is not assignable has no add"), CreateNodeFromReference(*Graph, TEXT("add ") + DelegateReference, FVector2D::ZeroVector, Error));
			TestTrue(TEXT("because it is not BlueprintAssignable"), Error.Contains(TEXT("BlueprintAssignable")));

			for (const TCHAR* Reference : { TEXT("self.Health"), TEXT("set self.Health"), TEXT("self.OnDied"), TEXT("add self.OnDied"), TEXT("remove self.OnDied"), TEXT("clear self.OnDied") })
			{
				UEdGraphNode* Node = CreateNodeFromReference(*Graph, Reference, FVector2D::ZeroVector, Error);
				TestNotNull(FString::Printf(TEXT("%s still creates (%s)"), Reference, *Error), Node);
			}

			// Nothing the palette lists for these names may be refused on creation.
			for (const FString& Query : { ReadOnlyName, HiddenName, Unassignable->GetName() })
			{
				for (const FBlueprintNodeReferenceMatch& Match : UBlueprintEditorLibrary::FindNodeReferences(Graph, Query))
				{
					if (!Match.Reference.EndsWith(TEXT(".") + Query))
					{
						continue;
					}
					UEdGraphNode* Listed = CreateNodeFromReference(*Graph, Match.Reference, FVector2D::ZeroVector, Error);
					TestNotNull(FString::Printf(TEXT("the listed %s creates (%s)"), *Match.Reference, *Error), Listed);
				}
			}
		});

		It(TEXT("lists a function graph's entry as its entry node reads back"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UClass* ParentClass = nullptr;
			const UFunction* InterfaceFunction = nullptr;
			bool bReturns = false;
			for (TObjectIterator<UClass> ClassIt; ClassIt; ++ClassIt)
			{
				if (!ClassIt->IsNative() || !ClassIt->IsChildOf(AActor::StaticClass()) || !FKismetEditorUtilities::CanCreateBlueprintOfClass(*ClassIt))
				{
					continue;
				}
				for (const FImplementedInterface& Interface : ClassIt->Interfaces)
				{
					for (TFieldIterator<UFunction> FunctionIt(Interface.Class, EFieldIteratorFlags::ExcludeSuper); Interface.Class && FunctionIt; ++FunctionIt)
					{
						const bool bReturn = FunctionIt->GetReturnProperty() != nullptr;
						if (UEdGraphSchema_K2::CanKismetOverrideFunction(*FunctionIt) && (!InterfaceFunction || (bReturn && !bReturns)))
						{
							ParentClass = *ClassIt;
							InterfaceFunction = *FunctionIt;
							bReturns = bReturn;
						}
					}
				}
			}
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefGraphEntry"), ParentClass ? ParentClass : AActor::StaticClass());
			UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, TEXT("OwnFunction"));
			if (InterfaceFunction)
			{
				AddInfo(FString::Printf(TEXT("overriding %s::%s from %s"), *ParentClass->GetName(), *InterfaceFunction->GetName(), *InterfaceFunction->GetOwnerClass()->GetName()));
				TestNotNull(TEXT("an override graph of the interface function"), UBlueprintEditorLibrary::AddFunctionOverride(Blueprint, InterfaceFunction->GetFName()));
			}
			else
			{
				AddInfo(TEXT("no native actor class implements an interface with an overridable function; only the local function was checked"));
			}
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			const TArray<FBlueprintFunctionReference> References = UBlueprintEditorLibrary::ListFunctionReferences(Blueprint);
			for (const UEdGraph* FunctionGraph : Blueprint->FunctionGraphs)
			{
				TArray<UK2Node_FunctionEntry*> Entries;
				FunctionGraph->GetNodesOfClass(Entries);
				if (!TestEqual(TEXT("one entry node"), Entries.Num(), 1))
				{
					continue;
				}
				const FString ReadBack = GetNodeReference(*Entries[0]);
				TestTrue(FString::Printf(TEXT("the listing carries %s as its entry node reads back"), *ReadBack),
					References.ContainsByPredicate([&ReadBack](const FBlueprintFunctionReference& Reference) { return Reference.EntryReference == ReadBack; }));
			}
		});

		It(TEXT("serves graphs of different Blueprints from their caches once each Blueprint has been refreshed"), [this]()
		{
			UEdGraph* First = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefCacheFirst")));
			UEdGraph* Second = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefCacheSecond")));
			check(First && Second);
			// Each Blueprint's first query refreshes it, which clears every palette, so the cache settles after one more round.
			for (UEdGraph* Graph : { First, Second, First })
			{
				UBlueprintEditorLibrary::FindNodeReferences(Graph, TEXT("print"));
			}
			const int32 Before = UE::BlueprintReferences::Private::PaletteCacheHitCount();
			for (UEdGraph* Graph : { First, Second, First, Second })
			{
				UBlueprintEditorLibrary::FindNodeReferences(Graph, TEXT("print"));
			}
			TestEqual(TEXT("alternating queries are all answered from the caches"), UE::BlueprintReferences::Private::PaletteCacheHitCount(), Before + 4);
		});

		It(TEXT("rebuilds a cached palette when another Blueprint's first refresh registers its actions"), [this]()
		{
			UEdGraph* First = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefFirstRefreshA")));
			UEdGraph* Second = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefFirstRefreshB")));
			check(First && Second);
			UBlueprintEditorLibrary::FindNodeReferences(First, TEXT("print"));
			UBlueprintEditorLibrary::FindNodeReferences(First, TEXT("print"));
			const int32 Cached = UE::BlueprintReferences::Private::PaletteCacheHitCount();
			TestTrue(TEXT("the first graph's palette is cached"), Cached > 0);
			// The second Blueprint's refresh registers actions the first graph's palette lists, so it cannot be served as it was.
			UBlueprintEditorLibrary::FindNodeReferences(Second, TEXT("print"));
			const int32 BeforeRepeat = UE::BlueprintReferences::Private::PaletteCacheHitCount();
			UBlueprintEditorLibrary::FindNodeReferences(First, TEXT("print"));
			TestEqual(TEXT("the first graph's next query is rebuilt, not a cache hit"), UE::BlueprintReferences::Private::PaletteCacheHitCount(), BeforeRepeat);
		});

		It(TEXT("lists a member another Blueprint gained after a graph's palette was cached"), [this]()
		{
			UBlueprint* Other = NewBlueprint(TEXT("BP_RefStaleOther"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefStaleHost")));
			UEdGraph* OtherGraph = UBlueprintEditorLibrary::FindEventGraph(Other);
			check(Graph && OtherGraph);
			UBlueprintEditorLibrary::FindNodeReferences(OtherGraph, TEXT("print"));
			UBlueprintEditorLibrary::FindNodeReferences(Graph, TEXT("StaleGained"));
			// The new member reaches the registry only when the other Blueprint's own query refreshes it.
			UBlueprintEditorLibrary::AddFunctionGraph(Other, TEXT("StaleGained"));
			UBlueprintEditorLibrary::FindNodeReferences(OtherGraph, TEXT("print"));
			const TArray<FBlueprintNodeReferenceMatch> Matches = UBlueprintEditorLibrary::FindNodeReferences(Graph, TEXT("StaleGained"));
			TestTrue(TEXT("the host graph lists it"), Matches.ContainsByPredicate([](const FBlueprintNodeReferenceMatch& Match) { return Match.Reference.EndsWith(TEXT(".StaleGained")); }));
		});

		It(TEXT("refuses a signature handler in a Blueprint without a generated class instead of making a plain event"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefNoClassHandler"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			TGuardValue<TSubclassOf<UObject>> NoGenerated(Blueprint->GeneratedClass, nullptr);
			FString Error;
			const FString Identity = SignatureEvent(SelfMember(TEXT("ReceiveBeginPlay")), TEXT("Handler"));
			TestNull(TEXT("the handler is refused"), CreateEntryPoint(*Graph, EntrySpelling(Identity), FVector2D::ZeroVector, Error));
			TestTrue(FString::Printf(TEXT("naming the missing class and the compile (got: %s)"), *Error),
				Error.Contains(TEXT("has no generated class")) && Error.Contains(TEXT("Compile")));
			TArray<UK2Node_Event*> Events;
			Graph->GetNodesOfClass(Events);
			TestFalse(TEXT("and no event node is made"), Events.ContainsByPredicate([](const UK2Node_Event* Event) { return Event->CustomFunctionName == TEXT("Handler"); }));
		});

		It(TEXT("reads cast and class-default nodes that target a skeleton class with no generated class"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Target = NewBlueprint(TEXT("BP_RefNoGenerated"));
			UBlueprintEditorLibrary::CompileBlueprint(Target);
			UClass* Skeleton = Target->SkeletonGeneratedClass;
			if (!TestNotNull(TEXT("the skeleton class"), Skeleton))
			{
				return;
			}
			check(Skeleton);
			const TObjectPtr<UClass> SavedGenerated = Target->GeneratedClass;
			Target->GeneratedClass = nullptr;
			ON_SCOPE_EXIT { Target->GeneratedClass = SavedGenerated; };
			// UBlueprintGeneratedClass::GetAuthoritativeClass answers the class itself when its Blueprint has no generated class, never null.
			TestTrue(TEXT("the skeleton class is its own authoritative class"), Skeleton->GetAuthoritativeClass() == Skeleton);

			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefNoGeneratedHost")));
			check(Graph);
			UK2Node_DynamicCast* CastNode = NewObject<UK2Node_DynamicCast>(Graph);
			CastNode->TargetType = Skeleton;
			Graph->AddNode(CastNode, false, false);
			TestTrue(TEXT("a cast to it reads as a cast"), GetNodeReference(*CastNode).StartsWith(TEXT("cast ")));

			FString Error;
			UEdGraphNode* Defaults = CreateNodeFromReference(*Graph, TEXT("defaults Actor"), FVector2D::ZeroVector, Error);
			if (TestNotNull(FString::Printf(TEXT("a class-defaults node (%s)"), *Error), Defaults))
			{
				check(Defaults);
				if (UEdGraphPin* ClassPin = Defaults->FindPin(TEXT("Class"), EGPD_Input))
				{
					ClassPin->DefaultObject = Skeleton;
					TestTrue(TEXT("and one on the skeleton reads as defaults"), GetNodeReference(*Defaults).StartsWith(TEXT("defaults ")));
				}
			}
		});

		It(TEXT("refuses a pin type spelling that is too long or nests containers without recursing"), [this]()
		{
			using namespace UE::BlueprintReferences;
			FString Deep;
			for (int32 Index = 0; Index < 100000; ++Index)
			{
				Deep += TEXT("Array of ");
			}
			FEdGraphPinType Type;
			FString Error;
			TestFalse(TEXT("a very long chain of arrays"), PinTypeFromText(Deep + TEXT("Integer"), Type, Error));
			TestTrue(TEXT("names the limit"), Error.Contains(TEXT("at most")));
			TestFalse(TEXT("a very long chain of maps"), PinTypeFromText(FString(TEXT("Map of ")) + Deep + TEXT("Integer to Integer"), Type, Error));
			TestTrue(TEXT("names the limit as well"), Error.Contains(TEXT("at most")));
			TestFalse(TEXT("a short nested container"), PinTypeFromText(TEXT("Map of Array of Integer to Integer"), Type, Error));
			TestTrue(TEXT("is refused as nested"), Error.Contains(TEXT("container inside a container")));
			TestTrue(TEXT("a plain array still reads"), PinTypeFromText(TEXT("Array of Integer"), Type, Error));
		});

		It(TEXT("reads a variable whose member parent cannot be resolved as nothing, not as a same-named variable of this Blueprint"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefUnresolvedVariable"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddMemberVariable(Blueprint, TEXT("Health"), IntType);
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			UK2Node_VariableGet* Own = NewObject<UK2Node_VariableGet>(Graph);
			Own->VariableReference.SetSelfMember(TEXT("Health"));
			Graph->AddNode(Own, false, false);
			TestEqual(TEXT("a member of this Blueprint still reads on self"), UBlueprintEditorLibrary::GetNodeReference(Own), FString(TEXT("self.Health")));
			UK2Node_VariableGet* Orphan = NewObject<UK2Node_VariableGet>(Graph);
			Orphan->VariableReference.SetExternalMember(TEXT("Health"), nullptr);
			Graph->AddNode(Orphan, false, false);
			TestTrue(TEXT("a member of a class that does not resolve reads as nothing"), UBlueprintEditorLibrary::GetNodeReference(Orphan).IsEmpty());
		});

		It(TEXT("keeps an event among the events when a macro only shares its name"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefMacroName"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			UEdGraph* Macro = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("ReceiveActorOnClicked"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddMacroGraph(Blueprint, Macro, /*bIsUserCreated*/ true, nullptr);
			const auto Named = [](const TArray<FBlueprintFunctionInfo>& Infos) -> const FBlueprintFunctionInfo*
			{
				return Infos.FindByPredicate([](const FBlueprintFunctionInfo& Info) { return Info.Name == TEXT("ReceiveActorOnClicked"); });
			};
			const TArray<FBlueprintFunctionInfo> Events = UBlueprintEditorLibrary::ListEvents(Blueprint);
			const TArray<FBlueprintFunctionInfo> Functions = UBlueprintEditorLibrary::ListFunctions(Blueprint);
			const FBlueprintFunctionInfo* Listed = Named(Events);
			if (TestNotNull(TEXT("the event is still listed among the events"), Listed))
			{
				check(Listed);
				TestFalse(TEXT("and is not implemented by a macro"), Listed->bIsImplemented);
			}
			TestNull(TEXT("and not among the functions"), Named(Functions));
			const TArray<FBlueprintFunctionReference> References = UBlueprintEditorLibrary::ListFunctionReferences(Blueprint);
			const FBlueprintFunctionReference* Reference = References.FindByPredicate([](const FBlueprintFunctionReference& Candidate) { return Candidate.EntryReference == TEXT("entry self.ReceiveActorOnClicked"); });
			if (TestNotNull(TEXT("the reference listing agrees"), Reference))
			{
				check(Reference);
				TestTrue(TEXT("as an event node"), Reference->ImplementedAs == EBlueprintImplementationForm::EventNode);
				TestFalse(TEXT("not implemented"), Reference->bIsImplemented);
			}
			FString Error;
			UEdGraphNode* Node = CreateEntryPoint(*Graph, TEXT("entry self.ReceiveActorOnClicked"), FVector2D::ZeroVector, Error);
			if (TestNotNull(FString::Printf(TEXT("CreateEntryPoint still makes the event node (%s)"), *Error), Node))
			{
				check(Node);
				TestTrue(TEXT("an event node"), Cast<UK2Node_Event>(Node) != nullptr);
			}
			const TArray<FBlueprintFunctionInfo> EventsAfter = UBlueprintEditorLibrary::ListEvents(Blueprint);
			const FBlueprintFunctionInfo* After = Named(EventsAfter);
			if (TestNotNull(TEXT("the event is listed afterwards"), After))
			{
				check(After);
				TestTrue(TEXT("as implemented"), After->bIsImplemented);
			}
		});

		It(TEXT("binds a local variable used inside a collapsed graph to the enclosing function"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefCollapsedLocal"));
			UEdGraph* Function = UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, TEXT("LocalHost"));
			if (!TestNotNull(TEXT("function graph"), Function))
			{
				return;
			}
			check(Function);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			if (!TestTrue(TEXT("a local variable"), FBlueprintEditorUtils::AddLocalVariable(Blueprint, Function, TEXT("Count"), IntType)))
			{
				return;
			}
			UK2Node_Composite* Composite = NewObject<UK2Node_Composite>(Function);
			Function->AddNode(Composite, false, false);
			Composite->BoundGraph = FBlueprintEditorUtils::CreateNewGraph(Composite, TEXT("Collapsed"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			UEdGraph* Collapsed = Composite->BoundGraph;
			if (!TestNotNull(TEXT("the collapsed graph"), Collapsed))
			{
				return;
			}
			check(Collapsed);
			TestTrue(TEXT("its top level graph is the function"), FBlueprintEditorUtils::GetTopLevelGraph(Collapsed) == Function);
			FString Error;
			for (const TCHAR* Reference : { TEXT("local.Count"), TEXT("set local.Count") })
			{
				UEdGraphNode* Node = CreateNodeFromReference(*Collapsed, Reference, FVector2D::ZeroVector, Error);
				if (TestNotNull(FString::Printf(TEXT("creates %s in the collapsed graph (%s)"), Reference, *Error), Node))
				{
					check(Node);
					TestEqual(FString::Printf(TEXT("reads back %s"), Reference), GetNodeReference(*Node), FString(Reference));
					const UK2Node_Variable* Variable = Cast<UK2Node_Variable>(Node);
					TestTrue(TEXT("bound to the function's scope"), Variable && Variable->VariableReference.IsLocalScope() && Variable->VariableReference.GetMemberScopeName() == TEXT("LocalHost"));
				}
			}
			TestNull(TEXT("a miss is refused"), CreateNodeFromReference(*Collapsed, TEXT("local.Nope"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("and lists the function's locals"), Error.Contains(TEXT("Count")));
		});

		It(TEXT("refuses a path too long to resolve instead of asserting"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefLongPaths"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			const FString Long = FString::ChrN(2000, TEXT('a'));
			const FString GamePath = FString(AssetPathMark) + TEXT("Game") + AssetPathMark + Long;
			const FString ScriptPath = FPackageName::GetModuleScriptPackageName(FStringView(Long));
			const auto Verbed = [](EReferenceVerb Verb, const FString& Body) { return MakeReference(Verb, Body); };
			for (const FString& Reference : { Verbed(EReferenceVerb::Cast, GamePath), Verbed(EReferenceVerb::Cast, ScriptPath), Verbed(EReferenceVerb::Make, GamePath),
				Verbed(EReferenceVerb::Break, GamePath), Verbed(EReferenceVerb::EnumLiteral, GamePath), Verbed(EReferenceVerb::Switch, GamePath),
				Verbed(EReferenceVerb::Select, GamePath), GamePath + MemberSeparator + TEXT("Foo"), GamePath + MemberSeparator + TEXT("Inner.Foo"),
				ScriptPath + MemberSeparator + TEXT("Foo") })
			{
				FString Error;
				TestNull(FString::Printf(TEXT("refuses %.20s..."), *Reference), CreateNodeFromReference(*Graph, Reference, FVector2D::ZeroVector, Error));
				TestFalse(TEXT("with a message"), Error.IsEmpty());
			}
			FString Error;
			CreateNodeFromReference(*Graph, Verbed(EReferenceVerb::Cast, GamePath), FVector2D::ZeroVector, Error);
			TestTrue(TEXT("that names the limit"), Error.Contains(TEXT("at most")));
			CreateEntryPoint(*Graph, SignatureEvent(GamePath + MemberSeparator + TEXT("Foo"), TEXT("Handler")), FVector2D::ZeroVector, Error);
			TestFalse(TEXT("a signature owner refuses too"), Error.IsEmpty());
			FEdGraphPinType Type;
			TestFalse(TEXT("a pin type"), PinTypeFromText(Long + TEXT(" Structure"), Type, Error));
			TestFalse(TEXT("a pin type with a long path"), PinTypeFromText(GamePath + TEXT(" Object Reference"), Type, Error));
			TestTrue(TEXT("names the limit"), Error.Contains(TEXT("at most")));
		});

		It(TEXT("creates a macro of a library whose asset name differs from its package"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UPackage* Package = NewSandboxPackage(TEXT("MacroPkg"));
			const FString PackageName = Package->GetName();
			UBlueprint* Library = FKismetEditorUtilities::CreateBlueprint(UObject::StaticClass(), Package, TEXT("LibraryAsset"),
				BPTYPE_MacroLibrary, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
			if (!TestNotNull(TEXT("the macro library"), Library))
			{
				return;
			}
			FAssetRegistryModule::AssetCreated(Library);
			UEdGraph* Macro = FBlueprintEditorUtils::CreateNewGraph(Library, TEXT("Spin"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddMacroGraph(Library, Macro, /*bIsUserCreated*/ true, nullptr);
			UBlueprint* Host = NewBlueprint(TEXT("BP_RefLibraryHost"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Host);
			check(Graph);

			FString Owner, Member, SplitError;
			TestTrue(TEXT("the reference splits"), SplitMemberReference(PackageName + TEXT(".LibraryAsset.Spin"), Owner, Member, SplitError));
			TestEqual(TEXT("the owner is the asset"), Owner, PackageName + TEXT(".LibraryAsset"));
			TestEqual(TEXT("and the member the macro"), Member, FString(TEXT("Spin")));

			FString Error;
			UEdGraphNode* Node = CreateNodeFromReference(*Graph, PackageName + TEXT(".LibraryAsset.Spin"), FVector2D::ZeroVector, Error);
			if (TestNotNull(FString::Printf(TEXT("creates the macro instance (%s)"), *Error), Node))
			{
				check(Node);
				TestEqual(TEXT("and reads back the same spelling"), GetNodeReference(*Node), PackageName + TEXT(".LibraryAsset.Spin"));
				// The node references the library's macro graph, a subobject ForceDeleteObjects doesn't replace references to, so the sandbox couldn't delete the library while it remained.
				FBlueprintEditorUtils::RemoveNode(Host, Node, /*bDontRecompile*/ true);
			}
		});

		It(TEXT("leaves nothing holding a macro library once its macro node is gone, so the library can be deleted"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Library = NewBlueprint(TEXT("BPML_RefDeletable"), AActor::StaticClass(), BPTYPE_MacroLibrary);
			UBlueprint* Host = NewBlueprint(TEXT("BP_RefDeletableHost"));
			if (!TestNotNull(TEXT("the macro library"), Library) || !TestNotNull(TEXT("the host"), Host))
			{
				return;
			}
			UEdGraph* Macro = FBlueprintEditorUtils::CreateNewGraph(Library, TEXT("Spin"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddMacroGraph(Library, Macro, /*bIsUserCreated*/ true, nullptr);
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Host);
			check(Graph);
			FString Error;
			UEdGraphNode* Node = CreateNodeFromReference(*Graph, Library->GetOutermost()->GetName() + TEXT(".Spin"), FVector2D::ZeroVector, Error);
			if (!TestNotNull(FString::Printf(TEXT("creates the macro instance (%s)"), *Error), Node))
			{
				return;
			}
			FBlueprintEditorUtils::RemoveNode(Host, Node, /*bDontRecompile*/ true);
			// No garbage collection first: a delete refuses an asset that anything reachable still references.
			TestTrue(TEXT("the library is deleted"), GEditor->GetEditorSubsystem<UEditorAssetSubsystem>()->DeleteLoadedAsset(Library));
		});

		It(TEXT("refuses a name too long to be an FName instead of asserting"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefLongNames"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			const FString Long = FString::ChrN(2000, TEXT('a'));
			for (const FString& Reference : { TEXT("self.") + Long, TEXT("set self.") + Long, TEXT("local.") + Long, TEXT("Actor.") + Long, Long + TEXT(".Foo"),
				TEXT("cast ") + Long, TEXT("self.Comp.") + Long })
			{
				FString Error;
				TestNull(FString::Printf(TEXT("refuses a reference of %d characters"), Reference.Len()), CreateNodeFromReference(*Graph, Reference, FVector2D::ZeroVector, Error));
				TestFalse(TEXT("with a message"), Error.IsEmpty());
			}
			FString Error;
			CreateNodeFromReference(*Graph, TEXT("self.") + Long, FVector2D::ZeroVector, Error);
			TestTrue(TEXT("that names the limit"), Error.Contains(TEXT("at most")));
			const FString KeyFamily = FamilyOf(UK2Node_InputKey::StaticClass());
			for (const FString& Identity : { CustomEvent(Long), SelfMember(Long), KeyFamily + Long, KeyIdentity(EKeys::F5, true) + Long,
				FamilyOf(UK2Node_InputAction::StaticClass()) + Long, FamilyOf(UK2Node_InputAxisEvent::StaticClass()) + Long, FamilyOf(UK2Node_InputAxisKeyEvent::StaticClass()) + Long,
				SignatureEvent(TEXT("Actor.ReceiveBeginPlay"), Long), SignatureEvent(MemberOfClass(AActor::StaticClass(), *Long), TEXT("H")) })
			{
				TestNull(FString::Printf(TEXT("refuses an identity of %d characters"), Identity.Len()), CreateEntryPoint(*Graph, Identity, FVector2D::ZeroVector, Error));
				TestFalse(TEXT("with a message"), Error.IsEmpty());
			}
			CreateEntryPoint(*Graph, CustomEvent(Long), FVector2D::ZeroVector, Error);
			TestTrue(TEXT("naming the limit for a custom event"), Error.Contains(TEXT("at most")));
			TestNull(TEXT("a timeline name"), AddTimeline(*Graph, Long, FVector2D::ZeroVector, Error));
			TestTrue(TEXT("names the limit"), Error.Contains(TEXT("at most")));
			TestNull(TEXT("a function lookup"), FindMemberFunction(AActor::StaticClass(), Long, Error));
			TestTrue(TEXT("names the limit as well"), Error.Contains(TEXT("at most")));
			TestNull(TEXT("a property lookup"), FindMemberProperty(AActor::StaticClass(), Long, Error));
			TestNull(TEXT("an owner lookup"), ResolveOwnerReference(Long, Error));
		});

		It(TEXT("refuses a signature handler named like an existing function or variable"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefHandlerNames"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, TEXT("TakenFunction"));
			UBlueprintEditorLibrary::AddMemberVariable(Blueprint, TEXT("TakenVariable"), IntType);
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			for (const TCHAR* Name : { TEXT("TakenFunction"), TEXT("TakenVariable") })
			{
				FString Error;
				const FString Identity = SignatureEvent(MemberOfClass(AActor::StaticClass(), TEXT("ReceiveBeginPlay")), Name);
				TestNull(FString::Printf(TEXT("refuses the handler name %s"), Name), CreateEntryPoint(*Graph, Identity, FVector2D::ZeroVector, Error));
				TestTrue(TEXT("with the custom event's message shape"), Error.Contains(TEXT("is already a function, variable or event on this Blueprint, or is not a valid name")));
				TestTrue(TEXT("naming the handler"), Error.Contains(Name));
			}
			FString Error;
			TestNotNull(TEXT("a free name still works"), CreateEntryPoint(*Graph, SignatureEvent(MemberOfClass(AActor::StaticClass(), TEXT("ReceiveBeginPlay")), TEXT("FreeHandler")), FVector2D::ZeroVector, Error));
		});

		It(TEXT("reads a dispatcher's signature entry node as a declaration, not an entry point"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefDispatcherEntry"));
			UBlueprintEditorLibrary::AddEventDispatcher(Blueprint, TEXT("OnDied"));
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			const TObjectPtr<UEdGraph>* SignatureGraph = Blueprint->DelegateSignatureGraphs.FindByPredicate([](const UEdGraph* Graph) { return Graph && Graph->GetName() == TEXT("OnDied"); });
			if (!TestNotNull(TEXT("signature graph"), SignatureGraph))
			{
				return;
			}
			TArray<UK2Node_FunctionEntry*> EntryNodes;
			(*SignatureGraph)->GetNodesOfClass(EntryNodes);
			if (TestEqual(TEXT("one entry node"), EntryNodes.Num(), 1))
			{
				TestTrue(TEXT("it has no reference"), UBlueprintEditorLibrary::GetNodeReference(EntryNodes[0]).IsEmpty());
			}
		});

		It(TEXT("reads an event of an unknown node class as nothing, since creation would make a plain event"), [this]()
		{
			UClass* WidgetEventClass = FindFirstObject<UClass>(TEXT("K2Node_WidgetAnimationEvent"), EFindFirstObjectOptions::NativeFirst);
			if (!WidgetEventClass)
			{
				AddInfo(TEXT("no UK2Node_Event subclass outside the library's known set is loaded in this build; skipped"));
				return;
			}
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefUnknownEvent"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UFunction* Function = AActor::StaticClass()->FindFunctionByName(TEXT("ReceiveBeginPlay"));
			check(Graph && Function);
			for (UClass* NodeClass : { UK2Node_Event::StaticClass(), WidgetEventClass })
			{
				UK2Node_Event* Handler = NewObject<UK2Node_Event>(Graph, NodeClass);
				Handler->EventReference.SetFromField<UFunction>(Function, /*bIsConsideredSelfContext*/ false);
				Handler->CustomFunctionName = TEXT("Handler");
				Handler->bOverrideFunction = false;
				Graph->AddNode(Handler, false, false);
				// Reading a reference is a query: it neither dirties the package nor changes its answer.
				Blueprint->GetOutermost()->SetDirtyFlag(false);
				const FString Reference = UBlueprintEditorLibrary::GetNodeReference(Handler);
				TestEqual(TEXT("a second read gives the same answer"), UBlueprintEditorLibrary::GetNodeReference(Handler), Reference);
				TestFalse(TEXT("and reading leaves the package clean"), Blueprint->GetOutermost()->IsDirty());
				if (NodeClass == UK2Node_Event::StaticClass())
				{
					TestEqual(TEXT("a plain event handler reads as a signature entry point"), Reference, EntrySpelling(SignatureEvent(SelfMember(TEXT("ReceiveBeginPlay")), TEXT("Handler"))));
				}
				else
				{
					TestTrue(TEXT("an event of another class reads as nothing"), Reference.IsEmpty());
				}
			}
		});

		It(TEXT("implements an overridable function that returns a value as an override graph"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UClass* ParentClass = nullptr;
			UFunction* ValueFunction = nullptr;
			for (TObjectIterator<UClass> ClassIt; ClassIt && !ValueFunction; ++ClassIt)
			{
				if (!ClassIt->IsNative() || !IsEngineClass(*ClassIt) || !ClassIt->IsChildOf(AActor::StaticClass()) || !FKismetEditorUtilities::CanCreateBlueprintOfClass(*ClassIt))
				{
					continue;
				}
				for (TFieldIterator<UFunction> FunctionIt(*ClassIt, EFieldIteratorFlags::ExcludeSuper); FunctionIt; ++FunctionIt)
				{
					if (FunctionIt->HasAnyFunctionFlags(FUNC_BlueprintEvent) && !FunctionIt->HasAnyFunctionFlags(FUNC_BlueprintCallable)
						&& UEdGraphSchema_K2::CanKismetOverrideFunction(*FunctionIt) && !UEdGraphSchema_K2::FunctionCanBePlacedAsEvent(*FunctionIt)
						&& !FunctionIt->HasMetaData(TEXT("DeprecatedFunction")) && FunctionIt->GetReturnProperty())
					{
						ParentClass = *ClassIt;
						ValueFunction = *FunctionIt;
						break;
					}
				}
			}
			if (!ValueFunction)
			{
				AddInfo(TEXT("no engine actor class has an overridable function with a return value; skipped"));
				return;
			}
			AddInfo(FString::Printf(TEXT("overriding %s::%s"), *ParentClass->GetName(), *ValueFunction->GetName()));
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefOverrideGraph"), ParentClass);
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			if (!TestNotNull(TEXT("event graph"), EventGraph))
			{
				return;
			}
			const FString Identity = TEXT("self.") + ValueFunction->GetName();
			FString Error;

			// Another graph already holding the name must be refused, not renamed out from under its owner.
			{
				UBlueprint* Colliding = NewBlueprint(TEXT("BP_RefOverrideCollision"), ParentClass);
				UEdGraph* Macro = FBlueprintEditorUtils::CreateNewGraph(Colliding, ValueFunction->GetFName(), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
				FBlueprintEditorUtils::AddMacroGraph(Colliding, Macro, /*bIsUserCreated*/ true, nullptr);
				TestNull(TEXT("a macro with the function's name blocks the override"),
					CreateEntryPoint(*UBlueprintEditorLibrary::FindEventGraph(Colliding), Identity, FVector2D::ZeroVector, Error));
				TestTrue(TEXT("and the message names the macro"), Error.Contains(FString::Printf(TEXT("macro graph named \"%s\""), *Macro->GetName())));
				TestEqual(TEXT("the macro keeps its name"), Macro->GetName(), ValueFunction->GetName());
			}

			// Not callable, but implementable: the plain reference names its creator.
			FString CallRefusal;
			TestNull(TEXT("a plain reference to an override-only function is refused"),
				UE::BlueprintReferences::CreateNodeFromReference(*EventGraph, Identity, FVector2D::ZeroVector, CallRefusal));
			TestTrue(TEXT("and names CreateEntryPoint"), CallRefusal.Contains(FString::Printf(TEXT("CreateEntryPoint(\"entry %s\")"), *Identity)));

			UEdGraphNode* Node = CreateEntryPoint(*EventGraph, TEXT("entry ") + Identity, FVector2D::ZeroVector, Error);
			if (TestNotNull(FString::Printf(TEXT("creates %s (%s)"), *Identity, *Error), Node))
			{
				check(Node);
				TestTrue(TEXT("a function entry node"), Cast<UK2Node_FunctionEntry>(Node) != nullptr);
				TestEqual(TEXT("in a graph named for the function"), Node->GetGraph()->GetName(), ValueFunction->GetName());
				TestEqual(TEXT("reads back as the overridden function"), UBlueprintEditorLibrary::GetNodeReference(Node), FString(TEXT("entry ")) + Identity);
			}
			TestNull(TEXT("a second creation is refused"), CreateEntryPoint(*EventGraph, Identity, FVector2D::ZeroVector, Error));
			TestTrue(TEXT("naming the graph"), Error.Contains(TEXT("already implemented in graph")));
		});

		It(TEXT("refuses a node reference to any entry point, with or without the keyword, and names the creator"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefEntryRefusal"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			const FString Identities[] = {
				CustomEvent(TEXT("Fire")), FamilyOf(UK2Node_InputKey::StaticClass()) + EKeys::F5.GetFName().ToString(), FamilyOf(UK2Node_InputAction::StaticClass()) + TEXT("Jump"),
				FamilyOf(UK2Node_InputAxisEvent::StaticClass()) + TEXT("MoveForward"), FamilyOf(UK2Node_InputAxisKeyEvent::StaticClass()) + EKeys::MouseX.GetFName().ToString(),
				FamilyOf(UK2Node_InputVectorAxisEvent::StaticClass()) + EKeys::Tilt.GetFName().ToString(), FamilyOf(UK2Node_InputTouch::StaticClass()),
				SignatureEvent(MemberOfClass(AActor::StaticClass(), TEXT("ReceiveBeginPlay")), TEXT("Handler")), SelfMember(TEXT("ReceiveBeginPlay")),
			};
			for (const FString& Identity : Identities)
			{
				for (const FString& Reference : { Identity, EntrySpelling(Identity) })
				{
					FString Error;
					TestNull(FString::Printf(TEXT("refuses '%s'"), *Reference), CreateNodeFromReference(*Graph, Reference, FVector2D::ZeroVector, Error));
					TestTrue(FString::Printf(TEXT("names the creator for '%s'"), *Reference),
						Error.Contains(FString::Printf(TEXT("%s(\"%s\")"), *CreateEntryPointName(), *EntrySpelling(Identity))));
				}
			}
			// A name that only looks like a keyword is still a member name.
			FString Error;
			CreateNodeFromReference(*Graph, SelfMember(CustomEvent(TEXT("Fire"))), FVector2D::ZeroVector, Error);
			TestFalse(TEXT("a member named like a family is not an entry point"), Error.Contains(TEXT("is an entry point")));
		});

		It(TEXT("splits a signature reference by resolution, so a function name may hold a bar"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefSignatureSplit"));
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(EventGraph);
			for (const TCHAR* FunctionName : { TEXT("Sig|Fn"), TEXT("Amb"), TEXT("Amb|Two") })
			{
				if (!TestNotNull(FunctionName, UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, FunctionName)))
				{
					return;
				}
			}
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			FString Error;
			const FString Identity = SignatureEvent(SelfMember(TEXT("Sig|Fn")), TEXT("Handler"));
			UEdGraphNode* Node = CreateEntryPoint(*EventGraph, EntrySpelling(Identity), FVector2D::ZeroVector, Error);
			if (TestNotNull(FString::Printf(TEXT("creates the handler (%s)"), *Error), Node))
			{
				check(Node);
				TestEqual(TEXT("reads back"), UBlueprintEditorLibrary::GetNodeReference(Node), EntrySpelling(Identity));
			}
			TestNull(TEXT("two readings are refused"), CreateEntryPoint(*EventGraph, SignatureEvent(SelfMember(TEXT("Amb|Two")), TEXT("Other")), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("and listed"), Error.Contains(SelfMember(TEXT("Amb"))) && Error.Contains(SelfMember(TEXT("Amb|Two"))));
			TestNull(TEXT("no reading is refused"), CreateEntryPoint(*EventGraph, SignatureEvent(SelfMember(TEXT("NoSuch")), TEXT("Other")), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("with a message that names the spelling"), Error.Contains(SignatureEvent(TEXT("<Owner.Member>"), TEXT("<EventName>"))));
		});

		It(TEXT("gives a node that names itself every entry-point rule"), [this]()
		{
			using namespace UE::BlueprintReferences;
			using namespace UE::BlueprintReferences::Private;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefFamily"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UEdGraph* Function = UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, TEXT("FamilyFunction"));
			if (!TestNotNull(TEXT("event graph"), Graph) || !TestNotNull(TEXT("function graph"), Function))
			{
				return;
			}
			check(Graph && Function);
			const FEntryFamily* Family = FindEntryFamilyForClass(UK2Node_InputKey::StaticClass());
			if (!TestNotNull(TEXT("the key node's family is discovered"), Family))
			{
				return;
			}
			check(Family);
			TestTrue(TEXT("and spells a value"), Family->HasValue());
			FString Error;
			const FString CreatorName = GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, CreateEntryPoint).ToString();
			const FString Spelled[] = { Family->Prefix + EKeys::F9.GetFName().ToString(), Family->Prefix + EKeys::F10.GetFName().ToString() };
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Spelled); ++Index)
			{
				// The keyword is optional, so one identity is typed with it and one without.
				const FString Typed = Index == 0 ? EntrySpelling(Spelled[Index]) : Spelled[Index];
				UEdGraphNode* Node = CreateEntryPoint(*Graph, Typed, FVector2D(10.0, 20.0), Error);
				if (TestNotNull(FString::Printf(TEXT("creates %s (%s)"), *Typed, *Error), Node))
				{
					check(Node);
					TestEqual(TEXT("reads back"), GetNodeReference(*Node), EntrySpelling(Spelled[Index]));
					TestEqual(TEXT("at the location"), FIntPoint(Node->NodePosX, Node->NodePosY), FIntPoint(10, 20));
				}
				// Unlike other families, the editor places any number of events for one key.
				UEdGraphNode* Second = CreateEntryPoint(*Graph, Typed, FVector2D::ZeroVector, Error);
				if (TestNotNull(FString::Printf(TEXT("a second %s is another event for the key (%s)"), *Typed, *Error), Second))
				{
					check(Second);
					TestEqual(TEXT("which reads back the same"), GetNodeReference(*Second), EntrySpelling(Spelled[Index]));
					TestTrue(TEXT("and is a node of its own, beside the first"), Second != Node && Node != nullptr && Graph->Nodes.Contains(Node) && Graph->Nodes.Contains(Second));
				}
			}
			TestNull(TEXT("an event graph is required"), CreateEntryPoint(*Function, Spelled[0], FVector2D::ZeroVector, Error));
			TestTrue(TEXT("and named"), Error.Contains(TEXT("event graph")));
			for (const FString& Reference : { Spelled[0], EntrySpelling(Spelled[0]) })
			{
				TestNull(FString::Printf(TEXT("a node reference refuses '%s'"), *Reference), CreateNodeFromReference(*Graph, Reference, FVector2D::ZeroVector, Error));
				TestTrue(TEXT("and names the creator"), Error.Contains(FString::Printf(TEXT("%s(\"%s\")"), *CreatorName, *EntrySpelling(Spelled[0]))));
			}
			TestTrue(TEXT("a family node is never listed as a token"), NodeTokenForClass(*UK2Node_InputKey::StaticClass()) == nullptr);
		});

		It(TEXT("excludes a family with a problem: its nodes read back empty and its prefix is unknown"), [this]()
		{
			using namespace UE::BlueprintReferences;
			using namespace UE::BlueprintReferences::Private;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefExcluded"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			const FString KeyFamily = FamilyOf(UK2Node_InputKey::StaticClass());
			const FString KeyName = EKeys::F5.GetFName().ToString();
			UK2Node_InputKey* KeyNode = NewObject<UK2Node_InputKey>(Graph);
			KeyNode->InputKey = EKeys::F5;
			Graph->AddNode(KeyNode, false, false);
			TestEqual(TEXT("a healthy family reads back"), GetNodeReference(*KeyNode), EntrySpelling(KeyFamily + KeyName));

			FString Error;
			{
				FScopedEntryFamilyCandidates Clashing({
					{ UK2Node_InputKey::StaticClass(), TEXT("Clash|") },
					{ UK2Node_InputAction::StaticClass(), TEXT("Clash|") },
				});
				TestTrue(TEXT("the key node's class is excluded"), IsExcludedFamilyClass(UK2Node_InputKey::StaticClass()));
				TestTrue(TEXT("and so is the action node's"), IsExcludedFamilyClass(UK2Node_InputAction::StaticClass()));
				TestTrue(TEXT("no family remains"), EntryFamilies().IsEmpty());
				TestTrue(TEXT("its node reads back empty"), GetNodeReference(*KeyNode).IsEmpty());
				TestTrue(TEXT("and is no token either"), NodeTokenForClass(*UK2Node_InputKey::StaticClass()) == nullptr);
				TestNull(TEXT("the clashing prefix creates nothing"), CreateEntryPoint(*Graph, EntrySpelling(TEXT("Clash|x")), FVector2D::ZeroVector, Error));
				TestFalse(TEXT("and says so"), Error.IsEmpty());
				TestNull(TEXT("the excluded family's own prefix is unknown"), CreateEntryPoint(*Graph, EntrySpelling(KeyFamily + EKeys::F6.GetFName().ToString()), FVector2D::ZeroVector, Error));
				TestFalse(TEXT("with a message"), Error.IsEmpty());
			}
			TestEqual(TEXT("leaving the override restores discovery"), GetNodeReference(*KeyNode), EntrySpelling(KeyFamily + KeyName));
			TestNotNull(TEXT("and the prefix creates again"), CreateEntryPoint(*Graph, EntrySpelling(KeyFamily + EKeys::F6.GetFName().ToString()), FVector2D::ZeroVector, Error));
		});

		It(TEXT("logs one warning per problem when families are reported, and never when they are queried"), [this]()
		{
			using namespace UE::BlueprintReferences;
			using namespace UE::BlueprintReferences::Private;
			ResetLoggedEntryFamilyProblems();
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefQuietQueries")));
			check(Graph);
			UK2Node_InputKey* KeyNode = NewObject<UK2Node_InputKey>(Graph);
			KeyNode->InputKey = EKeys::F5;
			FScopedEntryFamilyCandidates Clashing({
				{ UK2Node_InputKey::StaticClass(), TEXT("Clash|") },
				{ UK2Node_InputAction::StaticClass(), TEXT("Clash|") },
			});
			// Every kind of query over clashing families, none of which may log.
			FString Error;
			GetNodeReference(*KeyNode);
			CreateEntryPoint(*Graph, EntrySpelling(TEXT("Clash|x")), FVector2D::ZeroVector, Error);
			FindEntryFamilyForBody(TEXT("Clash|x"));
			EntryFamilies();
			TestEqual(TEXT("queries log nothing"), LoggedEntryFamilyProblemCount(), 0);

			AddExpectedMessage(TEXT("claimed by more than one node class"), EAutomationExpectedMessageFlags::Contains, 1);
			LogCurrentEntryFamilyProblems();
			LogCurrentEntryFamilyProblems();
			TestEqual(TEXT("a report logs each problem once"), LoggedEntryFamilyProblemCount(), 1);
			ResetLoggedEntryFamilyProblems();
		});

		It(TEXT("walks the loaded classes once for the report and every query, and not at all when marked stale"), [this]()
		{
			using namespace UE::BlueprintReferences::Private;
			MarkEntryFamiliesDirty();
			const int32 Before = EntryFamilyWalkCount();
			EntryFamilies();
			TestEqual(TEXT("marking walked nothing, so an unloading module's classes were never asked, and the first query walks once"), EntryFamilyWalkCount(), Before + 1);
			EntryFamilyProblems();
			FindEntryFamilyForClass(UK2Node_InputKey::StaticClass());
			FindEntryFamilyForBody(TEXT("None"));
			IsExcludedFamilyClass(UK2Node_InputKey::StaticClass());
			TestEqual(TEXT("one walk answers the report and every query"), EntryFamilyWalkCount(), Before + 1);
			MarkEntryFamiliesDirty();
			EntryFamilies();
			TestEqual(TEXT("a later change walks once more"), EntryFamilyWalkCount(), Before + 2);

			MarkEntryFamiliesDirty();
			const double Start = FPlatformTime::Seconds();
			EntryFamilies();
			AddInfo(FString::Printf(TEXT("one full family discovery walk took %.3f ms"), (FPlatformTime::Seconds() - Start) * 1000.0));
		});

		It(TEXT("creates a component's bound event as an entry point"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefBoundEvent"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph && Blueprint->SimpleConstructionScript);
			USCS_Node* ComponentNode = Blueprint->SimpleConstructionScript->CreateNode(UStaticMeshComponent::StaticClass(), TEXT("RefMesh"));
			Blueprint->SimpleConstructionScript->AddNode(ComponentNode);
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			const FString Identity = TEXT("self.RefMesh.OnComponentHit");
			FString Error;
			UEdGraphNode* Node = CreateEntryPoint(*Graph, TEXT("entry ") + Identity, FVector2D::ZeroVector, Error);
			if (TestNotNull(FString::Printf(TEXT("creates %s (%s)"), *Identity, *Error), Node))
			{
				check(Node);
				TestEqual(TEXT("reads back"), UBlueprintEditorLibrary::GetNodeReference(Node), FString(TEXT("entry ")) + Identity);
			}
			TestNull(TEXT("a second creation is refused"), CreateEntryPoint(*Graph, Identity, FVector2D::ZeroVector, Error));
			TestTrue(TEXT("naming the graph"), Error.Contains(TEXT("already implemented in graph")));
			TestNull(TEXT("a node reference refuses it"), CreateNodeFromReference(*Graph, Identity, FVector2D::ZeroVector, Error));
			TestTrue(TEXT("and names the creator"), Error.Contains(FString::Printf(TEXT("CreateEntryPoint(\"entry %s\")"), *Identity)));
			TestNull(TEXT("an unknown dispatcher is refused"), CreateEntryPoint(*Graph, TEXT("entry self.RefMesh.NoSuchDelegate"), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("and named"), Error.Contains(TEXT("NoSuchDelegate")));
		});

		It(TEXT("lists entry points that create through CreateEntryPoint and every other reference through CreateNodeFromReference"), [this]()
		{
			for (const TCHAR* Query : { TEXT("BeginPlay"), TEXT("Custom") })
			{
				UBlueprint* Probe = NewBlueprint(TEXT("BP_RefListingProbe"));
				const TArray<FBlueprintNodeReferenceMatch> Found = UBlueprintEditorLibrary::FindNodeReferences(UBlueprintEditorLibrary::FindEventGraph(Probe), Query);
				// The second query is wide, and what it finds depends on the plugins loaded, so it sweeps engine owners only, capped.
				const bool bExhaustive = FCString::Strcmp(Query, TEXT("BeginPlay")) == 0;
				TArray<FBlueprintNodeReferenceMatch> Matches;
				for (const FBlueprintNodeReferenceMatch& Match : Found)
				{
					FString OwnerError;
					const UClass* OwnerClass = bExhaustive || Match.Owner.IsEmpty() ? nullptr : UE::BlueprintReferences::ResolveOwnerReference(Match.Owner, OwnerError);
					if (bExhaustive || (IsEngineClass(OwnerClass) && Matches.Num() < 300))
					{
						Matches.Add(Match);
					}
				}
				AddInfo(FString::Printf(TEXT("%d results for '%s', %d swept"), Found.Num(), Query, Matches.Num()));
				TestTrue(FString::Printf(TEXT("'%s' finds something"), Query), Matches.Num() > 0);
				int32 EntryCount = 0;
				// Each entry point can exist only once per Blueprint, so those get a Blueprint of their own.
				UEdGraph* SharedGraph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefListing")));
				for (const FBlueprintNodeReferenceMatch& Match : Matches)
				{
					const bool bEntry = Match.Reference.StartsWith(TEXT("entry "));
					EntryCount += bEntry ? 1 : 0;
					UEdGraph* Graph = bEntry ? UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefListingEntry"))) : SharedGraph;
					UEdGraphNode* Node = bEntry ? UBlueprintEditorLibrary::CreateEntryPoint(Graph, Match.Reference, FVector2D::ZeroVector)
						: UBlueprintEditorLibrary::CreateNodeFromReference(Graph, Match.Reference, FVector2D::ZeroVector);
					if (TestNotNull(FString::Printf(TEXT("creates %s"), *Match.Reference), Node))
					{
						check(Node);
						TestEqual(FString::Printf(TEXT("reads back %s"), *Match.Reference), UBlueprintEditorLibrary::GetNodeReference(Node), Match.Reference);
					}
				}
				if (bExhaustive)
				{
					TestTrue(TEXT("BeginPlay lists an entry point"), EntryCount > 0);
				}
			}
		});
	});

	Describe(TEXT("EngineNodeIdentity"), [this]()
	{
		struct FInputIdentityCase
		{
			UClass* NodeClass;
			const TCHAR* Value;
		};

		It(TEXT("input event nodes name themselves, read back as entry points and rebuild from that name"), [this]()
		{
			using namespace UE::BlueprintReferences;
			using namespace UE::BlueprintReferences::Private;
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefNodeIdentity"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			// Each class takes a value its palette offers.
			const FString ActionName = AddActionMapping(TEXT("RefIdentityAction")).ToString();
			const FString AxisName = AddAxisMapping(TEXT("RefIdentityAxis")).ToString();
			const FString DigitalKey = EKeys::F5.GetFName().ToString();
			const FString AxisKey = EKeys::MouseX.GetFName().ToString();
			const FString VectorKey = EKeys::Tilt.GetFName().ToString();
			const FInputIdentityCase Cases[] = {
				{ UK2Node_InputKey::StaticClass(), *DigitalKey },
				{ UK2Node_InputAction::StaticClass(), *ActionName },
				{ UK2Node_InputAxisEvent::StaticClass(), *AxisName },
				{ UK2Node_InputAxisKeyEvent::StaticClass(), *AxisKey },
				{ UK2Node_InputVectorAxisEvent::StaticClass(), *VectorKey },
				{ UK2Node_InputTouch::StaticClass(), TEXT("") },
			};
			for (const FInputIdentityCase& Case : Cases)
			{
				const FString Label = Case.NodeClass->GetName();
				const FEntryFamily* Family = FindEntryFamilyForClass(Case.NodeClass);
				if (!TestNotNull(*(Label + TEXT(" is a discovered family")), Family))
				{
					continue;
				}
				check(Family);
				const IK2Node_EventNodeInterface* Defaults = Cast<IK2Node_EventNodeInterface>(Case.NodeClass->GetDefaultObject());
				TestEqual(*(Label + TEXT(" family")), Defaults->GetReferenceFamily(), Family->Prefix);

				const FString Identity = Family->Prefix + (Family->HasValue() ? FString(Case.Value) : FString());
				UEdGraphNode* Configured = NewObject<UEdGraphNode>(Graph, Case.NodeClass);
				IK2Node_EventNodeInterface* ConfiguredInterface = Cast<IK2Node_EventNodeInterface>(Configured);
				check(ConfiguredInterface);
				if (Family->HasValue())
				{
					TestTrue(*(Label + TEXT(" is unnamed until configured")), ConfiguredInterface->GetReferenceIdentity().IsEmpty());
				}
				FString Error;
				TestTrue(*(Label + TEXT(" configures from its identity")), ConfiguredInterface->InitializeFromReferenceIdentity(Identity, Error));
				TestEqual(*(Label + TEXT(" identity")), ConfiguredInterface->GetReferenceIdentity(), Identity);
				Graph->AddNode(Configured, false, false);
				TestEqual(*(Label + TEXT(" reads back as an entry point")), GetNodeReference(*Configured), EntrySpelling(Identity));

				UEdGraphNode* Rebuilt = NewObject<UEdGraphNode>(Graph, Case.NodeClass);
				IK2Node_EventNodeInterface* RebuiltInterface = Cast<IK2Node_EventNodeInterface>(Rebuilt);
				check(RebuiltInterface);
				TestTrue(*(Label + TEXT(" rebuilds from what it read back")), RebuiltInterface->InitializeFromReferenceIdentity(ConfiguredInterface->GetReferenceIdentity(), Error));
				TestEqual(*(Label + TEXT(" reads back the same")), RebuiltInterface->GetReferenceIdentity(), Identity);
				TestEqual(*(Label + TEXT(" canonical form is stable")), ConfiguredInterface->CanonicalizeReferenceIdentity(Identity, Error), Identity);
				Error.Reset();
				const FString OtherFamily = FamilyOf(Case.NodeClass == UK2Node_InputKey::StaticClass() ? UK2Node_InputAction::StaticClass() : UK2Node_InputKey::StaticClass());
				TestTrue(*(Label + TEXT(" refuses another family")), !RebuiltInterface->InitializeFromReferenceIdentity(OtherFamily + TEXT("x"), Error) && !Error.IsEmpty());
			}
		});

		It(TEXT("a key chord canonicalizes to the fixed modifier order and refuses what is not a key"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefChord"));
			UK2Node_InputKey* KeyNode = NewObject<UK2Node_InputKey>(UBlueprintEditorLibrary::FindEventGraph(Blueprint));
			const FString Family = KeyNode->GetReferenceFamily();
			FString Error;
			TestEqual(TEXT("reordered"), KeyNode->CanonicalizeReferenceIdentity(Family + TEXT("Cmd+Shift+Alt+Ctrl+F6"), Error),
				Family + TEXT("Ctrl+Alt+Shift+Cmd+F6"));
			TestTrue(TEXT("an unknown modifier is refused and named"),
				KeyNode->CanonicalizeReferenceIdentity(Family + TEXT("Hyper+F5"), Error).IsEmpty() && Error.Contains(TEXT("Hyper")));
			TestTrue(TEXT("an unregistered key is refused and named"),
				KeyNode->CanonicalizeReferenceIdentity(Family + TEXT("NoSuchKey"), Error).IsEmpty() && Error.Contains(TEXT("NoSuchKey")));
			TestFalse(TEXT("a refused identity configures nothing"), KeyNode->InitializeFromReferenceIdentity(Family + TEXT("NoSuchKey"), Error));
			TestFalse(TEXT("an unconfigured node is unnamed"), KeyNode->InputKey.IsValid());
			TestTrue(TEXT("and reads back empty"), KeyNode->GetReferenceIdentity().IsEmpty());
		});

		It(TEXT("an unregistered key still names its node, and None names nothing"), [this]()
		{
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefUnregisteredKey")));
			const FKey Unregistered(TEXT("NoSuchKey"));
			TestFalse(TEXT("the key is unregistered"), Unregistered.IsValid());

			UK2Node_InputKey* KeyNode = NewObject<UK2Node_InputKey>(Graph);
			KeyNode->InputKey = Unregistered;
			TestEqual(TEXT("key node"), KeyNode->GetReferenceIdentity(), KeyNode->GetReferenceFamily() + TEXT("NoSuchKey"));
			TestEqual(TEXT("as the library reads it"), UE::BlueprintReferences::GetNodeReference(*KeyNode), EntrySpelling(KeyNode->GetReferenceIdentity()));

			UK2Node_InputAxisKeyEvent* AxisKeyNode = NewObject<UK2Node_InputAxisKeyEvent>(Graph);
			AxisKeyNode->AxisKey = Unregistered;
			TestEqual(TEXT("axis key node"), AxisKeyNode->GetReferenceIdentity(), AxisKeyNode->GetReferenceFamily() + TEXT("NoSuchKey"));
			TestEqual(TEXT("axis key as the library reads it"), UE::BlueprintReferences::GetNodeReference(*AxisKeyNode), EntrySpelling(AxisKeyNode->GetReferenceIdentity()));

			UK2Node_InputVectorAxisEvent* VectorNode = NewObject<UK2Node_InputVectorAxisEvent>(Graph);
			VectorNode->AxisKey = Unregistered;
			TestEqual(TEXT("vector axis node"), VectorNode->GetReferenceIdentity(), VectorNode->GetReferenceFamily() + TEXT("NoSuchKey"));
			TestEqual(TEXT("vector axis as the library reads it"), UE::BlueprintReferences::GetNodeReference(*VectorNode), EntrySpelling(VectorNode->GetReferenceIdentity()));

			FString Error;
			UK2Node_InputAction* ActionNode = NewObject<UK2Node_InputAction>(Graph);
			TestTrue(TEXT("an action named None is refused"), !ActionNode->InitializeFromReferenceIdentity(ActionNode->GetReferenceFamily() + TEXT("None"), Error) && !Error.IsEmpty());
			Error.Reset();
			UK2Node_InputAxisEvent* AxisNode = NewObject<UK2Node_InputAxisEvent>(Graph);
			TestTrue(TEXT("an axis named None is refused"), !AxisNode->InitializeFromReferenceIdentity(AxisNode->GetReferenceFamily() + TEXT("None"), Error) && !Error.IsEmpty());

			UK2Node_InputTouch* TouchNode = NewObject<UK2Node_InputTouch>(Graph);
			TestTrue(TEXT("the touch name is case-sensitive"), TouchNode->CanonicalizeReferenceIdentity(TouchNode->GetReferenceFamily().ToLower(), Error).IsEmpty());
		});

		It(TEXT("subsystem getters accept their own subsystem bases and refuse the others"), [this]()
		{
			struct FBaseCase
			{
				const UClass* Base;
				bool bGetSubsystem;
				bool bFromPlayerController;
				bool bEngine;
				bool bEditor;
			};
			const FBaseCase Cases[] = {
				{ UGameInstanceSubsystem::StaticClass(), true, false, false, false },
				{ UWorldSubsystem::StaticClass(), true, false, false, false },
				{ ULocalPlayerSubsystem::StaticClass(), true, true, false, false },
				{ UAudioEngineSubsystem::StaticClass(), true, false, false, false },
				{ UEngineSubsystem::StaticClass(), false, false, true, false },
				{ UEditorSubsystem::StaticClass(), false, false, false, true },
			};
			for (const FBaseCase& Case : Cases)
			{
				const FString Label = Case.Base->GetName();
				TestEqual(*(Label + TEXT(" for GetSubsystem")), GetDefault<UK2Node_GetSubsystem>()->CanGetSubsystem(Case.Base), Case.bGetSubsystem);
				TestEqual(*(Label + TEXT(" for GetSubsystemFromPC")), GetDefault<UK2Node_GetSubsystemFromPC>()->CanGetSubsystem(Case.Base), Case.bFromPlayerController);
				TestEqual(*(Label + TEXT(" for GetEngineSubsystem")), GetDefault<UK2Node_GetEngineSubsystem>()->CanGetSubsystem(Case.Base), Case.bEngine);
				TestEqual(*(Label + TEXT(" for GetEditorSubsystem")), GetDefault<UK2Node_GetEditorSubsystem>()->CanGetSubsystem(Case.Base), Case.bEditor);
			}
			TestFalse(TEXT("no class"), GetDefault<UK2Node_GetSubsystem>()->CanGetSubsystem(nullptr));
			TestFalse(TEXT("a class that is no subsystem"), GetDefault<UK2Node_GetSubsystem>()->CanGetSubsystem(AActor::StaticClass()));
		});

		It(TEXT("pin getters on unallocated nodes return null, and the engine constants keep their values"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefEngineSymbols"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			TestNull(TEXT("select index pin"), NewObject<UK2Node_Select>(Graph)->GetIndexPinUnchecked());
			TestNull(TEXT("add component template name pin"), NewObject<UK2Node_AddComponent>(Graph)->GetTemplateNamePin());

			TestEqual(TEXT("message node metadata"), FBlueprintMetadata::MD_CannotGenerateMessageNodes, FName(TEXT("CannotGenerateMessageNodes")));
			const UBlueprint* Library = LoadObject<UBlueprint>(nullptr, *StandardMacro(FPackageName::GetShortName(UE::BlueprintGraph::StandardMacrosLibraryPath)), nullptr, LOAD_NoWarn | LOAD_Quiet);
			TestNotNull(TEXT("the macro library lives at that path"), Library);
			TestEqual(TEXT("and its macros are named by the Blueprint's own name"), Library ? Library->GetName() : FString(), FPackageName::GetShortName(UE::BlueprintGraph::StandardMacrosLibraryPath));
			TestNotNull(TEXT("class defaults pin option property"), UK2Node_GetClassDefaults::StaticClass()->FindPropertyByName(UK2Node_GetClassDefaults::GetShowPinForPropertiesPropertyName()));
		});
	});

	Describe(TEXT("OfferedInputValues"), [this]()
	{
		It(TEXT("creates every key, action and axis event the palette lists"), [this]()
		{
			using namespace UE::BlueprintReferences;
			const FName ActionName = AddActionMapping(TEXT("RefPaletteAction"));
			const FName AxisName = AddAxisMapping(TEXT("RefPaletteAxis"));
			FBlueprintActionDatabase::Get().RefreshClassActions(UK2Node_InputAction::StaticClass());
			FBlueprintActionDatabase::Get().RefreshClassActions(UK2Node_InputAxisEvent::StaticClass());
			UBlueprint* Probe = NewBlueprint(TEXT("BP_RefOfferedProbe"));
			UEdGraph* ProbeGraph = UBlueprintEditorLibrary::FindEventGraph(Probe);
			check(ProbeGraph);
			const UClass* const NodeClasses[] = {
				UK2Node_InputKey::StaticClass(), UK2Node_InputAxisKeyEvent::StaticClass(), UK2Node_InputVectorAxisEvent::StaticClass(),
				UK2Node_InputAction::StaticClass(), UK2Node_InputAxisEvent::StaticClass(),
			};
			TMap<const UClass*, TArray<FString>> Listed;
			Private::ForEachRegistryAction(*ProbeGraph, *Probe,
				[&Listed, &NodeClasses, ProbeGraph](FBlueprintActionFilter& Filter, UObject* ActionObject, UBlueprintNodeSpawner* NodeSpawner)
				{
					const UClass* NodeClass = NodeSpawner->NodeClass.Get();
					if (!Algo::Find(NodeClasses, NodeClass))
					{
						return false;
					}
					FBlueprintActionInfo Action(ActionObject, NodeSpawner);
					if (Filter.IsFiltered(Action))
					{
						return false;
					}
					const IK2Node_EventNodeInterface* Template = Cast<IK2Node_EventNodeInterface>(NodeSpawner->GetTemplateNode(ProbeGraph));
					const FString Identity = Template ? Template->GetReferenceIdentity() : FString();
					// A mapping may have an empty name, which the palette lists and no identity can spell.
					if (!Identity.IsEmpty())
					{
						Listed.FindOrAdd(NodeClass).AddUnique(Identity);
					}
					return false;
				});
			TestTrue(TEXT("the palette lists the test's action mapping"),
				Listed.FindOrAdd(UK2Node_InputAction::StaticClass()).Contains(FamilyOf(UK2Node_InputAction::StaticClass()) + ActionName.ToString()));
			TestTrue(TEXT("and its axis mapping"),
				Listed.FindOrAdd(UK2Node_InputAxisEvent::StaticClass()).Contains(FamilyOf(UK2Node_InputAxisEvent::StaticClass()) + AxisName.ToString()));
			for (const UClass* NodeClass : NodeClasses)
			{
				const TArray<FString>& Identities = Listed.FindOrAdd(NodeClass);
				if (!TestFalse(FString::Printf(TEXT("the palette lists %s events"), *NodeClass->GetName()), Identities.IsEmpty()))
				{
					continue;
				}
				// One identity per Blueprint, so every listed value of a family fits in one Blueprint.
				UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefOffered")));
				check(Graph);
				int32 CreatedCount = 0;
				for (const FString& Identity : Identities)
				{
					FString Error;
					UEdGraphNode* Node = CreateEntryPoint(*Graph, EntrySpelling(Identity), FVector2D::ZeroVector, Error);
					if (TestNotNull(FString::Printf(TEXT("creates %s (%s)"), *Identity, *Error), Node))
					{
						check(Node);
						++CreatedCount;
						TestEqual(FString::Printf(TEXT("reads back %s"), *Identity), GetNodeReference(*Node), EntrySpelling(Identity));
					}
				}
				AddInfo(FString::Printf(TEXT("%s: %d listed, %d created"), *NodeClass->GetName(), Identities.Num(), CreatedCount));
			}
		});

		It(TEXT("refuses a key its family's palette does not offer, and names the family that offers it"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefUnofferedKeys")));
			check(Graph);
			const FString KeyFamily = FamilyOf(UK2Node_InputKey::StaticClass());
			const FString AxisKeyFamily = FamilyOf(UK2Node_InputAxisKeyEvent::StaticClass());
			const FString VectorFamily = FamilyOf(UK2Node_InputVectorAxisEvent::StaticClass());
			const FString Digital = EKeys::F5.GetFName().ToString();
			const FString Axis1D = EKeys::MouseX.GetFName().ToString();
			const FString Vector = EKeys::Tilt.GetFName().ToString();
			struct FUnofferedKey
			{
				FString Identity;
				FString Offered;
			};
			const FUnofferedKey Unoffered[] = {
				{ KeyFamily + Axis1D, AxisKeyFamily + Axis1D },
				{ KeyIdentity(EKeys::MouseX, true), AxisKeyFamily + Axis1D },
				{ KeyFamily + Vector, VectorFamily + Vector },
				{ AxisKeyFamily + Digital, KeyFamily + Digital },
				{ AxisKeyFamily + Vector, VectorFamily + Vector },
				{ VectorFamily + Axis1D, AxisKeyFamily + Axis1D },
				{ VectorFamily + Digital, KeyFamily + Digital },
			};
			for (const FUnofferedKey& Case : Unoffered)
			{
				FString Error;
				TestNull(FString::Printf(TEXT("refuses %s"), *Case.Identity), CreateEntryPoint(*Graph, EntrySpelling(Case.Identity), FVector2D::ZeroVector, Error));
				TestTrue(FString::Printf(TEXT("naming %s for %s (%s)"), *Case.Offered, *Case.Identity, *Error), Error.Contains(Case.Offered));
			}
			for (const FString& Identity : { KeyFamily + Digital, AxisKeyFamily + Axis1D, VectorFamily + Vector })
			{
				FString Error;
				TestNotNull(FString::Printf(TEXT("creates %s (%s)"), *Identity, *Error), CreateEntryPoint(*Graph, EntrySpelling(Identity), FVector2D::ZeroVector, Error));
			}

			FString Error;
			UK2Node_InputAxisKeyEvent* AxisKeyNode = NewObject<UK2Node_InputAxisKeyEvent>(Graph);
			TestFalse(TEXT("a node configured directly refuses the same key"), AxisKeyNode->InitializeFromReferenceIdentity(AxisKeyFamily + Digital, Error));
			TestFalse(TEXT("and stays unconfigured"), AxisKeyNode->AxisKey.IsValid());

			TArray<FKey> AllKeys;
			EKeys::GetAllKeys(AllKeys);
			const FKey* Unbindable = AllKeys.FindByPredicate([](const FKey& Key)
				{
					return Key.IsValid() && !Key.IsBindableInBlueprints() && !Key.GetFName().ToString().Contains(TEXT("+"));
				});
			if (!Unbindable)
			{
				AddInfo(TEXT("no registered key is unbindable in Blueprints; that case is skipped"));
				return;
			}
			for (const FString& Family : { KeyFamily, AxisKeyFamily, VectorFamily })
			{
				const FString Identity = Family + Unbindable->GetFName().ToString();
				TestNull(FString::Printf(TEXT("refuses %s"), *Identity), CreateEntryPoint(*Graph, EntrySpelling(Identity), FVector2D::ZeroVector, Error));
				TestTrue(FString::Printf(TEXT("saying %s is not bindable (%s)"), *Identity, *Error), Error.Contains(TEXT("not bindable in Blueprints")));
			}
		});

		It(TEXT("refuses an action or axis name the input settings do not offer, and points to them"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefUnofferedNames")));
			check(Graph);
			const FString ActionFamily = FamilyOf(UK2Node_InputAction::StaticClass());
			const FString AxisFamily = FamilyOf(UK2Node_InputAxisEvent::StaticClass());
			const FName ActionName = AddActionMapping(TEXT("RefOfferedAction"));
			const FName AxisName = AddAxisMapping(TEXT("RefOfferedAxis"));
			const FName DeprecatedAction = AddActionMapping(TEXT("RefDeprecatedAction"));
			const FName DeprecatedAxis = AddAxisMapping(TEXT("RefDeprecatedAxis"));
			DeprecateMapping(DeprecatedAction);
			DeprecateMapping(DeprecatedAxis);
			SetDeprecationWarnings(true);
			const FString Unoffered[] = {
				ActionFamily + UniqueMappingName(TEXT("RefUnmappedAction")).ToString(), AxisFamily + UniqueMappingName(TEXT("RefUnmappedAxis")).ToString(),
				ActionFamily + DeprecatedAction.ToString(), AxisFamily + DeprecatedAxis.ToString(),
				ActionFamily + AxisName.ToString(), AxisFamily + ActionName.ToString(),
			};
			for (const FString& Identity : Unoffered)
			{
				FString Error;
				TestNull(FString::Printf(TEXT("refuses %s"), *Identity), CreateEntryPoint(*Graph, EntrySpelling(Identity), FVector2D::ZeroVector, Error));
				TestTrue(FString::Printf(TEXT("pointing to the input settings for %s (%s)"), *Identity, *Error), Error.Contains(TEXT("Project Settings > Input")));
			}
			// The name is matched like the FName it is stored as, and reads back as the settings spell it.
			const FString Offered[] = { ActionFamily + ActionName.ToString(), AxisFamily + AxisName.ToString() };
			for (const FString& Identity : Offered)
			{
				const FString Family = Identity.StartsWith(ActionFamily) ? ActionFamily : AxisFamily;
				const FString Typed = Family + Identity.Mid(Family.Len()).ToLower();
				FString Error;
				UEdGraphNode* Node = CreateEntryPoint(*Graph, EntrySpelling(Typed), FVector2D::ZeroVector, Error);
				if (TestNotNull(FString::Printf(TEXT("creates %s (%s)"), *Typed, *Error), Node))
				{
					check(Node);
					TestEqual(FString::Printf(TEXT("reads back %s"), *Identity), GetNodeReference(*Node), EntrySpelling(Identity));
				}
			}
			SetDeprecationWarnings(false);
			for (const FString& Identity : { ActionFamily + DeprecatedAction.ToString(), AxisFamily + DeprecatedAxis.ToString() })
			{
				FString Error;
				TestNotNull(FString::Printf(TEXT("creates deprecated %s while deprecation warnings are off (%s)"), *Identity, *Error),
					CreateEntryPoint(*Graph, EntrySpelling(Identity), FVector2D::ZeroVector, Error));
			}
		});

		It(TEXT("still reads a node whose key or name the palette does not offer"), [this]()
		{
			using namespace UE::BlueprintReferences;
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefStaleInput")));
			check(Graph);
			UK2Node_InputKey* KeyNode = NewObject<UK2Node_InputKey>(Graph);
			KeyNode->InputKey = EKeys::MouseX;
			UK2Node_InputAxisKeyEvent* AxisKeyNode = NewObject<UK2Node_InputAxisKeyEvent>(Graph);
			AxisKeyNode->Initialize(EKeys::F5);
			UK2Node_InputVectorAxisEvent* VectorNode = NewObject<UK2Node_InputVectorAxisEvent>(Graph);
			VectorNode->Initialize(EKeys::MouseX);
			UK2Node_InputAction* ActionNode = NewObject<UK2Node_InputAction>(Graph);
			ActionNode->InputActionName = UniqueMappingName(TEXT("RefStaleAction"));
			UK2Node_InputAxisEvent* AxisNode = NewObject<UK2Node_InputAxisEvent>(Graph);
			AxisNode->Initialize(UniqueMappingName(TEXT("RefStaleAxis")));
			for (UEdGraphNode* Node : TArray<UEdGraphNode*>{ KeyNode, AxisKeyNode, VectorNode, ActionNode, AxisNode })
			{
				Graph->AddNode(Node, false, false);
				const IK2Node_EventNodeInterface* Named = Cast<IK2Node_EventNodeInterface>(Node);
				check(Named);
				const FString Identity = Named->GetReferenceIdentity();
				TestFalse(FString::Printf(TEXT("%s names itself"), *Node->GetClass()->GetName()), Identity.IsEmpty());
				TestEqual(FString::Printf(TEXT("%s reads back"), *Node->GetClass()->GetName()), GetNodeReference(*Node), EntrySpelling(Identity));
				FString Error;
				TestNull(FString::Printf(TEXT("but %s is not created again"), *Identity), CreateEntryPoint(*Graph, EntrySpelling(Identity), FVector2D::ZeroVector, Error));
			}
		});
	});

	Describe(TEXT("EntryFamilyValidation"), [this]()
	{
		using namespace UE::BlueprintReferences;
		using namespace UE::BlueprintReferences::Private;

		// Two real engine classes stand in for node kinds, so no fixture classes exist; only the claimed prefixes are made up.
		const auto ProblemsFor = [](const TCHAR* Prefix, const UClass* NodeClass = UK2Node_InputKey::StaticClass())
		{
			return ValidateEntryFamilies({ { NodeClass, Prefix } });
		};

		It(TEXT("accepts the families the engine's own node kinds declare"), [this]()
		{
			const TArray<FEntryFamilyCandidate> Candidates = DiscoverEntryFamilyCandidates();
			TestTrue(TEXT("some are declared"), Candidates.Num() > 0);
			for (const FEntryFamilyProblem& Problem : ValidateEntryFamilies(Candidates))
			{
				AddError(Problem.Message);
			}
		});

		// The library reads its own entry classes itself, a base can leave the family to its subclasses, and the Completeness spec judges an entry class that declares none.
		It(TEXT("gives every engine node class that implements either identity interface a valid family no other class claims"), [this]()
		{
			TArray<const UClass*> Implementers;
			for (TObjectIterator<UClass> It; It; ++It)
			{
				const UClass* Class = *It;
				if (Class->IsNative() && !Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists) && IsEngineModuleClass(Class) && !IsBuiltInEntryClass(*Class)
					&& (Class->ImplementsInterface(UK2Node_EventNodeInterface::StaticClass()) || Class->ImplementsInterface(UK2Node_ReferenceIdentityInterface::StaticClass())))
				{
					Implementers.Add(Class);
				}
			}
			TestTrue(TEXT("some node classes implement them"), !Implementers.IsEmpty());
			TMap<FString, const UClass*> ClassByWord;
			for (const UClass* Class : Implementers)
			{
				const bool bBaseOfAnother = Implementers.ContainsByPredicate([Class](const UClass* Other) { return Other != Class && Other->IsChildOf(Class); });
				const FEntryFamily* Family = FindEntryFamilyForClass(Class);
				Family = Family ? Family : FindNodeFamilyForClass(Class);
				if (!Family)
				{
					const bool bUndeclaredEntry = Class->ImplementsInterface(UK2Node_EventNodeInterface::StaticClass()) && FamilyOf(Class).IsEmpty();
					TestTrue(FString::Printf(TEXT("%s has a valid family, or is a base that leaves it to its subclasses"), *Class->GetName()), bUndeclaredEntry || (bBaseOfAnother && !IsExcludedFamilyClass(Class)));
					continue;
				}
				const FString Word = Family->HasValue() ? Family->Prefix.LeftChop(1) : Family->Prefix;
				if (const UClass* const* Claimant = ClassByWord.Find(Word.ToLower()))
				{
					AddError(FString::Printf(TEXT("%s and %s both claim the family \"%s\"."), *(*Claimant)->GetName(), *Class->GetName(), *Word));
				}
				ClassByWord.Add(Word.ToLower(), Class);
			}
		});

		It(TEXT("refuses two classes that claim one prefix, naming both"), [this]()
		{
			const TArray<FEntryFamilyProblem> Problems = ValidateEntryFamilies({
				{ UK2Node_InputKey::StaticClass(), TEXT("Dup|") },
				{ UK2Node_InputAction::StaticClass(), TEXT("Dup|") },
			});
			if (TestEqual(TEXT("one problem"), Problems.Num(), 1))
			{
				TestTrue(TEXT("naming the prefix"), Problems[0].Message.Contains(TEXT("\"Dup|\"")));
				TestTrue(TEXT("and both classes"), Problems[0].Message.Contains(UK2Node_InputKey::StaticClass()->GetName())
					&& Problems[0].Message.Contains(UK2Node_InputAction::StaticClass()->GetName()));
				TestTrue(TEXT("listing both"), Problems[0].Classes.Contains(UK2Node_InputKey::StaticClass()) && Problems[0].Classes.Contains(UK2Node_InputAction::StaticClass()));
			}
		});

		It(TEXT("refuses a prefix that is one of the library's own, a verb or an owner word"), [this, ProblemsFor]()
		{
			TArray<FString> Taken;
			for (const FBuiltInEntryPrefix& BuiltIn : BuiltInEntryPrefixes())
			{
				Taken.Add(BuiltIn.Prefix);
			}
			for (const FVerbWord& Verb : VerbWords())
			{
				Taken.Add(FString(Verb.Word) + PartSeparator);
			}
			for (const TCHAR* Owner : ReservedOwnerWords())
			{
				Taken.Add(FString(Owner) + PartSeparator);
			}
			for (const FString& Prefix : Taken)
			{
				for (const FString& Spelled : { Prefix, Prefix.LeftChop(1) })
				{
					const TArray<FEntryFamilyProblem> Problems = ProblemsFor(*Spelled);
					if (TestEqual(FString::Printf(TEXT("refuses '%s'"), *Spelled), Problems.Num(), 1))
					{
						TestTrue(FString::Printf(TEXT("naming it: '%s'"), *Spelled), Problems[0].Message.Contains(FString::Printf(TEXT("\"%s\""), *Spelled)));
					}
				}
			}
		});

		It(TEXT("refuses a malformed prefix, and accepts one that is the whole reference"), [this, ProblemsFor]()
		{
			for (const TCHAR* Prefix : { TEXT(""), TEXT("|"), TEXT("Has.Dot|"), TEXT("Has.Dot"), TEXT("A/B|"), TEXT("Two|Bars|"), TEXT("has space|") })
			{
				const TArray<FEntryFamilyProblem> Problems = ProblemsFor(Prefix);
				if (TestEqual(FString::Printf(TEXT("refuses '%s'"), Prefix), Problems.Num(), 1))
				{
					TestTrue(FString::Printf(TEXT("naming it: '%s'"), Prefix), Problems[0].Message.Contains(FString::Printf(TEXT("\"%s\""), Prefix)));
				}
			}
			TestEqual(TEXT("a prefix with no '|' is a family without a value"), ProblemsFor(TEXT("NoBar")).Num(), 0);
			TestEqual(TEXT("and one with it takes a value"), ProblemsFor(TEXT("WithBar|")).Num(), 0);
		});

		It(TEXT("refuses a class that is, or is a base of, a class the library reads itself"), [this, ProblemsFor]()
		{
			for (const FBuiltInNodeKind& Kind : BuiltInNodeKinds())
			{
				if (Kind.Role == EBuiltInRole::Plain)
				{
					continue;
				}
				const UClass* BuiltIn = Kind.NodeClass();
				// A class from a module that is not loaded (UMGEditor's widget animation event) cannot overlap a candidate.
				if (!BuiltIn)
				{
					continue;
				}
				const UClass* const Overlapping[] = { BuiltIn, BuiltIn->GetSuperClass() };
				for (const UClass* Candidate : Overlapping)
				{
					const TArray<FEntryFamilyProblem> Problems = ProblemsFor(TEXT("Over|"), Candidate);
					const bool bNamesBuiltIn = Problems.ContainsByPredicate([BuiltIn, Candidate](const FEntryFamilyProblem& Problem)
					{
						return Problem.Message.Contains(BuiltIn->GetName()) && Problem.Classes.Contains(Candidate);
					});
					TestTrue(FString::Printf(TEXT("refuses %s against %s"), *Candidate->GetName(), *BuiltIn->GetName()), bNamesBuiltIn);
				}
			}
			// Only the candidate is at fault, so a problem never lists the library's own class as a class to exclude.
			for (const FBuiltInNodeKind& Kind : BuiltInNodeKinds())
			{
				const UClass* BuiltIn = Kind.NodeClass();
				if (!BuiltIn)
				{
					continue;
				}
				for (const FEntryFamilyProblem& Problem : ProblemsFor(TEXT("Over|"), UK2Node::StaticClass()))
				{
					TestFalse(FString::Printf(TEXT("%s is not excluded for a family on its base"), *BuiltIn->GetName()), Problem.Classes.Contains(BuiltIn));
				}
			}
			// Deriving from a built-in class is how the axis nodes are made, and each reads through its own family.
			TestEqual(TEXT("a class derived from a built-in class is accepted"), ProblemsFor(TEXT("Axis|"), UK2Node_InputAxisEvent::StaticClass()).Num(), 0);
		});

		It(TEXT("refuses a class that declares two families, and accepts a family class derived from another's"), [this]()
		{
			const TArray<FEntryFamilyProblem> Twice = ValidateEntryFamilies({
				{ UK2Node_InputKey::StaticClass(), TEXT("First|") },
				{ UK2Node_InputKey::StaticClass(), TEXT("Second|") },
			});
			if (TestEqual(TEXT("one problem"), Twice.Num(), 1))
			{
				TestTrue(TEXT("naming the class"), Twice[0].Message.Contains(UK2Node_InputKey::StaticClass()->GetName()));
			}
			const TArray<FEntryFamilyProblem> Derived = ValidateEntryFamilies({
				{ UK2Node_InputAxisKeyEvent::StaticClass(), TEXT("Base|") },
				{ UK2Node_InputVectorAxisEvent::StaticClass(), TEXT("Derived|") },
			});
			TestEqual(TEXT("each family reads exactly its own class"), Derived.Num(), 0);
		});

		It(TEXT("shares one prefix space between entry and node families, and refuses a class that declares one of each"), [this]()
		{
			const TArray<FEntryFamilyProblem> Shared = ValidateEntryFamilies({
				{ UK2Node_InputKey::StaticClass(), TEXT("Shared|"), EFamilyKind::Entry },
				{ UK2Node_Self::StaticClass(), TEXT("Shared|"), EFamilyKind::Node },
			});
			if (TestEqual(TEXT("one problem for a word both kinds claim"), Shared.Num(), 1))
			{
				TestTrue(TEXT("naming both classes"), Shared[0].Classes.Contains(UK2Node_InputKey::StaticClass()) && Shared[0].Classes.Contains(UK2Node_Self::StaticClass()));
			}
			const TArray<FEntryFamilyProblem> Both = ValidateEntryFamilies({
				{ UK2Node_Self::StaticClass(), TEXT("AsEntry|"), EFamilyKind::Entry },
				{ UK2Node_Self::StaticClass(), TEXT("AsNode|"), EFamilyKind::Node },
			});
			TestEqual(TEXT("one problem for a class with a family of each kind"), Both.Num(), 1);
			TestEqual(TEXT("a node family follows the entry family rules"), ValidateEntryFamilies({ { UK2Node_Self::StaticClass(), TEXT("set"), EFamilyKind::Node } }).Num(), 1);

			const FScopedEntryFamilyCandidates Scoped({
				{ UK2Node_InputKey::StaticClass(), TEXT("EntryWord|"), EFamilyKind::Entry },
				{ UK2Node_Self::StaticClass(), TEXT("NodeWord"), EFamilyKind::Node },
			});
			TestTrue(TEXT("a node family is found by its body"), FindNodeFamilyForBody(TEXT("NodeWord")) != nullptr && FindNodeFamilyForBody(TEXT("NodeWord"))->NodeClass == UK2Node_Self::StaticClass());
			TestNull(TEXT("and never as an entry"), FindEntryFamilyForBody(TEXT("NodeWord")));
			TestNull(TEXT("an entry family is never a node family"), FindNodeFamilyForBody(TEXT("EntryWord|x")));
			TestTrue(TEXT("each kind keeps its own list"), EntryFamilies().Num() == 1 && NodeFamilies().Num() == 1);
		});
	});

	Describe(TEXT("EntryFamilyExclusion"), [this]()
	{
		using namespace UE::BlueprintReferences;
		using namespace UE::BlueprintReferences::Private;

		It(TEXT("treats a prefix with and without its bar as one prefix"), [this]()
		{
			const TArray<FEntryFamilyProblem> Problems = ValidateEntryFamilies({
				{ UK2Node_InputKey::StaticClass(), TEXT("Twin") },
				{ UK2Node_InputAction::StaticClass(), TEXT("Twin|") },
			});
			if (TestEqual(TEXT("one problem"), Problems.Num(), 1))
			{
				TestTrue(TEXT("naming both classes"), Problems[0].Classes.Contains(UK2Node_InputKey::StaticClass()) && Problems[0].Classes.Contains(UK2Node_InputAction::StaticClass()));
			}
		});

		It(TEXT("excludes only the derived class when it inherits its parent's prefix"), [this]()
		{
			const TArray<FEntryFamilyProblem> Problems = ValidateEntryFamilies({
				{ UK2Node_InputAxisKeyEvent::StaticClass(), TEXT("Same|") },
				{ UK2Node_InputVectorAxisEvent::StaticClass(), TEXT("Same|") },
			});
			if (TestEqual(TEXT("one problem"), Problems.Num(), 1))
			{
				TestTrue(TEXT("excluding the derived class alone"), Problems[0].Classes.Num() == 1 && Problems[0].Classes[0] == UK2Node_InputVectorAxisEvent::StaticClass());
				TestTrue(TEXT("and naming both"), Problems[0].Message.Contains(UK2Node_InputAxisKeyEvent::StaticClass()->GetName()) && Problems[0].Message.Contains(UK2Node_InputVectorAxisEvent::StaticClass()->GetName()));
				TestTrue(TEXT("as an inherited family, which is logged rather than warned about"), Problems[0].bInheritedFamily);
			}
			FScopedEntryFamilyCandidates Inherited({
				{ UK2Node_InputAxisKeyEvent::StaticClass(), TEXT("Same|") },
				{ UK2Node_InputVectorAxisEvent::StaticClass(), TEXT("Same|") },
			});
			TestNotNull(TEXT("the parent keeps its family"), FindEntryFamilyForClass(UK2Node_InputAxisKeyEvent::StaticClass()));
			TestTrue(TEXT("the child is excluded"), IsExcludedFamilyClass(UK2Node_InputVectorAxisEvent::StaticClass()) && FindEntryFamilyForClass(UK2Node_InputVectorAxisEvent::StaticClass()) == nullptr);
			// The child derives from UK2Node_Event, which does not make it a class the library reads itself.
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefInheritedPrefix")));
			check(Graph);
			UK2Node_InputVectorAxisEvent* ChildNode = NewObject<UK2Node_InputVectorAxisEvent>(Graph);
			ChildNode->AxisKey = EKeys::Tilt;
			TestTrue(TEXT("a node of the excluded class reads back empty"), GetNodeReference(*ChildNode).IsEmpty());
			TestTrue(TEXT("and its class stays unlisted"), IsEntryHeadNodeClass(*UK2Node_InputVectorAxisEvent::StaticClass()));
			TestTrue(TEXT("as a class with an unusable family"), DeclaresUnusableFamily(*UK2Node_InputVectorAxisEvent::StaticClass()));
		});

		It(TEXT("keeps reading the library's own entry nodes when a family names their class"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefBuiltInOverlap"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			FString Error;
			const FString BeginPlay = EntrySpelling(SelfMember(TEXT("ReceiveBeginPlay")));
			UEdGraphNode* Node = CreateEntryPoint(*Graph, BeginPlay, FVector2D::ZeroVector, Error);
			if (!TestNotNull(FString::Printf(TEXT("creates the event (%s)"), *Error), Node))
			{
				return;
			}
			check(Node);
			for (const UClass* Claimed : { UK2Node_Event::StaticClass(), UK2Node::StaticClass() })
			{
				FScopedEntryFamilyCandidates Overlapping({ { Claimed, TEXT("Over|") } });
				TestTrue(FString::Printf(TEXT("%s is excluded as a family"), *Claimed->GetName()), IsExcludedFamilyClass(Claimed));
				TestFalse(TEXT("but a custom event is not"), IsExcludedFamilyClass(UK2Node_CustomEvent::StaticClass()));
				TestEqual(FString::Printf(TEXT("a plain event still reads back with %s claimed"), *Claimed->GetName()), GetNodeReference(*Node), BeginPlay);
			}
		});

		It(TEXT("refuses a node its family cannot configure, and leaves no node behind"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefUnconfigurable"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			// A node class that declares a family but keeps the default InitializeFromReferenceIdentity.
			FScopedEntryFamilyCandidates Blank({ { UK2Node_InputKeyEvent::StaticClass(), TEXT("Blank|") } });
			TestNotNull(TEXT("the family is valid"), FindEntryFamilyForClass(UK2Node_InputKeyEvent::StaticClass()));
			const int32 NodesBefore = Graph->Nodes.Num();
			FString Error;
			TestNull(TEXT("creation is refused"), CreateEntryPoint(*Graph, EntrySpelling(TEXT("Blank|x")), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("saying which node class cannot be configured"), Error.Contains(UK2Node_InputKeyEvent::StaticClass()->GetName()));
			TestEqual(TEXT("and no node is left in the graph"), Graph->Nodes.Num(), NodesBefore);
		});
	});

	Describe(TEXT("Grammar"), [this]()
	{
		using namespace UE::BlueprintReferences;
		using namespace UE::BlueprintReferences::Private;

		It(TEXT("round-trips every verb through its table"), [this]()
		{
			TestEqual(TEXT("one row per verb but None"), VerbWords().Num(), static_cast<int32>(EReferenceVerb::Entry));
			TSet<FString> Words;
			for (const FVerbWord& Row : VerbWords())
			{
				bool bAlreadyListed = false;
				Words.Add(Row.Word, &bAlreadyListed);
				TestFalse(FString::Printf(TEXT("'%s' is listed once"), Row.Word), bAlreadyListed);
				EReferenceVerb Verb = EReferenceVerb::None;
				FString Body, Error;
				TestTrue(FString::Printf(TEXT("'%s' parses"), Row.Word), ParseReference(MakeReference(Row.Verb, TEXT("Body")), Verb, Body, Error));
				TestTrue(FString::Printf(TEXT("'%s' reads back its verb"), Row.Word), Verb == Row.Verb);
				TestEqual(FString::Printf(TEXT("'%s' keeps its body"), Row.Word), Body, FString(TEXT("Body")));
				TestEqual(FString::Printf(TEXT("'%s' is the word of its verb"), Row.Word), FString(VerbWord(Row.Verb)), FString(Row.Word));
			}
			TestTrue(TEXT("None has no word"), FCString::Strlen(VerbWord(EReferenceVerb::None)) == 0);
		});

		It(TEXT("round-trips every built-in entry prefix, owner word and select word"), [this]()
		{
			for (const FBuiltInEntryPrefix& Row : BuiltInEntryPrefixes())
			{
				const FString Identity = FString(Row.Prefix) + TEXT("Name");
				EReferenceVerb Verb = EReferenceVerb::None;
				FString Body, Error;
				TestTrue(FString::Printf(TEXT("'%s' parses under entry"), Row.Prefix), ParseReference(MakeReference(EReferenceVerb::Entry, Identity), Verb, Body, Error));
				TestTrue(FString::Printf(TEXT("'%s' reads back the entry verb"), Row.Prefix), Verb == EReferenceVerb::Entry);
				TestEqual(FString::Printf(TEXT("'%s' keeps its identity"), Row.Prefix), Body, Identity);
			}
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefGrammarWords")));
			check(Graph);
			for (const FSelectIndexWord& Row : SelectIndexWords())
			{
				const FString Reference = MakeReference(EReferenceVerb::Select, Row.Word);
				UEdGraphNode* Node = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, Reference, FVector2D::ZeroVector);
				if (TestNotNull(FString::Printf(TEXT("creates %s"), *Reference), Node))
				{
					check(Node);
					TestEqual(FString::Printf(TEXT("reads back %s"), *Reference), UBlueprintEditorLibrary::GetNodeReference(Node), Reference);
				}
				TestTrue(FString::Printf(TEXT("'%s' finds its category"), Row.Word), FindSelectIndexWord(FString(Row.Word)) && FindSelectIndexWord(FString(Row.Word))->Category == Row.Category);
				TestTrue(FString::Printf(TEXT("'%s' finds its word"), Row.Word), FindSelectIndexWord(Row.Category) && FString(FindSelectIndexWord(Row.Category)->Word) == Row.Word);
			}
			for (const TCHAR* Owner : ReservedOwnerWords())
			{
				TestTrue(FString::Printf(TEXT("'%s' is reserved"), Owner), IsReservedOwnerWord(Owner));
				FString OwnerPart, MemberPart, SplitError;
				TestTrue(FString::Printf(TEXT("'%s' splits as an owner"), Owner), SplitMemberReference(FString(Owner) + TEXT(".Member"), OwnerPart, MemberPart, SplitError) && OwnerPart == Owner);
			}
		});

		It(TEXT("keeps a native type named like an owner word on its path"), [this]()
		{
			for (const TCHAR* Owner : ReservedOwnerWords())
			{
				const FString Path = FPackageName::GetModuleScriptPackageName(FStringView(TEXT("Testing"))) + MemberSeparator + Owner;
				TestEqual(FString::Printf(TEXT("a class named '%s' spells its path"), Owner), OwnerSpellingForPath(Path, true), Path);
			}
			TestEqual(TEXT("another native name spells bare"), OwnerSpellingForPath(FPackageName::GetModuleScriptPackageName(FStringView(TEXT("Testing"))) + MemberSeparator + TEXT("Other"), true), FString(TEXT("Other")));
		});

		It(TEXT("round-trips every key modifier flag through the key node's table"), [this]()
		{
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefModifiers")));
			check(Graph);
			TSet<FString> Seen;
			for (int32 Mask = 0; Mask < 16; ++Mask)
			{
				UK2Node_InputKey* Written = NewObject<UK2Node_InputKey>(Graph);
				Written->InputKey = EKeys::F5;
				Written->bControl = (Mask & 1) != 0;
				Written->bAlt = (Mask & 2) != 0;
				Written->bShift = (Mask & 4) != 0;
				Written->bCommand = (Mask & 8) != 0;
				const FString Identity = Written->GetReferenceIdentity();
				bool bAlreadySeen = false;
				Seen.Add(Identity, &bAlreadySeen);
				TestFalse(FString::Printf(TEXT("'%s' is the only spelling of its modifiers"), *Identity), bAlreadySeen);
				UK2Node_InputKey* Parsed = NewObject<UK2Node_InputKey>(Graph);
				FString Error;
				if (TestTrue(FString::Printf(TEXT("'%s' parses (%s)"), *Identity, *Error), Parsed->InitializeFromReferenceIdentity(Identity, Error)))
				{
					TestTrue(FString::Printf(TEXT("'%s' reads back its flags"), *Identity),
						Parsed->bControl == Written->bControl && Parsed->bAlt == Written->bAlt && Parsed->bShift == Written->bShift && Parsed->bCommand == Written->bCommand
						&& Parsed->InputKey == Written->InputKey);
				}
			}
		});

		It(TEXT("refuses a declaration with one message that names the function declaring it"), [this]()
		{
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefDeclarations")));
			check(Graph);
			for (const FBuiltInNodeKind& Kind : BuiltInNodeKinds())
			{
				if (Kind.Role != EBuiltInRole::Anchor)
				{
					continue;
				}
				const FString Token = NodeTokenForClassName(*Kind.NodeClass());
				FString Error;
				TestNull(FString::Printf(TEXT("'%s' is no node"), *Token), CreateNodeFromReference(*Graph, Token, FVector2D::ZeroVector, Error));
				TestEqual(FString::Printf(TEXT("the node refusal for '%s'"), *Token), Error, DeclarationMessage(Token, Kind));
				TestNull(FString::Printf(TEXT("'%s' is no entry point"), *Token), CreateEntryPoint(*Graph, Token, FVector2D::ZeroVector, Error));
				TestEqual(FString::Printf(TEXT("the entry refusal for '%s'"), *Token), Error, DeclarationMessage(Token, Kind));
				TestTrue(FString::Printf(TEXT("naming %s"), *Kind.DeclaringFunction().ToString()), Error.Contains(Kind.DeclaringFunction().ToString()));
				TestTrue(FString::Printf(TEXT("'%s' is found as an anchor token"), *Token), FindAnchorKindForToken(Token) == &Kind);
			}
		});

		It(TEXT("finds the pins and classes the library looks up on the real nodes"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefEngineNames"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			check(Graph);
			const auto Create = [Graph](EReferenceVerb Verb, const FString& Body)
			{
				return UBlueprintEditorLibrary::CreateNodeFromReference(Graph, MakeReference(Verb, Body), FVector2D::ZeroVector);
			};
			UK2Node_GetClassDefaults* Defaults = Cast<UK2Node_GetClassDefaults>(Create(EReferenceVerb::Defaults, AActor::StaticClass()->GetName()));
			if (TestNotNull(TEXT("a class defaults node"), Defaults))
			{
				check(Defaults);
				TestNotNull(TEXT("has its class pin"), Defaults->FindClassPin());
				TestTrue(TEXT("holds the class it was made for"), Defaults->GetInputClass() == AActor::StaticClass());
				const FArrayProperty* OptionalPins = CastField<FArrayProperty>(Defaults->GetClass()->FindPropertyByName(UK2Node_GetClassDefaults::GetShowPinForPropertiesPropertyName()));
				TestNotNull(TEXT("and its optional pin records"), OptionalPins);
			}
			UK2Node_Select* Select = Cast<UK2Node_Select>(Create(EReferenceVerb::Select, FindSelectIndexWord(UEdGraphSchema_K2::PC_Boolean)->Word));
			if (TestNotNull(TEXT("a select node"), Select))
			{
				check(Select);
				TestTrue(TEXT("has its index pin"), Select->GetIndexPinUnchecked() != nullptr && Select->GetIndexPinUnchecked() == Select->GetIndexPin());
			}
			UEdGraphNode* Component = UBlueprintEditorLibrary::AddComponentNode(Graph, UStaticMeshComponent::StaticClass(), FVector2D::ZeroVector);
			if (TestNotNull(TEXT("an add-component node"), Component))
			{
				check(Component);
				const UK2Node_AddComponent* AddComponent = Cast<UK2Node_AddComponent>(Component);
				if (TestNotNull(TEXT("of the engine class"), AddComponent))
				{
					check(AddComponent);
					const UEdGraphPin* TemplateName = AddComponent->GetTemplateNamePin();
					if (TestNotNull(TEXT("has its template name pin"), TemplateName))
					{
						check(TemplateName);
						TestEqual(TEXT("whose default is the anchor"), TemplateName->DefaultValue, UBlueprintEditorLibrary::GetNodeAnchorName(Component));
					}
				}
			}
			for (const FBuiltInNodeKind& Kind : BuiltInNodeKinds())
			{
				const UClass* NodeClass = Kind.NodeClass();
				// UMGEditor's widget animation event is found by path, so it has no class while that module is not loaded.
				if (!NodeClass && Kind.NodeClass == &UE::BlueprintReferences::Private::WidgetAnimationEventClass)
				{
					continue;
				}
				if (TestNotNull(TEXT("a built-in kind names a class"), NodeClass))
				{
					check(NodeClass);
					TestTrue(FString::Printf(TEXT("%s is a graph node class"), *NodeClass->GetName()), NodeClass->IsChildOf<UEdGraphNode>());
					TestTrue(FString::Printf(TEXT("%s is listed once"), *NodeClass->GetName()), FindBuiltInNodeKind(NodeClass) == &Kind);
				}
			}
			TestTrue(TEXT("the macro library lives at the engine's path"),
				LoadObject<UBlueprint>(nullptr, UE::BlueprintGraph::StandardMacrosLibraryPath, nullptr, LOAD_NoWarn | LOAD_Quiet) != nullptr);
			TestTrue(TEXT("every dispatcher node class is a member delegate class"),
				IsMemberDelegateNodeClass(*UK2Node_CallDelegate::StaticClass()) && IsMemberDelegateNodeClass(*UK2Node_AddDelegate::StaticClass())
				&& IsMemberDelegateNodeClass(*UK2Node_AssignDelegate::StaticClass()) && IsMemberDelegateNodeClass(*UK2Node_RemoveDelegate::StaticClass())
				&& IsMemberDelegateNodeClass(*UK2Node_ClearDelegate::StaticClass()));
		});

		It(TEXT("creates the getter class the engine's own palette offers for each kind of subsystem"), [this]()
		{
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefSubsystems")));
			check(Graph);
			// The palette's own registrations: the getter class each registry entry is keyed under, with the subsystem its template node returns.
			TMultiMap<const UClass*, const UClass*> OfferedBy;
			for (auto It(FBlueprintActionDatabase::Get().GetAllActions().CreateConstIterator()); It; ++It)
			{
				const UClass* Getter = Cast<UClass>(It->Key.ResolveObjectPtr());
				if (!Getter || !Getter->IsChildOf<UK2Node_GetSubsystem>())
				{
					continue;
				}
				for (const UBlueprintNodeSpawner* Spawner : It->Value)
				{
					// A template node of the palette's own spawner has no pins yet, so the spawner's customization is applied to a node of its own.
					UK2Node_GetSubsystem* Probe = Spawner ? NewObject<UK2Node_GetSubsystem>(Graph, const_cast<UClass*>(Getter)) : nullptr;
					if (!Probe)
					{
						continue;
					}
					Spawner->CustomizeNodeDelegate.ExecuteIfBound(Probe, /*bIsTemplateNode*/ false);
					Probe->AllocateDefaultPins();
					const UEdGraphPin* Result = Probe->FindPin(UEdGraphSchema_K2::PN_ReturnValue) ? Probe->GetResultPin() : nullptr;
					if (const UClass* Subsystem = Result ? Cast<UClass>(Result->PinType.PinSubCategoryObject.Get()) : nullptr)
					{
						OfferedBy.AddUnique(Subsystem, Getter);
					}
				}
			}

			// Each getter class the palette registers is checked with the first few concrete engine subsystems it offers.
			TMap<const UClass*, TArray<const UClass*>> SubsystemsByGetter;
			for (const TPair<const UClass*, const UClass*>& Offer : OfferedBy)
			{
				const UClass* Subsystem = Offer.Key;
				if (Subsystem->IsNative() && !Subsystem->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists) && IsEngineModuleClass(Subsystem))
				{
					SubsystemsByGetter.FindOrAdd(Offer.Value).Add(Subsystem);
				}
			}
			TestTrue(TEXT("the palette offers getters"), SubsystemsByGetter.Num() > 0);
			for (TPair<const UClass*, TArray<const UClass*>>& Entry : SubsystemsByGetter)
			{
				Entry.Value.Sort([](const UClass& A, const UClass& B) { return A.GetName() < B.GetName(); });
				for (int32 Index = 0; Index < FMath::Min(3, Entry.Value.Num()); ++Index)
				{
					const UClass* Subsystem = Entry.Value[Index];
					const bool bFromPlayerController = Entry.Key->IsChildOf<UK2Node_GetSubsystemFromPC>();
					const FString Reference = MakeReference(bFromPlayerController ? EReferenceVerb::PcSubsystem : EReferenceVerb::Subsystem, GetTypeReference(*Subsystem));
					UEdGraphNode* Node = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, Reference, FVector2D::ZeroVector);
					if (TestNotNull(FString::Printf(TEXT("creates %s"), *Reference), Node))
					{
						check(Node);
						TestTrue(FString::Printf(TEXT("%s creates the %s the palette offers"), *Reference, *Entry.Key->GetName()), Node->GetClass() == Entry.Key);
						TestEqual(FString::Printf(TEXT("%s reads back"), *Reference), UBlueprintEditorLibrary::GetNodeReference(Node), Reference);
					}
				}
			}
		});

		It(TEXT("takes every concrete engine subsystem a getter accepts, and refuses the rest naming the bases the getters take"), [this]()
		{
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(NewBlueprint(TEXT("BP_RefSubsystemSweep")));
			check(Graph);
			TArray<UClass*> Getters = { UK2Node_GetSubsystem::StaticClass() };
			GetDerivedClasses(UK2Node_GetSubsystem::StaticClass(), Getters);
			Getters.RemoveAll([](const UClass* Getter) { return Getter->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists) || Getter->IsChildOf<UK2Node_GetSubsystemFromPC>(); });
			const auto Accepted = [&Getters](const UClass* Subsystem)
			{
				return Getters.ContainsByPredicate([Subsystem](const UClass* Getter) { return Cast<UK2Node_GetSubsystem>(Getter->GetDefaultObject())->CanGetSubsystem(Subsystem); });
			};
			TArray<FString> Bases;
			for (TObjectIterator<UClass> It; It; ++It)
			{
				if (It->IsChildOf<USubsystem>() && Accepted(*It) && !Accepted(It->GetSuperClass()))
				{
					Bases.Add(It->GetName());
				}
			}
			TestTrue(TEXT("the getters take some base"), Bases.Num() > 0);

			int32 GetterCount = 0;
			for (TObjectIterator<UClass> It; It; ++It)
			{
				const UClass* Subsystem = *It;
				if (!Subsystem->IsChildOf<USubsystem>() || !Subsystem->IsNative() || Subsystem->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists) || !IsEngineModuleClass(Subsystem))
				{
					continue;
				}
				const FString Reference = UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Subsystem, UE::BlueprintReferences::GetTypeReference(*Subsystem));
				FString Error;
				UEdGraphNode* Node = UE::BlueprintReferences::CreateNodeFromReference(*Graph, Reference, FVector2D::ZeroVector, Error);
				if (Accepted(Subsystem))
				{
					const UK2Node_GetSubsystem* Getter = Cast<UK2Node_GetSubsystem>(Node);
					if (TestNotNull(FString::Printf(TEXT("%s creates (%s)"), *Reference, *Error), Getter))
					{
						check(Getter);
						TestTrue(FString::Printf(TEXT("%s makes a getter that takes it"), *Reference), Getter->CanGetSubsystem(Subsystem));
						++GetterCount;
					}
				}
				else if (TestNull(FString::Printf(TEXT("%s is refused: no getter takes it"), *Reference), Node))
				{
					for (const FString& Base : Bases)
					{
						TestTrue(FString::Printf(TEXT("the refusal of %s names %s"), *Reference, *Base), Error.Contains(Base));
					}
				}
			}
			AddInfo(FString::Printf(TEXT("%d engine subsystems took a getter"), GetterCount));
			TestTrue(TEXT("the sweep created getters"), GetterCount > 0);

			FString Error;
			TestNull(TEXT("a subsystem base no getter takes is refused"), UE::BlueprintReferences::CreateNodeFromReference(*Graph,
				UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Subsystem, USubsystem::StaticClass()->GetName()), FVector2D::ZeroVector, Error));
			for (const FString& Base : Bases)
			{
				TestTrue(FString::Printf(TEXT("and the message names %s"), *Base), Error.Contains(Base));
			}
		});
	});

	Describe(TEXT("Completeness"), [this]()
	{
		using namespace UE::BlueprintReferences;
		using namespace UE::BlueprintReferences::Private;

		struct FAllowed
		{
			const UClass* NodeClass;
			const TCHAR* Reason;
		};

		It(TEXT("gives every entry node class of the engine an identity, a built-in reading or a reason it has none"), [this]()
		{
			// Entry nodes the library does not name, each with why. A class missing here and from the node kinds fails below.
			const FAllowed Allowed[] = {
				{ UK2Node_ActorBoundEvent::StaticClass(), TEXT("level-script events belong to a level, which no Blueprint reference reaches") },
				{ UK2Node_GeneratedBoundEvent::StaticClass(), TEXT("bound to a generated delegate that has no member to name") },
				{ UK2Node_InputKeyEvent::StaticClass(), TEXT("a compiler intermediate its input node expands into") },
				{ UK2Node_InputActionEvent::StaticClass(), TEXT("a compiler intermediate its input node expands into") },
				{ UK2Node_InputTouchEvent::StaticClass(), TEXT("a compiler intermediate its input node expands into") },
			};
			// Node classes of modules this one does not link are matched by name.
			const TCHAR* const AllowedByName[][2] = {
				{ TEXT("K2Node_EnhancedInputActionEvent"), TEXT("a compiler intermediate its input node expands into") },
				{ TEXT("K2Node_InputDebugKey"), TEXT("private to the module that defines it, which names no reference for it") },
				{ TEXT("K2Node_InputDebugKeyEvent"), TEXT("a compiler intermediate its input node expands into") },
				{ TEXT("AnimGraphNode_LinkedAnimGraph"), TEXT("an animation graph node that implements the interface for the override menu; animation graphs hold no event or function entry to reference") },
				{ TEXT("AnimGraphNode_LinkedAnimLayer"), TEXT("an animation graph node that implements the interface for the override menu; animation graphs hold no event or function entry to reference") },
				{ TEXT("K2Node_GameplayCueEvent"), TEXT("a handler event that reads back through its registered handler spawner as Signature|<function>|<cue name>") },
			};

			// One template node per class from the palette's own registrations, to see which classes begin execution without receiving it.
			TMap<const UClass*, const UK2Node*> Templates;
			for (auto It(FBlueprintActionDatabase::Get().GetAllActions().CreateConstIterator()); It; ++It)
			{
				for (const UBlueprintNodeSpawner* Spawner : It->Value)
				{
					const UClass* NodeClass = Spawner ? Spawner->NodeClass.Get() : nullptr;
					if (NodeClass && !Templates.Contains(NodeClass) && !NodeClass->IsChildOf<UK2Node_CallFunction>())
					{
						Templates.Add(NodeClass, Cast<UK2Node>(Spawner->GetTemplateNode()));
					}
				}
			}
			const auto HasExecOutputOnly = [&Templates](const UClass* NodeClass)
			{
				const UK2Node* const* Template = Templates.Find(NodeClass);
				if (!Template || !*Template)
				{
					return false;
				}
				bool bOutput = false;
				bool bInput = false;
				for (const UEdGraphPin* Pin : (*Template)->Pins)
				{
					if (Pin && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec)
					{
						(Pin->Direction == EGPD_Output ? bOutput : bInput) = true;
					}
				}
				return bOutput && !bInput;
			};

			int32 Heads = 0;
			int32 Unenforced = 0;
			TSet<const UClass*> Enforced;
			TSet<const UClass*> NeededAllowances;
			for (TObjectIterator<UClass> It; It; ++It)
			{
				const UClass* NodeClass = *It;
				if (!NodeClass->IsChildOf<UK2Node>() || !NodeClass->IsNative() || NodeClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
				{
					continue;
				}
				const bool bHead = NodeClass->ImplementsInterface(UK2Node_EventNodeInterface::StaticClass())
					|| NodeClass->IsChildOf<UK2Node_Event>() || NodeClass->IsChildOf<UK2Node_FunctionEntry>() || HasExecOutputOnly(NodeClass);
				if (!bHead)
				{
					continue;
				}
				++Heads;
				const FString Name = NodeClass->GetName();
				TestTrue(FString::Printf(TEXT("%s never reaches the generic token path"), *Name), NodeTokenForClass(*NodeClass) == nullptr);
				TestFalse(FString::Printf(TEXT("%s is an entry node, so it names itself as an entry, not through the node identity interface"), *Name),
					NodeClass->ImplementsInterface(UK2Node_ReferenceIdentityInterface::StaticClass()));
				if (!IsEngineModuleClass(NodeClass))
				{
					++Unenforced;
					continue;
				}
				const FBuiltInNodeKind* Kind = FindBuiltInNodeKind(NodeClass);
				const bool bBuiltIn = Kind && Kind->Role != EBuiltInRole::Plain;
				const bool bNamesItself = !FamilyOf(NodeClass).IsEmpty();
				const bool bAllowed = Algo::FindByPredicate(Allowed, [NodeClass](const FAllowed& Row) { return Row.NodeClass == NodeClass; }) != nullptr
					|| Algo::FindByPredicate(AllowedByName, [&Name](const TCHAR* const (&Row)[2]) { return Name == Row[0]; }) != nullptr;
				Enforced.Add(NodeClass);
				if (bAllowed && !bBuiltIn && !bNamesItself)
				{
					NeededAllowances.Add(NodeClass);
				}
				TestTrue(FString::Printf(TEXT("%s is an entry node with no reference identity: override GetReferenceFamily/GetReferenceIdentity/InitializeFromReferenceIdentity on it, or allowlist it here with a reason"), *Name),
					bBuiltIn || bNamesItself || bAllowed);
			}
			// A sweep that classified every class as outside the engine would enforce nothing and still pass.
			for (const UClass* Known : { UK2Node_InputKey::StaticClass(), UK2Node_InputAction::StaticClass(), UK2Node_Event::StaticClass(), UK2Node_InputAxisEvent::StaticClass() })
			{
				TestTrue(FString::Printf(TEXT("%s is an engine entry node the sweep enforces"), *Known->GetName()), Enforced.Contains(Known));
			}
			// An allowlist row for a loaded engine class that has since gained an identity or a built-in reading is stale.
			const auto CheckRow = [this, &NeededAllowances](const UClass* RowClass, const FString& RowName)
			{
				if (RowClass && IsEngineModuleClass(RowClass))
				{
					TestTrue(FString::Printf(TEXT("%s is allowlisted but no longer needs it: remove the row"), *RowName), NeededAllowances.Contains(RowClass));
				}
			};
			for (const FAllowed& Row : Allowed)
			{
				CheckRow(Row.NodeClass, Row.NodeClass->GetName());
			}
			for (const TCHAR* const (&Row)[2] : AllowedByName)
			{
				CheckRow(FindFirstObject<UClass>(Row[0], EFindFirstObjectOptions::NativeFirst), Row[0]);
			}
			AddInfo(FString::Printf(TEXT("%d entry node classes, %d of them outside the engine and not enforced"), Heads, Unenforced));
			TestTrue(TEXT("the sweep found entry nodes"), Heads > 0);
			// Engine families only, as for the sweep above: a game module's clash is its own module's to fix.
			TArray<FEntryFamilyCandidate> EngineFamilies = DiscoverEntryFamilyCandidates();
			EngineFamilies.RemoveAll([](const FEntryFamilyCandidate& Candidate) { return !IsEngineModuleClass(Candidate.NodeClass); });
			TestTrue(TEXT("the engine declares families"), EngineFamilies.Num() > 0);
			TestEqual(TEXT("every engine family passes validation"), ValidateEntryFamilies(EngineFamilies).Num(), 0);
			for (const FEntryFamilyCandidate& Family : EngineFamilies)
			{
				const FEntryFamily* Valid = Family.Kind == EFamilyKind::Entry ? FindEntryFamilyForClass(Family.NodeClass) : FindNodeFamilyForClass(Family.NodeClass);
				TestTrue(FString::Printf(TEXT("%s is not excluded"), *Family.NodeClass->GetName()), Valid != nullptr);
				TestTrue(FString::Printf(TEXT("%s never reaches the generic token path"), *Family.NodeClass->GetName()), NodeTokenForClass(*Family.NodeClass) == nullptr);
			}
		});

		It(TEXT("gives every switch class a verb"), [this]()
		{
			for (TObjectIterator<UClass> It; It; ++It)
			{
				const UClass* NodeClass = *It;
				if (!NodeClass->IsChildOf<UK2Node_Switch>() || !NodeClass->IsNative() || NodeClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)
					|| !IsEngineModuleClass(NodeClass))
				{
					continue;
				}
				TestTrue(FString::Printf(TEXT("%s is a switch class with no verb row: add it to the node kinds"), *NodeClass->GetName()), VerbForNodeClass(*NodeClass) == EReferenceVerb::Switch);
			}
		});
	});

	Describe(TEXT("Anchors"), [this]()
	{
		It(TEXT("AddTimeline creates a named timeline in an event graph and refuses elsewhere"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefTimeline"));
			UEdGraphNode* Node = UBlueprintEditorLibrary::AddTimeline(UBlueprintEditorLibrary::FindEventGraph(Blueprint), TEXT("Fade"), FVector2D::ZeroVector);
			if (TestNotNull(TEXT("created"), Node))
			{
				check(Node);
				TestEqual(TEXT("type"), UBlueprintEditorLibrary::GetNodeReference(Node), TokenOf(UK2Node_Timeline::StaticClass()));
				TestEqual(TEXT("anchor"), UBlueprintEditorLibrary::GetNodeAnchorName(Node), FString(TEXT("Fade")));
				// The editor's timeline action sets the name only; the template's guid reaches the node when it is copied, which has to find the template.
				UK2Node_Timeline* TimelineNode = Cast<UK2Node_Timeline>(Node);
				const UTimelineTemplate* Template = Blueprint->FindTimelineTemplateByVariableName(TEXT("Fade"));
				if (TestNotNull(TEXT("a timeline node"), TimelineNode) && TestNotNull(TEXT("with a template"), Template))
				{
					check(TimelineNode && Template);
					TimelineNode->PrepareForCopying();
					TestTrue(TEXT("the template has a guid"), Template->TimelineGuid.IsValid());
					TestEqual(TEXT("which the node picks up for copying"), TimelineNode->TimelineGuid, Template->TimelineGuid);
				}
			}
			AddExpectedMessage(TEXT("AddTimeline"), EAutomationExpectedMessageFlags::Contains, 0);
			UEdGraph* Function = UBlueprintEditorLibrary::AddFunctionGraph(Blueprint, TEXT("NoTimelinesHere"));
			TestNull(TEXT("function graph refused"), UBlueprintEditorLibrary::AddTimeline(Function, TEXT("Nope"), FVector2D::ZeroVector));
			TestNull(TEXT("taken name refused"), UBlueprintEditorLibrary::AddTimeline(UBlueprintEditorLibrary::FindEventGraph(Blueprint), TEXT("Fade"), FVector2D::ZeroVector));

			FString Error;
			UE::BlueprintReferences::AddTimeline(*Function, TEXT("Nope"), FVector2D::ZeroVector, Error);
			TestTrue(TEXT("function graph message names the event graph"), Error.Contains(TEXT("event graph")));
			UE::BlueprintReferences::AddTimeline(*UBlueprintEditorLibrary::FindEventGraph(Blueprint), TEXT("Fade"), FVector2D::ZeroVector, Error);
			TestTrue(TEXT("taken name message lists the timelines"), Error.Contains(TEXT("Fade")));
			// The fixture outlives this test, and until it is compiled its skeleton offers the timeline's stub functions as callable.
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
		});

		It(TEXT("AddTimeline refuses a Blueprint without a generated class"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefTimelineNoClass"));
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			const TSubclassOf<UObject> GeneratedClass = Blueprint->GeneratedClass;
			Blueprint->GeneratedClass = nullptr;
			AddExpectedMessage(TEXT("has no generated class to hold the timeline"), EAutomationExpectedMessageFlags::Contains, 1);
			const UEdGraphNode* Node = UBlueprintEditorLibrary::AddTimeline(EventGraph, TEXT("Fade"), FVector2D::ZeroVector);
			FString Error;
			UE::BlueprintReferences::AddTimeline(*EventGraph, TEXT("Fade"), FVector2D::ZeroVector, Error);
			const bool bAdded = Blueprint->FindTimelineTemplateByVariableName(TEXT("Fade")) != nullptr;
			Blueprint->GeneratedClass = GeneratedClass;
			TestNull(TEXT("the library refuses"), Node);
			TestTrue(FString::Printf(TEXT("the refusal names the missing class and the compile step: %s"), *Error),
				Error.Contains(TEXT("no generated class")) && Error.Contains(TEXT("CompileBlueprint")));
			TestFalse(TEXT("no timeline is added"), bAdded);
		});

		It(TEXT("AddComponentNode creates a template whose name is the anchor"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefAddComponent"));
			UEdGraphNode* Node = UBlueprintEditorLibrary::AddComponentNode(UBlueprintEditorLibrary::FindEventGraph(Blueprint),
				UStaticMeshComponent::StaticClass(), FVector2D::ZeroVector);
			if (TestNotNull(TEXT("created"), Node))
			{
				check(Node);
				TestEqual(TEXT("type"), UBlueprintEditorLibrary::GetNodeReference(Node), TokenOf(UK2Node_AddComponent::StaticClass()));
				TestTrue(TEXT("template-named anchor"), UBlueprintEditorLibrary::GetNodeAnchorName(Node).StartsWith(TEXT("NODE_AddStaticMeshComponent")));
			}
		});
	});

	Describe(TEXT("NamedNodes"), [this]()
	{
		// The instanced-struct nodes are call nodes of their own class, each configured by its palette action for one internal function.
		It(TEXT("reads, creates and lists each instanced-struct node by the reference it names itself with"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefInstancedStruct"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			// Placing a node can refresh the registry, so the actions are gathered before any is invoked.
			TArray<TPair<UBlueprintNodeSpawner*, const UFunction*>> Actions;
			for (auto It(FBlueprintActionDatabase::Get().GetAllActions().CreateConstIterator()); It; ++It)
			{
				for (UBlueprintNodeSpawner* Spawner : It->Value)
				{
					const UK2Node_CallFunction* Template = Spawner && Spawner->NodeClass && Spawner->NodeClass != UK2Node_CallFunction::StaticClass()
						? Cast<UK2Node_CallFunction>(Spawner->GetTemplateNode()) : nullptr;
					const UFunction* Function = Template ? Template->GetTargetFunction() : nullptr;
					if (Function && Function->GetOwnerClass() == UBlueprintInstancedStructLibrary::StaticClass() && Spawner->GetClass() == UBlueprintNodeSpawner::StaticClass())
					{
						Actions.Emplace(Spawner, Function);
					}
				}
			}
			for (const TPair<UBlueprintNodeSpawner*, const UFunction*>& Action : Actions)
			{
				const UFunction* Function = Action.Value;
				UEdGraphNode* Placed = Action.Key->Invoke(Graph, IBlueprintNodeBinder::FBindingSet(), FVector2D::ZeroVector);
				if (!TestNotNull(FString::Printf(TEXT("the palette places %s"), *Function->GetName()), Placed))
				{
					continue;
				}
				check(Placed);
				const FString Reference = UE::BlueprintReferences::GetNodeReference(*Placed);
				if (!TestFalse(FString::Printf(TEXT("the %s node has a reference"), *Function->GetName()), Reference.IsEmpty()))
				{
					continue;
				}
				FString Error;
				UEdGraphNode* Rebuilt = UE::BlueprintReferences::CreateNodeFromReference(*Graph, Reference, FVector2D::ZeroVector, Error);
				if (TestNotNull(FString::Printf(TEXT("'%s' creates (%s)"), *Reference, *Error), Rebuilt))
				{
					check(Rebuilt);
					TestEqual(FString::Printf(TEXT("'%s' creates the same node class"), *Reference), Rebuilt->GetClass(), Placed->GetClass());
					const UK2Node_CallFunction* RebuiltCall = Cast<UK2Node_CallFunction>(Rebuilt);
					TestTrue(FString::Printf(TEXT("'%s' calls the same function"), *Reference), RebuiltCall && RebuiltCall->GetTargetFunction() == Function);
					TestEqual(FString::Printf(TEXT("'%s' reads back unchanged"), *Reference), UE::BlueprintReferences::GetNodeReference(*Rebuilt), Reference);
				}
				TestTrue(FString::Printf(TEXT("'%s' is listed"), *Reference), !UE::BlueprintReferences::GetPaletteEntriesForReference(*Graph, Reference).IsEmpty());
			}
			TestEqual(TEXT("the palette has the three instanced-struct actions"), Actions.Num(), 3);
		});

		// Every loaded node class that names itself, whichever module declares it.
		It(TEXT("reads, creates and lists every palette action of a node kind that names itself"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefNamedNodes"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			TArray<UBlueprintNodeSpawner*> Actions;
			for (auto It(FBlueprintActionDatabase::Get().GetAllActions().CreateConstIterator()); It; ++It)
			{
				for (UBlueprintNodeSpawner* Spawner : It->Value)
				{
					// A node kind that belongs to another kind of graph, such as an animation node, is not placed in this one.
					if (Spawner && Spawner->NodeClass && UE::BlueprintReferences::Private::FindNodeFamilyForClass(Spawner->NodeClass)
						&& Spawner->NodeClass->GetDefaultObject<UEdGraphNode>()->IsCompatibleWithGraph(Graph))
					{
						Actions.Add(Spawner);
					}
				}
			}
			TestTrue(TEXT("the palette places named node kinds"), !Actions.IsEmpty());
			for (UBlueprintNodeSpawner* Spawner : Actions)
			{
				const FString ClassName = Spawner->NodeClass->GetName();
				UEdGraphNode* Placed = Spawner->Invoke(Graph, IBlueprintNodeBinder::FBindingSet(), FVector2D::ZeroVector);
				if (!Placed)
				{
					continue;
				}
				const FString Reference = UE::BlueprintReferences::GetNodeReference(*Placed);
				if (!TestFalse(FString::Printf(TEXT("a placed %s has a reference"), *ClassName), Reference.IsEmpty()))
				{
					continue;
				}
				FString Error;
				UEdGraphNode* Rebuilt = UE::BlueprintReferences::CreateNodeFromReference(*Graph, Reference, FVector2D::ZeroVector, Error);
				if (TestNotNull(FString::Printf(TEXT("'%s' creates (%s)"), *Reference, *Error), Rebuilt))
				{
					check(Rebuilt);
					TestTrue(FString::Printf(TEXT("'%s' creates a %s"), *Reference, *ClassName), Rebuilt->GetClass() == Placed->GetClass());
					TestEqual(FString::Printf(TEXT("'%s' reads back unchanged"), *Reference), UE::BlueprintReferences::GetNodeReference(*Rebuilt), Reference);
				}
				TestTrue(FString::Printf(TEXT("'%s' is listed"), *Reference), !UE::BlueprintReferences::GetPaletteEntriesForReference(*Graph, Reference).IsEmpty());
				FBlueprintEditorUtils::RemoveNode(Blueprint, Placed, /*bDontRecompile*/ true);
				if (Rebuilt)
				{
					FBlueprintEditorUtils::RemoveNode(Blueprint, Rebuilt, /*bDontRecompile*/ true);
				}
			}
		});

		// The animation nodes name themselves, and a graph that is not an Animation Blueprint's refuses them.
		It(TEXT("names and creates an animation node reference and refuses an animation getter in a plain Blueprint"), [this]()
		{
			UAnimBlueprint* AnimBlueprint = Cast<UAnimBlueprint>(FKismetEditorUtilities::CreateBlueprint(UAnimInstance::StaticClass(), GetTransientPackage(),
				MakeUniqueObjectName(GetTransientPackage(), UAnimBlueprint::StaticClass(), FName(TEXT("BP_RefAnimNodes"))),
				BPTYPE_Normal, UAnimBlueprint::StaticClass(), UAnimBlueprintGeneratedClass::StaticClass(), NAME_None));
			if (!TestNotNull(TEXT("the Animation Blueprint"), AnimBlueprint))
			{
				return;
			}
			ON_SCOPE_EXIT { AnimBlueprint->ClearFlags(RF_Standalone); };
			// A template Animation Blueprint needs no skeleton.
			AnimBlueprint->bIsTemplate = true;
			AnimBlueprint->TargetSkeleton = nullptr;
			UEdGraph* AnimEventGraph = UBlueprintEditorLibrary::FindEventGraph(AnimBlueprint);
			if (!TestNotNull(TEXT("its event graph"), AnimEventGraph))
			{
				return;
			}
			FString Error;
			UEdGraphNode* Reference = UE::BlueprintReferences::CreateNodeFromReference(*AnimEventGraph, TEXT("AnimNodeReference|RootOffset"), FVector2D::ZeroVector, Error);
			if (TestNotNull(FString::Printf(TEXT("a node reference is made (%s)"), *Error), Reference))
			{
				TestTrue(TEXT("and is one"), Cast<UK2Node_AnimNodeReference>(Reference) != nullptr);
				TestEqual(TEXT("it reads back"), UE::BlueprintReferences::GetNodeReference(*Reference), FString(TEXT("AnimNodeReference|RootOffset")));
			}

			UBlueprint* Plain = NewBlueprint(TEXT("BP_RefAnimGetterPlain"));
			UEdGraph* PlainGraph = UBlueprintEditorLibrary::FindEventGraph(Plain);
			const int32 NodesBefore = PlainGraph ? PlainGraph->Nodes.Num() : 0;
			Error.Reset();
			TestNull(TEXT("an animation getter is refused in a plain Blueprint"),
				PlainGraph ? UE::BlueprintReferences::CreateNodeFromReference(*PlainGraph, TEXT("AnimGetter|GetInstanceMachineWeight@Machine"), FVector2D::ZeroVector, Error) : nullptr);
			TestFalse(TEXT("with a reason"), Error.IsEmpty());
			TestEqual(TEXT("and the graph keeps its nodes"), PlainGraph ? PlainGraph->Nodes.Num() : 0, NodesBefore);
		});

		// A getter outside an asset skips the set-up check.
		It(TEXT("still filters out an animation getter that is not set up in a graph of a Blueprint"), [this]()
		{
			UAnimBlueprint* AnimBlueprint = Cast<UAnimBlueprint>(FKismetEditorUtilities::CreateBlueprint(UAnimInstance::StaticClass(), GetTransientPackage(),
				MakeUniqueObjectName(GetTransientPackage(), UAnimBlueprint::StaticClass(), FName(TEXT("BP_RefAnimGetterFilter"))),
				BPTYPE_Normal, UAnimBlueprint::StaticClass(), UAnimBlueprintGeneratedClass::StaticClass(), NAME_None));
			if (!TestNotNull(TEXT("the Animation Blueprint"), AnimBlueprint))
			{
				return;
			}
			ON_SCOPE_EXIT { AnimBlueprint->ClearFlags(RF_Standalone); };
			AnimBlueprint->bIsTemplate = true;
			AnimBlueprint->TargetSkeleton = nullptr;
			UEdGraph* AnimEventGraph = UBlueprintEditorLibrary::FindEventGraph(AnimBlueprint);
			if (!TestNotNull(TEXT("its event graph"), AnimEventGraph))
			{
				return;
			}
			UK2Node_AnimGetter* Getter = NewObject<UK2Node_AnimGetter>(AnimEventGraph);
			FBlueprintActionFilter Filter;
			Filter.Context.Graphs.Add(AnimEventGraph);
			Filter.Context.Blueprints.Add(AnimBlueprint);
			TestTrue(TEXT("a getter in a real graph that is not set up is filtered out"), Getter->IsActionFilteredOut(Filter));
		});

		// A class default or a template node is not set up, so the schema of the graph decides.
		It(TEXT("allows an animation getter that is not set up and not in an asset in an animation graph"), [this]()
		{
			UAnimBlueprint* AnimBlueprint = Cast<UAnimBlueprint>(FKismetEditorUtilities::CreateBlueprint(UAnimInstance::StaticClass(), GetTransientPackage(),
				MakeUniqueObjectName(GetTransientPackage(), UAnimBlueprint::StaticClass(), FName(TEXT("BP_RefAnimGetterAllowed"))),
				BPTYPE_Normal, UAnimBlueprint::StaticClass(), UAnimBlueprintGeneratedClass::StaticClass(), NAME_None));
			if (!TestNotNull(TEXT("the Animation Blueprint"), AnimBlueprint))
			{
				return;
			}
			ON_SCOPE_EXIT { AnimBlueprint->ClearFlags(RF_Standalone); };
			AnimBlueprint->bIsTemplate = true;
			AnimBlueprint->TargetSkeleton = nullptr;
			UEdGraph* AnimGraph = nullptr;
			for (UEdGraph* Graph : AnimBlueprint->FunctionGraphs)
			{
				if (Graph && Cast<UAnimationGraphSchema>(Graph->GetSchema()))
				{
					AnimGraph = Graph;
					break;
				}
			}
			UEdGraph* EventGraph = UBlueprintEditorLibrary::FindEventGraph(AnimBlueprint);
			if (!TestNotNull(TEXT("its animation graph"), AnimGraph) || !TestNotNull(TEXT("its event graph"), EventGraph))
			{
				return;
			}
			check(AnimGraph && EventGraph);

			auto IsFilteredOut = [AnimBlueprint](UK2Node_AnimGetter& Getter, UEdGraph& Graph)
			{
				FBlueprintActionFilter Filter;
				Filter.Context.Graphs.Add(&Graph);
				Filter.Context.Blueprints.Add(AnimBlueprint);
				return Getter.IsActionFilteredOut(Filter);
			};

			UK2Node_AnimGetter* Loose = NewObject<UK2Node_AnimGetter>(GetTransientPackage());
			TestFalse(TEXT("a getter with no Blueprint is allowed in an animation graph"), IsFilteredOut(*Loose, *AnimGraph));
			TestTrue(TEXT("and is refused in an event graph"), IsFilteredOut(*Loose, *EventGraph));

			// A full template node cache nests its template graph in the real Blueprint.
			UEdGraph* TemplateGraph = NewObject<UEdGraph>(AnimBlueprint, NAME_None, RF_Transient);
			TemplateGraph->Schema = UAnimationGraphSchema::StaticClass();
			UK2Node_AnimGetter* Template = NewObject<UK2Node_AnimGetter>(TemplateGraph);
			TestFalse(TEXT("a getter in a transient template graph of a real Blueprint is allowed in an animation graph"), IsFilteredOut(*Template, *AnimGraph));
		});

		// An agent that writes a bad line reads the error, so it names the format and echoes the input.
		It(TEXT("writes one format error for every animation node"), [this]()
		{
			struct FFormatCase
			{
				const TCHAR* ClassPath;
				const TCHAR* Word;
				const TCHAR* Value;
				const TCHAR* Expected;
			};
			const FFormatCase Cases[] =
			{
				{ TEXT("/Script/AnimGraph.K2Node_AnimNodeReference"), TEXT("AnimNodeReference"), TEXT("None"), TEXT("Expected \"AnimNodeReference|<Tag>\"") },
				{ TEXT("/Script/AnimGraph.K2Node_AnimGetter"), TEXT("AnimGetter"), TEXT("@Machine"), TEXT("Expected \"AnimGetter|<Function>[@<Target>]\"") },
				{ TEXT("/Script/AnimGraph.K2Node_TransitionRuleGetter"), TEXT("TransitionGetter"), TEXT("NoSuchGetter"), TEXT("one of CurrentTime, ") },
				{ TEXT("/Script/PropertyAccessNode.K2Node_PropertyAccess"), TEXT("PropertyAccess"), TEXT("Owner..Velocity"), TEXT("Expected \"PropertyAccess|<Name>.<Name>[@<Context>]\"") }
			};
			for (const FFormatCase& Case : Cases)
			{
				UClass* Class = FindObject<UClass>(nullptr, Case.ClassPath);
				if (!TestNotNull(FString::Printf(TEXT("the class %s"), Case.ClassPath), Class))
				{
					continue;
				}
				const IK2Node_ReferenceIdentityInterface* Interface = Cast<IK2Node_ReferenceIdentityInterface>(Class->GetDefaultObject());
				if (!TestNotNull(FString::Printf(TEXT("%s names itself"), Case.Word), Interface))
				{
					continue;
				}
				FString Error;
				TestTrue(FString::Printf(TEXT("%s refuses a bad value"), Case.Word), Interface->ResolveReferenceValue(Case.Value, nullptr, Error).IsEmpty());
				TestTrue(FString::Printf(TEXT("%s names the format error (%s)"), Case.Word, *Error), Error.StartsWith(FString::Printf(TEXT("Invalid %s format."), Case.Word), ESearchCase::CaseSensitive));
				TestTrue(FString::Printf(TEXT("%s shows the expected form (%s)"), Case.Word, *Error), Error.Contains(Case.Expected, ESearchCase::CaseSensitive));
				TestTrue(FString::Printf(TEXT("%s echoes the input (%s)"), Case.Word, *Error), Error.Contains(FString::Printf(TEXT("found \"%s|%s\""), Case.Word, Case.Value), ESearchCase::CaseSensitive));
			}
		});
	});

	Describe(TEXT("PublicNaming"), [this]()
	{
		using namespace UE::BlueprintReferences;

		It(TEXT("parses and makes every verb's reference and spells its word"), [this]()
		{
			const FString Body = MemberOfClass(AActor::StaticClass(), TEXT("K2_DestroyActor"));
			for (const FVerbWord& Row : VerbWords())
			{
				EReferenceVerb Verb = EReferenceVerb::None;
				FString ParsedBody, Error;
				TestTrue(FString::Printf(TEXT("parses %s"), Row.Word), ParseReference(MakeReference(Row.Verb, Body), Verb, ParsedBody, Error));
				TestTrue(FString::Printf(TEXT("%s keeps its verb"), Row.Word), Verb == Row.Verb);
				TestEqual(FString::Printf(TEXT("%s keeps its body"), Row.Word), ParsedBody, Body);
				TestEqual(FString::Printf(TEXT("%s has one word"), Row.Word), FString(VerbWord(Row.Verb)), FString(Row.Word));
			}
			TestEqual(TEXT("set is spelled set"), FString(VerbWord(EReferenceVerb::Set)), FString(TEXT("set")));
			TestEqual(TEXT("a plain reference is its body"), MakeReference(EReferenceVerb::None, Body), Body);
		});

		It(TEXT("spells types and resolves them back"), [this]()
		{
			TestEqual(TEXT("a native class spells its name"), GetTypeReference(*AActor::StaticClass()), AActor::StaticClass()->GetName());

			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefTypeReference"));
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			UClass* Generated = Blueprint->GeneratedClass;
			if (!TestNotNull(TEXT("generated class"), Generated))
			{
				return;
			}
			const FString AssetSpelling = GetTypeReference(*Generated);
			TestEqual(TEXT("a Blueprint class spells its asset path"), AssetSpelling, Blueprint->GetOutermost()->GetName());

			FString Error;
			TestTrue(TEXT("a native class resolves"), ResolveTypeReference(GetTypeReference(*AActor::StaticClass()), *UClass::StaticClass(), Error) == AActor::StaticClass());
			TestTrue(TEXT("a Blueprint class resolves"), ResolveTypeReference(AssetSpelling, *UClass::StaticClass(), Error) == Generated);
			UEnum* Enum = StaticEnum<EEndPlayReason::Type>();
			TestTrue(TEXT("an enum resolves"), ResolveTypeReference(GetTypeReference(*Enum), *UEnum::StaticClass(), Error) == Enum);
			UScriptStruct* Struct = TBaseStructure<FVector>::Get();
			TestTrue(TEXT("a struct resolves"), ResolveTypeReference(GetTypeReference(*Struct), *UScriptStruct::StaticClass(), Error) == Struct);

			const FString Unknown = TEXT("NoSuchTypeAnywhere");
			Error.Reset();
			TestNull(TEXT("an unknown spelling is refused"), ResolveTypeReference(Unknown, *UClass::StaticClass(), Error));
			TestTrue(TEXT("and named"), Error.Contains(Unknown));
			Error.Reset();
			TestNull(TEXT("a kind that is not a type kind is refused"), ResolveTypeReference(GetTypeReference(*AActor::StaticClass()), *UObject::StaticClass(), Error));
			TestFalse(TEXT("with a message"), Error.IsEmpty());
		});

		It(TEXT("spells a member without a node as a node for it reads"), [this]()
		{
			UFunction* SetLocation = AActor::StaticClass()->FindFunctionByName(TEXT("K2_SetActorLocation"));
			const FProperty* Tags = AActor::StaticClass()->FindPropertyByName(TEXT("Tags"));
			if (!TestNotNull(TEXT("function"), SetLocation) || !TestNotNull(TEXT("property"), Tags))
			{
				return;
			}
			TestEqual(TEXT("a function with no context"), GetMemberReference(*SetLocation, nullptr), MemberOfClass(AActor::StaticClass(), TEXT("K2_SetActorLocation")));
			TestEqual(TEXT("a property with no context"), GetMemberReference(*Tags, nullptr), MemberOfClass(AActor::StaticClass(), TEXT("Tags")));

			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefMemberReference"));
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddMemberVariable(Blueprint, TEXT("Health"), IntType);
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
			TestEqual(TEXT("a function of the parent class is on self"), GetMemberReference(*SetLocation, Blueprint), SelfMember(TEXT("K2_SetActorLocation")));
			TestEqual(TEXT("a property of the parent class is on self"), GetMemberReference(*Tags, Blueprint), SelfMember(TEXT("Tags")));
			const FProperty* Health = FindFProperty<FProperty>(Blueprint->SkeletonGeneratedClass, TEXT("Health"));
			if (TestNotNull(TEXT("variable"), Health))
			{
				TestEqual(TEXT("a variable of the Blueprint is on self"), GetMemberReference(*Health, Blueprint), SelfMember(TEXT("Health")));
			}

			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			UEdGraphNode* Call = UBlueprintEditorLibrary::CreateNodeFromReference(Graph, GetMemberReference(*SetLocation, Blueprint), FVector2D::ZeroVector);
			if (TestNotNull(TEXT("the spelling creates a node"), Call))
			{
				TestEqual(TEXT("which reads as the same spelling"), UBlueprintEditorLibrary::GetNodeReference(Call), GetMemberReference(*SetLocation, Blueprint));
			}
		});

		It(TEXT("splits a member reference and resolves its owner"), [this]()
		{
			const FString Member = TEXT("K2_SetActorLocation");
			const FString PathOwner = AActor::StaticClass()->GetPathName();
			FString Owner, Parsed, Error;
			TestTrue(TEXT("splits a path owner"), SplitMemberReference(PathOwner + MemberSeparator + Member, Owner, Parsed, Error));
			TestEqual(TEXT("owner"), Owner, PathOwner);
			TestEqual(TEXT("member"), Parsed, Member);
			TestTrue(TEXT("splits a short owner"), SplitMemberReference(MemberOfClass(AActor::StaticClass(), *Member), Owner, Parsed, Error));
			TestEqual(TEXT("short owner"), Owner, AActor::StaticClass()->GetName());
			TestFalse(TEXT("refuses text with no member"), SplitMemberReference(AActor::StaticClass()->GetName(), Owner, Parsed, Error));
			TestFalse(TEXT("and says why"), Error.IsEmpty());

			Error.Reset();
			TestTrue(TEXT("a short owner resolves"), ResolveOwnerReference(AActor::StaticClass()->GetName(), Error) == AActor::StaticClass());
			TestTrue(TEXT("a path owner resolves"), ResolveOwnerReference(PathOwner, Error) == AActor::StaticClass());
			const FString Unknown = TEXT("NoSuchOwnerAnywhere");
			TestNull(TEXT("an unknown owner is refused"), ResolveOwnerReference(Unknown, Error));
			TestTrue(TEXT("and named"), Error.Contains(Unknown));
		});

		It(TEXT("tells the custom event names that would read as another entry"), [this]()
		{
			TestFalse(TEXT("a plain name"), IsAmbiguousCustomEventName(TEXT("Fire")));
			for (const TCHAR* Name : { TEXT("a.b"), TEXT("a|b"), TEXT("/a") })
			{
				TestTrue(FString::Printf(TEXT("%s holds a grammar mark"), Name), IsAmbiguousCustomEventName(Name));
			}
			for (const Private::FEntryFamily& Family : Private::EntryFamilies())
			{
				if (!Family.HasValue())
				{
					TestTrue(FString::Printf(TEXT("%s is a whole identity"), *Family.Prefix), IsAmbiguousCustomEventName(Family.Prefix));
					TestTrue(FString::Printf(TEXT("%s in another casing"), *Family.Prefix), IsAmbiguousCustomEventName(Family.Prefix.ToUpper()));
				}
			}
		});

		It(TEXT("spells the token a node class is created and read by"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefNodeToken"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			for (UClass* NodeClass : { UK2Node_Self::StaticClass(), UK2Node_MakeArray::StaticClass(), UK2Node_SpawnActorFromClass::StaticClass() })
			{
				const FString Token = GetNodeToken(*NodeClass);
				if (!TestFalse(FString::Printf(TEXT("%s has a token"), *NodeClass->GetName()), Token.IsEmpty()))
				{
					continue;
				}
				FString Error;
				UEdGraphNode* Node = CreateNodeFromReference(*Graph, Token, FVector2D::ZeroVector, Error);
				if (TestNotNull(FString::Printf(TEXT("%s creates a node (%s)"), *Token, *Error), Node))
				{
					TestTrue(FString::Printf(TEXT("%s creates its class"), *Token), Node->GetClass() == NodeClass);
					TestEqual(FString::Printf(TEXT("%s reads back as itself"), *Token), GetNodeReference(*Node), Token);
				}
			}
			TestTrue(TEXT("a class its spawner configures has no token"), GetNodeToken(*UK2Node_CallFunction::StaticClass()).IsEmpty());
		});

		It(TEXT("finishes a node a caller placed itself"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefFinishSpawn"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			const FString Query = TEXT("print");
			UBlueprintEditorLibrary::FindNodeReferences(Graph, Query);
			UBlueprintEditorLibrary::FindNodeReferences(Graph, Query);
			const int32 Warm = Private::PaletteCacheHitCount();
			UBlueprintEditorLibrary::FindNodeReferences(Graph, Query);
			TestEqual(TEXT("the palette is cached"), Private::PaletteCacheHitCount(), Warm + 1);

			UK2Node_CustomEvent* Node = NewObject<UK2Node_CustomEvent>(Graph);
			Node->CustomFunctionName = TEXT("PlacedByCaller");
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			Graph->AddNode(Node, false, false);
			Blueprint->Status = BS_UpToDate;
			Blueprint->GetOutermost()->SetDirtyFlag(false);

			FinishNodeSpawn(*Node);
			TestTrue(TEXT("the Blueprint is marked modified"), Blueprint->Status == BS_Dirty);
			TestTrue(TEXT("and its package is dirty"), Blueprint->GetOutermost()->IsDirty());
		});

		It(TEXT("creating a call does not rebuild the palette"), [this]()
		{
			UBlueprint* Blueprint = NewBlueprint(TEXT("BP_RefCreateKeepsPalette"));
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
			const FString Query = TEXT("print");
			UBlueprintEditorLibrary::FindNodeReferences(Graph, Query);
			UBlueprintEditorLibrary::FindNodeReferences(Graph, Query);
			TestNotNull(TEXT("a call"), UBlueprintEditorLibrary::CreateNodeFromReference(Graph, MemberOfClass(UKismetSystemLibrary::StaticClass(), TEXT("PrintString")), FVector2D::ZeroVector));
			const int32 Before = Private::PaletteCacheHitCount();
			UBlueprintEditorLibrary::FindNodeReferences(Graph, Query);
			TestEqual(TEXT("the next query is served from the cache"), Private::PaletteCacheHitCount(), Before + 1);
		});
	});

	Describe(TEXT("ExplicitTarget"), [this]()
	{
		using namespace UE::BlueprintReferences;

		BeforeEach([this]()
		{
			FixtureBlueprint = NewBlueprint(TEXT("BP_RefExplicitTarget"));
			FixtureGraph = UBlueprintEditorLibrary::FindEventGraph(FixtureBlueprint);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddMemberVariable(FixtureBlueprint, TEXT("Health"), IntType);
			UBlueprintEditorLibrary::AddEventDispatcher(FixtureBlueprint, TEXT("OnDied"));
			UBlueprintEditorLibrary::CompileBlueprint(FixtureBlueprint);
			FixtureOwnType = FixtureBlueprint->GeneratedClass ? GetTypeReference(*FixtureBlueprint->GeneratedClass.Get()) : FString();
		});

		auto IsTargetVisible = [](const UEdGraphNode* Node)
		{
			const UEdGraphPin* TargetPin = Node->FindPin(UEdGraphSchema_K2::PN_Self);
			return TargetPin && !TargetPin->bHidden;
		};

		It(TEXT("reads a variable node that is not self-context on its owner's type"), [this]()
		{
			const FProperty* Health = FindFProperty<FProperty>(FixtureBlueprint->SkeletonGeneratedClass, TEXT("Health"));
			if (!TestNotNull(TEXT("variable"), Health))
			{
				return;
			}
			for (const bool bSelfContext : { false, true })
			{
				UK2Node_VariableGet* Getter = NewObject<UK2Node_VariableGet>(FixtureGraph);
				Getter->SetFromProperty(Health, bSelfContext, FixtureBlueprint->SkeletonGeneratedClass);
				Getter->AllocateDefaultPins();
				FixtureGraph->AddNode(Getter, false, false);
				TestEqual(bSelfContext ? TEXT("a self-context getter reads self") : TEXT("an explicit-target getter reads its type"),
					UBlueprintEditorLibrary::GetNodeReference(Getter), bSelfContext ? SelfMember(TEXT("Health")) : FixtureOwnType + MemberSeparator + TEXT("Health"));
			}
		});

		It(TEXT("creates a variable node on a type as non-self-context and on self as self-context"), [this, IsTargetVisible]()
		{
			const FString Health = TEXT("Health");
			for (const EReferenceVerb Verb : { EReferenceVerb::None, EReferenceVerb::Set })
			{
				const FString Explicit = MakeReference(Verb, FixtureOwnType + MemberSeparator + Health);
				UK2Node_Variable* Node = Cast<UK2Node_Variable>(UBlueprintEditorLibrary::CreateNodeFromReference(FixtureGraph, Explicit, FVector2D::ZeroVector));
				if (TestNotNull(*Explicit, Node))
				{
					TestFalse(FString::Printf(TEXT("%s is not self-context"), *Explicit), Node->VariableReference.IsSelfContext());
					TestTrue(FString::Printf(TEXT("%s shows its target pin"), *Explicit), IsTargetVisible(Node));
					TestEqual(FString::Printf(TEXT("%s reads back"), *Explicit), UBlueprintEditorLibrary::GetNodeReference(Node), Explicit);
				}
				const FString Own = MakeReference(Verb, SelfMember(Health));
				UK2Node_Variable* SelfNode = Cast<UK2Node_Variable>(UBlueprintEditorLibrary::CreateNodeFromReference(FixtureGraph, Own, FVector2D::ZeroVector));
				if (TestNotNull(*Own, SelfNode))
				{
					TestTrue(FString::Printf(TEXT("%s is self-context"), *Own), SelfNode->VariableReference.IsSelfContext());
					TestFalse(FString::Printf(TEXT("%s hides its target pin"), *Own), IsTargetVisible(SelfNode));
					TestEqual(FString::Printf(TEXT("%s reads back"), *Own), UBlueprintEditorLibrary::GetNodeReference(SelfNode), Own);
				}
			}
		});

		struct FDispatcherNodeKind
		{
			EReferenceVerb Verb;
			TSubclassOf<UK2Node_BaseMCDelegate> NodeClass;
		};
		const FDispatcherNodeKind DispatcherKinds[4] = {
			{ EReferenceVerb::None, UK2Node_CallDelegate::StaticClass() },
			{ EReferenceVerb::Add, UK2Node_AddDelegate::StaticClass() },
			{ EReferenceVerb::Remove, UK2Node_RemoveDelegate::StaticClass() },
			{ EReferenceVerb::Clear, UK2Node_ClearDelegate::StaticClass() },
		};

		// The node the editor's own delegate action builds.
		auto MakePaletteDispatcherNode = [this](const FDispatcherNodeKind& Kind) -> UK2Node_BaseMCDelegate*
		{
			const FMulticastDelegateProperty* Dispatcher = CastField<FMulticastDelegateProperty>(FindFProperty<FProperty>(FixtureBlueprint->SkeletonGeneratedClass, TEXT("OnDied")));
			if (!Dispatcher)
			{
				return nullptr;
			}
			UBlueprintDelegateNodeSpawner* Spawner = UBlueprintDelegateNodeSpawner::Create(Kind.NodeClass, Dispatcher);
			return Cast<UK2Node_BaseMCDelegate>(Spawner->Invoke(FixtureGraph, IBlueprintNodeBinder::FBindingSet(), FVector2D::ZeroVector));
		};

		It(TEXT("reads a dispatcher node the editor made on self"), [this, DispatcherKinds, MakePaletteDispatcherNode]()
		{
			for (const FDispatcherNodeKind& Kind : DispatcherKinds)
			{
				UK2Node_BaseMCDelegate* Node = MakePaletteDispatcherNode(Kind);
				if (TestNotNull(*Kind.NodeClass->GetName(), Node))
				{
					TestEqual(*Kind.NodeClass->GetName(), UBlueprintEditorLibrary::GetNodeReference(Node), MakeReference(Kind.Verb, SelfMember(TEXT("OnDied"))));
				}
			}
		});

		It(TEXT("creates a dispatcher node as the editor builds it, whether the owner is self or the Blueprint's type"), [this, DispatcherKinds, MakePaletteDispatcherNode]()
		{
			for (const FDispatcherNodeKind& Kind : DispatcherKinds)
			{
				const UK2Node_BaseMCDelegate* Editor = MakePaletteDispatcherNode(Kind);
				if (!TestNotNull(*Kind.NodeClass->GetName(), Editor))
				{
					continue;
				}
				for (const FString& Owner : { FString(SelfOwner), FixtureOwnType })
				{
					const FString Reference = MakeReference(Kind.Verb, Owner + MemberSeparator + TEXT("OnDied"));
					UK2Node_BaseMCDelegate* Node = Cast<UK2Node_BaseMCDelegate>(UBlueprintEditorLibrary::CreateNodeFromReference(FixtureGraph, Reference, FVector2D::ZeroVector));
					if (TestNotNull(*Reference, Node))
					{
						TestTrue(FString::Printf(TEXT("%s has the editor's node class"), *Reference), Node->GetClass() == Editor->GetClass());
						TestEqual(FString::Printf(TEXT("%s has the editor's context"), *Reference), Node->DelegateReference.IsSelfContext(), Editor->DelegateReference.IsSelfContext());
						TestTrue(FString::Printf(TEXT("%s has the editor's owner"), *Reference),
							Node->DelegateReference.GetMemberParentClass(FixtureBlueprint->SkeletonGeneratedClass) == Editor->DelegateReference.GetMemberParentClass(FixtureBlueprint->SkeletonGeneratedClass));
						TestEqual(FString::Printf(TEXT("%s reads on self"), *Reference), UBlueprintEditorLibrary::GetNodeReference(Node), MakeReference(Kind.Verb, SelfMember(TEXT("OnDied"))));
					}
				}
			}
		});

		It(TEXT("leaves function calls on the parent class on self"), [this]()
		{
			UEdGraphNode* Call = UBlueprintEditorLibrary::CreateNodeFromReference(FixtureGraph, MemberOfClass(AActor::StaticClass(), TEXT("K2_SetActorLocation")), FVector2D::ZeroVector);
			if (TestNotNull(TEXT("call"), Call))
			{
				TestEqual(TEXT("it reads on self"), UBlueprintEditorLibrary::GetNodeReference(Call), SelfMember(TEXT("K2_SetActorLocation")));
			}
		});
	});

	Describe(TEXT("DispatcherHandler"), [this]()
	{
		using namespace UE::BlueprintReferences;

		BeforeEach([this]()
		{
			FixtureBlueprint = NewBlueprint(TEXT("BP_RefDispatcherHandler"));
			FixtureGraph = UBlueprintEditorLibrary::FindEventGraph(FixtureBlueprint);
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddEventDispatcher(FixtureBlueprint, TEXT("OnDied"));
			UBlueprintEditorLibrary::AddEventDispatcherParameter(FixtureBlueprint, TEXT("OnDied"), TEXT("Damage"), IntType);
			UBlueprintEditorLibrary::CompileBlueprint(FixtureBlueprint);
		});

		It(TEXT("creates a custom event with the dispatcher's parameters and reads it back"), [this]()
		{
			const FString Identity = EntrySpelling(SignatureEvent(SelfMember(TEXT("OnDied")), TEXT("HandleDied")));
			FString Error;
			UK2Node_CustomEvent* Handler = Cast<UK2Node_CustomEvent>(CreateEntryPoint(*FixtureGraph, Identity, FVector2D::ZeroVector, Error));
			if (!TestNotNull(*Error, Handler))
			{
				return;
			}
			TestEqual(TEXT("it carries the handler's name"), Handler->CustomFunctionName, FName(TEXT("HandleDied")));

			const FMulticastDelegateProperty* Dispatcher = CastField<FMulticastDelegateProperty>(FindFProperty<FProperty>(FixtureBlueprint->SkeletonGeneratedClass, TEXT("OnDied")));
			if (TestNotNull(TEXT("dispatcher"), Dispatcher) && TestNotNull(TEXT("its signature"), Dispatcher->SignatureFunction.Get()))
			{
				TArray<TPair<FName, FEdGraphPinType>> Expected;
				for (TFieldIterator<FProperty> ParamIt(Dispatcher->SignatureFunction); ParamIt && ParamIt->HasAnyPropertyFlags(CPF_Parm); ++ParamIt)
				{
					FEdGraphPinType PinType;
					GetDefault<UEdGraphSchema_K2>()->ConvertPropertyToPinType(*ParamIt, PinType);
					Expected.Emplace(ParamIt->GetFName(), PinType);
				}
				bool bPinsMatch = Expected.Num() == Handler->UserDefinedPins.Num();
				for (int32 Index = 0; bPinsMatch && Index < Expected.Num(); ++Index)
				{
					const FUserPinInfo& Pin = *Handler->UserDefinedPins[Index];
					bPinsMatch = Pin.PinName == Expected[Index].Key && Pin.PinType == Expected[Index].Value && Pin.DesiredPinDirection == EGPD_Output;
				}
				TestTrue(TEXT("its output pins are the dispatcher's parameters, by name and type"), bPinsMatch);
			}
			TestEqual(TEXT("it reads back as the handler"), UBlueprintEditorLibrary::GetNodeReference(Handler), Identity);

			TestNull(TEXT("a second one is refused as a duplicate"), CreateEntryPoint(*FixtureGraph, Identity, FVector2D::ZeroVector, Error));
			TestTrue(TEXT("naming the event"), Error.Contains(TEXT("HandleDied")));
		});

		It(TEXT("refuses a dispatcher handler outside an event graph and an unknown dispatcher"), [this]()
		{
			FString Error;
			UEdGraph* Function = UBlueprintEditorLibrary::AddFunctionGraph(FixtureBlueprint, TEXT("HandlerHost"));
			if (TestNotNull(TEXT("function graph"), Function))
			{
				TestNull(TEXT("a function graph is refused"), CreateEntryPoint(*Function, SignatureEvent(SelfMember(TEXT("OnDied")), TEXT("InFunction")), FVector2D::ZeroVector, Error));
			}
			TestNull(TEXT("an unknown dispatcher is refused"), CreateEntryPoint(*FixtureGraph, SignatureEvent(SelfMember(TEXT("NoSuchDispatcher")), TEXT("Handler")), FVector2D::ZeroVector, Error));
			TestTrue(TEXT("naming it"), Error.Contains(TEXT("NoSuchDispatcher")));
		});

		It(TEXT("reads a plain custom event as a custom event unless its pins are a dispatcher's"), [this]()
		{
			FString Error;
			UK2Node_CustomEvent* Plain = Cast<UK2Node_CustomEvent>(CreateEntryPoint(*FixtureGraph, CustomEvent(TEXT("PlainEvent")), FVector2D::ZeroVector, Error));
			if (TestNotNull(*Error, Plain))
			{
				TestEqual(TEXT("a custom event without pins"), UBlueprintEditorLibrary::GetNodeReference(Plain), EntrySpelling(CustomEvent(TEXT("PlainEvent"))));
				FEdGraphPinType StringType;
				StringType.PinCategory = UEdGraphSchema_K2::PC_String;
				Plain->CreateUserDefinedPin(TEXT("Damage"), StringType, EGPD_Output);
				TestEqual(TEXT("a custom event whose pin differs in type"), UBlueprintEditorLibrary::GetNodeReference(Plain), EntrySpelling(CustomEvent(TEXT("PlainEvent"))));
			}
		});

		It(TEXT("reads a handler of one of several dispatchers with the same signature as a handler, keeping its pins on a rewrite"), [this]()
		{
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprintEditorLibrary::AddEventDispatcher(FixtureBlueprint, TEXT("OnHurt"));
			UBlueprintEditorLibrary::AddEventDispatcherParameter(FixtureBlueprint, TEXT("OnHurt"), TEXT("Damage"), IntType);
			UBlueprintEditorLibrary::CompileBlueprint(FixtureBlueprint);

			FString Error;
			UEdGraphNode* Handler = CreateEntryPoint(*FixtureGraph, EntrySpelling(SignatureEvent(SelfMember(TEXT("OnHurt")), TEXT("HandleHurt"))), FVector2D::ZeroVector, Error);
			if (!TestNotNull(*Error, Handler))
			{
				return;
			}
			const FString ReadBack = UBlueprintEditorLibrary::GetNodeReference(Handler);
			TestTrue(TEXT("it reads as a handler"), ReadBack.StartsWith(EntrySpelling(SignatureEventPrefix)));
			TestTrue(TEXT("naming its own event"), ReadBack.EndsWith(PartSeparator + FString(TEXT("HandleHurt"))));

			UBlueprint* Rewrite = NewBlueprint(TEXT("BP_RefHandlerRewrite"));
			UBlueprintEditorLibrary::AddEventDispatcher(Rewrite, TEXT("OnDied"));
			UBlueprintEditorLibrary::AddEventDispatcher(Rewrite, TEXT("OnHurt"));
			UBlueprintEditorLibrary::AddEventDispatcherParameter(Rewrite, TEXT("OnDied"), TEXT("Damage"), IntType);
			UBlueprintEditorLibrary::AddEventDispatcherParameter(Rewrite, TEXT("OnHurt"), TEXT("Damage"), IntType);
			UBlueprintEditorLibrary::CompileBlueprint(Rewrite);
			UK2Node_CustomEvent* Rebuilt = Cast<UK2Node_CustomEvent>(CreateEntryPoint(*UBlueprintEditorLibrary::FindEventGraph(Rewrite), ReadBack, FVector2D::ZeroVector, Error));
			if (TestNotNull(*Error, Rebuilt))
			{
				TestEqual(TEXT("the rewrite keeps the pins"), Rebuilt->UserDefinedPins.Num(), 1);
			}
		});

		It(TEXT("prefers the Blueprint's own dispatcher to an inherited one with the same signature"), [this]()
		{
			FEdGraphPinType ActorType;
			ActorType.PinCategory = UEdGraphSchema_K2::PC_Object;
			ActorType.PinSubCategoryObject = AActor::StaticClass();
			UBlueprintEditorLibrary::AddEventDispatcher(FixtureBlueprint, TEXT("OnOverlapLike"));
			UBlueprintEditorLibrary::AddEventDispatcherParameter(FixtureBlueprint, TEXT("OnOverlapLike"), TEXT("OverlappedActor"), ActorType);
			UBlueprintEditorLibrary::AddEventDispatcherParameter(FixtureBlueprint, TEXT("OnOverlapLike"), TEXT("OtherActor"), ActorType);
			UBlueprintEditorLibrary::CompileBlueprint(FixtureBlueprint);

			FString Error;
			const FString Inherited = SignatureEvent(MemberOfClass(AActor::StaticClass(), TEXT("OnActorBeginOverlap")), TEXT("HandleOverlap"));
			UEdGraphNode* Handler = CreateEntryPoint(*FixtureGraph, EntrySpelling(Inherited), FVector2D::ZeroVector, Error);
			if (TestNotNull(*Error, Handler))
			{
				TestEqual(TEXT("it reads against the Blueprint's own dispatcher"), UBlueprintEditorLibrary::GetNodeReference(Handler),
					EntrySpelling(SignatureEvent(SelfMember(TEXT("OnOverlapLike")), TEXT("HandleOverlap"))));
			}
		});

		It(TEXT("refuses a handler of a dispatcher outside the Blueprint's class chain and says to use a custom event"), [this]()
		{
			UBlueprint* Other = NewBlueprint(TEXT("BP_RefHandlerOther"));
			UBlueprintEditorLibrary::AddEventDispatcher(Other, TEXT("OnElsewhere"));
			UBlueprintEditorLibrary::CompileBlueprint(Other);
			if (!TestNotNull(TEXT("generated class"), Other->GeneratedClass.Get()))
			{
				return;
			}
			FString Error;
			const FString Identity = EntrySpelling(SignatureEvent(GetTypeReference(*Other->GeneratedClass.Get()) + MemberSeparator + TEXT("OnElsewhere"), TEXT("HandleElsewhere")));
			TestNull(TEXT("refused"), CreateEntryPoint(*FixtureGraph, Identity, FVector2D::ZeroVector, Error));
			TestTrue(TEXT("naming the input"), Error.Contains(TEXT("OnElsewhere")));
			TestTrue(TEXT("and the custom event spelling"), Error.Contains(CustomEventPrefix));
		});

		// A node spelled self.<Dispatcher> can target another actor through its target pin, so the categories the Blueprint hides refuse
		// none of the dispatcher's nodes, and a handler, which only borrows the dispatcher's parameters, is judged the same way.
		It(TEXT("judges a handler of an inherited dispatcher whose category the Blueprint hides as it judges the dispatcher's own nodes"), [this]()
		{
			const FMulticastDelegateProperty* Overlap = CastField<FMulticastDelegateProperty>(FindFProperty<FProperty>(AActor::StaticClass(), GET_MEMBER_NAME_CHECKED(AActor, OnActorBeginOverlap)));
			if (!TestNotNull(TEXT("the actor's overlap dispatcher"), Overlap))
			{
				return;
			}
			check(Overlap);
			UBlueprint* Child = NewBlueprint(TEXT("BP_RefHiddenDispatcher"));
			Child->HideCategories.Add(FObjectEditorUtils::GetCategory(Overlap));
			UBlueprintEditorLibrary::CompileBlueprint(Child);
			if (!TestTrue(TEXT("the Blueprint hides the dispatcher's category"), FObjectEditorUtils::IsVariableCategoryHiddenFromClass(Overlap, Child->SkeletonGeneratedClass)))
			{
				return;
			}
			UEdGraph* Graph = UBlueprintEditorLibrary::FindEventGraph(Child);
			const FString Dispatcher = SelfMember(MemberSpelling(*Overlap));
			FString AddRefusal, HandlerRefusal;
			const bool bAdds = CreateNodeFromReference(*Graph, MakeReference(EReferenceVerb::Add, Dispatcher), FVector2D::ZeroVector, AddRefusal) != nullptr;
			const bool bHandles = CreateEntryPoint(*Graph, EntrySpelling(SignatureEvent(Dispatcher, TEXT("HandleHiddenOverlap"))), FVector2D::ZeroVector, HandlerRefusal) != nullptr;
			TestTrue(FString::Printf(TEXT("adding to the dispatcher is accepted (%s)"), *AddRefusal), bAdds);
			TestEqual(FString::Printf(TEXT("and so is a handler of it (%s)"), *HandlerRefusal), bHandles, bAdds);
		});

		It(TEXT("reads a custom event matching only a parent's private dispatcher as a custom event, which creation rebuilds"), [this]()
		{
			FEdGraphPinType IntType;
			IntType.PinCategory = UEdGraphSchema_K2::PC_Int;
			UBlueprint* Parent = NewBlueprint(TEXT("BP_RefPrivateDispatcherParent"));
			const FName Dispatcher(*FTestAssetSandbox::UniqueName(TEXT("OnSecret")));
			UBlueprintEditorLibrary::AddEventDispatcher(Parent, Dispatcher);
			UBlueprintEditorLibrary::AddEventDispatcherParameter(Parent, Dispatcher, TEXT("Damage"), IntType);
			FBlueprintEditorUtils::SetBlueprintVariableMetaData(Parent, Dispatcher, nullptr, FBlueprintMetadata::MD_Private, TEXT("true"));
			UBlueprintEditorLibrary::CompileBlueprint(Parent);
			if (!TestNotNull(TEXT("the parent's generated class"), Parent->GeneratedClass.Get()))
			{
				return;
			}
			UBlueprint* Child = NewBlueprint(TEXT("BP_RefPrivateDispatcherChild"), Parent->GeneratedClass.Get());
			UEdGraph* ChildGraph = UBlueprintEditorLibrary::FindEventGraph(Child);
			if (!TestNotNull(TEXT("the child's event graph"), ChildGraph))
			{
				return;
			}
			check(ChildGraph);
			const FProperty* Inherited = FindFProperty<FProperty>(Child->SkeletonGeneratedClass, Dispatcher);
			if (!TestTrue(TEXT("the child inherits the dispatcher, private to the parent"), Inherited && Inherited->HasMetaData(FBlueprintMetadata::MD_Private)))
			{
				return;
			}

			FString Error;
			const FString Plain = EntrySpelling(CustomEvent(TEXT("HandleSecretLike")));
			UK2Node_CustomEvent* Event = Cast<UK2Node_CustomEvent>(CreateEntryPoint(*ChildGraph, Plain, FVector2D::ZeroVector, Error));
			if (!TestNotNull(*Error, Event))
			{
				return;
			}
			check(Event);
			Event->CreateUserDefinedPin(TEXT("Damage"), IntType, EGPD_Output);
			const FString ReadBack = UBlueprintEditorLibrary::GetNodeReference(Event);
			TestEqual(TEXT("it reads back as a plain custom event"), ReadBack, Plain);

			UBlueprint* Rebuild = NewBlueprint(TEXT("BP_RefPrivateDispatcherRebuild"), Parent->GeneratedClass.Get());
			TestNotNull(FString::Printf(TEXT("and creation accepts what it reads back as (%s)"), *Error),
				CreateEntryPoint(*UBlueprintEditorLibrary::FindEventGraph(Rebuild), ReadBack, FVector2D::ZeroVector, Error));
		});
	});
}
} // namespace UE::BlueprintReferences::Tests

#endif // WITH_DEV_AUTOMATION_TESTS
