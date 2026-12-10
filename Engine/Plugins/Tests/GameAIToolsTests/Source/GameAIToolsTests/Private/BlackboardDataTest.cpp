// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AISystem.h"
#include "BehaviorTree/BehaviorTreeTypes.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Bool.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Enum.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_NativeEnum.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "Misc/ScopeExit.h"
#include "ScopedTransaction.h"
#include "Tests/ScopedTestTransactionBuffer.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AI::BlackboardDataTests
{
	// A transient blackboard, parented and cached the way a loaded asset is.
	UBlackboardData* NewBlackboard(UBlackboardData* Parent = nullptr)
	{
		UBlackboardData* Blackboard = NewObject<UBlackboardData>(GetTransientPackage()
			, MakeUniqueObjectName(GetTransientPackage(), UBlackboardData::StaticClass(), TEXT("BlackboardDataTest")), RF_Transactional);
		Blackboard->Parent = Parent;
		Blackboard->UpdateParentKeys();
		Blackboard->UpdateIfHasSynchronizedKeys();
		return Blackboard;
	}

	// What the property editor does after the Keys array changes: PostEditChangeProperty on the Keys member.
	void NotifyKeysChanged(UBlackboardData& Blackboard)
	{
		FProperty* KeysProperty = FindFieldChecked<FProperty>(UBlackboardData::StaticClass(), GET_MEMBER_NAME_CHECKED(UBlackboardData, Keys));
		FPropertyChangedEvent Event(KeysProperty, EPropertyChangeType::ValueSet);
		Blackboard.PostEditChangeProperty(Event);
	}

	// What the property editor does after Parent changes: PostEditChangeProperty on the Parent property.
	void NotifyParentChanged(UBlackboardData& Blackboard)
	{
		FProperty* ParentProperty = FindFieldChecked<FProperty>(UBlackboardData::StaticClass(), GET_MEMBER_NAME_CHECKED(UBlackboardData, Parent));
		FPropertyChangedEvent Event(ParentProperty, EPropertyChangeType::ValueSet);
		Blackboard.PostEditChangeProperty(Event);
	}

	// Appends a key to Blackboard's raw Keys and notifies the edit; returns its key-type object.
	template <typename KeyTypeClass>
	KeyTypeClass* AddRawKey(UBlackboardData& Blackboard, FName KeyName, bool bInstanceSynced = false)
	{
		FBlackboardEntry& Entry = Blackboard.Keys.AddDefaulted_GetRef();
		Entry.EntryName = KeyName;
		Entry.bInstanceSynced = bInstanceSynced;
		KeyTypeClass* KeyType = NewObject<KeyTypeClass>(&Blackboard, NAME_None, RF_Transactional);
		Entry.KeyType = KeyType;
		Blackboard.UpdateParentKeys();
		NotifyKeysChanged(Blackboard);
		return KeyType;
	}

	// Runs data validation on Asset and returns the result; OutErrors collects the error messages, OutWarnings the warnings.
	EDataValidationResult Validate(const UObject& Asset, FString& OutErrors, FString* OutWarnings = nullptr)
	{
		FDataValidationContext Context;
		const EDataValidationResult Result = Asset.IsDataValid(Context);
		for (const FDataValidationContext::FIssue& Issue : Context.GetIssues())
		{
			if (Issue.Severity == EMessageSeverity::Warning)
			{
				if (OutWarnings)
				{
					*OutWarnings += Issue.Message.ToString() + TEXT("\n");
				}
				continue;
			}
			OutErrors += Issue.Message.ToString() + TEXT("\n");
		}
		return Result;
	}

	// A Game world with a UAISystem, the way blackboard components run in PIE, torn down on destruction.
	class FGameWorld
	{
	public:
		FGameWorld(const FGameWorld&) = delete;
		FGameWorld& operator=(const FGameWorld&) = delete;

		FGameWorld()
		{
			const FName WorldName = MakeUniqueObjectName(nullptr, UWorld::StaticClass(), TEXT("BlackboardDataTestWorld")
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
			World->DestroyWorld(/*bInformEngineOfWorld*/ false);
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
}

BEGIN_DEFINE_SPEC(FBlackboardDataSpec, "System.AI.Blackboard.Data", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FBlackboardDataSpec)

void FBlackboardDataSpec::Define()
{
	using namespace UE::AI::BlackboardDataTests;

	Describe(TEXT("Data validation"), [this]()
	{
		It(TEXT("warns about a key duplicated in the parent chain, naming key and parent, and still passes"), [this]()
		{
			UBlackboardData* Parent = NewBlackboard();
			AddRawKey<UBlackboardKeyType_Bool>(*Parent, TEXT("Dup"));
			UBlackboardData* Child = NewBlackboard(Parent);
			AddRawKey<UBlackboardKeyType_Bool>(*Child, TEXT("Dup"));

			FString Errors;
			FString Warnings;
			TestEqual(TEXT("valid"), Validate(*Child, Errors, &Warnings), EDataValidationResult::Valid);
			TestTrue(TEXT("no errors"), Errors.IsEmpty());
			TestTrue(TEXT("names the key"), Warnings.Contains(TEXT("'Dup'")));
			TestTrue(TEXT("names the parent"), Warnings.Contains(Parent->GetName()));
		});

		It(TEXT("passes a blackboard whose enum key has an enum"), [this]()
		{
			UBlackboardData* Blackboard = NewBlackboard();
			UBlackboardKeyType_Enum* Key = AddRawKey<UBlackboardKeyType_Enum>(*Blackboard, TEXT("Result"));
			Key->EnumType = StaticEnum<EBTNodeResult::Type>();

			FString Errors;
			FString Warnings;
			TestEqual(TEXT("valid"), Validate(*Blackboard, Errors, &Warnings), EDataValidationResult::Valid);
			TestTrue(TEXT("no errors"), Errors.IsEmpty());
			TestTrue(TEXT("no warnings"), Warnings.IsEmpty());
		});

		It(TEXT("warns about an enum key whose enum has entries outside the key's range, naming them"), [this]()
		{
			UEnum* WideEnum = NewObject<UEnum>(GetTransientPackage()
				, MakeUniqueObjectName(GetTransientPackage(), UEnum::StaticClass(), TEXT("EBlackboardDataTestWideEnum")));
			TArray<TPair<FName, int64>> Entries = {
				{ TEXT("EBlackboardDataTestWideEnum::Small"), 1 }, { TEXT("EBlackboardDataTestWideEnum::Wide"), 300 } };
			WideEnum->SetEnums(Entries, UEnum::ECppForm::EnumClass, UEnum::EUnderlyingType::int32, EEnumFlags::None, UEnum::EAddMaxKeyIfMissing::Yes);
			UBlackboardData* Blackboard = NewBlackboard();
			AddRawKey<UBlackboardKeyType_Enum>(*Blackboard, TEXT("Wide"))->EnumType = WideEnum;

			FString Errors;
			FString Warnings;
			TestEqual(TEXT("valid"), Validate(*Blackboard, Errors, &Warnings), EDataValidationResult::Valid);
			TestTrue(TEXT("no errors"), Errors.IsEmpty());
			TestTrue(TEXT("warns naming the key and the out-of-range entry")
				, Warnings.Contains(TEXT("'Wide'")) && Warnings.Contains(TEXT("Wide (300)")));
			TestFalse(TEXT("does not name the entry in range"), Warnings.Contains(TEXT("Small")));
			TestFalse(TEXT("does not name the generated MAX entry, also outside the range"), Warnings.Contains(TEXT("MAX")));
		});

		It(TEXT("checks the entries after an enum's MAX entry when MAX is not last"), [this]()
		{
			UEnum* MidMaxEnum = NewObject<UEnum>(GetTransientPackage()
				, MakeUniqueObjectName(GetTransientPackage(), UEnum::StaticClass(), TEXT("EBlackboardDataTestMidMaxEnum")));
			// UEnum recognises MAX by the enum object's own name, which MakeUniqueObjectName may have suffixed
			const FString EnumName = MidMaxEnum->GetName();
			TArray<TPair<FName, int64>> Entries = {
				{ FName(EnumName + TEXT("::Small")), 1 }, { FName(EnumName + TEXT("::MAX")), 2 }, { FName(EnumName + TEXT("::Late")), 300 } };
			MidMaxEnum->SetEnums(Entries, UEnum::ECppForm::EnumClass, UEnum::EUnderlyingType::int32, EEnumFlags::None
				, UEnum::EAddMaxKeyIfMissing::No);
			UBlackboardData* Blackboard = NewBlackboard();
			AddRawKey<UBlackboardKeyType_Enum>(*Blackboard, TEXT("MidMax"))->EnumType = MidMaxEnum;

			FString Errors;
			FString Warnings;
			TestEqual(TEXT("valid"), Validate(*Blackboard, Errors, &Warnings), EDataValidationResult::Valid);
			TestTrue(TEXT("MAX is recognised, though not last"), MidMaxEnum->ContainsExistingMax());
			TestTrue(TEXT("warns naming the out-of-range entry after MAX"), Warnings.Contains(TEXT("Late (300)")));
		});

		It(TEXT("warns about a deprecated native enum key without an enum"), [this]()
		{
			UBlackboardData* Blackboard = NewBlackboard();
			AddRawKey<UBlackboardKeyType_NativeEnum>(*Blackboard, TEXT("Legacy"))->EnumName = TEXT("ENoSuchNativeEnum");

			FString Errors;
			FString Warnings;
			TestEqual(TEXT("valid"), Validate(*Blackboard, Errors, &Warnings), EDataValidationResult::Valid);
			TestTrue(TEXT("warns naming the key and the missing enum")
				, Warnings.Contains(TEXT("'Legacy'")) && Warnings.Contains(TEXT("ENoSuchNativeEnum")));
		});

		It(TEXT("warns about an enum key whose named enum was not found, and one without an enum, and still passes"), [this]()
		{
			UBlackboardData* Blackboard = NewBlackboard();
			UBlackboardKeyType_Enum* Named = AddRawKey<UBlackboardKeyType_Enum>(*Blackboard, TEXT("Named"));
			AddRawKey<UBlackboardKeyType_Enum>(*Blackboard, TEXT("Empty"));
			Named->EnumName = TEXT("ENoSuchEnum");

			FString Errors;
			FString Warnings;
			TestEqual(TEXT("valid"), Validate(*Blackboard, Errors, &Warnings), EDataValidationResult::Valid);
			TestTrue(TEXT("no errors"), Errors.IsEmpty());
			TestTrue(TEXT("warns naming the missing enum"), Warnings.Contains(TEXT("ENoSuchEnum")));
			TestTrue(TEXT("warns naming the key without an enum"), Warnings.Contains(TEXT("'Empty'")) && Warnings.Contains(TEXT("has no enum")));
		});

		It(TEXT("warns about a key without a name, a key declared twice, a key without a type, and a key without either, and still passes"), [this]()
		{
			UBlackboardData* Blackboard = NewBlackboard();
			AddRawKey<UBlackboardKeyType_Bool>(*Blackboard, TEXT("Twice"));
			FBlackboardEntry& Nameless = Blackboard->Keys.AddDefaulted_GetRef();
			Nameless.KeyType = NewObject<UBlackboardKeyType_Bool>(Blackboard);
			FBlackboardEntry& Second = Blackboard->Keys.AddDefaulted_GetRef();
			Second.EntryName = TEXT("Twice");
			Second.KeyType = NewObject<UBlackboardKeyType_Bool>(Blackboard);
			FBlackboardEntry& Typeless = Blackboard->Keys.AddDefaulted_GetRef();
			Typeless.EntryName = TEXT("Typeless");
			Blackboard->Keys.AddDefaulted();
			NotifyKeysChanged(*Blackboard);

			FString Errors;
			FString Warnings;
			TestEqual(TEXT("valid"), Validate(*Blackboard, Errors, &Warnings), EDataValidationResult::Valid);
			TestTrue(TEXT("no errors"), Errors.IsEmpty());
			TestTrue(TEXT("reports the nameless key"), Warnings.Contains(TEXT("without a name")));
			TestTrue(TEXT("reports the duplicate"), Warnings.Contains(TEXT("more than once")));
			TestTrue(TEXT("names the duplicate"), Warnings.Contains(TEXT("'Twice'")));
			TestTrue(TEXT("reports the typeless key"), Warnings.Contains(TEXT("has no type")));
			TestTrue(TEXT("names the typeless key"), Warnings.Contains(TEXT("'Typeless'")));
			TestTrue(TEXT("reports the key without a name or a type as typeless too"), Warnings.Contains(TEXT("Key 'None' of blackboard")));
		});

		It(TEXT("warns about a cyclic parent chain instead of walking it forever"), [this]()
		{
			UBlackboardData* First = NewBlackboard();
			UBlackboardData* Second = NewBlackboard(First);
			TestEqual(TEXT("second parented to first"), Second->Parent.Get(), First);
			// what a hand-edited or merged asset can carry; PostEditChangeProperty refuses it, so the pointer is written directly
			First->Parent = Second;
			ON_SCOPE_EXIT
			{
				First->Parent = nullptr;
			};

			FString Errors;
			FString Warnings;
			TestEqual(TEXT("valid"), Validate(*Second, Errors, &Warnings), EDataValidationResult::Valid);
			TestTrue(TEXT("no errors"), Errors.IsEmpty());
			TestTrue(TEXT("reports the cycle"), Warnings.Contains(TEXT("parent chain")));
		});
	});

	Describe(TEXT("Edits"), [this]()
	{
		It(TEXT("a Keys edit recomputes the synchronized flag, both ways, and on a derived blackboard"), [this]()
		{
			UBlackboardData* Blackboard = NewBlackboard();
			UBlackboardData* Child = NewBlackboard(Blackboard);
			if (!TestFalse(TEXT("not synchronized before"), Blackboard->HasSynchronizedKeys()))
			{
				return;
			}

			AddRawKey<UBlackboardKeyType_Bool>(*Blackboard, TEXT("Synced"), /*bInstanceSynced*/ true);
			TestTrue(TEXT("synchronized after the add"), Blackboard->HasSynchronizedKeys());
			TestTrue(TEXT("derived blackboard synchronized through its parent"), Child->HasSynchronizedKeys());

			Blackboard->Keys.RemoveAll([](const FBlackboardEntry& Entry) { return Entry.EntryName == TEXT("Synced"); });
			Blackboard->UpdateParentKeys();
			NotifyKeysChanged(*Blackboard);
			TestFalse(TEXT("not synchronized after the removal"), Blackboard->HasSynchronizedKeys());
			TestFalse(TEXT("nor the derived blackboard"), Child->HasSynchronizedKeys());
		});

		It(TEXT("a Parent edit rebuilds the inherited keys of the blackboard and of its derived blackboards"), [this]()
		{
			UBlackboardData* NewParent = NewBlackboard();
			AddRawKey<UBlackboardKeyType_Bool>(*NewParent, TEXT("FromParent"), /*bInstanceSynced*/ true);
			UBlackboardData* Blackboard = NewBlackboard();
			UBlackboardData* Child = NewBlackboard(Blackboard);
			const int32 ChildFirstKeyBefore = Child->GetFirstKeyID();

			Blackboard->Parent = NewParent;
			NotifyParentChanged(*Blackboard);
			const auto IsFromParent = [](const FBlackboardEntry& Entry) { return Entry.EntryName == TEXT("FromParent"); };
			TestTrue(TEXT("parent key cached on the blackboard"), Blackboard->ParentKeys.ContainsByPredicate(IsFromParent));
			TestTrue(TEXT("parent key cached on the derived blackboard"), Child->ParentKeys.ContainsByPredicate(IsFromParent));
			TestNotEqual(TEXT("derived first key ID moved"), static_cast<int32>(Child->GetFirstKeyID()), ChildFirstKeyBefore);
			TestEqual(TEXT("derived first key ID follows the new chain"), static_cast<int32>(Child->GetFirstKeyID()), Blackboard->GetNumKeys());
			TestTrue(TEXT("derived blackboard synchronized through the new parent"), Child->HasSynchronizedKeys());
		});

		It(TEXT("an undo rebuilds the chain caches, then notifies OnBlackboardDataChanged once"), [this]()
		{
			if (!TestNotNull(TEXT("editor available"), GEditor))
			{
				return;
			}
			const FScopedTestTransactionBuffer TestTransactions;
			if (!TestTrue(TEXT("test transactions isolated from the editor's history"), TestTransactions.IsActive()))
			{
				return;
			}
			UBlackboardData* NewParent = NewBlackboard();
			AddRawKey<UBlackboardKeyType_Bool>(*NewParent, TEXT("FromParent"));
			UBlackboardData* Blackboard = NewBlackboard();
			UBlackboardData* Child = NewBlackboard(Blackboard);
			const int32 ChildFirstKeyBefore = Child->GetFirstKeyID();
			{
				const FScopedTransaction Transaction(NSLOCTEXT("BlackboardDataTest", "SetParent", "Set Blackboard Parent"));
				Blackboard->Modify();
				Blackboard->Parent = NewParent;
				NotifyParentChanged(*Blackboard);
			}
			if (!TestTrue(TEXT("parent key cached before undo"), Blackboard->ParentKeys.Num() > 0))
			{
				return;
			}

			TArray<int32> ParentKeysSeen;
			const FDelegateHandle Handle = UBlackboardData::OnBlackboardDataChanged.AddLambda([Blackboard, &ParentKeysSeen](UBlackboardData* Asset)
			{
				if (Asset == Blackboard)
				{
					ParentKeysSeen.Add(Blackboard->ParentKeys.Num());
				}
			});
			const bool bUndone = GEditor->UndoTransaction();
			UBlackboardData::OnBlackboardDataChanged.Remove(Handle);

			TestTrue(TEXT("undo succeeded"), bUndone);
			TestNull(TEXT("parent restored to none"), Blackboard->Parent.Get());
			TestEqual(TEXT("inherited key cache emptied"), Blackboard->ParentKeys.Num(), 0);
			TestEqual(TEXT("derived first key ID restored"), static_cast<int32>(Child->GetFirstKeyID()), ChildFirstKeyBefore);
			if (TestEqual(TEXT("notified once"), ParentKeysSeen.Num(), 1))
			{
				TestEqual(TEXT("the inherited key cache was already emptied when notified"), ParentKeysSeen[0], 0);
			}
		});
	});

	Describe(TEXT("Blackboard component"), [this]()
	{
		It(TEXT("a component initialized before its asset gained a synced key stays unregistered and tears down cleanly"), [this]()
		{
			UBlackboardData* Blackboard = NewBlackboard();
			AddRawKey<UBlackboardKeyType_Bool>(*Blackboard, TEXT("Base"));

			FGameWorld GameWorld;
			if (!TestNotNull(TEXT("world has an AI system"), GameWorld.GetAISystem()))
			{
				return;
			}
			GameWorld.SpawnBlackboardComponent(*Blackboard);
			// the stale component's memory predates Late; its teardown in ~FGameWorld finds no storage for it
			AddExpectedMessagePlain(TEXT("DestroyValues skipping key 'Late'"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

			AddRawKey<UBlackboardKeyType_Bool>(*Blackboard, TEXT("Late"), /*bInstanceSynced*/ true);
			TestTrue(TEXT("asset synchronized"), Blackboard->HasSynchronizedKeys());
			TestEqual(TEXT("stale component not registered"), GameWorld.CountRegisteredComponents(*Blackboard), 0);

			UBlackboardComponent* FreshA = GameWorld.SpawnBlackboardComponent(*Blackboard);
			UBlackboardComponent* FreshB = GameWorld.SpawnBlackboardComponent(*Blackboard);
			TestEqual(TEXT("fresh components registered, stale one still not"), GameWorld.CountRegisteredComponents(*Blackboard), 2);
			FreshA->SetValueAsBool(TEXT("Late"), true);
			TestTrue(TEXT("write synced between the fresh components"), FreshB->GetValueAsBool(TEXT("Late")));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
