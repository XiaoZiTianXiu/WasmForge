// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Scripting/BlackboardEditingSubsystem.h"

#include "AISystem.h"
#include "Algo/Count.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeTypes.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Bool.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Class.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Enum.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Float.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Int.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Name.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_NativeEnum.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Rotator.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_String.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Struct.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Vector.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BehaviorTree/Decorators/BTDecorator_Blackboard.h"
#include "BehaviorTree/Decorators/BTDecorator_Cooldown.h"
#include "BehaviorTree/Tasks/BTTask_RunEQSQuery.h"
#include "BehaviorTree/ValueOrBBKey.h"
#include "BehaviorTreeEditorDelegates.h"
#include "BlackboardEditingTestKeyType.h"
#include "BehaviorTreeFactory.h"
#include "BlackboardDataFactory.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/Transactor.h"
#include "Engine/Engine.h"
#include "Engine/UserDefinedEnum.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnvironmentQuery/EnvQueryTypes.h"
#include "Features/IModularFeatures.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "IAssetTools.h"
#include "Misc/AutomationTest.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "Templates/Function.h"
#include "Tests/ScopedTestTransactionBuffer.h"
#include "Tests/TestAssetSandbox.h"
#include "UObject/Package.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::BehaviorTreeEditor::Tests
{
	class FBlackboardSandbox : public FTestAssetSandbox
	{
	public:
		FBlackboardSandbox()
			: FTestAssetSandbox(TEXT("BlackboardScriptingTest"))
		{
		}

		// A blackboard asset under the sandbox folder, parented the way a loaded asset is (Parent set, caches refreshed).
		UBlackboardData* CreateBlackboard(UBlackboardData* Parent = nullptr) const
		{
			const FString Name = UniqueName(TEXT("BB"));
			UPackage* Package = CreatePackage(*(Folder() / Name));
			UBlackboardDataFactory* Factory = NewObject<UBlackboardDataFactory>();
			UBlackboardData* Blackboard = CastChecked<UBlackboardData>(Factory->FactoryCreateNew(
				UBlackboardData::StaticClass(), Package, *Name, RF_Public | RF_Standalone | RF_Transactional
				, nullptr, GWarn));
			FAssetRegistryModule::AssetCreated(Blackboard);
			if (Parent)
			{
				Blackboard->Parent = Parent;
				Blackboard->UpdateParentKeys();
				Blackboard->UpdateIfHasSynchronizedKeys();
				Blackboard->MarkPackageDirty();
			}
			return Blackboard;
		}

		// A new package under the sandbox folder, for an asset a test builds by hand (e.g. MakeEnum's).
		UPackage* CreateAssetPackage(const TCHAR* BaseName) const
		{
			return CreatePackage(*(Folder() / UniqueName(BaseName)));
		}

		// A behavior tree asset bound to Blackboard whose one root decorator selects SelectedKey, under Subfolder of the sandbox when given.
		UBehaviorTree* CreateBehaviorTree(UBlackboardData& Blackboard, FName SelectedKey, const TCHAR* Subfolder = nullptr) const
		{
			const FString Name = UniqueName(TEXT("BT"));
			const FString Folder = Subfolder ? FTestAssetSandbox::Folder() / Subfolder : FTestAssetSandbox::Folder();
			UPackage* Package = CreatePackage(*(Folder / Name));
			UBehaviorTreeFactory* Factory = NewObject<UBehaviorTreeFactory>();
			UBehaviorTree* Tree = CastChecked<UBehaviorTree>(Factory->FactoryCreateNew(
				UBehaviorTree::StaticClass(), Package, *Name, RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
			Tree->BlackboardAsset = &Blackboard;

			UBTDecorator_Blackboard* Decorator = NewObject<UBTDecorator_Blackboard>(Tree, NAME_None, RF_Transactional);
			SelectorOf(*Decorator).SelectedKeyName = SelectedKey;
			Tree->RootDecorators.Add(Decorator);
			Tree->MarkPackageDirty();
			FAssetRegistryModule::AssetCreated(Tree);
			return Tree;
		}

		// The key the tree's first root decorator selects.
		static FName SelectedKeyOf(const UBehaviorTree& Tree)
		{
			return CastChecked<UBTDecorator_Blackboard>(Tree.RootDecorators[0])->GetSelectedBlackboardKey();
		}

		// Adds a Cooldown root decorator whose cool-down time is bound to Key (a value-or-key binding, not a key selector).
		static UBTDecorator_Cooldown* AddCooldownBoundTo(UBehaviorTree& Tree, FName Key)
		{
			UBTDecorator_Cooldown* Decorator = NewObject<UBTDecorator_Cooldown>(&Tree, NAME_None, RF_Transactional);
			CooldownBindingOf(*Decorator).SetKey(Key);
			Tree.RootDecorators.Add(Decorator);
			return Decorator;
		}

		static FValueOrBlackboardKeyBase& CooldownBindingOf(UBTDecorator_Cooldown& Decorator)
		{
			FStructProperty* Property = FindFieldChecked<FStructProperty>(UBTDecorator_Cooldown::StaticClass(), TEXT("CoolDownTime"));
			return *Property->ContainerPtrToValuePtr<FValueOrBlackboardKeyBase>(&Decorator);
		}

		// BlackboardKey is a protected member, so it is reached through reflection, as the toolset's selector helpers do.
		static FBlackboardKeySelector& SelectorOf(UBTDecorator_Blackboard& Decorator)
		{
			FStructProperty* Property = FindFieldChecked<FStructProperty>(UBTDecorator_Blackboard::StaticClass(), TEXT("BlackboardKey"));
			return *Property->ContainerPtrToValuePtr<FBlackboardKeySelector>(&Decorator);
		}

		// Saves the sandbox's dirty packages and rescans them, so the asset registry knows their references.
		bool SaveAndRescan() const
		{
			if (!SaveDirtyPackages())
			{
				return false;
			}
			IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
			AssetRegistry.ScanPathsSynchronous({ Folder() }, /*bForceRescan*/ true);
			return true;
		}
	};

	// Saves Asset's package and drops the object from memory, leaving it known to the asset registry only.
	// TestTransactions is the buffer the test's edits went to; it is cleared so it stops referencing Asset.
	// Returns false when it could not be unloaded (something still references it).
	bool SaveAndUnload(const FTestAssetSandbox& Sandbox, UObject* Asset, UTransactor& TestTransactions)
	{
		if (!Sandbox.SaveDirtyPackages())
		{
			return false;
		}
		// the registry learns the saved chain's dependencies from the files, not from the in-memory assets
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		AssetRegistry.ScanPathsSynchronous({ Sandbox.Folder() }, /*bForceRescan*/ true);

		TestTransactions.Reset(NSLOCTEXT("BlackboardEditingSubsystemTest", "UnloadFixture", "Unload test fixture"));
		const TWeakObjectPtr<UObject> Weak = Asset;
		Asset->ClearFlags(RF_Standalone);
		Asset->GetOutermost()->ClearFlags(RF_Standalone);
		Asset = nullptr;
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, /*bPerformFullPurge*/ true);
		return !Weak.IsValid();
	}

	// The subsystem's AddKey, answering the blackboard's own key-type object instead of the detached copy script receives; null on a raise.
	UBlackboardKeyType* AddLiveKey(UBlackboardData* Blackboard, FName KeyName, TSubclassOf<UBlackboardKeyType> KeyType, bool bInstanceSynced = false)
	{
		return UBlackboardEditingSubsystem::AddKey(Blackboard, KeyName, KeyType, bInstanceSynced)
			? UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, KeyName)
			: nullptr;
	}

	// The subsystem's CopyKey, answering the blackboard's own key-type object of the copy; null on a raise.
	UBlackboardKeyType* CopyLiveKey(UBlackboardData* Source, FName KeyName, UBlackboardData* Target, FName NewName = NAME_None)
	{
		return UBlackboardEditingSubsystem::CopyKey(Source, KeyName, Target, NewName)
			? UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Target, NewName.IsNone() ? KeyName : NewName)
			: nullptr;
	}

	// The subsystem's SetKeyType, answering the blackboard's own new key-type object; null on a raise.
	UBlackboardKeyType* SetLiveKeyType(UBlackboardData* Blackboard, FName KeyName, TSubclassOf<UBlackboardKeyType> KeyType)
	{
		return UBlackboardEditingSubsystem::SetKeyType(Blackboard, KeyName, KeyType)
			? UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, KeyName)
			: nullptr;
	}

	// Refuses every reference to one package, as a project's asset reference rules would.
	class FRefusePackageReferenceFilter : public IAssetReferenceFilter
	{
	public:
		explicit FRefusePackageReferenceFilter(FName InRefusedPackage)
			: RefusedPackage(InRefusedPackage)
		{
		}

		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			if (AssetData.PackageName != RefusedPackage)
			{
				return true;
			}
			if (OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = NSLOCTEXT("BlackboardEditingSubsystemTest", "RefusedReference", "refused by the test filter");
			}
			return false;
		}

	private:
		FName RefusedPackage;
	};

	// Makes the editor's asset reference filter refuse references to Refused's package, restoring the previous filter on destruction.
	class FScopedRefusedReferences
	{
	public:
		explicit FScopedRefusedReferences(const UObject& Refused)
			: Previous(GEditor->OnMakeAssetReferenceFilter())
		{
			const FName RefusedPackage = Refused.GetPackage()->GetFName();
			GEditor->OnMakeAssetReferenceFilter().BindLambda(
				[RefusedPackage](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
				{
					return MakeShared<FRefusePackageReferenceFilter>(RefusedPackage);
				});
		}
		~FScopedRefusedReferences()
		{
			GEditor->OnMakeAssetReferenceFilter() = Previous;
		}

	private:
		const UEditorEngine::FOnMakeAssetReferenceFilter Previous;
	};

	// Whether the asset registry records Referencer's package as a hard referencer of Referenced's package.
	bool RegistryRecordsReference(const UObject& Referencer, const UObject& Referenced)
	{
		TArray<FName> Referencers;
		IAssetRegistry::GetChecked().GetReferencers(Referenced.GetPackage()->GetFName(), Referencers
			, UE::AssetRegistry::EDependencyCategory::Package, UE::AssetRegistry::EDependencyQuery::Hard);
		return Referencers.Contains(Referencer.GetPackage()->GetFName());
	}

	// Makes the sandbox folder read-only for the user, the way a UEFN project marks folders it does not own.
	class FScopedReadOnlyFolder
	{
	public:
		explicit FScopedReadOnlyFolder(const FString& Folder)
		{
			IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(OwnerName, Folder);
		}
		~FScopedReadOnlyFolder()
		{
			IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(OwnerName);
		}

	private:
		const FName OwnerName = TEXT("BlackboardEditingSubsystemSpec");
	};

	// Writes Value into Object's property PropertyName the way set_editor_property does, using the editor's read-only flags.
	// Returns the access result so a refused write is visible.
	template <typename ValueType>
	EPropertyAccessResultFlags SetEditorProperty(UObject& Object, FName PropertyName, const ValueType& Value)
	{
		const FProperty* Property = FindFieldChecked<FProperty>(Object.GetClass(), PropertyName);
		return PropertyAccessUtil::SetPropertyValue_Object(Property, &Object, Property, &Value, INDEX_NONE
			, PropertyAccessUtil::EditorReadOnlyFlags, EPropertyAccessChangeNotifyMode::Default);
	}

	// An enum with the given entries; Namespaced so its short entry names resolve.
	// A user-defined enum insists on its generated MAX entry, a plain one is left without.
	// Without a Package it is transient, which a blackboard saved in a package may not reference; in one, it is an asset there.
	template <typename EnumClass = UEnum>
	EnumClass* MakeEnum(const TCHAR* BaseName, std::initializer_list<TPair<const TCHAR*, int64>> Entries, UPackage* Package = nullptr)
	{
		UObject* const Outer = Package ? static_cast<UObject*>(Package) : GetTransientPackage();
		EnumClass* Enum = NewObject<EnumClass>(Outer, MakeUniqueObjectName(Outer, EnumClass::StaticClass(), BaseName)
			, Package ? RF_Public | RF_Standalone : RF_Transient);
		TArray<TPair<FName, int64>> Names;
		for (const TPair<const TCHAR*, int64>& Entry : Entries)
		{
			Names.Emplace(FName(*FString::Printf(TEXT("%s::%s"), *Enum->GetName(), Entry.Key)), Entry.Value);
		}
		// the user-defined override hides the shorter SetEnums
		const UEnum::EAddMaxKeyIfMissing AddMax =
			EnumClass::StaticClass() == UUserDefinedEnum::StaticClass() ? UEnum::EAddMaxKeyIfMissing::Yes : UEnum::EAddMaxKeyIfMissing::No;
		Enum->SetEnums(Names, UEnum::ECppForm::Namespaced, UEnum::EUnderlyingType::int64, EEnumFlags::None, AddMax);
		return Enum;
	}

	// Whether Python can run commands: the plugin registers its "Python" console command executor only once the interpreter
	// initialized, while the module loads even with Python disabled. The specs that drive Python skip otherwise.
	bool IsPythonLoaded()
	{
		for (const IConsoleCommandExecutor* Executor
			: IModularFeatures::Get().GetModularFeatureImplementations<IConsoleCommandExecutor>(IConsoleCommandExecutor::ModularFeatureName()))
		{
			if (Executor->GetName() == TEXT("Python"))
			{
				return true;
			}
		}
		return false;
	}

	// Runs Statement in Python, with `bb` bound to Marker, and returns Python's verdict: "accepted" when it ran, "refused" when the
	// property wrapper refused a hidden property, "failed" for any other exception, empty when nothing came back. The verdict travels
	// back as a key Python adds to Marker, removed again here, since the `py` console command reports only that it handled the command.
	// Statement must not contain double quotes or backslashes. It runs in a throwaway globals dictionary, so no name it binds keeps a
	// test asset alive.
	FString PythonVerdict(const FString& Statement, UBlackboardData& Marker)
	{
		const FString Command = FString::Printf(
			TEXT("py exec(\"bb = unreal.find_object(None, '%s')\\n")
			TEXT("try:\\n    %s\\n    verdict = 'PyAccepted'\\n")
			TEXT("except Exception as e:\\n    verdict = 'PyRefused' if 'Failed to find property' in str(e) else 'PyFailed'\\n")
			TEXT("unreal.BlackboardEditingSubsystem.add_key(bb, verdict, unreal.load_class(None, '/Script/AIModule.BlackboardKeyType_Bool'))\"")
			TEXT(", {'unreal': unreal})")
			, *Marker.GetPathName(), *Statement);
		GEngine->Exec(nullptr, *Command);
		const TPair<const TCHAR*, const TCHAR*> Verdicts[] =
			{ { TEXT("PyAccepted"), TEXT("accepted") }, { TEXT("PyRefused"), TEXT("refused") }, { TEXT("PyFailed"), TEXT("failed") } };
		for (const TPair<const TCHAR*, const TCHAR*>& Verdict : Verdicts)
		{
			if (UBlackboardEditingSubsystem::GetKeyNames(&Marker).Contains(FName(Verdict.Key)))
			{
				UBlackboardEditingSubsystem::RemoveKey(&Marker, Verdict.Key);
				return Verdict.Value;
			}
		}
		return FString();
	}

	// The message Func raised, empty when it raised nothing.
	FString CaptureRaise(TFunctionRef<void()> Func)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext([&Func]() { Func(); });
		return Capture.GetCapturedMessage();
	}

	// A Game world with a UAISystem, the way blackboard components run in PIE, torn down on destruction.
	class FGameWorld
	{
	public:
		FGameWorld(const FGameWorld&) = delete;
		FGameWorld& operator=(const FGameWorld&) = delete;

		FGameWorld()
		{
			const FName WorldName = MakeUniqueObjectName(nullptr, UWorld::StaticClass(), TEXT("BlackboardScriptingTestWorld")
				, EUniqueObjectNameOptions::GloballyUnique);
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			// the default values CreateWorld applies give an AI system to editor worlds only
			const UWorld::InitializationValues IVS = UWorld::InitializationValues()
				.CreatePhysicsScene(true).ShouldSimulatePhysics(false).EnableTraceCollision(true).CreateNavigation(false).CreateAISystem(true);
			World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false, WorldName, GetTransientPackage()
				, /*bAddToRoot*/ true, ERHIFeatureLevel::Num, &IVS);
			WorldContext.SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
		}

		~FGameWorld()
		{
			for (AActor* Actor : FActorRange(World))
			{
				if (Actor)
				{
					Actor->RouteEndPlay(EEndPlayReason::LevelTransition);
				}
			}
			GEngine->ShutdownWorldNetDriver(World);
			World->DestroyWorld(/*bInformEngineOfWorld*/ true);
			GEngine->DestroyWorldContext(World);
			World->RemoveFromRoot();
		}

		UAISystem* GetAISystem() const
		{
			return UAISystem::GetCurrentSafe(World);
		}

		// A registered blackboard component on a fresh actor, initialized on Asset.
		UBlackboardComponent* SpawnBlackboardComponent(UBlackboardData& Asset) const
		{
			AActor* Actor = World->SpawnActor<AActor>();
			UBlackboardComponent* Component = NewObject<UBlackboardComponent>(Actor);
			Component->RegisterComponent();
			Component->InitializeBlackboard(Asset);
			return Component;
		}

		// Components registered under Asset itself; the iterator also walks the parent chain, which is skipped here.
		int32 CountRegisteredComponents(UBlackboardData& Asset) const
		{
			int32 Count = 0;
			if (UAISystem* System = GetAISystem())
			{
				for (UAISystem::FBlackboardDataToComponentsIterator It = System->CreateBlackboardDataToComponentsIterator(Asset); It; ++It)
				{
					Count += (It.Key() == &Asset) ? 1 : 0;
				}
			}
			return Count;
		}

		UWorld* World = nullptr;
	};

	// What a raw set_editor_property('keys', ...) does after writing the array: PostEditChangeProperty on the Keys member.
	void NotifyRawKeysWrite(UBlackboardData& Blackboard)
	{
		FProperty* KeysProperty = FindFieldChecked<FProperty>(UBlackboardData::StaticClass(), GET_MEMBER_NAME_CHECKED(UBlackboardData, Keys));
		FPropertyChangedEvent Event(KeysProperty, EPropertyChangeType::ValueSet);
		Blackboard.PostEditChangeProperty(Event);
	}
}

BEGIN_DEFINE_SPEC(FBlackboardEditingSubsystemSpec, "System.AI.Scripting.Blackboard.Editing"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TUniquePtr<UE::BehaviorTreeEditor::Tests::FBlackboardSandbox> Sandbox;
	UEditorEngine::FOnMakeAssetReferenceFilter ProjectReferenceFilter;
	// each test's transactions, kept out of the editor's undo history and dropped after the test
	TUniquePtr<FScopedTestTransactionBuffer> TestTransactions;
END_DEFINE_SPEC(FBlackboardEditingSubsystemSpec)

void FBlackboardEditingSubsystemSpec::Define()
{
	using namespace UE::BehaviorTreeEditor::Tests;

	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FBlackboardSandbox>();
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	BeforeEach([this]()
	{
		// a project's reference filter (e.g. AssetReferenceRestrictions domains) knows no domain for the sandbox mount point;
		// the specs that test the filter install their own, and the filter is the project's again between tests
		if (GEditor)
		{
			ProjectReferenceFilter = GEditor->OnMakeAssetReferenceFilter();
			GEditor->OnMakeAssetReferenceFilter().Unbind();
		}
		TestTransactions = MakeUnique<FScopedTestTransactionBuffer>();
		// a failure here skips the test, which would otherwise transact on the editor's own buffer
		TestTrue(TEXT("test transactions isolated from the editor's history"), TestTransactions->IsActive());
	});

	AfterEach([this]()
	{
		TestTransactions.Reset();
		if (GEditor)
		{
			GEditor->OnMakeAssetReferenceFilter() = ProjectReferenceFilter;
		}
	});

	Describe(TEXT("AddKey"), [this]()
	{
		It(TEXT("adds a key whose type object the blackboard owns, without an OnUpdateKeys broadcast for the asset"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			const int32 Initial = Blackboard->Keys.Num();
			Blackboard->GetOutermost()->ClearDirtyFlag();
			TestFalse(TEXT("package clean before the edit"), Blackboard->GetOutermost()->IsDirty());

			int32 UpdateKeysCalls = 0;
			const FDelegateHandle Handle = UBlackboardData::OnUpdateKeys.AddLambda([Blackboard, &UpdateKeysCalls](UBlackboardData* Asset)
			{
				UpdateKeysCalls += (Asset == Blackboard) ? 1 : 0;
			});

			UBlackboardKeyType* KeyType = nullptr;
			const FString Raised = CaptureRaise([&KeyType, Blackboard]()
			{
				KeyType = AddLiveKey(Blackboard, TEXT("Flag"), UBlackboardKeyType_Bool::StaticClass());
			});
			UBlackboardData::OnUpdateKeys.Remove(Handle);

			TestTrue(TEXT("nothing raised"), Raised.IsEmpty());
			if (!TestNotNull(TEXT("key type returned"), KeyType))
			{
				return;
			}
			TestTrue(TEXT("key type is of the requested class"), KeyType->IsA<UBlackboardKeyType_Bool>());
			TestEqual(TEXT("key type is owned by the blackboard"), KeyType->GetOuter(), static_cast<UObject*>(Blackboard));
			TestEqual(TEXT("one key added"), Blackboard->Keys.Num(), Initial + 1);
			TestTrue(TEXT("key is listed"), UBlackboardEditingSubsystem::GetKeyNames(Blackboard).Contains(FName(TEXT("Flag"))));
			TestEqual(TEXT("OnUpdateKeys not broadcast for the asset, so game handlers cannot undo key edits"), UpdateKeysCalls, 0);
			TestTrue(TEXT("package dirtied"), Blackboard->GetOutermost()->IsDirty());
		});

		It(TEXT("records the instance-synced flag"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Synced"), UBlackboardKeyType_Vector::StaticClass(), /*bInstanceSynced*/ true);
			const FBlackboardEntry* Entry = Blackboard->GetKey(Blackboard->GetKeyID(TEXT("Synced")));
			if (!TestNotNull(TEXT("key found by ID"), Entry))
			{
				return;
			}
			TestTrue(TEXT("instance synced"), Entry->bInstanceSynced != 0);
		});

		It(TEXT("is one undo transaction"), [this]()
		{
			if (!TestNotNull(TEXT("transaction buffer available"), GEditor ? GEditor->Trans.Get() : nullptr))
			{
				return;
			}
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			const int32 Initial = Blackboard->Keys.Num();
			AddLiveKey(Blackboard, TEXT("Undone"), UBlackboardKeyType_Bool::StaticClass());
			TestEqual(TEXT("key added"), Blackboard->Keys.Num(), Initial + 1);

			TestTrue(TEXT("undo succeeded"), GEditor->UndoTransaction());
			TestEqual(TEXT("key gone after undo"), Blackboard->Keys.Num(), Initial);
		});

		It(TEXT("raises for a null blackboard"), [this]()
		{
			const FString Raised = CaptureRaise([]()
			{
				AddLiveKey(nullptr, TEXT("Flag"), UBlackboardKeyType_Bool::StaticClass());
			});
			TestTrue(TEXT("raised about the blackboard"), Raised.Contains(TEXT("Blackboard is null")));
		});

		It(TEXT("raises for a blackboard in a read-only folder, before any change"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			const int32 Initial = Blackboard->Keys.Num();
			FString Raised;
			{
				FScopedReadOnlyFolder ReadOnly(Sandbox->Folder());
				Raised = CaptureRaise([Blackboard]()
				{
					AddLiveKey(Blackboard, TEXT("Denied"), UBlackboardKeyType_Bool::StaticClass());
				});
			}
			TestTrue(TEXT("raised as read-only"), Raised.Contains(TEXT("read-only")));
			TestEqual(TEXT("nothing added"), Blackboard->Keys.Num(), Initial);
		});

		It(TEXT("refuses AddKey, a key setting and SetParent under Simulate In Editor, the play-session gate every edit shares"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Value"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			const int32 Initial = Blackboard->Keys.Num();
			const FString DescriptionBefore = UBlackboardEditingSubsystem::GetKeyInfo(Blackboard, TEXT("Value")).Description;

			// the bitfield takes no TGuardValue
			const bool bWasSimulating = GEditor->bIsSimulatingInEditor;
			GEditor->bIsSimulatingInEditor = true;
			ON_SCOPE_EXIT { GEditor->bIsSimulatingInEditor = bWasSimulating; };

			const FString RaisedAdd = CaptureRaise([Blackboard]()
			{
				AddLiveKey(Blackboard, TEXT("Late"), UBlackboardKeyType_Bool::StaticClass());
			});
			TestTrue(TEXT("AddKey raised about the play session"), RaisedAdd.Contains(TEXT("Play In Editor")));
			const FString RaisedSetting = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetKeyDescription(Blackboard, TEXT("Value"), TEXT("Set during play"));
			});
			TestTrue(TEXT("SetKeyDescription raised about the play session"), RaisedSetting.Contains(TEXT("Play In Editor")));
			const FString RaisedDefault = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetBoolKeyDefaultValue(Blackboard, TEXT("Value"), true);
			});
			TestTrue(TEXT("SetBoolKeyDefaultValue raised about the play session"), RaisedDefault.Contains(TEXT("Play In Editor")));
			const FString RaisedParent = CaptureRaise([Blackboard, Parent]()
			{
				UBlackboardEditingSubsystem::SetParent(Blackboard, Parent);
			});
			TestTrue(TEXT("SetParent raised about the play session"), RaisedParent.Contains(TEXT("Play In Editor")));
			TestEqual(TEXT("nothing added"), Blackboard->Keys.Num(), Initial);
			TestEqual(TEXT("description unchanged")
				, UBlackboardEditingSubsystem::GetKeyInfo(Blackboard, TEXT("Value")).Description, DescriptionBefore);
			TestNull(TEXT("parent unchanged"), Blackboard->Parent.Get());
			const UBlackboardKeyType_Bool* ValueKey =
				Cast<UBlackboardKeyType_Bool>(UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, TEXT("Value")));
			if (TestNotNull(TEXT("bool key found"), ValueKey))
			{
				TestFalse(TEXT("bool default unchanged"), ValueKey->bDefaultValue);
			}

			const FString RaisedRead = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::GetKeyNames(Blackboard);
			});
			TestTrue(TEXT("reads stay available"), RaisedRead.IsEmpty());
		});

		It(TEXT("raises for a None name"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			const int32 Initial = Blackboard->Keys.Num();
			const FString Raised = CaptureRaise([Blackboard]()
			{
				AddLiveKey(Blackboard, NAME_None, UBlackboardKeyType_Bool::StaticClass());
			});
			TestTrue(TEXT("raised about the name"), Raised.Contains(TEXT("KeyName is None")));
			TestEqual(TEXT("nothing added"), Blackboard->Keys.Num(), Initial);
		});

		It(TEXT("raises for an abstract or null key type"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			const int32 Initial = Blackboard->Keys.Num();
			const FString RaisedAbstract = CaptureRaise([Blackboard]()
			{
				AddLiveKey(Blackboard, TEXT("Bad"), UBlackboardKeyType::StaticClass());
			});
			TestTrue(TEXT("abstract class raised about the key type"), RaisedAbstract.Contains(TEXT("concrete")));
			const FString RaisedHidden = CaptureRaise([Blackboard]()
			{
				AddLiveKey(Blackboard, TEXT("Bad"), UBlackboardKeyType_NativeEnum::StaticClass());
			});
			TestTrue(TEXT("a key type the editor does not offer raised"), RaisedHidden.Contains(TEXT("not offered")));

			const FString RaisedNull = CaptureRaise([Blackboard]()
			{
				AddLiveKey(Blackboard, TEXT("Bad"), nullptr);
			});
			TestTrue(TEXT("null class raised about the key type"), RaisedNull.Contains(TEXT("concrete")));
			TestEqual(TEXT("nothing added"), Blackboard->Keys.Num(), Initial);
		});

		It(TEXT("raises for a name already in the same blackboard"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Twice"), UBlackboardKeyType_Bool::StaticClass());
			const int32 Count = Blackboard->Keys.Num();

			const FString Raised = CaptureRaise([Blackboard]()
			{
				AddLiveKey(Blackboard, TEXT("Twice"), UBlackboardKeyType_Vector::StaticClass());
			});
			TestTrue(TEXT("raised as a duplicate"), Raised.Contains(TEXT("already exists")));
			TestTrue(TEXT("names the blackboard"), Raised.Contains(Blackboard->GetName()));
			TestEqual(TEXT("nothing added"), Blackboard->Keys.Num(), Count);
		});

		It(TEXT("raises for a name inherited from a parent, naming the parent"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("Shared"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			const int32 Count = Child->Keys.Num();

			const FString Raised = CaptureRaise([Child]()
			{
				AddLiveKey(Child, TEXT("Shared"), UBlackboardKeyType_Bool::StaticClass());
			});
			TestTrue(TEXT("raised as inherited"), Raised.Contains(TEXT("inherited")));
			TestTrue(TEXT("names the parent"), Raised.Contains(Parent->GetName()));
			TestEqual(TEXT("nothing added"), Child->Keys.Num(), Count);
			TestTrue(TEXT("chain still valid"), Child->IsValid());
		});

		It(TEXT("raises for a name a derived blackboard declares, naming it"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			AddLiveKey(Child, TEXT("Own"), UBlackboardKeyType_Bool::StaticClass());
			const int32 Count = Parent->Keys.Num();

			const FString Raised = CaptureRaise([Parent]()
			{
				AddLiveKey(Parent, TEXT("Own"), UBlackboardKeyType_Bool::StaticClass());
			});
			TestTrue(TEXT("raised as declared by a derived blackboard"), Raised.Contains(TEXT("derived")));
			TestTrue(TEXT("names the derived blackboard"), Raised.Contains(Child->GetName()));
			TestEqual(TEXT("nothing added"), Parent->Keys.Num(), Count);
			TestTrue(TEXT("chain still valid"), Child->IsValid());
		});

		It(TEXT("raises for a name an unloaded grandchild blackboard declares, loading it through the asset registry"), [this]()
		{
			UBlackboardData* Root = Sandbox->CreateBlackboard();
			UBlackboardData* Child = Sandbox->CreateBlackboard(Root);
			UBlackboardData* Grandchild = Sandbox->CreateBlackboard(Child);
			AddLiveKey(Grandchild, TEXT("Deep"), UBlackboardKeyType_Bool::StaticClass());
			const FString GrandchildName = Grandchild->GetName();

			if (!TestTrue(TEXT("grandchild saved and unloaded"), SaveAndUnload(*Sandbox, Grandchild, TestTransactions->GetBuffer())))
			{
				return;
			}
			Grandchild = nullptr;
			const int32 Count = Root->Keys.Num();

			const FString Raised = CaptureRaise([Root]()
			{
				AddLiveKey(Root, TEXT("Deep"), UBlackboardKeyType_Bool::StaticClass());
			});
			TestTrue(TEXT("raised as declared by a derived blackboard"), Raised.Contains(TEXT("derived")));
			TestTrue(TEXT("names the grandchild"), Raised.Contains(GrandchildName));
			TestEqual(TEXT("nothing added"), Root->Keys.Num(), Count);
		});

		It(TEXT("raises for a name an unloaded grandchild declares behind an unsaved reparent of its parent"), [this]()
		{
			UBlackboardData* Root = Sandbox->CreateBlackboard();
			UBlackboardData* Elsewhere = Sandbox->CreateBlackboard();
			UBlackboardData* Child = Sandbox->CreateBlackboard(Elsewhere);
			UBlackboardData* Grandchild = Sandbox->CreateBlackboard(Child);
			AddLiveKey(Grandchild, TEXT("Deep"), UBlackboardKeyType_Bool::StaticClass());
			const FString GrandchildName = Grandchild->GetName();
			if (!TestTrue(TEXT("grandchild saved and unloaded"), SaveAndUnload(*Sandbox, Grandchild, TestTransactions->GetBuffer())))
			{
				return;
			}
			Grandchild = nullptr;
			// the registry still records the child under the other blackboard
			Child->Parent = Root;
			Child->UpdateParentKeys();
			const int32 Count = Root->Keys.Num();

			const FString Raised = CaptureRaise([Root]()
			{
				AddLiveKey(Root, TEXT("Deep"), UBlackboardKeyType_Bool::StaticClass());
			});
			TestTrue(TEXT("raised as declared by a derived blackboard"), Raised.Contains(TEXT("derived")));
			TestTrue(TEXT("names the grandchild"), Raised.Contains(GrandchildName));
			TestEqual(TEXT("nothing added"), Root->Keys.Num(), Count);
		});

		It(TEXT("AddKey, CopyKey and SetParent raise before a chain's key count reaches FBlackboard::InvalidKey"), [this]()
		{
			const int32 InvalidKey = static_cast<int32>(FBlackboard::InvalidKey);
			// raw entries, as adding each through the subsystem would walk the asset registry per key
			const auto FillTo = [](UBlackboardData& Asset, int32 NumKeys)
			{
				while (Asset.GetNumKeys() < NumKeys)
				{
					Asset.Keys.AddDefaulted_GetRef().EntryName = FName(TEXT("Filler"), Asset.Keys.Num());
				}
			};
			UBlackboardData* Source = Sandbox->CreateBlackboard();
			AddLiveKey(Source, TEXT("Extra"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Full = Sandbox->CreateBlackboard();
			FillTo(*Full, InvalidKey - 1);

			FString Raised = CaptureRaise([Full]()
			{
				AddLiveKey(Full, TEXT("Extra"), UBlackboardKeyType_Bool::StaticClass());
			});
			TestTrue(TEXT("AddKey at the limit raised"), Raised.Contains(TEXT("at most")) && Raised.Contains(Full->GetName()));
			Raised = CaptureRaise([Source, Full]()
			{
				CopyLiveKey(Source, TEXT("Extra"), Full);
			});
			TestTrue(TEXT("CopyKey at the limit raised"), Raised.Contains(TEXT("at most")));
			TestEqual(TEXT("nothing added"), Full->GetNumKeys(), InvalidKey - 1);

			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			FillTo(*Child, InvalidKey - 1);
			const int32 ParentCount = Parent->Keys.Num();
			Raised = CaptureRaise([Parent]()
			{
				AddLiveKey(Parent, TEXT("Extra"), UBlackboardKeyType_Bool::StaticClass());
			});
			TestTrue(TEXT("AddKey on a parent raised naming the derived blackboard at the limit")
				, Raised.Contains(TEXT("at most")) && Raised.Contains(Child->GetName()));
			TestEqual(TEXT("nothing added to the parent"), Parent->Keys.Num(), ParentCount);

			Raised = CaptureRaise([Full, Source]()
			{
				UBlackboardEditingSubsystem::SetParent(Full, Source);
			});
			TestTrue(TEXT("SetParent onto a parent whose keys reach the limit raised"), Raised.Contains(TEXT("at most")));
			TestNull(TEXT("parent unchanged"), Full->Parent.Get());

			Raised = CaptureRaise([Source]()
			{
				AddLiveKey(Source, TEXT("Fits"), UBlackboardKeyType_Bool::StaticClass());
			});
			TestTrue(TEXT("a blackboard below the limit takes a key"), Raised.IsEmpty());

			// the parent change drops the blackboard's own keys the new chain declares (the SelfActor key while the AI system adds one),
			// so a chain landing exactly one below the limit is accepted
			UBlackboardData* AtLimit = Sandbox->CreateBlackboard();
			const int32 Dropped = Algo::CountIf(AtLimit->Keys, [Source](const FBlackboardEntry& Entry)
			{
				return Source->FindKeyOwner(Entry.EntryName) != nullptr;
			});
			FillTo(*AtLimit, InvalidKey - 1 - Source->GetNumKeys() + Dropped);
			Raised = CaptureRaise([AtLimit, Source]()
			{
				UBlackboardEditingSubsystem::SetParent(AtLimit, Source);
			});
			TestTrue(TEXT("SetParent landing one below the limit raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("parent set"), AtLimit->Parent.Get(), Source);
			TestEqual(TEXT("chain holds the most keys it may"), AtLimit->GetNumKeys(), InvalidKey - 1);
		});

		It(TEXT("broadcasts OnBlackboardDataChanged for a loaded derived blackboard, which blackboard selectors refresh on"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			int32 ChildChanges = 0;
			const FDelegateHandle Handle = UBlackboardData::OnBlackboardDataChanged.AddLambda([Child, &ChildChanges](UBlackboardData* Asset)
			{
				ChildChanges += (Asset == Child) ? 1 : 0;
			});
			ON_SCOPE_EXIT
			{
				UBlackboardData::OnBlackboardDataChanged.Remove(Handle);
			};

			AddLiveKey(Parent, TEXT("FromParent"), UBlackboardKeyType_Bool::StaticClass());
			TestEqual(TEXT("the derived blackboard's change broadcast once"), ChildChanges, 1);
		});

		It(TEXT("propagates a parent key to a loaded derived blackboard"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			AddLiveKey(Parent, TEXT("FromParent"), UBlackboardKeyType_Bool::StaticClass());

			TestTrue(TEXT("child resolves the parent key"), Child->GetKeyID(TEXT("FromParent")) != FBlackboard::InvalidKey);
			TestEqual(TEXT("child's first key ID follows the parent"), static_cast<int32>(Child->GetFirstKeyID()), Parent->GetNumKeys());
			TestEqual(TEXT("child's owner for the key is the parent"), UBlackboardEditingSubsystem::GetKeyOwner(Child, TEXT("FromParent")), Parent);
		});
	});

	Describe(TEXT("SetEnumKeyType"), [this]()
	{
		It(TEXT("sets a C++ enum with its name and resets the default, and undoes"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Enum* Key = Cast<UBlackboardKeyType_Enum>(
				AddLiveKey(Blackboard, TEXT("Result"), UBlackboardKeyType_Enum::StaticClass()));
			if (!TestNotNull(TEXT("enum key added"), Key))
			{
				return;
			}
			Key->DefaultValue = 3;
			TestTransactions->GetBuffer().Reset(NSLOCTEXT("BlackboardEditingSubsystemTest", "UndoSetEnumKeyType", "Clear before the undo check"));

			const FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Result"), StaticEnum<EBTNodeResult::Type>());
			});
			TestTrue(TEXT("raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("enum set"), Key->EnumType.Get(), static_cast<UEnum*>(StaticEnum<EBTNodeResult::Type>()));
			TestEqual(TEXT("name recorded"), Key->EnumName, FString(TEXT("EBTNodeResult")));
			TestTrue(TEXT("name marked valid"), Key->bIsEnumNameValid != 0);
			TestEqual(TEXT("default reset"), int32(Key->DefaultValue), 0);
			TestEqual(TEXT("enum read back"), UBlackboardEditingSubsystem::GetEnumKeyType(Blackboard, TEXT("Result")), Key->EnumType.Get());
			TestEqual(TEXT("default read back as its entry")
				, UBlackboardEditingSubsystem::GetEnumKeyDefaultValue(Blackboard, TEXT("Result")), FName(TEXT("EBTNodeResult::Succeeded")));

			TestTrue(TEXT("undo succeeded"), GEditor->UndoTransaction());
			TestNull(TEXT("enum undone"), Key->EnumType.Get());
			TestTrue(TEXT("name undone"), Key->EnumName.IsEmpty());
			TestEqual(TEXT("default undone"), int32(Key->DefaultValue), 3);
			TestNull(TEXT("no enum read back"), UBlackboardEditingSubsystem::GetEnumKeyType(Blackboard, TEXT("Result")));
			TestEqual(TEXT("no entry read back without an enum")
				, UBlackboardEditingSubsystem::GetEnumKeyDefaultValue(Blackboard, TEXT("Result")), FName());
		});

		It(TEXT("sets a user-defined enum without a name"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Enum* Key = Cast<UBlackboardKeyType_Enum>(
				AddLiveKey(Blackboard, TEXT("Mood"), UBlackboardKeyType_Enum::StaticClass()));
			UUserDefinedEnum* Mood = MakeEnum<UUserDefinedEnum>(TEXT("E_Mood"), {{TEXT("Calm"), 0}, {TEXT("Angry"), 1}}
				, Sandbox->CreateAssetPackage(TEXT("E_Mood")));
			if (!TestNotNull(TEXT("enum key added"), Key))
			{
				return;
			}

			const FString Raised = CaptureRaise([Blackboard, Mood]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Mood"), Mood);
			});
			TestTrue(TEXT("raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("enum set"), Key->EnumType.Get(), static_cast<UEnum*>(Mood));
			TestTrue(TEXT("no name recorded"), Key->EnumName.IsEmpty());
			TestFalse(TEXT("name not marked valid"), Key->bIsEnumNameValid != 0);
		});

		It(TEXT("raises naming the entries an Enum key cannot hold, and leaves the key unchanged"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Enum* Key = Cast<UBlackboardKeyType_Enum>(
				AddLiveKey(Blackboard, TEXT("Wide"), UBlackboardKeyType_Enum::StaticClass()));
			UEnum* Wide = MakeEnum(TEXT("EBlackboardEditingSpecWide"), {{TEXT("Narrow"), 1}, {TEXT("Huge"), 300}, {TEXT("Negative"), -1}});
			if (!TestNotNull(TEXT("enum key added"), Key))
			{
				return;
			}

			const FString Raised = CaptureRaise([Blackboard, Wide]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Wide"), Wide);
			});
			TestTrue(TEXT("raised as out of range"), Raised.Contains(TEXT("outside the range")));
			TestTrue(TEXT("names the entries"), Raised.Contains(TEXT("Huge (300)")) && Raised.Contains(TEXT("Negative (-1)")));
			TestFalse(TEXT("does not name the entry that fits"), Raised.Contains(TEXT("Narrow")));
			TestNull(TEXT("key unchanged"), Key->EnumType.Get());

			const FString RaisedByName = CaptureRaise([Blackboard, Wide]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyTypeByName(Blackboard, TEXT("Wide"), Wide->GetName());
			});
			TestTrue(TEXT("by name raised as out of range"), RaisedByName.Contains(TEXT("Huge (300)")));
			TestNull(TEXT("key still unchanged"), Key->EnumType.Get());
		});

		It(TEXT("sets an enum by name, and raises for an unknown name leaving the key unchanged"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Enum* Key = Cast<UBlackboardKeyType_Enum>(
				AddLiveKey(Blackboard, TEXT("Result"), UBlackboardKeyType_Enum::StaticClass()));
			if (!TestNotNull(TEXT("enum key added"), Key))
			{
				return;
			}

			const FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyTypeByName(Blackboard, TEXT("Result"), TEXT("EBTNodeResult"));
			});
			TestTrue(TEXT("raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("enum set"), Key->EnumType.Get(), static_cast<UEnum*>(StaticEnum<EBTNodeResult::Type>()));
			TestEqual(TEXT("name recorded as given"), Key->EnumName, FString(TEXT("EBTNodeResult")));

			const FString RaisedUnknown = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyTypeByName(Blackboard, TEXT("Result"), TEXT("ENoSuchEnum"));
			});
			TestTrue(TEXT("raised as not found"), RaisedUnknown.Contains(TEXT("ENoSuchEnum")) && RaisedUnknown.Contains(TEXT("found")));
			TestEqual(TEXT("enum kept"), Key->EnumType.Get(), static_cast<UEnum*>(StaticEnum<EBTNodeResult::Type>()));
			TestEqual(TEXT("name kept"), Key->EnumName, FString(TEXT("EBTNodeResult")));

			const FString RaisedPath = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyTypeByName(Blackboard, TEXT("Result"), StaticEnum<EBTNodeResult::Type>()->GetPathName());
			});
			TestTrue(TEXT("full path raised nothing"), RaisedPath.IsEmpty());
			TestEqual(TEXT("name recorded, not the path"), Key->EnumName, FString(TEXT("EBTNodeResult")));
		});

		It(TEXT("raises for a null enum, a key of another type, an inherited key, an unknown key and a null blackboard"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			UBlackboardKeyType* InheritedKey = AddLiveKey(Parent, TEXT("Inherited"), UBlackboardKeyType_Enum::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard(Parent);
			UBlackboardKeyType* FlagKey = AddLiveKey(Blackboard, TEXT("Flag"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardKeyType* ResultKey = AddLiveKey(Blackboard, TEXT("Result"), UBlackboardKeyType_Enum::StaticClass());
			if (!TestNotNull(TEXT("inherited key added"), InheritedKey) || !TestNotNull(TEXT("bool key added"), FlagKey)
				|| !TestNotNull(TEXT("enum key added"), ResultKey))
			{
				return;
			}
			UEnum* Enum = StaticEnum<EBTNodeResult::Type>();

			FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Result"), nullptr);
			});
			TestTrue(TEXT("null enum raised"), Raised.Contains(TEXT("enum is required")));

			Raised = CaptureRaise([Blackboard, Enum]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Flag"), Enum);
			});
			TestTrue(TEXT("bool key raised naming its type"), Raised.Contains(TEXT("BlackboardKeyType_Bool")) && Raised.Contains(TEXT("not a")));

			Raised = CaptureRaise([Blackboard, Enum]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Inherited"), Enum);
			});
			TestTrue(TEXT("inherited key raised naming the parent"), Raised.Contains(TEXT("inherited")) && Raised.Contains(Parent->GetName()));

			Raised = CaptureRaise([Blackboard, Enum]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Missing"), Enum);
			});
			TestTrue(TEXT("unknown key raised listing the keys"), Raised.Contains(TEXT("not found")) && Raised.Contains(TEXT("Result")));

			Raised = CaptureRaise([Enum]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyType(nullptr, TEXT("Result"), Enum);
			});
			TestTrue(TEXT("null blackboard raised"), Raised.Contains(TEXT("Blackboard is null")));

			Raised = CaptureRaise([]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyTypeByName(nullptr, TEXT("Result"), TEXT("EBTNodeResult"));
			});
			TestTrue(TEXT("by name: null blackboard raised"), Raised.Contains(TEXT("Blackboard is null")));
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyTypeByName(Blackboard, TEXT("Flag"), TEXT("EBTNodeResult"));
			});
			TestTrue(TEXT("by name: bool key raised"), Raised.Contains(TEXT("BlackboardKeyType_Bool")));
			Raised = CaptureRaise([]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(nullptr, TEXT("Result"), TEXT("Failed"));
			});
			TestTrue(TEXT("default: null blackboard raised"), Raised.Contains(TEXT("Blackboard is null")));
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Blackboard, TEXT("Flag"), TEXT("Failed"));
			});
			TestTrue(TEXT("default: bool key raised"), Raised.Contains(TEXT("BlackboardKeyType_Bool")));
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::GetEnumKeyType(Blackboard, TEXT("Flag"));
			});
			TestTrue(TEXT("reading a bool key as an Enum key raised"), Raised.Contains(TEXT("BlackboardKeyType_Bool")));
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::GetEnumKeyDefaultValue(Blackboard, TEXT("Flag"));
			});
			TestTrue(TEXT("reading a bool key's enum default raised"), Raised.Contains(TEXT("BlackboardKeyType_Bool")));
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::GetEnumKeyType(Blackboard, TEXT("Missing"));
			});
			TestTrue(TEXT("GetEnumKeyType: unknown key raised"), Raised.Contains(TEXT("not found")));
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::GetEnumKeyDefaultValue(Blackboard, TEXT("Missing"));
			});
			TestTrue(TEXT("GetEnumKeyDefaultValue: unknown key raised"), Raised.Contains(TEXT("not found")));
			Raised = CaptureRaise([]()
			{
				UBlackboardEditingSubsystem::GetEnumKeyType(nullptr, TEXT("Result"));
			});
			TestTrue(TEXT("GetEnumKeyType: null blackboard raised"), Raised.Contains(TEXT("Blackboard is null")));
			Raised = CaptureRaise([]()
			{
				UBlackboardEditingSubsystem::GetEnumKeyDefaultValue(nullptr, TEXT("Result"));
			});
			TestTrue(TEXT("GetEnumKeyDefaultValue: null blackboard raised"), Raised.Contains(TEXT("Blackboard is null")));

			UBlackboardEditingSubsystem::SetEnumKeyType(Parent, TEXT("Inherited"), Enum);
			UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Parent, TEXT("Inherited"), TEXT("Failed"));
			Raised = CaptureRaise([this, Blackboard, Enum]()
			{
				TestEqual(TEXT("inherited enum read through the child")
					, UBlackboardEditingSubsystem::GetEnumKeyType(Blackboard, TEXT("Inherited")), Enum);
				TestEqual(TEXT("inherited default read through the child")
					, UBlackboardEditingSubsystem::GetEnumKeyDefaultValue(Blackboard, TEXT("Inherited")), FName(TEXT("EBTNodeResult::Failed")));
			});
			TestTrue(TEXT("reading an inherited key raised nothing"), Raised.IsEmpty());
		});

		It(TEXT("raises for a read-only blackboard before any change"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Enum* Key = Cast<UBlackboardKeyType_Enum>(
				AddLiveKey(Blackboard, TEXT("Result"), UBlackboardKeyType_Enum::StaticClass()));
			if (!TestNotNull(TEXT("enum key added"), Key))
			{
				return;
			}

			FString Raised;
			{
				FScopedReadOnlyFolder ReadOnly(Sandbox->Folder());
				Raised = CaptureRaise([Blackboard]()
				{
					UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Result"), StaticEnum<EBTNodeResult::Type>());
				});
			}
			TestTrue(TEXT("raised as read-only"), Raised.Contains(TEXT("read-only")));
			TestNull(TEXT("key unchanged"), Key->EnumType.Get());
		});

		It(TEXT("the by-name and default setters raise for an unknown key, an inherited key and a read-only blackboard"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			UBlackboardKeyType* Inherited = AddLiveKey(Parent, TEXT("Inherited"), UBlackboardKeyType_Enum::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard(Parent);
			UBlackboardKeyType* Own = AddLiveKey(Blackboard, TEXT("Result"), UBlackboardKeyType_Enum::StaticClass());
			if (!TestNotNull(TEXT("inherited key added"), Inherited) || !TestNotNull(TEXT("own key added"), Own))
			{
				return;
			}
			UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Result"), StaticEnum<EBTNodeResult::Type>());

			using FCall = TFunction<void(UBlackboardData*, FName)>;
			const TPair<const TCHAR*, FCall> Calls[] =
			{
				{ TEXT("SetEnumKeyTypeByName"), [](UBlackboardData* BB, FName Key)
					{
						UBlackboardEditingSubsystem::SetEnumKeyTypeByName(BB, Key, TEXT("EBTNodeResult"));
					} },
				{ TEXT("SetEnumKeyDefaultValue"), [](UBlackboardData* BB, FName Key)
					{
						UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(BB, Key, TEXT("Failed"));
					} },
			};
			for (const TPair<const TCHAR*, FCall>& Call : Calls)
			{
				FString Raised = CaptureRaise([&Call, Blackboard]() { Call.Value(Blackboard, TEXT("Missing")); });
				TestTrue(FString::Printf(TEXT("%s: unknown key raised listing the keys"), Call.Key)
					, Raised.Contains(TEXT("not found")) && Raised.Contains(TEXT("Result")));
				Raised = CaptureRaise([&Call, Blackboard]() { Call.Value(Blackboard, TEXT("Inherited")); });
				TestTrue(FString::Printf(TEXT("%s: inherited key raised naming the parent"), Call.Key)
					, Raised.Contains(TEXT("inherited")) && Raised.Contains(Parent->GetName()));
				{
					FScopedReadOnlyFolder ReadOnly(Sandbox->Folder());
					Raised = CaptureRaise([&Call, Blackboard]() { Call.Value(Blackboard, TEXT("Result")); });
				}
				TestTrue(FString::Printf(TEXT("%s: read-only raised before any change"), Call.Key), Raised.Contains(TEXT("read-only")));
			}
			TestNull(TEXT("inherited key unchanged"), CastChecked<UBlackboardKeyType_Enum>(Inherited)->EnumType.Get());
			TestEqual(TEXT("own default unchanged"), int32(CastChecked<UBlackboardKeyType_Enum>(Own)->DefaultValue), 0);
		});

		It(TEXT("sets the default by entry name, and raises for an unknown entry listing the entries"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Enum* Key = Cast<UBlackboardKeyType_Enum>(
				AddLiveKey(Blackboard, TEXT("Result"), UBlackboardKeyType_Enum::StaticClass()));
			if (!TestNotNull(TEXT("enum key added"), Key))
			{
				return;
			}

			FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Blackboard, TEXT("Result"), TEXT("Failed"));
			});
			TestTrue(TEXT("no enum yet raised"), Raised.Contains(TEXT("holds no enum")));

			UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Result"), StaticEnum<EBTNodeResult::Type>());
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Blackboard, TEXT("Result"), TEXT("Failed"));
			});
			TestTrue(TEXT("short entry name raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("default set"), int32(Key->DefaultValue), int32(EBTNodeResult::Failed));

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Blackboard, TEXT("Result"), TEXT("EBTNodeResult::Aborted"));
			});
			TestTrue(TEXT("qualified entry name raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("default set again"), int32(Key->DefaultValue), int32(EBTNodeResult::Aborted));
			TestEqual(TEXT("default read back as its entry")
				, UBlackboardEditingSubsystem::GetEnumKeyDefaultValue(Blackboard, TEXT("Result")), FName(TEXT("EBTNodeResult::Aborted")));

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Blackboard, TEXT("Result"), TEXT("Shrugged"));
			});
			TestTrue(TEXT("unknown entry raised"), Raised.Contains(TEXT("no entry 'Shrugged'")));
			TestTrue(TEXT("lists the entries"), Raised.Contains(TEXT("Succeeded")) && Raised.Contains(TEXT("InProgress")));
			TestFalse(TEXT("without the internal MAX entry"), Raised.Contains(TEXT("MAX")));
			TestEqual(TEXT("default kept"), int32(Key->DefaultValue), int32(EBTNodeResult::Aborted));

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Blackboard, TEXT("Result"), TEXT("EBTNodeResult_MAX"));
			});
			TestTrue(TEXT("the MAX entry raised"), Raised.Contains(TEXT("no entry")));

			// an enum that was never validated, as an old asset can carry: the entry exists but its value does not fit
			Key->EnumType = MakeEnum(TEXT("EBlackboardEditingSpecWide"), {{TEXT("Narrow"), 1}, {TEXT("Huge"), 300}});
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Blackboard, TEXT("Result"), TEXT("Huge"));
			});
			TestTrue(TEXT("an entry the key cannot hold raised"), Raised.Contains(TEXT("outside the range")) && Raised.Contains(TEXT("300")));
			TestEqual(TEXT("default kept"), int32(Key->DefaultValue), int32(EBTNodeResult::Aborted));
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Blackboard, TEXT("Result"), TEXT("Narrow"));
			});
			TestTrue(TEXT("an entry that fits raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("default set from the unvalidated enum"), int32(Key->DefaultValue), 1);
		});

		It(TEXT("raises for an entry hidden from the editor's enum pickers, and lists the entries without it"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Enum* Key = Cast<UBlackboardKeyType_Enum>(
				AddLiveKey(Blackboard, TEXT("Result"), UBlackboardKeyType_Enum::StaticClass()));
			UEnum* Enum = MakeEnum(TEXT("EBlackboardEditingSpecHidden"), {{TEXT("Shown"), 0}, {TEXT("Secret"), 1}, {TEXT("Last"), 2}}
				, Sandbox->CreateAssetPackage(TEXT("EHidden")));
			Enum->SetMetaData(TEXT("Hidden"), TEXT(""), /*NameIndex*/ 1);
			UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Result"), Enum);
			UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Blackboard, TEXT("Result"), TEXT("Last"));
			if (!TestNotNull(TEXT("enum key added"), Key) || !TestEqual(TEXT("default set to a shown entry"), int32(Key->DefaultValue), 2))
			{
				return;
			}

			FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Blackboard, TEXT("Result"), TEXT("Secret"));
			});
			TestTrue(TEXT("hidden entry raised"), Raised.Contains(TEXT("'Secret'")) && Raised.Contains(TEXT("hidden")));
			const FString Listed = Raised.RightChop(Raised.Find(TEXT("Its entries:")));
			TestTrue(TEXT("lists the shown entries"), Listed.Contains(TEXT("Shown, Last")));
			TestFalse(TEXT("leaves the hidden entry out of the list"), Listed.Contains(TEXT("Secret")));
			TestEqual(TEXT("default kept"), int32(Key->DefaultValue), 2);

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Blackboard, TEXT("Result"), TEXT("Missing"));
			});
			TestTrue(TEXT("unknown entry lists the shown entries only"), Raised.EndsWith(TEXT("Its entries: Shown, Last.")));
		});

		It(TEXT("an EnumType edit on the key type object drops an enum the key cannot hold and resets the default, without a dialog"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Enum* Key = Cast<UBlackboardKeyType_Enum>(
				AddLiveKey(Blackboard, TEXT("Wide"), UBlackboardKeyType_Enum::StaticClass()));
			UEnum* Wide = MakeEnum(TEXT("EBlackboardEditingSpecWide"), {{TEXT("Narrow"), 1}, {TEXT("Huge"), 300}});
			if (!TestNotNull(TEXT("enum key added"), Key))
			{
				return;
			}
			// the editor's asset picker and a raw property write end here; the reason is logged, no dialog opens on this path
			AddExpectedErrorPlain(TEXT("Huge (300)"), EAutomationExpectedErrorFlags::Contains, 1);
			Key->DefaultValue = 1;
			Key->EnumType = Wide;
			FPropertyChangedEvent Changed(
				FindFieldChecked<FProperty>(UBlackboardKeyType_Enum::StaticClass(), GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Enum, EnumType)));
			UObject* KeyObject = Key;
			KeyObject->PostEditChangeProperty(Changed);
			TestNull(TEXT("enum dropped"), Key->EnumType.Get());
			TestEqual(TEXT("default reset"), int32(Key->DefaultValue), 0);

			Key->EnumType = StaticEnum<EBTNodeResult::Type>();
			Key->DefaultValue = 2;
			KeyObject->PostEditChangeProperty(Changed);
			TestEqual(TEXT("enum that fits kept"), Key->EnumType.Get(), static_cast<UEnum*>(StaticEnum<EBTNodeResult::Type>()));
			TestEqual(TEXT("default reset for the new enum"), int32(Key->DefaultValue), 0);
		});

		It(TEXT("an EnumName edit on the key type object resets the default when the enum changes, and clears the enum for an unknown name"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Enum* Key = Cast<UBlackboardKeyType_Enum>(
				AddLiveKey(Blackboard, TEXT("Result"), UBlackboardKeyType_Enum::StaticClass()));
			UEnum* Small = MakeEnum(TEXT("EBlackboardEditingSpecSmall"), {{TEXT("Low"), 0}, {TEXT("High"), 1}});
			if (!TestNotNull(TEXT("enum key added"), Key))
			{
				return;
			}
			UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Result"), StaticEnum<EBTNodeResult::Type>());
			UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(Blackboard, TEXT("Result"), TEXT("Aborted"));
			TestEqual(TEXT("default set for the initial enum"), int32(Key->DefaultValue), int32(EBTNodeResult::Aborted));
			TestTrue(TEXT("the default is past the new enum's entries"), int32(Key->DefaultValue) >= Small->NumEnums());

			// the details panel's Enum Name field: the write, then PostEditChangeProperty on EnumName; path names keep the lookup quiet
			FPropertyChangedEvent Changed(
				FindFieldChecked<FProperty>(UBlackboardKeyType_Enum::StaticClass(), GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Enum, EnumName)));
			UObject* KeyObject = Key;
			Key->EnumName = Small->GetPathName();
			KeyObject->PostEditChangeProperty(Changed);
			TestEqual(TEXT("enum resolved from the name"), Key->EnumType.Get(), Small);
			TestEqual(TEXT("default reset for the new enum"), int32(Key->DefaultValue), 0);
			TestEqual(TEXT("the getter names the new enum's first entry")
				, UBlackboardEditingSubsystem::GetEnumKeyDefaultValue(Blackboard, TEXT("Result")), Small->GetNameByIndex(0));

			// a default the new enum could hold is reset as well, as on an EnumType edit
			Key->DefaultValue = 1;
			Key->EnumName = StaticEnum<EBTNodeResult::Type>()->GetPathName();
			KeyObject->PostEditChangeProperty(Changed);
			TestEqual(TEXT("enum resolved from the path"), Key->EnumType.Get(), static_cast<UEnum*>(StaticEnum<EBTNodeResult::Type>()));
			TestEqual(TEXT("in-range default reset too"), int32(Key->DefaultValue), 0);

			// another spelling of the enum the key already holds is no enum change
			Key->DefaultValue = 1;
			Key->EnumName = StaticEnum<EBTNodeResult::Type>()->GetPathName().ToLower();
			KeyObject->PostEditChangeProperty(Changed);
			TestEqual(TEXT("same enum from a respelled path"), Key->EnumType.Get(), static_cast<UEnum*>(StaticEnum<EBTNodeResult::Type>()));
			TestEqual(TEXT("default kept for the same enum"), int32(Key->DefaultValue), 1);

			Key->DefaultValue = 1;
			Key->EnumName = TEXT("/Script/AIModule.EBlackboardEditingSpecNoSuchEnum");
			KeyObject->PostEditChangeProperty(Changed);
			TestNull(TEXT("unknown name leaves no enum"), Key->EnumType.Get());
			TestEqual(TEXT("default cleared with the enum"), int32(Key->DefaultValue), 0);
		});

		// Python specs register only while Python can run commands
		if (IsPythonLoaded())
		{
			It(TEXT("refuses the raw enum_type, enum_name and default_value writes from Python"), [this]()
			{
				UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
				UBlackboardKeyType* Key = AddLiveKey(Blackboard, TEXT("Result"), UBlackboardKeyType_Enum::StaticClass());
				if (!TestNotNull(TEXT("enum key added"), Key))
				{
					return;
				}
				TestEqual(TEXT("GetEnumKeyType answers from Python")
					, PythonVerdict(TEXT("assert unreal.BlackboardEditingSubsystem.get_enum_key_type(bb, 'Result') is None"), *Blackboard)
					, FString(TEXT("accepted")));

				// the same write on a key type that does not hide default_value is accepted, so a refusal below is the hiding, not the value
				UBlackboardKeyType* Vector = AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass());
				if (!TestNotNull(TEXT("vector key added"), Vector))
				{
					return;
				}
				TestEqual(TEXT("a Vector key's default_value write is accepted")
					, PythonVerdict(FString::Printf(
						TEXT("unreal.find_object(None, '%s').set_editor_property('default_value', unreal.Vector(1, 2, 3))")
						, *Vector->GetPathName()), *Blackboard)
					, FString(TEXT("accepted")));

				// values each field would accept if it were exported
				const TPair<const TCHAR*, const TCHAR*> Writes[] =
				{
					{ TEXT("enum_type"), TEXT("unreal.find_object(None, '/Script/AIModule.EBTNodeResult')") },
					{ TEXT("enum_name"), TEXT("'EBTNodeResult'") },
					{ TEXT("default_value"), TEXT("1") },
				};
				for (const TPair<const TCHAR*, const TCHAR*>& Write : Writes)
				{
					const FString Statement = FString::Printf(
						TEXT("unreal.find_object(None, '%s').set_editor_property('%s', %s)"), *Key->GetPathName(), Write.Key, Write.Value);
					TestEqual(FString::Printf(TEXT("'%s' write refused"), Write.Key)
						, PythonVerdict(Statement, *Blackboard), FString(TEXT("refused")));
				}
				const UBlackboardKeyType_Enum* EnumKey = CastChecked<UBlackboardKeyType_Enum>(Key);
				TestNull(TEXT("enum untouched"), EnumKey->EnumType.Get());
				TestTrue(TEXT("name untouched"), EnumKey->EnumName.IsEmpty());
				TestEqual(TEXT("default untouched"), int32(EnumKey->DefaultValue), 0);
			});
		}
	});

	Describe(TEXT("Key default values"), [this]()
	{
		It(TEXT("a Vector key's default value can be enabled and set through the property access path"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Vector* Key = Cast<UBlackboardKeyType_Vector>(
				AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
			if (!TestNotNull(TEXT("vector key added"), Key))
			{
				return;
			}
			TestFalse(TEXT("default off before"), Key->bUseDefaultValue);

			const EPropertyAccessResultFlags ToggleResult = SetEditorProperty(*Key
				, GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Vector, bUseDefaultValue)
				, true);
			TestTrue(TEXT("toggle write accepted"), ToggleResult == EPropertyAccessResultFlags::Success);
			const EPropertyAccessResultFlags ValueResult = SetEditorProperty(*Key
				, GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Vector, DefaultValue)
				, FVector(4.0, 5.0, 6.0));
			TestTrue(TEXT("value write accepted"), ValueResult == EPropertyAccessResultFlags::Success);
			TestTrue(TEXT("default on"), Key->bUseDefaultValue);
			TestEqual(TEXT("default value stored"), Key->DefaultValue, FVector(4.0, 5.0, 6.0));
		});

		// Python specs register only while Python can run commands
		if (IsPythonLoaded())
		{
			It(TEXT("a Vector and a Rotator key's default value can be enabled and set from Python through the setters"), [this]()
			{
				UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
				UBlackboardKeyType_Vector* Vector = Cast<UBlackboardKeyType_Vector>(
					AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
				UBlackboardKeyType_Rotator* Rotator = Cast<UBlackboardKeyType_Rotator>(
					AddLiveKey(Blackboard, TEXT("Facing"), UBlackboardKeyType_Rotator::StaticClass()));
				if (!TestNotNull(TEXT("vector key added"), Vector) || !TestNotNull(TEXT("rotator key added"), Rotator))
				{
					return;
				}

				TestEqual(TEXT("vector default set")
					, PythonVerdict(TEXT("unreal.BlackboardEditingSubsystem.set_vector_key_default_value(bb, 'Spot', unreal.Vector(4, 5, 6))")
						, *Blackboard)
					, FString(TEXT("accepted")));
				TestTrue(TEXT("vector default on"), Vector->bUseDefaultValue);
				TestEqual(TEXT("vector default stored"), Vector->DefaultValue, FVector(4.0, 5.0, 6.0));

				TestEqual(TEXT("rotator default set")
					, PythonVerdict(TEXT("unreal.BlackboardEditingSubsystem.set_rotator_key_default_value(")
						TEXT("bb, 'Facing', unreal.Rotator(roll=10, pitch=20, yaw=30))")
						, *Blackboard)
					, FString(TEXT("accepted")));
				TestTrue(TEXT("rotator default on"), Rotator->bUseDefaultValue);
				TestEqual(TEXT("rotator default stored"), Rotator->DefaultValue, FRotator(20.0, 30.0, 10.0));
			});
		}

		It(TEXT("a Rotator key's default value can be enabled and set through the property access path, and CopyKey keeps it"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Rotator* Key = Cast<UBlackboardKeyType_Rotator>(
				AddLiveKey(Blackboard, TEXT("Facing"), UBlackboardKeyType_Rotator::StaticClass()));
			if (!TestNotNull(TEXT("rotator key added"), Key))
			{
				return;
			}

			TestFalse(TEXT("default off before"), Key->bUseDefaultValue);
			const EPropertyAccessResultFlags ToggleResult = SetEditorProperty(*Key
				, GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Rotator, bUseDefaultValue)
				, true);
			TestTrue(TEXT("toggle write accepted"), ToggleResult == EPropertyAccessResultFlags::Success);
			const EPropertyAccessResultFlags ValueResult = SetEditorProperty(*Key
				, GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Rotator, DefaultValue)
				, FRotator(10.0, 20.0, 30.0));
			TestTrue(TEXT("value write accepted"), ValueResult == EPropertyAccessResultFlags::Success);

			const UBlackboardKeyType_Rotator* Copy = Cast<UBlackboardKeyType_Rotator>(
				CopyLiveKey(Blackboard, TEXT("Facing"), Blackboard, TEXT("FacingCopy")));
			if (!TestNotNull(TEXT("copy is a Rotator key"), Copy))
			{
				return;
			}
			TestTrue(TEXT("copy keeps the default flag"), Copy->bUseDefaultValue);
			TestEqual(TEXT("copy keeps the default value"), Copy->DefaultValue, FRotator(10.0, 20.0, 30.0));
		});
	});

	Describe(TEXT("CopyKey"), [this]()
	{
		It(TEXT("duplicates a key within an asset, keeping a Vector default and an enum type"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Vector* Vector = Cast<UBlackboardKeyType_Vector>(
				AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
			UBlackboardKeyType_Enum* Enum = Cast<UBlackboardKeyType_Enum>(
				AddLiveKey(Blackboard, TEXT("Result"), UBlackboardKeyType_Enum::StaticClass()));
			if (!TestNotNull(TEXT("vector key added"), Vector) || !TestNotNull(TEXT("enum key added"), Enum))
			{
				return;
			}
			const FVector DefaultSpot(1.0, 2.0, 3.0);
			Vector->bUseDefaultValue = true;
			Vector->DefaultValue = DefaultSpot;
			Enum->EnumType = StaticEnum<EBTNodeResult::Type>();

			UBlackboardKeyType* VectorCopy = nullptr;
			UBlackboardKeyType* EnumCopy = nullptr;
			const FString Raised = CaptureRaise([Blackboard, &VectorCopy, &EnumCopy]()
			{
				VectorCopy = CopyLiveKey(Blackboard, TEXT("Spot"), Blackboard, TEXT("SpotCopy"));
				EnumCopy = CopyLiveKey(Blackboard, TEXT("Result"), Blackboard, TEXT("ResultCopy"));
			});
			TestTrue(TEXT("nothing raised"), Raised.IsEmpty());
			const UBlackboardKeyType_Vector* VectorCopyTyped = Cast<UBlackboardKeyType_Vector>(VectorCopy);
			const UBlackboardKeyType_Enum* EnumCopyTyped = Cast<UBlackboardKeyType_Enum>(EnumCopy);
			if (!TestNotNull(TEXT("vector copy is a Vector key"), VectorCopyTyped) || !TestNotNull(TEXT("enum copy is an Enum key"), EnumCopyTyped))
			{
				return;
			}
			TestNotEqual(TEXT("copy is a new object")
				, static_cast<const UBlackboardKeyType*>(VectorCopyTyped), static_cast<const UBlackboardKeyType*>(Vector));
			TestEqual(TEXT("copy owned by the blackboard"), VectorCopyTyped->GetOuter(), static_cast<UObject*>(Blackboard));
			TestTrue(TEXT("vector default flag kept"), VectorCopyTyped->bUseDefaultValue);
			TestEqual(TEXT("vector default kept"), VectorCopyTyped->DefaultValue, DefaultSpot);
			TestEqual(TEXT("enum type kept"), EnumCopyTyped->EnumType.Get(), StaticEnum<EBTNodeResult::Type>());
			TestEqual(TEXT("copy named"), UBlackboardEditingSubsystem::GetKeyOwner(Blackboard, TEXT("SpotCopy")), Blackboard);
		});

		It(TEXT("copies across assets, keeping the name when none is given, including an inherited key"), [this]()
		{
			UBlackboardData* Root = Sandbox->CreateBlackboard();
			AddLiveKey(Root, TEXT("Inherited"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Source = Sandbox->CreateBlackboard(Root);
			UBlackboardKeyType* SourceOwnType = AddLiveKey(
				Source, TEXT("Own"), UBlackboardKeyType_Bool::StaticClass(), /*bInstanceSynced*/ true);
			UBlackboardData* Target = Sandbox->CreateBlackboard();

			UBlackboardKeyType* OwnCopyType = CopyLiveKey(Source, TEXT("Own"), Target);
			CopyLiveKey(Source, TEXT("Inherited"), Target);
			if (TestNotNull(TEXT("own copy has a key type"), OwnCopyType))
			{
				TestNotEqual(TEXT("copy's key type is a new object"), OwnCopyType, SourceOwnType);
				TestEqual(TEXT("copy's key type is owned by the target"), OwnCopyType->GetOuter(), static_cast<UObject*>(Target));
			}
			const TArray<FName> Names = UBlackboardEditingSubsystem::GetKeyNames(Target);
			TestTrue(TEXT("own key copied under its name"), Names.Contains(FName(TEXT("Own"))));
			TestTrue(TEXT("inherited key copied under its name"), Names.Contains(FName(TEXT("Inherited"))));
			const FBlackboardEntry* OwnCopy = Target->GetKey(Target->GetKeyID(TEXT("Own")));
			if (TestNotNull(TEXT("own copy entry found"), OwnCopy))
			{
				TestTrue(TEXT("instance synced flag copied"), OwnCopy->bInstanceSynced != 0);
			}
			TestEqual(TEXT("source untouched"), UBlackboardEditingSubsystem::GetKeyNames(Source).Num(), 1);
		});

		It(TEXT("raises within the same asset without a new name, for a taken name, an unknown key and null blackboards"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("A"), UBlackboardKeyType_Bool::StaticClass());
			AddLiveKey(Blackboard, TEXT("B"), UBlackboardKeyType_Bool::StaticClass());
			const int32 Count = Blackboard->Keys.Num();

			const FString RaisedSame = CaptureRaise([Blackboard]()
			{
				CopyLiveKey(Blackboard, TEXT("A"), Blackboard);
			});
			TestTrue(TEXT("same asset without a name raised"), RaisedSame.Contains(TEXT("needs a NewName")));
			const FString RaisedTaken = CaptureRaise([Blackboard]()
			{
				CopyLiveKey(Blackboard, TEXT("A"), Blackboard, TEXT("B"));
			});
			TestTrue(TEXT("taken name raised"), RaisedTaken.Contains(TEXT("already exists")));
			const FString RaisedUnknown = CaptureRaise([Blackboard]()
			{
				CopyLiveKey(Blackboard, TEXT("Missing"), Blackboard, TEXT("C"));
			});
			TestTrue(TEXT("unknown key raised listing the keys")
				, RaisedUnknown.Contains(TEXT("not found")) && RaisedUnknown.Contains(TEXT("A, B"), ESearchCase::CaseSensitive));
			const FString RaisedNull = CaptureRaise([Blackboard]()
			{
				CopyLiveKey(Blackboard, TEXT("A"), nullptr, TEXT("C"));
			});
			TestTrue(TEXT("null target raised"), RaisedNull.Contains(TEXT("required")));
			const FString RaisedNullSource = CaptureRaise([Blackboard]()
			{
				CopyLiveKey(nullptr, TEXT("A"), Blackboard, TEXT("C"));
			});
			TestTrue(TEXT("null source raised"), RaisedNullSource.Contains(TEXT("required")));
			TestEqual(TEXT("nothing added"), Blackboard->Keys.Num(), Count);
		});

		It(TEXT("raises for a source key without a type"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			// the raw keys path can leave a key typeless
			FBlackboardEntry& Typeless = Blackboard->Keys.AddDefaulted_GetRef();
			Typeless.EntryName = TEXT("Typeless");
			NotifyRawKeysWrite(*Blackboard);
			UBlackboardData* Target = Sandbox->CreateBlackboard();
			const int32 Count = Target->Keys.Num();

			const FString Raised = CaptureRaise([Blackboard, Target]()
			{
				CopyLiveKey(Blackboard, TEXT("Typeless"), Target);
			});
			TestTrue(TEXT("raised about the missing type"), Raised.Contains(TEXT("no type")));
			TestEqual(TEXT("nothing added"), Target->Keys.Num(), Count);
		});

		It(TEXT("raises for a target in a read-only folder, before any change"), [this]()
		{
			UBlackboardData* Source = Sandbox->CreateBlackboard();
			AddLiveKey(Source, TEXT("A"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Target = Sandbox->CreateBlackboard();
			const int32 Count = Target->Keys.Num();
			FString Raised;
			{
				FScopedReadOnlyFolder ReadOnly(Sandbox->Folder());
				Raised = CaptureRaise([Source, Target]()
				{
					CopyLiveKey(Source, TEXT("A"), Target);
				});
			}
			TestTrue(TEXT("raised as read-only"), Raised.Contains(TEXT("read-only")));
			TestEqual(TEXT("nothing added"), Target->Keys.Num(), Count);
		});
	});

	Describe(TEXT("Key settings"), [this]()
	{
		It(TEXT("GetKeys and GetKeyInfo describe own and inherited keys with their owner, GetLiveKeyTypeUnsafe returns the type object"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("FromParent"), UBlackboardKeyType_Float::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard(Parent);
			UBlackboardKeyType* OwnType =
				AddLiveKey(Blackboard, TEXT("Own"), UBlackboardKeyType_Bool::StaticClass(), /*bInstanceSynced*/ true);
			UBlackboardEditingSubsystem::SetKeyDescription(Blackboard, TEXT("Own"), TEXT("What it does"));
			UBlackboardEditingSubsystem::SetKeyCategory(Blackboard, TEXT("Own"), TEXT("Group"));

			const TArray<FBlackboardKeyInfo> OwnOnly = UBlackboardEditingSubsystem::GetKeys(Blackboard);
			TestEqual(TEXT("own keys listed"), OwnOnly.Num(), Blackboard->Keys.Num());
			const auto IsFromParent = [](const FBlackboardKeyInfo& Info) { return Info.Name == TEXT("FromParent"); };
			TestFalse(TEXT("inherited key not listed"), OwnOnly.ContainsByPredicate(IsFromParent));

			const TArray<FBlackboardKeyInfo> All = UBlackboardEditingSubsystem::GetKeys(Blackboard, /*bIncludeInherited*/ true);
			const FBlackboardKeyInfo* Inherited = All.FindByPredicate(IsFromParent);
			TestEqual(TEXT("own and inherited listed"), All.Num(), Blackboard->Keys.Num() + Parent->Keys.Num());
			// the parent may carry the AI system's SelfActor key ahead of FromParent
			TestTrue(TEXT("own first, inherited after"), All.IndexOfByPredicate(IsFromParent) >= Blackboard->Keys.Num());
			if (TestTrue(TEXT("own entries listed"), All.IsValidIndex(Blackboard->Keys.Num() - 1)))
			{
				TestEqual(TEXT("last own entry owned by the blackboard"), All[Blackboard->Keys.Num() - 1].Owner.Get(), Blackboard);
			}
			if (TestNotNull(TEXT("inherited key listed"), Inherited))
			{
				TestEqual(TEXT("inherited key's owner is the parent"), Inherited->Owner.Get(), Parent);
				TestEqual(TEXT("inherited key's type class"), Inherited->KeyType.Get(), UBlackboardKeyType_Float::StaticClass());
			}

			FString Raised;
			FBlackboardKeyInfo Own;
			Raised = CaptureRaise([Blackboard, &Own]()
			{
				Own = UBlackboardEditingSubsystem::GetKeyInfo(Blackboard, TEXT("Own"));
			});
			TestTrue(TEXT("GetKeyInfo raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("name"), Own.Name, FName(TEXT("Own")));
			TestEqual(TEXT("type class"), Own.KeyType.Get(), UBlackboardKeyType_Bool::StaticClass());
			TestTrue(TEXT("instance synced"), Own.bInstanceSynced);
			TestEqual(TEXT("description"), Own.Description, FString(TEXT("What it does")));
			TestEqual(TEXT("category"), Own.Category, FName(TEXT("Group")));
			TestEqual(TEXT("owner"), Own.Owner.Get(), Blackboard);

			TestEqual(TEXT("own type object"), UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, TEXT("Own")), OwnType);
			TestEqual(TEXT("inherited type object")
				, UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, TEXT("FromParent"))
				, UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Parent, TEXT("FromParent")));
			TestNull(TEXT("live accessor answers null for an unknown key")
				, UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, TEXT("Missing")));
			TestNull(TEXT("live accessor answers null for a null blackboard")
				, UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(nullptr, TEXT("Own")));

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::GetKeyInfo(Blackboard, TEXT("Missing"));
			});
			TestTrue(TEXT("unknown key raised listing the keys"), Raised.Contains(TEXT("not found")) && Raised.Contains(TEXT("FromParent")));
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Missing"));
			});
			TestTrue(TEXT("GetKeyType unknown key raised"), Raised.Contains(TEXT("not found")));
		});

		It(TEXT("SetKeyType replaces the type object and the change reaches a derived blackboard, and undoes"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType* Before = AddLiveKey(Blackboard, TEXT("Value"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Child = Sandbox->CreateBlackboard(Blackboard);
			TestTransactions->GetBuffer().Reset(NSLOCTEXT("BlackboardEditingSubsystemTest", "UndoSetKeyType", "Clear before the undo check"));

			UBlackboardKeyType* After = nullptr;
			const FString Raised = CaptureRaise([Blackboard, &After]()
			{
				After = SetLiveKeyType(Blackboard, TEXT("Value"), UBlackboardKeyType_Float::StaticClass());
			});
			TestTrue(TEXT("raised nothing"), Raised.IsEmpty());
			if (!TestNotNull(TEXT("new type object returned"), After))
			{
				return;
			}
			TestTrue(TEXT("of the requested class"), After->IsA<UBlackboardKeyType_Float>());
			TestNotEqual(TEXT("a new object"), After, Before);
			TestEqual(TEXT("owned by the blackboard"), After->GetOuter(), static_cast<UObject*>(Blackboard));
			TestEqual(TEXT("the key's type"), UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, TEXT("Value")), After);
			const FBlackboardEntry* ChildView = Child->ParentKeys.FindByPredicate(
				[](const FBlackboardEntry& Entry) { return Entry.EntryName == TEXT("Value"); });
			if (TestNotNull(TEXT("derived blackboard sees the key"), ChildView))
			{
				TestEqual(TEXT("derived blackboard sees the new type"), ChildView->KeyType.Get(), After);
			}

			TestTrue(TEXT("undo succeeded"), GEditor->UndoTransaction());
			TestEqual(TEXT("type object restored"), UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, TEXT("Value")), Before);

			const FString RaisedAbstract = CaptureRaise([Blackboard]()
			{
				SetLiveKeyType(Blackboard, TEXT("Value"), UBlackboardKeyType::StaticClass());
			});
			TestTrue(TEXT("abstract class raised"), RaisedAbstract.Contains(TEXT("concrete BlackboardKeyType")));
			const FString RaisedNull = CaptureRaise([Blackboard]()
			{
				SetLiveKeyType(Blackboard, TEXT("Value"), nullptr);
			});
			TestTrue(TEXT("null class raised"), RaisedNull.Contains(TEXT("concrete BlackboardKeyType")));
			const FString RaisedHidden = CaptureRaise([Blackboard]()
			{
				SetLiveKeyType(Blackboard, TEXT("Value"), UBlackboardKeyType_NativeEnum::StaticClass());
			});
			TestTrue(TEXT("a key type the editor does not offer raised"), RaisedHidden.Contains(TEXT("not offered")));
			TestEqual(TEXT("type object kept"), UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, TEXT("Value")), Before);
		});

		It(TEXT("SetKeyInstanceSynced flips the blackboard's synchronized flag both ways"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Shared"), UBlackboardKeyType_Bool::StaticClass());
			TestFalse(TEXT("not synchronized before"), Blackboard->HasSynchronizedKeys());

			UBlackboardEditingSubsystem::SetKeyInstanceSynced(Blackboard, TEXT("Shared"), true);
			TestTrue(TEXT("key synced"), UBlackboardEditingSubsystem::GetKeyInfo(Blackboard, TEXT("Shared")).bInstanceSynced);
			TestTrue(TEXT("blackboard synchronized"), Blackboard->HasSynchronizedKeys());

			UBlackboardEditingSubsystem::SetKeyInstanceSynced(Blackboard, TEXT("Shared"), false);
			TestFalse(TEXT("blackboard no longer synchronized"), Blackboard->HasSynchronizedKeys());
		});

		It(TEXT("SetKeyDescription and SetKeyCategory apply a change of case only"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Own"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardEditingSubsystem::SetKeyDescription(Blackboard, TEXT("Own"), TEXT("what it does"));
			UBlackboardEditingSubsystem::SetKeyCategory(Blackboard, TEXT("Own"), TEXT("group"));

			UBlackboardEditingSubsystem::SetKeyDescription(Blackboard, TEXT("Own"), TEXT("What It Does"));
			UBlackboardEditingSubsystem::SetKeyCategory(Blackboard, TEXT("Own"), TEXT("Group"));
			const FBlackboardKeyInfo Info = UBlackboardEditingSubsystem::GetKeyInfo(Blackboard, TEXT("Own"));
			TestEqualSensitive(TEXT("description case applied"), Info.Description, FString(TEXT("What It Does")));
			TestEqualSensitive(TEXT("category case applied"), Info.Category.ToString(), FString(TEXT("Group")));
		});

		It(TEXT("the setters raise for an inherited key naming the parent, and for an unknown key"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("FromParent"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard(Parent);

			FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetKeyDescription(Blackboard, TEXT("FromParent"), TEXT("Mine now"));
			});
			TestTrue(TEXT("inherited key raised"), Raised.Contains(TEXT("inherited")) && Raised.Contains(Parent->GetName()));
			TestTrue(TEXT("parent's key untouched"), UBlackboardEditingSubsystem::GetKeyInfo(Parent, TEXT("FromParent")).Description.IsEmpty());

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetKeyCategory(Blackboard, TEXT("Missing"), TEXT("Group"));
			});
			TestTrue(TEXT("unknown key raised"), Raised.Contains(TEXT("not found")));
		});

		It(TEXT("Object key: a default of the wrong class raises, a base class change clears a default it no longer admits"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Object* Key = Cast<UBlackboardKeyType_Object>(
				AddLiveKey(Blackboard, TEXT("Target"), UBlackboardKeyType_Object::StaticClass()));
			if (!TestNotNull(TEXT("object key added"), Key))
			{
				return;
			}
			UBlackboardData* OtherAsset = Sandbox->CreateBlackboard();

			FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetObjectKeyBaseClass(Blackboard, TEXT("Target"), UBlackboardData::StaticClass());
			});
			TestTrue(TEXT("base class set raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("base class set"), Key->BaseClass.Get(), UBlackboardData::StaticClass());

			Raised = CaptureRaise([Blackboard, OtherAsset]()
			{
				UBlackboardEditingSubsystem::SetObjectKeyDefaultValue(Blackboard, TEXT("Target"), OtherAsset);
			});
			TestTrue(TEXT("default of the base class raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("default set"), Key->DefaultValue.Get(), static_cast<UObject*>(OtherAsset));
			TestEqual(TEXT("base class read back")
				, UBlackboardEditingSubsystem::GetObjectKeyBaseClass(Blackboard, TEXT("Target")), UBlackboardData::StaticClass());
			TestEqual(TEXT("default read back")
				, UBlackboardEditingSubsystem::GetObjectKeyDefaultValue(Blackboard, TEXT("Target")), static_cast<UObject*>(OtherAsset));

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetObjectKeyDefaultValue(
					Blackboard, TEXT("Target"), UBlackboardKeyType_Bool::StaticClass()->GetDefaultObject());
			});
			TestTrue(TEXT("default of another class raised"), Raised.Contains(TEXT("not a 'BlackboardData'")));
			TestEqual(TEXT("default kept"), Key->DefaultValue.Get(), static_cast<UObject*>(OtherAsset));

			// a narrower base class the current default is not an instance of: the default clears, as in the details panel, with a log line here
			UBlackboardEditingSubsystem::SetObjectKeyBaseClass(Blackboard, TEXT("Target"), UBehaviorTree::StaticClass());
			TestEqual(TEXT("base class narrowed"), Key->BaseClass.Get(), UBehaviorTree::StaticClass());
			TestNull(TEXT("default cleared"), Key->DefaultValue.Get());

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetObjectKeyBaseClass(Blackboard, TEXT("Target"), nullptr);
			});
			TestTrue(TEXT("null base class raised"), Raised.Contains(TEXT("base class is required")));

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetObjectKeyDefaultValue(Blackboard, TEXT("Target"), nullptr);
			});
			TestTrue(TEXT("null default clears without raising"), Raised.IsEmpty());

			AddLiveKey(Blackboard, TEXT("Flag"), UBlackboardKeyType_Bool::StaticClass());
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetObjectKeyBaseClass(Blackboard, TEXT("Flag"), UObject::StaticClass());
			});
			TestTrue(TEXT("bool key raised naming its type"), Raised.Contains(TEXT("BlackboardKeyType_Bool")) && Raised.Contains(TEXT("not a")));
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::GetObjectKeyBaseClass(Blackboard, TEXT("Flag"));
			});
			TestTrue(TEXT("reading a bool key as an Object key raised"), Raised.Contains(TEXT("BlackboardKeyType_Bool")));
		});

		It(TEXT("Class key: a default not deriving from the base class raises, a base class change clears a default it no longer admits"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Class* Key = Cast<UBlackboardKeyType_Class>(
				AddLiveKey(Blackboard, TEXT("Kind"), UBlackboardKeyType_Class::StaticClass()));
			if (!TestNotNull(TEXT("class key added"), Key))
			{
				return;
			}

			UBlackboardEditingSubsystem::SetClassKeyBaseClass(Blackboard, TEXT("Kind"), UBlackboardKeyType::StaticClass());
			TestEqual(TEXT("base class set"), Key->BaseClass.Get(), UBlackboardKeyType::StaticClass());

			FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetClassKeyDefaultValue(Blackboard, TEXT("Kind"), UBlackboardKeyType_Bool::StaticClass());
			});
			TestTrue(TEXT("deriving default raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("default set"), Key->DefaultValue.Get(), UBlackboardKeyType_Bool::StaticClass());
			TestEqual(TEXT("base class read back")
				, UBlackboardEditingSubsystem::GetClassKeyBaseClass(Blackboard, TEXT("Kind")), UBlackboardKeyType::StaticClass());
			TestEqual(TEXT("default read back")
				, UBlackboardEditingSubsystem::GetClassKeyDefaultValue(Blackboard, TEXT("Kind")), UBlackboardKeyType_Bool::StaticClass());

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetClassKeyDefaultValue(Blackboard, TEXT("Kind"), UBlackboardData::StaticClass());
			});
			TestTrue(TEXT("unrelated default raised"), Raised.Contains(TEXT("does not derive from 'BlackboardKeyType'")));
			TestEqual(TEXT("default kept"), Key->DefaultValue.Get(), UBlackboardKeyType_Bool::StaticClass());

			UBlackboardEditingSubsystem::SetClassKeyBaseClass(Blackboard, TEXT("Kind"), UBlackboardKeyType_Float::StaticClass());
			TestNull(TEXT("default cleared by the narrower base class"), Key->DefaultValue.Get());

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetClassKeyBaseClass(Blackboard, TEXT("Kind"), nullptr);
			});
			TestTrue(TEXT("null base class raised"), Raised.Contains(TEXT("base class is required")));
		});

		It(TEXT("Object key: a default the editor's asset picker does not offer raises, a transient object and another asset's subobject"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Object* Key = Cast<UBlackboardKeyType_Object>(
				AddLiveKey(Blackboard, TEXT("Target"), UBlackboardKeyType_Object::StaticClass()));
			if (!TestNotNull(TEXT("object key added"), Key))
			{
				return;
			}
			UBlackboardEditingSubsystem::SetObjectKeyBaseClass(Blackboard, TEXT("Target"), UObject::StaticClass());
			UBlackboardData* OtherAsset = Sandbox->CreateBlackboard();
			UBlackboardKeyType* OtherAssetSubobject =
				AddLiveKey(OtherAsset, TEXT("Inner"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Transient = NewObject<UBlackboardData>(GetTransientPackage(), NAME_None, RF_Transient);
			if (!TestNotNull(TEXT("other asset's key type created"), OtherAssetSubobject)
				|| !TestEqual(TEXT("the subobject belongs to the other asset"), OtherAssetSubobject->GetOuter(), static_cast<UObject*>(OtherAsset)))
			{
				return;
			}

			FString Raised = CaptureRaise([Blackboard, Transient]()
			{
				UBlackboardEditingSubsystem::SetObjectKeyDefaultValue(Blackboard, TEXT("Target"), Transient);
			});
			TestTrue(TEXT("transient object raised"), Raised.Contains(TEXT("not an asset")));
			TestNull(TEXT("default unchanged by the transient object"), Key->DefaultValue.Get());

			Raised = CaptureRaise([Blackboard, OtherAssetSubobject]()
			{
				UBlackboardEditingSubsystem::SetObjectKeyDefaultValue(Blackboard, TEXT("Target"), OtherAssetSubobject);
			});
			TestTrue(TEXT("another asset's subobject raised"), Raised.Contains(TEXT("not an asset")));
			TestNull(TEXT("default unchanged by the subobject"), Key->DefaultValue.Get());

			Raised = CaptureRaise([Blackboard, OtherAsset]()
			{
				UBlackboardEditingSubsystem::SetObjectKeyDefaultValue(Blackboard, TEXT("Target"), OtherAsset);
			});
			TestTrue(TEXT("the asset itself raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("the asset is the default"), Key->DefaultValue.Get(), static_cast<UObject*>(OtherAsset));
		});

		It(TEXT("Class key: a class the editor's class picker hides raises, an abstract class does not"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Class* Key = Cast<UBlackboardKeyType_Class>(
				AddLiveKey(Blackboard, TEXT("Kind"), UBlackboardKeyType_Class::StaticClass()));
			if (!TestNotNull(TEXT("class key added"), Key)
				|| !TestTrue(TEXT("NativeEnum is hidden from class drop-downs")
					, UBlackboardKeyType_NativeEnum::StaticClass()->HasAnyClassFlags(CLASS_HideDropDown))
				|| !TestTrue(TEXT("the key type base class is abstract"), UBlackboardKeyType::StaticClass()->HasAnyClassFlags(CLASS_Abstract)))
			{
				return;
			}
			UBlackboardEditingSubsystem::SetClassKeyBaseClass(Blackboard, TEXT("Kind"), UBlackboardKeyType::StaticClass());

			FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetClassKeyDefaultValue(Blackboard, TEXT("Kind"), UBlackboardKeyType_NativeEnum::StaticClass());
			});
			TestTrue(TEXT("hidden class raised"), Raised.Contains(TEXT("class picker")));
			TestNull(TEXT("default unchanged"), Key->DefaultValue.Get());

			// the key's picker is built with AllowAbstract
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetClassKeyDefaultValue(Blackboard, TEXT("Kind"), UBlackboardKeyType::StaticClass());
			});
			TestTrue(TEXT("abstract class raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("abstract class is the default"), Key->DefaultValue.Get(), UBlackboardKeyType::StaticClass());
		});

		It(TEXT("AddKey, CopyKey and SetKeyType return detached copies of the key types they create, not the blackboard's own"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			const auto IsDetachedCopyOf = [Blackboard](const UBlackboardKeyType* Returned, FName KeyName)
			{
				const UBlackboardKeyType* Live = UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, KeyName);
				return Returned && Live && Returned != Live && Returned->GetClass() == Live->GetClass()
					&& Returned->GetOuter() == GetTransientPackage() && Returned->HasAnyFlags(RF_Transient);
			};

			const UBlackboardKeyType* Added = UBlackboardEditingSubsystem::AddKey(Blackboard, TEXT("Added"), UBlackboardKeyType_Bool::StaticClass());
			TestTrue(TEXT("AddKey returned a detached copy"), IsDetachedCopyOf(Added, TEXT("Added")));
			const UBlackboardKeyType* Copied = UBlackboardEditingSubsystem::CopyKey(Blackboard, TEXT("Added"), Blackboard, TEXT("Copied"));
			TestTrue(TEXT("CopyKey returned a detached copy"), IsDetachedCopyOf(Copied, TEXT("Copied")));
			const UBlackboardKeyType* Retyped =
				UBlackboardEditingSubsystem::SetKeyType(Blackboard, TEXT("Added"), UBlackboardKeyType_Float::StaticClass());
			TestTrue(TEXT("SetKeyType returned a detached copy"), IsDetachedCopyOf(Retyped, TEXT("Added")));
			TestTrue(TEXT("of the new type"), Retyped && Retyped->IsA<UBlackboardKeyType_Float>());
		});

		It(TEXT("GetKeyType copies an inherited key's type too, and answers null without raising for a typeless key"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("FromParent"), UBlackboardKeyType_Float::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard(Parent);
			// the raw keys path can leave a key typeless
			FBlackboardEntry& Typeless = Blackboard->Keys.AddDefaulted_GetRef();
			Typeless.EntryName = TEXT("Typeless");
			NotifyRawKeysWrite(*Blackboard);
			const UBlackboardKeyType* Live = UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Parent, TEXT("FromParent"));
			if (!TestNotNull(TEXT("inherited key has a type"), Live))
			{
				return;
			}

			UBlackboardKeyType* Copy = nullptr;
			FString Raised = CaptureRaise([Blackboard, &Copy]()
			{
				Copy = UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("FromParent"));
			});
			TestTrue(TEXT("inherited key raised nothing"), Raised.IsEmpty());
			TestTrue(TEXT("inherited key answered a transient copy of its type")
				, Copy && Copy != Live && Copy->IsA<UBlackboardKeyType_Float>() && Copy->GetOuter() == GetTransientPackage());

			bool bAnswered = false;
			Raised = CaptureRaise([Blackboard, &Copy, &bAnswered]()
			{
				Copy = UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Typeless"));
				bAnswered = true;
			});
			TestTrue(TEXT("typeless key raised nothing"), Raised.IsEmpty());
			TestTrue(TEXT("typeless key answered"), bAnswered);
			TestNull(TEXT("typeless key answered null"), Copy);
		});

		// Python specs register only while Python can run commands
		if (IsPythonLoaded())
		{
			It(TEXT("takes Python writes to the copies AddKey, CopyKey and SetKeyType return, leaving the keys; refuses the parent key cache")
				, [this]()
			{
				UBlackboardData* Parent = Sandbox->CreateBlackboard();
				AddLiveKey(Parent, TEXT("FromParent"), UBlackboardKeyType_Vector::StaticClass());
				UBlackboardData* Blackboard = Sandbox->CreateBlackboard(Parent);
				const FVector Initial = CastChecked<UBlackboardKeyType_Vector>(
					UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Parent, TEXT("FromParent")))->DefaultValue;
				const TCHAR* const Writes[][2] =
				{
					{ TEXT("AddKey"), TEXT("unreal.BlackboardEditingSubsystem.add_key(bb, 'Added', unreal.BlackboardKeyType_Vector)") },
					{ TEXT("CopyKey"), TEXT("unreal.BlackboardEditingSubsystem.copy_key(bb, 'FromParent', bb, 'Copied')") },
					{ TEXT("SetKeyType"), TEXT("unreal.BlackboardEditingSubsystem.set_key_type(bb, 'Added', unreal.BlackboardKeyType_Vector)") },
				};
				for (const TCHAR* const (&Write)[2] : Writes)
				{
					TestEqual(FString::Printf(TEXT("a write to the key type %s returns takes"), Write[0])
						, PythonVerdict(
							FString::Printf(TEXT("%s.set_editor_property('default_value', unreal.Vector(7, 7, 7))"), Write[1]), *Blackboard)
						, FString(TEXT("accepted")));
				}
				for (const TCHAR* Key : { TEXT("Added"), TEXT("Copied") })
				{
					const UBlackboardKeyType_Vector* Live =
						Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, Key));
					TestTrue(FString::Printf(TEXT("'%s' kept its default"), Key), Live && Live->DefaultValue == FVector::ZeroVector);
				}

				TestEqual(TEXT("the inherited key cache is not exposed")
					, PythonVerdict(TEXT("bb.get_editor_property('parent_keys')"), *Blackboard), FString(TEXT("refused")));
				TestEqual(TEXT("the parent's key default unchanged")
					, CastChecked<UBlackboardKeyType_Vector>(
						UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Parent, TEXT("FromParent")))->DefaultValue
					, Initial);
			});
		}

		It(TEXT("GetKeyType returns an editable transient copy: it reads the key's settings, and writes to it leave the key unchanged"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Vector* Live = Cast<UBlackboardKeyType_Vector>(
				AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
			if (!TestNotNull(TEXT("vector key added"), Live))
			{
				return;
			}
			UBlackboardEditingSubsystem::SetVectorKeyDefaultValue(Blackboard, TEXT("Spot"), FVector(1.0, 2.0, 3.0));

			UBlackboardKeyType_Vector* Copy = Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Spot")));
			if (!TestNotNull(TEXT("copy of the vector key type returned"), Copy))
			{
				return;
			}
			TestNotEqual(TEXT("not the key's own object"), static_cast<UObject*>(Copy), static_cast<UObject*>(Live));
			TestEqual(TEXT("outside the blackboard"), Copy->GetOuter(), static_cast<UObject*>(GetTransientPackage()));
			TestTrue(TEXT("transient"), Copy->HasAnyFlags(RF_Transient));
			TestTrue(TEXT("named as a script copy"), Copy->GetName().StartsWith(TEXT("Spot_ScriptCopy")));
			TestTrue(TEXT("the copy reads the default flag"), Copy->bUseDefaultValue);
			TestEqual(TEXT("the copy reads the default value"), Copy->DefaultValue, FVector(1.0, 2.0, 3.0));
			TestNotEqual(TEXT("each call returns a new copy")
				, UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Spot")), static_cast<UBlackboardKeyType*>(Copy));

			Blackboard->GetOutermost()->ClearDirtyFlag();
			const EPropertyAccessResultFlags WriteResult =
				SetEditorProperty(*Copy, GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Vector, DefaultValue), FVector(9.0, 9.0, 9.0));
			TestTrue(TEXT("the copy takes the write to an EditDefaultsOnly setting"), WriteResult == EPropertyAccessResultFlags::Success);
			TestEqual(TEXT("the copy changed"), Copy->DefaultValue, FVector(9.0, 9.0, 9.0));
			TestEqual(TEXT("the key's default unchanged"), Live->DefaultValue, FVector(1.0, 2.0, 3.0));
			TestFalse(TEXT("the blackboard's package not dirtied"), Blackboard->GetOutermost()->IsDirty());

			if (IsPythonLoaded())
			{
				TestEqual(TEXT("a Python write to the copy takes")
					, PythonVerdict(TEXT("k = unreal.BlackboardEditingSubsystem.get_key_type(bb, 'Spot'); ")
						TEXT("k.set_editor_property('default_value', unreal.Vector(7, 7, 7)); ")
						TEXT("assert k.get_editor_property('default_value') == unreal.Vector(7, 7, 7)")
						, *Blackboard)
					, FString(TEXT("accepted")));
				TestEqual(TEXT("the key's default unchanged by the Python write"), Live->DefaultValue, FVector(1.0, 2.0, 3.0));
			}
		});

		It(TEXT("the Bool, Int, Float, String, Name, Vector and Rotator default setters set, propagate, and undo one transaction each"), [this]()
		{
			if (!TestNotNull(TEXT("transaction buffer available"), GEditor ? GEditor->Trans.Get() : nullptr))
			{
				return;
			}
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Bool* Flag = Cast<UBlackboardKeyType_Bool>(
				AddLiveKey(Blackboard, TEXT("Flag"), UBlackboardKeyType_Bool::StaticClass()));
			UBlackboardKeyType_Int* Count = Cast<UBlackboardKeyType_Int>(
				AddLiveKey(Blackboard, TEXT("Count"), UBlackboardKeyType_Int::StaticClass()));
			UBlackboardKeyType_Float* Ratio = Cast<UBlackboardKeyType_Float>(
				AddLiveKey(Blackboard, TEXT("Ratio"), UBlackboardKeyType_Float::StaticClass()));
			UBlackboardKeyType_String* Label = Cast<UBlackboardKeyType_String>(
				AddLiveKey(Blackboard, TEXT("Label"), UBlackboardKeyType_String::StaticClass()));
			UBlackboardKeyType_Name* Tag = Cast<UBlackboardKeyType_Name>(
				AddLiveKey(Blackboard, TEXT("Tag"), UBlackboardKeyType_Name::StaticClass()));
			UBlackboardKeyType_Vector* Spot = Cast<UBlackboardKeyType_Vector>(
				AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
			UBlackboardKeyType_Rotator* Facing = Cast<UBlackboardKeyType_Rotator>(
				AddLiveKey(Blackboard, TEXT("Facing"), UBlackboardKeyType_Rotator::StaticClass()));
			UBlackboardData* Child = Sandbox->CreateBlackboard(Blackboard);
			if (!TestNotNull(TEXT("Flag key added"), Flag) || !TestNotNull(TEXT("Count key added"), Count)
				|| !TestNotNull(TEXT("Ratio key added"), Ratio) || !TestNotNull(TEXT("Label key added"), Label)
				|| !TestNotNull(TEXT("Tag key added"), Tag) || !TestNotNull(TEXT("Spot key added"), Spot)
				|| !TestNotNull(TEXT("Facing key added"), Facing))
			{
				return;
			}
			const bool FlagBefore = Flag->bDefaultValue;
			const int32 CountBefore = Count->DefaultValue;
			const float RatioBefore = Ratio->DefaultValue;
			const FString LabelBefore = Label->DefaultValue;
			const FName TagBefore = Tag->DefaultValue;
			TestFalse(TEXT("vector default off before"), Spot->bUseDefaultValue);
			TestFalse(TEXT("rotator default off before"), Facing->bUseDefaultValue);
			TestTransactions->GetBuffer().Reset(NSLOCTEXT("BlackboardEditingSubsystemTest", "UndoPlainDefaults", "Clear before the undo check"));

			const TFunction<void()> Setters[] =
			{
				[Blackboard]() { UBlackboardEditingSubsystem::SetBoolKeyDefaultValue(Blackboard, TEXT("Flag"), true); },
				[Blackboard]() { UBlackboardEditingSubsystem::SetIntKeyDefaultValue(Blackboard, TEXT("Count"), 42); },
				[Blackboard]() { UBlackboardEditingSubsystem::SetFloatKeyDefaultValue(Blackboard, TEXT("Ratio"), 0.25f); },
				[Blackboard]() { UBlackboardEditingSubsystem::SetStringKeyDefaultValue(Blackboard, TEXT("Label"), TEXT("Hello")); },
				[Blackboard]() { UBlackboardEditingSubsystem::SetNameKeyDefaultValue(Blackboard, TEXT("Tag"), TEXT("Marked")); },
				[Blackboard]() { UBlackboardEditingSubsystem::SetVectorKeyDefaultValue(Blackboard, TEXT("Spot"), FVector(1.0, 2.0, 3.0)); },
				[Blackboard]() { UBlackboardEditingSubsystem::SetRotatorKeyDefaultValue(Blackboard, TEXT("Facing"), FRotator(10.0, 20.0, 30.0)); },
			};
			const FString Raised = CaptureRaise([&Setters]()
			{
				for (const TFunction<void()>& Setter : Setters)
				{
					Setter();
				}
			});
			TestTrue(TEXT("nothing raised"), Raised.IsEmpty());
			TestNotEqual(TEXT("the bool default differs from its initial value"), FlagBefore, true);
			TestTrue(TEXT("bool default set"), Flag->bDefaultValue);
			TestEqual(TEXT("int default set"), Count->DefaultValue, 42);
			TestEqual(TEXT("float default set"), Ratio->DefaultValue, 0.25f);
			TestEqual(TEXT("string default set"), Label->DefaultValue, FString(TEXT("Hello")));
			TestEqual(TEXT("name default set"), Tag->DefaultValue, FName(TEXT("Marked")));
			TestTrue(TEXT("vector default on"), Spot->bUseDefaultValue);
			TestEqual(TEXT("vector default set"), Spot->DefaultValue, FVector(1.0, 2.0, 3.0));
			TestTrue(TEXT("rotator default on"), Facing->bUseDefaultValue);
			TestEqual(TEXT("rotator default set"), Facing->DefaultValue, FRotator(10.0, 20.0, 30.0));
			const FBlackboardEntry* ChildView = Child->ParentKeys.FindByPredicate(
				[](const FBlackboardEntry& Entry) { return Entry.EntryName == TEXT("Count"); });
			if (TestNotNull(TEXT("derived blackboard inherits the int key"), ChildView))
			{
				const UBlackboardKeyType_Int* Inherited = Cast<UBlackboardKeyType_Int>(ChildView->KeyType);
				TestTrue(TEXT("derived blackboard sees the new int default"), Inherited && Inherited->DefaultValue == 42);
			}

			for (int32 Undo = 0; Undo < UE_ARRAY_COUNT(Setters); ++Undo)
			{
				TestTrue(FString::Printf(TEXT("undo %d succeeded"), Undo + 1), GEditor->UndoTransaction());
			}
			TestEqual(TEXT("bool default restored"), Flag->bDefaultValue, FlagBefore);
			TestEqual(TEXT("int default restored"), Count->DefaultValue, CountBefore);
			TestEqual(TEXT("float default restored"), Ratio->DefaultValue, RatioBefore);
			TestEqual(TEXT("string default restored"), Label->DefaultValue, LabelBefore);
			TestEqual(TEXT("name default restored"), Tag->DefaultValue, TagBefore);
			TestFalse(TEXT("vector default off again"), Spot->bUseDefaultValue);
			TestFalse(TEXT("rotator default off again"), Facing->bUseDefaultValue);

			UBlackboardEditingSubsystem::SetVectorKeyDefaultValue(Blackboard, TEXT("Spot"), FVector(4.0, 5.0, 6.0), /*bUseDefaultValue*/ false);
			TestFalse(TEXT("vector default can be stored switched off"), Spot->bUseDefaultValue);
			TestEqual(TEXT("vector value stored while off"), Spot->DefaultValue, FVector(4.0, 5.0, 6.0));
			UBlackboardEditingSubsystem::SetRotatorKeyDefaultValue(Blackboard, TEXT("Facing"), FRotator(4.0, 5.0, 6.0), /*bUseDefaultValue*/ false);
			TestFalse(TEXT("rotator default can be stored switched off"), Facing->bUseDefaultValue);
			TestEqual(TEXT("rotator value stored while off"), Facing->DefaultValue, FRotator(4.0, 5.0, 6.0));

			const FString RaisedInherited = CaptureRaise([Child]()
			{
				UBlackboardEditingSubsystem::SetIntKeyDefaultValue(Child, TEXT("Count"), 1);
			});
			TestTrue(TEXT("an inherited key raised naming its owner")
				, RaisedInherited.Contains(TEXT("inherited")) && RaisedInherited.Contains(Blackboard->GetName()));
			TestEqual(TEXT("inherited key's default unchanged"), Count->DefaultValue, CountBefore);
		});

		It(TEXT("every function raises for a null blackboard and an unknown key; typed ones for another key type; setters when read-only"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Flag"), UBlackboardKeyType_Bool::StaticClass());
			AddLiveKey(Blackboard, TEXT("Target"), UBlackboardKeyType_Object::StaticClass());
			AddLiveKey(Blackboard, TEXT("Kind"), UBlackboardKeyType_Class::StaticClass());
			AddLiveKey(Blackboard, TEXT("Shape"), UBlackboardKeyType_Struct::StaticClass());
			UBlackboardEditingSubsystem::SetStructKeyType(Blackboard, TEXT("Shape"), TBaseStructure<FVector>::Get());
			AddLiveKey(Blackboard, TEXT("Count"), UBlackboardKeyType_Int::StaticClass());
			AddLiveKey(Blackboard, TEXT("Ratio"), UBlackboardKeyType_Float::StaticClass());
			AddLiveKey(Blackboard, TEXT("Label"), UBlackboardKeyType_String::StaticClass());
			AddLiveKey(Blackboard, TEXT("Tag"), UBlackboardKeyType_Name::StaticClass());
			AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass());
			AddLiveKey(Blackboard, TEXT("Facing"), UBlackboardKeyType_Rotator::StaticClass());

			using FCall = TFunction<void(UBlackboardData*, FName)>;
			struct FCase
			{
				const TCHAR* Name;
				bool bWrites;
				const TCHAR* RightKey;
				const TCHAR* WrongKey;	// a key of another type; null for the untyped functions
				FCall Call;
			};
			const FCase Cases[] =
			{
				{ TEXT("GetKeyInfo"), false, TEXT("Flag"), nullptr
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::GetKeyInfo(BB, Key); } },
				{ TEXT("GetKeys"), false, TEXT("Flag"), nullptr
					, [](UBlackboardData* BB, FName) { UBlackboardEditingSubsystem::GetKeys(BB); } },
				{ TEXT("GetKeyType"), false, TEXT("Flag"), nullptr
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::GetKeyType(BB, Key); } },
				{ TEXT("SetKeyType"), true, TEXT("Flag"), nullptr, [](UBlackboardData* BB, FName Key)
					{
						SetLiveKeyType(BB, Key, UBlackboardKeyType_Float::StaticClass());
					} },
				{ TEXT("SetKeyInstanceSynced"), true, TEXT("Flag"), nullptr
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetKeyInstanceSynced(BB, Key, true); } },
				{ TEXT("SetKeyDescription"), true, TEXT("Flag"), nullptr
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetKeyDescription(BB, Key, TEXT("x")); } },
				{ TEXT("SetKeyCategory"), true, TEXT("Flag"), nullptr
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetKeyCategory(BB, Key, TEXT("x")); } },
				{ TEXT("GetObjectKeyBaseClass"), false, TEXT("Target"), TEXT("Kind")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::GetObjectKeyBaseClass(BB, Key); } },
				{ TEXT("GetObjectKeyDefaultValue"), false, TEXT("Target"), TEXT("Kind")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::GetObjectKeyDefaultValue(BB, Key); } },
				{ TEXT("SetObjectKeyBaseClass"), true, TEXT("Target"), TEXT("Kind")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetObjectKeyBaseClass(BB, Key, UObject::StaticClass()); } },
				{ TEXT("SetObjectKeyDefaultValue"), true, TEXT("Target"), TEXT("Kind")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetObjectKeyDefaultValue(BB, Key, nullptr); } },
				{ TEXT("GetClassKeyBaseClass"), false, TEXT("Kind"), TEXT("Target")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::GetClassKeyBaseClass(BB, Key); } },
				{ TEXT("GetClassKeyDefaultValue"), false, TEXT("Kind"), TEXT("Target")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::GetClassKeyDefaultValue(BB, Key); } },
				{ TEXT("SetClassKeyBaseClass"), true, TEXT("Kind"), TEXT("Target")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetClassKeyBaseClass(BB, Key, UObject::StaticClass()); } },
				{ TEXT("SetClassKeyDefaultValue"), true, TEXT("Kind"), TEXT("Target")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetClassKeyDefaultValue(BB, Key, nullptr); } },
				{ TEXT("GetStructKeyType"), false, TEXT("Shape"), TEXT("Target")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::GetStructKeyType(BB, Key); } },
				{ TEXT("GetStructKeyDefaultValue"), false, TEXT("Shape"), TEXT("Target")
					, [](UBlackboardData* BB, FName Key) { (void)UBlackboardEditingSubsystem::GetStructKeyDefaultValue(BB, Key); } },
				{ TEXT("SetStructKeyType"), true, TEXT("Shape"), TEXT("Target")
					, [](UBlackboardData* BB, FName Key)
						{
							UBlackboardEditingSubsystem::SetStructKeyType(BB, Key, TBaseStructure<FRotator>::Get());
						} },
				{ TEXT("SetStructKeyDefaultValue"), true, TEXT("Shape"), TEXT("Target")
					, [](UBlackboardData* BB, FName Key)
						{
							UBlackboardEditingSubsystem::SetStructKeyDefaultValue(BB, Key, FInstancedStruct::Make(FVector::ZeroVector));
						} },
				{ TEXT("SetBoolKeyDefaultValue"), true, TEXT("Flag"), TEXT("Target")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetBoolKeyDefaultValue(BB, Key, true); } },
				{ TEXT("SetIntKeyDefaultValue"), true, TEXT("Count"), TEXT("Flag")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetIntKeyDefaultValue(BB, Key, 7); } },
				{ TEXT("SetFloatKeyDefaultValue"), true, TEXT("Ratio"), TEXT("Flag")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetFloatKeyDefaultValue(BB, Key, 0.5f); } },
				{ TEXT("SetStringKeyDefaultValue"), true, TEXT("Label"), TEXT("Flag")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetStringKeyDefaultValue(BB, Key, TEXT("x")); } },
				{ TEXT("SetNameKeyDefaultValue"), true, TEXT("Tag"), TEXT("Flag")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetNameKeyDefaultValue(BB, Key, TEXT("x")); } },
				{ TEXT("SetVectorKeyDefaultValue"), true, TEXT("Spot"), TEXT("Flag")
					, [](UBlackboardData* BB, FName Key) { UBlackboardEditingSubsystem::SetVectorKeyDefaultValue(BB, Key, FVector::OneVector); } },
				{ TEXT("SetRotatorKeyDefaultValue"), true, TEXT("Facing"), TEXT("Flag")
					, [](UBlackboardData* BB, FName Key)
						{
							UBlackboardEditingSubsystem::SetRotatorKeyDefaultValue(BB, Key, FRotator(1.0, 2.0, 3.0));
						} },
			};
			for (const FCase& Case : Cases)
			{
				FString Raised = CaptureRaise([&Case]() { Case.Call(nullptr, Case.RightKey); });
				TestTrue(FString::Printf(TEXT("%s: null blackboard raised"), Case.Name), Raised.Contains(TEXT("Blackboard is null")));
				if (FCString::Strcmp(Case.Name, TEXT("GetKeys")) == 0)
				{
					continue;
				}
				Raised = CaptureRaise([&Case, Blackboard]() { Case.Call(Blackboard, TEXT("Missing")); });
				TestTrue(FString::Printf(TEXT("%s: unknown key raised listing the keys"), Case.Name)
					, Raised.Contains(TEXT("not found")) && Raised.Contains(TEXT("Flag")));
				if (Case.WrongKey)
				{
					Raised = CaptureRaise([&Case, Blackboard]() { Case.Call(Blackboard, Case.WrongKey); });
					TestTrue(FString::Printf(TEXT("%s: another key type raised naming it"), Case.Name)
						, Raised.Contains(TEXT("not a")) && Raised.Contains(TEXT("BlackboardKeyType_")));
				}
				if (Case.bWrites)
				{
					FScopedReadOnlyFolder ReadOnly(Sandbox->Folder());
					Raised = CaptureRaise([&Case, Blackboard]() { Case.Call(Blackboard, Case.RightKey); });
					TestTrue(FString::Printf(TEXT("%s: read-only raised before any change"), Case.Name), Raised.Contains(TEXT("read-only")));
				}
			}
			TestEqual(TEXT("nothing changed")
				, UBlackboardEditingSubsystem::GetKeyInfo(Blackboard, TEXT("Flag")).KeyType.Get(), UBlackboardKeyType_Bool::StaticClass());
			TestFalse(TEXT("nothing synced"), Blackboard->HasSynchronizedKeys());
		});

		if (GET_AI_CONFIG_VAR(bAddBlackboardSelfKey))
		{
			It(TEXT("refuses to retype the AI system's persistent key or change its base class"), [this]()
			{
				UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
				if (!TestEqual(TEXT("persistent key present")
					, UBlackboardEditingSubsystem::GetKeyOwner(Blackboard, FBlackboard::KeySelf), Blackboard))
				{
					return;
				}
				FString Raised = CaptureRaise([Blackboard]()
				{
					SetLiveKeyType(Blackboard, FBlackboard::KeySelf, UBlackboardKeyType_Bool::StaticClass());
				});
				TestTrue(TEXT("retype raised"), Raised.Contains(TEXT("persistent")));
				Raised = CaptureRaise([Blackboard]()
				{
					UBlackboardEditingSubsystem::SetObjectKeyBaseClass(Blackboard, FBlackboard::KeySelf, UObject::StaticClass());
				});
				TestTrue(TEXT("base class change raised"), Raised.Contains(TEXT("persistent")));
				Raised = CaptureRaise([Blackboard]()
				{
					UBlackboardEditingSubsystem::SetKeyInstanceSynced(Blackboard, FBlackboard::KeySelf, true);
				});
				TestTrue(TEXT("instance sync raised"), Raised.Contains(TEXT("persistent")));
				TestFalse(TEXT("not synced"), UBlackboardEditingSubsystem::GetKeyInfo(Blackboard, FBlackboard::KeySelf).bInstanceSynced);
				TestEqual(TEXT("still an Object key"), UBlackboardEditingSubsystem::GetKeyInfo(Blackboard, FBlackboard::KeySelf).KeyType.Get()
					, UBlackboardKeyType_Object::StaticClass());
			});
		}

		It(TEXT("Struct key: the struct and its default are set and read back, a default of another struct raises"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Struct* Key = Cast<UBlackboardKeyType_Struct>(
				AddLiveKey(Blackboard, TEXT("Shape"), UBlackboardKeyType_Struct::StaticClass()));
			if (!TestNotNull(TEXT("struct key added"), Key))
			{
				return;
			}
			TestNull(TEXT("no struct yet"), UBlackboardEditingSubsystem::GetStructKeyType(Blackboard, TEXT("Shape")));

			FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetStructKeyDefaultValue(Blackboard, TEXT("Shape"), FInstancedStruct::Make(FVector(1.0, 2.0, 3.0)));
			});
			TestTrue(TEXT("default before a struct raised"), Raised.Contains(TEXT("holds no struct")));

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetStructKeyType(Blackboard, TEXT("Shape"), TBaseStructure<FVector>::Get());
			});
			TestTrue(TEXT("struct set raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("struct read back")
				, UBlackboardEditingSubsystem::GetStructKeyType(Blackboard, TEXT("Shape")), TBaseStructure<FVector>::Get());
			TestEqual(TEXT("value size follows the struct"), int32(Key->GetValueSize()), int32(sizeof(FVector)));

			TestTransactions->GetBuffer().Reset(NSLOCTEXT("BlackboardEditingSubsystemTest", "UndoSetStructKeyType", "Clear before the undo check"));
			UBlackboardEditingSubsystem::SetStructKeyType(Blackboard, TEXT("Shape"), TBaseStructure<FTransform>::Get());
			TestEqual(TEXT("value size follows the larger struct"), int32(Key->GetValueSize()), int32(sizeof(FTransform)));
			TestTrue(TEXT("undo succeeded"), GEditor->UndoTransaction());
			TestEqual(TEXT("struct restored")
				, UBlackboardEditingSubsystem::GetStructKeyType(Blackboard, TEXT("Shape")), TBaseStructure<FVector>::Get());
			TestEqual(TEXT("value size restored with it"), int32(Key->GetValueSize()), int32(sizeof(FVector)));

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetStructKeyDefaultValue(Blackboard, TEXT("Shape"), FInstancedStruct::Make(FVector(1.0, 2.0, 3.0)));
			});
			TestTrue(TEXT("default of the key's struct raised nothing"), Raised.IsEmpty());
			const FInstancedStruct Default = UBlackboardEditingSubsystem::GetStructKeyDefaultValue(Blackboard, TEXT("Shape"));
			if (TestNotNull(TEXT("default read back as a Vector"), Default.GetPtr<FVector>()))
			{
				TestEqual(TEXT("default value"), *Default.GetPtr<FVector>(), FVector(1.0, 2.0, 3.0));
			}

			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetStructKeyDefaultValue(Blackboard, TEXT("Shape"), FInstancedStruct::Make(FRotator::ZeroRotator));
			});
			TestTrue(TEXT("default of another struct raised naming both"), Raised.Contains(TEXT("'Rotator'")) && Raised.Contains(TEXT("'Vector'")));
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetStructKeyDefaultValue(Blackboard, TEXT("Shape"), FInstancedStruct());
			});
			TestTrue(TEXT("empty default raised"), Raised.Contains(TEXT("empty")));
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetStructKeyType(Blackboard, TEXT("Shape"), nullptr);
			});
			TestTrue(TEXT("null struct raised"), Raised.Contains(TEXT("struct is required")));
			const FInstancedStruct Kept = UBlackboardEditingSubsystem::GetStructKeyDefaultValue(Blackboard, TEXT("Shape"));
			const FVector* KeptVector = Kept.GetPtr<FVector>();
			if (TestNotNull(TEXT("default still a Vector"), KeptVector))
			{
				TestEqual(TEXT("default kept"), *KeptVector, FVector(1.0, 2.0, 3.0));
			}

			AddLiveKey(Blackboard, TEXT("Flag"), UBlackboardKeyType_Bool::StaticClass());
			Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::GetStructKeyType(Blackboard, TEXT("Flag"));
			});
			TestTrue(TEXT("bool key raised naming its type"), Raised.Contains(TEXT("BlackboardKeyType_Bool")));
		});

		// Python specs register only while Python can run commands
		if (IsPythonLoaded())
		{
			It(TEXT("refuses the raw keys array and the Object and Class key fields from Python"), [this]()
			{
				UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
				UBlackboardKeyType* ObjectKey =
					AddLiveKey(Blackboard, TEXT("Target"), UBlackboardKeyType_Object::StaticClass());
				UBlackboardKeyType* ClassKey = AddLiveKey(Blackboard, TEXT("Kind"), UBlackboardKeyType_Class::StaticClass());
				UBlackboardKeyType* VectorKey =
					AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass());
				UBlackboardKeyType* StructKey =
					AddLiveKey(Blackboard, TEXT("Shape"), UBlackboardKeyType_Struct::StaticClass());
				if (!TestNotNull(TEXT("object key added"), ObjectKey) || !TestNotNull(TEXT("class key added"), ClassKey)
					|| !TestNotNull(TEXT("vector key added"), VectorKey) || !TestNotNull(TEXT("struct key added"), StructKey))
				{
					return;
				}
				const int32 KeyCount = Blackboard->Keys.Num();
				TestEqual(TEXT("GetKeys lists the keys from Python")
					, PythonVerdict(TEXT("names = [str(k.name) for k in unreal.BlackboardEditingSubsystem.get_keys(bb)]; ")
						TEXT("assert 'Target' in names and 'Kind' in names, names"), *Blackboard)
					, FString(TEXT("accepted")));
				// a key-type field write of the same shape on an exported field is accepted, so a refusal below is the hiding
				TestEqual(TEXT("a Vector key's default_value write is accepted")
					, PythonVerdict(FString::Printf(
						TEXT("unreal.find_object(None, '%s').set_editor_property('default_value', unreal.Vector(1, 2, 3))")
						, *VectorKey->GetPathName()), *Blackboard)
					, FString(TEXT("accepted")));

				TestEqual(TEXT("keys read refused"), PythonVerdict(TEXT("bb.get_editor_property('keys')"), *Blackboard), FString(TEXT("refused")));
				TestEqual(TEXT("keys write refused")
					, PythonVerdict(TEXT("bb.set_editor_property('keys', [])"), *Blackboard), FString(TEXT("refused")));
				TestEqual(TEXT("keys untouched"), Blackboard->Keys.Num(), KeyCount);
				// values each field would accept if it were exported
				const TPair<const TCHAR*, const TCHAR*> Writes[] =
				{
					{ TEXT("base_class"), TEXT("unreal.load_class(None, '/Script/Engine.Actor')") },
					{ TEXT("default_value"), TEXT("None") },
				};
				for (const UBlackboardKeyType* Key : {ObjectKey, ClassKey})
				{
					for (const TPair<const TCHAR*, const TCHAR*>& Write : Writes)
					{
						const FString Statement = FString::Printf(
							TEXT("unreal.find_object(None, '%s').set_editor_property('%s', %s)"), *Key->GetPathName(), Write.Key, Write.Value);
						TestEqual(FString::Printf(TEXT("%s '%s' write refused"), *Key->GetClass()->GetName(), Write.Key)
							, PythonVerdict(Statement, *Blackboard), FString(TEXT("refused")));
					}
				}
				const FString StructStatement = FString::Printf(
					TEXT("unreal.find_object(None, '%s').set_editor_property('default_value', None)"), *StructKey->GetPathName());
				TestEqual(TEXT("Struct key 'default_value' write refused"), PythonVerdict(StructStatement, *Blackboard), FString(TEXT("refused")));
				TestEqual(TEXT("object key base class untouched")
					, UBlackboardEditingSubsystem::GetObjectKeyBaseClass(Blackboard, TEXT("Target")), UObject::StaticClass());
				TestEqual(TEXT("class key base class untouched")
					, UBlackboardEditingSubsystem::GetClassKeyBaseClass(Blackboard, TEXT("Kind")), UObject::StaticClass());
			});
		}
	});

	Describe(TEXT("RenameKey"), [this]()
	{
		It(TEXT("renames the key and repoints a saved behavior tree's selector and value-or-key binding, which then saves again"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Old"), UBlackboardKeyType_Float::StaticClass());
			AddLiveKey(Blackboard, TEXT("Other"), UBlackboardKeyType_Bool::StaticClass());
			UBehaviorTree* Tree = Sandbox->CreateBehaviorTree(*Blackboard, TEXT("Old"));
			UBTDecorator_Cooldown* Cooldown = FBlackboardSandbox::AddCooldownBoundTo(*Tree, TEXT("Old"));
			UBTDecorator_Blackboard* OnOther = NewObject<UBTDecorator_Blackboard>(Tree, NAME_None, RF_Transactional);
			FBlackboardSandbox::SelectorOf(*OnOther).SelectedKeyName = TEXT("Other");
			Tree->RootDecorators.Add(OnOther);
			if (!TestTrue(TEXT("fixtures saved and scanned"), Sandbox->SaveAndRescan()))
			{
				return;
			}
			TestFalse(TEXT("tree package clean before the rename"), Tree->GetOutermost()->IsDirty());

			const FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Old"), TEXT("New"));
			});
			TestTrue(TEXT("nothing raised"), Raised.IsEmpty());
			const TArray<FName> Names = UBlackboardEditingSubsystem::GetKeyNames(Blackboard);
			TestTrue(TEXT("new name listed"), Names.Contains(FName(TEXT("New"))));
			TestFalse(TEXT("old name gone"), Names.Contains(FName(TEXT("Old"))));
			TestEqual(TEXT("tree's selector follows"), FBlackboardSandbox::SelectedKeyOf(*Tree), FName(TEXT("New")));
			TestEqual(TEXT("tree's value-or-key binding follows"), FBlackboardSandbox::CooldownBindingOf(*Cooldown).GetKey(), FName(TEXT("New")));
			TestEqual(TEXT("a selector on another key is untouched"), OnOther->GetSelectedBlackboardKey(), FName(TEXT("Other")));
			TestTrue(TEXT("tree package dirtied"), Tree->GetOutermost()->IsDirty());
			TestTrue(TEXT("saves again"), Sandbox->SaveDirtyPackages());
		});

		It(TEXT("loads an unloaded bound tree through the asset registry and repoints it"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Old"), UBlackboardKeyType_Bool::StaticClass());
			UBehaviorTree* Tree = Sandbox->CreateBehaviorTree(*Blackboard, TEXT("Old"));
			const FString TreePath = Tree->GetPathName();
			if (!TestTrue(TEXT("tree saved and unloaded"), SaveAndUnload(*Sandbox, Tree, TestTransactions->GetBuffer())))
			{
				return;
			}
			Tree = nullptr;

			UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Old"), TEXT("New"));
			const UBehaviorTree* Reloaded = FindObject<UBehaviorTree>(nullptr, *TreePath);
			if (!TestNotNull(TEXT("tree loaded by the rename"), Reloaded))
			{
				return;
			}
			TestEqual(TEXT("reloaded tree's selector follows"), FBlackboardSandbox::SelectedKeyOf(*Reloaded), FName(TEXT("New")));
		});

		It(TEXT("repoints an unsaved behavior tree, which the asset registry does not know as a referencer"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Old"), UBlackboardKeyType_Bool::StaticClass());
			UBehaviorTree* Tree = Sandbox->CreateBehaviorTree(*Blackboard, TEXT("Old"));
			if (!TestFalse(TEXT("registry does not record the unsaved tree's reference"), RegistryRecordsReference(*Tree, *Blackboard)))
			{
				return;
			}

			UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Old"), TEXT("New"));
			TestEqual(TEXT("unsaved tree's selector follows"), FBlackboardSandbox::SelectedKeyOf(*Tree), FName(TEXT("New")));
		});

		It(TEXT("repoints a saved tree rebound to the blackboard in memory, and leaves one rebound away from it"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Old"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Other = Sandbox->CreateBlackboard();
			AddLiveKey(Other, TEXT("Old"), UBlackboardKeyType_Bool::StaticClass());
			UBehaviorTree* ReboundHere = Sandbox->CreateBehaviorTree(*Other, TEXT("Old"));
			UBehaviorTree* ReboundAway = Sandbox->CreateBehaviorTree(*Blackboard, TEXT("Old"));
			if (!TestTrue(TEXT("fixtures saved and scanned"), Sandbox->SaveAndRescan())
				|| !TestFalse(TEXT("registry records the first tree on the other blackboard only")
					, RegistryRecordsReference(*ReboundHere, *Blackboard))
				|| !TestTrue(TEXT("registry records the second tree on this blackboard"), RegistryRecordsReference(*ReboundAway, *Blackboard)))
			{
				return;
			}
			ReboundHere->BlackboardAsset = Blackboard;
			ReboundAway->BlackboardAsset = Other;

			UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Old"), TEXT("New"));
			TestEqual(TEXT("tree rebound to the blackboard follows"), FBlackboardSandbox::SelectedKeyOf(*ReboundHere), FName(TEXT("New")));
			TestEqual(TEXT("tree rebound away keeps its key"), FBlackboardSandbox::SelectedKeyOf(*ReboundAway), FName(TEXT("Old")));
		});

		It(TEXT("repoints selectors nested in a struct and in an array of structs, as a Run EQS Query task holds them"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Old"), UBlackboardKeyType_Bool::StaticClass());
			AddLiveKey(Blackboard, TEXT("Other"), UBlackboardKeyType_Bool::StaticClass());
			UBehaviorTree* Tree = Sandbox->CreateBehaviorTree(*Blackboard, TEXT("Old"));
			UBTTask_RunEQSQuery* Task = NewObject<UBTTask_RunEQSQuery>(Tree, NAME_None, RF_Transactional);
			Task->EQSRequest.EQSQueryBlackboardKey.SelectedKeyName = TEXT("Old");
			FAIDynamicParam OnOld;
			OnOld.BBKey.SelectedKeyName = TEXT("Old");
			FAIDynamicParam OnOther;
			OnOther.BBKey.SelectedKeyName = TEXT("Other");
			Task->EQSRequest.QueryConfig = { OnOther, OnOld };

			UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Old"), TEXT("New"));
			TestEqual(TEXT("selector in the request struct follows")
				, Task->EQSRequest.EQSQueryBlackboardKey.SelectedKeyName, FName(TEXT("New")));
			TestEqual(TEXT("selector in the query parameter array follows")
				, Task->EQSRequest.QueryConfig[1].BBKey.SelectedKeyName, FName(TEXT("New")));
			TestEqual(TEXT("a nested selector on another key is untouched")
				, Task->EQSRequest.QueryConfig[0].BBKey.SelectedKeyName, FName(TEXT("Other")));
		});

		It(TEXT("repoints a selector in the instanced struct default of a struct value-or-key binding, as a Set Struct Key task holds it")
			, [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Old"), UBlackboardKeyType_Bool::StaticClass());
			UBehaviorTree* Tree = Sandbox->CreateBehaviorTree(*Blackboard, TEXT("Old"));
			// the task class, its binding and the parameter struct are not exported, so they are reached through reflection
			UClass* TaskClass = FindObject<UClass>(nullptr, TEXT("/Script/AIModule.BTTask_SetKeyValueStruct"));
			const UScriptStruct* ParamStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/AIModule.AIDynamicParam"));
			if (!TestNotNull(TEXT("task class found"), TaskClass) || !TestNotNull(TEXT("parameter struct found"), ParamStruct))
			{
				return;
			}
			const FStructProperty* BindingProperty = FindFProperty<FStructProperty>(TaskClass, TEXT("Value"));
			if (!TestNotNull(TEXT("binding found"), BindingProperty))
			{
				return;
			}
			const FStructProperty* DefaultProperty = FindFProperty<FStructProperty>(BindingProperty->Struct, TEXT("DefaultValue"));
			if (!TestNotNull(TEXT("binding default found"), DefaultProperty))
			{
				return;
			}
			UBTTaskNode* Task = NewObject<UBTTaskNode>(Tree, TaskClass, NAME_None, RF_Transactional);
			FInstancedStruct* Default =
				DefaultProperty->ContainerPtrToValuePtr<FInstancedStruct>(BindingProperty->ContainerPtrToValuePtr<void>(Task));
			FAIDynamicParam OnOld;
			OnOld.BBKey.SelectedKeyName = TEXT("Old");
			Default->InitializeAs(ParamStruct, reinterpret_cast<const uint8*>(&OnOld));

			UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Old"), TEXT("New"));
			if (TestTrue(TEXT("default still holds the parameter"), Default->GetScriptStruct() == ParamStruct))
			{
				const FAIDynamicParam& Renamed = *reinterpret_cast<const FAIDynamicParam*>(Default->GetMemory());
				TestEqual(TEXT("selector in the binding's default follows"), Renamed.BBKey.SelectedKeyName, FName(TEXT("New")));
			}
		});

		It(TEXT("renames in case only"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("mixed"), UBlackboardKeyType_Bool::StaticClass());

			const FString RaisedCase = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("mixed"), TEXT("MIXED"));
			});
			TestTrue(TEXT("case-only rename raised nothing"), RaisedCase.IsEmpty());
			const FBlackboardEntry* Entry = Blackboard->GetKey(Blackboard->GetKeyID(TEXT("mixed")));
			if (TestNotNull(TEXT("key still found"), Entry))
			{
				TestEqualSensitive(TEXT("display case updated"), Entry->EntryName.ToString(), FString(TEXT("MIXED")));
			}
		});

		// the persistent key exists only while the AI system adds it (bAddBlackboardSelfKey), so the spec is registered under that config
		if (GET_AI_CONFIG_VAR(bAddBlackboardSelfKey))
		{
			It(TEXT("refuses to rename or remove the AI system's persistent key"), [this]()
			{
				UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
				if (!TestEqual(TEXT("persistent key present")
					, UBlackboardEditingSubsystem::GetKeyOwner(Blackboard, FBlackboard::KeySelf), Blackboard))
				{
					return;
				}

				const FString RaisedSelf = CaptureRaise([Blackboard]()
				{
					UBlackboardEditingSubsystem::RenameKey(Blackboard, FBlackboard::KeySelf, TEXT("Me"));
				});
				TestTrue(TEXT("persistent key rename raised"), RaisedSelf.Contains(TEXT("persistent")));
				const FString RaisedRemove = CaptureRaise([Blackboard]()
				{
					UBlackboardEditingSubsystem::RemoveKey(Blackboard, FBlackboard::KeySelf);
				});
				TestTrue(TEXT("persistent key removal raised"), RaisedRemove.Contains(TEXT("persistent")));
				TestEqual(TEXT("persistent key still owned by the blackboard")
					, UBlackboardEditingSubsystem::GetKeyOwner(Blackboard, FBlackboard::KeySelf), Blackboard);
			});
		}

		It(TEXT("refuses a remove or rename the game's key update handlers would undo, on a root or a derived blackboard, and renames another key")
			, [this]()
		{
			const FName Persistent = TEXT("TestPersistent");
			const FDelegateHandle Handle = UBlackboardData::OnUpdateKeys.AddLambda([Persistent](UBlackboardData* Asset)
			{
				Asset->UpdatePersistentKey<UBlackboardKeyType_Bool>(Persistent);
			});
			ON_SCOPE_EXIT
			{
				UBlackboardData::OnUpdateKeys.Remove(Handle);
			};
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			// as on load, where the handlers add the game's persistent keys
			Blackboard->UpdateParentKeys();
			AddLiveKey(Blackboard, TEXT("Other"), UBlackboardKeyType_Float::StaticClass());
			if (!TestEqual(TEXT("persistent key added by the handler")
				, UBlackboardEditingSubsystem::GetKeyOwner(Blackboard, Persistent), Blackboard))
			{
				return;
			}
			const TArray<FName> Before = UBlackboardEditingSubsystem::GetKeyNames(Blackboard);

			const FString RaisedRemove = CaptureRaise([Blackboard, Persistent]()
			{
				UBlackboardEditingSubsystem::RemoveKey(Blackboard, Persistent);
			});
			TestTrue(TEXT("removal raised naming the handlers")
				, RaisedRemove.Contains(TEXT("OnUpdateKeys")) && RaisedRemove.Contains(TEXT("re-add")));
			const FString RaisedRename = CaptureRaise([Blackboard, Persistent]()
			{
				UBlackboardEditingSubsystem::RenameKey(Blackboard, Persistent, TEXT("Renamed"));
			});
			TestTrue(TEXT("rename raised naming the handlers"), RaisedRename.Contains(TEXT("OnUpdateKeys")));
			TestTrue(TEXT("keys unchanged"), UBlackboardEditingSubsystem::GetKeyNames(Blackboard) == Before);

			const FString RaisedOther = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Other"), TEXT("Renamed"));
			});
			TestTrue(TEXT("renaming another key raised nothing"), RaisedOther.IsEmpty());
			const TArray<FName> After = UBlackboardEditingSubsystem::GetKeyNames(Blackboard);
			TestTrue(TEXT("other key renamed"), After.Contains(FName(TEXT("Renamed"))) && !After.Contains(FName(TEXT("Other"))));
			TestTrue(TEXT("persistent key kept"), After.Contains(Persistent));

			// a parent the handlers never ran on lacks the persistent key, so a derived blackboard may declare its name, which they drop
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			AddLiveKey(Child, TEXT("Own"), UBlackboardKeyType_Bool::StaticClass());
			const FString RaisedChild = CaptureRaise([Child, Persistent]()
			{
				UBlackboardEditingSubsystem::RenameKey(Child, TEXT("Own"), Persistent);
			});
			TestTrue(TEXT("renaming a derived key to the persistent name raised"), RaisedChild.Contains(TEXT("reserved")));
			TestTrue(TEXT("derived key kept"), UBlackboardEditingSubsystem::GetKeyNames(Child).Contains(FName(TEXT("Own"))));
			int32 TransientDerived = 0;
			for (TObjectIterator<UBlackboardData> It; It; ++It)
			{
				TransientDerived += (It->IsChildOf(*Parent) && It->GetOutermost() == GetTransientPackage()) ? 1 : 0;
			}
			TestEqual(TEXT("the dry run's duplicate of the derived blackboard does not pass for another child of its parent"), TransientDerived, 0);
		});

		It(TEXT("repoints a tree bound to a derived blackboard"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("Old"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			UBehaviorTree* Tree = Sandbox->CreateBehaviorTree(*Child, TEXT("Old"));
			if (!TestTrue(TEXT("fixtures saved and scanned"), Sandbox->SaveAndRescan()))
			{
				return;
			}

			UBlackboardEditingSubsystem::RenameKey(Parent, TEXT("Old"), TEXT("New"));
			TestEqual(TEXT("derived tree's selector follows"), FBlackboardSandbox::SelectedKeyOf(*Tree), FName(TEXT("New")));
		});

		It(TEXT("is one undo transaction covering the tree's selector"), [this]()
		{
			if (!TestNotNull(TEXT("transaction buffer available"), GEditor ? GEditor->Trans.Get() : nullptr))
			{
				return;
			}
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Old"), UBlackboardKeyType_Bool::StaticClass());
			UBehaviorTree* Tree = Sandbox->CreateBehaviorTree(*Blackboard, TEXT("Old"));
			if (!TestTrue(TEXT("fixtures saved and scanned"), Sandbox->SaveAndRescan()))
			{
				return;
			}
			TestTransactions->GetBuffer().Reset(NSLOCTEXT("BlackboardEditingSubsystemTest", "UndoRenameKey", "Clear before the undo check"));

			UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Old"), TEXT("New"));
			TestEqual(TEXT("renamed"), FBlackboardSandbox::SelectedKeyOf(*Tree), FName(TEXT("New")));

			TestTrue(TEXT("undo succeeded"), GEditor->UndoTransaction());
			TestTrue(TEXT("key name restored"), UBlackboardEditingSubsystem::GetKeyNames(Blackboard).Contains(FName(TEXT("Old"))));
			TestEqual(TEXT("selector restored"), FBlackboardSandbox::SelectedKeyOf(*Tree), FName(TEXT("Old")));
		});

		It(TEXT("raises when the new name is taken, in this blackboard or by its parent"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("Inherited"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard(Parent);
			AddLiveKey(Blackboard, TEXT("A"), UBlackboardKeyType_Bool::StaticClass());
			AddLiveKey(Blackboard, TEXT("B"), UBlackboardKeyType_Bool::StaticClass());

			const FString RaisedOwn = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("A"), TEXT("B"));
			});
			TestTrue(TEXT("own duplicate raised"), RaisedOwn.Contains(TEXT("already exists")));
			const FString RaisedInherited = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("A"), TEXT("Inherited"));
			});
			TestTrue(TEXT("inherited collision raised naming the parent")
				, RaisedInherited.Contains(TEXT("inherited")) && RaisedInherited.Contains(Parent->GetName()));
			TestTrue(TEXT("key unchanged"), UBlackboardEditingSubsystem::GetKeyNames(Blackboard).Contains(FName(TEXT("A"))));
		});

		It(TEXT("raises for an unknown or inherited key, a None name, and a null blackboard"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("Inherited"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard(Parent);
			AddLiveKey(Blackboard, TEXT("Own"), UBlackboardKeyType_Bool::StaticClass());

			const FString RaisedUnknown = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Missing"), TEXT("Anything"));
			});
			TestTrue(TEXT("unknown key raised listing the keys"), RaisedUnknown.Contains(TEXT("not found")) && RaisedUnknown.Contains(TEXT("Own")));
			const FString RaisedInherited = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Inherited"), TEXT("Anything"));
			});
			TestTrue(TEXT("inherited key raised naming the owner")
				, RaisedInherited.Contains(TEXT("inherited")) && RaisedInherited.Contains(Parent->GetName()));
			const FString RaisedNone = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Own"), NAME_None);
			});
			TestTrue(TEXT("None name raised"), RaisedNone.Contains(TEXT("NewName is None")));
			const FString RaisedNull = CaptureRaise([]()
			{
				UBlackboardEditingSubsystem::RenameKey(nullptr, TEXT("Own"), TEXT("Other"));
			});
			TestTrue(TEXT("null blackboard raised"), RaisedNull.Contains(TEXT("Blackboard is null")));
		});

		It(TEXT("raises when the new name is declared by a derived blackboard, and leaves the key as is for the same name"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("Old"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			AddLiveKey(Child, TEXT("Taken"), UBlackboardKeyType_Bool::StaticClass());

			const FString RaisedDerived = CaptureRaise([Parent]()
			{
				UBlackboardEditingSubsystem::RenameKey(Parent, TEXT("Old"), TEXT("Taken"));
			});
			TestTrue(TEXT("derived collision raised naming the child")
				, RaisedDerived.Contains(TEXT("derived")) && RaisedDerived.Contains(Child->GetName()));

			const FString RaisedSame = CaptureRaise([Parent]()
			{
				UBlackboardEditingSubsystem::RenameKey(Parent, TEXT("Old"), TEXT("Old"));
			});
			TestTrue(TEXT("same name raises nothing"), RaisedSame.IsEmpty());
			TestTrue(TEXT("key unchanged"), UBlackboardEditingSubsystem::GetKeyNames(Parent).Contains(FName(TEXT("Old"))));
		});

		It(TEXT("raises for a blackboard in a read-only folder, before any change"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Old"), UBlackboardKeyType_Bool::StaticClass());
			FString Raised;
			{
				FScopedReadOnlyFolder ReadOnly(Sandbox->Folder());
				Raised = CaptureRaise([Blackboard]()
				{
					UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Old"), TEXT("New"));
				});
			}
			TestTrue(TEXT("raised as read-only"), Raised.Contains(TEXT("read-only")));
			TestTrue(TEXT("key unchanged"), UBlackboardEditingSubsystem::GetKeyNames(Blackboard).Contains(FName(TEXT("Old"))));
		});

		It(TEXT("raises naming the derived blackboard when its read-only tree blocks a parent key rename"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("Old"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			UBehaviorTree* Tree = Sandbox->CreateBehaviorTree(*Child, TEXT("Old"), TEXT("ReadOnlyTrees"));
			if (!TestTrue(TEXT("fixtures saved and scanned"), Sandbox->SaveAndRescan()))
			{
				return;
			}

			FString Raised;
			{
				FScopedReadOnlyFolder ReadOnly(Sandbox->Folder() / TEXT("ReadOnlyTrees"));
				Raised = CaptureRaise([Parent]()
				{
					UBlackboardEditingSubsystem::RenameKey(Parent, TEXT("Old"), TEXT("New"));
				});
			}
			TestTrue(TEXT("raised for the read-only tree"), Raised.Contains(TEXT("read-only")));
			TestTrue(TEXT("names the tree"), Raised.Contains(Tree->GetName()));
			TestTrue(TEXT("names the derived blackboard it is bound to"), Raised.Contains(Child->GetName()));
			TestTrue(TEXT("key unchanged"), UBlackboardEditingSubsystem::GetKeyNames(Parent).Contains(FName(TEXT("Old"))));
		});

		It(TEXT("raises before any change when a referencing tree is in a read-only folder"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Old"), UBlackboardKeyType_Bool::StaticClass());
			UBehaviorTree* Tree = Sandbox->CreateBehaviorTree(*Blackboard, TEXT("Old"), TEXT("ReadOnlyTrees"));
			if (!TestTrue(TEXT("fixtures saved and scanned"), Sandbox->SaveAndRescan()))
			{
				return;
			}

			FString Raised;
			{
				FScopedReadOnlyFolder ReadOnly(Sandbox->Folder() / TEXT("ReadOnlyTrees"));
				Raised = CaptureRaise([Blackboard]()
				{
					UBlackboardEditingSubsystem::RenameKey(Blackboard, TEXT("Old"), TEXT("New"));
				});
			}
			TestTrue(TEXT("raised naming the tree as read-only"), Raised.Contains(TEXT("read-only")) && Raised.Contains(Tree->GetName()));
			TestTrue(TEXT("and the blackboard it is bound to"), Raised.Contains(Blackboard->GetName()));
			TestTrue(TEXT("key unchanged"), UBlackboardEditingSubsystem::GetKeyNames(Blackboard).Contains(FName(TEXT("Old"))));
			TestEqual(TEXT("selector unchanged"), FBlackboardSandbox::SelectedKeyOf(*Tree), FName(TEXT("Old")));
		});
	});

	Describe(TEXT("SetParent"), [this]()
	{
		It(TEXT("inherits the parent's keys, on the blackboard and its children, and drops its own SelfActor key"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("FromParent"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Own"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Child = Sandbox->CreateBlackboard(Blackboard);
			// the persistent key exists only while the AI system adds it
			const bool bSelfKeyIsManaged = GET_AI_CONFIG_VAR(bAddBlackboardSelfKey);
			if (bSelfKeyIsManaged)
			{
				TestTrue(TEXT("root blackboard has the persistent SelfActor key before")
					, Blackboard->GetKeyID(FBlackboard::KeySelf) != FBlackboard::InvalidKey);
			}

			const FString Raised = CaptureRaise([Blackboard, Parent]()
			{
				UBlackboardEditingSubsystem::SetParent(Blackboard, Parent);
			});
			TestTrue(TEXT("nothing raised"), Raised.IsEmpty());
			TestEqual(TEXT("parent set"), Blackboard->Parent.Get(), Parent);
			const auto IsFromParent = [](const FBlackboardEntry& Entry) { return Entry.EntryName == TEXT("FromParent"); };
			TestTrue(TEXT("parent key cached on the blackboard"), Blackboard->ParentKeys.ContainsByPredicate(IsFromParent));
			TestTrue(TEXT("parent key cached on the child"), Child->ParentKeys.ContainsByPredicate(IsFromParent));
			TestEqual(TEXT("child's first key ID follows the new chain"), static_cast<int32>(Child->GetFirstKeyID()), Blackboard->GetNumKeys());
			if (bSelfKeyIsManaged)
			{
				TestEqual(TEXT("blackboard's own SelfActor key dropped; the root's is inherited")
					, UBlackboardEditingSubsystem::GetKeyOwner(Blackboard, FBlackboard::KeySelf), Parent);
			}
			TestTrue(TEXT("chain valid"), Blackboard->IsValid() && Child->IsValid());
		});

		It(TEXT("clears the parent with null"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("Extra"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard(Parent);
			UBlackboardData* Child = Sandbox->CreateBlackboard(Blackboard);
			const int32 ChildFirstKeyBefore = Child->GetFirstKeyID();
			TestEqual(TEXT("child's first key ID counts the parent's keys before"), ChildFirstKeyBefore, Parent->GetNumKeys());

			UBlackboardEditingSubsystem::SetParent(Blackboard, nullptr);
			TestNull(TEXT("parent cleared"), Blackboard->Parent.Get());
			TestEqual(TEXT("no inherited keys cached"), Blackboard->ParentKeys.Num(), 0);
			if (GET_AI_CONFIG_VAR(bAddBlackboardSelfKey))
			{
				TestEqual(TEXT("persistent SelfActor key re-added as the blackboard's own")
					, UBlackboardEditingSubsystem::GetKeyOwner(Blackboard, FBlackboard::KeySelf), Blackboard);
			}
			TestNotEqual(TEXT("child's first key ID moved"), static_cast<int32>(Child->GetFirstKeyID()), ChildFirstKeyBefore);
			TestEqual(TEXT("child's first key ID follows the shortened chain"), static_cast<int32>(Child->GetFirstKeyID()), Blackboard->GetNumKeys());
		});

		It(TEXT("is one undo transaction that restores the chain caches on the blackboard and its children"), [this]()
		{
			if (!TestNotNull(TEXT("transaction buffer available"), GEditor ? GEditor->Trans.Get() : nullptr))
			{
				return;
			}
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("FromParent"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardData* Child = Sandbox->CreateBlackboard(Blackboard);
			const int32 ChildFirstKeyBefore = Child->GetFirstKeyID();
			TestTransactions->GetBuffer().Reset(NSLOCTEXT("BlackboardEditingSubsystemTest", "UndoSetParent", "Clear before the undo check"));

			UBlackboardEditingSubsystem::SetParent(Blackboard, Parent);
			TestEqual(TEXT("parent set"), Blackboard->Parent.Get(), Parent);
			TestTrue(TEXT("parent key cached before undo"), Blackboard->ParentKeys.Num() > 0);
			TestNotEqual(TEXT("child's first key ID moved before undo"), static_cast<int32>(Child->GetFirstKeyID()), ChildFirstKeyBefore);

			TestTrue(TEXT("undo succeeded"), GEditor->UndoTransaction());
			TestNull(TEXT("parent restored to none"), Blackboard->Parent.Get());
			TestEqual(TEXT("inherited key cache emptied"), Blackboard->ParentKeys.Num(), 0);
			if (GET_AI_CONFIG_VAR(bAddBlackboardSelfKey))
			{
				TestTrue(TEXT("persistent SelfActor key back on the blackboard")
					, Blackboard->GetKeyID(FBlackboard::KeySelf) != FBlackboard::InvalidKey);
			}
			TestEqual(TEXT("child's first key ID restored"), static_cast<int32>(Child->GetFirstKeyID()), ChildFirstKeyBefore);
		});

		It(TEXT("setting the current parent again changes nothing and opens no transaction"), [this]()
		{
			if (!TestNotNull(TEXT("editor available"), GEditor) || !TestNotNull(TEXT("transaction buffer available"), GEditor->Trans.Get()))
			{
				return;
			}
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard(Parent);
			TestTransactions->GetBuffer().Reset(NSLOCTEXT("BlackboardEditingSubsystemTest", "NoOpSetParent", "Clear before the no-op check"));

			const FString Raised = CaptureRaise([Blackboard, Parent]()
			{
				UBlackboardEditingSubsystem::SetParent(Blackboard, Parent);
			});
			TestTrue(TEXT("nothing raised"), Raised.IsEmpty());
			TestEqual(TEXT("parent unchanged"), Blackboard->Parent.Get(), Parent);
			TestFalse(TEXT("no transaction recorded"), GEditor->Trans->CanUndo());
		});

		It(TEXT("raises when one of its own keys is declared by a grandparent in the new chain"), [this]()
		{
			UBlackboardData* Grandparent = Sandbox->CreateBlackboard();
			AddLiveKey(Grandparent, TEXT("Clash"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Parent = Sandbox->CreateBlackboard(Grandparent);
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Clash"), UBlackboardKeyType_Bool::StaticClass());

			const FString Raised = CaptureRaise([Blackboard, Parent]()
			{
				UBlackboardEditingSubsystem::SetParent(Blackboard, Parent);
			});
			TestTrue(TEXT("names the key and the grandparent"), Raised.Contains(TEXT("'Clash'")) && Raised.Contains(Grandparent->GetName()));
			TestNull(TEXT("parent unchanged"), Blackboard->Parent.Get());
		});

		It(TEXT("raises for a cycle, leaving the parent unchanged"), [this]()
		{
			UBlackboardData* Root = Sandbox->CreateBlackboard();
			UBlackboardData* Child = Sandbox->CreateBlackboard(Root);
			UBlackboardData* Grandchild = Sandbox->CreateBlackboard(Child);

			const FString Raised = CaptureRaise([Root, Grandchild]()
			{
				UBlackboardEditingSubsystem::SetParent(Root, Grandchild);
			});
			TestTrue(TEXT("raised as a cycle"), Raised.Contains(TEXT("cycle")));
			TestTrue(TEXT("names the chain"), Raised.Contains(Grandchild->GetName()) && Raised.Contains(Child->GetName()));
			TestNull(TEXT("root's parent unchanged"), Root->Parent.Get());
		});

		It(TEXT("raises for the blackboard itself"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			const FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::SetParent(Blackboard, Blackboard);
			});
			TestTrue(TEXT("raised as a cycle"), Raised.Contains(TEXT("cycle")));
			TestNull(TEXT("parent unchanged"), Blackboard->Parent.Get());
		});

		It(TEXT("raises when one of its own keys is declared in the new chain, naming key and owner"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("Clash"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Clash"), UBlackboardKeyType_Bool::StaticClass());

			const FString Raised = CaptureRaise([Blackboard, Parent]()
			{
				UBlackboardEditingSubsystem::SetParent(Blackboard, Parent);
			});
			TestTrue(TEXT("names the key"), Raised.Contains(TEXT("'Clash'")));
			TestTrue(TEXT("names the owner"), Raised.Contains(Parent->GetName()));
			TestNull(TEXT("parent unchanged"), Blackboard->Parent.Get());
		});

		It(TEXT("raises when a derived blackboard's key is declared in the new chain"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("Clash"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardData* Child = Sandbox->CreateBlackboard(Blackboard);
			AddLiveKey(Child, TEXT("Clash"), UBlackboardKeyType_Bool::StaticClass());

			const FString Raised = CaptureRaise([Blackboard, Parent]()
			{
				UBlackboardEditingSubsystem::SetParent(Blackboard, Parent);
			});
			TestTrue(TEXT("names the key and the derived blackboard"), Raised.Contains(TEXT("'Clash'")) && Raised.Contains(Child->GetName()));
			TestNull(TEXT("parent unchanged"), Blackboard->Parent.Get());
		});

		It(TEXT("raises for a null blackboard and for a read-only folder"), [this]()
		{
			const FString RaisedNull = CaptureRaise([]()
			{
				UBlackboardEditingSubsystem::SetParent(nullptr, nullptr);
			});
			TestTrue(TEXT("raised about the blackboard"), RaisedNull.Contains(TEXT("Blackboard is null")));

			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			FString RaisedReadOnly;
			{
				FScopedReadOnlyFolder ReadOnly(Sandbox->Folder());
				RaisedReadOnly = CaptureRaise([Blackboard, Parent]()
				{
					UBlackboardEditingSubsystem::SetParent(Blackboard, Parent);
				});
			}
			TestTrue(TEXT("raised as read-only"), RaisedReadOnly.Contains(TEXT("read-only")));
			TestNull(TEXT("parent unchanged"), Blackboard->Parent.Get());
		});

		It(TEXT("GetParent answers null for a root blackboard, the parent once set, and raises for a null blackboard"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();

			FString Raised = CaptureRaise([this, Blackboard]()
			{
				TestNull(TEXT("no parent yet"), UBlackboardEditingSubsystem::GetParent(Blackboard));
			});
			TestTrue(TEXT("a root blackboard raised nothing"), Raised.IsEmpty());

			UBlackboardEditingSubsystem::SetParent(Blackboard, Parent);
			TestEqual(TEXT("parent answered"), UBlackboardEditingSubsystem::GetParent(Blackboard), Parent);

			Raised = CaptureRaise([]()
			{
				UBlackboardEditingSubsystem::GetParent(nullptr);
			});
			TestTrue(TEXT("null blackboard raised"), Raised.Contains(TEXT("Blackboard is null")));
		});

		// Python specs register only while Python can run commands
		if (IsPythonLoaded())
		{
			It(TEXT("refuses the raw parent property from Python"), [this]()
			{
				UBlackboardData* Parent = Sandbox->CreateBlackboard();
				UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
				TestEqual(TEXT("GetParent answers from Python")
					, PythonVerdict(TEXT("assert unreal.BlackboardEditingSubsystem.get_parent(bb) is None"), *Blackboard), FString(TEXT("accepted")));
				// a property write of the same shape on an exported property is accepted, so a refusal below is the hiding
				UBlackboardKeyType* Vector = AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass());
				if (!TestNotNull(TEXT("vector key added"), Vector))
				{
					return;
				}
				TestEqual(TEXT("an exported property write is accepted")
					, PythonVerdict(FString::Printf(
						TEXT("unreal.find_object(None, '%s').set_editor_property('default_value', unreal.Vector(1, 2, 3))")
						, *Vector->GetPathName()), *Blackboard)
					, FString(TEXT("accepted")));

				const FString Write = FString::Printf(
					TEXT("bb.set_editor_property('parent', unreal.find_object(None, '%s'))"), *Parent->GetPathName());
				TestEqual(TEXT("parent write refused"), PythonVerdict(Write, *Blackboard), FString(TEXT("refused")));
				TestNull(TEXT("parent unchanged"), Blackboard->Parent.Get());
				TestEqual(TEXT("parent read refused")
					, PythonVerdict(TEXT("bb.get_editor_property('parent')"), *Blackboard), FString(TEXT("refused")));
			});
		}
	});

	Describe(TEXT("Open editors"), [this]()
	{
		It(TEXT("an edit notifies the views of the blackboard and of its loaded derived blackboards, once their inherited keys are rebuilt"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			UBlackboardData* Grandchild = Sandbox->CreateBlackboard(Child);
			UBlackboardData* Unrelated = Sandbox->CreateBlackboard();

			TMap<const UBlackboardData*, int32> Notified;
			bool bGrandchildInheritedTheKey = false;
			const FDelegateHandle Handle = UE::BehaviorTreeEditor::Delegates::OnBlackboardKeyChanged.AddLambda(
				[Grandchild, &Notified, &bGrandchildInheritedTheKey](const UBlackboardData& Asset, FBlackboardEntry* const)
				{
					++Notified.FindOrAdd(&Asset);
					if (&Asset == Grandchild)
					{
						bGrandchildInheritedTheKey = Grandchild->ParentKeys.ContainsByPredicate([](const FBlackboardEntry& Entry)
						{
							return Entry.EntryName == TEXT("Added");
						});
					}
				});
			AddLiveKey(Parent, TEXT("Added"), UBlackboardKeyType_Bool::StaticClass());
			UE::BehaviorTreeEditor::Delegates::OnBlackboardKeyChanged.Remove(Handle);

			TestEqual(TEXT("the edited blackboard notified once"), Notified.FindRef(Parent), 1);
			TestEqual(TEXT("the child notified once"), Notified.FindRef(Child), 1);
			TestEqual(TEXT("the grandchild notified once"), Notified.FindRef(Grandchild), 1);
			TestEqual(TEXT("an unrelated blackboard not notified"), Notified.FindRef(Unrelated), 0);
			TestTrue(TEXT("the grandchild already inherited the new key when notified"), bGrandchildInheritedTheKey);
		});
	});

	Describe(TEXT("Asset reference filter"), [this]()
	{
		It(TEXT("SetParent, the Object key default and CopyKey raise for an asset the filter refuses, before any change"), [this]()
		{
			if (!TestNotNull(TEXT("editor available"), GEditor))
			{
				return;
			}
			UBlackboardData* Refused = Sandbox->CreateBlackboard();
			UBlackboardData* Allowed = Sandbox->CreateBlackboard();
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Object* Key = Cast<UBlackboardKeyType_Object>(
				AddLiveKey(Blackboard, TEXT("Target"), UBlackboardKeyType_Object::StaticClass()));
			UBlackboardData* Source = Sandbox->CreateBlackboard();
			AddLiveKey(Source, TEXT("Pointing"), UBlackboardKeyType_Object::StaticClass());
			UBlackboardEditingSubsystem::SetObjectKeyBaseClass(Source, TEXT("Pointing"), UBlackboardData::StaticClass());
			UBlackboardEditingSubsystem::SetObjectKeyDefaultValue(Source, TEXT("Pointing"), Refused);
			if (!TestNotNull(TEXT("object key added"), Key)
				|| !TestEqual(TEXT("source key points at the refused asset before the filter applies")
					, UBlackboardEditingSubsystem::GetObjectKeyDefaultValue(Source, TEXT("Pointing")), static_cast<UObject*>(Refused)))
			{
				return;
			}

			FScopedRefusedReferences Refusing(*Refused);
			FString Raised = CaptureRaise([Blackboard, Refused]()
			{
				UBlackboardEditingSubsystem::SetParent(Blackboard, Refused);
			});
			TestTrue(TEXT("refused parent raised naming the filter's reason")
				, Raised.Contains(TEXT("cannot reference")) && Raised.Contains(TEXT("refused by the test filter")));
			TestNull(TEXT("parent unchanged"), Blackboard->Parent.Get());

			Raised = CaptureRaise([Blackboard, Refused]()
			{
				UBlackboardEditingSubsystem::SetObjectKeyDefaultValue(Blackboard, TEXT("Target"), Refused);
			});
			TestTrue(TEXT("refused default raised"), Raised.Contains(TEXT("cannot reference")));
			TestNull(TEXT("default unchanged"), Key->DefaultValue.Get());

			Raised = CaptureRaise([Source, Blackboard]()
			{
				CopyLiveKey(Source, TEXT("Pointing"), Blackboard);
			});
			TestTrue(TEXT("copying a key that references the refused asset raised"), Raised.Contains(TEXT("cannot reference")));
			TestFalse(TEXT("no copy added"), UBlackboardEditingSubsystem::GetKeyNames(Blackboard).Contains(FName(TEXT("Pointing"))));

			Raised = CaptureRaise([Blackboard, Allowed]()
			{
				UBlackboardEditingSubsystem::SetObjectKeyDefaultValue(Blackboard, TEXT("Target"), Allowed);
				UBlackboardEditingSubsystem::SetParent(Blackboard, Allowed);
			});
			TestTrue(TEXT("an asset the filter allows raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("allowed parent set"), Blackboard->Parent.Get(), Allowed);
		});

		It(TEXT("SetParent and SetEnumKeyType refuse a transient object for a blackboard in a package, and allow it for a transient one")
			, [this]()
		{
			UBlackboardData* TransientParent = NewObject<UBlackboardData>(GetTransientPackage(), NAME_None, RF_Transient);
			UEnum* TransientEnum = MakeEnum(TEXT("EBlackboardEditingSpecTransient"), {{TEXT("First"), 0}, {TEXT("Second"), 1}});
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Mood"), UBlackboardKeyType_Enum::StaticClass());

			FString Raised = CaptureRaise([Blackboard, TransientParent]()
			{
				UBlackboardEditingSubsystem::SetParent(Blackboard, TransientParent);
			});
			TestTrue(TEXT("a transient parent raised"), Raised.Contains(TEXT("belongs to no asset")));
			TestNull(TEXT("parent unchanged"), Blackboard->Parent.Get());
			Raised = CaptureRaise([Blackboard, TransientEnum]()
			{
				UBlackboardEditingSubsystem::SetEnumKeyType(Blackboard, TEXT("Mood"), TransientEnum);
			});
			TestTrue(TEXT("a transient enum raised"), Raised.Contains(TEXT("belongs to no asset")));
			TestNull(TEXT("enum unchanged"), UBlackboardEditingSubsystem::GetEnumKeyType(Blackboard, TEXT("Mood")));

			UBlackboardData* TransientBlackboard = NewObject<UBlackboardData>(GetTransientPackage(), NAME_None, RF_Transient);
			AddLiveKey(TransientBlackboard, TEXT("Mood"), UBlackboardKeyType_Enum::StaticClass());
			Raised = CaptureRaise([TransientBlackboard, TransientParent, TransientEnum]()
			{
				UBlackboardEditingSubsystem::SetParent(TransientBlackboard, TransientParent);
				UBlackboardEditingSubsystem::SetEnumKeyType(TransientBlackboard, TEXT("Mood"), TransientEnum);
			});
			TestTrue(TEXT("both allowed on a transient blackboard"), Raised.IsEmpty());
			TestEqual(TEXT("transient parent set"), TransientBlackboard->Parent.Get(), TransientParent);
			TestEqual(TEXT("transient enum set")
				, UBlackboardEditingSubsystem::GetEnumKeyType(TransientBlackboard, TEXT("Mood")), static_cast<UEnum*>(TransientEnum));
		});

		It(TEXT("CopyKey, ApplyKeyType and the Struct key default check every element of a fixed-size array"), [this]()
		{
			if (!TestNotNull(TEXT("editor available"), GEditor))
			{
				return;
			}
			UBlackboardData* Refused = Sandbox->CreateBlackboard();
			UBlackboardData* Source = Sandbox->CreateBlackboard();
			FBlackboardEntry& SourceEntry = Source->Keys.AddDefaulted_GetRef();
			SourceEntry.EntryName = TEXT("Cell");
			UBlackboardEditingTestKeyType* SourceKey = NewObject<UBlackboardEditingTestKeyType>(Source, NAME_None, RF_Transactional);
			SourceKey->References[1] = Refused;
			SourceEntry.KeyType = SourceKey;
			NotifyRawKeysWrite(*Source);
			AddLiveKey(Source, TEXT("SourceShape"), UBlackboardKeyType_Struct::StaticClass());
			UBlackboardEditingSubsystem::SetStructKeyType(Source, TEXT("SourceShape"), FBlackboardEditingTestReferences::StaticStruct());
			FBlackboardEditingTestReferences SourceShapeValue;
			SourceShapeValue.References[1] = Refused;
			UBlackboardEditingSubsystem::SetStructKeyDefaultValue(Source, TEXT("SourceShape"), FInstancedStruct::Make(SourceShapeValue));
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			FBlackboardEntry& Entry = Blackboard->Keys.AddDefaulted_GetRef();
			Entry.EntryName = TEXT("Own");
			UBlackboardEditingTestKeyType* Live = NewObject<UBlackboardEditingTestKeyType>(Blackboard, NAME_None, RF_Transactional);
			Entry.KeyType = Live;
			NotifyRawKeysWrite(*Blackboard);
			UBlackboardEditingTestKeyType* Copy =
				Cast<UBlackboardEditingTestKeyType>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Own")));
			AddLiveKey(Blackboard, TEXT("Shape"), UBlackboardKeyType_Struct::StaticClass());
			UBlackboardEditingSubsystem::SetStructKeyType(Blackboard, TEXT("Shape"), FBlackboardEditingTestReferences::StaticStruct());
			if (!TestNotNull(TEXT("copy returned"), Copy)
				|| !TestEqual(TEXT("struct key holds the test struct")
					, UBlackboardEditingSubsystem::GetStructKeyType(Blackboard, TEXT("Shape")), FBlackboardEditingTestReferences::StaticStruct()))
			{
				return;
			}

			FScopedRefusedReferences Refusing(*Refused);
			FString Raised = CaptureRaise([Source, Blackboard]()
			{
				CopyLiveKey(Source, TEXT("Cell"), Blackboard);
			});
			TestTrue(TEXT("copying a key whose second element references the refused asset raised")
				, Raised.Contains(TEXT("cannot reference")));
			TestFalse(TEXT("no copy added"), UBlackboardEditingSubsystem::GetKeyNames(Blackboard).Contains(FName(TEXT("Cell"))));
			Raised = CaptureRaise([Source, Blackboard]()
			{
				CopyLiveKey(Source, TEXT("SourceShape"), Blackboard);
			});
			TestTrue(TEXT("copying a Struct key whose default payload references the refused asset raised")
				, Raised.Contains(TEXT("cannot reference")));
			TestFalse(TEXT("no Struct key copy added"), UBlackboardEditingSubsystem::GetKeyNames(Blackboard).Contains(FName(TEXT("SourceShape"))));

			Copy->References[1] = Refused;
			Raised = CaptureRaise([Blackboard, Copy]()
			{
				UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Own"), Copy);
			});
			TestTrue(TEXT("applying a second element referencing the refused asset raised"), Raised.Contains(TEXT("cannot reference")));
			TestNull(TEXT("key's second element unchanged"), Live->References[1].Get());
			FBlackboardEditingTestReferences PayloadValue;
			PayloadValue.References[1] = Refused;
			UBlackboardEditingTestKeyType* PayloadCopy =
				Cast<UBlackboardEditingTestKeyType>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Own")));
			if (TestNotNull(TEXT("second copy returned"), PayloadCopy))
			{
				PayloadCopy->Payload = FInstancedStruct::Make(PayloadValue);
				Raised = CaptureRaise([Blackboard, PayloadCopy]()
				{
					UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Own"), PayloadCopy);
				});
				TestTrue(TEXT("applying an instanced struct payload referencing the refused asset raised")
					, Raised.Contains(TEXT("cannot reference")));
				TestFalse(TEXT("key's instanced struct setting unchanged"), Live->Payload.IsValid());
			}

			FBlackboardEditingTestReferences Value;
			Value.References[1] = Refused;
			Raised = CaptureRaise([Blackboard, &Value]()
			{
				UBlackboardEditingSubsystem::SetStructKeyDefaultValue(Blackboard, TEXT("Shape"), FInstancedStruct::Make(Value));
			});
			TestTrue(TEXT("a struct default referencing the refused asset raised"), Raised.Contains(TEXT("cannot reference")));
			const FInstancedStruct Kept = UBlackboardEditingSubsystem::GetStructKeyDefaultValue(Blackboard, TEXT("Shape"));
			const FBlackboardEditingTestReferences* KeptValue = Kept.GetPtr<FBlackboardEditingTestReferences>();
			if (TestNotNull(TEXT("default still the test struct"), KeptValue))
			{
				TestNull(TEXT("struct default unchanged"), KeptValue->References[1].Get());
			}
		});
	});

	Describe(TEXT("ApplyKeyType"), [this]()
	{
		It(TEXT("writes the settings changed on a copy as one undoable edit that reaches a derived blackboard, and again after an undo"), [this]()
		{
			if (!TestNotNull(TEXT("editor available"), GEditor) || !TestNotNull(TEXT("transaction buffer available"), GEditor->Trans.Get()))
			{
				return;
			}
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Vector* Live = Cast<UBlackboardKeyType_Vector>(
				AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
			UBlackboardData* Child = Sandbox->CreateBlackboard(Blackboard);
			UBlackboardKeyType_Vector* Copy = Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Spot")));
			if (!TestNotNull(TEXT("vector key added"), Live) || !TestNotNull(TEXT("copy returned"), Copy)
				|| !TestFalse(TEXT("default off before"), Live->bUseDefaultValue))
			{
				return;
			}
			// the toggle and the value it enables change together; the value's EditCondition is checked on the copy's final state
			TestTrue(TEXT("toggle written on the copy"), SetEditorProperty(*Copy
				, GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Vector, bUseDefaultValue), true) == EPropertyAccessResultFlags::Success);
			TestTrue(TEXT("value written on the copy"), SetEditorProperty(*Copy
				, GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Vector, DefaultValue), FVector(1.0, 2.0, 3.0)) == EPropertyAccessResultFlags::Success);
			TestTransactions->GetBuffer().Reset(NSLOCTEXT("BlackboardEditingSubsystemTest", "UndoApply", "Clear before the undo check"));

			bool bWritten = false;
			FString Raised = CaptureRaise([Blackboard, Copy, &bWritten]()
			{
				bWritten = UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy);
			});
			TestTrue(TEXT("nothing raised"), Raised.IsEmpty());
			TestTrue(TEXT("reported written"), bWritten);
			TestTrue(TEXT("toggle applied"), Live->bUseDefaultValue);
			TestEqual(TEXT("value applied"), Live->DefaultValue, FVector(1.0, 2.0, 3.0));
			const FBlackboardEntry* ChildView = Child->ParentKeys.FindByPredicate(
				[](const FBlackboardEntry& Entry) { return Entry.EntryName == TEXT("Spot"); });
			const UBlackboardKeyType_Vector* Inherited = ChildView ? Cast<UBlackboardKeyType_Vector>(ChildView->KeyType) : nullptr;
			TestTrue(TEXT("derived blackboard sees the applied value"), Inherited && Inherited->DefaultValue == FVector(1.0, 2.0, 3.0));
			TestEqual(TEXT("one transaction"), GEditor->Trans->GetQueueLength(), 1);

			TestFalse(TEXT("applying the same copy again writes nothing"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy));
			TestEqual(TEXT("and opens no transaction"), GEditor->Trans->GetQueueLength(), 1);

			TestTrue(TEXT("undo succeeded"), GEditor->UndoTransaction());
			TestFalse(TEXT("toggle restored"), Live->bUseDefaultValue);
			TestEqual(TEXT("value restored"), Live->DefaultValue, FVector::ZeroVector);

			Raised = CaptureRaise([Blackboard, Copy, &bWritten]()
			{
				bWritten = UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy);
			});
			TestTrue(TEXT("applying after the undo raised nothing"), Raised.IsEmpty());
			TestTrue(TEXT("and wrote again"), bWritten);
			TestEqual(TEXT("value applied again"), Live->DefaultValue, FVector(1.0, 2.0, 3.0));
		});

		It(TEXT("a copy applied once applies later edits: back to the original value, and a sub-micro change"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Vector* Live = Cast<UBlackboardKeyType_Vector>(
				AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
			UBlackboardKeyType_Vector* Copy = Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Spot")));
			if (!TestNotNull(TEXT("vector key added"), Live) || !TestNotNull(TEXT("copy returned"), Copy)
				|| !TestTrue(TEXT("the key starts at the zero vector, toggle off")
					, Live->DefaultValue == FVector::ZeroVector && !Live->bUseDefaultValue))
			{
				return;
			}
			Copy->bUseDefaultValue = true;
			Copy->DefaultValue = FVector(5.0, 5.0, 5.0);
			TestTrue(TEXT("first apply wrote"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy));

			// back to the value the copy started with
			Copy->DefaultValue = FVector::ZeroVector;
			FString Raised = CaptureRaise([Blackboard, Copy]() { UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy); });
			TestTrue(TEXT("reverting to the original value raised nothing"), Raised.IsEmpty());
			TestEqual(TEXT("and was written"), Live->DefaultValue, FVector::ZeroVector);

			// a change below the six decimals a text export keeps
			Copy->DefaultValue = FVector(1.0e-7, 0.0, 0.0);
			TestTrue(TEXT("a sub-micro change wrote"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy));
			TestTrue(TEXT("and reached the key exactly"), Live->DefaultValue.X == 1.0e-7);

			// someone else changes a setting this copy applied, then the copy edits it too
			UBlackboardEditingSubsystem::SetVectorKeyDefaultValue(Blackboard, TEXT("Spot"), FVector(8.0, 8.0, 8.0));
			Copy->DefaultValue = FVector(9.0, 9.0, 9.0);
			Raised = CaptureRaise([Blackboard, Copy]() { UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy); });
			TestTrue(TEXT("a conflicting change raised"), Raised.Contains(TEXT("changed on the key since")));
			TestEqual(TEXT("the other change kept"), Live->DefaultValue, FVector(8.0, 8.0, 8.0));
		});

		It(TEXT("on a plugin-style key, a later edit of an untouched setting applies alone; a refused apply leaves the copy re-appliable")
			, [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			FBlackboardEntry& Entry = Blackboard->Keys.AddDefaulted_GetRef();
			Entry.EntryName = TEXT("Cell");
			Entry.KeyType = NewObject<UBlackboardEditingTestKeyType>(Blackboard, NAME_None, RF_Transactional);
			NotifyRawKeysWrite(*Blackboard);
			UBlackboardEditingTestKeyType* Live =
				Cast<UBlackboardEditingTestKeyType>(UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, TEXT("Cell")));
			UBlackboardEditingTestKeyType* Copy =
				Cast<UBlackboardEditingTestKeyType>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Cell")));
			if (!TestNotNull(TEXT("test key added"), Live) || !TestNotNull(TEXT("copy returned"), Copy)
				|| !TestTrue(TEXT("the key starts at its defaults"), Live->DefaultValue == FIntPoint::ZeroValue && Live->Step == 0))
			{
				return;
			}
			Copy->DefaultValue = FIntPoint(1, 2);
			TestTrue(TEXT("first apply wrote"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy));

			Copy->Step = 20;
			bool bWritten = false;
			FString Raised = CaptureRaise([Blackboard, Copy, &bWritten]()
			{
				bWritten = UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy);
			});
			TestTrue(TEXT("editing an untouched setting raised nothing"), Raised.IsEmpty());
			TestTrue(TEXT("and reported a write"), bWritten);
			TestEqual(TEXT("the untouched setting was written"), Live->Step, 20);
			TestEqual(TEXT("the earlier apply stands"), Live->DefaultValue, FIntPoint(1, 2));

			Copy->Step = 30;
			Copy->GuardedSetting = 9;
			Raised = CaptureRaise([Blackboard, Copy]() { UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy); });
			TestTrue(TEXT("a setting with its own setter raised"), Raised.Contains(TEXT("GuardedSetting")));
			TestEqual(TEXT("nothing written"), Live->Step, 20);

			Copy->GuardedSetting = 0;
			bWritten = false;
			Raised = CaptureRaise([Blackboard, Copy, &bWritten]()
			{
				bWritten = UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy);
			});
			TestTrue(TEXT("once fixed, applying raised nothing"), Raised.IsEmpty());
			TestTrue(TEXT("and wrote"), bWritten);
			TestEqual(TEXT("the edit refused before is written now"), Live->Step, 30);
		});

		It(TEXT("an edited setting is written over a key set back to its value from before the copy's last apply"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Vector* Live = Cast<UBlackboardKeyType_Vector>(
				AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
			UBlackboardKeyType_Vector* Copy = Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Spot")));
			if (!TestNotNull(TEXT("vector key added"), Live) || !TestNotNull(TEXT("copy returned"), Copy))
			{
				return;
			}
			Copy->bUseDefaultValue = true;
			Copy->DefaultValue = FVector(1.0, 1.0, 1.0);
			TestTrue(TEXT("first apply wrote"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy));
			UBlackboardEditingSubsystem::SetVectorKeyDefaultValue(Blackboard, TEXT("Spot"), FVector::ZeroVector);

			Copy->DefaultValue = FVector(3.0, 3.0, 3.0);
			const FString Raised = CaptureRaise([Blackboard, Copy]() { UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy); });
			TestTrue(TEXT("taken as the apply undone, nothing raised"), Raised.IsEmpty());
			TestEqual(TEXT("the edit was written"), Live->DefaultValue, FVector(3.0, 3.0, 3.0));
		});

		It(TEXT("an apply the key type normalises back to the key's old value is no undo to re-apply"), [this]()
		{
			if (!TestNotNull(TEXT("editor available"), GEditor) || !TestNotNull(TEXT("transaction buffer available"), GEditor->Trans.Get()))
			{
				return;
			}
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			FBlackboardEntry& Entry = Blackboard->Keys.AddDefaulted_GetRef();
			Entry.EntryName = TEXT("Cell");
			Entry.KeyType = NewObject<UBlackboardEditingTestKeyType>(Blackboard, NAME_None, RF_Transactional);
			NotifyRawKeysWrite(*Blackboard);
			UBlackboardEditingTestKeyType* Live =
				Cast<UBlackboardEditingTestKeyType>(UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, TEXT("Cell")));
			UBlackboardEditingTestKeyType* Copy =
				Cast<UBlackboardEditingTestKeyType>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Cell")));
			if (!TestNotNull(TEXT("test key added"), Live) || !TestNotNull(TEXT("copy returned"), Copy)
				|| !TestEqual(TEXT("the key's step starts at 0"), Live->Step, 0))
			{
				return;
			}
			Copy->Step = 5;
			TestTransactions->GetBuffer().Reset(
				NSLOCTEXT("BlackboardEditingSubsystemTest", "UndoNormalisedBack", "Clear before the transaction count"));
			TestTrue(TEXT("the apply wrote"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy));
			TestEqual(TEXT("normalised back to 0"), Live->Step, 0);
			// the transaction buffer may drop that apply's transaction, which changed nothing in the end
			const int32 QueueAfterApply = GEditor->Trans->GetQueueLength();
			TestFalse(TEXT("the next apply writes nothing"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy));
			TestFalse(TEXT("nor the one after"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy));
			TestEqual(TEXT("and they open no transaction"), GEditor->Trans->GetQueueLength(), QueueAfterApply);
		});

		It(TEXT("a copy pushes only its own edits: an external change to a setting it applied is kept while another edit applies"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Vector* Live = Cast<UBlackboardKeyType_Vector>(
				AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
			UBlackboardKeyType_Vector* Copy = Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Spot")));
			if (!TestNotNull(TEXT("vector key added"), Live) || !TestNotNull(TEXT("copy returned"), Copy)
				|| !TestTrue(TEXT("the key starts at the zero vector"), Live->DefaultValue == FVector::ZeroVector))
			{
				return;
			}
			Copy->bUseDefaultValue = true;
			Copy->DefaultValue = FVector(1.0, 1.0, 1.0);
			TestTrue(TEXT("first apply wrote"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy));

			UBlackboardEditingSubsystem::SetVectorKeyDefaultValue(Blackboard, TEXT("Spot"), FVector(2.0, 2.0, 2.0));
			Copy->bUseDefaultValue = false;
			FString Raised = CaptureRaise([Blackboard, Copy]() { UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy); });
			TestTrue(TEXT("editing another setting raised nothing"), Raised.IsEmpty());
			TestFalse(TEXT("that setting was written"), Live->bUseDefaultValue);
			TestEqual(TEXT("the external change kept"), Live->DefaultValue, FVector(2.0, 2.0, 2.0));

			// set back externally to the value it held before this copy applied it: indistinguishable from an undo, so re-written
			UBlackboardEditingSubsystem::SetVectorKeyDefaultValue(Blackboard, TEXT("Spot"), FVector::ZeroVector, /*bUseDefaultValue*/ false);
			// the value's EditCondition needs the toggle on in the copy
			Copy->bUseDefaultValue = true;
			TestTrue(TEXT("a key back at the pre-apply value is re-written")
				, UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy));
			TestEqual(TEXT("with the copy's value"), Live->DefaultValue, FVector(1.0, 1.0, 1.0));
		});

		It(TEXT("an unchanged copy re-writes a setting only after its most recent apply of it was undone"), [this]()
		{
			if (!TestNotNull(TEXT("transaction buffer available"), GEditor ? GEditor->Trans.Get() : nullptr))
			{
				return;
			}
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Vector* Live = Cast<UBlackboardKeyType_Vector>(
				AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
			UBlackboardKeyType_Vector* Copy = Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Spot")));
			if (!TestNotNull(TEXT("vector key added"), Live) || !TestNotNull(TEXT("copy returned"), Copy))
			{
				return;
			}
			Copy->bUseDefaultValue = true;
			TestTrue(TEXT("toggle applied"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy));
			TestTransactions->GetBuffer().Reset(NSLOCTEXT("BlackboardEditingSubsystemTest", "UndoTwice", "Clear before the undo check"));
			Copy->DefaultValue = FVector(1.0, 1.0, 1.0);
			TestTrue(TEXT("first value applied"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy));
			Copy->DefaultValue = FVector(2.0, 2.0, 2.0);
			TestTrue(TEXT("second value applied"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy));

			TestTrue(TEXT("first undo"), GEditor->UndoTransaction());
			TestTrue(TEXT("second undo"), GEditor->UndoTransaction());
			TestEqual(TEXT("both value applies undone"), Live->DefaultValue, FVector::ZeroVector);
			bool bWritten = true;
			const FString Raised = CaptureRaise([Blackboard, Copy, &bWritten]()
			{
				bWritten = UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy);
			});
			TestTrue(TEXT("applying the unchanged copy raised nothing"), Raised.IsEmpty());
			TestFalse(TEXT("and wrote nothing"), bWritten);
			TestEqual(TEXT("the key kept the undone state"), Live->DefaultValue, FVector::ZeroVector);

			TestTrue(TEXT("redo the first value"), GEditor->RedoTransaction());
			TestTrue(TEXT("one undo away from the copy's last apply, it re-writes")
				, UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy));
			TestEqual(TEXT("with the copy's value"), Live->DefaultValue, FVector(2.0, 2.0, 2.0));
		});

		It(TEXT("a value the key type normalises is written once; applying the unchanged copy again writes nothing"), [this]()
		{
			if (!TestNotNull(TEXT("editor available"), GEditor) || !TestNotNull(TEXT("transaction buffer available"), GEditor->Trans.Get()))
			{
				return;
			}
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			FBlackboardEntry& Entry = Blackboard->Keys.AddDefaulted_GetRef();
			Entry.EntryName = TEXT("Cell");
			Entry.KeyType = NewObject<UBlackboardEditingTestKeyType>(Blackboard, NAME_None, RF_Transactional);
			NotifyRawKeysWrite(*Blackboard);
			UBlackboardEditingTestKeyType* Live =
				Cast<UBlackboardEditingTestKeyType>(UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, TEXT("Cell")));
			UBlackboardEditingTestKeyType* Copy =
				Cast<UBlackboardEditingTestKeyType>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Cell")));
			if (!TestNotNull(TEXT("test key added"), Live) || !TestNotNull(TEXT("copy returned"), Copy))
			{
				return;
			}
			Copy->Step = 27;
			TestTransactions->GetBuffer().Reset(NSLOCTEXT("BlackboardEditingSubsystemTest", "UndoNormalised", "Clear before the transaction count"));
			TestTrue(TEXT("applied"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy));
			TestEqual(TEXT("normalised by the key type"), Live->Step, 20);
			TestFalse(TEXT("applying the unchanged copy again writes nothing")
				, UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy));
			TestEqual(TEXT("and opens no transaction"), GEditor->Trans->GetQueueLength(), 1);
			TestEqual(TEXT("the normalised value kept"), Live->Step, 20);
		});

		It(TEXT("raises for a value its EditCondition disables in the copy's state, writing nothing"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Vector* Live = Cast<UBlackboardKeyType_Vector>(
				AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
			UBlackboardKeyType_Vector* Copy = Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Spot")));
			if (!TestNotNull(TEXT("vector key added"), Live) || !TestNotNull(TEXT("copy returned"), Copy)
				|| !TestFalse(TEXT("the copy's toggle is off"), Copy->bUseDefaultValue))
			{
				return;
			}
			SetEditorProperty(*Copy, GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Vector, DefaultValue), FVector(1.0, 2.0, 3.0));
			TestEqual(TEXT("the copy took the value"), Copy->DefaultValue, FVector(1.0, 2.0, 3.0));

			const FString Raised = CaptureRaise([Blackboard, Copy]()
			{
				UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy);
			});
			TestTrue(TEXT("raised naming the EditCondition"), Raised.Contains(TEXT("EditCondition")) && Raised.Contains(TEXT("bUseDefaultValue")));
			TestEqual(TEXT("value not applied"), Live->DefaultValue, FVector::ZeroVector);
		});

		It(TEXT("applies a plugin-style struct default, raises for a setting with its own setter, and ignores changed derived state"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			FBlackboardEntry& Entry = Blackboard->Keys.AddDefaulted_GetRef();
			Entry.EntryName = TEXT("Cell");
			Entry.KeyType = NewObject<UBlackboardEditingTestKeyType>(Blackboard, NAME_None, RF_Transactional);
			NotifyRawKeysWrite(*Blackboard);
			UBlackboardEditingTestKeyType* Live =
				Cast<UBlackboardEditingTestKeyType>(UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, TEXT("Cell")));
			if (!TestNotNull(TEXT("test key added"), Live))
			{
				return;
			}

			const auto CopyOfCell = [this, Blackboard]()
			{
				return Cast<UBlackboardEditingTestKeyType>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Cell")));
			};
			UBlackboardEditingTestKeyType* Copy = CopyOfCell();
			if (!TestNotNull(TEXT("copy returned"), Copy))
			{
				return;
			}
			TestTrue(TEXT("the struct default takes a write on the copy"), SetEditorProperty(*Copy
				, GET_MEMBER_NAME_CHECKED(UBlackboardEditingTestKeyType, DefaultValue), FIntPoint(4, 5)) == EPropertyAccessResultFlags::Success);
			FString Raised = CaptureRaise([Blackboard, Copy]()
			{
				UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy);
			});
			TestTrue(TEXT("nothing raised"), Raised.IsEmpty());
			TestEqual(TEXT("struct default applied"), Live->DefaultValue, FIntPoint(4, 5));

			Copy = CopyOfCell();
			Copy->DefaultValue = FIntPoint(6, 7);
			Copy->GuardedSetting = 9;
			Raised = CaptureRaise([Blackboard, Copy]()
			{
				UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy);
			});
			TestTrue(TEXT("a setting with its own setter raised"), Raised.Contains(TEXT("GuardedSetting")) && Raised.Contains(TEXT("own setter")));
			TestEqual(TEXT("nothing written, the struct default included"), Live->DefaultValue, FIntPoint(4, 5));
			TestEqual(TEXT("guarded setting unchanged"), Live->GuardedSetting, 0);

			Copy = CopyOfCell();
			Copy->DerivedState = 3;
			Copy->DefaultValue = FIntPoint(8, 9);
			bool bWrote = false;
			Raised = CaptureRaise([Blackboard, Copy, &bWrote]()
			{
				bWrote = UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy);
			});
			TestTrue(TEXT("changed derived state raised nothing"), Raised.IsEmpty());
			TestTrue(TEXT("the edited setting was written"), bWrote);
			TestEqual(TEXT("struct default applied beside the derived state"), Live->DefaultValue, FIntPoint(8, 9));
			TestEqual(TEXT("derived state not written"), Live->DerivedState, 0);
			Raised = CaptureRaise([Blackboard, Copy, &bWrote]()
			{
				bWrote = UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Cell"), Copy);
			});
			TestTrue(TEXT("applying again raised nothing"), Raised.IsEmpty());
			TestFalse(TEXT("applying again wrote nothing: the derived state stays ignored"), bWrote);
		});

		It(TEXT("raises for a setting the key changed to another value since the copy was made, and applies the others"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Vector* Live = Cast<UBlackboardKeyType_Vector>(
				AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
			UBlackboardKeyType_Vector* First = Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Spot")));
			UBlackboardKeyType_Vector* Second = Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Spot")));
			if (!TestNotNull(TEXT("vector key added"), Live) || !TestNotNull(TEXT("first copy"), First) || !TestNotNull(TEXT("second copy"), Second))
			{
				return;
			}
			First->bUseDefaultValue = true;
			First->DefaultValue = FVector(1.0, 1.0, 1.0);
			TestTrue(TEXT("first copy applied"), UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), First));

			Second->bUseDefaultValue = true;
			Second->DefaultValue = FVector(2.0, 2.0, 2.0);
			const FString Raised = CaptureRaise([Blackboard, Second]()
			{
				UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Second);
			});
			TestTrue(TEXT("stale value raised naming it")
				, Raised.Contains(TEXT("DefaultValue")) && Raised.Contains(TEXT("changed on the key since")));
			TestEqual(TEXT("first copy's value kept"), Live->DefaultValue, FVector(1.0, 1.0, 1.0));

			// the toggle the second copy also changed already holds its value, so it alone applies without a conflict
			UBlackboardKeyType_Vector* Third = Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Spot")));
			UBlackboardEditingSubsystem::SetVectorKeyDefaultValue(Blackboard, TEXT("Spot"), FVector(5.0, 5.0, 5.0));
			Third->bUseDefaultValue = false;
			TestTrue(TEXT("a copy changing only an untouched setting applies")
				, UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Third));
			TestFalse(TEXT("toggle applied"), Live->bUseDefaultValue);
			TestEqual(TEXT("concurrent value change kept"), Live->DefaultValue, FVector(5.0, 5.0, 5.0));
		});

		It(TEXT("raises for a copy of another key, of another blackboard's key, from before a retype, applied on the child, or not a copy"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("Inherited"), UBlackboardKeyType_Vector::StaticClass());
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard(Parent);
			AddLiveKey(Blackboard, TEXT("A"), UBlackboardKeyType_Vector::StaticClass());
			AddLiveKey(Blackboard, TEXT("B"), UBlackboardKeyType_Vector::StaticClass());
			UBlackboardData* Other = Sandbox->CreateBlackboard();
			AddLiveKey(Other, TEXT("A"), UBlackboardKeyType_Vector::StaticClass());

			const auto EditedCopy = [](UBlackboardData* Owner, FName Key)
			{
				UBlackboardKeyType_Vector* Copy = Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetKeyType(Owner, Key));
				if (Copy)
				{
					Copy->bUseDefaultValue = true;
				}
				return Copy;
			};
			const auto ApplyRaise = [](UBlackboardData* Owner, FName Key, UBlackboardKeyType* Copy)
			{
				return CaptureRaise([Owner, Key, Copy]() { UBlackboardEditingSubsystem::ApplyKeyType(Owner, Key, Copy); });
			};

			TestTrue(TEXT("a copy of another key raised")
				, ApplyRaise(Blackboard, TEXT("B"), EditedCopy(Blackboard, TEXT("A"))).Contains(TEXT("is not a copy of the type")));
			TestTrue(TEXT("a copy of another blackboard's key raised")
				, ApplyRaise(Blackboard, TEXT("A"), EditedCopy(Other, TEXT("A"))).Contains(TEXT("is not a copy of the type")));
			UBlackboardKeyType* BeforeRetype = EditedCopy(Blackboard, TEXT("A"));
			UBlackboardEditingSubsystem::SetKeyType(Blackboard, TEXT("A"), UBlackboardKeyType_Vector::StaticClass());
			TestTrue(TEXT("a copy from before a retype raised")
				, ApplyRaise(Blackboard, TEXT("A"), BeforeRetype).Contains(TEXT("retyped")));
			UBlackboardKeyType* OfInherited = EditedCopy(Blackboard, TEXT("Inherited"));
			TestTrue(TEXT("an inherited key's copy applied on the child raised")
				, ApplyRaise(Blackboard, TEXT("Inherited"), OfInherited).Contains(TEXT("inherited")));
			TestTrue(TEXT("and applies on the blackboard declaring it")
				, UBlackboardEditingSubsystem::ApplyKeyType(Parent, TEXT("Inherited"), OfInherited));
			UBlackboardKeyType_Vector* Foreign = NewObject<UBlackboardKeyType_Vector>(GetTransientPackage(), NAME_None, RF_Transient);
			TestTrue(TEXT("an object that is not a script copy raised")
				, ApplyRaise(Blackboard, TEXT("A"), Foreign).Contains(TEXT("is not a key type copy")));
			TestFalse(TEXT("none of the refused copies reached key A")
				, CastChecked<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(Blackboard, TEXT("A")))->bUseDefaultValue);
		});

		It(TEXT("raises for a read-only blackboard, under Simulate In Editor, and for the deprecated NativeEnum's EnumName"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			UBlackboardKeyType_Vector* Live = Cast<UBlackboardKeyType_Vector>(
				AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
			FBlackboardEntry& Entry = Blackboard->Keys.AddDefaulted_GetRef();
			Entry.EntryName = TEXT("Legacy");
			Entry.KeyType = NewObject<UBlackboardKeyType_NativeEnum>(Blackboard, NAME_None, RF_Transactional);
			NotifyRawKeysWrite(*Blackboard);
			UBlackboardKeyType_Vector* Copy = Cast<UBlackboardKeyType_Vector>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Spot")));
			UBlackboardKeyType_NativeEnum* LegacyCopy =
				Cast<UBlackboardKeyType_NativeEnum>(UBlackboardEditingSubsystem::GetKeyType(Blackboard, TEXT("Legacy")));
			if (!TestNotNull(TEXT("vector key added"), Live) || !TestNotNull(TEXT("copy returned"), Copy)
				|| !TestNotNull(TEXT("native enum copy returned"), LegacyCopy))
			{
				return;
			}
			Copy->bUseDefaultValue = true;

			FString Raised;
			{
				FScopedReadOnlyFolder ReadOnly(Sandbox->Folder());
				Raised = CaptureRaise([Blackboard, Copy]() { UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy); });
			}
			TestTrue(TEXT("read-only raised"), Raised.Contains(TEXT("read-only")));
			{
				// the bitfield takes no TGuardValue
				const bool bWasSimulating = GEditor->bIsSimulatingInEditor;
				GEditor->bIsSimulatingInEditor = true;
				ON_SCOPE_EXIT { GEditor->bIsSimulatingInEditor = bWasSimulating; };
				Raised = CaptureRaise([Blackboard, Copy]() { UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Spot"), Copy); });
			}
			TestTrue(TEXT("Simulate In Editor raised"), Raised.Contains(TEXT("Play In Editor")));
			TestFalse(TEXT("nothing applied"), Live->bUseDefaultValue);

			LegacyCopy->EnumName = TEXT("EBTNodeResult");
			Raised = CaptureRaise([Blackboard, LegacyCopy]() { UBlackboardEditingSubsystem::ApplyKeyType(Blackboard, TEXT("Legacy"), LegacyCopy); });
			TestTrue(TEXT("NativeEnum EnumName raised"), Raised.Contains(TEXT("EnumName")) && Raised.Contains(TEXT("NativeEnum")));
		});

		// Python specs register only while Python can run commands
		if (IsPythonLoaded())
		{
			It(TEXT("applies a copy edited from Python"), [this]()
			{
				UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
				UBlackboardKeyType_Vector* Live = Cast<UBlackboardKeyType_Vector>(
					AddLiveKey(Blackboard, TEXT("Spot"), UBlackboardKeyType_Vector::StaticClass()));
				if (!TestNotNull(TEXT("vector key added"), Live))
				{
					return;
				}
				TestEqual(TEXT("edited and applied from Python")
					, PythonVerdict(TEXT("k = unreal.BlackboardEditingSubsystem.get_key_type(bb, 'Spot'); ")
						TEXT("k.set_editor_property('use_default_value', True); ")
						TEXT("k.set_editor_property('default_value', unreal.Vector(3, 4, 5)); ")
						TEXT("assert unreal.BlackboardEditingSubsystem.apply_key_type(bb, 'Spot', k)")
						, *Blackboard)
					, FString(TEXT("accepted")));
				TestTrue(TEXT("toggle applied"), Live->bUseDefaultValue);
				TestEqual(TEXT("value applied"), Live->DefaultValue, FVector(3.0, 4.0, 5.0));
			});
		}
	});

	Describe(TEXT("Synchronized keys"), [this]()
	{
		It(TEXT("marks the asset synchronized right after an instance-synced key is added"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			TestFalse(TEXT("not synchronized before"), Blackboard->HasSynchronizedKeys());

			AddLiveKey(Blackboard, TEXT("Synced"), UBlackboardKeyType_Bool::StaticClass(), /*bInstanceSynced*/ true);
			TestTrue(TEXT("synchronized after add, no reload"), Blackboard->HasSynchronizedKeys());

			UBlackboardEditingSubsystem::RemoveKey(Blackboard, TEXT("Synced"));
			TestFalse(TEXT("not synchronized after the key is removed"), Blackboard->HasSynchronizedKeys());
		});

		It(TEXT("propagates the flag to a derived blackboard"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			AddLiveKey(Parent, TEXT("Synced"), UBlackboardKeyType_Bool::StaticClass(), /*bInstanceSynced*/ true);
			TestTrue(TEXT("child synchronized through the parent"), Child->HasSynchronizedKeys());
		});

		It(TEXT("syncs a write between two live components without a reload"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Synced"), UBlackboardKeyType_Bool::StaticClass(), /*bInstanceSynced*/ true);

			FGameWorld GameWorld;
			if (!TestNotNull(TEXT("world has an AI system"), GameWorld.GetAISystem()))
			{
				return;
			}
			UBlackboardComponent* First = GameWorld.SpawnBlackboardComponent(*Blackboard);
			UBlackboardComponent* Second = GameWorld.SpawnBlackboardComponent(*Blackboard);
			TestEqual(TEXT("both components registered for sync"), GameWorld.CountRegisteredComponents(*Blackboard), 2);

			First->SetValueAsBool(TEXT("Synced"), true);
			TestTrue(TEXT("write reached the other component"), Second->GetValueAsBool(TEXT("Synced")));
		});
	});

	Describe(TEXT("RemoveKey"), [this]()
	{
		It(TEXT("removes the blackboard's own key"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			const int32 Initial = Blackboard->Keys.Num();
			AddLiveKey(Blackboard, TEXT("Gone"), UBlackboardKeyType_Bool::StaticClass());

			const FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::RemoveKey(Blackboard, TEXT("Gone"));
			});
			TestTrue(TEXT("nothing raised"), Raised.IsEmpty());
			TestEqual(TEXT("key count back to initial"), Blackboard->Keys.Num(), Initial);
			TestFalse(TEXT("key no longer listed"), UBlackboardEditingSubsystem::GetKeyNames(Blackboard).Contains(FName(TEXT("Gone"))));
		});

		It(TEXT("raises for a blackboard in a read-only folder, before any change"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Kept"), UBlackboardKeyType_Bool::StaticClass());
			const int32 Count = Blackboard->Keys.Num();
			FString Raised;
			{
				FScopedReadOnlyFolder ReadOnly(Sandbox->Folder());
				Raised = CaptureRaise([Blackboard]()
				{
					UBlackboardEditingSubsystem::RemoveKey(Blackboard, TEXT("Kept"));
				});
			}
			TestTrue(TEXT("raised as read-only"), Raised.Contains(TEXT("read-only")));
			TestEqual(TEXT("nothing removed"), Blackboard->Keys.Num(), Count);
		});

		It(TEXT("raises for an unknown key, listing the keys"), [this]()
		{
			UBlackboardData* Blackboard = Sandbox->CreateBlackboard();
			AddLiveKey(Blackboard, TEXT("Present"), UBlackboardKeyType_Bool::StaticClass());
			const int32 Count = Blackboard->Keys.Num();

			const FString Raised = CaptureRaise([Blackboard]()
			{
				UBlackboardEditingSubsystem::RemoveKey(Blackboard, TEXT("Missing"));
			});
			TestTrue(TEXT("raised as not found"), Raised.Contains(TEXT("not found")));
			TestTrue(TEXT("lists the existing keys"), Raised.Contains(TEXT("Present")));
			TestEqual(TEXT("nothing removed"), Blackboard->Keys.Num(), Count);
		});

		It(TEXT("raises for an inherited key, naming the parent"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("Shared"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			const int32 ParentCount = Parent->Keys.Num();

			const FString Raised = CaptureRaise([Child]()
			{
				UBlackboardEditingSubsystem::RemoveKey(Child, TEXT("Shared"));
			});
			TestTrue(TEXT("raised as inherited"), Raised.Contains(TEXT("inherited")));
			TestTrue(TEXT("names the parent"), Raised.Contains(Parent->GetName()));
			TestEqual(TEXT("parent untouched"), Parent->Keys.Num(), ParentCount);
		});

		It(TEXT("raises for a null blackboard"), [this]()
		{
			const FString Raised = CaptureRaise([]()
			{
				UBlackboardEditingSubsystem::RemoveKey(nullptr, TEXT("Any"));
			});
			TestTrue(TEXT("raised about the blackboard"), Raised.Contains(TEXT("Blackboard is null")));
		});
	});

	Describe(TEXT("GetKeyNames"), [this]()
	{
		It(TEXT("lists own keys, and the parent chain's on request"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("ParentKey"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			AddLiveKey(Child, TEXT("ChildKey"), UBlackboardKeyType_Bool::StaticClass());

			const TArray<FName> Own = UBlackboardEditingSubsystem::GetKeyNames(Child);
			TestTrue(TEXT("own key listed"), Own.Contains(FName(TEXT("ChildKey"))));
			TestFalse(TEXT("parent key not listed by default"), Own.Contains(FName(TEXT("ParentKey"))));

			const TArray<FName> All = UBlackboardEditingSubsystem::GetKeyNames(Child, /*bIncludeInherited*/ true);
			TestTrue(TEXT("own key listed with inherited"), All.Contains(FName(TEXT("ChildKey"))));
			TestTrue(TEXT("parent key listed with inherited"), All.Contains(FName(TEXT("ParentKey"))));
			TestEqual(TEXT("every key of the chain listed once"), All.Num(), Child->GetNumKeys());
		});

		It(TEXT("raises for a null blackboard"), [this]()
		{
			TArray<FName> Names;
			const FString Raised = CaptureRaise([&Names]()
			{
				Names = UBlackboardEditingSubsystem::GetKeyNames(nullptr);
			});
			TestTrue(TEXT("raised about the blackboard"), Raised.Contains(TEXT("Blackboard is null")));
			TestEqual(TEXT("empty result"), Names.Num(), 0);
		});
	});

	Describe(TEXT("GetKeyOwner"), [this]()
	{
		It(TEXT("returns the parent for an inherited key and the blackboard for its own"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("ParentKey"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);
			AddLiveKey(Child, TEXT("ChildKey"), UBlackboardKeyType_Bool::StaticClass());

			TestEqual(TEXT("parent owns the inherited key"), UBlackboardEditingSubsystem::GetKeyOwner(Child, TEXT("ParentKey")), Parent);
			TestEqual(TEXT("child owns its own key"), UBlackboardEditingSubsystem::GetKeyOwner(Child, TEXT("ChildKey")), Child);
		});

		It(TEXT("raises for an unknown key, listing the chain's keys"), [this]()
		{
			UBlackboardData* Parent = Sandbox->CreateBlackboard();
			AddLiveKey(Parent, TEXT("ParentKey"), UBlackboardKeyType_Bool::StaticClass());
			UBlackboardData* Child = Sandbox->CreateBlackboard(Parent);

			UBlackboardData* Owner = nullptr;
			const FString Raised = CaptureRaise([&Owner, Child]()
			{
				Owner = UBlackboardEditingSubsystem::GetKeyOwner(Child, TEXT("Missing"));
			});
			TestTrue(TEXT("raised as not found"), Raised.Contains(TEXT("not found")));
			TestTrue(TEXT("lists the inherited keys"), Raised.Contains(TEXT("ParentKey")));
			TestNull(TEXT("no owner returned"), Owner);
		});

		It(TEXT("raises for a null blackboard"), [this]()
		{
			const FString Raised = CaptureRaise([]()
			{
				UBlackboardEditingSubsystem::GetKeyOwner(nullptr, TEXT("Any"));
			});
			TestTrue(TEXT("raised about the blackboard"), Raised.Contains(TEXT("Blackboard is null")));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
