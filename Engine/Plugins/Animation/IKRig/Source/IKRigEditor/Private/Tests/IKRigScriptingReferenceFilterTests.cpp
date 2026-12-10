// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Async/Async.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/TransBuffer.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Guid.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/ScopeLock.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargetChainMapping.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/RetargetOps/AlignPoleVectorOp.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "Retargeter/RetargetOps/StretchChainOp.h"
#include "Rig/IKRigDefinition.h"
#include "RigEditor/IKRigController.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover the setters that assign an asset reference from a script (the retargeter and IK Rig controllers, the op controllers, and the
// setters that read a value from text): they ask the editor's asset reference filter for the edited asset, as the editor's asset pickers do, and
// refuse an asset the filter does not allow, changing nothing. The tests bind a filter that refuses the
// assets in one folder of the test mount. Everything is built in memory; nothing is saved.

namespace UE::IKRigEditor::Tests::ReferenceFilter
{
	static const TCHAR* const RefusedFolder = TEXT("/IKRigScriptingTests/Refused");
	static const TCHAR* const RefusalReason = TEXT("The test filter refuses the assets in /IKRigScriptingTests/Refused.");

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

	// Unbinds the editor's asset reference filter for its lifetime (the project may bind one), so every reference is allowed, and restores the
	// previous binding when it goes out of scope.
	struct FScopedNoFilter
	{
		UEditorEngine::FOnMakeAssetReferenceFilter PreviousBinding;
		bool bUnbound = false;

		FScopedNoFilter()
		{
			if (GEditor)
			{
				PreviousBinding = GEditor->OnMakeAssetReferenceFilter();
				GEditor->OnMakeAssetReferenceFilter().Unbind();
				bUnbound = true;
			}
		}

		~FScopedNoFilter()
		{
			if (bUnbound && GEditor)
			{
				GEditor->OnMakeAssetReferenceFilter() = PreviousBinding;
			}
		}
	};

	// A new, unsaved package in RefusedFolder, which only lives in memory.
	inline UPackage* MakeRefusedPackage(const TCHAR* InBaseName)
	{
		const FString PackageName = FString::Printf(TEXT("%s/%s_%s"), RefusedFolder, InBaseName, *FGuid::NewGuid().ToString());
		UPackage* Package = CreatePackage(*PackageName);
		if (Package)
		{
			Package->SetFlags(RF_Transient);
		}
		return Package;
	}

	// Moves a test character's mesh and IK Rig into RefusedFolder, so the test filter refuses them.
	inline bool MoveIntoRefusedFolder(FTestCharacter& InCharacter)
	{
		UPackage* MeshPackage = MakeRefusedPackage(TEXT("SK_Refused"));
		UPackage* RigPackage = MakeRefusedPackage(TEXT("IK_Refused"));
		if (!MeshPackage || !RigPackage || !InCharacter.Mesh || !InCharacter.IKRig)
		{
			return false;
		}
		const ERenameFlags Flags = REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty;
		return InCharacter.Mesh->Rename(nullptr, MeshPackage, Flags) && InCharacter.IKRig->Rename(nullptr, RigPackage, Flags);
	}

	// An enum in RefusedFolder, to complete a variable's type with.
	inline UEnum* MakeRefusedEnum()
	{
		UPackage* Package = MakeRefusedPackage(TEXT("E_Refused"));
		if (!Package)
		{
			return nullptr;
		}
		UEnum* Enum = NewObject<UEnum>(Package, TEXT("E_Refused"), RF_Transient);
		TArray<TPair<FName, int64>> Names;
		Names.Emplace(TEXT("E_Refused::First"), 0);
		Enum->SetEnums(Names, UEnum::ECppForm::EnumClass, UEnum::EUnderlyingType::uint8, EEnumFlags::None, UEnum::EAddMaxKeyIfMissing::Yes);
		return Enum;
	}

	inline int32 GetUndoQueueLength()
	{
		return GEditor && GEditor->Trans ? GEditor->Trans->GetQueueLength() : 0;
	}

	// True if Raised names the function, the refused asset and the filter's reason.
	inline bool IsReferenceRefusal(const FString& Raised, const TCHAR* InFunctionName, const UObject* InRefusedAsset)
	{
		return InRefusedAsset
			&& Raised.Contains(FString(InFunctionName) + TEXT(": "))
			&& Raised.Contains(InRefusedAsset->GetPathName())
			&& Raised.Contains(RefusalReason);
	}

	// The refusals log a warning for native callers and raise a script error. Registered as expected so the tests also pass where log warnings
	// are errors. The patterns also apply to the text of a failed assertion, so do not quote a raised message in one.
	inline void ExpectReferenceRefusalWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] =
		{
			TEXT("SetIKRig: "), TEXT("SetPreviewMesh: "), TEXT("AssignIKRigToAllOps: "), TEXT("SetVariableValueType: "), TEXT("SetSkeletalMesh: "),
			TEXT("SetSettings: "), TEXT("SetVariableDefaultValue: "), TEXT("SetPropertyOverrideValue: "),
		};
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// Moves only a test character's mesh into RefusedFolder, so the test filter refuses the mesh and allows the IK Rig that uses it as its preview mesh.
	inline bool MoveMeshIntoRefusedFolder(FTestCharacter& InCharacter)
	{
		UPackage* MeshPackage = MakeRefusedPackage(TEXT("SK_Refused"));
		if (!MeshPackage || !InCharacter.Mesh)
		{
			return false;
		}
		return InCharacter.Mesh->Rename(nullptr, MeshPackage, REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	}

	// Keeps the lines the IK Rig editor logs while it is in scope.
	class FScopedWarningCapture : public FOutputDevice
	{
	public:
		FScopedWarningCapture()
		{
			GLog->AddOutputDevice(this);
		}

		virtual ~FScopedWarningCapture() override
		{
			GLog->RemoveOutputDevice(this);
		}

		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			// a warning the test expects reaches the log at a lower verbosity, so every line of the category is kept
			if (Category == CapturedCategory)
			{
				FScopeLock Lock(&LinesLock);
				Lines.Add(V);
			}
		}

		virtual bool CanBeUsedOnAnyThread() const override
		{
			return true;
		}

		// true if a captured line contains every one of the given texts
		bool HasLineWithAll(const TArray<FString>& InTexts)
		{
			GLog->Flush();
			FScopeLock Lock(&LinesLock);
			return Lines.ContainsByPredicate([&InTexts](const FString& Line)
			{
				return !InTexts.ContainsByPredicate([&Line](const FString& Text) { return !Line.Contains(Text); });
			});
		}

	private:
		const FName CapturedCategory = TEXT("LogIKRigEditor");
		FCriticalSection LinesLock;
		TArray<FString> Lines;
	};

	// The controller of a new op of the given type added to the retargeter's op stack, or null if it could not be added.
	template<typename ControllerType>
	ControllerType* AddOpAndGetController(UIKRetargeterController* InController, const UScriptStruct* InOpType)
	{
		const int32 OpIndex = InController->AddRetargetOp(InOpType);
		return OpIndex == INDEX_NONE ? nullptr : Cast<ControllerType>(InController->GetOpController(OpIndex));
	}

	// SetSettings with the op's IK Rig changed to InRefusedRig, and another setting changed, is refused and changes nothing.
	template<typename SettingsType, typename ControllerType>
	void TestSetSettingsRefusesRig(FAutomationTestBase& Test, const TCHAR* InOpLabel, ControllerType& InOpController, const UIKRetargeter& InRetargeter, const UIKRigDefinition* InRefusedRig)
	{
		SettingsType Requested = InOpController.GetSettings();
		const UIKRigDefinition* RigBefore = Requested.IKRigAsset;
		const bool bEnabledBefore = Requested.bEnabled;
		Requested.IKRigAsset = InRefusedRig;
		Requested.bEnabled = !bEnabledBefore;
		const int32 VersionBefore = InRetargeter.GetVersion();
		const FString Raised = CaptureScriptErrors([&]() { InOpController.SetSettings(Requested); });
		Test.TestTrue(FString::Printf(TEXT("%s SetSettings with a refused IK Rig raises a reference filter refusal naming the function, the asset and the reason"), InOpLabel),
			IsReferenceRefusal(Raised, TEXT("SetSettings"), InRefusedRig));
		Test.TestTrue(FString::Printf(TEXT("%s SetSettings with a refused IK Rig keeps the op's IK Rig"), InOpLabel), InOpController.GetSettings().IKRigAsset == RigBefore);
		Test.TestTrue(FString::Printf(TEXT("%s SetSettings with a refused IK Rig applies none of the other settings"), InOpLabel), InOpController.GetSettings().bEnabled == bEnabledBefore);
		Test.TestTrue(FString::Printf(TEXT("%s SetSettings with a refused IK Rig does not touch the retargeter"), InOpLabel), InRetargeter.GetVersion() == VersionBefore);
	}

	// SetSettings that keeps the op's existing IK Rig, which the filter refuses, is not refused: only a reference that changes is checked.
	template<typename SettingsType, typename ControllerType>
	void TestSetSettingsKeepsExistingRig(FAutomationTestBase& Test, const TCHAR* InOpLabel, ControllerType& InOpController, const UIKRigDefinition* InExistingRig)
	{
		SettingsType Requested = InOpController.GetSettings();
		Test.TestTrue(FString::Printf(TEXT("%s starts with the refused IK Rig, assigned while no filter was bound"), InOpLabel), Requested.IKRigAsset == InExistingRig);
		Requested.bEnabled = !Requested.bEnabled;
		const bool bRequestedEnabled = Requested.bEnabled;
		const FString Raised = CaptureScriptErrors([&]() { InOpController.SetSettings(Requested); });
		TestRaisedNothing(Test, *FString::Printf(TEXT("%s SetSettings that keeps its existing IK Rig raises nothing"), InOpLabel), Raised);
		Test.TestTrue(FString::Printf(TEXT("%s SetSettings that keeps its existing IK Rig applies the other settings"), InOpLabel), InOpController.GetSettings().bEnabled == bRequestedEnabled);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterRetargeterSettersTest, "Animation.IKRig.Scripting.ReferenceFilter.RetargeterSettersRefuseFilteredAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterRetargeterSettersTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;
	FScopedRefuseFolderFilter Filter;

	FAlignableRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}

	FTestCharacter Refused;
	if (!TestTrue(TEXT("The refused character is in the refused folder"), MoveIntoRefusedFolder(Refused)))
	{
		return false;
	}
	UIKRigDefinition* RefusedRig = Refused.IKRig.Get();
	USkeletalMesh* RefusedMesh = Refused.Mesh.Get();
	if (!TestNotNull(TEXT("Refused IK Rig"), RefusedRig) || !RefusedRig || !TestNotNull(TEXT("Refused mesh"), RefusedMesh) || !RefusedMesh)
	{
		return false;
	}

	for (const ERetargetSourceOrTarget SourceOrTarget : { ERetargetSourceOrTarget::Source, ERetargetSourceOrTarget::Target })
	{
		const UIKRigDefinition* RigBefore = Controller->GetIKRig(SourceOrTarget);
		const USkeletalMesh* MeshBefore = Controller->GetPreviewMesh(SourceOrTarget);
		TestTrue(TEXT("The retargeter starts with an IK Rig and a preview mesh"), RigBefore != nullptr && MeshBefore != nullptr);

		// an IK Rig the filter refuses is not assigned, and its preview mesh is not either
		int32 UndoBefore = GetUndoQueueLength();
		FString Raised = CaptureScriptErrors([&]() { Controller->SetIKRig(SourceOrTarget, RefusedRig); });
		TestTrue(TEXT("Setting a refused IK Rig raises a reference filter refusal naming the function, the asset and the reason"), IsReferenceRefusal(Raised, TEXT("SetIKRig"), RefusedRig));
		TestTrue(TEXT("Setting a refused IK Rig keeps the previous IK Rig"), Controller->GetIKRig(SourceOrTarget) == RigBefore);
		TestTrue(TEXT("Setting a refused IK Rig keeps the previous preview mesh"), Controller->GetPreviewMesh(SourceOrTarget) == MeshBefore);
		TestEqual(TEXT("Setting a refused IK Rig adds no undo entry"), GetUndoQueueLength(), UndoBefore);

		// a preview mesh the filter refuses is not assigned
		UndoBefore = GetUndoQueueLength();
		Raised = CaptureScriptErrors([&]() { Controller->SetPreviewMesh(SourceOrTarget, RefusedMesh); });
		TestTrue(TEXT("Setting a refused preview mesh raises a reference filter refusal naming the function, the asset and the reason"), IsReferenceRefusal(Raised, TEXT("SetPreviewMesh"), RefusedMesh));
		TestTrue(TEXT("Setting a refused preview mesh keeps the previous preview mesh"), Controller->GetPreviewMesh(SourceOrTarget) == MeshBefore);
		TestEqual(TEXT("Setting a refused preview mesh adds no undo entry"), GetUndoQueueLength(), UndoBefore);
	}

	// assigning a refused IK Rig to all ops leaves every op's IK Rig as it was
	const TArray<UIKRigDefinition*> OpRigsBefore = Controller->GetAllTargetIKRigs();
	TestTrue(TEXT("The default ops use the target IK Rig"), OpRigsBefore.Contains(Fixture.Target.IKRig.Get()));
	int32 UndoBefore = GetUndoQueueLength();
	FString Raised = CaptureScriptErrors([&]() { Controller->AssignIKRigToAllOps(ERetargetSourceOrTarget::Target, RefusedRig); });
	TestTrue(TEXT("Assigning a refused IK Rig to all ops raises a reference filter refusal naming the function, the asset and the reason"), IsReferenceRefusal(Raised, TEXT("AssignIKRigToAllOps"), RefusedRig));
	TestTrue(TEXT("Assigning a refused IK Rig to all ops keeps the ops' IK Rigs"), Controller->GetAllTargetIKRigs() == OpRigsBefore);
	TestEqual(TEXT("Assigning a refused IK Rig to all ops adds no undo entry"), GetUndoQueueLength(), UndoBefore);

	// a variable type completed by an object the filter refuses is not set
	const FName Variable = Controller->AddNewVariable(TEXT("FilteredVariable"));
	const EPropertyBagPropertyType TypeBefore = Controller->GetVariableValueType(Variable);
	const UObject* TypeObjectBefore = Controller->GetVariableValueTypeObject(Variable);
	UEnum* RefusedEnum = MakeRefusedEnum();
	if (TestNotNull(TEXT("Refused enum"), RefusedEnum) && RefusedEnum)
	{
		UndoBefore = GetUndoQueueLength();
		bool bResult = true;
		Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableValueType(Variable, EPropertyBagPropertyType::Enum, RefusedEnum); });
		TestFalse(TEXT("Setting a variable type completed by a refused enum returns false"), bResult);
		TestTrue(TEXT("Setting a variable type completed by a refused enum raises a reference filter refusal naming the function, the asset and the reason"), IsReferenceRefusal(Raised, TEXT("SetVariableValueType"), RefusedEnum));
		TestTrue(TEXT("Setting a variable type completed by a refused enum keeps the type"), Controller->GetVariableValueType(Variable) == TypeBefore);
		TestTrue(TEXT("Setting a variable type completed by a refused enum keeps the type object"), Controller->GetVariableValueTypeObject(Variable) == TypeObjectBefore);
		TestEqual(TEXT("Setting a variable type completed by a refused enum adds no undo entry"), GetUndoQueueLength(), UndoBefore);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterRigSetSkeletalMeshTest, "Animation.IKRig.Scripting.ReferenceFilter.RigSetSkeletalMeshRefusesFilteredAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterRigSetSkeletalMeshTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;
	FScopedRefuseFolderFilter Filter;

	FTestCharacter Character;
	UIKRigController* RigController = Character.RigController;
	if (!TestNotNull(TEXT("IK Rig controller"), RigController) || !RigController)
	{
		return false;
	}

	FTestCharacter Refused;
	if (!TestTrue(TEXT("The refused character is in the refused folder"), MoveIntoRefusedFolder(Refused)))
	{
		return false;
	}
	USkeletalMesh* RefusedMesh = Refused.Mesh.Get();
	if (!TestNotNull(TEXT("Refused mesh"), RefusedMesh) || !RefusedMesh)
	{
		return false;
	}

	const USkeletalMesh* MeshBefore = RigController->GetSkeletalMesh();
	TestTrue(TEXT("The IK Rig starts with its own mesh"), MeshBefore == Character.Mesh.Get());
	const int32 UndoBefore = GetUndoQueueLength();
	bool bResult = true;
	const FString Raised = CaptureScriptErrors([&]() { bResult = RigController->SetSkeletalMesh(RefusedMesh); });
	TestFalse(TEXT("Setting a refused skeletal mesh returns false"), bResult);
	TestTrue(TEXT("Setting a refused skeletal mesh raises a reference filter refusal naming the function, the asset and the reason"), IsReferenceRefusal(Raised, TEXT("SetSkeletalMesh"), RefusedMesh));
	TestTrue(TEXT("Setting a refused skeletal mesh keeps the previous mesh"), RigController->GetSkeletalMesh() == MeshBefore);
	TestEqual(TEXT("Setting a refused skeletal mesh adds no undo entry"), GetUndoQueueLength(), UndoBefore);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterAllowedAssetTest, "Animation.IKRig.Scripting.ReferenceFilter.AllowedAssetStillAssigns", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterAllowedAssetTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;
	FScopedRefuseFolderFilter Filter;

	FAlignableRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}

	// assets outside the refused folder still assign, with the refusing filter bound
	FTestCharacter Other;
	UIKRigDefinition* OtherRig = Other.IKRig.Get();
	USkeletalMesh* OtherMesh = Other.Mesh.Get();
	if (!TestNotNull(TEXT("Other IK Rig"), OtherRig) || !OtherRig || !TestNotNull(TEXT("Other mesh"), OtherMesh) || !OtherMesh)
	{
		return false;
	}

	FString Raised = CaptureScriptErrors([&]() { Controller->AssignIKRigToAllOps(ERetargetSourceOrTarget::Target, OtherRig); });
	TestRaisedNothing(*this, TEXT("Assigning an allowed IK Rig to all ops raises nothing"), Raised);
	TestTrue(TEXT("Assigning an allowed IK Rig to all ops assigns it"), Controller->GetAllTargetIKRigs().Contains(OtherRig));

	for (const ERetargetSourceOrTarget SourceOrTarget : { ERetargetSourceOrTarget::Source, ERetargetSourceOrTarget::Target })
	{
		Raised = CaptureScriptErrors([&]() { Controller->SetIKRig(SourceOrTarget, OtherRig); });
		TestRaisedNothing(*this, TEXT("Setting an allowed IK Rig raises nothing"), Raised);
		TestTrue(TEXT("Setting an allowed IK Rig assigns it"), Controller->GetIKRig(SourceOrTarget) == OtherRig);

		Raised = CaptureScriptErrors([&]() { Controller->SetPreviewMesh(SourceOrTarget, OtherMesh); });
		TestRaisedNothing(*this, TEXT("Setting an allowed preview mesh raises nothing"), Raised);
		TestTrue(TEXT("Setting an allowed preview mesh assigns it"), Controller->GetPreviewMesh(SourceOrTarget) == OtherMesh);

		// clearing is always allowed
		Raised = CaptureScriptErrors([&]() { Controller->SetPreviewMesh(SourceOrTarget, nullptr); });
		TestRaisedNothing(*this, TEXT("Clearing the preview mesh raises nothing"), Raised);
		TestTrue(TEXT("Clearing the preview mesh falls back to the IK Rig's mesh"), Controller->GetPreviewMesh(SourceOrTarget) == OtherRig->GetPreviewMesh());

		Raised = CaptureScriptErrors([&]() { Controller->SetIKRig(SourceOrTarget, nullptr); });
		TestRaisedNothing(*this, TEXT("Clearing the IK Rig raises nothing"), Raised);
		TestNull(TEXT("Clearing the IK Rig clears it"), Controller->GetIKRig(SourceOrTarget));
	}

	// a variable type completed by an allowed enum is set
	const FName Variable = Controller->AddNewVariable(TEXT("AllowedVariable"));
	UEnum* AllowedEnum = StaticEnum<ERetargetSourceOrTarget>();
	bool bResult = false;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableValueType(Variable, EPropertyBagPropertyType::Enum, AllowedEnum); });
	TestRaisedNothing(*this, TEXT("Setting a variable type completed by an allowed enum raises nothing"), Raised);
	TestTrue(TEXT("Setting a variable type completed by an allowed enum returns true"), bResult);
	TestTrue(TEXT("Setting a variable type completed by an allowed enum sets the type object"), Controller->GetVariableValueTypeObject(Variable) == AllowedEnum);

	// the IK Rig's skeletal mesh, set to an allowed mesh and cleared
	UIKRigController* RigController = Fixture.Source.RigController;
	if (TestNotNull(TEXT("IK Rig controller"), RigController) && RigController)
	{
		bResult = false;
		Raised = CaptureScriptErrors([&]() { bResult = RigController->SetSkeletalMesh(OtherMesh); });
		TestRaisedNothing(*this, TEXT("Setting an allowed skeletal mesh raises nothing"), Raised);
		TestTrue(TEXT("Setting an allowed skeletal mesh returns true"), bResult);
		TestTrue(TEXT("Setting an allowed skeletal mesh assigns it"), RigController->GetSkeletalMesh() == OtherMesh);

		// a rig with no solvers needs no bones, so it also takes no mesh
		bResult = false;
		Raised = CaptureScriptErrors([&]() { bResult = RigController->SetSkeletalMesh(nullptr); });
		TestRaisedNothing(*this, TEXT("Clearing the skeletal mesh raises nothing"), Raised);
		TestTrue(TEXT("Clearing the skeletal mesh returns true"), bResult);
		TestNull(TEXT("Clearing the skeletal mesh clears it"), RigController->GetSkeletalMesh());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterOpSetIKRigTest, "Animation.IKRig.Scripting.ReferenceFilter.OpSetIKRigRefusesFilteredAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterOpSetIKRigTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;
	FScopedRefuseFolderFilter Filter;

	FAlignableRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}

	UIKRetargetRunIKRigController* RunIKRig = AddOpAndGetController<UIKRetargetRunIKRigController>(Controller, FIKRetargetRunIKRigOp::StaticStruct());
	UIKRetargetStretchChainController* StretchChain = AddOpAndGetController<UIKRetargetStretchChainController>(Controller, FIKRetargetStretchChainOp::StaticStruct());
	if (!TestNotNull(TEXT("Run IK Rig op controller"), RunIKRig) || !RunIKRig || !TestNotNull(TEXT("Stretch Chain op controller"), StretchChain) || !StretchChain)
	{
		return false;
	}

	FTestCharacter Refused;
	if (!TestTrue(TEXT("The refused character is in the refused folder"), MoveIntoRefusedFolder(Refused)))
	{
		return false;
	}
	UIKRigDefinition* RefusedRig = Refused.IKRig.Get();
	FTestCharacter Other;
	UIKRigDefinition* OtherRig = Other.IKRig.Get();
	if (!TestNotNull(TEXT("Refused IK Rig"), RefusedRig) || !RefusedRig || !TestNotNull(TEXT("Other IK Rig"), OtherRig) || !OtherRig)
	{
		return false;
	}

	// an IK Rig the filter refuses is not assigned to the op, and the retargeter is not touched
	const UIKRigDefinition* RunIKRigBefore = RunIKRig->GetSettings().IKRigAsset;
	int32 VersionBefore = Retargeter->GetVersion();
	FString Raised = CaptureScriptErrors([&]() { RunIKRig->SetIKRig(RefusedRig); });
	TestTrue(TEXT("Run IK Rig SetIKRig with a refused IK Rig raises a reference filter refusal naming the function, the asset and the reason"), IsReferenceRefusal(Raised, TEXT("SetIKRig"), RefusedRig));
	TestTrue(TEXT("Run IK Rig SetIKRig with a refused IK Rig keeps the op's IK Rig"), RunIKRig->GetSettings().IKRigAsset == RunIKRigBefore);
	TestTrue(TEXT("Run IK Rig SetIKRig with a refused IK Rig does not touch the retargeter"), Retargeter->GetVersion() == VersionBefore);

	const UIKRigDefinition* StretchChainBefore = StretchChain->GetSettings().IKRigAsset;
	VersionBefore = Retargeter->GetVersion();
	Raised = CaptureScriptErrors([&]() { StretchChain->SetIKRig(RefusedRig); });
	TestTrue(TEXT("Stretch Chain SetIKRig with a refused IK Rig raises a reference filter refusal naming the function, the asset and the reason"), IsReferenceRefusal(Raised, TEXT("SetIKRig"), RefusedRig));
	TestTrue(TEXT("Stretch Chain SetIKRig with a refused IK Rig keeps the op's IK Rig"), StretchChain->GetSettings().IKRigAsset == StretchChainBefore);
	TestTrue(TEXT("Stretch Chain SetIKRig with a refused IK Rig does not touch the retargeter"), Retargeter->GetVersion() == VersionBefore);

	// an allowed IK Rig is assigned, and None clears it, with the refusing filter bound
	Raised = CaptureScriptErrors([&]() { RunIKRig->SetIKRig(OtherRig); });
	TestRaisedNothing(*this, TEXT("Run IK Rig SetIKRig with an allowed IK Rig raises nothing"), Raised);
	TestTrue(TEXT("Run IK Rig SetIKRig with an allowed IK Rig assigns it"), RunIKRig->GetSettings().IKRigAsset == OtherRig);
	Raised = CaptureScriptErrors([&]() { StretchChain->SetIKRig(OtherRig); });
	TestRaisedNothing(*this, TEXT("Stretch Chain SetIKRig with an allowed IK Rig raises nothing"), Raised);
	TestTrue(TEXT("Stretch Chain SetIKRig with an allowed IK Rig assigns it"), StretchChain->GetSettings().IKRigAsset == OtherRig);

	Raised = CaptureScriptErrors([&]() { RunIKRig->SetIKRig(nullptr); });
	TestRaisedNothing(*this, TEXT("Run IK Rig SetIKRig with None raises nothing"), Raised);
	TestTrue(TEXT("Run IK Rig SetIKRig with None clears the op's IK Rig"), RunIKRig->GetSettings().IKRigAsset == nullptr);
	Raised = CaptureScriptErrors([&]() { StretchChain->SetIKRig(nullptr); });
	TestRaisedNothing(*this, TEXT("Stretch Chain SetIKRig with None raises nothing"), Raised);
	TestTrue(TEXT("Stretch Chain SetIKRig with None clears the op's IK Rig"), StretchChain->GetSettings().IKRigAsset == nullptr);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterOpSetSettingsTest, "Animation.IKRig.Scripting.ReferenceFilter.OpSetSettingsRefusesFilteredAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterOpSetSettingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;

	FAlignableRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}

	// every op whose settings hold an IK Rig
	UIKRetargetFKChainsController* FKChains = AddOpAndGetController<UIKRetargetFKChainsController>(Controller, FIKRetargetFKChainsOp::StaticStruct());
	UIKRetargetAlignPoleVectorController* AlignPoleVector = AddOpAndGetController<UIKRetargetAlignPoleVectorController>(Controller, FIKRetargetAlignPoleVectorOp::StaticStruct());
	UIKRetargetRunIKRigController* RunIKRig = AddOpAndGetController<UIKRetargetRunIKRigController>(Controller, FIKRetargetRunIKRigOp::StaticStruct());
	UIKRetargetStretchChainController* StretchChain = AddOpAndGetController<UIKRetargetStretchChainController>(Controller, FIKRetargetStretchChainOp::StaticStruct());
	if (!TestNotNull(TEXT("FK Chains op controller"), FKChains) || !FKChains
		|| !TestNotNull(TEXT("Align Pole Vector op controller"), AlignPoleVector) || !AlignPoleVector
		|| !TestNotNull(TEXT("Run IK Rig op controller"), RunIKRig) || !RunIKRig
		|| !TestNotNull(TEXT("Stretch Chain op controller"), StretchChain) || !StretchChain)
	{
		return false;
	}

	FTestCharacter Refused;
	if (!TestTrue(TEXT("The refused character is in the refused folder"), MoveIntoRefusedFolder(Refused)))
	{
		return false;
	}
	UIKRigDefinition* RefusedRig = Refused.IKRig.Get();
	if (!TestNotNull(TEXT("Refused IK Rig"), RefusedRig) || !RefusedRig)
	{
		return false;
	}

	// settings that change the op's IK Rig to one the filter refuses are refused whole
	{
		FScopedRefuseFolderFilter Filter;
		TestSetSettingsRefusesRig<FIKRetargetFKChainsOpSettings>(*this, TEXT("FK Chains"), *FKChains, *Retargeter, RefusedRig);
		TestSetSettingsRefusesRig<FIKRetargetAlignPoleVectorOpSettings>(*this, TEXT("Align Pole Vector"), *AlignPoleVector, *Retargeter, RefusedRig);
		TestSetSettingsRefusesRig<FIKRetargetRunIKRigOpSettings>(*this, TEXT("Run IK Rig"), *RunIKRig, *Retargeter, RefusedRig);
		TestSetSettingsRefusesRig<FIKRetargetStretchChainOpSettings>(*this, TEXT("Stretch Chain"), *StretchChain, *Retargeter, RefusedRig);
	}

	// with no filter bound, the refused IK Rig is assigned to every op
	{
		FScopedNoFilter NoFilter;
		FIKRetargetFKChainsOpSettings FKChainsSettings = FKChains->GetSettings();
		FKChainsSettings.IKRigAsset = RefusedRig;
		FKChains->SetSettings(FKChainsSettings);
		AlignPoleVector->SetIKRig(RefusedRig);
		RunIKRig->SetIKRig(RefusedRig);
		StretchChain->SetIKRig(RefusedRig);
	}

	// settings that keep that existing IK Rig are applied with the refusing filter bound
	{
		FScopedRefuseFolderFilter Filter;
		TestSetSettingsKeepsExistingRig<FIKRetargetFKChainsOpSettings>(*this, TEXT("FK Chains"), *FKChains, RefusedRig);
		TestSetSettingsKeepsExistingRig<FIKRetargetAlignPoleVectorOpSettings>(*this, TEXT("Align Pole Vector"), *AlignPoleVector, RefusedRig);
		TestSetSettingsKeepsExistingRig<FIKRetargetRunIKRigOpSettings>(*this, TEXT("Run IK Rig"), *RunIKRig, RefusedRig);
		TestSetSettingsKeepsExistingRig<FIKRetargetStretchChainOpSettings>(*this, TEXT("Stretch Chain"), *StretchChain, RefusedRig);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterSetIKRigPreviewMeshTest, "Animation.IKRig.Scripting.ReferenceFilter.SetIKRigSkipsFilteredPreviewMesh", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterSetIKRigPreviewMeshTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;
	FScopedRefuseFolderFilter Filter;

	FAlignableRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}

	// an allowed IK Rig whose preview mesh the filter refuses
	FTestCharacter RefusedMeshCharacter;
	if (!TestTrue(TEXT("The mesh is in the refused folder"), MoveMeshIntoRefusedFolder(RefusedMeshCharacter)))
	{
		return false;
	}
	UIKRigDefinition* AllowedRig = RefusedMeshCharacter.IKRig.Get();
	const USkeletalMesh* RefusedMesh = RefusedMeshCharacter.Mesh.Get();
	if (!TestNotNull(TEXT("Allowed IK Rig"), AllowedRig) || !AllowedRig || !TestNotNull(TEXT("Refused mesh"), RefusedMesh) || !RefusedMesh)
	{
		return false;
	}
	TestTrue(TEXT("The allowed IK Rig's preview mesh is the refused mesh"), AllowedRig->GetPreviewMesh() == RefusedMesh);

	// an IK Rig with an allowed preview mesh
	FTestCharacter Other;
	UIKRigDefinition* OtherRig = Other.IKRig.Get();
	if (!TestNotNull(TEXT("Other IK Rig"), OtherRig) || !OtherRig)
	{
		return false;
	}

	for (const ERetargetSourceOrTarget SourceOrTarget : { ERetargetSourceOrTarget::Source, ERetargetSourceOrTarget::Target })
	{
		// the IK Rig is assigned, its refused mesh is not copied, and a warning names the mesh and the reason
		const USkeletalMesh* MeshBefore = Controller->GetPreviewMesh(SourceOrTarget);
		TestTrue(TEXT("The retargeter starts with a preview mesh other than the refused one"), MeshBefore != nullptr && MeshBefore != RefusedMesh);
		FScopedWarningCapture Warnings;
		FString Raised = CaptureScriptErrors([&]() { Controller->SetIKRig(SourceOrTarget, AllowedRig); });
		TestRaisedNothing(*this, TEXT("Setting an IK Rig whose preview mesh is refused raises nothing"), Raised);
		TestTrue(TEXT("Setting an IK Rig whose preview mesh is refused assigns the IK Rig"), Controller->GetIKRig(SourceOrTarget) == AllowedRig);
		TestTrue(TEXT("Setting an IK Rig whose preview mesh is refused keeps the previous preview mesh"), Controller->GetPreviewMesh(SourceOrTarget) == MeshBefore);
		TestTrue(TEXT("Setting an IK Rig whose preview mesh is refused logs a warning naming the function, the mesh and the reason"),
			Warnings.HasLineWithAll({ TEXT("SetIKRig: "), RefusedMesh->GetPathName(), RefusalReason }));

		// an IK Rig whose preview mesh is allowed still copies it
		Raised = CaptureScriptErrors([&]() { Controller->SetIKRig(SourceOrTarget, OtherRig); });
		TestRaisedNothing(*this, TEXT("Setting an IK Rig whose preview mesh is allowed raises nothing"), Raised);
		TestTrue(TEXT("Setting an IK Rig whose preview mesh is allowed assigns the IK Rig"), Controller->GetIKRig(SourceOrTarget) == OtherRig);
		TestTrue(TEXT("Setting an IK Rig whose preview mesh is allowed copies the mesh"), Controller->GetPreviewMesh(SourceOrTarget) == Other.Mesh.Get());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterTextSettersTest, "Animation.IKRig.Scripting.ReferenceFilter.TextSettersRefuseFilteredAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterTextSettersTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;

	FAlignableRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}

	FTestCharacter Refused;
	if (!TestTrue(TEXT("The refused character is in the refused folder"), MoveIntoRefusedFolder(Refused)))
	{
		return false;
	}
	UIKRigDefinition* RefusedRig = Refused.IKRig.Get();
	FTestCharacter Other;
	UIKRigDefinition* OtherRig = Other.IKRig.Get();
	if (!TestNotNull(TEXT("Refused IK Rig"), RefusedRig) || !RefusedRig || !TestNotNull(TEXT("Other IK Rig"), OtherRig) || !OtherRig)
	{
		return false;
	}
	const FString RefusedRigPath = RefusedRig->GetPathName();
	const FString OtherRigPath = OtherRig->GetPathName();

	// a variable that holds an IK Rig
	const FName Variable = Controller->AddNewVariable(TEXT("RigVariable"));
	if (!TestTrue(TEXT("The variable holds an IK Rig"), Controller->SetVariableValueType(Variable, EPropertyBagPropertyType::Object, UIKRigDefinition::StaticClass())))
	{
		return false;
	}

	// a property override of the FK Chains op's IK Rig
	const int32 FKChainsIndex = Controller->AddRetargetOp(FIKRetargetFKChainsOp::StaticStruct());
	const FName OpName = Controller->GetOpName(FKChainsIndex);
	const FName OverrideSet = Controller->AddNewRetargetOverrideSet(TEXT("FilteredOverrides"));
	const FString RigPropertyPath = TEXT("IKRigAsset");
	if (!TestTrue(TEXT("The FK Chains op's IK Rig can be overridden"), Controller->GetOverridablePropertyPaths(OpName).Contains(RigPropertyPath))
		|| !TestTrue(TEXT("The FK Chains op's IK Rig is overridden"), Controller->AddPropertyOverrideToOp(OverrideSet, OpName, RigPropertyPath)))
	{
		return false;
	}

	{
		FScopedRefuseFolderFilter Filter;

		// text that names an asset the filter refuses is not written
		const FString DefaultBefore = Controller->GetVariableDefaultValue(Variable);
		int32 UndoBefore = GetUndoQueueLength();
		bool bResult = true;
		FString Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableDefaultValue(Variable, RefusedRigPath); });
		TestFalse(TEXT("Setting a variable to a refused IK Rig returns false"), bResult);
		TestTrue(TEXT("Setting a variable to a refused IK Rig raises a reference filter refusal naming the function, the asset and the reason"), IsReferenceRefusal(Raised, TEXT("SetVariableDefaultValue"), RefusedRig));
		TestTrue(TEXT("Setting a variable to a refused IK Rig keeps its value"), Controller->GetVariableDefaultValue(Variable) == DefaultBefore);
		TestEqual(TEXT("Setting a variable to a refused IK Rig adds no undo entry"), GetUndoQueueLength(), UndoBefore);

		const FString OverrideBefore = Controller->GetPropertyOverrideValue(OverrideSet, OpName, RigPropertyPath);
		UndoBefore = GetUndoQueueLength();
		bResult = true;
		Raised = CaptureScriptErrors([&]() { bResult = Controller->SetPropertyOverrideValue(OverrideSet, OpName, RigPropertyPath, RefusedRigPath); });
		TestFalse(TEXT("Overriding an IK Rig with a refused IK Rig returns false"), bResult);
		TestTrue(TEXT("Overriding an IK Rig with a refused IK Rig raises a reference filter refusal naming the function, the asset and the reason"), IsReferenceRefusal(Raised, TEXT("SetPropertyOverrideValue"), RefusedRig));
		TestTrue(TEXT("Overriding an IK Rig with a refused IK Rig keeps the override's value"), Controller->GetPropertyOverrideValue(OverrideSet, OpName, RigPropertyPath) == OverrideBefore);
		TestEqual(TEXT("Overriding an IK Rig with a refused IK Rig adds no undo entry"), GetUndoQueueLength(), UndoBefore);

		// text that names an allowed asset is written
		bResult = false;
		Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableDefaultValue(Variable, OtherRigPath); });
		TestRaisedNothing(*this, TEXT("Setting a variable to an allowed IK Rig raises nothing"), Raised);
		TestTrue(TEXT("Setting a variable to an allowed IK Rig returns true"), bResult);
		TestTrue(TEXT("Setting a variable to an allowed IK Rig sets it"), Controller->GetVariableDefaultValue(Variable).Contains(OtherRigPath));

		bResult = false;
		Raised = CaptureScriptErrors([&]() { bResult = Controller->SetPropertyOverrideValue(OverrideSet, OpName, RigPropertyPath, OtherRigPath); });
		TestRaisedNothing(*this, TEXT("Overriding an IK Rig with an allowed IK Rig raises nothing"), Raised);
		TestTrue(TEXT("Overriding an IK Rig with an allowed IK Rig returns true"), bResult);
		TestTrue(TEXT("Overriding an IK Rig with an allowed IK Rig sets it"), Controller->GetPropertyOverrideValue(OverrideSet, OpName, RigPropertyPath).Contains(OtherRigPath));
	}

	// with no filter bound, the variable takes the refused IK Rig
	{
		FScopedNoFilter NoFilter;
		if (!TestTrue(TEXT("With no filter bound, the variable takes the refused IK Rig"), Controller->SetVariableDefaultValue(Variable, RefusedRigPath)))
		{
			return false;
		}
	}

	// writing the value it already holds is not refused: only a reference that changes is checked
	{
		FScopedRefuseFolderFilter Filter;
		bool bResult = false;
		const FString Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableDefaultValue(Variable, RefusedRigPath); });
		TestRaisedNothing(*this, TEXT("Setting a variable to the refused IK Rig it already holds raises nothing"), Raised);
		TestTrue(TEXT("Setting a variable to the refused IK Rig it already holds returns true"), bResult);
	}

	return true;
}

namespace UE::IKRigEditor::Tests::ReferenceFilter
{
	// Binds the editor's asset reference filter to InMakeFilter for its lifetime, and restores the previous binding when it goes out of scope.
	struct FScopedFilterBinding
	{
		UEditorEngine::FOnMakeAssetReferenceFilter PreviousBinding;
		bool bBound = false;

		explicit FScopedFilterBinding(TFunction<TSharedPtr<IAssetReferenceFilter>(const FAssetReferenceFilterContext&)>&& InMakeFilter)
		{
			if (GEditor)
			{
				PreviousBinding = GEditor->OnMakeAssetReferenceFilter();
				GEditor->OnMakeAssetReferenceFilter().BindLambda(MoveTemp(InMakeFilter));
				bBound = true;
			}
		}

		~FScopedFilterBinding()
		{
			if (bBound && GEditor)
			{
				GEditor->OnMakeAssetReferenceFilter() = PreviousBinding;
			}
		}
	};

	// The property flags every referencing asset of the context has (None for a context with no referencing asset).
	inline EAssetReferenceFilterProperties GetContextProperties(const FAssetReferenceFilterContext& InContext)
	{
		const TArray<FAssetReferenceFilterReferencerInfo>& Referencers = InContext.GetReferencingAssets();
		if (Referencers.IsEmpty())
		{
			return EAssetReferenceFilterProperties::None;
		}
		EAssetReferenceFilterProperties Properties = EAssetReferenceFilterProperties::EditorOnly | EAssetReferenceFilterProperties::Soft;
		for (const FAssetReferenceFilterReferencerInfo& Referencer : Referencers)
		{
			Properties &= Referencer.Properties;
		}
		return Properties;
	}

	// Refuses the assets in RefusedFolder, as FRefuseFolderFilter does, unless the context the filter was made for has all the required property
	// flags (the flags the editor's pickers set for the property being edited).
	class FRefuseFolderUnlessFlagsFilter : public FRefuseFolderFilter
	{
	public:
		FRefuseFolderUnlessFlagsFilter(const EAssetReferenceFilterProperties InContextProperties, const EAssetReferenceFilterProperties InRequiredProperties)
			: ContextProperties(InContextProperties)
			, RequiredProperties(InRequiredProperties)
		{
		}

		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			return EnumHasAllFlags(ContextProperties, RequiredProperties) || FRefuseFolderFilter::PassesFilter(AssetData, OutOptionalFailureReason);
		}

	private:
		EAssetReferenceFilterProperties ContextProperties;
		EAssetReferenceFilterProperties RequiredProperties;
	};

	// True if Raised names the function, the refused asset path and the filter's reason.
	inline bool IsPathRefusal(const FString& Raised, const TCHAR* InFunctionName, const FString& InRefusedPath)
	{
		return Raised.Contains(FString(InFunctionName) + TEXT(": ")) && Raised.Contains(InRefusedPath) && Raised.Contains(RefusalReason);
	}

	// Records the packages the engine starts to load synchronously while it is in scope.
	class FScopedSyncLoadRecorder
	{
	public:
		FScopedSyncLoadRecorder()
		{
			Handle = FCoreDelegates::OnSyncLoadPackage.AddRaw(this, &FScopedSyncLoadRecorder::OnSyncLoad);
		}

		~FScopedSyncLoadRecorder()
		{
			FCoreDelegates::OnSyncLoadPackage.Remove(Handle);
		}

		bool HasLoaded(const FString& InPackageName) const
		{
			return LoadedPackages.Contains(InPackageName);
		}

	private:
		void OnSyncLoad(const FString& InPackageName)
		{
			LoadedPackages.Add(InPackageName);
		}

		FDelegateHandle Handle;
		TArray<FString> LoadedPackages;
	};

	// The preview mesh the retargeter itself stores for one side (its override), read past the getters, which fall back to the IK Rig's mesh.
	inline FSoftObjectPath GetStoredPreviewMesh(const UIKRetargeter& InRetargeter, const ERetargetSourceOrTarget InSourceOrTarget)
	{
		const FName PropertyName = InSourceOrTarget == ERetargetSourceOrTarget::Source ? FName(TEXT("SourcePreviewMesh")) : FName(TEXT("TargetPreviewMesh"));
		const FSoftObjectProperty* Property = CastField<FSoftObjectProperty>(UIKRetargeter::StaticClass()->FindPropertyByName(PropertyName));
		return Property ? Property->GetPropertyValue_InContainer(&InRetargeter).ToSoftObjectPath() : FSoftObjectPath();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterUnchangedReferencesTest, "Animation.IKRig.Scripting.ReferenceFilter.UnchangedReferencesAreNotRefused", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterUnchangedReferencesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;

	FAlignableRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}
	UIKRetargetRunIKRigController* RunIKRig = AddOpAndGetController<UIKRetargetRunIKRigController>(Controller, FIKRetargetRunIKRigOp::StaticStruct());
	if (!TestNotNull(TEXT("Run IK Rig op controller"), RunIKRig) || !RunIKRig)
	{
		return false;
	}

	FTestCharacter Refused;
	if (!TestTrue(TEXT("The refused character is in the refused folder"), MoveIntoRefusedFolder(Refused)))
	{
		return false;
	}
	UIKRigDefinition* RefusedRig = Refused.IKRig.Get();
	USkeletalMesh* RefusedMesh = Refused.Mesh.Get();
	UIKRigController* RefusedRigController = Refused.RigController;
	UEnum* RefusedEnum = MakeRefusedEnum();
	if (!TestNotNull(TEXT("Refused IK Rig"), RefusedRig) || !RefusedRig
		|| !TestNotNull(TEXT("Refused mesh"), RefusedMesh) || !RefusedMesh
		|| !TestNotNull(TEXT("Refused IK Rig's controller"), RefusedRigController) || !RefusedRigController
		|| !TestNotNull(TEXT("Refused enum"), RefusedEnum) || !RefusedEnum)
	{
		return false;
	}
	const FName Variable = Controller->AddNewVariable(TEXT("UnchangedVariable"));

	// with no filter bound, the retargeter, its ops and a variable take the refused assets
	{
		FScopedNoFilter NoFilter;
		Controller->SetIKRig(ERetargetSourceOrTarget::Source, RefusedRig);
		Controller->SetPreviewMesh(ERetargetSourceOrTarget::Target, RefusedMesh);
		Controller->AssignIKRigToAllOps(ERetargetSourceOrTarget::Target, RefusedRig);
		RunIKRig->SetIKRig(RefusedRig);
		if (!TestTrue(TEXT("With no filter bound, the variable type takes the refused enum"), Controller->SetVariableValueType(Variable, EPropertyBagPropertyType::Enum, RefusedEnum)))
		{
			return false;
		}
	}
	TestTrue(TEXT("The retargeter starts with the refused source IK Rig"), Controller->GetIKRig(ERetargetSourceOrTarget::Source) == RefusedRig);
	TestTrue(TEXT("The retargeter starts with the refused source preview mesh"), Controller->GetPreviewMesh(ERetargetSourceOrTarget::Source) == RefusedMesh);
	TestTrue(TEXT("The retargeter starts with the refused target preview mesh"), Controller->GetPreviewMesh(ERetargetSourceOrTarget::Target) == RefusedMesh);
	TestTrue(TEXT("The ops start with the refused target IK Rig"), Controller->GetAllTargetIKRigs().Contains(RefusedRig));
	TestTrue(TEXT("The Run IK Rig op starts with the refused IK Rig"), RunIKRig->GetSettings().IKRigAsset == RefusedRig);
	TestTrue(TEXT("The refused IK Rig starts with the refused mesh"), RefusedRigController->GetSkeletalMesh() == RefusedMesh);

	// with the refusing filter bound, every setter given the asset it already holds is not refused and keeps it
	FScopedRefuseFolderFilter Filter;

	FString Raised = CaptureScriptErrors([&]() { Controller->SetIKRig(ERetargetSourceOrTarget::Source, RefusedRig); });
	TestRaisedNothing(*this, TEXT("SetIKRig with the IK Rig the retargeter already has raises nothing"), Raised);
	TestTrue(TEXT("SetIKRig with the IK Rig the retargeter already has keeps it"), Controller->GetIKRig(ERetargetSourceOrTarget::Source) == RefusedRig);
	TestTrue(TEXT("SetIKRig with the IK Rig the retargeter already has keeps the preview mesh"), Controller->GetPreviewMesh(ERetargetSourceOrTarget::Source) == RefusedMesh);

	Raised = CaptureScriptErrors([&]() { Controller->SetPreviewMesh(ERetargetSourceOrTarget::Target, RefusedMesh); });
	TestRaisedNothing(*this, TEXT("SetPreviewMesh with the preview mesh the retargeter already stores raises nothing"), Raised);
	TestTrue(TEXT("SetPreviewMesh with the preview mesh the retargeter already stores keeps it"), Controller->GetPreviewMesh(ERetargetSourceOrTarget::Target) == RefusedMesh);

	Raised = CaptureScriptErrors([&]() { Controller->AssignIKRigToAllOps(ERetargetSourceOrTarget::Target, RefusedRig); });
	TestRaisedNothing(*this, TEXT("AssignIKRigToAllOps with the IK Rig every op already has raises nothing"), Raised);
	TestTrue(TEXT("AssignIKRigToAllOps with the IK Rig every op already has keeps it"), Controller->GetAllTargetIKRigs().Contains(RefusedRig));

	Raised = CaptureScriptErrors([&]() { RunIKRig->SetIKRig(RefusedRig); });
	TestRaisedNothing(*this, TEXT("Run IK Rig SetIKRig with the IK Rig the op already has raises nothing"), Raised);
	TestTrue(TEXT("Run IK Rig SetIKRig with the IK Rig the op already has keeps it"), RunIKRig->GetSettings().IKRigAsset == RefusedRig);

	bool bResult = false;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableValueType(Variable, EPropertyBagPropertyType::Enum, RefusedEnum); });
	TestRaisedNothing(*this, TEXT("SetVariableValueType with the type object the variable already has raises nothing"), Raised);
	TestTrue(TEXT("SetVariableValueType with the type object the variable already has returns true"), bResult);
	TestTrue(TEXT("SetVariableValueType with the type object the variable already has keeps it"), Controller->GetVariableValueTypeObject(Variable) == RefusedEnum);

	bResult = false;
	Raised = CaptureScriptErrors([&]() { bResult = RefusedRigController->SetSkeletalMesh(RefusedMesh); });
	TestRaisedNothing(*this, TEXT("SetSkeletalMesh with the mesh the IK Rig already has raises nothing"), Raised);
	TestTrue(TEXT("SetSkeletalMesh with the mesh the IK Rig already has returns true"), bResult);
	TestTrue(TEXT("SetSkeletalMesh with the mesh the IK Rig already has keeps it"), RefusedRigController->GetSkeletalMesh() == RefusedMesh);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterRefreshHierarchyTest, "Animation.IKRig.Scripting.ReferenceFilter.RigRefreshHierarchyWithRefusedMeshStillRebuilds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterRefreshHierarchyTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;

	// an IK Rig whose own preview mesh the filter refuses
	FTestCharacter Character;
	if (!TestTrue(TEXT("The mesh is in the refused folder"), MoveMeshIntoRefusedFolder(Character)))
	{
		return false;
	}
	UIKRigController* RigController = Character.RigController;
	USkeletalMesh* Mesh = Character.Mesh.Get();
	const UIKRigDefinition* Rig = Character.IKRig.Get();
	if (!TestNotNull(TEXT("IK Rig controller"), RigController) || !RigController || !TestNotNull(TEXT("Mesh"), Mesh) || !Mesh || !TestNotNull(TEXT("IK Rig"), Rig) || !Rig)
	{
		return false;
	}

	// the mesh gains a bone after the IK Rig read its hierarchy, so a refresh has something to pick up
	{
		FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Character.Skeleton.Get());
		Modifier.Add(FMeshBoneInfo(TEXT("Toe"), TEXT("Toe"), 5), FTransform(FVector(10.0, 0.0, 0.0)));
	}
	TestEqual(TEXT("The IK Rig's hierarchy does not have the new bone yet"), Rig->GetSkeleton().GetBoneIndexFromName(TEXT("Toe")), static_cast<int32>(INDEX_NONE));

	// the Refresh Hierarchy command of the IK Rig editor's hierarchy view (SIKRigHierarchy::HandleRefreshHierarchy) sets the IK Rig's own mesh again
	FScopedRefuseFolderFilter Filter;
	bool bResult = false;
	const FString Raised = CaptureScriptErrors([&]() { bResult = RigController->SetSkeletalMesh(RigController->GetSkeletalMesh()); });
	TestRaisedNothing(*this, TEXT("Setting the IK Rig's own refused mesh again raises nothing"), Raised);
	TestTrue(TEXT("Setting the IK Rig's own refused mesh again returns true"), bResult);
	TestTrue(TEXT("Setting the IK Rig's own refused mesh again keeps it"), RigController->GetSkeletalMesh() == Mesh);
	TestTrue(TEXT("Setting the IK Rig's own refused mesh again rebuilds the hierarchy from the mesh"), Rig->GetSkeleton().GetBoneIndexFromName(TEXT("Toe")) != INDEX_NONE);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterOpSetSettingsNestedTest, "Animation.IKRig.Scripting.ReferenceFilter.OpSetSettingsRefusesNestedReference", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterOpSetSettingsNestedTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;

	FAlignableRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}
	UIKRetargetFKChainsController* FKChains = AddOpAndGetController<UIKRetargetFKChainsController>(Controller, FIKRetargetFKChainsOp::StaticStruct());
	if (!TestNotNull(TEXT("FK Chains op controller"), FKChains) || !FKChains)
	{
		return false;
	}

	FTestCharacter Refused;
	if (!TestTrue(TEXT("The refused character is in the refused folder"), MoveIntoRefusedFolder(Refused)))
	{
		return false;
	}
	UIKRigDefinition* RefusedRig = Refused.IKRig.Get();
	FTestCharacter Other;
	UIKRigDefinition* OtherRig = Other.IKRig.Get();
	if (!TestNotNull(TEXT("Refused IK Rig"), RefusedRig) || !RefusedRig || !TestNotNull(TEXT("Other IK Rig"), OtherRig) || !OtherRig)
	{
		return false;
	}

	{
		FScopedRefuseFolderFilter Filter;

		// the chain mapping's source IK Rig, a reference nested in a struct of the settings, changed to a refused IK Rig: the whole call is refused
		FIKRetargetFKChainsOpSettings Requested = FKChains->GetSettings();
		const UIKRigDefinition* SourceRigBefore = Requested.ChainMapping.GetIKRig(ERetargetSourceOrTarget::Source);
		const UIKRigDefinition* TargetRigBefore = Requested.ChainMapping.GetIKRig(ERetargetSourceOrTarget::Target);
		const bool bEnabledBefore = Requested.bEnabled;
		TestTrue(TEXT("The FK Chains op starts with an allowed source IK Rig in its chain mapping"), SourceRigBefore != nullptr && SourceRigBefore != RefusedRig);
		Requested.ChainMapping.ReinitializeWithIKRigs(RefusedRig, TargetRigBefore);
		Requested.bEnabled = !bEnabledBefore;
		const int32 VersionBefore = Retargeter->GetVersion();
		FString Raised = CaptureScriptErrors([&]() { FKChains->SetSettings(Requested); });
		TestTrue(TEXT("SetSettings with a refused IK Rig in the chain mapping raises a reference filter refusal naming the function, the asset and the reason"),
			IsReferenceRefusal(Raised, TEXT("SetSettings"), RefusedRig));
		TestTrue(TEXT("SetSettings with a refused IK Rig in the chain mapping keeps the chain mapping's source IK Rig"),
			FKChains->GetSettings().ChainMapping.GetIKRig(ERetargetSourceOrTarget::Source) == SourceRigBefore);
		TestTrue(TEXT("SetSettings with a refused IK Rig in the chain mapping applies none of the other settings"), FKChains->GetSettings().bEnabled == bEnabledBefore);
		TestTrue(TEXT("SetSettings with a refused IK Rig in the chain mapping does not touch the retargeter"), Retargeter->GetVersion() == VersionBefore);

		// an allowed IK Rig in the same place is applied
		FIKRetargetFKChainsOpSettings Allowed = FKChains->GetSettings();
		Allowed.ChainMapping.ReinitializeWithIKRigs(OtherRig, TargetRigBefore);
		Raised = CaptureScriptErrors([&]() { FKChains->SetSettings(Allowed); });
		TestRaisedNothing(*this, TEXT("SetSettings with an allowed IK Rig in the chain mapping raises nothing"), Raised);
		TestTrue(TEXT("SetSettings with an allowed IK Rig in the chain mapping applies it"), FKChains->GetSettings().ChainMapping.GetIKRig(ERetargetSourceOrTarget::Source) == OtherRig);
	}

	// with no filter bound, the chain mapping takes the refused IK Rig
	{
		FScopedNoFilter NoFilter;
		FIKRetargetFKChainsOpSettings Requested = FKChains->GetSettings();
		Requested.ChainMapping.ReinitializeWithIKRigs(RefusedRig, Requested.ChainMapping.GetIKRig(ERetargetSourceOrTarget::Target));
		FKChains->SetSettings(Requested);
	}

	// settings that keep that nested reference are applied with the refusing filter bound
	{
		FScopedRefuseFolderFilter Filter;
		FIKRetargetFKChainsOpSettings Requested = FKChains->GetSettings();
		TestTrue(TEXT("The chain mapping holds the refused IK Rig, assigned while no filter was bound"), Requested.ChainMapping.GetIKRig(ERetargetSourceOrTarget::Source) == RefusedRig);
		Requested.bEnabled = !Requested.bEnabled;
		const bool bRequestedEnabled = Requested.bEnabled;
		const FString Raised = CaptureScriptErrors([&]() { FKChains->SetSettings(Requested); });
		TestRaisedNothing(*this, TEXT("SetSettings that keeps the chain mapping's existing IK Rig raises nothing"), Raised);
		TestTrue(TEXT("SetSettings that keeps the chain mapping's existing IK Rig applies the other settings"), FKChains->GetSettings().bEnabled == bRequestedEnabled);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterTextSettersNestedTest, "Animation.IKRig.Scripting.ReferenceFilter.TextSettersRefuseNestedReference", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterTextSettersNestedTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;

	FAlignableRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}

	FTestCharacter Refused;
	if (!TestTrue(TEXT("The refused character is in the refused folder"), MoveIntoRefusedFolder(Refused)))
	{
		return false;
	}
	UIKRigDefinition* RefusedRig = Refused.IKRig.Get();
	FTestCharacter Other;
	UIKRigDefinition* OtherRig = Other.IKRig.Get();
	if (!TestNotNull(TEXT("Refused IK Rig"), RefusedRig) || !RefusedRig || !TestNotNull(TEXT("Other IK Rig"), OtherRig) || !OtherRig)
	{
		return false;
	}

	// a variable whose type is a struct that holds IK Rig references
	const FName Variable = Controller->AddNewVariable(TEXT("MappingVariable"));
	if (!TestTrue(TEXT("The variable holds a chain mapping"), Controller->SetVariableValueType(Variable, EPropertyBagPropertyType::Struct, FRetargetChainMapping::StaticStruct())))
	{
		return false;
	}
	const FString RefusedText = FString::Printf(TEXT("(SourceIKRig=\"%s\")"), *RefusedRig->GetPathName());
	const FString OtherText = FString::Printf(TEXT("(SourceIKRig=\"%s\")"), *OtherRig->GetPathName());

	{
		FScopedRefuseFolderFilter Filter;

		const FString DefaultBefore = Controller->GetVariableDefaultValue(Variable);
		const int32 UndoBefore = GetUndoQueueLength();
		bool bResult = true;
		FString Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableDefaultValue(Variable, RefusedText); });
		TestFalse(TEXT("Setting a struct variable to a value that holds a refused IK Rig returns false"), bResult);
		TestTrue(TEXT("Setting a struct variable to a value that holds a refused IK Rig raises a reference filter refusal naming the function, the asset and the reason"),
			IsReferenceRefusal(Raised, TEXT("SetVariableDefaultValue"), RefusedRig));
		TestTrue(TEXT("Setting a struct variable to a value that holds a refused IK Rig keeps its value"), Controller->GetVariableDefaultValue(Variable) == DefaultBefore);
		TestEqual(TEXT("Setting a struct variable to a value that holds a refused IK Rig adds no undo entry"), GetUndoQueueLength(), UndoBefore);

		bResult = false;
		Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableDefaultValue(Variable, OtherText); });
		TestRaisedNothing(*this, TEXT("Setting a struct variable to a value that holds an allowed IK Rig raises nothing"), Raised);
		TestTrue(TEXT("Setting a struct variable to a value that holds an allowed IK Rig returns true"), bResult);
		TestTrue(TEXT("Setting a struct variable to a value that holds an allowed IK Rig sets it"), Controller->GetVariableDefaultValue(Variable).Contains(OtherRig->GetPathName()));
	}

	// with no filter bound, the variable takes the refused IK Rig
	{
		FScopedNoFilter NoFilter;
		if (!TestTrue(TEXT("With no filter bound, the struct variable takes the refused IK Rig"), Controller->SetVariableDefaultValue(Variable, RefusedText)))
		{
			return false;
		}
	}

	// writing the value it already holds is not refused
	{
		FScopedRefuseFolderFilter Filter;
		const FString Current = Controller->GetVariableDefaultValue(Variable);
		bool bResult = false;
		const FString Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableDefaultValue(Variable, Current); });
		TestRaisedNothing(*this, TEXT("Setting a struct variable to the value with the refused IK Rig it already holds raises nothing"), Raised);
		TestTrue(TEXT("Setting a struct variable to the value with the refused IK Rig it already holds returns true"), bResult);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterUnloadableSoftPathTest, "Animation.IKRig.Scripting.ReferenceFilter.TextSettersCheckUnloadableSoftPath", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterUnloadableSoftPathTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;

	FAlignableRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}

	// a variable that holds a soft reference to an IK Rig
	const FName Variable = Controller->AddNewVariable(TEXT("SoftRigVariable"));
	if (!TestTrue(TEXT("The variable holds a soft IK Rig reference"), Controller->SetVariableValueType(Variable, EPropertyBagPropertyType::SoftObject, UIKRigDefinition::StaticClass())))
	{
		return false;
	}

	// paths to assets that exist nowhere, in the refused folder and outside it
	const FString AssetName = FString::Printf(TEXT("IK_Missing_%s"), *FGuid::NewGuid().ToString());
	const FString RefusedPackage = FString::Printf(TEXT("%s/%s"), RefusedFolder, *AssetName);
	const FString RefusedPath = FString::Printf(TEXT("%s.%s"), *RefusedPackage, *AssetName);
	const FString AllowedPackage = FString::Printf(TEXT("/IKRigScriptingTests/Allowed/%s"), *AssetName);
	const FString AllowedPath = FString::Printf(TEXT("%s.%s"), *AllowedPackage, *AssetName);

	FScopedRefuseFolderFilter Filter;
	FScopedSyncLoadRecorder Loads;

	// a path the filter refuses is refused by its path, without loading anything, although no asset is there
	const FString DefaultBefore = Controller->GetVariableDefaultValue(Variable);
	bool bResult = true;
	FString Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableDefaultValue(Variable, RefusedPath); });
	TestFalse(TEXT("Setting a soft variable to a refused path with no asset returns false"), bResult);
	TestTrue(TEXT("Setting a soft variable to a refused path with no asset raises a reference filter refusal naming the function, the path and the reason"),
		IsPathRefusal(Raised, TEXT("SetVariableDefaultValue"), RefusedPath));
	TestTrue(TEXT("Setting a soft variable to a refused path with no asset keeps its value"), Controller->GetVariableDefaultValue(Variable) == DefaultBefore);
	TestFalse(TEXT("Setting a soft variable to a refused path does not try to load it"), Loads.HasLoaded(RefusedPackage));

	// a path the filter allows is set, also without loading anything
	bResult = false;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableDefaultValue(Variable, AllowedPath); });
	TestRaisedNothing(*this, TEXT("Setting a soft variable to an allowed path with no asset raises nothing"), Raised);
	TestTrue(TEXT("Setting a soft variable to an allowed path with no asset returns true"), bResult);
	TestTrue(TEXT("Setting a soft variable to an allowed path with no asset sets it"), Controller->GetVariableDefaultValue(Variable).Contains(AllowedPath));
	TestFalse(TEXT("Setting a soft variable to an allowed path does not try to load it"), Loads.HasLoaded(AllowedPackage));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterKeepEffectivePreviewMeshTest, "Animation.IKRig.Scripting.ReferenceFilter.SetIKRigKeepsEffectivePreviewMeshWhenRefused", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterKeepEffectivePreviewMeshTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;

	FTestRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}

	// a retargeter with no IK Rig and no preview mesh
	TStrongObjectPtr<UIKRetargeter> EmptyRetargeter(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
	UIKRetargeterController* EmptyController = UIKRetargeterController::GetController(EmptyRetargeter.Get());
	if (!TestNotNull(TEXT("Empty retargeter controller"), EmptyController) || !EmptyController)
	{
		return false;
	}

	// an allowed IK Rig whose preview mesh the filter refuses
	FTestCharacter RefusedMeshCharacter;
	if (!TestTrue(TEXT("The mesh is in the refused folder"), MoveMeshIntoRefusedFolder(RefusedMeshCharacter)))
	{
		return false;
	}
	UIKRigDefinition* AllowedRig = RefusedMeshCharacter.IKRig.Get();
	const USkeletalMesh* RefusedMesh = RefusedMeshCharacter.Mesh.Get();
	if (!TestNotNull(TEXT("Allowed IK Rig"), AllowedRig) || !AllowedRig || !TestNotNull(TEXT("Refused mesh"), RefusedMesh) || !RefusedMesh)
	{
		return false;
	}

	for (const ERetargetSourceOrTarget SourceOrTarget : { ERetargetSourceOrTarget::Source, ERetargetSourceOrTarget::Target })
	{
		// the retargeter stores no preview mesh of its own, so it shows its IK Rig's
		{
			FScopedNoFilter NoFilter;
			Controller->SetPreviewMesh(SourceOrTarget, nullptr);
		}
		const USkeletalMesh* MeshBefore = Controller->GetPreviewMesh(SourceOrTarget);
		if (!TestNotNull(TEXT("The retargeter shows its IK Rig's preview mesh"), MeshBefore) || !MeshBefore)
		{
			return false;
		}
		TestTrue(TEXT("The retargeter stores no preview mesh of its own"), GetStoredPreviewMesh(*Retargeter, SourceOrTarget).IsNull());

		// the new IK Rig's refused mesh is not shown: the retargeter keeps the mesh it showed, now stored as its own
		{
			FScopedRefuseFolderFilter Filter;
			FScopedWarningCapture Warnings;
			const FString Raised = CaptureScriptErrors([&]() { Controller->SetIKRig(SourceOrTarget, AllowedRig); });
			TestRaisedNothing(*this, TEXT("Setting an IK Rig whose preview mesh is refused raises nothing"), Raised);
			TestTrue(TEXT("Setting an IK Rig whose preview mesh is refused assigns the IK Rig"), Controller->GetIKRig(SourceOrTarget) == AllowedRig);
			TestTrue(TEXT("Setting an IK Rig whose preview mesh is refused keeps showing the preview mesh shown before"), Controller->GetPreviewMesh(SourceOrTarget) == MeshBefore);
			TestTrue(TEXT("Setting an IK Rig whose preview mesh is refused stores the preview mesh shown before as the retargeter's own"),
				GetStoredPreviewMesh(*Retargeter, SourceOrTarget) == FSoftObjectPath(MeshBefore));
			TestTrue(TEXT("Setting an IK Rig whose preview mesh is refused logs a warning naming the refused mesh, the kept mesh and the reason"),
				Warnings.HasLineWithAll({ TEXT("SetIKRig: "), RefusedMesh->GetPathName(), MeshBefore->GetPathName(), RefusalReason }));
		}

		// a retargeter that showed no preview mesh stores none, and the warning says so
		{
			TestNull(TEXT("The empty retargeter shows no preview mesh"), EmptyController->GetPreviewMesh(SourceOrTarget));
			FScopedRefuseFolderFilter Filter;
			FScopedWarningCapture Warnings;
			const FString Raised = CaptureScriptErrors([&]() { EmptyController->SetIKRig(SourceOrTarget, AllowedRig); });
			TestRaisedNothing(*this, TEXT("Setting an IK Rig whose preview mesh is refused on an empty retargeter raises nothing"), Raised);
			TestTrue(TEXT("Setting an IK Rig whose preview mesh is refused on an empty retargeter assigns the IK Rig"), EmptyController->GetIKRig(SourceOrTarget) == AllowedRig);
			TestTrue(TEXT("Setting an IK Rig whose preview mesh is refused on an empty retargeter stores no preview mesh"), GetStoredPreviewMesh(*EmptyRetargeter, SourceOrTarget).IsNull());
			TestTrue(TEXT("Setting an IK Rig whose preview mesh is refused on an empty retargeter logs a warning that no preview mesh is set"),
				Warnings.HasLineWithAll({ TEXT("SetIKRig: "), RefusedMesh->GetPathName(), TEXT("no preview mesh is set"), RefusalReason }));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterPickerFlagsTest, "Animation.IKRig.Scripting.ReferenceFilter.FilterContextHasPickerPropertyFlags", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterPickerFlagsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;

	FTestRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}
	FTestCharacter Character;
	UIKRigController* RigController = Character.RigController;
	if (!TestNotNull(TEXT("IK Rig controller"), RigController) || !RigController)
	{
		return false;
	}

	FTestCharacter Refused;
	if (!TestTrue(TEXT("The refused character is in the refused folder"), MoveIntoRefusedFolder(Refused)))
	{
		return false;
	}
	UIKRigDefinition* RefusedRig = Refused.IKRig.Get();
	USkeletalMesh* RefusedMesh = Refused.Mesh.Get();
	USkeletalMesh* AllowedMesh = Character.Mesh.Get();
	if (!TestNotNull(TEXT("Refused IK Rig"), RefusedRig) || !RefusedRig || !TestNotNull(TEXT("Refused mesh"), RefusedMesh) || !RefusedMesh
		|| !TestNotNull(TEXT("Allowed mesh"), AllowedMesh) || !AllowedMesh)
	{
		return false;
	}

	// filters that let a refused-folder asset through only for a property with the flag the pickers set: a soft reference, an editor-only one
	for (const EAssetReferenceFilterProperties Required : { EAssetReferenceFilterProperties::Soft, EAssetReferenceFilterProperties::EditorOnly })
	{
		const bool bRequiresSoft = Required == EAssetReferenceFilterProperties::Soft;
		FScopedFilterBinding Binding([Required](const FAssetReferenceFilterContext& Context) -> TSharedPtr<IAssetReferenceFilter>
		{
			return MakeShared<FRefuseFolderUnlessFlagsFilter>(GetContextProperties(Context), Required);
		});

		// the retargeter's preview meshes are editor-only soft references
		FString Raised = CaptureScriptErrors([&]() { Controller->SetPreviewMesh(ERetargetSourceOrTarget::Source, RefusedMesh); });
		TestRaisedNothing(*this, *FString::Printf(TEXT("SetPreviewMesh asks the filter for an editor-only soft reference (filter requires %s)"), bRequiresSoft ? TEXT("Soft") : TEXT("EditorOnly")), Raised);
		TestTrue(TEXT("SetPreviewMesh with a mesh the filter allows for an editor-only soft reference sets it"), Controller->GetPreviewMesh(ERetargetSourceOrTarget::Source) == RefusedMesh);

		// its IK Rigs are hard references that are not editor-only
		const UIKRigDefinition* RigBefore = Controller->GetIKRig(ERetargetSourceOrTarget::Target);
		Raised = CaptureScriptErrors([&]() { Controller->SetIKRig(ERetargetSourceOrTarget::Target, RefusedRig); });
		TestTrue(TEXT("SetIKRig asks the filter for a hard reference that is not editor-only, so it is refused"), IsReferenceRefusal(Raised, TEXT("SetIKRig"), RefusedRig));
		TestTrue(TEXT("SetIKRig refused for its property flags keeps the IK Rig"), Controller->GetIKRig(ERetargetSourceOrTarget::Target) == RigBefore);

		// the IK Rig's preview mesh is a soft reference that is not editor-only
		bool bResult = !bRequiresSoft;
		Raised = CaptureScriptErrors([&]() { bResult = RigController->SetSkeletalMesh(RefusedMesh); });
		if (bRequiresSoft)
		{
			TestRaisedNothing(*this, TEXT("SetSkeletalMesh asks the filter for a soft reference"), Raised);
			TestTrue(TEXT("SetSkeletalMesh with a mesh the filter allows for a soft reference returns true"), bResult);
			TestTrue(TEXT("SetSkeletalMesh with a mesh the filter allows for a soft reference sets it"), RigController->GetSkeletalMesh() == RefusedMesh);
			bResult = RigController->SetSkeletalMesh(AllowedMesh);
			TestTrue(TEXT("SetSkeletalMesh back to the allowed mesh returns true"), bResult);
		}
		else
		{
			TestTrue(TEXT("SetSkeletalMesh asks the filter for a reference that is not editor-only, so it is refused"), IsReferenceRefusal(Raised, TEXT("SetSkeletalMesh"), RefusedMesh));
			TestFalse(TEXT("SetSkeletalMesh refused for its property flags returns false"), bResult);
			TestTrue(TEXT("SetSkeletalMesh refused for its property flags keeps the mesh"), RigController->GetSkeletalMesh() == AllowedMesh);
		}

		Controller->SetPreviewMesh(ERetargetSourceOrTarget::Source, nullptr);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigReferenceFilterOffGameThreadTest, "Animation.IKRig.Scripting.ReferenceFilter.SettersOffGameThreadRefuseWhileFilterBound", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigReferenceFilterOffGameThreadTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::ReferenceFilter;
	ExpectReferenceRefusalWarnings(*this);

	if (!TestNotNull(TEXT("GEditor"), GEditor) || !GEditor)
	{
		return false;
	}
	FScopedTestMount Mount;
	FScopedRefuseFolderFilter Filter;

	FTestRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}

	// assets the filter allows
	FTestCharacter Other;
	UIKRigDefinition* OtherRig = Other.IKRig.Get();
	USkeletalMesh* OtherMesh = Other.Mesh.Get();
	if (!TestNotNull(TEXT("Other IK Rig"), OtherRig) || !OtherRig || !TestNotNull(TEXT("Other mesh"), OtherMesh) || !OtherMesh)
	{
		return false;
	}

	// the thread-safe setters called on another thread, while a filter is bound, cannot ask it, so they refuse and change nothing
	const UIKRigDefinition* RigBefore = Controller->GetIKRig(ERetargetSourceOrTarget::Target);
	const USkeletalMesh* MeshBefore = Controller->GetPreviewMesh(ERetargetSourceOrTarget::Target);
	{
		FScopedWarningCapture Warnings;
		Async(EAsyncExecution::Thread, [Controller, OtherRig, OtherMesh]()
		{
			Controller->SetPreviewMesh(ERetargetSourceOrTarget::Target, OtherMesh);
			Controller->SetIKRig(ERetargetSourceOrTarget::Target, OtherRig);
		}).Wait();
		TestTrue(TEXT("SetPreviewMesh off the game thread keeps the preview mesh"), Controller->GetPreviewMesh(ERetargetSourceOrTarget::Target) == MeshBefore);
		TestTrue(TEXT("SetIKRig off the game thread keeps the IK Rig"), Controller->GetIKRig(ERetargetSourceOrTarget::Target) == RigBefore);
		TestTrue(TEXT("SetPreviewMesh off the game thread logs that it must be called on the game thread"),
			Warnings.HasLineWithAll({ TEXT("SetPreviewMesh: "), OtherMesh->GetPathName(), TEXT("must be called on the game thread") }));
		TestTrue(TEXT("SetIKRig off the game thread logs that it must be called on the game thread"),
			Warnings.HasLineWithAll({ TEXT("SetIKRig: "), OtherRig->GetPathName(), TEXT("must be called on the game thread") }));
	}

	// on the game thread the same calls are allowed
	FString Raised = CaptureScriptErrors([&]() { Controller->SetPreviewMesh(ERetargetSourceOrTarget::Target, OtherMesh); });
	TestRaisedNothing(*this, TEXT("SetPreviewMesh on the game thread raises nothing"), Raised);
	TestTrue(TEXT("SetPreviewMesh on the game thread sets the preview mesh"), Controller->GetPreviewMesh(ERetargetSourceOrTarget::Target) == OtherMesh);
	Raised = CaptureScriptErrors([&]() { Controller->SetIKRig(ERetargetSourceOrTarget::Target, OtherRig); });
	TestRaisedNothing(*this, TEXT("SetIKRig on the game thread raises nothing"), Raised);
	TestTrue(TEXT("SetIKRig on the game thread sets the IK Rig"), Controller->GetIKRig(ERetargetSourceOrTarget::Target) == OtherRig);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
