// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Misc/AutomationTest.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"

#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "Retargeter/RetargetOps/FilterBoneOp.h"
#include "Retargeter/RetargetOps/FloorConstraintOp.h"
#include "Retargeter/RetargetOps/PelvisMotionOp.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "Retargeter/RetargetOps/SpeedPlantingOp.h"
#include "Retargeter/RetargetOps/StretchChainOp.h"
#include "Retargeter/RetargetOps/WeaponGoalsOp.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover the op controller functions that let a script set the Weapon Goals op's bones and remove a single
// Pin Bone pair or Filter Bone entry, and that every op controller setter marks the retargeter that owns the op as modified.
// Each one builds its retargeter in memory, so nothing is written to disk.

namespace UE::IKRigEditor::Tests
{
	// Raised errors, registered as expected so the tests also pass where log warnings are errors.
	// The patterns also apply to the text of a failed assertion, so do not quote a raised message in one (see TestRaisedNothing).
	inline void ExpectOpControllerWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] = { TEXT("GetBone: "), TEXT("SetBone: "), TEXT("RemoveBonePair: "), TEXT("RemoveBoneToFilter: "),
			TEXT("The op this controller edited is gone"), TEXT("SetSettings: "), TEXT("SetIKRig: ") };
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// A retargeter in its own in-memory package, transactional like an asset in the editor, so a test can see whether an edit dirties it.
	// Its characters are the shared test characters, with a Spine and a Leg chain on each IK Rig.
	struct FRetargeterInPackage
	{
		FTestCharacter Source;
		FTestCharacter Target;
		TStrongObjectPtr<UIKRetargeter> Retargeter;
		UIKRetargeterController* Controller = nullptr;

		FRetargeterInPackage()
		{
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/IKRigOpControllerTest_%s"), *FGuid::NewGuid().ToString()));
			Retargeter.Reset(NewObject<UIKRetargeter>(Package, TEXT("RTG_Test"), RF_Public | RF_Transactional));
			Controller = UIKRetargeterController::GetController(Retargeter.Get());
			for (FTestCharacter* Character : { &Source, &Target })
			{
				Character->RigController->AddRetargetChain(TEXT("Spine"), TEXT("Spine"), TEXT("Head"), NAME_None);
				Character->RigController->AddRetargetChain(TEXT("Leg"), TEXT("Thigh"), TEXT("Foot"), NAME_None);
			}
			Controller->SetIKRig(ERetargetSourceOrTarget::Source, Source.IKRig.Get());
			Controller->SetIKRig(ERetargetSourceOrTarget::Target, Target.IKRig.Get());
		}

		UPackage* GetPackage() const { return Retargeter->GetPackage(); }

		// clears the dirty flag and returns the version, so a test can see what the next call changes
		int32 StartWatching() const
		{
			GetPackage()->SetDirtyFlag(false);
			return Retargeter->GetVersion();
		}
	};

	// Calls the op controller's SetSettings with what its GetSettings returns. Every op controller has the pair, each with its own settings type,
	// so they are called by reflection. Returns false if the controller does not have them.
	inline bool SetSettingsToTheirCurrentValue(UIKRetargetOpControllerBase* OpController)
	{
		UFunction* GetSettings = OpController->FindFunction(TEXT("GetSettings"));
		UFunction* SetSettings = OpController->FindFunction(TEXT("SetSettings"));
		FProperty* Returned = GetSettings ? GetSettings->GetReturnProperty() : nullptr;
		FProperty* Argument = nullptr;
		if (SetSettings)
		{
			// the first parameter
			TFieldIterator<FProperty> It(SetSettings);
			if (It && It->HasAnyPropertyFlags(CPF_Parm))
			{
				Argument = *It;
			}
		}
		if (!Returned || !Argument || !Returned->SameType(Argument))
		{
			return false;
		}

		TArray<uint8> GetParams, SetParams;
		GetParams.SetNumZeroed(GetSettings->ParmsSize);
		SetParams.SetNumZeroed(SetSettings->ParmsSize);
		GetSettings->InitializeStruct(GetParams.GetData());
		SetSettings->InitializeStruct(SetParams.GetData());
		OpController->ProcessEvent(GetSettings, GetParams.GetData());
		Argument->CopyCompleteValue(Argument->ContainerPtrToValuePtr<void>(SetParams.GetData()), Returned->ContainerPtrToValuePtr<void>(GetParams.GetData()));
		OpController->ProcessEvent(SetSettings, SetParams.GetData());
		GetSettings->DestroyStruct(GetParams.GetData());
		SetSettings->DestroyStruct(SetParams.GetData());
		return true;
	}

	// the controller of the op added at OpIndex, cast to the op's controller type
	template<typename ControllerType>
	ControllerType* GetOpControllerAs(UIKRetargeterController* Controller, const int32 OpIndex)
	{
		return OpIndex == INDEX_NONE ? nullptr : Cast<ControllerType>(Controller->GetOpController(OpIndex));
	}

	// the index of the first op of the given type in the stack, or INDEX_NONE
	inline int32 FindOpOfType(UIKRetargeterController* Controller, const UScriptStruct* OpType)
	{
		for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
		{
			if (Controller->GetOpTypeByName(Controller->GetOpName(OpIndex)) == OpType->GetPathName())
			{
				return OpIndex;
			}
		}
		return INDEX_NONE;
	}

	// adds one op of every IK Rig op type the add op menu offers: the top-level ones first, then the ones that need a parent, under the first op of that type
	inline void AddOneOpOfEveryType(UIKRetargeterController* Controller)
	{
		TArray<FIKRetargetOpTypeInfo> OpTypes = Controller->GetRetargetOpTypes();
		OpTypes.RemoveAll([](const FIKRetargetOpTypeInfo& Info) { return !Info.OpType.StartsWith(TEXT("/Script/IKRig.")); });
		OpTypes.StableSort([](const FIKRetargetOpTypeInfo& A, const FIKRetargetOpTypeInfo& B) { return A.ParentOpType.IsEmpty() && !B.ParentOpType.IsEmpty(); });
		for (const FIKRetargetOpTypeInfo& OpType : OpTypes)
		{
			const UScriptStruct* OpStruct = FindObject<UScriptStruct>(nullptr, *OpType.OpType);
			const UScriptStruct* ParentStruct = OpType.ParentOpType.IsEmpty() ? nullptr : FindObject<UScriptStruct>(nullptr, *OpType.ParentOpType);
			const int32 ParentIndex = ParentStruct ? FindOpOfType(Controller, ParentStruct) : INDEX_NONE;
			const FName ParentName = ParentIndex == INDEX_NONE ? NAME_None : Controller->GetOpName(ParentIndex);
			if (OpStruct)
			{
				CaptureScriptErrors([&]() { Controller->AddRetargetOp(OpStruct, ParentName); });
			}
		}
	}

	// Changes every value in a setting that a script could change: flips bools, steps numbers and enums, points an IK Rig at OtherIKRig, and
	// recurses into structs and arrays. Names, strings and other references are left alone. Returns true if anything changed.
	inline bool ChangeSettingValue(const FProperty* Property, void* Value, const UIKRigDefinition* OtherIKRig)
	{
		if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property))
		{
			BoolProperty->SetPropertyValue(Value, !BoolProperty->GetPropertyValue(Value));
			return true;
		}
		const UEnum* Enum = nullptr;
		const FNumericProperty* NumericProperty = CastField<FNumericProperty>(Property);
		if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			Enum = EnumProperty->GetEnum();
			NumericProperty = EnumProperty->GetUnderlyingProperty();
		}
		else if (NumericProperty)
		{
			Enum = NumericProperty->GetIntPropertyEnum();
		}
		if (NumericProperty && Enum)
		{
			const int32 NumValues = Enum->NumEnums() - (Enum->ContainsExistingMax() ? 1 : 0);
			if (NumValues < 2)
			{
				return false;
			}
			const int32 CurrentIndex = FMath::Max(0, Enum->GetIndexByValue(NumericProperty->GetSignedIntPropertyValue(Value)));
			NumericProperty->SetIntPropertyValue(Value, Enum->GetValueByIndex((CurrentIndex + 1) % NumValues));
			return true;
		}
		if (NumericProperty && NumericProperty->IsFloatingPoint())
		{
			NumericProperty->SetFloatingPointPropertyValue(Value, NumericProperty->GetFloatingPointPropertyValue(Value) + 0.25);
			return true;
		}
		if (NumericProperty && NumericProperty->IsInteger())
		{
			NumericProperty->SetIntPropertyValue(Value, NumericProperty->GetSignedIntPropertyValue(Value) + 1);
			return true;
		}
		if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
		{
			if (OtherIKRig && OtherIKRig->IsA(ObjectProperty->PropertyClass) && ObjectProperty->GetObjectPropertyValue(Value) != OtherIKRig)
			{
				ObjectProperty->SetObjectPropertyValue(Value, const_cast<UIKRigDefinition*>(OtherIKRig));
				return true;
			}
			return false;
		}
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			bool bChanged = false;
			for (TFieldIterator<FProperty> FieldIt(StructProperty->Struct); FieldIt; ++FieldIt)
			{
				bChanged |= ChangeSettingValue(*FieldIt, FieldIt->ContainerPtrToValuePtr<void>(Value), OtherIKRig);
			}
			return bChanged;
		}
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
		{
			bool bChanged = false;
			FScriptArrayHelper Entries(ArrayProperty, Value);
			for (int32 EntryIndex = 0; EntryIndex < Entries.Num(); ++EntryIndex)
			{
				bChanged |= ChangeSettingValue(ArrayProperty->Inner, Entries.GetRawPtr(EntryIndex), OtherIKRig);
			}
			return bChanged;
		}
		return false;
	}

	// for an array of chain settings (entries with a TargetChainName), appends an entry for a chain no IK Rig has and returns true
	inline bool AddEntryForUnknownChain(const FProperty* Property, void* Value, const FName UnknownChainName)
	{
		const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property);
		const FStructProperty* EntryProperty = ArrayProperty ? CastField<FStructProperty>(ArrayProperty->Inner) : nullptr;
		const FNameProperty* NameProperty = EntryProperty ? CastField<FNameProperty>(EntryProperty->Struct->FindPropertyByName(TEXT("TargetChainName"))) : nullptr;
		if (!NameProperty)
		{
			return false;
		}
		FScriptArrayHelper Entries(ArrayProperty, Value);
		const int32 NewIndex = Entries.AddValue();
		NameProperty->SetPropertyValue_InContainer(Entries.GetRawPtr(NewIndex), UnknownChainName);
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetWeaponGoalsBonesTest, "Animation.IKRig.Scripting.OpControllers.WeaponGoalsBonesCanBeSet", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetWeaponGoalsBonesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectOpControllerWarnings(*this);

	FTestRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	const int32 RunIKRigIndex = Controller->AddRetargetOp(FIKRetargetRunIKRigOp::StaticStruct());
	const int32 WeaponIndex = Controller->AddRetargetOp(FIKRetargetWeaponGoalOp::StaticStruct(), Controller->GetOpName(RunIKRigIndex));
	UIKRetargetWeaponGoalsOpController* Weapon = GetOpControllerAs<UIKRetargetWeaponGoalsOpController>(Controller, WeaponIndex);
	if (!TestNotNull(TEXT("Weapon Goals op controller"), Weapon))
	{
		return false;
	}

	// every bone reads back what the settings hold, starting with the defaults
	TestEqual(TEXT("Default right hand bone"), Weapon->GetBone(ERetargetWeaponBone::RightHand), FName(TEXT("hand_r")));
	TestEqual(TEXT("Default hand gun bone"), Weapon->GetBone(ERetargetWeaponBone::HandGun), FName(TEXT("ik_hand_gun")));

	FString Raised;
	for (int32 Index = 0; Index < static_cast<int32>(ERetargetWeaponBone::Count); ++Index)
	{
		const ERetargetWeaponBone WeaponBone = static_cast<ERetargetWeaponBone>(Index);
		const FName NewBone(*FString::Printf(TEXT("custom_bone_%d"), Index));
		Raised = CaptureScriptErrors([&]() { Weapon->SetBone(WeaponBone, NewBone); });
		TestRaisedNothing(*this, *FString::Printf(TEXT("SetBone takes weapon bone %d"), Index), Raised);
		TestEqual(*FString::Printf(TEXT("GetBone reads back weapon bone %d"), Index), Weapon->GetBone(WeaponBone), NewBone);
	}

	// the bones land in the op's own settings, in the field each one names
	const FIKRetargetWeaponGoalsOpSettings Settings = Weapon->GetSettings();
	TestEqual(TEXT("Left weapon bone field"), Settings.LeftWeaponBone.BoneName, FName(TEXT("custom_bone_0")));
	TestEqual(TEXT("Right hand bone field"), Settings.RightHandBone.BoneName, FName(TEXT("custom_bone_5")));
	TestEqual(TEXT("Hand gun bone field"), Settings.IKHandGun.BoneName, FName(TEXT("custom_bone_8")));

	// Count is not a bone
	FName Read = TEXT("Unchanged");
	Raised = CaptureScriptErrors([&]() { Read = Weapon->GetBone(ERetargetWeaponBone::Count); });
	TestTrue(TEXT("GetBone raises for Count"), Raised.Contains(TEXT("GetBone: Not a weapon bone")));
	TestEqual(TEXT("GetBone returns None for Count"), Read, FName(NAME_None));
	Raised = CaptureScriptErrors([&]() { Weapon->SetBone(ERetargetWeaponBone::Count, TEXT("anything")); });
	TestTrue(TEXT("SetBone raises for Count"), Raised.Contains(TEXT("SetBone: Not a weapon bone")));
	TestEqual(TEXT("SetBone for Count changes no bone"), Weapon->GetSettings().IKHandGun.BoneName, FName(TEXT("custom_bone_8")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetPinBoneRemoveTest, "Animation.IKRig.Scripting.OpControllers.PinBonePairCanBeRemoved", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetPinBoneRemoveTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectOpControllerWarnings(*this);

	FTestRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	UIKRetargetPinBoneController* PinBone = GetOpControllerAs<UIKRetargetPinBoneController>(Controller, Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct()));
	if (!TestNotNull(TEXT("Pin Bone op controller"), PinBone))
	{
		return false;
	}

	PinBone->SetBonePair(TEXT("hand_r"), TEXT("ik_hand_r"));
	PinBone->SetBonePair(TEXT("hand_l"), TEXT("ik_hand_l"));
	PinBone->SetBonePair(TEXT("root"), TEXT("ik_foot_root"));

	// removing one pair keeps the others and their order
	FString Raised = CaptureScriptErrors([&]() { PinBone->RemoveBonePair(TEXT("ik_hand_l")); });
	TestRaisedNothing(*this, TEXT("RemoveBonePair takes a bone that a pair copies to"), Raised);
	const TArray<FPinBoneData>& Pairs = PinBone->GetSettings().BonesToPin;
	if (TestEqual(TEXT("Two pairs are left"), Pairs.Num(), 2))
	{
		TestEqual(TEXT("First pair kept"), Pairs[0].BoneToCopyTo.BoneName, FName(TEXT("ik_hand_r")));
		TestEqual(TEXT("Third pair kept, now second"), Pairs[1].BoneToCopyTo.BoneName, FName(TEXT("ik_foot_root")));
	}
	TestFalse(TEXT("The removed pair is gone from GetAllBonePairs"), PinBone->GetAllBonePairs().Contains(TEXT("ik_hand_l")));

	// a bone that only appears as a source is not a pair's key, so nothing is removed
	Raised = CaptureScriptErrors([&]() { PinBone->RemoveBonePair(TEXT("hand_r")); });
	TestTrue(TEXT("RemoveBonePair raises for a bone no pair copies to"), Raised.Contains(TEXT("RemoveBonePair: No bone pair copies to bone")));
	TestEqual(TEXT("Nothing removed for an unknown bone"), PinBone->GetSettings().BonesToPin.Num(), 2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetFilterBoneRemoveTest, "Animation.IKRig.Scripting.OpControllers.FilterBoneCanBeRemoved", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetFilterBoneRemoveTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectOpControllerWarnings(*this);

	FTestRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	UIKRetargetFilterBoneController* FilterBone = GetOpControllerAs<UIKRetargetFilterBoneController>(Controller, Controller->AddRetargetOp(FIKRetargetFilterBoneOp::StaticStruct()));
	if (!TestNotNull(TEXT("Filter Bone op controller"), FilterBone))
	{
		return false;
	}

	FilterBone->AddBoneToFilter(TEXT("spine_01"));
	FilterBone->AddBoneToFilter(TEXT("spine_02"));
	FilterBone->AddBoneToFilter(TEXT("head"));

	FString Raised = CaptureScriptErrors([&]() { FilterBone->RemoveBoneToFilter(TEXT("spine_02")); });
	TestRaisedNothing(*this, TEXT("RemoveBoneToFilter takes a filtered bone"), Raised);
	TestEqual(TEXT("The other bones are kept in order"), FilterBone->GetAllBonesToFilter(), TArray<FName>{ TEXT("spine_01"), TEXT("head") });

	Raised = CaptureScriptErrors([&]() { FilterBone->RemoveBoneToFilter(TEXT("spine_02")); });
	TestTrue(TEXT("RemoveBoneToFilter raises for a bone that is not filtered"), Raised.Contains(TEXT("RemoveBoneToFilter: Bone is not being filtered")));
	TestEqual(TEXT("Nothing removed for a bone that is not filtered"), FilterBone->GetAllBonesToFilter().Num(), 2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetOpSettersModifyTheRetargeterTest, "Animation.IKRig.Scripting.OpControllers.SettersMarkTheRetargeterModified", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetOpSettersModifyTheRetargeterTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectOpControllerWarnings(*this);

	FRetargeterInPackage Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	AddOneOpOfEveryType(Controller);
	TestTrue(TEXT("The stack has an op of most IK Rig op types"), Controller->GetNumRetargetOps() >= 15);

	// every op controller handed out by the retargeter controller knows its retargeter, and SetSettings marks it as modified and changes its version
	int32 NumCalled = 0;
	for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
	{
		UIKRetargetOpControllerBase* OpController = Controller->GetOpController(OpIndex);
		const FString OpName = Controller->GetOpName(OpIndex).ToString();
		if (!TestNotNull(*FString::Printf(TEXT("The %s op has a controller"), *OpName), OpController))
		{
			continue;
		}
		TestTrue(*FString::Printf(TEXT("The %s controller knows its retargeter"), *OpName), OpController->OwningRetargeter.Get() == Fixture.Retargeter.Get());

		const int32 VersionBefore = Fixture.StartWatching();
		bool bHasSetSettings = false;
		const FString RaisedByUnchanged = CaptureScriptErrors([&]() { bHasSetSettings = SetSettingsToTheirCurrentValue(OpController); });
		if (TestTrue(*FString::Printf(TEXT("The %s controller has GetSettings and SetSettings"), *OpName), bHasSetSettings))
		{
			++NumCalled;
			TestRaisedNothing(*this, *FString::Printf(TEXT("SetSettings on %s with its own settings raises nothing"), *OpName), RaisedByUnchanged);
			TestTrue(*FString::Printf(TEXT("SetSettings on %s marks the retargeter as modified"), *OpName), Fixture.GetPackage()->IsDirty());
			TestNotEqual(*FString::Printf(TEXT("SetSettings on %s changes the retargeter's version"), *OpName), Fixture.Retargeter->GetVersion(), VersionBefore);
		}
	}
	TestEqual(TEXT("SetSettings was called on every op"), NumCalled, Controller->GetNumRetargetOps());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetOpEditsModifyTheRetargeterTest, "Animation.IKRig.Scripting.OpControllers.EditsMarkTheRetargeterModifiedAndRefusalsDoNot", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetOpEditsModifyTheRetargeterTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectOpControllerWarnings(*this);

	FRetargeterInPackage Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	const int32 RunIKRigIndex = Controller->AddRetargetOp(FIKRetargetRunIKRigOp::StaticStruct());
	const int32 WeaponIndex = Controller->AddRetargetOp(FIKRetargetWeaponGoalOp::StaticStruct(), Controller->GetOpName(RunIKRigIndex));
	UIKRetargetWeaponGoalsOpController* Weapon = GetOpControllerAs<UIKRetargetWeaponGoalsOpController>(Controller, WeaponIndex);
	UIKRetargetPinBoneController* PinBone = GetOpControllerAs<UIKRetargetPinBoneController>(Controller, Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct()));
	UIKRetargetFilterBoneController* FilterBone = GetOpControllerAs<UIKRetargetFilterBoneController>(Controller, Controller->AddRetargetOp(FIKRetargetFilterBoneOp::StaticStruct()));
	if (!TestNotNull(TEXT("Weapon Goals op controller"), Weapon) || !TestNotNull(TEXT("Pin Bone op controller"), PinBone) || !TestNotNull(TEXT("Filter Bone op controller"), FilterBone))
	{
		return false;
	}

	// each kind of edit marks the retargeter as modified and changes its version
	const auto ExpectModified = [this, &Fixture](const TCHAR* What, TFunction<void()>&& Edit)
	{
		const int32 VersionBefore = Fixture.StartWatching();
		const FString Raised = CaptureScriptErrors(MoveTemp(Edit));
		TestRaisedNothing(*this, *FString::Printf(TEXT("%s raises nothing"), What), Raised);
		TestTrue(*FString::Printf(TEXT("%s marks the retargeter as modified"), What), Fixture.GetPackage()->IsDirty());
		TestNotEqual(*FString::Printf(TEXT("%s changes the retargeter's version"), What), Fixture.Retargeter->GetVersion(), VersionBefore);
	};
	ExpectModified(TEXT("Setting a weapon bone"), [&]() { Weapon->SetBone(ERetargetWeaponBone::HandGun, TEXT("custom_gun")); });
	ExpectModified(TEXT("Setting a bone pair"), [&]() { PinBone->SetBonePair(TEXT("Head"), TEXT("Spine")); });
	ExpectModified(TEXT("Removing a bone pair"), [&]() { PinBone->RemoveBonePair(TEXT("Spine")); });
	ExpectModified(TEXT("Adding a bone to filter"), [&]() { FilterBone->AddBoneToFilter(TEXT("Spine")); });
	ExpectModified(TEXT("Removing a filtered bone"), [&]() { FilterBone->RemoveBoneToFilter(TEXT("Spine")); });
	ExpectModified(TEXT("Clearing the filtered bones"), [&]() { FilterBone->ClearBonesToFilter(); });

	// a call that changes nothing leaves the retargeter alone
	const auto ExpectUntouched = [this, &Fixture](const TCHAR* What, TFunction<void()>&& Edit)
	{
		const int32 VersionBefore = Fixture.StartWatching();
		CaptureScriptErrors(MoveTemp(Edit));
		TestFalse(*FString::Printf(TEXT("%s does not mark the retargeter as modified"), What), Fixture.GetPackage()->IsDirty());
		TestEqual(*FString::Printf(TEXT("%s leaves the retargeter's version alone"), What), Fixture.Retargeter->GetVersion(), VersionBefore);
	};
	FilterBone->AddBoneToFilter(TEXT("Head"));
	ExpectUntouched(TEXT("Adding a bone that is already filtered"), [&]() { FilterBone->AddBoneToFilter(TEXT("Head")); });
	ExpectUntouched(TEXT("Removing a bone that is not filtered"), [&]() { FilterBone->RemoveBoneToFilter(TEXT("NoSuchBone")); });
	ExpectUntouched(TEXT("Removing a bone pair that does not exist"), [&]() { PinBone->RemoveBonePair(TEXT("NoSuchBone")); });
	ExpectUntouched(TEXT("Setting the Count weapon bone"), [&]() { Weapon->SetBone(ERetargetWeaponBone::Count, TEXT("anything")); });
	ExpectUntouched(TEXT("Reading settings"), [&]() { Weapon->GetBone(ERetargetWeaponBone::HandGun); PinBone->GetAllBonePairs(); FilterBone->GetAllBonesToFilter(); });

	// a list with two pairs for the same target bone (the editor allows it): removing that bone removes one pair, not both
	{
		FIKRetargetPinBoneOp* PinBoneOp = nullptr;
		for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps() && !PinBoneOp; ++OpIndex)
		{
			FIKRetargetOpBase* Op = Controller->GetRetargetOpByIndex(OpIndex);
			PinBoneOp = Op && Op->GetType() == FIKRetargetPinBoneOp::StaticStruct() ? static_cast<FIKRetargetPinBoneOp*>(Op) : nullptr;
		}
		if (TestNotNull(TEXT("The Pin Bone op"), PinBoneOp) && PinBoneOp)
		{
			for (const TCHAR* Source : { TEXT("Head"), TEXT("Spine") })
			{
				FPinBoneData Pair;
				Pair.BoneToCopyFrom.BoneName = Source;
				Pair.BoneToCopyTo.BoneName = TEXT("Foot");
				PinBoneOp->Settings.BonesToPin.Add(Pair);
			}
			const int32 NumBefore = PinBoneOp->Settings.BonesToPin.Num();
			const FString Raised = CaptureScriptErrors([&]() { PinBone->RemoveBonePair(TEXT("Foot")); });
			TestRaisedNothing(*this, TEXT("Removing a duplicated target raises nothing"), Raised);
			TestEqual(TEXT("Removing a duplicated target removes one pair"), PinBoneOp->Settings.BonesToPin.Num(), NumBefore - 1);
			TestTrue(TEXT("The other pair for that target is kept"), PinBoneOp->Settings.BonesToPin.ContainsByPredicate([](const FPinBoneData& Pair) { return Pair.BoneToCopyTo.BoneName == TEXT("Foot"); }));
		}
	}

	// a copy of an op's settings gets its own controller when asked, and the asset's controller keeps editing the asset
	{
		const int32 WeaponOpIndex = Controller->GetIndexOfOpByName(Controller->GetOpName(WeaponIndex));
		UIKRetargetWeaponGoalsOpController* AssetWeapon = GetOpControllerAs<UIKRetargetWeaponGoalsOpController>(Controller, WeaponOpIndex);
		FIKRetargetOpSettingsBase* AssetSettings = AssetWeapon ? AssetWeapon->OpSettingsToControl : nullptr;
		{
			FInstancedStruct OpCopy = Fixture.Retargeter->GetRetargetOps()[WeaponOpIndex];
			FIKRetargetOpBase* CopiedOp = OpCopy.GetMutablePtr<FIKRetargetOpBase>();
			UIKRetargetOpControllerBase* CopyController = CopiedOp ? CopiedOp->GetSettings()->GetController(GetTransientPackage()) : nullptr;
			TestNotNull(TEXT("A copy of the op's settings gives a controller"), CopyController);
			TestTrue(TEXT("A copy of the op's settings gets its own controller, not the asset's"), CopyController && CopyController != AssetWeapon);
			TestTrue(TEXT("Asking a copy for its controller leaves the asset's controller on the asset's settings"),
				AssetWeapon && AssetWeapon->OpSettingsToControl == AssetSettings);
		}
		// the copy is gone, and the asset's controller still works
		const FString Raised = CaptureScriptErrors([&]() { AssetWeapon->SetBone(ERetargetWeaponBone::HandGun, TEXT("after_copy")); });
		TestRaisedNothing(*this, TEXT("The asset's controller still edits after a copy of its settings is destroyed"), Raised);
		TestEqual(TEXT("The asset's controller wrote the asset's settings"), GetOpControllerAs<UIKRetargetWeaponGoalsOpController>(Controller, WeaponOpIndex)->GetBone(ERetargetWeaponBone::HandGun), FName(TEXT("after_copy")));
		AssetWeapon->SetBone(ERetargetWeaponBone::HandGun, TEXT("custom_gun")); // back to the value the undo check below expects
	}

	// removing an op destroys its settings, so a controller kept for it refuses instead of reading freed memory, and changes nothing
	const int32 FilterBoneIndex = Controller->GetIndexOfOpByName(Controller->GetOpName(Controller->GetNumRetargetOps() - 1));
	Controller->RemoveRetargetOp(FilterBoneIndex);
	{
		const int32 VersionBefore = Fixture.StartWatching();
		TArray<FName> Filtered = { TEXT("Unchanged") };
		const FString Raised = CaptureScriptErrors([&]() { Filtered = FilterBone->GetAllBonesToFilter(); FilterBone->AddBoneToFilter(TEXT("Spine")); });
		TestTrue(TEXT("A controller kept for a removed op raises"), Raised.Contains(TEXT("controller edited is gone")));
		TestTrue(TEXT("A controller kept for a removed op reads nothing"), Filtered.IsEmpty());
		TestFalse(TEXT("A controller kept for a removed op does not mark the retargeter as modified"), Fixture.GetPackage()->IsDirty());
		TestEqual(TEXT("A controller kept for a removed op leaves the retargeter's version alone"), Fixture.Retargeter->GetVersion(), VersionBefore);
	}

	// an edit made inside a caller's transaction is recorded in it, so undo puts the setting back
	if (GEditor && GEditor->Trans)
	{
		{
			FScopedTransaction Transaction(NSLOCTEXT("IKRigOpControllerTests", "SetWeaponBone", "Set Weapon Bone"));
			Weapon->SetBone(ERetargetWeaponBone::HandGun, TEXT("undo_me"));
		}
		TestEqual(TEXT("The edit is applied inside the transaction"), Weapon->GetBone(ERetargetWeaponBone::HandGun), FName(TEXT("undo_me")));
		const int32 VersionBeforeUndo = Fixture.Retargeter->GetVersion();
		GEditor->UndoTransaction();

		// the version is not restored by the undo, it moves forward, so a processor never mistakes the restored settings for ones it has seen
		TestTrue(TEXT("Undo moves the retargeter's version forward"), Fixture.Retargeter->GetVersion() > VersionBeforeUndo);

		// undo restores the op stack into new memory: the controller kept from before refuses rather than reading the old settings
		FName ReadThroughOldController = TEXT("Unchanged");
		FString Raised = CaptureScriptErrors([&]() { ReadThroughOldController = Weapon->GetBone(ERetargetWeaponBone::HandGun); });
		TestTrue(TEXT("A controller kept past an undo raises when read"), Raised.Contains(TEXT("controller edited is gone")) && Raised.Contains(TEXT("GetOpController")));
		TestEqual(TEXT("A controller kept past an undo reads nothing"), ReadThroughOldController, FName(NAME_None));
		Raised = CaptureScriptErrors([&]() { Weapon->SetBone(ERetargetWeaponBone::HandGun, TEXT("through_old_controller")); });
		TestTrue(TEXT("A controller kept past an undo raises when written"), Raised.Contains(TEXT("controller edited is gone")));

		// so get the op's controller again
		UIKRetargetWeaponGoalsOpController* WeaponAfterUndo = GetOpControllerAs<UIKRetargetWeaponGoalsOpController>(Controller, WeaponIndex);
		if (TestNotNull(TEXT("Weapon Goals op controller after undo"), WeaponAfterUndo))
		{
			TestEqual(TEXT("Undo puts the weapon bone back"), WeaponAfterUndo->GetBone(ERetargetWeaponBone::HandGun), FName(TEXT("custom_gun")));
			TestTrue(TEXT("The write through the old controller changed nothing"), WeaponAfterUndo->GetBone(ERetargetWeaponBone::HandGun) != FName(TEXT("through_old_controller")));
		}
	}
	else
	{
		AddInfo(TEXT("No editor transaction buffer, so undo is not checked."));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetOpSetSettingsRoundTripTest, "Animation.IKRig.Scripting.OpControllers.SetSettingsAppliesOrNamesEveryField", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetOpSetSettingsRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectOpControllerWarnings(*this);

	FRetargeterInPackage Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}
	AddOneOpOfEveryType(Controller);
	TestTrue(TEXT("The stack has an op of most IK Rig op types"), Controller->GetNumRetargetOps() >= 15);

	// a third IK Rig, so a setting that holds an IK Rig can be changed to something else
	FTestCharacter Other;
	Other.RigController->AddRetargetChain(TEXT("Spine"), TEXT("Spine"), TEXT("Head"), NAME_None);
	const FName UnknownChain = TEXT("NoSuchChainZZZ");

	// For every op: change every setting a script can change, plus an entry for a chain the op does not have, call SetSettings and read the
	// settings back. Each changed setting must have been applied, or be named in the script error. The base settings every op has must apply.
	int32 NumOpsChecked = 0;
	for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
	{
		UIKRetargetOpControllerBase* OpController = Controller->GetOpController(OpIndex);
		const FString OpName = Controller->GetOpName(OpIndex).ToString();
		UFunction* GetSettings = OpController ? OpController->FindFunction(TEXT("GetSettings")) : nullptr;
		UFunction* SetSettings = OpController ? OpController->FindFunction(TEXT("SetSettings")) : nullptr;
		const FStructProperty* Returned = GetSettings ? CastField<FStructProperty>(GetSettings->GetReturnProperty()) : nullptr;
		const FStructProperty* Argument = nullptr;
		if (SetSettings)
		{
			// the first parameter
			TFieldIterator<FProperty> It(SetSettings);
			if (It && It->HasAnyPropertyFlags(CPF_Parm))
			{
				Argument = CastField<FStructProperty>(*It);
			}
		}
		// the pointers are checked in the if itself, so static analysis sees them checked before they are used below
		const bool bHasSettingsFunctions = OpController && GetSettings && SetSettings && Returned && Argument && Returned->Struct == Argument->Struct;
		TestTrue(*FString::Printf(TEXT("The %s controller has GetSettings and SetSettings"), *OpName), bHasSettingsFunctions);
		if (!OpController || !GetSettings || !SetSettings || !Returned || !Argument || Returned->Struct != Argument->Struct)
		{
			continue;
		}
		const UScriptStruct* SettingsType = Argument->Struct;

		// read the settings into the SetSettings arguments, then change them
		TArray<uint8> GetParams, SetParams;
		GetParams.SetNumZeroed(GetSettings->ParmsSize);
		SetParams.SetNumZeroed(SetSettings->ParmsSize);
		GetSettings->InitializeStruct(GetParams.GetData());
		SetSettings->InitializeStruct(SetParams.GetData());
		OpController->ProcessEvent(GetSettings, GetParams.GetData());
		void* Requested = Argument->ContainerPtrToValuePtr<void>(SetParams.GetData());
		Argument->CopyCompleteValue(Requested, Returned->ContainerPtrToValuePtr<void>(GetParams.GetData()));

		TArray<const FProperty*> ChangedSettings;
		TArray<const FProperty*> ChainSettings;
		for (TFieldIterator<FProperty> FieldIt(SettingsType); FieldIt; ++FieldIt)
		{
			void* Value = FieldIt->ContainerPtrToValuePtr<void>(Requested);
			bool bChanged = ChangeSettingValue(*FieldIt, Value, Other.IKRig.Get());
			if (AddEntryForUnknownChain(*FieldIt, Value, UnknownChain))
			{
				ChainSettings.Add(*FieldIt);
				bChanged = true;
			}
			if (bChanged)
			{
				ChangedSettings.Add(*FieldIt);
			}
		}

		const FString Raised = CaptureScriptErrors([&]() { OpController->ProcessEvent(SetSettings, SetParams.GetData()); });
		OpController->ProcessEvent(GetSettings, GetParams.GetData());
		const void* Result = Returned->ContainerPtrToValuePtr<void>(GetParams.GetData());

		for (const FProperty* Setting : ChangedSettings)
		{
			const FString SettingName = Setting->GetName();
			const bool bApplied = Setting->Identical(Setting->ContainerPtrToValuePtr<void>(Requested), Setting->ContainerPtrToValuePtr<void>(Result));
			if (ChainSettings.Contains(Setting))
			{
				// most ops copy chain settings by chain name and drop an entry for a chain they do not have; an op that copies the list whole keeps it
				TestTrue(*FString::Printf(TEXT("%s: SetSettings keeps the entry for an unknown chain in %s, or names it"), *OpName, *SettingName),
					bApplied || Raised.Contains(FString::Printf(TEXT("%s entry for chain %s"), *SettingName, *UnknownChain.ToString())));

				// every entry for a chain the op has must be applied as given
				const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Setting);
				const FStructProperty* EntryProperty = ArrayProperty ? CastField<FStructProperty>(ArrayProperty->Inner) : nullptr;
				const FNameProperty* NameProperty = EntryProperty ? CastField<FNameProperty>(EntryProperty->Struct->FindPropertyByName(TEXT("TargetChainName"))) : nullptr;
				if (NameProperty)
				{
					FScriptArrayHelper RequestedEntries(ArrayProperty, Setting->ContainerPtrToValuePtr<void>(Requested));
					FScriptArrayHelper ResultEntries(ArrayProperty, Setting->ContainerPtrToValuePtr<void>(Result));
					for (int32 RequestedIndex = 0; RequestedIndex < RequestedEntries.Num(); ++RequestedIndex)
					{
						const FName ChainName = NameProperty->GetPropertyValue_InContainer(RequestedEntries.GetRawPtr(RequestedIndex));
						if (ChainName == UnknownChain)
						{
							continue;
						}
						bool bEntryApplied = false;
						for (int32 ResultIndex = 0; ResultIndex < ResultEntries.Num() && !bEntryApplied; ++ResultIndex)
						{
							bEntryApplied = EntryProperty->Identical(RequestedEntries.GetRawPtr(RequestedIndex), ResultEntries.GetRawPtr(ResultIndex), PPF_None);
						}
						TestTrue(*FString::Printf(TEXT("%s: SetSettings applied the %s entry for chain %s"), *OpName, *SettingName, *ChainName.ToString()), bEntryApplied);
					}
				}
				continue;
			}
			TestTrue(*FString::Printf(TEXT("%s: SetSettings applied %s, or named it in its script error"), *OpName, *SettingName),
				bApplied || Raised.Contains(SettingName + TEXT(" (")));
			if (Setting->GetOwnerStruct() == FIKRetargetOpSettingsBase::StaticStruct())
			{
				TestTrue(*FString::Printf(TEXT("%s: SetSettings applied the base setting %s"), *OpName, *SettingName), bApplied);
			}
		}

		GetSettings->DestroyStruct(GetParams.GetData());
		SetSettings->DestroyStruct(SetParams.GetData());
		++NumOpsChecked;
	}
	TestEqual(TEXT("Every op was checked"), NumOpsChecked, Controller->GetNumRetargetOps());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetOpSetSettingsChainLeftOutTest, "Animation.IKRig.Scripting.OpControllers.SetSettingsNamesAChainLeftOut", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargetOpSetSettingsChainLeftOutTest, "Animation.IKRig.Scripting.OpControllers.SetSettingsNamesAChainLeftOut", TEXT("[Retargeting]"))

bool FIKRetargetOpSetSettingsChainLeftOutTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectOpControllerWarnings(*this);

	FRetargeterInPackage Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}
	UIKRetargetFKChainsController* FKChains = GetOpControllerAs<UIKRetargetFKChainsController>(Controller, Controller->AddRetargetOp(FIKRetargetFKChainsOp::StaticStruct()));
	if (!TestNotNull(TEXT("FK Chains op controller"), FKChains))
	{
		return false;
	}
	FIKRetargetFKChainsOpSettings Settings = FKChains->GetSettings();
	if (!TestTrue(TEXT("The FK Chains op has a chain for each of the IK Rig's two chains"), Settings.ChainsToRetarget.Num() == 2))
	{
		return false;
	}

	// a chain left out of the request is kept, since the op's chains come from its IK Rig, so SetSettings names it and still applies the rest
	const FName LeftOutChain = Settings.ChainsToRetarget.Last().TargetChainName;
	Settings.ChainsToRetarget.Pop();
	Settings.ChainsToRetarget[0].EnableFK = !Settings.ChainsToRetarget[0].EnableFK;
	const bool bRequestedEnableFK = Settings.ChainsToRetarget[0].EnableFK;
	const FName EditedChain = Settings.ChainsToRetarget[0].TargetChainName;
	FString Raised = CaptureScriptErrors([&]() { FKChains->SetSettings(Settings); });
	TestTrue(TEXT("SetSettings names the chain left out of the request"), Raised.Contains(TEXT("SetSettings")) && Raised.Contains(LeftOutChain.ToString()) && Raised.Contains(TEXT("was left out")));
	const FIKRetargetFKChainsOpSettings After = FKChains->GetSettings();
	TestEqual(TEXT("The op keeps the chain left out of the request"), After.ChainsToRetarget.Num(), 2);
	const FRetargetFKChainSettings* Edited = After.ChainsToRetarget.FindByPredicate([EditedChain](const FRetargetFKChainSettings& Chain) { return Chain.TargetChainName == EditedChain; });
	TestTrue(TEXT("SetSettings still applies the chain that was sent"), Edited && Edited->EnableFK == bRequestedEnableFK);

	// the chains in another order are kept in the op's order, so SetSettings names the order
	FIKRetargetFKChainsOpSettings Reordered = FKChains->GetSettings();
	const TArray<FRetargetFKChainSettings> OrderBefore = Reordered.ChainsToRetarget;
	Reordered.ChainsToRetarget.Swap(0, 1);
	Raised = CaptureScriptErrors([&]() { FKChains->SetSettings(Reordered); });
	TestTrue(TEXT("SetSettings names a chain order it did not apply"), Raised.Contains(TEXT("SetSettings")) && Raised.Contains(TEXT("the chain order")));
	TestTrue(TEXT("The op keeps its chain order"), FKChains->GetSettings().ChainsToRetarget[0].TargetChainName == OrderBefore[0].TargetChainName);

	// a chain sent twice, even as identical copies, is kept once, so SetSettings names it
	FIKRetargetFKChainsOpSettings Repeated = FKChains->GetSettings();
	const FName RepeatedChain = Repeated.ChainsToRetarget[0].TargetChainName;
	const FRetargetFKChainSettings RepeatedEntry = Repeated.ChainsToRetarget[0];
	Repeated.ChainsToRetarget.Add(RepeatedEntry);
	Raised = CaptureScriptErrors([&]() { FKChains->SetSettings(Repeated); });
	TestTrue(TEXT("SetSettings names a chain the request has more than once"), Raised.Contains(TEXT("SetSettings")) && Raised.Contains(RepeatedChain.ToString()) && Raised.Contains(TEXT("more than once")));
	TestEqual(TEXT("The op keeps one entry per chain"), FKChains->GetSettings().ChainsToRetarget.Num(), 2);

	// the full list, as GetSettings returns it, names nothing
	Raised = CaptureScriptErrors([&]() { FKChains->SetSettings(FKChains->GetSettings()); });
	TestRaisedNothing(*this, TEXT("SetSettings with every chain raises nothing"), Raised);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetOpSetSettingsBonesTest, "Animation.IKRig.Scripting.OpControllers.SetSettingsNamesTheBonesItCannotChange", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetOpSetSettingsBonesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectOpControllerWarnings(*this);

	FRetargeterInPackage Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}
	UIKRetargetPinBoneController* PinBone = GetOpControllerAs<UIKRetargetPinBoneController>(Controller, Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct()));
	UIKRetargetPelvisMotionController* PelvisMotion = GetOpControllerAs<UIKRetargetPelvisMotionController>(Controller, Controller->AddRetargetOp(FIKRetargetPelvisMotionOp::StaticStruct()));
	if (!TestNotNull(TEXT("Pin Bone op controller"), PinBone) || !TestNotNull(TEXT("Pelvis Motion op controller"), PelvisMotion))
	{
		return false;
	}

	// the bones an op works on need it to reinitialize, so SetSettings leaves them to the controller's own functions, names them, and applies the rest
	FIKRetargetPinBoneOpSettings PinSettings = PinBone->GetSettings();
	const int32 NumPairsBefore = PinSettings.BonesToPin.Num();
	FPinBoneData& NewPair = PinSettings.BonesToPin.AddDefaulted_GetRef();
	NewPair.BoneToCopyFrom.BoneName = TEXT("Spine");
	NewPair.BoneToCopyTo.BoneName = TEXT("Head");
	PinSettings.bEnabled = !PinSettings.bEnabled;
	const bool bRequestedEnabled = PinSettings.bEnabled;
	FString Raised = CaptureScriptErrors([&]() { PinBone->SetSettings(PinSettings); });
	TestTrue(TEXT("Pin Bone SetSettings names the bone pairs it did not change"), Raised.Contains(TEXT("SetSettings")) && Raised.Contains(TEXT("BonesToPin")));
	TestEqual(TEXT("Pin Bone SetSettings leaves the bone pairs alone"), PinBone->GetSettings().BonesToPin.Num(), NumPairsBefore);
	TestEqual(TEXT("Pin Bone SetSettings still applies the other settings"), PinBone->GetSettings().bEnabled, bRequestedEnabled);

	FIKRetargetPelvisMotionOpSettings PelvisSettings = PelvisMotion->GetSettings();
	const FName PelvisBefore = PelvisSettings.SourcePelvisBone.BoneName;
	PelvisSettings.SourcePelvisBone.BoneName = TEXT("Spine");
	Raised = CaptureScriptErrors([&]() { PelvisMotion->SetSettings(PelvisSettings); });
	TestTrue(TEXT("Pelvis Motion SetSettings names the pelvis bone it did not change"), Raised.Contains(TEXT("SourcePelvisBone")));
	TestEqual(TEXT("Pelvis Motion SetSettings leaves the pelvis bone alone"), PelvisMotion->GetSettings().SourcePelvisBone.BoneName, PelvisBefore);

	// a struct built from scratch, rather than from GetSettings, does not change which op the settings belong to
#if WITH_EDITORONLY_DATA
	const FName PinOpName = PinBone->GetSettings().OwningOpName;
	CaptureScriptErrors([&]() { PinBone->SetSettings(FIKRetargetPinBoneOpSettings()); });
	TestEqual(TEXT("SetSettings with a struct built from scratch keeps the op's name"), PinBone->GetSettings().OwningOpName, PinOpName);
	TestNotEqual(TEXT("The Pin Bone op's settings have its name"), PinOpName, FName(NAME_None));
#endif

	// settings passed back unchanged name nothing
	Raised = CaptureScriptErrors([&]() { PinBone->SetSettings(PinBone->GetSettings()); });
	TestRaisedNothing(*this, TEXT("Pin Bone SetSettings with its own settings raises nothing"), Raised);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetOpSetIKRigTest, "Animation.IKRig.Scripting.OpControllers.StretchChainAndRunIKRigSetTheirIKRig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetOpSetIKRigTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectOpControllerWarnings(*this);

	FRetargeterInPackage Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}
	AddOneOpOfEveryType(Controller);
	UIKRetargetStretchChainController* StretchChain = GetOpControllerAs<UIKRetargetStretchChainController>(Controller, FindOpOfType(Controller, FIKRetargetStretchChainOp::StaticStruct()));
	UIKRetargetRunIKRigController* RunIKRig = GetOpControllerAs<UIKRetargetRunIKRigController>(Controller, FindOpOfType(Controller, FIKRetargetRunIKRigOp::StaticStruct()));
	if (!TestNotNull(TEXT("Stretch Chain op controller"), StretchChain) || !TestNotNull(TEXT("Run IK Rig op controller"), RunIKRig))
	{
		return false;
	}

	// another target IK Rig, with one of the target's chains, one of its own, and an IK chain (one with a goal) the Run IK Rig op's children work on
	FTestCharacter Other;
	Other.RigController->AddRetargetChain(TEXT("Spine"), TEXT("Spine"), TEXT("Head"), NAME_None);
	Other.RigController->AddRetargetChain(TEXT("Arm"), TEXT("Thigh"), TEXT("Foot"), NAME_None);
	const FName LegGoal = Other.RigController->AddNewGoal(TEXT("LegGoal"), TEXT("Foot"));
	Other.RigController->AddRetargetChain(TEXT("Leg"), TEXT("Thigh"), TEXT("Foot"), LegGoal);
	UIKRetargetSpeedPlantingController* SpeedPlanting = GetOpControllerAs<UIKRetargetSpeedPlantingController>(Controller, FindOpOfType(Controller, FIKRetargetSpeedPlantingOp::StaticStruct()));
	UIKRetargetFloorConstraintController* FloorConstraint = GetOpControllerAs<UIKRetargetFloorConstraintController>(Controller, FindOpOfType(Controller, FIKRetargetFloorConstraintOp::StaticStruct()));
	if (!TestNotNull(TEXT("Speed Planting op controller"), SpeedPlanting) || !TestNotNull(TEXT("Floor Constraint op controller"), FloorConstraint))
	{
		return false;
	}
	const auto HasLegChain = [](const auto& ChainSettings) { return ChainSettings.ContainsByPredicate([](const auto& Chain) { return Chain.TargetChainName == TEXT("Leg"); }); };
	TestFalse(TEXT("Before SetIKRig the Speed Planting op has no Leg chain (the target rig's Leg has no goal)"), HasLegChain(SpeedPlanting->GetSettings().ChainsToSpeedPlant));

	// SetIKRig assigns the rig, marks the retargeter as modified and changes its version
	int32 VersionBefore = Fixture.StartWatching();
	FString Raised = CaptureScriptErrors([&]() { StretchChain->SetIKRig(Other.IKRig.Get()); });
	TestRaisedNothing(*this, TEXT("Stretch Chain SetIKRig raises nothing"), Raised);
	TestTrue(TEXT("Stretch Chain SetIKRig sets the op's IK Rig"), StretchChain->GetSettings().IKRigAsset == Other.IKRig.Get());
	TestTrue(TEXT("Stretch Chain SetIKRig takes the new rig's chains"), StretchChain->GetSettings().ChainsToStretch.ContainsByPredicate([](const FRetargetStretchChainSettings& Chain) { return Chain.TargetChainName == TEXT("Arm"); }));
	TestTrue(TEXT("Stretch Chain SetIKRig marks the retargeter as modified"), Fixture.GetPackage()->IsDirty());
	TestNotEqual(TEXT("Stretch Chain SetIKRig changes the retargeter's version"), Fixture.Retargeter->GetVersion(), VersionBefore);

	VersionBefore = Fixture.StartWatching();
	Raised = CaptureScriptErrors([&]() { RunIKRig->SetIKRig(Other.IKRig.Get()); });
	TestRaisedNothing(*this, TEXT("Run IK Rig SetIKRig raises nothing"), Raised);
	TestTrue(TEXT("Run IK Rig SetIKRig sets the op's IK Rig"), RunIKRig->GetSettings().IKRigAsset == Other.IKRig.Get());
	TestTrue(TEXT("Run IK Rig SetIKRig marks the retargeter as modified"), Fixture.GetPackage()->IsDirty());
	TestNotEqual(TEXT("Run IK Rig SetIKRig changes the retargeter's version"), Fixture.Retargeter->GetVersion(), VersionBefore);

	// its child ops update their chains to the new rig, as with the editor's Assign IK Rig
	TestTrue(TEXT("Run IK Rig SetIKRig updates the Speed Planting child op to the new rig's IK chain"), HasLegChain(SpeedPlanting->GetSettings().ChainsToSpeedPlant));
	TestTrue(TEXT("Run IK Rig SetIKRig updates the Floor Constraint child op to the new rig's IK chain"), HasLegChain(FloorConstraint->GetSettings().ChainsToAffect));

	// SetSettings leaves the IK Rig alone and names it, while it applies the base settings the Stretch Chain op used to drop
	FIKRetargetStretchChainOpSettings StretchSettings = StretchChain->GetSettings();
	StretchSettings.IKRigAsset = Fixture.Target.IKRig.Get();
	StretchSettings.bEnabled = !StretchSettings.bEnabled;
	StretchSettings.MaxLOD = 3;
	StretchSettings.MinTier = 1;
	const bool bRequestedEnabled = StretchSettings.bEnabled;
	Raised = CaptureScriptErrors([&]() { StretchChain->SetSettings(StretchSettings); });
	TestTrue(TEXT("Stretch Chain SetSettings names the IK Rig it did not change"), Raised.Contains(TEXT("IKRigAsset")));
	TestTrue(TEXT("Stretch Chain SetSettings leaves the IK Rig as SetIKRig set it"), StretchChain->GetSettings().IKRigAsset == Other.IKRig.Get());
	TestEqual(TEXT("Stretch Chain SetSettings applies bEnabled"), StretchChain->GetSettings().bEnabled, bRequestedEnabled);
	TestEqual(TEXT("Stretch Chain SetSettings applies MaxLOD"), StretchChain->GetSettings().MaxLOD, 3);
	TestEqual(TEXT("Stretch Chain SetSettings applies MinTier"), StretchChain->GetSettings().MinTier, 1);

	// None clears the IK Rig
	Raised = CaptureScriptErrors([&]() { RunIKRig->SetIKRig(nullptr); });
	TestRaisedNothing(*this, TEXT("Run IK Rig SetIKRig with None raises nothing"), Raised);
	TestTrue(TEXT("Run IK Rig SetIKRig with None clears the op's IK Rig"), RunIKRig->GetSettings().IKRigAsset == nullptr);
	Raised = CaptureScriptErrors([&]() { StretchChain->SetIKRig(nullptr); });
	TestRaisedNothing(*this, TEXT("Stretch Chain SetIKRig with None raises nothing"), Raised);
	TestTrue(TEXT("Stretch Chain SetIKRig with None clears the op's IK Rig"), StretchChain->GetSettings().IKRigAsset == nullptr);
	StretchChain->SetIKRig(Other.IKRig.Get());

	// a controller that edits no op in a retargeter has no op to assign the rig to
	StretchChain->OwningRetargeter = nullptr;
	Raised = CaptureScriptErrors([&]() { StretchChain->SetIKRig(Fixture.Target.IKRig.Get()); });
	TestTrue(TEXT("SetIKRig on a controller with no retargeter raises"), Raised.Contains(TEXT("SetIKRig")) && Raised.Contains(TEXT("no op to assign")));
	TestTrue(TEXT("SetIKRig on a controller with no retargeter changes nothing"), StretchChain->GetSettings().IKRigAsset == Other.IKRig.Get());

	// with no retargeter, as on a retarget profile, SetSettings copies what the op takes and reports nothing, as it always did
	FIKRetargetStretchChainOpSettings NoOwnerSettings = StretchChain->GetSettings();
	NoOwnerSettings.IKRigAsset = Fixture.Target.IKRig.Get();
	NoOwnerSettings.bEnabled = !NoOwnerSettings.bEnabled;
	const bool bNoOwnerEnabled = NoOwnerSettings.bEnabled;
	Raised = CaptureScriptErrors([&]() { StretchChain->SetSettings(NoOwnerSettings); });
	TestRaisedNothing(*this, TEXT("SetSettings on a controller with no retargeter reports nothing"), Raised);
	TestEqual(TEXT("SetSettings on a controller with no retargeter still applies what the op takes"), StretchChain->GetSettings().bEnabled, bNoOwnerEnabled);
	StretchChain->OwningRetargeter = Fixture.Retargeter.Get();

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterSettersModifyTheRetargeterTest, "Animation.IKRig.Scripting.Retargeter.SetIKRigAndSetPreviewMeshMarkTheRetargeterModified", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargeterSettersModifyTheRetargeterTest, "Animation.IKRig.Scripting.Retargeter.SetIKRigAndSetPreviewMeshMarkTheRetargeterModified", TEXT("[Retargeting]"))

bool FIKRetargeterSettersModifyTheRetargeterTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectOpControllerWarnings(*this);

	FRetargeterInPackage Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}
	FTestCharacter Other;

	// SetIKRig marks the retargeter as modified, so a save that skips clean packages keeps it, and changes its version, so processors re-initialize
	int32 VersionBefore = Fixture.StartWatching();
	Controller->SetIKRig(ERetargetSourceOrTarget::Target, Other.IKRig.Get());
	TestTrue(TEXT("SetIKRig sets the IK Rig"), Controller->GetIKRig(ERetargetSourceOrTarget::Target) == Other.IKRig.Get());
	TestTrue(TEXT("SetIKRig marks the retargeter as modified"), Fixture.GetPackage()->IsDirty());
	TestNotEqual(TEXT("SetIKRig changes the retargeter's version"), Fixture.Retargeter->GetVersion(), VersionBefore);

	// SetPreviewMesh does the same
	VersionBefore = Fixture.StartWatching();
	Controller->SetPreviewMesh(ERetargetSourceOrTarget::Target, Fixture.Source.Mesh.Get());
	TestTrue(TEXT("SetPreviewMesh sets the preview mesh"), Controller->GetPreviewMesh(ERetargetSourceOrTarget::Target) == Fixture.Source.Mesh.Get());
	TestTrue(TEXT("SetPreviewMesh marks the retargeter as modified"), Fixture.GetPackage()->IsDirty());
	TestNotEqual(TEXT("SetPreviewMesh changes the retargeter's version"), Fixture.Retargeter->GetVersion(), VersionBefore);

	// both are recorded in their transactions, so undo puts the preview mesh back, then the IK Rig
	if (GEditor && GEditor->Trans)
	{
		GEditor->UndoTransaction();
		TestTrue(TEXT("Undo puts the preview mesh back"), Controller->GetPreviewMesh(ERetargetSourceOrTarget::Target) == Other.Mesh.Get());
		GEditor->UndoTransaction();
		TestTrue(TEXT("Undo puts the IK Rig back"), Controller->GetIKRig(ERetargetSourceOrTarget::Target) == Fixture.Target.IKRig.Get());
	}
	else
	{
		AddInfo(TEXT("No editor transaction buffer, so undo is not checked."));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterScriptedEditsReinitializeTest, "Animation.IKRig.Scripting.Retargeter.ScriptedEditsReinitializeTheAutoAlignHelper", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargeterScriptedEditsReinitializeTest, "Animation.IKRig.Scripting.Retargeter.ScriptedEditsReinitializeTheAutoAlignHelper", TEXT("[Retargeting]"))

bool FIKRetargeterScriptedEditsReinitializeTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectOpControllerWarnings(*this);

	// a retargeter whose chains are mapped, with no retarget editor open, so only the retargeter's own version tells processors to re-initialize
	FRetargeterInPackage Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}
	Controller->AddDefaultOps();
	const ERetargetSourceOrTarget Side = ERetargetSourceOrTarget::Target;

	// the first align initializes the auto-align helper's processor with the source IK Rig
	FString Raised = CaptureScriptErrors([&]() { Controller->AutoAlignAllBones(Side); });
	TestRaisedNothing(*this, TEXT("Aligning raises nothing while the source IK Rig is set"), Raised);

	// with the source IK Rig cleared, the next align must see it: nothing is mapped, so it refuses and leaves the pose alone
	// (the first align has already moved the version past the helper's processor, so check that clearing the rig moves it on its own)
	const int32 VersionBeforeClear = Fixture.Retargeter->GetVersion();
	Controller->SetIKRig(ERetargetSourceOrTarget::Source, nullptr);
	TestTrue(TEXT("Clearing the source IK Rig by script moves the retargeter's version forward"), Fixture.Retargeter->GetVersion() > VersionBeforeClear);
	const FQuat Offset(FVector::YAxisVector, 0.5);
	Controller->SetRotationOffsetForRetargetPoseBone(TEXT("Spine"), Offset, Side);
	Raised = CaptureScriptErrors([&]() { Controller->AutoAlignAllBones(Side); });
	TestTrue(TEXT("Aligning after the source IK Rig was cleared by script refuses"), Raised.Contains(TEXT("AutoAlignAllBones")));
	TestTrue(TEXT("Aligning after the source IK Rig was cleared by script leaves the pose alone"), Controller->GetRotationOffsetForRetargetPoseBone(TEXT("Spine"), Side).Equals(Offset));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
