// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AssetRegistry/AssetData.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetOps.h"
#include "RigMapperDefinition.h"
#include "RigMapperOp.h"

// These tests cover the controllers of the RigMapper retarget ops, called the way a script calls them: an edit marks the retargeter as modified
// and is undoable, SetSettings applies what GetSettings returns and asks the editor's asset reference filter about a new definition, and a
// controller kept after its op is gone refuses every call and changes nothing. Everything is built in memory.

namespace UE::RigMapperOp::Tests
{
	// an op of this plugin and one setting its SetSettings applies with a value it does not start with; both run under a Curve Remap op
	struct FOpControllerCase
	{
		const UScriptStruct* OpType;
		const TCHAR* ControllerClassName;
		const TCHAR* SettingName;
		const TCHAR* NewValue;
	};

	inline TArray<FOpControllerCase> GetOpControllerCases()
	{
		return {
			{ FIKRetargetRigMapperOp::StaticStruct(), TEXT("IKRetargetRigMapperOpController"), TEXT("bCopyAllSourceCurves"), TEXT("True") },
			{ FIKRetargetRigMapperUserDataOp::StaticStruct(), TEXT("IKRetargetRigMapperUserDataOpController"), TEXT("bCopyAllSourceCurves"), TEXT("True") },
		};
	}

	static const TCHAR* const GoneRefusal = TEXT("controller edited is gone");
	static const TCHAR* const RefusedFolder = TEXT("/Temp/RigMapperOpControllerTests/Refused");
	static const TCHAR* const RefusalReason = TEXT("The test filter refuses the assets in /Temp/RigMapperOpControllerTests/Refused.");

	// The refusals log a warning for native callers and, inside a script frame, raise a script error that is logged too. Registered as expected
	// so the tests also pass where log warnings are errors. The patterns also apply to the text of a failed assertion, so do not quote a raised
	// message in one.
	inline void ExpectRefusalWarnings(FAutomationTestBase& Test)
	{
		Test.AddExpectedMessagePlain(TEXT("The op this controller edited is gone"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		Test.AddExpectedMessagePlain(RefusalReason, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	}

	// Calls Func inside a script frame, the way a Python or Blueprint call arrives, and returns the script errors it raised (empty if none).
	inline FString CaptureScriptErrors(TFunction<void()>&& Func)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Func));
		return Capture.GetCapturedMessage();
	}

	// The parameters of one call of a controller function by reflection, each set to its default value.
	class FFunctionCall
	{
	public:
		explicit FFunctionCall(UFunction* InFunction)
			: Function(InFunction)
		{
			if (Function && Function->ParmsSize > 0)
			{
				Params.SetNumZeroed(Function->ParmsSize);
				Function->InitializeStruct(Params.GetData());
			}
		}

		~FFunctionCall()
		{
			if (Function && Params.Num() > 0)
			{
				Function->DestroyStruct(Params.GetData());
			}
		}

		FFunctionCall(const FFunctionCall&) = delete;
		FFunctionCall& operator=(const FFunctionCall&) = delete;

		// the first parameter that is not the return value, or null
		FProperty* GetArgument() const
		{
			if (!Function)
			{
				return nullptr;
			}
			for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
			{
				if (!It->HasAnyPropertyFlags(CPF_ReturnParm))
				{
					return *It;
				}
			}
			return nullptr;
		}

		FProperty* GetReturn() const
		{
			return Function ? Function->GetReturnProperty() : nullptr;
		}

		void* GetValue(const FProperty& InProperty)
		{
			return InProperty.ContainerPtrToValuePtr<void>(Params.GetData());
		}

		void Call(UObject& InObject)
		{
			if (Function)
			{
				InObject.ProcessEvent(Function, Params.Num() > 0 ? Params.GetData() : nullptr);
			}
		}

	private:
		UFunction* Function = nullptr;
		TArray<uint8> Params;
	};

	// A retargeter in its own in-memory package, transactional like an asset in the editor, so a test can see whether an edit dirties it.
	struct FRetargeterInPackage
	{
		TStrongObjectPtr<UIKRetargeter> Retargeter;
		UIKRetargeterController* Controller = nullptr;

		FRetargeterInPackage()
		{
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/RigMapperOpControllerTest_%s"), *FGuid::NewGuid().ToString()));
			Retargeter.Reset(NewObject<UIKRetargeter>(Package, TEXT("RTG_Test"), RF_Public | RF_Transactional));
			Controller = UIKRetargeterController::GetController(Retargeter.Get());
		}

		UPackage* GetPackage() const { return Retargeter->GetPackage(); }

		// clears the dirty flag and returns the version, so a test can see what the next call changes
		int32 StartWatching() const
		{
			GetPackage()->SetDirtyFlag(false);
			return Retargeter->GetVersion();
		}
	};

	// Adds an op of InOpType (and a Curve Remap op to run it under, if the stack has none) and returns its index, or INDEX_NONE.
	inline int32 AddRigMapperOp(UIKRetargeterController& InController, const UScriptStruct* InOpType)
	{
		bool bHasParent = false;
		for (int32 OpIndex = 0; OpIndex < InController.GetNumRetargetOps() && !bHasParent; ++OpIndex)
		{
			const FIKRetargetOpBase* Op = InController.GetRetargetOpByIndex(OpIndex);
			bHasParent = Op && Op->GetType() == FIKRetargetCurveRemapOp::StaticStruct();
		}
		if (!bHasParent && InController.AddRetargetOp(FIKRetargetCurveRemapOp::StaticStruct()) == INDEX_NONE)
		{
			return INDEX_NONE;
		}
		return InController.AddRetargetOp(InOpType);
	}

	// GetSettings into OutGet, SetSettings parameters in OutSet with that value and InSettingName set from InNewValue.
	// Returns the settings in OutSet, or null if the controller has no such functions or the setting cannot take the value.
	inline void* MakeRequestedSettings(FFunctionCall& OutGet, FFunctionCall& OutSet, UIKRetargetOpControllerBase& InOpController, const TCHAR* InSettingName, const TCHAR* InNewValue)
	{
		const FProperty* Returned = OutGet.GetReturn();
		const FStructProperty* Argument = CastField<FStructProperty>(OutSet.GetArgument());
		if (!Returned || !Argument || !Returned->SameType(Argument))
		{
			return nullptr;
		}
		OutGet.Call(InOpController);
		void* Requested = OutSet.GetValue(*Argument);
		Argument->CopyCompleteValue(Requested, OutGet.GetValue(*Returned));

		const FProperty* Setting = Argument->Struct->FindPropertyByName(InSettingName);
		if (!Setting || !Setting->ImportText_Direct(InNewValue, Setting->ContainerPtrToValuePtr<void>(Requested), nullptr, PPF_None))
		{
			return nullptr;
		}
		return Requested;
	}

	// Every function of InOpController's own class, called with default arguments after its op is gone, refuses with an error naming the function,
	// returns its default value, and leaves the retargeter alone.
	inline void TestEveryFunctionRefuses(FAutomationTestBase& Test, const FString& InWhat, UIKRetargetOpControllerBase& InOpController, const FRetargeterInPackage& InFixture)
	{
		Test.TestTrue(FString::Printf(TEXT("%s: the base controller knows the op's settings are destroyed"), *InWhat), InOpController.bOpSettingsDestroyed);
		const int32 VersionBefore = InFixture.StartWatching();
		int32 NumFunctions = 0;
		for (TFieldIterator<UFunction> FunctionIt(InOpController.GetClass(), EFieldIteratorFlags::ExcludeSuper); FunctionIt; ++FunctionIt)
		{
			UFunction* Function = *FunctionIt;
			if (!Function)
			{
				continue;
			}
			++NumFunctions;
			const FString FunctionName = Function->GetName();
			FFunctionCall Call(Function);
			const FString Raised = CaptureScriptErrors([&Call, &InOpController]() { Call.Call(InOpController); });
			Test.TestTrue(FString::Printf(TEXT("%s: %s refuses with an error that names it"), *InWhat, *FunctionName),
				Raised.Contains(FunctionName + TEXT(": ")) && Raised.Contains(GoneRefusal));
			if (const FProperty* Returned = Call.GetReturn())
			{
				FFunctionCall Defaults(Function);
				Test.TestTrue(FString::Printf(TEXT("%s: %s returns its default value"), *InWhat, *FunctionName),
					Returned->Identical(Call.GetValue(*Returned), Defaults.GetValue(*Returned), PPF_None));
			}
		}
		Test.TestTrue(FString::Printf(TEXT("%s: the controller has functions to call"), *InWhat), NumFunctions >= 2);
		Test.TestFalse(FString::Printf(TEXT("%s: the refused calls do not mark the retargeter as modified"), *InWhat), InFixture.GetPackage()->IsDirty());
		Test.TestEqual(FString::Printf(TEXT("%s: the refused calls leave the retargeter's version alone"), *InWhat), InFixture.Retargeter->GetVersion(), VersionBefore);
	}

	// Refuses the assets in RefusedFolder, giving RefusalReason.
	class FRefuseFolderFilter : public IAssetReferenceFilter
	{
	public:
		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			const FString PackagePath = AssetData.PackagePath.ToString();
			if (PackagePath == RefusedFolder || PackagePath.StartsWith(FString(RefusedFolder) + TEXT("/")))
			{
				if (OutOptionalFailureReason)
				{
					*OutOptionalFailureReason = FText::FromString(RefusalReason);
				}
				return false;
			}
			return true;
		}
	};

	// Binds the editor's asset reference filter to FRefuseFolderFilter for its lifetime, and restores the previous binding when it goes out of scope.
	struct FScopedRefuseFolderFilter
	{
		UEditorEngine::FOnMakeAssetReferenceFilter PreviousBinding;
		bool bBound = false;

		FScopedRefuseFolderFilter()
		{
			if (GEditor)
			{
				PreviousBinding = GEditor->OnMakeAssetReferenceFilter();
				GEditor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
				{
					return MakeShared<FRefuseFolderFilter>();
				});
				bBound = true;
			}
		}

		~FScopedRefuseFolderFilter()
		{
			if (bBound && GEditor)
			{
				GEditor->OnMakeAssetReferenceFilter() = PreviousBinding;
			}
		}
	};

	// A RigMapper definition in a new, unsaved package under InFolder, which only lives in memory.
	inline URigMapperDefinition* MakeDefinition(const TCHAR* InFolder)
	{
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("%s/RM_Test_%s"), InFolder, *FGuid::NewGuid().ToString()));
		if (!Package)
		{
			return nullptr;
		}
		Package->SetFlags(RF_Transient);
		return NewObject<URigMapperDefinition>(Package, TEXT("RM_Test"), RF_Public | RF_Transient);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperOpControllerEditsTest, "Animation.IKRig.Scripting.OpControllers.RigMapperOp.EditsMarkModifiedRoundTripAndUndo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperOpControllerEditsTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapperOp::Tests;

	FRetargeterInPackage Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}

	for (const FOpControllerCase& Case : GetOpControllerCases())
	{
		const int32 OpIndex = AddRigMapperOp(*Controller, Case.OpType);
		UIKRetargetOpControllerBase* OpController = OpIndex == INDEX_NONE ? nullptr : Controller->GetOpController(OpIndex);
		if (!TestNotNull(*FString::Printf(TEXT("%s has a controller"), Case.ControllerClassName), OpController) || !OpController)
		{
			continue;
		}
		const UClass* ControllerClass = OpController->GetClass();
		if (!TestTrue(*FString::Printf(TEXT("%s is the op's controller"), Case.ControllerClassName), ControllerClass && ControllerClass->GetName() == Case.ControllerClassName))
		{
			continue;
		}
		UFunction* GetSettings = OpController->FindFunction(TEXT("GetSettings"));
		UFunction* SetSettings = OpController->FindFunction(TEXT("SetSettings"));
		if (!TestTrue(*FString::Printf(TEXT("%s has GetSettings and SetSettings"), Case.ControllerClassName), GetSettings && SetSettings))
		{
			continue;
		}

		// the setting before the edit, to compare with after the undo
		FFunctionCall Before(GetSettings);
		Before.Call(*OpController);
		const FStructProperty* SettingsProperty = CastField<FStructProperty>(Before.GetReturn());
		const FProperty* Setting = SettingsProperty ? SettingsProperty->Struct->FindPropertyByName(Case.SettingName) : nullptr;
		if (!TestNotNull(*FString::Printf(TEXT("%s settings have %s"), Case.ControllerClassName, Case.SettingName), Setting) || !Setting || !SettingsProperty)
		{
			continue;
		}
		FString ValueBefore;
		Setting->ExportTextItem_Direct(ValueBefore, Setting->ContainerPtrToValuePtr<void>(Before.GetValue(*SettingsProperty)), nullptr, nullptr, PPF_None);

		// SetSettings with one setting changed, inside a caller's transaction
		FFunctionCall Get(GetSettings);
		FFunctionCall Set(SetSettings);
		void* Requested = MakeRequestedSettings(Get, Set, *OpController, Case.SettingName, Case.NewValue);
		if (!TestNotNull(*FString::Printf(TEXT("%s settings with %s changed"), Case.ControllerClassName, Case.SettingName), Requested) || !Requested)
		{
			continue;
		}
		const int32 VersionBefore = Fixture.StartWatching();
		FString Raised;
		{
			FScopedTransaction Transaction(NSLOCTEXT("RigMapperOpControllerTests", "SetSettings", "Set Settings"));
			Raised = CaptureScriptErrors([&Set, OpController]() { Set.Call(*OpController); });
		}
		TestTrue(*FString::Printf(TEXT("%s SetSettings raises nothing"), Case.ControllerClassName), Raised.IsEmpty());
		TestTrue(*FString::Printf(TEXT("%s SetSettings marks the retargeter as modified"), Case.ControllerClassName), Fixture.GetPackage()->IsDirty());
		TestNotEqual(*FString::Printf(TEXT("%s SetSettings changes the retargeter's version"), Case.ControllerClassName), Fixture.Retargeter->GetVersion(), VersionBefore);

		// GetSettings returns what SetSettings was given
		FFunctionCall After(GetSettings);
		After.Call(*OpController);
		TestTrue(*FString::Printf(TEXT("%s GetSettings returns the settings SetSettings applied"), Case.ControllerClassName),
			SettingsProperty->Identical(After.GetValue(*SettingsProperty), Requested, PPF_None));

		// undo puts the setting back (the op stack is restored into new memory, so the controller is got again)
		if (GEditor && GEditor->Trans)
		{
			GEditor->UndoTransaction();
			UIKRetargetOpControllerBase* ControllerAfterUndo = Controller->GetOpController(OpIndex);
			if (TestNotNull(*FString::Printf(TEXT("%s controller after undo"), Case.ControllerClassName), ControllerAfterUndo) && ControllerAfterUndo
				&& TestTrue(*FString::Printf(TEXT("%s is still the op after undo"), Case.ControllerClassName), ControllerAfterUndo->GetClass() == ControllerClass))
			{
				FFunctionCall Undone(GetSettings);
				Undone.Call(*ControllerAfterUndo);
				FString ValueAfterUndo;
				Setting->ExportTextItem_Direct(ValueAfterUndo, Setting->ContainerPtrToValuePtr<void>(Undone.GetValue(*SettingsProperty)), nullptr, nullptr, PPF_None);
				TestEqual(*FString::Printf(TEXT("%s undo puts %s back"), Case.ControllerClassName, Case.SettingName), ValueAfterUndo, ValueBefore);
			}
		}
		else
		{
			AddInfo(TEXT("No editor transaction buffer, so undo is not checked."));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperOpControllerGoneOpTest, "Animation.IKRig.Scripting.OpControllers.RigMapperOp.GoneOpRefusesEveryFunction", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperOpControllerGoneOpTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapperOp::Tests;
	ExpectRefusalWarnings(*this);

	FRetargeterInPackage Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}

	for (const FOpControllerCase& Case : GetOpControllerCases())
	{
		// a controller kept for an op that was removed
		{
			const int32 OpIndex = AddRigMapperOp(*Controller, Case.OpType);
			UIKRetargetOpControllerBase* OpController = OpIndex == INDEX_NONE ? nullptr : Controller->GetOpController(OpIndex);
			if (TestNotNull(*FString::Printf(TEXT("%s has a controller"), Case.ControllerClassName), OpController) && OpController
				&& TestTrue(*FString::Printf(TEXT("%s op is removed"), Case.ControllerClassName), Controller->RemoveRetargetOp(OpIndex)))
			{
				TestEveryFunctionRefuses(*this, FString::Printf(TEXT("%s after RemoveRetargetOp"), Case.ControllerClassName), *OpController, Fixture);
			}
		}

		// a controller kept for an op whose addition was undone
		if (GEditor && GEditor->Trans)
		{
			const int32 OpIndex = AddRigMapperOp(*Controller, Case.OpType);
			UIKRetargetOpControllerBase* OpController = OpIndex == INDEX_NONE ? nullptr : Controller->GetOpController(OpIndex);
			if (TestNotNull(*FString::Printf(TEXT("%s has a controller"), Case.ControllerClassName), OpController) && OpController)
			{
				GEditor->UndoTransaction();
				TestEveryFunctionRefuses(*this, FString::Printf(TEXT("%s after undoing its addition"), Case.ControllerClassName), *OpController, Fixture);
			}
		}
		else
		{
			AddInfo(TEXT("No editor transaction buffer, so undo is not checked."));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperOpControllerDefinitionReferenceTest, "Animation.IKRig.Scripting.OpControllers.RigMapperOp.SetSettingsChecksTheDefinitionReference", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperOpControllerDefinitionReferenceTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapperOp::Tests;
	ExpectRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FRetargeterInPackage Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}
	const int32 OpIndex = AddRigMapperOp(*Controller, FIKRetargetRigMapperOp::StaticStruct());
	UIKRetargetRigMapperOpController* RigMapper = OpIndex == INDEX_NONE ? nullptr : Cast<UIKRetargetRigMapperOpController>(Controller->GetOpController(OpIndex));
	URigMapperDefinition* RefusedDefinition = MakeDefinition(RefusedFolder);
	URigMapperDefinition* AllowedDefinition = MakeDefinition(TEXT("/Temp/RigMapperOpControllerTests/Allowed"));
	if (!TestNotNull(TEXT("RigMapper op controller"), RigMapper) || !RigMapper
		|| !TestNotNull(TEXT("Refused definition"), RefusedDefinition) || !RefusedDefinition
		|| !TestNotNull(TEXT("Allowed definition"), AllowedDefinition) || !AllowedDefinition)
	{
		return false;
	}

	FScopedRefuseFolderFilter Filter;

	// a definition the filter refuses is not assigned, and the other requested settings are not applied either
	{
		FIKRetargetRigMapperOpSettings Requested = RigMapper->GetSettings();
		const URigMapperDefinition* DefinitionBefore = Requested.Definition;
		const bool bCopyAllBefore = Requested.bCopyAllSourceCurves;
		Requested.Definition = RefusedDefinition;
		Requested.bCopyAllSourceCurves = !bCopyAllBefore;
		const int32 VersionBefore = Fixture.StartWatching();
		const FString Raised = CaptureScriptErrors([&]() { RigMapper->SetSettings(Requested); });
		TestTrue(TEXT("SetSettings with a refused definition raises a refusal naming the function, the definition and the reason"),
			Raised.Contains(TEXT("SetSettings: ")) && Raised.Contains(RefusedDefinition->GetPathName()) && Raised.Contains(RefusalReason));
		TestTrue(TEXT("SetSettings with a refused definition keeps the op's definition"), RigMapper->GetSettings().Definition == DefinitionBefore);
		TestTrue(TEXT("SetSettings with a refused definition applies none of the other settings"), RigMapper->GetSettings().bCopyAllSourceCurves == bCopyAllBefore);
		TestFalse(TEXT("SetSettings with a refused definition does not mark the retargeter as modified"), Fixture.GetPackage()->IsDirty());
		TestEqual(TEXT("SetSettings with a refused definition leaves the retargeter's version alone"), Fixture.Retargeter->GetVersion(), VersionBefore);
	}

	// a definition the filter allows is assigned
	{
		FIKRetargetRigMapperOpSettings Requested = RigMapper->GetSettings();
		Requested.Definition = AllowedDefinition;
		Fixture.StartWatching();
		const FString Raised = CaptureScriptErrors([&]() { RigMapper->SetSettings(Requested); });
		TestTrue(TEXT("SetSettings with an allowed definition raises nothing"), Raised.IsEmpty());
		TestTrue(TEXT("SetSettings with an allowed definition assigns it"), RigMapper->GetSettings().Definition == AllowedDefinition);
		TestTrue(TEXT("SetSettings with an allowed definition marks the retargeter as modified"), Fixture.GetPackage()->IsDirty());
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
