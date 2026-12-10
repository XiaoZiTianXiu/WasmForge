// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/UAFVariableOverridesDefs.h"

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR
#if UAF_VARIABLE_OVERRIDES_ENABLED

#include "UAFTestsUtilities.h"
#include "CQTest.h"
#include "Editor.h"
#include "AnimNextTest.h"
#include "Component/AnimNextComponent.h"
#include "Entries/AnimNextVariableEntry.h"
#include "GameFramework/Actor.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/UAFSystemAssetData.h"
#include "Module/UAFWeakSystemReference.h"
#include "ObjectTools.h"
#include "RigVMModel/RigVMClient.h"
#include "StructUtils/InstancedStruct.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/UAFInputVariableReference.h"
#include "Variables/UAFVariableScope.h"

namespace UE::UAF::Tests
{

// Covers the variable override chain: the scope-agnostic read that tooling displays values with,
// the Input-scope live stomp that lets overrides reach externally-written variables, and the
// per-component overrides driven by the UAF.SetOverrideVariable commands and the Variable Watch
// window - path resolution, string import, scope dispatch and the write landing.
//
// Overrides being applied specifically from Run Anim Node is not covered here (that needs a
// ticking anim graph rather than a bare system); these drive the same apply directly.
TEST_CLASS(FUAFVariableOverrideTests, "Animation.UAF.System")
{
	UUAFSharedVariables* SharedVariables = nullptr;
	UUAFSystem* System = nullptr;
	AActor* Actor = nullptr;
	UUAFComponent* Component = nullptr;
	UEditorActorSubsystem* EditorActorSubsystem = nullptr;

	static constexpr float InputDefault = 1.0f;
	static constexpr float InternalDefault = 2.0f;
	static constexpr float LocalDefault = 3.0f;

	// Read before the first override so the restore assertion stands on what the variable actually
	// held, rather than on an assumption about how the authored enum default imported
	EUAFVariableScope PreOverrideEnumValue = EUAFVariableScope::Input;

	BEFORE_EACH()
	{
		EditorActorSubsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
		ASSERT_THAT(IsNotNull(EditorActorSubsystem));
	}

	AFTER_EACH()
	{
		if (Component)
		{
			Component->UnregisterComponent();
			Component = nullptr;
		}
		if (Actor)
		{
			EditorActorSubsystem->DestroyActor(Actor);
			Actor = nullptr;
		}
		if (System)
		{
			ObjectTools::DeleteSingleObject(System);
			System = nullptr;
		}
		if (SharedVariables)
		{
			ObjectTools::DeleteSingleObject(SharedVariables);
			SharedVariables = nullptr;
		}
		EditorActorSubsystem = nullptr;
		FUtils::CleanupAfterTests();
	}

	// Authors a variable and forces it into the requested scope via the interface (the concrete
	// entry's setters are friend-gated).
	void AddScopedVariable(const FString& InName, const FAnimNextParamType& InType, const FString& InDefault, EUAFVariableScope InScope)
	{
		UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(SharedVariables, InType, InName, InDefault);
		ASSERT_THAT(IsNotNull(Entry));
		IUAFRigVMVariableInterface* VariableInterface = Entry;
		ASSERT_THAT(IsTrue(VariableInterface->SetVariableScope(InScope)));
	}

	void AddScopedVariable(const FString& InName, const FString& InDefault, EUAFVariableScope InScope)
	{
		AddScopedVariable(InName, FAnimNextParamType::GetType<float>(), InDefault, InScope);
	}

	// The enum variable is opt-in because only the import-failure test needs it: every numeric type
	// imports too leniently to ever fail, so an enum is the one way to reach that path.
	void AuthorProviderWithEveryScope(bool bInIncludeEnum = false)
	{
		UObject* SharedObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("NewSharedVariables"));
		SharedVariables = CastChecked<UUAFSharedVariables>(SharedObject);

		AddScopedVariable(TEXT("InputVar"), TEXT("1.0"), EUAFVariableScope::Input);
		AddScopedVariable(TEXT("InternalVar"), TEXT("2.0"), EUAFVariableScope::Internal);
		AddScopedVariable(TEXT("LocalVar"), TEXT("3.0"), EUAFVariableScope::Local);

		if (bInIncludeEnum)
		{
			AddScopedVariable(TEXT("EnumVar"), FAnimNextParamType::GetType<EUAFVariableScope>(), TEXT("Internal"), EUAFVariableScope::Internal);
		}

		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariables));
		ASSERT_THAT(IsNotNull(ClientHost));
		ClientHost->RecompileVM();
	}

	void RunSystemOnComponent()
	{
		UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("NewUAFSystem"));
		System = CastChecked<UUAFSystem>(SystemObject);

		// Without this the system does not reference the provider, so the provider's Internal and
		// Local variables get no container on the running instance and resolve nowhere. Input would
		// still read, because it falls back to the provider asset's compiled defaults directly -
		// which is exactly the asymmetry that made the first run of these tests fail.
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SharedVariables)));

		IRigVMClientHost* SystemClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		ASSERT_THAT(IsNotNull(SystemClientHost));
		SystemClientHost->RecompileVM();

		Actor = EditorActorSubsystem->SpawnActorFromClass(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
		ASSERT_THAT(IsNotNull(Actor));

		Component = NewObject<UUAFComponent>(Actor);
		ASSERT_THAT(IsNotNull(Component));

		TInstancedStruct<FUAFSystemFactoryAsset> AssetData = TInstancedStruct<FUAFSystemFactoryAsset_System>::Make(System);
		Component->SetAsset(MoveTemp(AssetData));
		Actor->AddInstanceComponent(Component);
		Component->RegisterComponent();

		ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));
	}

	float ReadDebugVariable(const TCHAR* InName, bool& bOutSucceeded) const
	{
		float Value = 0.0f;
		const FAnimNextVariableReference Ref = FAnimNextVariableReference::FromName(InName, SharedVariables);
		const EPropertyBagResult Result = Component->DebugGetVariable(Ref, FAnimNextParamType::GetType<float>(),
			TArrayView<uint8>(reinterpret_cast<uint8*>(&Value), sizeof(float)));

		bOutSucceeded = Result == EPropertyBagResult::Success;
		return Value;
	}

	EUAFVariableScope ReadDebugEnumVariable(const TCHAR* InName, bool& bOutSucceeded) const
	{
		EUAFVariableScope Value = EUAFVariableScope::Input;
		const FAnimNextVariableReference Ref = FAnimNextVariableReference::FromName(InName, SharedVariables);
		const EPropertyBagResult Result = Component->DebugGetVariable(Ref, FAnimNextParamType::GetType<EUAFVariableScope>(),
			TArrayView<uint8>(reinterpret_cast<uint8*>(&Value), sizeof(EUAFVariableScope)));

		bOutSucceeded = Result == EPropertyBagResult::Success;
		return Value;
	}

	// The public component API deliberately reaches Input only, so tooling needs its own read.
	// That read still honours scope visibility: Input and Internal cross an asset boundary, Local
	// does not.
	TEST_METHOD(DebugGetVariable_ReadsCrossAssetVisibleScopes)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider with one variable per scope and run it"), [&]()
			{
				AuthorProviderWithEveryScope();
				RunSystemOnComponent();
			})
			.Then(TEXT("All three scopes read back their compiled defaults"), [&]()
			{
				bool bSucceeded = false;

				// Exact round-trips of compiled defaults, so strict equality is the right check
				const float InputValue = ReadDebugVariable(TEXT("InputVar"), bSucceeded);
				ASSERT_THAT(IsTrue(bSucceeded));
				ASSERT_THAT(IsTrue(InputValue == InputDefault));

				const float InternalValue = ReadDebugVariable(TEXT("InternalVar"), bSucceeded);
				ASSERT_THAT(IsTrue(bSucceeded));
				ASSERT_THAT(IsTrue(InternalValue == InternalDefault));

				// Local is deliberately not readable here. The running instance is the system, and
				// LocalVar is declared on the provider it references - ResolveContainerSlot refuses
				// Local across an asset boundary, so tooling cannot see it either. Watching a
				// provider's Local variable from a referencing system is simply not possible.
				ReadDebugVariable(TEXT("LocalVar"), bSucceeded);
				ASSERT_THAT(IsFalse(bSucceeded));
			})
			.Then(TEXT("An unknown variable fails rather than returning a stale value"), [&]()
			{
				bool bSucceeded = false;
				ReadDebugVariable(TEXT("NoSuchVar"), bSucceeded);
				ASSERT_THAT(IsFalse(bSucceeded));
			});
	}

	// The override path writes live Input storage directly. Going through the normal double
	// buffered write would only land after the next flush, which is a frame too late to stomp the
	// evaluation already in progress.
	TEST_METHOD(DebugStompLiveVariable_BypassesTheWriteBuffer)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider with an Input variable"), [&]()
			{
				AuthorProviderWithEveryScope();
			})
			.Then(TEXT("A stomp is visible to live readers with no flush; a normal write is not"), [&]()
			{
				const TSharedRef<FUAFInputVariableContext> Context = FUAFInputVariableContext::Create();
				const TSharedPtr<FUAFInputVariableProviderHandle> Handle = Context->RegisterVariables(SharedVariables);
				ASSERT_THAT(IsTrue(Handle.IsValid()));

				const FAnimNextVariableReference InputRef = FAnimNextVariableReference::FromName(TEXT("InputVar"), SharedVariables);
				const FAnimNextParamType FloatType = FAnimNextParamType::GetType<float>();

				auto ReadLive = [&Context, &InputRef, &FloatType]()
				{
					float Value = 0.0f;
					Context->ReadLiveVariable(InputRef, FloatType, TArrayView<uint8>(reinterpret_cast<uint8*>(&Value), sizeof(float)));
					return Value;
				};

				// A normal external write is staged, so the live value still reads the default
				const float StagedValue = 11.0f;
				ASSERT_THAT(AreEqual(EPropertyBagResult::Success, Context->SetVariable(InputRef, FloatType, TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&StagedValue), sizeof(float)))));
				ASSERT_THAT(IsTrue(ReadLive() == InputDefault));

				// A stomp lands immediately
				const float StompedValue = 22.0f;
				ASSERT_THAT(AreEqual(EPropertyBagResult::Success, Context->DebugOverrideVariable(InputRef, FloatType, TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&StompedValue), sizeof(float)))));
				ASSERT_THAT(IsTrue(ReadLive() == StompedValue));

				// The staged write is untouched by the stomp and still flushes on its own schedule
				Context->FlushDirtyInputs();
				ASSERT_THAT(IsTrue(ReadLive() == StagedValue));
			});
	}

	// Unlike SetVariable, the stomp never lazily creates an entry: a provider with no live storage
	// has nothing to stomp, and inventing storage would leak an entry per stray override.
	TEST_METHOD(DebugStompLiveVariable_DoesNotCreateEntries)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider with an Input variable"), [&]()
			{
				AuthorProviderWithEveryScope();
			})
			.Then(TEXT("Stomping an unregistered provider fails and creates nothing"), [&]()
			{
				const TSharedRef<FUAFInputVariableContext> Context = FUAFInputVariableContext::Create();

				const FAnimNextVariableReference InputRef = FAnimNextVariableReference::FromName(TEXT("InputVar"), SharedVariables);
				const FAnimNextParamType FloatType = FAnimNextParamType::GetType<float>();

				const float Value = 33.0f;
				ASSERT_THAT(AreEqual(EPropertyBagResult::PropertyNotFound,
					Context->DebugOverrideVariable(InputRef, FloatType, TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&Value), sizeof(float)))));

				// With no entry the read falls through to the asset's compiled default. Getting the
				// default back rather than the stomped value is what proves nothing was created.
				float ReadBack = 0.0f;
				ASSERT_THAT(AreEqual(EPropertyBagResult::Success,
					Context->ReadLiveVariable(InputRef, FloatType, TArrayView<uint8>(reinterpret_cast<uint8*>(&ReadBack), sizeof(float)))));
				ASSERT_THAT(IsTrue(ReadBack == InputDefault));
			});
	}

	// The whole override chain, on the two scopes that take different write paths: resolve the
	// path against the running system, import the value from text, dispatch to container or
	// Input storage, and land the write.
	TEST_METHOD(VariableOverride_StompsEveryScope)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider with one variable per scope and run it"), [&]()
			{
				AuthorProviderWithEveryScope();
				RunSystemOnComponent();
			})
			.Then(TEXT("Overriding an Internal variable stomps container storage"), [&]()
			{
				FString Error;
				ASSERT_THAT(IsTrue(Component->SetVariableOverride(TEXT("InternalVar"), TEXT("7.5"), Error)));
				ASSERT_THAT(IsTrue(Component->HasVariableOverrides()));

				Component->ApplyVariableOverrides();

				bool bSucceeded = false;
				ASSERT_THAT(IsTrue(ReadDebugVariable(TEXT("InternalVar"), bSucceeded) == 7.5f));
				ASSERT_THAT(IsTrue(bSucceeded));
			})
			.Then(TEXT("Overriding an Input variable stomps the root input context"), [&]()
			{
				FString Error;
				ASSERT_THAT(IsTrue(Component->SetVariableOverride(TEXT("InputVar"), TEXT("8.25"), Error)));

				Component->ApplyVariableOverrides();

				bool bSucceeded = false;
				ASSERT_THAT(IsTrue(ReadDebugVariable(TEXT("InputVar"), bSucceeded) == 8.25f));
				ASSERT_THAT(IsTrue(bSucceeded));
			})
			.Then(TEXT("An override outlives a gameplay write, because it is re-applied"), [&]()
			{
				const FUAFInputVariableReference InputRef = FUAFInputVariableReference::FromName(TEXT("InputVar"), SharedVariables);
				ASSERT_THAT(IsTrue(Component->SetVariable(InputRef, 99.0f)));

				Component->ApplyVariableOverrides();

				bool bSucceeded = false;
				ASSERT_THAT(IsTrue(ReadDebugVariable(TEXT("InputVar"), bSucceeded) == 8.25f));
			})
			.Then(TEXT("Clearing one override leaves the other in place"), [&]()
			{
				ASSERT_THAT(IsTrue(Component->ClearVariableOverride(TEXT("InternalVar"))));
				ASSERT_THAT(IsTrue(Component->HasVariableOverrides()));

				ASSERT_THAT(IsTrue(Component->ClearVariableOverride(TEXT("InputVar"))));
				ASSERT_THAT(IsFalse(Component->HasVariableOverrides()));

				// Nothing left to match
				ASSERT_THAT(IsFalse(Component->ClearVariableOverride(TEXT("InternalVar"))));
			});
	}

	// Every rejection has to happen at Set time. An override that cannot resolve would otherwise
	// be retried from a worker thread on every frame for the life of the component.
	TEST_METHOD(VariableOverride_RejectsBadInput)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider with one variable per scope and run it"), [&]()
			{
				AuthorProviderWithEveryScope();
				RunSystemOnComponent();
			})
			.Then(TEXT("An unknown variable is refused and records nothing"), [&]()
			{
				FString Error;
				ASSERT_THAT(IsFalse(Component->SetVariableOverride(TEXT("NoSuchVar"), TEXT("1.0"), Error)));
				ASSERT_THAT(IsFalse(Error.IsEmpty()));
				ASSERT_THAT(IsFalse(Component->HasVariableOverrides()));
			})
			.Then(TEXT("A value the property system parses leniently is accepted, not refused"), [&]()
			{
				// Documenting a wart rather than asserting the ideal. FProperty::ImportText_Direct is
				// lenient for numerics: it takes "not-a-float" as 0 and reports success, so the
				// rejection path in SetOverride never fires for a scalar. Tightening that needs
				// per-type validation ahead of the import.
				FString Error;
				ASSERT_THAT(IsTrue(Component->SetVariableOverride(TEXT("InternalVar"), TEXT("not-a-float"), Error)));

				Component->ApplyVariableOverrides();

				bool bSucceeded = false;
				ASSERT_THAT(IsTrue(ReadDebugVariable(TEXT("InternalVar"), bSucceeded) == 0.0f));

				ASSERT_THAT(IsTrue(Component->ClearVariableOverride(TEXT("InternalVar"))));
			})
			.Then(TEXT("A qualified path resolves, and a wrongly qualified one does not"), [&]()
			{
				FString Error;

				// Which asset a qualifier has to name is not the obvious one. Referencing a provider
				// merges its Internal variables into the referencing asset's compiled defaults, so
				// the container reports the system, not the provider that declared the variable.
				// Ask the override which object it resolved against rather than assuming.
				ASSERT_THAT(IsTrue(Component->SetVariableOverride(TEXT("InternalVar"), TEXT("3.5"), Error)));

				FString DeclaringAssetName;
				Component->ForEachVariableOverride([&DeclaringAssetName](const FAnimNextVariableReference& InVariable, EUAFVariableScope, const FString&)
				{
					if (const UObject* SourceObject = InVariable.GetObject().Get())
					{
						DeclaringAssetName = SourceObject->GetName();
					}
				});
				ASSERT_THAT(IsFalse(DeclaringAssetName.IsEmpty()));

				const FString QualifiedPath = FString::Printf(TEXT("%s.InternalVar"), *DeclaringAssetName);
				ASSERT_THAT(IsTrue(Component->SetVariableOverride(QualifiedPath, TEXT("3.5"), Error)));

				ASSERT_THAT(IsFalse(Component->SetVariableOverride(TEXT("NoSuchAsset.InternalVar"), TEXT("3.5"), Error)));
			})
			.Then(TEXT("Overrides report back what was set"), [&]()
			{
				int32 NumOverrides = 0;
				FName OverriddenName;
				EUAFVariableScope OverriddenScope = EUAFVariableScope::Input;
				FString OverriddenValue;
				Component->ForEachVariableOverride([&NumOverrides, &OverriddenName, &OverriddenScope, &OverriddenValue](const FAnimNextVariableReference& InVariable, EUAFVariableScope InScope, const FString& InValue)
				{
					++NumOverrides;
					OverriddenName = InVariable.GetName();
					OverriddenScope = InScope;
					OverriddenValue = InValue;
				});

				ASSERT_THAT(AreEqual(1, NumOverrides));
				ASSERT_THAT(AreEqual(FName(TEXT("InternalVar")), OverriddenName));
				ASSERT_THAT(AreEqual(EUAFVariableScope::Internal, OverriddenScope));
				ASSERT_THAT(IsTrue(OverriddenValue.Contains(TEXT("3.5"))));
			});
	}

	// A rejected value used to take the whole override with it, and the captured original along with
	// it - stranding the variable on the last value that did apply, with nothing left to restore it
	// from. Typing a bad value has to cost nothing more than that keystroke.
	TEST_METHOD(VariableOverride_KeepsTheLastGoodValueWhenImportFails)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider carrying an enum variable and run it"), [&]()
			{
				AuthorProviderWithEveryScope(/*bInIncludeEnum*/ true);
				RunSystemOnComponent();

				bool bSucceeded = false;
				PreOverrideEnumValue = ReadDebugEnumVariable(TEXT("EnumVar"), bSucceeded);
				ASSERT_THAT(IsTrue(bSucceeded));
			})
			.Then(TEXT("A valid enum value is accepted"), [&]()
			{
				FString Error;
				ASSERT_THAT(IsTrue(Component->SetVariableOverride(TEXT("EnumVar"), TEXT("Local"), Error)));
			})
			.Then(TEXT("An invalid value is refused without disturbing the override"), [&]()
			{
				FString Error;
				ASSERT_THAT(IsFalse(Component->SetVariableOverride(TEXT("EnumVar"), TEXT("NotAnEnumerator"), Error)));
				ASSERT_THAT(IsFalse(Error.IsEmpty()));
				ASSERT_THAT(IsTrue(Component->HasVariableOverrides()));

				int32 NumOverrides = 0;
				FString OverriddenValue;
				Component->ForEachVariableOverride([&NumOverrides, &OverriddenValue](const FAnimNextVariableReference&, EUAFVariableScope, const FString& InValue)
				{
					++NumOverrides;
					OverriddenValue = InValue;
				});

				ASSERT_THAT(AreEqual(1, NumOverrides));
				ASSERT_THAT(IsTrue(OverriddenValue.Contains(TEXT("Local"))));
			})
			.Then(TEXT("The surviving value is the one that reaches the runtime"), [&]()
			{
				// Guards the half of this that ForEachVariableOverride cannot see: a failed import can
				// leave the slot partially written, so the entry surviving is not on its own enough.
				Component->ApplyVariableOverrides();

				bool bSucceeded = false;
				ASSERT_THAT(AreEqual(EUAFVariableScope::Local, ReadDebugEnumVariable(TEXT("EnumVar"), bSucceeded)));
				ASSERT_THAT(IsTrue(bSucceeded));
			})
			.Then(TEXT("Clearing still restores the value captured before any override"), [&]()
			{
				ASSERT_THAT(IsTrue(Component->ClearVariableOverride(TEXT("EnumVar"))));

				bool bSucceeded = false;
				ASSERT_THAT(AreEqual(PreOverrideEnumValue, ReadDebugEnumVariable(TEXT("EnumVar"), bSucceeded)));
				ASSERT_THAT(IsTrue(bSucceeded));
			});
	}

	// Input and Internal apply at different points in the tick, so each phase has to move only its
	// own overrides. A phase that applied everything would put Input back to work in Run Anim Node,
	// defeating the whole reason it is applied early.
	TEST_METHOD(VariableOverride_AppliesPerPhase)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider with one variable per scope, run it, override two scopes"), [&]()
			{
				AuthorProviderWithEveryScope();
				RunSystemOnComponent();

				FString Error;
				ASSERT_THAT(IsTrue(Component->SetVariableOverride(TEXT("InputVar"), TEXT("11.0"), Error)));
				ASSERT_THAT(IsTrue(Component->SetVariableOverride(TEXT("InternalVar"), TEXT("22.0"), Error)));
			})
			.Then(TEXT("The Input phase moves Input and leaves Internal alone"), [&]()
			{
				Component->ApplyVariableOverrides(Debug::EVariableOverrideApplyPhase::InputScope);

				bool bSucceeded = false;
				ASSERT_THAT(IsTrue(ReadDebugVariable(TEXT("InputVar"), bSucceeded) == 11.0f));
				ASSERT_THAT(IsTrue(ReadDebugVariable(TEXT("InternalVar"), bSucceeded) == InternalDefault));
			})
			.Then(TEXT("The instance phase then moves Internal, leaving Input where it was"), [&]()
			{
				Component->ApplyVariableOverrides(Debug::EVariableOverrideApplyPhase::InstanceScopes);

				bool bSucceeded = false;
				ASSERT_THAT(IsTrue(ReadDebugVariable(TEXT("InternalVar"), bSucceeded) == 22.0f));
				ASSERT_THAT(IsTrue(ReadDebugVariable(TEXT("InputVar"), bSucceeded) == 11.0f));
			});
	}

	// Setting an override before anything is running would have nothing to resolve the path or
	// the type against, so it has to fail rather than record something unusable.
	TEST_METHOD(VariableOverride_RequiresARunningSystem)
	{
		TestCommandBuilder
			.Do(TEXT("Spawn a component with no system"), [&]()
			{
				Actor = EditorActorSubsystem->SpawnActorFromClass(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
				ASSERT_THAT(IsNotNull(Actor));

				Component = NewObject<UUAFComponent>(Actor);
				ASSERT_THAT(IsNotNull(Component));
				Actor->AddInstanceComponent(Component);
			})
			.Then(TEXT("Setting an override is refused"), [&]()
			{
				FString Error;
				ASSERT_THAT(IsFalse(Component->SetVariableOverride(TEXT("InternalVar"), TEXT("1.0"), Error)));
				ASSERT_THAT(IsFalse(Error.IsEmpty()));
				ASSERT_THAT(IsFalse(Component->HasVariableOverrides()));

				// And applying nothing is harmless
				Component->ApplyVariableOverrides();
			});
	}
};

}

#endif // UAF_VARIABLE_OVERRIDES_ENABLED
#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
