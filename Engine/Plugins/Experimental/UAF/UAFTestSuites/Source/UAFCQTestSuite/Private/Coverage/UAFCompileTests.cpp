// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UAF coverage plan: Compile pipeline. Each test is tagged with the CovIDs it closes.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFCoverageCommon.h"
#include "UAFScopedContentFolder.h"

#include "UAFVariablesTestTypes.h"

#include "CQTest.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "AnimNextTest.h"
#include "Engine/UserDefinedEnum.h"
#include "Features/IModularFeatures.h"
#include "HAL/FileManager.h"
#include "IAnimNextUncookedOnlyModule.h"
#include "Misc/PackageName.h"
#include "PackageTools.h"
#include "UObject/SavePackage.h"
#include "IOutOfDateAssetCompilation.h"
#include "Kismet2/EnumEditorUtils.h"
#include "PlayInEditorDataTypes.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/Nodes/RigVMFunctionReferenceNode.h"
#include "StateTreeNodeBase.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UnrealType.h"

namespace UE::UAF::Coverage::Compile
{
	using namespace UE::UAF::Coverage::VariablesSystems;

	// Counts compile-job completions per asset while alive
	struct FCompileCounter
	{
		TMap<UUAFRigVMAsset*, int32> Counts;
		FDelegateHandle Handle;

		FCompileCounter()
		{
			Handle = UUAFRigVMAsset::OnCompileJobFinished().AddLambda([this](UUAFRigVMAsset* InAsset) { Counts.FindOrAdd(InAsset)++; });
		}
		~FCompileCounter()
		{
			UUAFRigVMAsset::OnCompileJobFinished().Remove(Handle);
		}
		int32 Get(UUAFRigVMAsset* InAsset) const
		{
			const int32* Count = Counts.Find(InAsset);
			return Count ? *Count : 0;
		}
	};

	static bool RunOutOfDateAssetCompilation(TArray<UObject*>& OutAssetsWithErrors)
	{
		TArray<UE::PIE::IOutOfDateAssetCompilation*> Handlers = IModularFeatures::Get().GetModularFeatureImplementations<UE::PIE::IOutOfDateAssetCompilation>(UE::PIE::IOutOfDateAssetCompilation::GetModularFeatureName());
		bool bContinue = Handlers.Num() > 0;
		for (UE::PIE::IOutOfDateAssetCompilation* Handler : Handlers)
		{
			TArray<UObject*> Errors;
			bContinue &= Handler->HandleOutOfDateAssets(FRequestPlaySessionParams(), Errors);
			OutAssetsWithErrors.Append(Errors);
		}
		return bContinue;
	}

	static FBoolProperty* FindUserSettingsAutoCompileProperty(UObject*& OutSettings)
	{
		UClass* SettingsClass = FindObject<UClass>(nullptr, TEXT("/Script/UAFEditor.UAFEditorUserSettings"));
		OutSettings = SettingsClass ? SettingsClass->GetDefaultObject() : nullptr;
		return SettingsClass ? FindFProperty<FBoolProperty>(SettingsClass, TEXT("bAutoCompileOutOfDateAssets")) : nullptr;
	}

	static bool GetDisplayCompilePIEWarning(UUAFRigVMAsset* InAsset)
	{
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset);
		FBoolProperty* Property = FindFProperty<FBoolProperty>(EditorData->GetClass(), TEXT("bDisplayCompilePIEWarning"));
		return Property ? Property->GetPropertyValue_InContainer(EditorData) : false;
	}

	// Adds a Set node writing an Input variable: a compile error (Input is read-only inside UAF)
	static bool AddForbiddenInputWrite(UUAFSystem* InSystem, const TCHAR* InVariable)
	{
		if (AddFloat(InSystem, InVariable, TEXT("1.0"), EUAFVariableScope::Input) == nullptr)
		{
			return false;
		}
		URigVMController* Controller = GetMainController(InSystem);
		URigVMVariableNode* Set = Controller->AddVariableNode(InVariable, TEXT("float"), nullptr, false, TEXT("2.0"), FVector2D(0, 600), FString(), false);
		URigVMUnitNode* Event = FindEventNode(Controller->GetGraph(), FRigUnit_AnimNextPrePhysicsEvent::StaticStruct());
		return Set && Event && Controller->AddLink(Event->GetName() + TEXT(".ExecuteContext"), Set->GetName() + TEXT(".ExecuteContext"), false);
	}

	class FTestCompileNodeContext final : public UE::StateTree::ICompileNodeContext
	{
	public:
		virtual void AddValidationError(const FText& Message) override { Errors.Add(Message); }
		virtual FStateTreeDataView GetInstanceDataView() const override { return {}; }
		virtual bool HasBindingForProperty(const FName /*PropertyName*/) const override { return false; }
		TArray<FText> Errors;
	};

TEST_CLASS(FUAFCompileTests, "Animation.UAF.Coverage.Compile")
{
	TArray<UObject*> Assets;
	FCoverageGameWorld World;

	AFTER_EACH()
	{
		World.Destroy();
		DeleteAssets(Assets);
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	template<typename T>
	T* Track(T* InAsset)
	{
		Assets.Add(InAsset);
		return InAsset;
	}

	UUAFSystem* BuildCounter(const TCHAR* InName)
	{
		FCounterSystem Counter;
		const FString Error = BuildCounterSystem(InName, 1.0f, Counter);
		if (!Error.IsEmpty())
		{
			TestRunner->AddError(Error);
			return nullptr;
		}
		return Track(Counter.System);
	}

	// CovID: G1-120 - Compile status: success / warning (unresolved binding) / error (forbidden write), nothing runs while in error
	// The toolbar icon and tooltip are Slate; this asserts the CompilationState that drives them. The 'dirty' state is
	// covered by AutoCompile_Toggle (no compile job until a compile is requested).
	TEST_METHOD(CompileState_SuccessWarningError_ErroredSystemDoesNotRun)
	{
		// The warning-only case below binds a field to a provider the System does not import
		TestRunner->AddExpectedMessagePlain(TEXT("Variable provider is not declared in this asset's Shared Variables dependencies"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		UUAFSystem* Good = BuildCounter(TEXT("SYS_CovStateGood"));
		ASSERT_THAT(IsNotNull(Good));
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(Good)));

		// Warning only: a field bound to a variable of a Shared Variables asset the System does not import
		UUAFSharedVariables* Provider = Track(CreateSharedVariables(TEXT("SV_CovStateWarn")));
		ASSERT_THAT(IsNotNull(AddFloat(Provider, TEXT("V"), TEXT("1.0"), EUAFVariableScope::Internal)));
		Recompile(Provider);
		UUAFSystem* Warn = Track(CreateSystem(TEXT("SYS_CovStateWarn")));
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("V"), Provider);
		FString RunNodeName;
		ASSERT_THAT(AreEqual(FString(), BuildAnimNodeSystem(Warn, MakeModifyCurveDesc(TEXT("C"), 0.5f, &Binding, TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>()), RunNodeName)));
		Recompile(Warn);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithWarnings, CompileState(Warn)));

		// Error: the counter System gains a Set node writing an Input variable
		UUAFSystem* Broken = BuildCounter(TEXT("SYS_CovStateError"));
		ASSERT_THAT(IsNotNull(Broken));
		TestRunner->AddExpectedError(TEXT("which has Input scope"), EAutomationExpectedErrorFlags::Contains, 0);
		ASSERT_THAT(IsTrue(AddForbiddenInputWrite(Broken, TEXT("In"))));
		Recompile(Broken);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithErrors, CompileState(Broken)));

		// Runtime: the good System publishes, the errored one never does
		ASSERT_THAT(IsTrue(World.Create(TEXT("CovStateWorld"))));
		AActor* GoodActor = nullptr;
		AActor* BrokenActor = nullptr;
		UUAFComponent* GoodRunner = SpawnUAFActor(World.World, Good, true, GoodActor);
		UUAFComponent* BrokenRunner = SpawnUAFActor(World.World, Broken, true, BrokenActor);
		ASSERT_THAT(IsTrue(GoodRunner != nullptr && BrokenRunner != nullptr));
		World.Tick(4);
		ASSERT_THAT(IsTrue(ReadOutputFloat(GoodRunner, TEXT("Out"), Good) >= 3.0f));
		ASSERT_THAT(IsTrue(ReadOutputFloat(BrokenRunner, TEXT("Out"), Broken) == -1000.0f, TEXT("A System compiled with errors must not run")));
	}

	// CovID: G1-121 - Auto Compile off: edits leave the asset uncompiled until a compile is requested; on: every edit compiles
	TEST_METHOD(AutoCompile_Toggle_ControlsCompileOnEdit)
	{
		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_CovAutoCompile")));
		ASSERT_THAT(IsNotNull(System));
		IRigVMClientHost* Host = GetHost(System);
		ASSERT_THAT(IsTrue(Host->GetAutoVMRecompile(), TEXT("Auto compile defaults to on")));

		// The compiled variable layout is the observable: a compile-job broadcast fires for every asset in a
		// compilation scope whether or not it recompiled, so it is not used as the signal here.
		Host->SetAutoVMRecompile(false);
		ASSERT_THAT(IsFalse(Host->GetAutoVMRecompile()));
		ASSERT_THAT(IsNotNull(AddFloat(System, TEXT("Manual"), TEXT("1.0"), EUAFVariableScope::Internal)));
		ASSERT_THAT(IsNull(System->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("Manual")), TEXT("With auto compile off an edit must not compile")));

		Host->RecompileVMIfRequired();
		ASSERT_THAT(IsNotNull(System->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("Manual")), TEXT("A manual compile compiles the dirty asset")));

		Host->SetAutoVMRecompile(true);
		ASSERT_THAT(IsNotNull(AddFloat(System, TEXT("Auto"), TEXT("1.0"), EUAFVariableScope::Internal)));
		ASSERT_THAT(IsNotNull(System->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("Auto")), TEXT("With auto compile on an edit compiles")));
	}

	// CovID: G1-122 - Starting PIE compiles out-of-date UAF assets, reports the ones with errors, and respects bAutoCompileOutOfDateAssets
	// Drives the registered PIE IOutOfDateAssetCompilation feature (what RequestPlaySession calls); its error dialog is skipped unattended.
	TEST_METHOD(PIEOutOfDateCompilation_CompilesDirtyAssets_RespectsSetting)
	{
		UObject* Settings = nullptr;
		FBoolProperty* AutoCompileProperty = FindUserSettingsAutoCompileProperty(Settings);
		ASSERT_THAT(IsTrue(Settings != nullptr && AutoCompileProperty != nullptr, TEXT("UAFEditorUserSettings.bAutoCompileOutOfDateAssets not found")));
		CA_ASSUME(Settings != nullptr && AutoCompileProperty != nullptr);
		const bool bOriginalSetting = AutoCompileProperty->GetPropertyValue_InContainer(Settings);
		ON_SCOPE_EXIT { AutoCompileProperty->SetPropertyValue_InContainer(Settings, bOriginalSetting); };
		AutoCompileProperty->SetPropertyValue_InContainer(Settings, true);

		// 1-2: a dirty, valid System is compiled before play
		UUAFSystem* Valid = Track(CreateSystem(TEXT("SYS_CovPIEValid")));
		GetHost(Valid)->SetAutoVMRecompile(false);
		ASSERT_THAT(IsNotNull(AddFloat(Valid, TEXT("Dirty"), TEXT("1.0"), EUAFVariableScope::Internal)));
		ASSERT_THAT(IsNull(Valid->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("Dirty"))));
		TArray<UObject*> AssetsWithErrors;
		ASSERT_THAT(IsTrue(RunOutOfDateAssetCompilation(AssetsWithErrors)));
		ASSERT_THAT(IsNotNull(Valid->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("Dirty")), TEXT("PIE start must compile the out-of-date System")));
		ASSERT_THAT(IsFalse(AssetsWithErrors.Contains(Valid)));

		// 3-4: a dirty System with an error is compiled, reported, and then not reported again until recompiled manually
		UUAFSystem* Broken = Track(CreateSystem(TEXT("SYS_CovPIEBroken")));
		GetHost(Broken)->SetAutoVMRecompile(false);
		ASSERT_THAT(IsTrue(AddForbiddenInputWrite(Broken, TEXT("In"))));
		TestRunner->AddExpectedError(TEXT("which has Input scope"), EAutomationExpectedErrorFlags::Contains, 0);
		AssetsWithErrors.Reset();
		ASSERT_THAT(IsTrue(RunOutOfDateAssetCompilation(AssetsWithErrors), TEXT("Unattended, PIE proceeds past the error dialog")));
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithErrors, CompileState(Broken)));
		ASSERT_THAT(IsTrue(AssetsWithErrors.Contains(Broken), TEXT("The errored System is reported to the PIE warning")));
		ASSERT_THAT(IsFalse(GetDisplayCompilePIEWarning(Broken), TEXT("After the warning the asset is not reported again until recompiled")));

		// 5-6: with the setting off nothing is compiled
		AutoCompileProperty->SetPropertyValue_InContainer(Settings, false);
		UUAFSystem* Skipped = Track(CreateSystem(TEXT("SYS_CovPIESkipped")));
		GetHost(Skipped)->SetAutoVMRecompile(false);
		ASSERT_THAT(IsNotNull(AddFloat(Skipped, TEXT("Dirty"), TEXT("1.0"), EUAFVariableScope::Internal)));
		AssetsWithErrors.Reset();
		ASSERT_THAT(IsTrue(RunOutOfDateAssetCompilation(AssetsWithErrors)));
		ASSERT_THAT(IsNull(Skipped->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("Dirty")), TEXT("bAutoCompileOutOfDateAssets=false must skip the compile")));
	}

	// CovID: G1-125 - UAF State Tree conditions require a binding on Value: unbound fails Compile with one error, bound passes
	// CQ port of the WITH_EDITOR-only Catch2 RequireBindingEnforcedFor LLTs (the UAFAll LLT target builds without the editor).
	TEST_METHOD(StateTreeConditions_CompileRequiresBinding)
	{
		const TCHAR* Conditions[] =
		{
			TEXT("UAFFloatCompareCondition"), TEXT("UAFIntegerCompareCondition"), TEXT("UAFEnumCompareCondition"),
			TEXT("UAFNameCompareCondition"), TEXT("UAFBoolCompareCondition"), TEXT("UAFDistanceThresholdCondition"),
			TEXT("UAFQuatThresholdCondition"), TEXT("UAFTransformThresholdCondition"), TEXT("UAFAngleThresholdCondition"),
			TEXT("UAFObjectIsValidCondition"),
		};
		for (const TCHAR* Name : Conditions)
		{
			UScriptStruct* Struct = FindObject<UScriptStruct>(nullptr, *FString::Printf(TEXT("/Script/UAFStateTree.%s"), Name));
			ASSERT_THAT(IsNotNull(Struct, Name));
			FStructProperty* ValueProperty = CastField<FStructProperty>(Struct->FindPropertyByName(TEXT("Value")));
			ASSERT_THAT(IsTrue(ValueProperty != nullptr && ValueProperty->Struct->IsChildOf(FBindableValueBase::StaticStruct()), *FString::Printf(TEXT("%s.Value is not a bindable"), Name)));
			CA_ASSUME(ValueProperty != nullptr);

			{
				FInstancedStruct Unbound;
				Unbound.InitializeAs(Struct);
				FTestCompileNodeContext Context;
				const EDataValidationResult Result = Unbound.GetMutable<FStateTreeNodeBase>().Compile(Context);
				ASSERT_THAT(IsTrue(Result == EDataValidationResult::Invalid, *FString::Printf(TEXT("%s compiled without its required binding"), Name)));
				ASSERT_THAT(AreEqual(1, Context.Errors.Num(), Name));
			}
			{
				FInstancedStruct Bound;
				Bound.InitializeAs(Struct);
				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Variable;
				ValueProperty->ContainerPtrToValuePtr<FBindableValueBase>(Bound.GetMutableMemory())->SetBinding(MoveTemp(Binding));
				FTestCompileNodeContext Context;
				const EDataValidationResult Result = Bound.GetMutable<FStateTreeNodeBase>().Compile(Context);
				ASSERT_THAT(IsTrue(Result == EDataValidationResult::Valid, *FString::Printf(TEXT("%s rejected a bound Value"), Name)));
				ASSERT_THAT(AreEqual(0, Context.Errors.Num(), Name));
			}
		}
	}

	// CovID: G1-127 - Editing a UserDefinedEnum recompiles the UAF assets using it; the default is kept by name
	// Covered dependents: the SV declaring the enum variable and a System importing it. ST Enum Compare / Chooser columns are not built.
	TEST_METHOD(UserDefinedEnumEdit_RecompilesDependents_KeepsValueByName)
	{
		UPackage* EnumPackage = CreatePackage(*FString::Printf(TEXT("/Temp/CovEnum_%s"), *FGuid::NewGuid().ToString()));
		UUserDefinedEnum* Enum = Cast<UUserDefinedEnum>(FEnumEditorUtils::CreateUserDefinedEnum(EnumPackage, TEXT("E_CovGait"), RF_Public | RF_Standalone | RF_Transactional));
		ASSERT_THAT(IsNotNull(Enum));
		Assets.Insert(Enum, 0);
		while (Enum->NumEnums() < 3) // two entries (Walk, Run) + MAX
		{
			FEnumEditorUtils::AddNewEnumeratorForUserDefinedEnum(Enum);
		}
		const FString RunName = Enum->GetNameStringByIndex(1);

		UUAFSharedVariables* SV = Track(CreateSharedVariables(TEXT("SV_CovEnum")));
		UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(SV, FAnimNextParamType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, Enum), TEXT("Gait"));
		ASSERT_THAT(IsNotNull(Entry));
		IUAFRigVMVariableInterface* Gait = Entry;
		ASSERT_THAT(IsTrue(Gait->SetDefaultValueFromString(RunName)));
		Recompile(SV);
		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_CovEnum")));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SV)));
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System)));

		{
			FCompileCounter Counter;
			FEnumEditorUtils::AddNewEnumeratorForUserDefinedEnum(Enum);
			ASSERT_THAT(IsTrue(Counter.Get(SV) >= 1, TEXT("Adding an enumerator recompiles the SV using the enum")));
			ASSERT_THAT(IsTrue(Counter.Get(System) >= 1, TEXT("...and the System importing it")));
		}
		{
			FCompileCounter Counter;
			FEnumEditorUtils::MoveEnumeratorInUserDefinedEnum(Enum, 1, 0); // Run moves to the front
			ASSERT_THAT(IsTrue(Counter.Get(SV) >= 1, TEXT("Reordering recompiles the SV")));
#if UAF_COVERAGE_KNOWN_BUGS
			// KNOWN BUG: reordering a UserDefinedEnum silently changes a UAF enum variable's authored default.
			// Symptom: default authored as NewEnumerator1 ("Run") reads back NewEnumerator0 after MoveEnumeratorInUserDefinedEnum(1 -> 0):
			// the stored value is kept by index, not remapped by name (DOC-468 says values remap by name; Blueprint defaults do,
			// via FEnumEditorUtils::BroadcastChanges). UAFUserDefinedTypeListeners.cpp HandlePostChange only recompiles.
			// Repro: UDE with two entries -> SV enum variable default = second entry -> move second entry to the top -> default changed.
			FString Value;
			ASSERT_THAT(IsTrue(Gait->GetDefaultValueString(Value)));
			ASSERT_THAT(IsTrue(Value == RunName, *FString::Printf(TEXT("Default must remap by name to %s, got %s"), *RunName, *Value)));
#endif // UAF_COVERAGE_KNOWN_BUGS
		}
		{
			FCompileCounter Counter;
			FEnumEditorUtils::RemoveEnumeratorFromUserDefinedEnum(Enum, Enum->NumEnums() - 2); // the last real entry
			ASSERT_THAT(IsTrue(Counter.Get(SV) >= 1, TEXT("Removing an enumerator recompiles the SV")));
			ASSERT_THAT(IsTrue(Counter.Get(System) >= 1));
		}
		Recompile(System);
		ASSERT_THAT(IsTrue(CompileState(System) != EAnimNextRigVMAssetState::Invalid));
	}

	// CovID: G1-128 - One compile request compiles each affected asset once (one broadcast per asset per compile)
	// Driven through the compilation request API the workspace Compile uses; the workspace toolbar itself is Slate.
	TEST_METHOD(CompileRequest_CompilesEachDependentOnce)
	{
		UUAFSharedVariables* SV = Track(CreateSharedVariables(TEXT("SV_CovBroadcast")));
		ASSERT_THAT(IsNotNull(AddFloat(SV, TEXT("A"), TEXT("1.0"), EUAFVariableScope::Internal)));
		Recompile(SV);
		UUAFSystem* SystemA = Track(CreateSystem(TEXT("SYS_CovBroadcastA")));
		UUAFSystem* SystemB = Track(CreateSystem(TEXT("SYS_CovBroadcastB")));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(SystemA, SV)));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(SystemB, SV)));
		Recompile(SystemA);
		Recompile(SystemB);

		{
			FCompileCounter Counter;
			UUAFRigVMAssetLibrary::RecompileVM(SystemA);
			const FString Counts = FString::Printf(TEXT("SV=%d SystemA=%d SystemB=%d"), Counter.Get(SV), Counter.Get(SystemA), Counter.Get(SystemB));
			ASSERT_THAT(AreEqual(1, Counter.Get(SystemA), *(TEXT("Compiling a System broadcasts once for it: ") + Counts)));
			ASSERT_THAT(AreEqual(0, Counter.Get(SystemB), *(TEXT("An unrelated importer is not compiled: ") + Counts)));
		}
		{
			// An SV edit compiles the SV and each importer, one compile broadcast per asset
			FCompileCounter Counter;
			ASSERT_THAT(IsNotNull(AddFloat(SV, TEXT("B"), TEXT("2.0"), EUAFVariableScope::Internal)));
			const FString Counts = FString::Printf(TEXT("SV=%d SystemA=%d SystemB=%d"), Counter.Get(SV), Counter.Get(SystemA), Counter.Get(SystemB));
			ASSERT_THAT(AreEqual(1, Counter.Get(SV), *(TEXT("The edited SV compiles once: ") + Counts)));
			ASSERT_THAT(AreEqual(1, Counter.Get(SystemA), *(TEXT("Each dependent compiles once: ") + Counts)));
			ASSERT_THAT(AreEqual(1, Counter.Get(SystemB), *(TEXT("Each dependent compiles once: ") + Counts)));
		}
		{
			// A bare recompile request on the SV (no edit) compiles only the SV
			FCompileCounter Counter;
			UUAFRigVMAssetLibrary::RecompileVM(SV);
			const FString Counts = FString::Printf(TEXT("SV=%d SystemA=%d SystemB=%d"), Counter.Get(SV), Counter.Get(SystemA), Counter.Get(SystemB));
			ASSERT_THAT(AreEqual(1, Counter.Get(SV), *Counts));
			ASSERT_THAT(AreEqual(0, Counter.Get(SystemA) + Counter.Get(SystemB), *Counts));
		}
	}

	// CovID: G1-130 - A call to a function that no longer exists is flagged at compile (not silently dropped)
	TEST_METHOD(DeletedFunction_CallerReportsMissingFunction)
	{
		// Marking a function public before its first compile logs these (no compiled function data yet)
		TestRunner->AddExpectedError(TEXT("has no instructions|Could not find|missing function"), EAutomationExpectedErrorFlags::Contains, 0);
		UUAFSystem* Host = Track(CreateSystem(TEXT("SYS_CovFunctionHost")));
		URigVMLibraryNode* Helper = UAFTestsUtilities::AddFunctionNode(Host, TEXT("Helper"));
		ASSERT_THAT(IsNotNull(Helper));
		// Give the function a body (entry -> return) so it compiles to instructions
		URigVMPin* EntryExec = Helper->GetEntryNode() ? Helper->GetEntryNode()->FindExecutePin() : nullptr;
		URigVMPin* ReturnExec = Helper->GetReturnNode() ? Helper->GetReturnNode()->FindExecutePin() : nullptr;
		ASSERT_THAT(IsTrue(EntryExec != nullptr && ReturnExec != nullptr, TEXT("Helper has no execute pins")));
			CA_ASSUME(EntryExec != nullptr && ReturnExec != nullptr);
		if (ReturnExec->GetLinkedSourcePins().Num() == 0)
		{
			ASSERT_THAT(IsTrue(UAFTestsUtilities::LinkPinsInGraph(Host, Helper->GetContainedGraph(), EntryExec->GetPinPath(), ReturnExec->GetPinPath())));
		}
		UUAFTestBlueprintLibrary::MarkFunctionAsPublic(Host, TEXT("Helper"));
		Recompile(Host);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(Host)));

		UUAFSystem* Caller = Track(CreateSystem(TEXT("SYS_CovFunctionCaller")));
		URigVMController* Controller = GetMainController(Caller);
		URigVMFunctionReferenceNode* Call = UAFTestsUtilities::AddExternalFunctionRefInGraph(Caller, Controller->GetGraph(), Host, TEXT("Helper"));
		ASSERT_THAT(IsNotNull(Call));
		URigVMUnitNode* Event = FindEventNode(Controller->GetGraph(), FRigUnit_AnimNextPrePhysicsEvent::StaticStruct());
		URigVMPin* CallExec = Call->FindExecutePin();
		FString PinNames;
		for (URigVMPin* Pin : Call->GetPins())
		{
			PinNames += Pin->GetName() + TEXT(" ");
		}
		ASSERT_THAT(IsNotNull(CallExec, *(TEXT("Function reference has no execute pin; pins: ") + PinNames)));
		ASSERT_THAT(IsTrue(Controller->AddLink(Event->GetName() + TEXT(".ExecuteContext"), CallExec->GetPinPath(), false)));
		Recompile(Caller);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(Caller), TEXT("Control: the call compiles while the function exists")));

		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFCovCompile", "DeleteFunction", "Delete Function"));
			ASSERT_THAT(IsTrue(UAFTestsUtilities::RemoveFunctionByName(Host, TEXT("Helper"))));
		}
		Recompile(Host);
		Recompile(Caller);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithErrors, CompileState(Caller), TEXT("The dangling call must fail the caller's compile")));
	}

	// CovID: G1-129 - An asset loaded cold has a compiled VM before first use and runs (no compile needed by the caller)
	// Saved to /Game/__CovTest/Compile, unloaded, reloaded. The cooked-load half (no compile attempted) needs a cooked build.
	TEST_METHOD(ColdLoadedSystem_HasCompiledVMAndRuns)
	{
		// Declared first, so it runs last: unloads the packages and deletes the folder after the world is gone
		const UE::UAF::Coverage::FScopedCoverageContentFolder Folder(TEXT("/Game/__CovTest/Compile"));
		const FString PackageName = Folder.GetPackageName(*FString::Printf(TEXT("SYS_CovColdLoad_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		const FString Filename = Folder.GetFilename(PackageName);
		FSoftObjectPath AssetPath;
		ON_SCOPE_EXIT
		{
			// Release the runner while the reloaded System is still loaded
			World.Destroy();
		};
		{
			UPackage* Package = CreatePackage(*PackageName);
			UFactory* Factory = NewObject<UUAFSystemFactory>();
			UUAFSystem* System = Cast<UUAFSystem>(Factory->FactoryCreateNew(UUAFSystem::StaticClass(), Package, TEXT("SYS_CovColdLoad"), RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
			ASSERT_THAT(IsNotNull(System));
			FString AddNodeName;
			ASSERT_THAT(AreEqual(FString(), BuildCounterGraph(System, 1.0f, AddNodeName)));
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			ASSERT_THAT(IsTrue(UPackage::SavePackage(Package, System, *Filename, SaveArgs), TEXT("Saving the System failed")));
			AssetPath = FSoftObjectPath(System);

			TArray<UPackage*> Packages = { Package };
			FText UnloadError;
			ASSERT_THAT(IsTrue(UPackageTools::UnloadPackages(Packages, UnloadError, /*bUnloadDirtyPackages*/ true), *UnloadError.ToString()));
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		ASSERT_THAT(IsNull(FindObject<UUAFSystem>(nullptr, *AssetPath.ToString()), TEXT("The System must be unloaded before the cold load")));

		FCompileCounter Counter;
		UUAFSystem* Loaded = LoadObject<UUAFSystem>(nullptr, *AssetPath.ToString());
		ASSERT_THAT(IsNotNull(Loaded));
		ASSERT_THAT(IsNotNull(Loaded->GetRigVM(), TEXT("The cold-loaded System must have a VM before first use")));
		ASSERT_THAT(IsFalse(UE::UAF::UncookedOnly::IAnimNextUncookedOnlyModule::Get().DoesAssetVariablesRequireCompilation(Loaded)));
		ASSERT_THAT(IsNotNull(Loaded->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("Count"))));
		ASSERT_THAT(AreNotEqual(EAnimNextRigVMAssetState::CompiledWithErrors, CompileState(Loaded)));
		AddInfo(FString::Printf(TEXT("Compile jobs during cold load: %d"), Counter.Get(Loaded)));

		ASSERT_THAT(IsTrue(World.Create(TEXT("CovColdLoadWorld"))));
		AActor* Actor = nullptr;
		UUAFComponent* Runner = SpawnUAFActor(World.World, Loaded, true, Actor);
		ASSERT_THAT(IsNotNull(Runner));
		World.Tick(4);
		ASSERT_THAT(IsTrue(ReadOutputFloat(Runner, TEXT("Out"), Loaded) >= 3.0f, TEXT("The cold-loaded System runs without an explicit compile")));
	}

	void AddInfo(const FString& InMessage)
	{
		TestRunner->AddInfo(InMessage);
	}

	// CovID: G1-048 - A compile error inside an imported SV is surfaced on the importer and the System does nothing at runtime
	TEST_METHOD(SharedVariablesCompileError_SurfacedAndBlocksImporter)
	{
		USkeletalMesh* Mesh = LoadTestSkeletalMesh();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Sequence = MakeTestSequence(Mesh->GetSkeleton());

		UUAFSharedVariables* Loco = Track(CreateSharedVariables(TEXT("SV_CovBrokenLoco")));
		ASSERT_THAT(IsNotNull(AddFloat(Loco, TEXT("Speed"), TEXT("1.0"), EUAFVariableScope::Internal)));
		Recompile(Loco);
		UUAFSharedVariables* Other = Track(CreateSharedVariables(TEXT("SV_CovBrokenOther")));
		ASSERT_THAT(IsNotNull(AddFloat(Other, TEXT("Speed"), TEXT("2.0"), EUAFVariableScope::Internal)));
		Recompile(Other);

		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_CovBrokenImporter")));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, Loco)));
		FString RunNodeName;
		ASSERT_THAT(AreEqual(FString(), BuildAnimNodeSystem(System, MakeModifyCurveDesc(TEXT("CovCurve"), 0.5f, nullptr, MakeSequencePlayerDesc(Sequence)), RunNodeName)));
		Recompile(System);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithSuccess, CompileState(System)));

		ASSERT_THAT(IsTrue(World.Create(TEXT("CovBrokenSVWorld"))));
		{
			AActor* Actor = nullptr;
			UUAFComponent* Runner = SpawnUAFActor(World.World, System, true, Actor);
			ASSERT_THAT(IsNotNull(Runner));
			World.Tick(3);
			float Value = 0.0f;
			bool bFound = false;
			bool bRan = false;
			ReadOutputCurve(Runner, World, TEXT("CovCurve"), Value, bFound, bRan);
			ASSERT_THAT(IsTrue(bRan && bFound, TEXT("Control: the System animates while its SV compiles")));
			ASSERT_THAT(IsNear(0.5f, Value, UE_KINDA_SMALL_NUMBER));
			Actor->Destroy();
		}

		// Break the SV: it now pulls in a second definition of Speed
		TestRunner->AddExpectedError(TEXT("overlapping"), EAutomationExpectedErrorFlags::Contains, 0);
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(Loco, Other)));
		Recompile(Loco);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithErrors, CompileState(Loco)));
		Recompile(System);
		ASSERT_THAT(IsTrue(CompileState(System) != EAnimNextRigVMAssetState::CompiledWithSuccess, TEXT("The importer must surface its SV's error, not show a clean compile")));

		AActor* Actor = nullptr;
		UUAFComponent* Runner = SpawnUAFActor(World.World, System, true, Actor);
		ASSERT_THAT(IsNotNull(Runner));
		World.Tick(3);
		float Value = 0.0f;
		bool bFound = false;
		bool bRan = false;
		ReadOutputCurve(Runner, World, TEXT("CovCurve"), Value, bFound, bRan);
		ASSERT_THAT(IsFalse(bFound, TEXT("A System whose imported SV has errors must not evaluate (bind pose), not keep animating")));
	}
};

} // namespace UE::UAF::Coverage::Compile

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
