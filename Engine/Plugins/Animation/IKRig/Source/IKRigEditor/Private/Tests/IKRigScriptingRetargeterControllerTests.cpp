// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/IsSorted.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/Package.h"

#include "RetargetEditor/IKRetargeterController.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetProfile.h"
#include "Retargeter/RetargetOps/CopyBasePoseOp.h"
#include "Retargeter/RetargetOps/CurveRemapOp.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "Retargeter/RetargetOps/IKChainsOp.h"
#include "Retargeter/RetargetOps/ScaleGoalsOp.h"
#include "Retargeter/RetargetOps/PelvisMotionOp.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"
#include "Retargeter/RetargetOps/RetargetCurvesOp.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "RigEditor/IKRigController.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover the IK Retargeter controller functions that let a script read and edit what the editor already could: the op types and the
// op hierarchy, chain maps, the contents of retarget poses, override sets and their property overrides, values and bindings, and variables.
// Each one builds its assets in memory, so nothing is written to disk.

namespace UE::IKRigEditor::Tests
{
	// Raised errors and the warnings logged next to them, registered as expected so the tests also pass where log warnings are errors.
	// The patterns also apply to the text of a failed assertion, so do not quote a raised message in one (see TestRaisedNothing).
	inline void ExpectRetargeterControllerWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] =
		{
			TEXT("GetOpTypeByName: "), TEXT("GetChildOpsByName: "), TEXT("GetChainMap: "), TEXT("GetRetargetPoseBoneRotationOffsets: "),
			TEXT("GetRetargetPoseRootOffset: "), TEXT("SetOverrideSetActiveByDefault: "), TEXT("GetOverrideSetActiveByDefault: "),
			TEXT("GetOverridablePropertyPaths: "), TEXT("GetOpsWithOverrides: "), TEXT("GetPropertyOverridePaths: "), TEXT("AddPropertyOverrideToOp: "),
			TEXT("RemovePropertyOverrideFromOp: "), TEXT("RemoveAllPropertyOverridesFromSet: "), TEXT("HasPropertyOverride: "),
			TEXT("GetPropertyOverrideValue: "), TEXT("SetPropertyOverrideValue: "), TEXT("BindPropertyOverrideToCurve: "),
			TEXT("BindPropertyOverrideToVariable: "), TEXT("ClearPropertyOverrideBinding: "), TEXT("GetCurveBoundToPropertyOverride: "),
			TEXT("GetVariableBoundToPropertyOverride: "), TEXT("DeleteVariable: "), TEXT("RenameVariable: "), TEXT("GetVariableValueType: "),
			TEXT("GetVariableValueTypeObject: "), TEXT("SetVariableValueType: "), TEXT("GetVariableDefaultValue: "), TEXT("SetVariableDefaultValue: "),
			TEXT("MoveRetargetOpInStack: "), TEXT("AutoMapChains: "), TEXT("SetRetargetPoseBoneRotationOffset: "), TEXT("SetRetargetPoseRootOffset: "),
		};
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// A retargeter between two test characters that both have a Spine chain and a Leg chain, with the default op stack
	// (Pelvis Motion, FK Chains, Run IK Rig, Root Motion, Curve Remap).
	struct FRetargeterWithChains : FTestRetargeter
	{
		FRetargeterWithChains()
		{
			for (FTestCharacter* Character : { &Source, &Target })
			{
				if (Character->RigController)
				{
					Character->RigController->AddRetargetChain(TEXT("Spine"), TEXT("Spine"), TEXT("Head"), NAME_None);
					Character->RigController->AddRetargetChain(TEXT("Leg"), TEXT("Thigh"), TEXT("Foot"), NAME_None);
				}
			}

			if (Controller)
			{
				Controller->AddDefaultOps();
			}
		}

		// the name of the first op of the given type in the stack, or None
		FName FindOpOfType(const UScriptStruct* OpType) const
		{
			for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
			{
				const FName OpName = Controller->GetOpName(OpIndex);
				if (Controller->GetOpTypeByName(OpName) == OpType->GetPathName())
				{
					return OpName;
				}
			}
			return NAME_None;
		}
	};

	// the names of the ops in the stack, in stack order
	inline TArray<FName> GetOpNamesInStackOrder(const UIKRetargeterController& Controller)
	{
		TArray<FName> OpNames;
		for (int32 OpIndex = 0; OpIndex < Controller.GetNumRetargetOps(); ++OpIndex)
		{
			OpNames.Add(Controller.GetOpName(OpIndex));
		}
		return OpNames;
	}

	inline const FIKRetargetOpTypeInfo* FindOpTypeInfo(const TArray<FIKRetargetOpTypeInfo>& OpTypes, const UScriptStruct* OpType)
	{
		return OpTypes.FindByPredicate([OpType](const FIKRetargetOpTypeInfo& Info) { return Info.OpType == OpType->GetPathName(); });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterControllerOpTypesTest, "Animation.IKRig.Scripting.Retargeter.OpTypesAreListed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargeterControllerOpTypesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	FTestRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	// the list says what the editor's add op menu says about each type
	const TArray<FIKRetargetOpTypeInfo> OpTypes = Controller->GetRetargetOpTypes();
	TestTrue(TEXT("The list is sorted by type"), Algo::IsSortedBy(OpTypes, [](const FIKRetargetOpTypeInfo& Info) { return Info.OpType; }));
	TestNull(TEXT("The op base struct is not listed"), FindOpTypeInfo(OpTypes, FIKRetargetOpBase::StaticStruct()));
	TestNull(TEXT("The abstract curves op is not listed"), FindOpTypeInfo(OpTypes, FIKRetargetCurvesOpBase::StaticStruct()));
	TestNull(TEXT("The deprecated IK chains op is not listed"), FindOpTypeInfo(OpTypes, FIKRetargetIKChainsOp::StaticStruct()));

	const FIKRetargetOpTypeInfo* PinBone = FindOpTypeInfo(OpTypes, FIKRetargetPinBoneOp::StaticStruct());
	const FIKRetargetOpTypeInfo* RunIKRig = FindOpTypeInfo(OpTypes, FIKRetargetRunIKRigOp::StaticStruct());
	const FIKRetargetOpTypeInfo* ScaleGoals = FindOpTypeInfo(OpTypes, FIKRetargetScaleGoalsOp::StaticStruct());
	const FIKRetargetOpTypeInfo* CurveRemap = FindOpTypeInfo(OpTypes, FIKRetargetCurveRemapOp::StaticStruct());
	if (!TestNotNull(TEXT("Pin Bone is listed"), PinBone) || !TestNotNull(TEXT("Run IK Rig is listed"), RunIKRig)
		|| !TestNotNull(TEXT("Scale Goals is listed"), ScaleGoals) || !TestNotNull(TEXT("Curve Remap is listed"), CurveRemap))
	{
		return false;
	}
	TestTrue(TEXT("Pin Bone goes at the top level"), PinBone->ParentOpType.IsEmpty());
	TestFalse(TEXT("Pin Bone is not a singleton"), PinBone->bIsSingleton);
	TestFalse(TEXT("Pin Bone has a default name"), PinBone->DefaultName.IsNone());
	TestEqual(TEXT("Scale Goals must be parented to Run IK Rig"), ScaleGoals->ParentOpType, RunIKRig->OpType);
	TestTrue(TEXT("Run IK Rig can have child ops"), RunIKRig->bCanHaveChildOps);
	TestFalse(TEXT("Pin Bone cannot have child ops"), PinBone->bCanHaveChildOps);
	TestTrue(TEXT("Curve Remap is a singleton"), CurveRemap->bIsSingleton);

	// every listed IK Rig op type can be added with the type string it is listed with: the top-level ones first, then the ones that need a parent
	TArray<const FIKRetargetOpTypeInfo*> IKRigOpTypes;
	for (const FIKRetargetOpTypeInfo& OpType : OpTypes)
	{
		// ops from other plugins may need assets this test does not have
		if (OpType.OpType.StartsWith(TEXT("/Script/IKRig.")))
		{
			IKRigOpTypes.Add(&OpType);
		}
	}
	for (const bool bWithParent : { false, true })
	{
		for (const FIKRetargetOpTypeInfo* OpType : IKRigOpTypes)
		{
			if (OpType->ParentOpType.IsEmpty() == bWithParent)
			{
				continue;
			}
			FString Raised = CaptureScriptErrors([&]() { Controller->AddRetargetOp(OpType->OpType); });
			TestRaisedNothing(*this, *FString::Printf(TEXT("AddRetargetOp takes the listed type %s"), *OpType->OpType), Raised);
			TestTrue(*FString::Printf(TEXT("The stack has an op of the listed type %s"), *OpType->OpType), Fixture.Retargeter->GetRetargetOps().ContainsByPredicate(
				[OpType](const FInstancedStruct& Op) { return Op.GetScriptStruct()->GetPathName() == OpType->OpType; }));
		}
	}

	// each op in the stack reads back its type, and its children read back as the ops parented to it
	FName RunIKRigOpName = NAME_None;
	FName PinBoneOpName = NAME_None;
	for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
	{
		const FName OpName = Controller->GetOpName(OpIndex);
		const FString OpType = Fixture.Retargeter->GetRetargetOps()[OpIndex].GetScriptStruct()->GetPathName();
		TestEqual(*FString::Printf(TEXT("%s reads back its type"), *OpName.ToString()), Controller->GetOpTypeByName(OpName), OpType);
		RunIKRigOpName = OpType == RunIKRig->OpType ? OpName : RunIKRigOpName;
		PinBoneOpName = OpType == PinBone->OpType ? OpName : PinBoneOpName;
	}

	TArray<FName> ChildOps;
	FString Raised = CaptureScriptErrors([&]() { ChildOps = Controller->GetChildOpsByName(RunIKRigOpName); });
	TestRaisedNothing(*this, TEXT("Listing the children of an op raises nothing"), Raised);
	TestTrue(TEXT("Run IK Rig has children"), ChildOps.Num() > 0);
	for (const FName& ChildOp : ChildOps)
	{
		TestEqual(*FString::Printf(TEXT("%s is parented to Run IK Rig"), *ChildOp.ToString()), Controller->GetParentOpByName(ChildOp), RunIKRigOpName);
	}
	TestTrue(TEXT("Pin Bone has no children"), Controller->GetChildOpsByName(PinBoneOpName).IsEmpty());

	// an op that does not exist raises a script error and returns nothing
	FString Type = TEXT("not empty");
	Raised = CaptureScriptErrors([&]() { Type = Controller->GetOpTypeByName(TEXT("NoSuchOp")); });
	TestTrue(TEXT("GetOpTypeByName returns nothing for an unknown op"), Type.IsEmpty());
	TestTrue(TEXT("GetOpTypeByName raises for an unknown op"), Raised.Contains(TEXT("GetOpTypeByName")) && Raised.Contains(TEXT("does not exist")));

	ChildOps = { TEXT("not empty") };
	Raised = CaptureScriptErrors([&]() { ChildOps = Controller->GetChildOpsByName(TEXT("NoSuchOp")); });
	TestTrue(TEXT("GetChildOpsByName returns nothing for an unknown op"), ChildOps.IsEmpty());
	TestTrue(TEXT("GetChildOpsByName raises for an unknown op"), Raised.Contains(TEXT("GetChildOpsByName")) && Raised.Contains(TEXT("does not exist")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterControllerChainMapTest, "Animation.IKRig.Scripting.Retargeter.ChainMapsAreListed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargeterControllerChainMapTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	FRetargeterWithChains Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	const FName FKChainsOp = Fixture.FindOpOfType(FIKRetargetFKChainsOp::StaticStruct());
	const FName PelvisOp = Fixture.FindOpOfType(FIKRetargetPelvisMotionOp::StaticStruct());
	if (!TestFalse(TEXT("The stack has an FK Chains op"), FKChainsOp.IsNone()) || !TestFalse(TEXT("The stack has a Pelvis Motion op"), PelvisOp.IsNone()))
	{
		return false;
	}

	const TArray<FName> OpsWithChainMaps = Controller->GetOpsWithChainMaps();
	TestTrue(TEXT("FK Chains has a chain map"), OpsWithChainMaps.Contains(FKChainsOp));
	TestFalse(TEXT("Pelvis Motion has no chain map"), OpsWithChainMaps.Contains(PelvisOp));

	// map the spine only: the leg is listed as unmapped
	Controller->AutoMapChains(EAutoMapChainType::Clear, true, FKChainsOp);
	Controller->SetSourceChain(TEXT("Spine"), TEXT("Spine"), FKChainsOp);

	TMap<FName, FName> ChainMap;
	FString Raised = CaptureScriptErrors([&]() { ChainMap = Controller->GetChainMap(FKChainsOp); });
	TestRaisedNothing(*this, TEXT("Reading the chain map of an op that has one raises nothing"), Raised);
	TestEqual(TEXT("The chain map has both target chains"), ChainMap.Num(), 2);
	TestEqual(TEXT("The spine is mapped to the source spine"), ChainMap.FindRef(TEXT("Spine")), FName(TEXT("Spine")));
	TestTrue(TEXT("The leg is listed"), ChainMap.Contains(TEXT("Leg")));
	TestTrue(TEXT("The leg is not mapped"), ChainMap.FindRef(TEXT("Leg")).IsNone());
	for (const TPair<FName, FName>& Pair : ChainMap)
	{
		TestEqual(*FString::Printf(TEXT("The map agrees with GetSourceChain for %s"), *Pair.Key.ToString()), Controller->GetSourceChain(Pair.Key, FKChainsOp), Pair.Value);
	}
	TArray<FName> TargetChains;
	ChainMap.GenerateKeyArray(TargetChains);
	TestTrue(TEXT("The chains are listed from root to tip"), TargetChains == TArray<FName>({ TEXT("Spine"), TEXT("Leg") }));

	// with no op named, the first op that has a chain map is read
	TestEqual(TEXT("No op name reads the first op with a chain map"), Controller->GetChainMap().Num(), Controller->GetChainMap(OpsWithChainMaps[0]).Num());

	// an op that does not exist, or has no chain map, raises a script error and returns nothing
	for (const FName BadOp : { FName(TEXT("NoSuchOp")), PelvisOp })
	{
		ChainMap = { { TEXT("Not"), TEXT("Empty") } };
		Raised = CaptureScriptErrors([&]() { ChainMap = Controller->GetChainMap(BadOp); });
		TestTrue(*FString::Printf(TEXT("GetChainMap returns nothing for %s"), *BadOp.ToString()), ChainMap.IsEmpty());
		TestTrue(*FString::Printf(TEXT("GetChainMap raises for %s"), *BadOp.ToString()), Raised.Contains(TEXT("GetChainMap")));
	}

	FTestRetargeter EmptyStack;
	Raised = CaptureScriptErrors([&]() { ChainMap = EmptyStack.Controller->GetChainMap(); });
	TestTrue(TEXT("GetChainMap returns nothing when no op has a chain map"), ChainMap.IsEmpty());
	TestTrue(TEXT("GetChainMap raises when no op has a chain map"), Raised.Contains(TEXT("GetChainMap")) && Raised.Contains(TEXT("No op")));
	TestTrue(TEXT("An empty stack has no ops with chain maps"), EmptyStack.Controller->GetOpsWithChainMaps().IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterControllerPoseContentsTest, "Animation.IKRig.Scripting.Retargeter.RetargetPoseContentsAreReadable", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargeterControllerPoseContentsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	FTestRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	// author a pose, then make a different pose current, so that the reads below cannot be reading the current pose
	const FQuat SpineOffset(FVector::XAxisVector, UE_DOUBLE_HALF_PI);
	const FVector RootOffset(0.0, 0.0, 12.5);
	const FName Pose = Controller->CreateRetargetPose(TEXT("Authored"), ERetargetSourceOrTarget::Target);
	Controller->SetCurrentRetargetPose(Pose, ERetargetSourceOrTarget::Target);
	Controller->SetRotationOffsetForRetargetPoseBone(TEXT("Spine"), SpineOffset, ERetargetSourceOrTarget::Target);
	Controller->SetRootOffsetInRetargetPose(RootOffset, ERetargetSourceOrTarget::Target);
	Controller->SetCurrentRetargetPose(UIKRetargeter::GetDefaultPoseName(), ERetargetSourceOrTarget::Target);

	TMap<FName, FQuat> Offsets;
	FString Raised = CaptureScriptErrors([&]() { Offsets = Controller->GetRetargetPoseBoneRotationOffsets(Pose, ERetargetSourceOrTarget::Target); });
	TestRaisedNothing(*this, TEXT("Reading a pose that exists raises nothing"), Raised);
	TestTrue(TEXT("The spine has an offset in the authored pose"), Offsets.Contains(TEXT("Spine")));
	TestTrue(TEXT("The spine offset reads back"), Offsets.FindRef(TEXT("Spine")).Equals(SpineOffset, UE_KINDA_SMALL_NUMBER));
	TestTrue(TEXT("The root offset reads back"), Controller->GetRetargetPoseRootOffset(Pose, ERetargetSourceOrTarget::Target).Equals(RootOffset));

	const TMap<FName, FQuat> DefaultOffsets = Controller->GetRetargetPoseBoneRotationOffsets(UIKRetargeter::GetDefaultPoseName(), ERetargetSourceOrTarget::Target);
	const FQuat* DefaultSpineOffset = DefaultOffsets.Find(TEXT("Spine"));
	TestTrue(TEXT("The default pose has no spine rotation"), !DefaultSpineOffset || DefaultSpineOffset->Equals(FQuat::Identity));
	TestTrue(TEXT("The default pose has no root offset"), Controller->GetRetargetPoseRootOffset(UIKRetargeter::GetDefaultPoseName(), ERetargetSourceOrTarget::Target).IsZero());
	TestFalse(TEXT("The source side does not have the target pose"), Controller->GetRetargetPoses(ERetargetSourceOrTarget::Source).Contains(Pose));

	// a pose that does not exist, on that side, raises a script error and returns nothing
	Offsets = { { TEXT("Not"), FQuat::Identity } };
	Raised = CaptureScriptErrors([&]() { Offsets = Controller->GetRetargetPoseBoneRotationOffsets(Pose, ERetargetSourceOrTarget::Source); });
	TestTrue(TEXT("GetRetargetPoseBoneRotationOffsets returns nothing for an unknown pose"), Offsets.IsEmpty());
	TestTrue(TEXT("GetRetargetPoseBoneRotationOffsets raises for an unknown pose"), Raised.Contains(TEXT("GetRetargetPoseBoneRotationOffsets")) && Raised.Contains(TEXT("does not exist")));

	FVector Offset = FVector::OneVector;
	Raised = CaptureScriptErrors([&]() { Offset = Controller->GetRetargetPoseRootOffset(TEXT("NoSuchPose"), ERetargetSourceOrTarget::Target); });
	TestTrue(TEXT("GetRetargetPoseRootOffset returns zero for an unknown pose"), Offset.IsZero());
	TestTrue(TEXT("GetRetargetPoseRootOffset raises for an unknown pose"), Raised.Contains(TEXT("GetRetargetPoseRootOffset")) && Raised.Contains(TEXT("does not exist")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterControllerOverrideSetsTest, "Animation.IKRig.Scripting.Retargeter.OverrideSetsAreListed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargeterControllerOverrideSetsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	FRetargeterWithChains Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	TestTrue(TEXT("A new retargeter has no override sets"), Controller->GetOverrideSetNames().IsEmpty());
	const FName Base = Controller->AddNewRetargetOverrideSet(TEXT("Base"));
	const FName Child = Controller->AddNewRetargetOverrideSet(TEXT("Child"));
	Controller->SetParentOverrideSet(Child, Base);

	const TArray<FName> SetNames = Controller->GetOverrideSetNames();
	TestEqual(TEXT("Both sets are listed"), SetNames.Num(), 2);
	TestTrue(TEXT("The base set is listed"), SetNames.Contains(Base));
	TestTrue(TEXT("The child set is listed"), SetNames.Contains(Child));

	// active by default
	TestFalse(TEXT("A new set is not active by default"), Controller->GetOverrideSetActiveByDefault(Child));
	FString Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("Setting active by default succeeds"), Controller->SetOverrideSetActiveByDefault(Child, true)); });
	TestRaisedNothing(*this, TEXT("Setting active by default on a set that exists raises nothing"), Raised);
	TestTrue(TEXT("The child set is now active by default"), Controller->GetOverrideSetActiveByDefault(Child));
	TestFalse(TEXT("The base set is not"), Controller->GetOverrideSetActiveByDefault(Base));

	// a set that does not exist raises a script error and changes nothing
	bool bResult = true;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->SetOverrideSetActiveByDefault(TEXT("NoSuchSet"), true); });
	TestFalse(TEXT("SetOverrideSetActiveByDefault returns false for an unknown set"), bResult);
	TestTrue(TEXT("SetOverrideSetActiveByDefault raises for an unknown set"), Raised.Contains(TEXT("SetOverrideSetActiveByDefault")) && Raised.Contains(TEXT("does not exist")));
	TestEqual(TEXT("No set was added"), Controller->GetOverrideSetNames().Num(), 2);

	bResult = true;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->GetOverrideSetActiveByDefault(TEXT("NoSuchSet")); });
	TestFalse(TEXT("GetOverrideSetActiveByDefault returns false for an unknown set"), bResult);
	TestTrue(TEXT("GetOverrideSetActiveByDefault raises for an unknown set"), Raised.Contains(TEXT("GetOverrideSetActiveByDefault")) && Raised.Contains(TEXT("does not exist")));

	TArray<FName> OpNames = { TEXT("not empty") };
	Raised = CaptureScriptErrors([&]() { OpNames = Controller->GetOpsWithOverrides(TEXT("NoSuchSet")); });
	TestTrue(TEXT("GetOpsWithOverrides returns nothing for an unknown set"), OpNames.IsEmpty());
	TestTrue(TEXT("GetOpsWithOverrides raises for an unknown set"), Raised.Contains(TEXT("GetOpsWithOverrides")));

	TArray<FString> Paths = { TEXT("not empty") };
	Raised = CaptureScriptErrors([&]() { Paths = Controller->GetPropertyOverridePaths(TEXT("NoSuchSet"), TEXT("AnyOp")); });
	TestTrue(TEXT("GetPropertyOverridePaths returns nothing for an unknown set"), Paths.IsEmpty());
	TestTrue(TEXT("GetPropertyOverridePaths raises for an unknown set"), Raised.Contains(TEXT("GetPropertyOverridePaths")));

	bResult = true;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->HasPropertyOverride(TEXT("NoSuchSet"), TEXT("AnyOp"), TEXT("bEnabled")); });
	TestFalse(TEXT("HasPropertyOverride returns false for an unknown set"), bResult);
	TestTrue(TEXT("HasPropertyOverride raises for an unknown set"), Raised.Contains(TEXT("HasPropertyOverride")));

	bResult = true;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->RemoveAllPropertyOverridesFromSet(TEXT("NoSuchSet")); });
	TestFalse(TEXT("RemoveAllPropertyOverridesFromSet returns false for an unknown set"), bResult);
	TestTrue(TEXT("RemoveAllPropertyOverridesFromSet raises for an unknown set"), Raised.Contains(TEXT("RemoveAllPropertyOverridesFromSet")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterControllerPropertyOverridesTest, "Animation.IKRig.Scripting.Retargeter.PropertyOverridesCanBeEdited", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargeterControllerPropertyOverridesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	FRetargeterWithChains Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	const FName PelvisOp = Fixture.FindOpOfType(FIKRetargetPelvisMotionOp::StaticStruct());
	const FName Set = Controller->AddNewRetargetOverrideSet(TEXT("Overrides"));
	const FIKRetargetPelvisMotionOpSettings* PelvisSettings = Controller->GetRetargetOpByName(PelvisOp)
		? static_cast<const FIKRetargetPelvisMotionOpSettings*>(Controller->GetRetargetOpByName(PelvisOp)->GetSettings()) : nullptr;
	if (!TestNotNull(TEXT("The stack has a Pelvis Motion op"), PelvisSettings) || !PelvisSettings)
	{
		return false;
	}

	// the paths that can be overridden are the ones the editor offers
	const TArray<FString> Overridable = Controller->GetOverridablePropertyPaths(PelvisOp);
	TestTrue(TEXT("Translation Alpha can be overridden"), Overridable.Contains(TEXT("TranslationAlpha")));
	TestTrue(TEXT("Enabled can be overridden"), Overridable.Contains(TEXT("bEnabled")));
	TestFalse(TEXT("Debug settings cannot be overridden"), Overridable.Contains(TEXT("DebugDrawSize")));

	// add an override: it takes the op's value, and the lists show it
	FString Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("The override was added"), Controller->AddPropertyOverrideToOp(Set, PelvisOp, TEXT("TranslationAlpha"))); });
	TestRaisedNothing(*this, TEXT("Adding an overridable property raises nothing"), Raised);
	TestTrue(TEXT("The set has the override"), Controller->HasPropertyOverride(Set, PelvisOp, TEXT("TranslationAlpha")));
	TestTrue(TEXT("The set lists the op"), Controller->GetOpsWithOverrides(Set) == TArray<FName>({ PelvisOp }));
	TestTrue(TEXT("The set lists the path"), Controller->GetPropertyOverridePaths(Set, PelvisOp) == TArray<FString>({ TEXT("TranslationAlpha") }));
	TestEqual(TEXT("The override starts at the op's value"), FCString::Atod(*Controller->GetPropertyOverrideValue(Set, PelvisOp, TEXT("TranslationAlpha"))), PelvisSettings->TranslationAlpha);

	// set the value from text: the override changes and the op's own setting does not
	const double OpValue = PelvisSettings->TranslationAlpha;
	Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("The value was set"), Controller->SetPropertyOverrideValue(Set, PelvisOp, TEXT("TranslationAlpha"), TEXT("0.25"))); });
	TestRaisedNothing(*this, TEXT("Setting a valid value raises nothing"), Raised);
	TestEqual(TEXT("The override reads back the new value"), FCString::Atod(*Controller->GetPropertyOverrideValue(Set, PelvisOp, TEXT("TranslationAlpha"))), 0.25);
	TestEqual(TEXT("The op's own setting is unchanged"), PelvisSettings->TranslationAlpha, OpValue);

	TestTrue(TEXT("A vector override was added"), Controller->AddPropertyOverrideToOp(Set, PelvisOp, TEXT("TranslationOffsetGlobal")));
	TestTrue(TEXT("A vector value was set"), Controller->SetPropertyOverrideValue(Set, PelvisOp, TEXT("TranslationOffsetGlobal"), TEXT("(X=1.0,Y=2.0,Z=3.0)")));
	FVector ReadBack = FVector::ZeroVector;
	ReadBack.InitFromString(Controller->GetPropertyOverrideValue(Set, PelvisOp, TEXT("TranslationOffsetGlobal")));
	TestTrue(TEXT("The vector value reads back"), ReadBack.Equals(FVector(1.0, 2.0, 3.0)));

	// text that is not a value of the property's type is refused and changes nothing
	// "-", "." and "f" are what the engine's number import alone would read as 0, and "1-2" as 1
	for (const TCHAR* BadValue : { TEXT("abc"), TEXT("0.5 and more"), TEXT(""), TEXT("(X=1.0,Y="), TEXT("-"), TEXT("."), TEXT("f"), TEXT("1-2") })
	{
		bool bResult = true;
		Raised = CaptureScriptErrors([&]() { bResult = Controller->SetPropertyOverrideValue(Set, PelvisOp, TEXT("TranslationAlpha"), BadValue); });
		TestFalse(*FString::Printf(TEXT("SetPropertyOverrideValue refuses the text <%s>"), BadValue), bResult);
		TestTrue(*FString::Printf(TEXT("SetPropertyOverrideValue raises for the text <%s>"), BadValue), Raised.Contains(TEXT("SetPropertyOverrideValue")) && Raised.Contains(TEXT("is not a value of")));
		TestEqual(*FString::Printf(TEXT("The value is unchanged after the text <%s>"), BadValue), FCString::Atod(*Controller->GetPropertyOverrideValue(Set, PelvisOp, TEXT("TranslationAlpha"))), 0.25);
	}

	// a property that cannot be overridden, an op or a set that does not exist, are refused and add nothing
	struct FBadAdd { FName Set; FName Op; const TCHAR* Path; const TCHAR* Expected; };
	for (const FBadAdd& BadAdd : {
		FBadAdd{ Set, PelvisOp, TEXT("NoSuchProperty"), TEXT("that can be overridden") },
		FBadAdd{ Set, PelvisOp, TEXT("DebugDrawSize"), TEXT("that can be overridden") },
		FBadAdd{ Set, TEXT("NoSuchOp"), TEXT("bEnabled"), TEXT("Op does not exist") },
		FBadAdd{ TEXT("NoSuchSet"), PelvisOp, TEXT("bEnabled"), TEXT("Override set does not exist") } })
	{
		bool bResult = true;
		Raised = CaptureScriptErrors([&]() { bResult = Controller->AddPropertyOverrideToOp(BadAdd.Set, BadAdd.Op, BadAdd.Path); });
		const FString What = FString::Printf(TEXT("%s on %s in %s"), BadAdd.Path, *BadAdd.Op.ToString(), *BadAdd.Set.ToString());
		TestFalse(*FString::Printf(TEXT("AddPropertyOverrideToOp refuses %s"), *What), bResult);
		TestTrue(*FString::Printf(TEXT("AddPropertyOverrideToOp raises for %s"), *What), Raised.Contains(TEXT("AddPropertyOverrideToOp")) && Raised.Contains(BadAdd.Expected));
	}
	TestEqual(TEXT("The refused adds left the set as it was"), Controller->GetPropertyOverridePaths(Set, PelvisOp).Num(), 2);
	TestEqual(TEXT("The refused adds added no op entry"), Controller->GetOpsWithOverrides(Set).Num(), 1);

	// reading or setting an override that does not exist raises
	FString Value = TEXT("not empty");
	Raised = CaptureScriptErrors([&]() { Value = Controller->GetPropertyOverrideValue(Set, PelvisOp, TEXT("RotationAlpha")); });
	TestTrue(TEXT("GetPropertyOverrideValue returns nothing for a missing override"), Value.IsEmpty());
	TestTrue(TEXT("GetPropertyOverrideValue raises for a missing override"), Raised.Contains(TEXT("GetPropertyOverrideValue")) && Raised.Contains(TEXT("has no override")));
	Raised = CaptureScriptErrors([&]() { Controller->SetPropertyOverrideValue(TEXT("NoSuchSet"), PelvisOp, TEXT("TranslationAlpha"), TEXT("0.5")); });
	TestTrue(TEXT("SetPropertyOverrideValue raises for an unknown set"), Raised.Contains(TEXT("SetPropertyOverrideValue")) && Raised.Contains(TEXT("does not exist")));

	// remove: the op entry goes with its last override, and removing it again raises
	TestTrue(TEXT("The vector override was removed"), Controller->RemovePropertyOverrideFromOp(Set, PelvisOp, TEXT("TranslationOffsetGlobal")));
	Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("The alpha override was removed"), Controller->RemovePropertyOverrideFromOp(Set, PelvisOp, TEXT("TranslationAlpha"))); });
	TestRaisedNothing(*this, TEXT("Removing an override that exists raises nothing"), Raised);
	TestTrue(TEXT("The set has no ops with overrides left"), Controller->GetOpsWithOverrides(Set).IsEmpty());

	bool bRemoved = true;
	Raised = CaptureScriptErrors([&]() { bRemoved = Controller->RemovePropertyOverrideFromOp(Set, PelvisOp, TEXT("TranslationAlpha")); });
	TestFalse(TEXT("RemovePropertyOverrideFromOp returns false for a missing override"), bRemoved);
	TestTrue(TEXT("RemovePropertyOverrideFromOp raises for a missing override"), Raised.Contains(TEXT("RemovePropertyOverrideFromOp")) && Raised.Contains(TEXT("has no override")));

	TArray<FString> Paths = { TEXT("not empty") };
	Raised = CaptureScriptErrors([&]() { Paths = Controller->GetOverridablePropertyPaths(TEXT("NoSuchOp")); });
	TestTrue(TEXT("GetOverridablePropertyPaths returns nothing for an unknown op"), Paths.IsEmpty());
	TestTrue(TEXT("GetOverridablePropertyPaths raises for an unknown op"), Raised.Contains(TEXT("GetOverridablePropertyPaths")) && Raised.Contains(TEXT("does not exist")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterControllerBindingsTest, "Animation.IKRig.Scripting.Retargeter.OverridesCanBeBound", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargeterControllerBindingsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	FRetargeterWithChains Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	const FName PelvisOp = Fixture.FindOpOfType(FIKRetargetPelvisMotionOp::StaticStruct());
	const FName Set = Controller->AddNewRetargetOverrideSet(TEXT("Bindings"));
	const FString Alpha = TEXT("TranslationAlpha");
	const FString Enabled = TEXT("bEnabled");
	TestTrue(TEXT("The alpha override was added"), Controller->AddPropertyOverrideToOp(Set, PelvisOp, Alpha));
	TestTrue(TEXT("The enabled override was added"), Controller->AddPropertyOverrideToOp(Set, PelvisOp, Enabled));
	TestTrue(TEXT("A new override has no curve"), Controller->GetCurveBoundToPropertyOverride(Set, PelvisOp, Alpha).IsNone());

	// curve binding
	FString Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("The curve was bound"), Controller->BindPropertyOverrideToCurve(TEXT("PelvisFollow"), Set, PelvisOp, Alpha)); });
	TestRaisedNothing(*this, TEXT("Binding a curve to a number raises nothing"), Raised);
	TestEqual(TEXT("The curve reads back"), Controller->GetCurveBoundToPropertyOverride(Set, PelvisOp, Alpha), FName(TEXT("PelvisFollow")));

	bool bResult = true;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->BindPropertyOverrideToCurve(TEXT("PelvisFollow"), Set, PelvisOp, Enabled); });
	TestFalse(TEXT("BindPropertyOverrideToCurve refuses a bool"), bResult);
	TestTrue(TEXT("BindPropertyOverrideToCurve raises for a bool"), Raised.Contains(TEXT("BindPropertyOverrideToCurve")) && Raised.Contains(TEXT("not a number")));
	TestTrue(TEXT("The bool has no curve"), Controller->GetCurveBoundToPropertyOverride(Set, PelvisOp, Enabled).IsNone());

	// variable binding replaces the curve binding
	const FName Variable = Controller->AddNewVariable(TEXT("Follow"));
	Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("The variable was bound"), Controller->BindPropertyOverrideToVariable(Variable, Set, PelvisOp, Alpha)); });
	TestRaisedNothing(*this, TEXT("Binding a float variable to a double raises nothing"), Raised);
	TestEqual(TEXT("The variable reads back"), Controller->GetVariableBoundToPropertyOverride(Set, PelvisOp, Alpha), Variable);
	TestTrue(TEXT("The variable replaced the curve"), Controller->GetCurveBoundToPropertyOverride(Set, PelvisOp, Alpha).IsNone());

	bResult = true;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->BindPropertyOverrideToVariable(Variable, Set, PelvisOp, Enabled); });
	TestFalse(TEXT("BindPropertyOverrideToVariable refuses a float variable on a bool"), bResult);
	TestTrue(TEXT("BindPropertyOverrideToVariable raises for a type mismatch"), Raised.Contains(TEXT("BindPropertyOverrideToVariable")) && Raised.Contains(TEXT("cannot be bound")));

	bResult = true;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->BindPropertyOverrideToVariable(TEXT("NoSuchVariable"), Set, PelvisOp, Alpha); });
	TestFalse(TEXT("BindPropertyOverrideToVariable refuses an unknown variable"), bResult);
	TestTrue(TEXT("BindPropertyOverrideToVariable raises for an unknown variable"), Raised.Contains(TEXT("BindPropertyOverrideToVariable")) && Raised.Contains(TEXT("does not exist")));
	TestEqual(TEXT("The refused binds left the binding alone"), Controller->GetVariableBoundToPropertyOverride(Set, PelvisOp, Alpha), Variable);

	// clear
	Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("The binding was cleared"), Controller->ClearPropertyOverrideBinding(Set, PelvisOp, Alpha)); });
	TestRaisedNothing(*this, TEXT("Clearing a binding raises nothing"), Raised);
	TestTrue(TEXT("The variable is no longer bound"), Controller->GetVariableBoundToPropertyOverride(Set, PelvisOp, Alpha).IsNone());
	bResult = true;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->ClearPropertyOverrideBinding(Set, PelvisOp, Alpha); });
	TestFalse(TEXT("Clearing an override with no binding returns false"), bResult);
	TestRaisedNothing(*this, TEXT("Clearing an override with no binding raises nothing"), Raised);

	// an override that does not exist raises for every binding function
	const FString Missing = TEXT("RotationAlpha");
	Raised = CaptureScriptErrors([&]() { Controller->BindPropertyOverrideToCurve(TEXT("PelvisFollow"), Set, PelvisOp, Missing); });
	TestTrue(TEXT("BindPropertyOverrideToCurve raises for a missing override"), Raised.Contains(TEXT("BindPropertyOverrideToCurve")) && Raised.Contains(TEXT("has no override")));
	Raised = CaptureScriptErrors([&]() { Controller->BindPropertyOverrideToVariable(Variable, Set, PelvisOp, Missing); });
	TestTrue(TEXT("BindPropertyOverrideToVariable raises for a missing override"), Raised.Contains(TEXT("BindPropertyOverrideToVariable")) && Raised.Contains(TEXT("has no override")));
	Raised = CaptureScriptErrors([&]() { Controller->ClearPropertyOverrideBinding(Set, PelvisOp, Missing); });
	TestTrue(TEXT("ClearPropertyOverrideBinding raises for a missing override"), Raised.Contains(TEXT("ClearPropertyOverrideBinding")) && Raised.Contains(TEXT("has no override")));
	FName Bound = TEXT("NotNone");
	Raised = CaptureScriptErrors([&]() { Bound = Controller->GetCurveBoundToPropertyOverride(Set, PelvisOp, Missing); });
	TestTrue(TEXT("GetCurveBoundToPropertyOverride returns None for a missing override"), Bound.IsNone());
	TestTrue(TEXT("GetCurveBoundToPropertyOverride raises for a missing override"), Raised.Contains(TEXT("GetCurveBoundToPropertyOverride")) && Raised.Contains(TEXT("has no override")));
	Bound = TEXT("NotNone");
	Raised = CaptureScriptErrors([&]() { Bound = Controller->GetVariableBoundToPropertyOverride(TEXT("NoSuchSet"), PelvisOp, Alpha); });
	TestTrue(TEXT("GetVariableBoundToPropertyOverride returns None for an unknown set"), Bound.IsNone());
	TestTrue(TEXT("GetVariableBoundToPropertyOverride raises for an unknown set"), Raised.Contains(TEXT("GetVariableBoundToPropertyOverride")) && Raised.Contains(TEXT("does not exist")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterControllerVariablesTest, "Animation.IKRig.Scripting.Retargeter.VariablesCanBeEdited", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargeterControllerVariablesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	FRetargeterWithChains Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	// create and list
	TestTrue(TEXT("A new retargeter has no variables"), Controller->GetVariableNames().IsEmpty());
	const FName Speed = Controller->AddNewVariable(TEXT("Speed"));
	const FName Speed1 = Controller->AddNewVariable(TEXT("Speed"));
	TestEqual(TEXT("The first variable has the name asked for"), Speed, FName(TEXT("Speed")));
	TestTrue(TEXT("The second variable got a unique name"), Speed1 != Speed);
	TestTrue(TEXT("Both variables are listed"), Controller->GetVariableNames() == TArray<FName>({ Speed, Speed1 }));
	TestTrue(TEXT("A new variable is a float"), Controller->GetVariableValueType(Speed) == EPropertyBagPropertyType::Float);
	TestNull(TEXT("A float has no type object"), Controller->GetVariableValueTypeObject(Speed));

	// default value
	FString Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("The default value was set"), Controller->SetVariableDefaultValue(Speed, TEXT("0.5"))); });
	TestRaisedNothing(*this, TEXT("Setting a valid default value raises nothing"), Raised);
	TestEqual(TEXT("The default value reads back"), FCString::Atof(*Controller->GetVariableDefaultValue(Speed)), 0.5f);
	bool bResult = true;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableDefaultValue(Speed, TEXT("fast")); });
	TestFalse(TEXT("SetVariableDefaultValue refuses text that is not a float"), bResult);
	TestTrue(TEXT("SetVariableDefaultValue raises for text that is not a float"), Raised.Contains(TEXT("SetVariableDefaultValue")) && Raised.Contains(TEXT("is not a value of")));
	TestEqual(TEXT("The refused value left the default alone"), FCString::Atof(*Controller->GetVariableDefaultValue(Speed)), 0.5f);
	bResult = true;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableDefaultValue(Speed, TEXT(".")); });
	TestFalse(TEXT("SetVariableDefaultValue refuses a lone dot"), bResult);
	TestEqual(TEXT("The lone dot left the default alone"), FCString::Atof(*Controller->GetVariableDefaultValue(Speed)), 0.5f);
	TestTrue(TEXT("A negative default can be set"), Controller->SetVariableDefaultValue(Speed, TEXT("-0.5")));
	TestEqual(TEXT("The negative default reads back"), FCString::Atof(*Controller->GetVariableDefaultValue(Speed)), -0.5f);
	TestTrue(TEXT("The default can be set back"), Controller->SetVariableDefaultValue(Speed, TEXT("0.5")));

	// type: a bool takes a bool value; enum, struct and class types need their type object and the others take none
	Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("The type was changed to bool"), Controller->SetVariableValueType(Speed, EPropertyBagPropertyType::Bool)); });
	TestRaisedNothing(*this, TEXT("Changing to a simple type raises nothing"), Raised);
	TestTrue(TEXT("The type reads back as bool"), Controller->GetVariableValueType(Speed) == EPropertyBagPropertyType::Bool);
	TestTrue(TEXT("A bool default can be set"), Controller->SetVariableDefaultValue(Speed, TEXT("True")));
	TestEqual(TEXT("The bool default reads back"), Controller->GetVariableDefaultValue(Speed), FString(TEXT("True")));

	// a string takes empty text (blank text is only refused for types that cannot be empty), and what reads back can be set again
	TestTrue(TEXT("The type was changed to string"), Controller->SetVariableValueType(Speed, EPropertyBagPropertyType::String));
	TestTrue(TEXT("A string default can be set"), Controller->SetVariableDefaultValue(Speed, TEXT("Hello")));
	Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("A string default can be cleared"), Controller->SetVariableDefaultValue(Speed, TEXT(""))); });
	TestRaisedNothing(*this, TEXT("Clearing a string default raises nothing"), Raised);
	TestFalse(TEXT("The cleared string no longer reads back the old text"), Controller->GetVariableDefaultValue(Speed).Contains(TEXT("Hello")));
	const FString ClearedValue = Controller->GetVariableDefaultValue(Speed);
	TestTrue(TEXT("The cleared string's value can be set again as read"), Controller->SetVariableDefaultValue(Speed, ClearedValue));

	UScriptStruct* VectorStruct = TBaseStructure<FVector>::Get();
	Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("The type was changed to a vector"), Controller->SetVariableValueType(Speed, EPropertyBagPropertyType::Struct, VectorStruct)); });
	TestRaisedNothing(*this, TEXT("Changing to a struct type with its struct raises nothing"), Raised);
	TestTrue(TEXT("The type reads back as a struct"), Controller->GetVariableValueType(Speed) == EPropertyBagPropertyType::Struct);
	TestTrue(TEXT("The type object reads back as the vector struct"), Controller->GetVariableValueTypeObject(Speed) == VectorStruct);

	struct FBadType { EPropertyBagPropertyType Type; UObject* TypeObject; const TCHAR* What; };
	for (const FBadType& BadType : {
		FBadType{ EPropertyBagPropertyType::Struct, nullptr, TEXT("a struct type with no struct") },
		FBadType{ EPropertyBagPropertyType::Enum, VectorStruct, TEXT("an enum type with a struct") },
		FBadType{ EPropertyBagPropertyType::Float, VectorStruct, TEXT("a float type with a struct") },
		FBadType{ EPropertyBagPropertyType::None, nullptr, TEXT("no type") } })
	{
		bResult = true;
		Raised = CaptureScriptErrors([&]() { bResult = Controller->SetVariableValueType(Speed, BadType.Type, BadType.TypeObject); });
		TestFalse(*FString::Printf(TEXT("SetVariableValueType refuses %s"), BadType.What), bResult);
		TestTrue(*FString::Printf(TEXT("SetVariableValueType raises for %s"), BadType.What), Raised.Contains(TEXT("SetVariableValueType")));
		TestTrue(*FString::Printf(TEXT("The type is unchanged after %s"), BadType.What), Controller->GetVariableValueType(Speed) == EPropertyBagPropertyType::Struct);
	}

	// a type change drops a binding the new type cannot serve
	const FName PelvisOp = Fixture.FindOpOfType(FIKRetargetPelvisMotionOp::StaticStruct());
	const FName Set = Controller->AddNewRetargetOverrideSet(TEXT("Variables"));
	const FString Alpha = TEXT("TranslationAlpha");
	TestTrue(TEXT("The alpha override was added"), Controller->AddPropertyOverrideToOp(Set, PelvisOp, Alpha));
	TestTrue(TEXT("The float variable was bound"), Controller->BindPropertyOverrideToVariable(Speed1, Set, PelvisOp, Alpha));
	TestTrue(TEXT("The bound variable was changed to bool"), Controller->SetVariableValueType(Speed1, EPropertyBagPropertyType::Bool));
	TestTrue(TEXT("The bool variable is no longer bound to the double"), Controller->GetVariableBoundToPropertyOverride(Set, PelvisOp, Alpha).IsNone());

	// rename: bindings follow, and a refused rename changes nothing
	const FName Blend = Controller->AddNewVariable(TEXT("Blend"));
	TestTrue(TEXT("The blend variable was bound"), Controller->BindPropertyOverrideToVariable(Blend, Set, PelvisOp, Alpha));
	Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("The variable was renamed"), Controller->RenameVariable(Blend, TEXT("Mix"))); });
	TestRaisedNothing(*this, TEXT("A valid rename raises nothing"), Raised);
	TestTrue(TEXT("The new name is listed"), Controller->GetVariableNames().Contains(FName(TEXT("Mix"))));
	TestFalse(TEXT("The old name is not listed"), Controller->GetVariableNames().Contains(Blend));
	TestEqual(TEXT("The binding follows the rename"), Controller->GetVariableBoundToPropertyOverride(Set, PelvisOp, Alpha), FName(TEXT("Mix")));

	// a name with invalid characters is cleaned up the way the Variables tab always did, and the binding follows the cleaned name
	Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("A name with a space was accepted"), Controller->RenameVariable(TEXT("Mix"), TEXT("My Var"))); });
	TestRaisedNothing(*this, TEXT("A name with a space raises nothing"), Raised);
	TestTrue(TEXT("The cleaned name is listed"), Controller->GetVariableNames().Contains(FName(TEXT("My_Var"))));
	TestEqual(TEXT("The binding follows the cleaned name"), Controller->GetVariableBoundToPropertyOverride(Set, PelvisOp, Alpha), FName(TEXT("My_Var")));
	TestTrue(TEXT("The variable was renamed back"), Controller->RenameVariable(TEXT("My_Var"), TEXT("Mix")));

	struct FBadRename { FName From; FName To; const TCHAR* Expected; };
	for (const FBadRename& BadRename : {
		FBadRename{ TEXT("Mix"), Speed, TEXT("already a variable") },
		FBadRename{ TEXT("Mix"), TEXT("mix"), TEXT("only changes the case") },
		FBadRename{ TEXT("Mix"), TEXT("Speed 1"), TEXT("already a variable") }, // cleans up to Speed_1, the second Speed
		FBadRename{ TEXT("Mix"), NAME_None, TEXT("not a valid variable name") },
		FBadRename{ TEXT("NoSuchVariable"), TEXT("Other"), TEXT("does not exist") } })
	{
		bResult = true;
		Raised = CaptureScriptErrors([&]() { bResult = Controller->RenameVariable(BadRename.From, BadRename.To); });
		const FString What = FString::Printf(TEXT("%s to %s"), *BadRename.From.ToString(), *BadRename.To.ToString());
		TestFalse(*FString::Printf(TEXT("RenameVariable refuses %s"), *What), bResult);
		TestTrue(*FString::Printf(TEXT("RenameVariable raises for %s"), *What), Raised.Contains(TEXT("RenameVariable")) && Raised.Contains(BadRename.Expected));
		TestEqual(*FString::Printf(TEXT("The binding is unchanged after %s"), *What), Controller->GetVariableBoundToPropertyOverride(Set, PelvisOp, Alpha), FName(TEXT("Mix")));
	}
	TestEqual(TEXT("The refused renames left the variables as they were"), Controller->GetVariableNames().Num(), 3);

	// delete: the binding goes with the variable, and deleting it again raises
	Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("The variable was deleted"), Controller->DeleteVariable(TEXT("Mix"))); });
	TestRaisedNothing(*this, TEXT("Deleting a variable that exists raises nothing"), Raised);
	TestTrue(TEXT("The binding went with the variable"), Controller->GetVariableBoundToPropertyOverride(Set, PelvisOp, Alpha).IsNone());
	bResult = true;
	Raised = CaptureScriptErrors([&]() { bResult = Controller->DeleteVariable(TEXT("Mix")); });
	TestFalse(TEXT("DeleteVariable returns false for an unknown variable"), bResult);
	TestTrue(TEXT("DeleteVariable raises for an unknown variable"), Raised.Contains(TEXT("DeleteVariable")) && Raised.Contains(TEXT("does not exist")));

	// the other variable functions raise for a variable that does not exist
	Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("GetVariableValueType returns None for an unknown variable"), Controller->GetVariableValueType(TEXT("Mix")) == EPropertyBagPropertyType::None); });
	TestTrue(TEXT("GetVariableValueType raises for an unknown variable"), Raised.Contains(TEXT("GetVariableValueType")));
	Raised = CaptureScriptErrors([&]() { TestNull(TEXT("GetVariableValueTypeObject returns null for an unknown variable"), Controller->GetVariableValueTypeObject(TEXT("Mix"))); });
	TestTrue(TEXT("GetVariableValueTypeObject raises for an unknown variable"), Raised.Contains(TEXT("GetVariableValueTypeObject")));
	Raised = CaptureScriptErrors([&]() { TestTrue(TEXT("GetVariableDefaultValue returns nothing for an unknown variable"), Controller->GetVariableDefaultValue(TEXT("Mix")).IsEmpty()); });
	TestTrue(TEXT("GetVariableDefaultValue raises for an unknown variable"), Raised.Contains(TEXT("GetVariableDefaultValue")));
	Raised = CaptureScriptErrors([&]() { TestFalse(TEXT("SetVariableDefaultValue returns false for an unknown variable"), Controller->SetVariableDefaultValue(TEXT("Mix"), TEXT("1.0"))); });
	TestTrue(TEXT("SetVariableDefaultValue raises for an unknown variable"), Raised.Contains(TEXT("SetVariableDefaultValue")) && Raised.Contains(TEXT("does not exist")));
	Raised = CaptureScriptErrors([&]() { TestFalse(TEXT("SetVariableValueType returns false for an unknown variable"), Controller->SetVariableValueType(TEXT("Mix"), EPropertyBagPropertyType::Bool)); });
	TestTrue(TEXT("SetVariableValueType raises for an unknown variable"), Raised.Contains(TEXT("SetVariableValueType")) && Raised.Contains(TEXT("does not exist")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterControllerValidateTest, "Animation.IKRig.Scripting.Retargeter.ValidateReportsWhetherTheRetargeterCanRun", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargeterControllerValidateTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	auto HasLine = [](const TArray<FString>& Lines, const TCHAR* Text)
	{
		return Lines.ContainsByPredicate([Text](const FString& Line) { return Line.Contains(Text); });
	};

	// a retargeter between two rigs with matching chains and the default ops can run, on the IK Rigs' meshes
	FRetargeterWithChains Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}
	const FName FKChainsOp = Fixture.FindOpOfType(FIKRetargetFKChainsOp::StaticStruct());

	FIKRetargeterValidationReport Report;
	FString Raised = CaptureScriptErrors([&]() { Report = Controller->ValidateRetargeter(); });
	TestRaisedNothing(*this, TEXT("Validating a retargeter raises nothing"), Raised);
	TestTrue(TEXT("A retargeter with mapped chains is ready"), Report.bIsReady);
	TestTrue(TEXT("It was checked against the source rig's mesh"), Report.SourceSkeletalMesh == Fixture.Source.Mesh.Get());
	TestTrue(TEXT("It was checked against the target rig's mesh"), Report.TargetSkeletalMesh == Fixture.Target.Mesh.Get());
	TestFalse(TEXT("The FK chains op can run"), Report.OpsThatCannotRun.Contains(FKChainsOp));

	// with every op disabled, it is not ready
	for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
	{
		Controller->SetRetargetOpEnabled(OpIndex, false);
	}
	Report = Controller->ValidateRetargeter();
	TestFalse(TEXT("A retargeter with no enabled ops is not ready"), Report.bIsReady);
	TestTrue(TEXT("No enabled ops is an error"), HasLine(Report.Errors, TEXT("has no enabled ops")));
	TestTrue(TEXT("Disabled ops are not listed as unable to run"), Report.OpsThatCannotRun.IsEmpty());

	// an empty stack is not ready either
	FTestRetargeter EmptyStack;
	Report = EmptyStack.Controller->ValidateRetargeter();
	TestFalse(TEXT("An empty stack is not ready"), Report.bIsReady);
	TestTrue(TEXT("An empty stack has no enabled ops"), HasLine(Report.Errors, TEXT("has no enabled ops")));

	// an op that needs mapped chains cannot run between rigs that have none: it is listed, and the retargeter is not ready
	FTestRetargeter NoChains;
	const FName LoneChainsOp = NoChains.Controller->GetOpName(NoChains.Controller->AddRetargetOp(FIKRetargetFKChainsOp::StaticStruct()));
	Report = NoChains.Controller->ValidateRetargeter();
	TestFalse(TEXT("A retargeter whose only op cannot run is not ready"), Report.bIsReady);
	TestTrue(TEXT("The op that cannot run is listed"), Report.OpsThatCannotRun.Contains(LoneChainsOp));
	TestTrue(TEXT("No op that can run is an error"), HasLine(Report.Errors, TEXT("None of the enabled ops")));

	// an op that needs no IK Rig makes it ready, and the op that still cannot run stays listed
	TestTrue(TEXT("A pin bone op was added"), NoChains.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct()) != INDEX_NONE);
	Report = NoChains.Controller->ValidateRetargeter();
	TestTrue(TEXT("A pin bone op makes it ready"), Report.bIsReady);
	TestTrue(TEXT("The chains op is still listed"), Report.OpsThatCannotRun.Contains(LoneChainsOp));

	// meshes can be passed in to check other ones
	Report = NoChains.Controller->ValidateRetargeter(Fixture.Target.Mesh.Get(), Fixture.Source.Mesh.Get());
	TestTrue(TEXT("The source mesh passed in was checked"), Report.SourceSkeletalMesh == Fixture.Target.Mesh.Get());
	TestTrue(TEXT("The target mesh passed in was checked"), Report.TargetSkeletalMesh == Fixture.Source.Mesh.Get());

	// a retargeter with no IK Rigs and no preview meshes has nothing to run on
	TStrongObjectPtr<UIKRetargeter> NoMeshes(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
	UIKRetargeterController* NoMeshesController = UIKRetargeterController::GetController(NoMeshes.Get());
	NoMeshesController->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct());
	Raised = CaptureScriptErrors([&]() { Report = NoMeshesController->ValidateRetargeter(); });
	TestRaisedNothing(*this, TEXT("Validating a retargeter with no meshes raises nothing"), Raised);
	TestFalse(TEXT("A retargeter with no meshes is not ready"), Report.bIsReady);
	TestNull(TEXT("No source mesh was checked"), Report.SourceSkeletalMesh.Get());
	TestTrue(TEXT("The missing mesh is an error"), HasLine(Report.Errors, TEXT("Missing source Skeletal Mesh")));
	TestTrue(TEXT("With nothing set up, the enabled op is listed as unable to run"), Report.OpsThatCannotRun.Num() == 1);

	// validating sets up a processor of its own, which points the asset's ops at its copies; the op must still point at the editor's copy after
	FIKRetargetFKChainsOp EditorCopy;
	FIKRetargetOpBase* ChainsOp = NoChains.Controller->GetRetargetOpByName(LoneChainsOp);
	ChainsOp->EditorInstance = &EditorCopy;
	ChainsOp->GetSettings()->EditorInstance = EditorCopy.GetSettings();
	NoChains.Controller->ValidateRetargeter();
	TestTrue(TEXT("Validating leaves the op pointing at the editor's copy"),
		ChainsOp->EditorInstance == &EditorCopy && ChainsOp->GetSettingsConst()->EditorInstance == EditorCopy.GetSettings());
	ChainsOp->EditorInstance = nullptr;
	ChainsOp->GetSettings()->EditorInstance = nullptr;

	// it also gives the asset's op settings the skeletons of the meshes it validated with (for the bone selectors); those must be put back too
	FIKRetargetOpSettingsBase* ChainsSettings = ChainsOp->GetSettings();
	ChainsSettings->AssignSkeletonAssets(Fixture.Source.Skeleton.Get(), Fixture.Target.Skeleton.Get());
	NoChains.Controller->ValidateRetargeter(NoChains.Target.Mesh.Get(), NoChains.Source.Mesh.Get());
	TestTrue(TEXT("Validating leaves the op's source skeleton alone"), ChainsSettings->SourceSkeletonAsset == Fixture.Source.Skeleton.Get());
	TestTrue(TEXT("Validating leaves the op's target skeleton alone"), ChainsSettings->TargetSkeletonAsset == Fixture.Target.Skeleton.Get());

	// an IK Rig the retargeter uses with a solver whose type no longer exists (an empty entry) is an error, not an assert
	FArrayProperty* StackProperty = CastField<FArrayProperty>(UIKRigDefinition::StaticClass()->FindPropertyByName(TEXT("SolverStack")));
	TestNotNull(TEXT("The IK Rig has a solver stack property"), StackProperty);
	if (StackProperty)
	{
		FRetargeterWithChains WithBrokenRig;
		TArray<FInstancedStruct>* Stack = StackProperty->ContainerPtrToValuePtr<TArray<FInstancedStruct>>(WithBrokenRig.Target.IKRig.Get());
		Stack->AddDefaulted();
		Raised = CaptureScriptErrors([&]() { Report = WithBrokenRig.Controller->ValidateRetargeter(); });
		TestRaisedNothing(*this, TEXT("Validating with an IK Rig that has an empty solver entry raises nothing"), Raised);
		TestFalse(TEXT("A retargeter whose IK Rig has an empty solver entry is not ready"), Report.bIsReady);
		TestTrue(TEXT("The empty solver entry is an error"), HasLine(Report.Errors, TEXT("no longer exists")));
		TestFalse(TEXT("Its enabled ops are listed as unable to run"), Report.OpsThatCannotRun.IsEmpty());
		Stack->RemoveAt(Stack->Num() - 1);
		TestTrue(TEXT("It is ready again without the empty entry"), WithBrokenRig.Controller->ValidateRetargeter().bIsReady);
	}

	// the asset's current profile is applied over the ops' settings before they run, so an IK Rig the profile gives an op is checked too.
	// Nothing in the editor writes profiles any more; an older asset can still carry one.
	FMapProperty* ProfilesProperty = CastField<FMapProperty>(UIKRetargeter::StaticClass()->FindPropertyByName(TEXT("Profiles")));
	FNameProperty* CurrentProfileProperty = CastField<FNameProperty>(UIKRetargeter::StaticClass()->FindPropertyByName(TEXT("CurrentProfile")));
	if (StackProperty && TestNotNull(TEXT("The retargeter has a profiles property"), ProfilesProperty)
		&& TestNotNull(TEXT("The retargeter has a current profile property"), CurrentProfileProperty))
	{
		FRetargeterWithChains WithProfile;
		const FName RunIKRigOpName = WithProfile.FindOpOfType(FIKRetargetRunIKRigOp::StaticStruct());
		FTestCharacter BrokenCharacter;
		StackProperty->ContainerPtrToValuePtr<TArray<FInstancedStruct>>(BrokenCharacter.IKRig.Get())->AddDefaulted();

		// the asset's op keeps the good rig; only the profile points it at the broken one
		FIKRetargetRunIKRigOpSettings ProfiledSettings = *static_cast<const FIKRetargetRunIKRigOpSettings*>(WithProfile.Controller->GetRetargetOpByName(RunIKRigOpName)->GetSettings());
		ProfiledSettings.IKRigAsset = BrokenCharacter.IKRig.Get();
		FRetargetProfile LegacyProfile;
		LegacyProfile.RetargetOpProfiles.Emplace(RunIKRigOpName, FIKRetargetRunIKRigOpSettings::StaticStruct(), &ProfiledSettings);
		ProfilesProperty->ContainerPtrToValuePtr<TMap<FName, FRetargetProfile>>(WithProfile.Retargeter.Get())->Add(TEXT("Legacy"), LegacyProfile);
		CurrentProfileProperty->SetPropertyValue_InContainer(WithProfile.Retargeter.Get(), FName(TEXT("Legacy")));

		Raised = CaptureScriptErrors([&]() { Report = WithProfile.Controller->ValidateRetargeter(); });
		TestRaisedNothing(*this, TEXT("Validating with a profile that runs a broken IK Rig raises nothing"), Raised);
		TestFalse(TEXT("A retargeter whose profile runs a broken IK Rig is not ready"), Report.bIsReady);
		TestTrue(TEXT("The broken IK Rig from the profile is an error"),
			HasLine(Report.Errors, *FString::Printf(TEXT("IK Rig, '%s' used by this retargeter"), *BrokenCharacter.IKRig->GetName())));
	}

	// the retargeter's own IK Rigs are only read for their chains; a broken one does not stop an op that runs no IK Rig
	if (StackProperty)
	{
		FTestRetargeter PinOnly;
		const FName PinOpName = PinOnly.Controller->GetOpName(PinOnly.Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct()));
		TArray<FInstancedStruct>* TargetStack = StackProperty->ContainerPtrToValuePtr<TArray<FInstancedStruct>>(PinOnly.Target.IKRig.Get());
		TargetStack->AddDefaulted();
		Report = PinOnly.Controller->ValidateRetargeter();
		TestTrue(TEXT("A broken target IK Rig does not stop a pin bone op"), Report.bIsReady);
		TestFalse(TEXT("A broken IK Rig that no op runs is not an error"), HasLine(Report.Errors, TEXT("no longer exists")));
		TestFalse(TEXT("The pin bone op runs"), Report.OpsThatCannotRun.Contains(PinOpName));
		TargetStack->RemoveAt(TargetStack->Num() - 1);
	}

	// an FK Chains op names its IK Rig only for the chains, so a broken solver in that rig does not stop it when no Run IK Rig op runs the rig
	if (StackProperty)
	{
		FRetargeterWithChains FKOnly;
		FKOnly.Controller->RemoveRetargetOp(FKOnly.Controller->GetIndexOfOpByName(FKOnly.FindOpOfType(FIKRetargetRunIKRigOp::StaticStruct())));
		const FName FKOpName = FKOnly.FindOpOfType(FIKRetargetFKChainsOp::StaticStruct());
		TArray<FInstancedStruct>* TargetStack = StackProperty->ContainerPtrToValuePtr<TArray<FInstancedStruct>>(FKOnly.Target.IKRig.Get());
		TargetStack->AddDefaulted();
		Report = FKOnly.Controller->ValidateRetargeter();
		TestTrue(TEXT("A broken solver in a rig only FK Chains uses does not stop it"), Report.bIsReady);
		TestFalse(TEXT("A rig no Run IK Rig op runs is not checked for solvers"), HasLine(Report.Errors, TEXT("no longer exists")));
		TestFalse(TEXT("The FK chains op runs"), Report.OpsThatCannotRun.Contains(FKOpName));
		TargetStack->RemoveAt(TargetStack->Num() - 1);
	}

	// when nothing can be set up, the ops listed as not running are the ones enabled once the asset's current profile is applied
	if (ProfilesProperty && CurrentProfileProperty)
	{
		TStrongObjectPtr<UIKRetargeter> ProfiledNoMeshes(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
		UIKRetargeterController* ProfiledController = UIKRetargeterController::GetController(ProfiledNoMeshes.Get());
		const FName DisabledByProfile = ProfiledController->GetOpName(ProfiledController->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct()));
		FIKRetargetPinBoneOpSettings DisabledSettings = *static_cast<const FIKRetargetPinBoneOpSettings*>(ProfiledController->GetRetargetOpByName(DisabledByProfile)->GetSettings());
		DisabledSettings.bEnabled = false;
		FRetargetProfile DisablingProfile;
		DisablingProfile.RetargetOpProfiles.Emplace(DisabledByProfile, FIKRetargetPinBoneOpSettings::StaticStruct(), &DisabledSettings);
		ProfilesProperty->ContainerPtrToValuePtr<TMap<FName, FRetargetProfile>>(ProfiledNoMeshes.Get())->Add(TEXT("Legacy"), DisablingProfile);
		CurrentProfileProperty->SetPropertyValue_InContainer(ProfiledNoMeshes.Get(), FName(TEXT("Legacy")));
		Report = ProfiledController->ValidateRetargeter();
		TestFalse(TEXT("A retargeter with no meshes is not ready"), Report.bIsReady);
		TestFalse(TEXT("An op the profile disables is not listed as unable to run"), Report.OpsThatCannotRun.Contains(DisabledByProfile));
	}

	// an op whose type no longer exists (an empty entry in the stack) is an error, not a crash or an ensure
	FArrayProperty* OpsProperty = CastField<FArrayProperty>(UIKRetargeter::StaticClass()->FindPropertyByName(TEXT("RetargetOps")));
	if (TestNotNull(TEXT("The retargeter has an op stack property"), OpsProperty))
	{
		FRetargeterWithChains WithBrokenOp;
		TArray<FInstancedStruct>* Ops = OpsProperty->ContainerPtrToValuePtr<TArray<FInstancedStruct>>(WithBrokenOp.Retargeter.Get());
		Ops->AddDefaulted();
		Raised = CaptureScriptErrors([&]() { Report = WithBrokenOp.Controller->ValidateRetargeter(); });
		TestRaisedNothing(*this, TEXT("Validating with an empty op entry raises nothing"), Raised);
		TestFalse(TEXT("A retargeter with an empty op entry is not ready"), Report.bIsReady);
		TestTrue(TEXT("The empty op entry is an error"), HasLine(Report.Errors, TEXT("op of a type that no longer exists")));
		Ops->RemoveAt(Ops->Num() - 1);
		TestTrue(TEXT("It is ready again without the empty op entry"), WithBrokenOp.Controller->ValidateRetargeter().bIsReady);
	}

	// a child op only runs inside its parent: with the parent disabled it does not run, even when it can be set up
	FRetargeterWithChains WithChild;
	const FName RunIKRigOp = WithChild.FindOpOfType(FIKRetargetRunIKRigOp::StaticStruct());
	const int32 ChildIndex = WithChild.Controller->AddRetargetOp(FIKRetargetScaleGoalsOp::StaticStruct(), RunIKRigOp);
	const FName ChildOp = WithChild.Controller->GetOpName(ChildIndex);
	for (int32 OpIndex = 0; OpIndex < WithChild.Controller->GetNumRetargetOps(); ++OpIndex)
	{
		const FName OpName = WithChild.Controller->GetOpName(OpIndex);
		WithChild.Controller->SetRetargetOpEnabled(OpIndex, OpName == ChildOp || OpName == RunIKRigOp);
	}
	Report = WithChild.Controller->ValidateRetargeter();
	if (TestFalse(TEXT("The child op runs while its parent is enabled"), Report.OpsThatCannotRun.Contains(ChildOp)))
	{
		WithChild.Controller->SetRetargetOpEnabled(WithChild.Controller->GetIndexOfOpByName(RunIKRigOp), false);
		Report = WithChild.Controller->ValidateRetargeter();
		TestTrue(TEXT("A child of a disabled parent is listed as unable to run"), Report.OpsThatCannotRun.Contains(ChildOp));
		TestFalse(TEXT("A retargeter whose only enabled op is under a disabled parent is not ready"), Report.bIsReady);
		TestTrue(TEXT("No op that can run is an error"), HasLine(Report.Errors, TEXT("None of the enabled ops")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterControllerMoveOpOutOfRangeTest, "Animation.IKRig.Scripting.Retargeter.MoveOpInStackRejectsOutOfRangeIndex", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargeterControllerMoveOpOutOfRangeTest, "Animation.IKRig.Scripting.Retargeter.MoveOpInStackRejectsOutOfRangeIndex", TEXT("[Retargeting]"))

bool FIKRetargeterControllerMoveOpOutOfRangeTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	FRetargeterWithChains Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	const TArray<FName> OpsBefore = GetOpNamesInStackOrder(*Controller);
	const int32 NumOps = OpsBefore.Num();
	if (!TestTrue(TEXT("The default stack has more than one op"), NumOps > 1))
	{
		return false;
	}

	// an index outside the stack is refused, raises, and leaves the stack as it was
	struct FBadMove
	{
		int32 SourceIndex;
		int32 TargetIndex;
		const TCHAR* What;
	};
	const FBadMove BadMoves[] =
	{
		{ 0, 99, TEXT("a target index far past the end") },
		{ 0, NumOps, TEXT("a target index one past the end") },
		{ 0, -1, TEXT("a negative target index") },
		{ NumOps, 0, TEXT("a source index past the end") },
		{ -1, 0, TEXT("a negative source index") },
	};
	for (const FBadMove& BadMove : BadMoves)
	{
		bool bMoved = true;
		const FString Raised = CaptureScriptErrors([&]() { bMoved = Controller->MoveRetargetOpInStack(BadMove.SourceIndex, BadMove.TargetIndex); });
		TestFalse(*FString::Printf(TEXT("MoveRetargetOpInStack returns false for %s"), BadMove.What), bMoved);
		TestTrue(*FString::Printf(TEXT("MoveRetargetOpInStack raises for %s"), BadMove.What),
			Raised.Contains(TEXT("MoveRetargetOpInStack")) && Raised.Contains(TEXT("out of range")));
		TestTrue(*FString::Printf(TEXT("The stack is unchanged after %s"), BadMove.What), GetOpNamesInStackOrder(*Controller) == OpsBefore);
	}

	// a stack with no ops has no valid index
	FTestRetargeter EmptyStack;
	if (EmptyStack.Controller)
	{
		bool bMoved = true;
		const FString Raised = CaptureScriptErrors([&]() { bMoved = EmptyStack.Controller->MoveRetargetOpInStack(0, 0); });
		TestFalse(TEXT("MoveRetargetOpInStack returns false on an empty stack"), bMoved);
		TestTrue(TEXT("MoveRetargetOpInStack raises on an empty stack"), Raised.Contains(TEXT("MoveRetargetOpInStack")) && Raised.Contains(TEXT("out of range")));
		TestEqual(TEXT("The empty stack is still empty"), EmptyStack.Controller->GetNumRetargetOps(), 0);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterControllerMoveOpValidTest, "Animation.IKRig.Scripting.Retargeter.MoveOpInStackMovesValidIndex", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargeterControllerMoveOpValidTest, "Animation.IKRig.Scripting.Retargeter.MoveOpInStackMovesValidIndex", TEXT("[Retargeting]"))

bool FIKRetargeterControllerMoveOpValidTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	FRetargeterWithChains Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}

	// the default stack is five top-level ops: A B C D E
	const TArray<FName> Ops = GetOpNamesInStackOrder(*Controller);
	if (!TestEqual(TEXT("The default stack has five ops"), Ops.Num(), 5))
	{
		return false;
	}
	const int32 LastIndex = Ops.Num() - 1;

	auto TestMove = [this, Controller](const int32 SourceIndex, const int32 TargetIndex, const TArray<FName>& ExpectedOrder, const TCHAR* What)
	{
		bool bMoved = false;
		const FString Raised = CaptureScriptErrors([&]() { bMoved = Controller->MoveRetargetOpInStack(SourceIndex, TargetIndex); });
		TestTrue(*FString::Printf(TEXT("MoveRetargetOpInStack returns true for %s"), What), bMoved);
		TestRaisedNothing(*this, *FString::Printf(TEXT("MoveRetargetOpInStack raises nothing for %s"), What), Raised);
		TestTrue(*FString::Printf(TEXT("The stack has the expected order after %s"), What), GetOpNamesInStackOrder(*Controller) == ExpectedOrder);
	};

	TestMove(0, 1, { Ops[1], Ops[0], Ops[2], Ops[3], Ops[4] }, TEXT("a move down by one"));
	TestMove(0, LastIndex, { Ops[0], Ops[2], Ops[3], Ops[4], Ops[1] }, TEXT("a move to the last index"));
	TestMove(LastIndex, 0, { Ops[1], Ops[0], Ops[2], Ops[3], Ops[4] }, TEXT("a move from the last index to the first"));

	// a child op stays parented, directly above its parent, wherever it is moved to and wherever its parent is moved to
	const FName RunIKRigOp = Fixture.FindOpOfType(FIKRetargetRunIKRigOp::StaticStruct());
	const int32 ChildIndex = Controller->AddRetargetOp(FIKRetargetScaleGoalsOp::StaticStruct(), RunIKRigOp);
	if (!TestTrue(TEXT("A child op was added to Run IK Rig"), ChildIndex != INDEX_NONE))
	{
		return false;
	}
	const FName ChildOp = Controller->GetOpName(ChildIndex);
	const int32 NumOpsWithChild = Controller->GetNumRetargetOps();

	auto TestChildStaysWithParent = [this, Controller, RunIKRigOp, ChildOp, NumOpsWithChild](const int32 SourceIndex, const int32 TargetIndex, const TCHAR* What)
	{
		bool bMoved = false;
		const FString Raised = CaptureScriptErrors([&]() { bMoved = Controller->MoveRetargetOpInStack(SourceIndex, TargetIndex); });
		TestTrue(*FString::Printf(TEXT("MoveRetargetOpInStack returns true for %s"), What), bMoved);
		TestRaisedNothing(*this, *FString::Printf(TEXT("MoveRetargetOpInStack raises nothing for %s"), What), Raised);
		TestEqual(*FString::Printf(TEXT("The number of ops is unchanged after %s"), What), Controller->GetNumRetargetOps(), NumOpsWithChild);
		TestEqual(*FString::Printf(TEXT("The child op keeps its parent after %s"), What), Controller->GetParentOpByName(ChildOp), RunIKRigOp);
		TestEqual(*FString::Printf(TEXT("The child op is directly above its parent after %s"), What),
			Controller->GetIndexOfOpByName(ChildOp), Controller->GetIndexOfOpByName(RunIKRigOp) - 1);
	};

	TestChildStaysWithParent(Controller->GetIndexOfOpByName(ChildOp), 0, TEXT("moving the child op to the top"));
	TestChildStaysWithParent(Controller->GetIndexOfOpByName(RunIKRigOp), 0, TEXT("moving the parent op to the top"));
	TestChildStaysWithParent(Controller->GetIndexOfOpByName(RunIKRigOp), NumOpsWithChild - 1, TEXT("moving the parent op to the bottom"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterControllerAutoMapNoMappingOpTest, "Animation.IKRig.Scripting.Retargeter.AutoMapChainsRefusesWithNoMappingOp", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargeterControllerAutoMapNoMappingOpTest, "Animation.IKRig.Scripting.Retargeter.AutoMapChainsRefusesWithNoMappingOp", TEXT("[Retargeting]"))

bool FIKRetargeterControllerAutoMapNoMappingOpTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	// a new retargeter has no ops, so nothing can be mapped: the error says how to get an op that maps chains
	FTestRetargeter EmptyStack;
	if (!TestNotNull(TEXT("Retargeter controller"), EmptyStack.Controller))
	{
		return false;
	}
	FString Raised = CaptureScriptErrors([&]() { EmptyStack.Controller->AutoMapChains(EAutoMapChainType::Exact, true); });
	TestTrue(TEXT("AutoMapChains raises on a stack with no ops"), Raised.Contains(TEXT("AutoMapChains")) && Raised.Contains(TEXT("AddDefaultOps")));
	TestEqual(TEXT("AutoMapChains adds no ops"), EmptyStack.Controller->GetNumRetargetOps(), 0);

	// a stack whose only op has no chain map is refused the same way
	FTestRetargeter NoChainMapStack;
	if (!TestNotNull(TEXT("Retargeter controller"), NoChainMapStack.Controller))
	{
		return false;
	}
	NoChainMapStack.Controller->AddRetargetOp(FIKRetargetPelvisMotionOp::StaticStruct());
	const TArray<FName> OpsBefore = GetOpNamesInStackOrder(*NoChainMapStack.Controller);
	Raised = CaptureScriptErrors([&]() { NoChainMapStack.Controller->AutoMapChains(EAutoMapChainType::Fuzzy, true); });
	TestTrue(TEXT("AutoMapChains raises when no op has a chain map"), Raised.Contains(TEXT("AutoMapChains")) && Raised.Contains(TEXT("AddDefaultOps")));
	TestTrue(TEXT("AutoMapChains leaves a stack with no chain map unchanged"), GetOpNamesInStackOrder(*NoChainMapStack.Controller) == OpsBefore);

	// naming an op that does not exist, or one that has no chain map, is refused and leaves every chain map as it was
	FRetargeterWithChains Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller))
	{
		return false;
	}
	const FName FKChainsOp = Fixture.FindOpOfType(FIKRetargetFKChainsOp::StaticStruct());
	const FName PelvisOp = Fixture.FindOpOfType(FIKRetargetPelvisMotionOp::StaticStruct());
	if (!TestFalse(TEXT("The stack has an FK Chains op"), FKChainsOp.IsNone()) || !TestFalse(TEXT("The stack has a Pelvis Motion op"), PelvisOp.IsNone()))
	{
		return false;
	}
	Controller->AutoMapChains(EAutoMapChainType::Clear, true, FKChainsOp);
	Controller->SetSourceChain(TEXT("Spine"), TEXT("Spine"), FKChainsOp);
	const TMap<FName, FName> ChainMapBefore = Controller->GetChainMap(FKChainsOp);

	for (const FName BadOp : { FName(TEXT("NoSuchOp")), PelvisOp })
	{
		Raised = CaptureScriptErrors([&]() { Controller->AutoMapChains(EAutoMapChainType::Exact, true, BadOp); });
		TestTrue(*FString::Printf(TEXT("AutoMapChains raises for %s"), *BadOp.ToString()), Raised.Contains(TEXT("AutoMapChains")) && Raised.Contains(BadOp.ToString()));
		TestTrue(*FString::Printf(TEXT("AutoMapChains for %s leaves the chain map unchanged"), *BadOp.ToString()), Controller->GetChainMap(FKChainsOp).OrderIndependentCompareEqual(ChainMapBefore));
	}

	// with an op that maps chains, auto mapping works and raises nothing
	Raised = CaptureScriptErrors([&]() { Controller->AutoMapChains(EAutoMapChainType::Exact, true); });
	TestRaisedNothing(*this, TEXT("AutoMapChains raises nothing when an op has a chain map"), Raised);
	TestEqual(TEXT("AutoMapChains maps the leg"), Controller->GetSourceChain(TEXT("Leg"), FKChainsOp), FName(TEXT("Leg")));

	return true;
}

namespace UE::IKRigEditor::Tests::RetargeterInvalidInput
{
	// A refusal logs "<Function>: <reason>" for native callers and raises the same text. Registered as expected so the tests also pass where
	// log warnings are errors. The patterns also apply to the text of a failed assertion, so do not quote a raised message in one.
	inline void ExpectInvalidInputWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] =
		{
			TEXT("AddRetargetOp: "), TEXT("RemoveRetargetOp: "), TEXT("SetOpName: "), TEXT("GetOpName: "), TEXT("SetParentOpByName: "),
			TEXT("GetParentOpByName: "), TEXT("RunOpInitialSetup: "), TEXT("SetRetargetOpEnabled: "), TEXT("GetRetargetOpEnabled: "),
			TEXT("GetOpController: "), TEXT("SetSourceChain: "), TEXT("GetSourceChain: "), TEXT("ResetChainSettingsToDefault: "),
			TEXT("GetTargetIKRigForOp: "), TEXT("RemoveRetargetPose: "), TEXT("DuplicateRetargetPose: "), TEXT("RenameRetargetPose: "),
			TEXT("SetCurrentRetargetPose: "), TEXT("ResetRetargetPose: "), TEXT("DuplicateRetargetOverrideSet: "), TEXT("RemoveRetargetOverrideSet: "),
			TEXT("RenameRetargetOverrideSet: "), TEXT("SetParentOverrideSet: "), TEXT("GetParentOverrideSet: "),
			// what the old code logged for some of the same calls
			TEXT("Op not added. It is a singleton"), TEXT("Retarget Op not removed"), TEXT("Retarget op not found"), TEXT("Invalid retarget op index"),
			TEXT("Retarget Op initial setup skipped"), TEXT("Trying to duplicate pose"), TEXT("Trying to rename"), TEXT("Trying to set current pose"),
		};
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	inline int32 GetUndoQueueLength()
	{
		return GEditor && GEditor->Trans ? GEditor->Trans->GetQueueLength() : 0;
	}

	// every property of the retargeter as text, to tell that a refusal changed nothing
	inline FString DescribeRetargeter(const UIKRetargeter& InRetargeter)
	{
		FString Description;
		for (TFieldIterator<FProperty> PropertyIt(UIKRetargeter::StaticClass()); PropertyIt; ++PropertyIt)
		{
			Description += PropertyIt->GetName() + TEXT("=");
			PropertyIt->ExportTextItem_InContainer(Description, &InRetargeter, nullptr, nullptr, PPF_None);
			Description += TEXT("\n");
		}
		return Description;
	}

	// the name of the first op of the given type in the stack
	inline FName FindOpName(const UIKRetargeterController& InController, const UScriptStruct* InOpType)
	{
		for (int32 OpIndex = 0; OpIndex < InController.GetNumRetargetOps(); ++OpIndex)
		{
			const FIKRetargetOpBase* Op = InController.GetRetargetOpByIndex(OpIndex);
			if (Op && Op->GetType() == InOpType)
			{
				return Op->GetName();
			}
		}
		return NAME_None;
	}

	// A retargeter in a package and transactional, like an asset, so a refusal that marked it as modified would dirty the package and leave an
	// undo entry. Both characters have a Spine and a Leg chain, mapped by the default op stack. The target has a second retarget pose,
	// ExtraPose, and there are two override sets, SetA and SetB.
	struct FInvalidInputRetargeter
	{
		FTestCharacter Source;
		FTestCharacter Target;
		TStrongObjectPtr<UIKRetargeter> Retargeter;
		UIKRetargeterController* Controller = nullptr;

		FInvalidInputRetargeter()
		{
			for (FTestCharacter* Character : { &Source, &Target })
			{
				if (Character->RigController)
				{
					Character->RigController->AddRetargetChain(TEXT("Spine"), TEXT("Spine"), TEXT("Head"), NAME_None);
					Character->RigController->AddRetargetChain(TEXT("Leg"), TEXT("Thigh"), TEXT("Foot"), NAME_None);
				}
			}

			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/IKRetargeterInvalidInputTest_%s"), *FGuid::NewGuid().ToString()));
			Retargeter.Reset(NewObject<UIKRetargeter>(Package, TEXT("RTG_InvalidInput"), RF_Public | RF_Transactional));
			Controller = UIKRetargeterController::GetController(Retargeter.Get());
			if (!Controller)
			{
				return;
			}
			Controller->SetIKRig(ERetargetSourceOrTarget::Source, Source.IKRig.Get());
			Controller->SetIKRig(ERetargetSourceOrTarget::Target, Target.IKRig.Get());
			Controller->AddDefaultOps();
			Controller->CreateRetargetPose(TEXT("ExtraPose"), ERetargetSourceOrTarget::Target);
			Controller->SetCurrentRetargetPose(UIKRetargeter::GetDefaultPoseName(), ERetargetSourceOrTarget::Target);
			Controller->AddNewRetargetOverrideSet(TEXT("SetA"));
			Controller->AddNewRetargetOverrideSet(TEXT("SetB"));
			Package->SetDirtyFlag(false);
		}
	};

	// A call a script makes with bad input. Call returns true if the function returned the value it returns when it refuses.
	struct FRefusedCall
	{
		FString Label;
		const TCHAR* Function;
		FString Reason;
		TFunction<bool()> Call;
	};

	// Each call raises a script error that names the function and the reason, returns what the function returns when it refuses, and leaves
	// the retargeter as it was: no property changed, not marked as modified, no undo entry.
	inline void TestRefusals(FAutomationTestBase& Test, const UIKRetargeter& InRetargeter, const TArray<FRefusedCall>& InCalls)
	{
		UPackage* Package = InRetargeter.GetPackage();
		for (const FRefusedCall& RefusedCall : InCalls)
		{
			const FString Before = DescribeRetargeter(InRetargeter);
			const int32 VersionBefore = InRetargeter.GetVersion();
			const int32 UndoBefore = GetUndoQueueLength();
			if (Package)
			{
				Package->SetDirtyFlag(false);
			}

			bool bReturnedRefusal = false;
			const FString Raised = CaptureScriptErrors([&RefusedCall, &bReturnedRefusal]() { bReturnedRefusal = RefusedCall.Call(); });
			const bool bNamesFunctionAndReason = Raised.Contains(FString(RefusedCall.Function) + TEXT(": ")) && Raised.Contains(RefusedCall.Reason);
			Test.TestTrue(*FString::Printf(TEXT("%s raises a script error that names %s and says why"), *RefusedCall.Label, RefusedCall.Function), bNamesFunctionAndReason);
			if (!bNamesFunctionAndReason)
			{
				Test.AddInfo(FString::Printf(TEXT("%s raised: [%s]"), *RefusedCall.Label, *Raised));
			}
			Test.TestTrue(*FString::Printf(TEXT("%s returns what it returns when it refuses"), *RefusedCall.Label), bReturnedRefusal);
			Test.TestTrue(*FString::Printf(TEXT("%s leaves the retargeter as it was"), *RefusedCall.Label), DescribeRetargeter(InRetargeter) == Before);
			Test.TestEqual(*FString::Printf(TEXT("%s does not re-initialize the retargeter"), *RefusedCall.Label), InRetargeter.GetVersion(), VersionBefore);
			Test.TestFalse(*FString::Printf(TEXT("%s does not mark the retargeter as modified"), *RefusedCall.Label), Package && Package->IsDirty());
			Test.TestEqual(*FString::Printf(TEXT("%s adds no undo entry"), *RefusedCall.Label), GetUndoQueueLength(), UndoBefore);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterAddOpUnknownAndDuplicateTest, "Animation.IKRig.Scripting.Retargeter.AddRetargetOpUnknownAndDuplicateRaiseDistinctErrors", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargeterAddOpUnknownAndDuplicateTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::RetargeterInvalidInput;
	ExpectRefusalWarnings(*this);
	ExpectInvalidInputWarnings(*this);

	FInvalidInputRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	const UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}
	const FString CurveRemapPath = FIKRetargetCurveRemapOp::StaticStruct()->GetPathName();
	TestFalse(TEXT("The default op stack has a Remap Curves op"), FindOpName(*Controller, FIKRetargetCurveRemapOp::StaticStruct()).IsNone());

	// a type that does not exist, and a second op of a type the stack holds only one of, are refused with different reasons
	const TArray<FRefusedCall> Calls =
	{
		{ TEXT("AddRetargetOp with an unknown type"), TEXT("AddRetargetOp"), TEXT("Specified retarget op type was not found, /Script/IKRig.NoSuchOp"),
			[Controller]() { return Controller->AddRetargetOp(FString(TEXT("/Script/IKRig.NoSuchOp"))) == INDEX_NONE; } },
		{ TEXT("AddRetargetOp with a second Remap Curves op"), TEXT("AddRetargetOp"), TEXT("IKRetargetCurveRemapOp is a singleton and the stack already has one"),
			[Controller, CurveRemapPath]() { return Controller->AddRetargetOp(CurveRemapPath) == INDEX_NONE; } },
	};
	TestRefusals(*this, *Retargeter, Calls);

	// the two errors are told apart: the unknown type is not called a singleton, and the singleton is not called unknown
	const FString UnknownRaised = CaptureScriptErrors([Controller]() { Controller->AddRetargetOp(FString(TEXT("/Script/IKRig.NoSuchOp"))); });
	const FString SingletonRaised = CaptureScriptErrors([Controller, CurveRemapPath]() { Controller->AddRetargetOp(CurveRemapPath); });
	TestFalse(TEXT("The unknown type's error does not call it a singleton"), UnknownRaised.Contains(TEXT("singleton")));
	TestFalse(TEXT("The singleton's error does not say the type was not found"), SingletonRaised.Contains(TEXT("not found")));
	TestTrue(TEXT("The two errors differ"), !UnknownRaised.IsEmpty() && !SingletonRaised.IsEmpty() && UnknownRaised != SingletonRaised);

	// a singleton type the stack does not have yet is still added, once
	int32 NewIndex = INDEX_NONE;
	const FString Raised = CaptureScriptErrors([Controller, &NewIndex]() { NewIndex = Controller->AddRetargetOp(FIKRetargetCopyBasePoseOp::StaticStruct()->GetPathName()); });
	TestRaisedNothing(*this, TEXT("Adding a singleton op the stack does not have raises nothing"), Raised);
	TestTrue(TEXT("Adding a singleton op the stack does not have adds it"), NewIndex != INDEX_NONE);

	// AddDefaultOps on a stack that already has its singleton ops adds the others and raises nothing
	const int32 NumOpsBefore = Controller->GetNumRetargetOps();
	const FString DefaultOpsRaised = CaptureScriptErrors([Controller]() { Controller->AddDefaultOps(); });
	TestRaisedNothing(*this, TEXT("AddDefaultOps on a stack that has a Remap Curves op raises nothing"), DefaultOpsRaised);
	TestTrue(TEXT("AddDefaultOps adds the ops that are not singletons"), Controller->GetNumRetargetOps() > NumOpsBefore);
	int32 NumCurveRemapOps = 0;
	for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
	{
		const FIKRetargetOpBase* Op = Controller->GetRetargetOpByIndex(OpIndex);
		NumCurveRemapOps += Op && Op->GetType() == FIKRetargetCurveRemapOp::StaticStruct() ? 1 : 0;
	}
	TestEqual(TEXT("The stack still has one Remap Curves op"), NumCurveRemapOps, 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterInvalidInputRaisesTest, "Animation.IKRig.Scripting.Retargeter.InvalidInputRaises", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargeterInvalidInputRaisesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::RetargeterInvalidInput;
	ExpectRefusalWarnings(*this);
	ExpectInvalidInputWarnings(*this);

	FInvalidInputRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	const UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}
	const FName FKChains = FindOpName(*Controller, FIKRetargetFKChainsOp::StaticStruct());
	const FName PelvisMotion = FindOpName(*Controller, FIKRetargetPelvisMotionOp::StaticStruct());
	const FName RunIKRig = FindOpName(*Controller, FIKRetargetRunIKRigOp::StaticStruct());
	TestFalse(TEXT("The default op stack has the ops the test uses"), FKChains.IsNone() || PelvisMotion.IsNone() || RunIKRig.IsNone());
	const int32 NumOps = Controller->GetNumRetargetOps();
	const FName DefaultPose = UIKRetargeter::GetDefaultPoseName();
	const ERetargetSourceOrTarget Target = ERetargetSourceOrTarget::Target;
	const FName NoOp = TEXT("NoSuchOp");
	const FName NoPose = TEXT("NoSuchPose");
	const FName NoSet = TEXT("NoSuchSet");
	const FString BadIndex = FString::Printf(TEXT("Op index 99 is out of range. The stack has %d ops."), NumOps);
	const TCHAR* const UnknownOp = TEXT("Op does not exist: NoSuchOp");
	const TCHAR* const UnknownPose = TEXT("Retarget pose does not exist: NoSuchPose");
	const TCHAR* const UnknownSet = TEXT("Override set does not exist: NoSuchSet");

	const TArray<FRefusedCall> Calls =
	{
		// ops
		{ TEXT("AddRetargetOp with no type"), TEXT("AddRetargetOp"), TEXT("No op type was given"),
			[Controller]() { return Controller->AddRetargetOp(static_cast<const UScriptStruct*>(nullptr)) == INDEX_NONE; } },
		{ TEXT("RemoveRetargetOp with no op at the index"), TEXT("RemoveRetargetOp"), BadIndex, [Controller]() { return !Controller->RemoveRetargetOp(99); } },
		{ TEXT("SetOpName with no op at the index"), TEXT("SetOpName"), BadIndex, [Controller]() { return Controller->SetOpName(TEXT("Renamed"), 99).IsNone(); } },
		{ TEXT("GetOpName with no op at the index"), TEXT("GetOpName"), BadIndex, [Controller]() { return Controller->GetOpName(99).IsNone(); } },
		{ TEXT("SetParentOpByName with an unknown child op"), TEXT("SetParentOpByName"), UnknownOp, [Controller, NoOp, RunIKRig]() { return !Controller->SetParentOpByName(NoOp, RunIKRig); } },
		{ TEXT("SetParentOpByName with an unknown parent op"), TEXT("SetParentOpByName"), UnknownOp, [Controller, NoOp, FKChains]() { return !Controller->SetParentOpByName(FKChains, NoOp); } },
		{ TEXT("SetParentOpByName with a parent of the wrong type"), TEXT("SetParentOpByName"), FString::Printf(TEXT("%s cannot be a child of %s"), *FKChains.ToString(), *PelvisMotion.ToString()),
			[Controller, FKChains, PelvisMotion]() { return !Controller->SetParentOpByName(FKChains, PelvisMotion); } },
		{ TEXT("GetParentOpByName with an unknown op"), TEXT("GetParentOpByName"), UnknownOp, [Controller, NoOp]() { return Controller->GetParentOpByName(NoOp).IsNone(); } },
		{ TEXT("RunOpInitialSetup with no op at the index"), TEXT("RunOpInitialSetup"), BadIndex, [Controller]() { Controller->RunOpInitialSetup(99); return true; } },
		{ TEXT("SetRetargetOpEnabled with no op at the index"), TEXT("SetRetargetOpEnabled"), BadIndex, [Controller]() { return !Controller->SetRetargetOpEnabled(99, false); } },
		{ TEXT("GetRetargetOpEnabled with no op at the index"), TEXT("GetRetargetOpEnabled"), BadIndex, [Controller]() { return !Controller->GetRetargetOpEnabled(99); } },
		{ TEXT("GetOpController with no op at the index"), TEXT("GetOpController"), BadIndex, [Controller]() { return Controller->GetOpController(99) == nullptr; } },

		// chain mapping
		{ TEXT("SetSourceChain with a target chain no op maps"), TEXT("SetSourceChain"), TEXT("No op has a chain mapping with the target chain NoSuchChain"),
			[Controller]() { return !Controller->SetSourceChain(TEXT("Spine"), TEXT("NoSuchChain")); } },
		{ TEXT("SetSourceChain with an unknown op"), TEXT("SetSourceChain"), UnknownOp, [Controller, NoOp]() { return !Controller->SetSourceChain(TEXT("Spine"), TEXT("Spine"), NoOp); } },
		{ TEXT("SetSourceChain with an op that maps no chains"), TEXT("SetSourceChain"), FString::Printf(TEXT("Op %s has no chain mapping with the target chain Spine"), *PelvisMotion.ToString()),
			[Controller, PelvisMotion]() { return !Controller->SetSourceChain(TEXT("Spine"), TEXT("Spine"), PelvisMotion); } },
		{ TEXT("GetSourceChain with a target chain no op maps"), TEXT("GetSourceChain"), TEXT("No op has a chain mapping with the target chain NoSuchChain"),
			[Controller]() { return Controller->GetSourceChain(TEXT("NoSuchChain")).IsNone(); } },
		{ TEXT("GetSourceChain with an unknown op"), TEXT("GetSourceChain"), UnknownOp, [Controller, NoOp]() { return Controller->GetSourceChain(TEXT("Spine"), NoOp).IsNone(); } },
		{ TEXT("ResetChainSettingsToDefault with an unknown op"), TEXT("ResetChainSettingsToDefault"), UnknownOp, [Controller, NoOp]() { Controller->ResetChainSettingsToDefault(TEXT("Spine"), NoOp); return true; } },
		{ TEXT("GetTargetIKRigForOp with an unknown op"), TEXT("GetTargetIKRigForOp"), UnknownOp, [Controller, NoOp]() { return Controller->GetTargetIKRigForOp(NoOp) == nullptr; } },

		// retarget poses
		{ TEXT("RemoveRetargetPose with the default pose"), TEXT("RemoveRetargetPose"), TEXT("cannot be removed"), [Controller, DefaultPose, Target]() { return !Controller->RemoveRetargetPose(DefaultPose, Target); } },
		{ TEXT("RemoveRetargetPose with an unknown pose"), TEXT("RemoveRetargetPose"), UnknownPose, [Controller, NoPose, Target]() { return !Controller->RemoveRetargetPose(NoPose, Target); } },
		{ TEXT("DuplicateRetargetPose with an unknown pose"), TEXT("DuplicateRetargetPose"), UnknownPose, [Controller, NoPose, Target]() { return Controller->DuplicateRetargetPose(NoPose, TEXT("Copy"), Target).IsNone(); } },
		{ TEXT("RenameRetargetPose with an unknown pose"), TEXT("RenameRetargetPose"), UnknownPose, [Controller, NoPose, Target]() { return !Controller->RenameRetargetPose(NoPose, TEXT("Renamed"), Target); } },
		{ TEXT("RenameRetargetPose with the default pose"), TEXT("RenameRetargetPose"), TEXT("cannot be renamed"), [Controller, DefaultPose, Target]() { return !Controller->RenameRetargetPose(DefaultPose, TEXT("Renamed"), Target); } },
		{ TEXT("SetCurrentRetargetPose with an unknown pose"), TEXT("SetCurrentRetargetPose"), UnknownPose, [Controller, NoPose, Target]() { return !Controller->SetCurrentRetargetPose(NoPose, Target); } },
		{ TEXT("ResetRetargetPose with an unknown pose"), TEXT("ResetRetargetPose"), UnknownPose, [Controller, NoPose, Target]() { Controller->ResetRetargetPose(NoPose, TArray<FName>(), Target); return true; } },

		// override sets
		{ TEXT("DuplicateRetargetOverrideSet with an unknown set"), TEXT("DuplicateRetargetOverrideSet"), UnknownSet, [Controller, NoSet]() { return Controller->DuplicateRetargetOverrideSet(NoSet).IsNone(); } },
		{ TEXT("RemoveRetargetOverrideSet with an unknown set"), TEXT("RemoveRetargetOverrideSet"), UnknownSet, [Controller, NoSet]() { return !Controller->RemoveRetargetOverrideSet(NoSet); } },
		{ TEXT("RenameRetargetOverrideSet with an unknown set"), TEXT("RenameRetargetOverrideSet"), UnknownSet, [Controller, NoSet]() { return !Controller->RenameRetargetOverrideSet(NoSet, TEXT("Renamed")); } },
		{ TEXT("RenameRetargetOverrideSet to no name"), TEXT("RenameRetargetOverrideSet"), TEXT("is not a valid name"), [Controller]() { return !Controller->RenameRetargetOverrideSet(TEXT("SetA"), NAME_None); } },
		{ TEXT("RenameRetargetOverrideSet to the name of another set"), TEXT("RenameRetargetOverrideSet"), TEXT("An override set named SetB already exists"),
			[Controller]() { return !Controller->RenameRetargetOverrideSet(TEXT("SetA"), TEXT("SetB")); } },
		{ TEXT("SetParentOverrideSet with the set as its own parent"), TEXT("SetParentOverrideSet"), TEXT("An override set cannot be its own parent: SetA"),
			[Controller]() { return !Controller->SetParentOverrideSet(TEXT("SetA"), TEXT("SetA")); } },
		{ TEXT("SetParentOverrideSet with an unknown set"), TEXT("SetParentOverrideSet"), UnknownSet, [Controller, NoSet]() { return !Controller->SetParentOverrideSet(NoSet, TEXT("SetA")); } },
		{ TEXT("SetParentOverrideSet with an unknown parent"), TEXT("SetParentOverrideSet"), TEXT("Parent override set does not exist: NoSuchSet"),
			[Controller, NoSet]() { return !Controller->SetParentOverrideSet(TEXT("SetA"), NoSet); } },
		{ TEXT("GetParentOverrideSet with an unknown set"), TEXT("GetParentOverrideSet"), UnknownSet, [Controller, NoSet]() { return Controller->GetParentOverrideSet(NoSet).IsNone(); } },
	};
	TestRefusals(*this, *Retargeter, Calls);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterValidInputSucceedsTest, "Animation.IKRig.Scripting.Retargeter.ValidInputStillSucceeds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargeterValidInputSucceedsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::RetargeterInvalidInput;
	ExpectRefusalWarnings(*this);
	ExpectInvalidInputWarnings(*this);

	FInvalidInputRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}
	const ERetargetSourceOrTarget Target = ERetargetSourceOrTarget::Target;

	// every call below is made the way a script makes it, and none of them raises
	FString Raised;
	auto Call = [&Raised](TFunction<void()>&& InCall)
	{
		Raised += CaptureScriptErrors(MoveTemp(InCall));
	};

	// ops
	int32 PinIndex = INDEX_NONE;
	Call([&]() { PinIndex = Controller->AddRetargetOp(FIKRetargetPinBoneOp::StaticStruct()); });
	TestTrue(TEXT("AddRetargetOp adds an op"), PinIndex != INDEX_NONE);
	FName Name;
	Call([&]() { Name = Controller->SetOpName(TEXT("MyPin"), PinIndex); });
	TestEqual(TEXT("SetOpName renames it"), Name, FName(TEXT("MyPin")));
	Call([&]() { Name = Controller->GetOpName(PinIndex); });
	TestEqual(TEXT("GetOpName reads it back"), Name, FName(TEXT("MyPin")));
	bool bResult = false;
	Call([&]() { bResult = Controller->SetRetargetOpEnabled(PinIndex, false); });
	TestTrue(TEXT("SetRetargetOpEnabled disables it"), bResult);
	Call([&]() { bResult = Controller->GetRetargetOpEnabled(PinIndex); });
	TestFalse(TEXT("GetRetargetOpEnabled reads it back"), bResult);
	UIKRetargetOpControllerBase* OpController = nullptr;
	Call([&]() { OpController = Controller->GetOpController(PinIndex); });
	TestNotNull(TEXT("GetOpController returns the op's controller"), OpController);
	Call([&]() { Controller->RunOpInitialSetup(PinIndex); });
	Call([&]() { Name = Controller->GetParentOpByName(TEXT("MyPin")); });
	TestTrue(TEXT("GetParentOpByName says an op with no parent has none"), Name.IsNone());
	Call([&]() { bResult = Controller->RemoveRetargetOp(PinIndex); });
	TestTrue(TEXT("RemoveRetargetOp removes it"), bResult);

	// an op under a parent of the type it needs
	const FName RunIKRig = FindOpName(*Controller, FIKRetargetRunIKRigOp::StaticStruct());
	int32 IKChainsIndex = INDEX_NONE;
	Call([&]() { IKChainsIndex = Controller->AddRetargetOp(FIKRetargetIKChainsOp::StaticStruct(), RunIKRig); });
	const FName IKChains = Controller->GetOpName(IKChainsIndex);
	TestEqual(TEXT("The op starts under the first Run IK Rig op"), Controller->GetParentOpByName(IKChains), RunIKRig);
	const FName OtherRunIKRig = Controller->GetOpName(Controller->AddRetargetOp(FIKRetargetRunIKRigOp::StaticStruct()));
	Call([&]() { bResult = Controller->SetParentOpByName(IKChains, OtherRunIKRig); });
	TestTrue(TEXT("SetParentOpByName parents an op to another op of the type it needs"), bResult);
	Call([&]() { Name = Controller->GetParentOpByName(IKChains); });
	TestEqual(TEXT("GetParentOpByName reads the new parent back"), Name, OtherRunIKRig);
	Controller->SetParentOpByName(IKChains, RunIKRig);

	// chain mapping
	const FName FKChains = FindOpName(*Controller, FIKRetargetFKChainsOp::StaticStruct());
	Call([&]() { bResult = Controller->SetSourceChain(TEXT("Leg"), TEXT("Spine"), FKChains); });
	TestTrue(TEXT("SetSourceChain maps a target chain"), bResult);
	Call([&]() { Name = Controller->GetSourceChain(TEXT("Spine"), FKChains); });
	TestEqual(TEXT("GetSourceChain reads it back"), Name, FName(TEXT("Leg")));
	Call([&]() { bResult = Controller->SetSourceChain(TEXT("Spine"), TEXT("Spine")); });
	TestTrue(TEXT("SetSourceChain maps a target chain in every op that maps it"), bResult);
	Call([&]() { Name = Controller->GetSourceChain(TEXT("Spine")); });
	TestEqual(TEXT("GetSourceChain reads it back from the first op that maps it"), Name, FName(TEXT("Spine")));
	Call([&]() { Controller->ResetChainSettingsToDefault(TEXT("Spine"), FKChains); });
	const UIKRigDefinition* TargetRig = nullptr;
	Call([&]() { TargetRig = Controller->GetTargetIKRigForOp(FKChains); });
	TestTrue(TEXT("GetTargetIKRigForOp returns the target IK Rig"), TargetRig == Fixture.Target.IKRig.Get());

	// retarget poses
	Call([&]() { Name = Controller->DuplicateRetargetPose(TEXT("ExtraPose"), TEXT("CopiedPose"), Target); });
	TestEqual(TEXT("DuplicateRetargetPose copies a pose"), Name, FName(TEXT("CopiedPose")));
	Call([&]() { bResult = Controller->RenameRetargetPose(TEXT("CopiedPose"), TEXT("RenamedPose"), Target); });
	TestTrue(TEXT("RenameRetargetPose renames it"), bResult);
	Call([&]() { bResult = Controller->SetCurrentRetargetPose(TEXT("RenamedPose"), Target); });
	TestTrue(TEXT("SetCurrentRetargetPose makes it current"), bResult);
	Call([&]() { Controller->ResetRetargetPose(TEXT("RenamedPose"), TArray<FName>(), Target); });
	Call([&]() { bResult = Controller->RemoveRetargetPose(TEXT("RenamedPose"), Target); });
	TestTrue(TEXT("RemoveRetargetPose removes it"), bResult);
	TestEqual(TEXT("Removing the current pose makes the default pose current"), Controller->GetCurrentRetargetPoseName(Target), UIKRetargeter::GetDefaultPoseName());

	// override sets
	Call([&]() { Name = Controller->DuplicateRetargetOverrideSet(TEXT("SetA")); });
	TestFalse(TEXT("DuplicateRetargetOverrideSet copies a set"), Name.IsNone());
	const FName CopiedSet = Name;
	Call([&]() { bResult = Controller->RenameRetargetOverrideSet(CopiedSet, TEXT("SetC")); });
	TestTrue(TEXT("RenameRetargetOverrideSet renames it"), bResult);
	Call([&]() { bResult = Controller->SetParentOverrideSet(TEXT("SetC"), TEXT("SetB")); });
	TestTrue(TEXT("SetParentOverrideSet parents it"), bResult);
	Call([&]() { Name = Controller->GetParentOverrideSet(TEXT("SetC")); });
	TestEqual(TEXT("GetParentOverrideSet reads it back"), Name, FName(TEXT("SetB")));
	Call([&]() { bResult = Controller->SetParentOverrideSet(TEXT("SetC"), NAME_None); });
	TestTrue(TEXT("SetParentOverrideSet with None unparents it"), bResult);
	Call([&]() { bResult = Controller->RemoveRetargetOverrideSet(TEXT("SetC")); });
	TestTrue(TEXT("RemoveRetargetOverrideSet removes it"), bResult);

	TestRaisedNothing(*this, TEXT("Calls with good input raise nothing"), Raised);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterVariableContainerTypeTest, "Animation.IKRig.Scripting.Retargeter.VariableContainerType", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargeterVariableContainerTypeTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::RetargeterInvalidInput;
	ExpectRefusalWarnings(*this);
	ExpectInvalidInputWarnings(*this);
	AddExpectedMessagePlain(TEXT("SetVariableContainerType: "), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

	FInvalidInputRetargeter Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	const UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}

	// a bool, a name and a float variable, each holding one value
	const FName Flags = Controller->AddNewVariable(TEXT("Flags"));
	const FName Names = Controller->AddNewVariable(TEXT("Names"));
	const FName Weights = Controller->AddNewVariable(TEXT("Weights"));
	TestTrue(TEXT("Flags is a bool"), Controller->SetVariableValueType(Flags, EPropertyBagPropertyType::Bool));
	TestTrue(TEXT("Names is a name"), Controller->SetVariableValueType(Names, EPropertyBagPropertyType::Name));
	TestTrue(TEXT("Weights is a float"), Controller->GetVariableValueType(Weights) == EPropertyBagPropertyType::Float);

	// a container the variable cannot be, or a call that does not say what it needs, is refused and changes nothing
	const TArray<FRefusedCall> Calls =
	{
		{ TEXT("SetVariableContainerType with an unknown variable"), TEXT("SetVariableContainerType"), TEXT("Variable does not exist: NoSuchVariable"),
			[Controller]() { return !Controller->SetVariableContainerType(TEXT("NoSuchVariable"), EPropertyBagContainerType::Array); } },
		{ TEXT("SetVariableContainerType with Count"), TEXT("SetVariableContainerType"), TEXT("is not a container type"),
			[Controller, Flags]() { return !Controller->SetVariableContainerType(Flags, EPropertyBagContainerType::Count); } },
		{ TEXT("SetVariableContainerType making a set of bools"), TEXT("SetVariableContainerType"), TEXT("can be hashed"),
			[Controller, Flags]() { return !Controller->SetVariableContainerType(Flags, EPropertyBagContainerType::Set); } },
		{ TEXT("SetVariableContainerType making a map with no key type"), TEXT("SetVariableContainerType"), TEXT("needs a key type"),
			[Controller, Weights]() { return !Controller->SetVariableContainerType(Weights, EPropertyBagContainerType::Map, EPropertyBagPropertyType::None); } },
		{ TEXT("SetVariableContainerType making a map with bool keys"), TEXT("SetVariableContainerType"), TEXT("can be hashed"),
			[Controller, Weights]() { return !Controller->SetVariableContainerType(Weights, EPropertyBagContainerType::Map, EPropertyBagPropertyType::Bool); } },
		{ TEXT("SetVariableContainerType making a map with enum keys and no enum"), TEXT("SetVariableContainerType"), TEXT("to complete its type"),
			[Controller, Weights]() { return !Controller->SetVariableContainerType(Weights, EPropertyBagContainerType::Map, EPropertyBagPropertyType::Enum); } },
		{ TEXT("SetVariableContainerType making a map with name keys and a key type object"), TEXT("SetVariableContainerType"), TEXT("takes no type object"),
			[Controller, Weights]() { return !Controller->SetVariableContainerType(Weights, EPropertyBagContainerType::Map, EPropertyBagPropertyType::Name, UIKRigDefinition::StaticClass()); } },
		{ TEXT("SetVariableContainerType making an array with a key type object"), TEXT("SetVariableContainerType"), TEXT("Only a Map takes a key type object"),
			[Controller, Flags]() { return !Controller->SetVariableContainerType(Flags, EPropertyBagContainerType::Array, EPropertyBagPropertyType::Enum, StaticEnum<EPropertyBagPropertyType>()); } },
	};
	TestRefusals(*this, *Retargeter, Calls);

	FString Raised;
	auto Call = [&Raised](TFunction<void()>&& InCall)
	{
		Raised += CaptureScriptErrors(MoveTemp(InCall));
	};
	bool bResult = false;

	// an array of bools, which takes and reads back an array default value
	Call([&]() { bResult = Controller->SetVariableContainerType(Flags, EPropertyBagContainerType::Array); });
	TestTrue(TEXT("SetVariableContainerType makes an array"), bResult);
	const FArrayProperty* FlagsArray = CastField<FArrayProperty>(Controller->GetVariableProperty(Flags));
	TestTrue(TEXT("The variable is an array of bools"), FlagsArray && FlagsArray->Inner && FlagsArray->Inner->IsA<FBoolProperty>());
	TestTrue(TEXT("The array keeps the variable's value type"), Controller->GetVariableValueType(Flags) == EPropertyBagPropertyType::Bool);
	Call([&]() { bResult = Controller->SetVariableDefaultValue(Flags, TEXT("(True,False,True)")); });
	TestTrue(TEXT("The array takes an array default value"), bResult);
	TestTrue(TEXT("The array default value reads back"), Controller->GetVariableDefaultValue(Flags) == TEXT("(True,False,True)"));

	// a set of names
	Call([&]() { bResult = Controller->SetVariableContainerType(Names, EPropertyBagContainerType::Set); });
	TestTrue(TEXT("SetVariableContainerType makes a set"), bResult);
	const FSetProperty* NamesSet = CastField<FSetProperty>(Controller->GetVariableProperty(Names));
	TestTrue(TEXT("The variable is a set of names"), NamesSet && NamesSet->ElementProp && NamesSet->ElementProp->IsA<FNameProperty>());

	// a map of floats by name
	Call([&]() { bResult = Controller->SetVariableContainerType(Weights, EPropertyBagContainerType::Map); });
	TestTrue(TEXT("SetVariableContainerType makes a map"), bResult);
	const FMapProperty* WeightsMap = CastField<FMapProperty>(Controller->GetVariableProperty(Weights));
	TestTrue(TEXT("The variable is a map of floats by name"), WeightsMap && WeightsMap->KeyProp && WeightsMap->KeyProp->IsA<FNameProperty>()
		&& WeightsMap->ValueProp && WeightsMap->ValueProp->IsA<FFloatProperty>());

	// back to one value
	Call([&]() { bResult = Controller->SetVariableContainerType(Names, EPropertyBagContainerType::None); });
	TestTrue(TEXT("SetVariableContainerType with None makes a single value"), bResult);
	TestTrue(TEXT("The variable is a name again"), CastField<FNameProperty>(Controller->GetVariableProperty(Names)) != nullptr);
	TestRaisedNothing(*this, TEXT("Making containers the variables can be raises nothing"), Raised);

	// the change is one undoable step
	UPackage* Package = Retargeter->GetPackage();
	if (Package)
	{
		Package->SetDirtyFlag(false);
	}
	Controller->SetVariableContainerType(Names, EPropertyBagContainerType::Array);
	TestTrue(TEXT("The variable is an array of names"), CastField<FArrayProperty>(Controller->GetVariableProperty(Names)) != nullptr);
	TestTrue(TEXT("Making an array marks the retargeter as modified"), Package && Package->IsDirty());
	if (GEditor)
	{
		GEditor->UndoTransaction();
	}
	TestTrue(TEXT("Undo makes the variable a single name again"), CastField<FNameProperty>(Controller->GetVariableProperty(Names)) != nullptr);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterNewOverrideSetOrderTest, "Animation.IKRig.Scripting.Retargeter.NewOverrideSetsTakeTheNextPlace", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargeterNewOverrideSetOrderTest, "Animation.IKRig.Scripting.Retargeter.NewOverrideSetsTakeTheNextPlace", TEXT("[Retargeting]"))

bool FIKRetargeterNewOverrideSetOrderTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	FRetargeterWithChains Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	const UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}
	const auto GetOrder = [Retargeter](const FName InSetName)
	{
		const FRetargetOverrideSet* Set = Retargeter->GetOverrideSets().Find(InSetName);
		return Set ? Set->DisplayOrder : INDEX_NONE;
	};

	// a new set comes after the sets at the root, and the first one is at 0, as the sets the controller renumbers are
	const FName First = Controller->AddNewRetargetOverrideSet(TEXT("First"));
	TestEqual(TEXT("The first set is at 0"), GetOrder(First), 0);
	const FName Second = Controller->AddNewRetargetOverrideSet(TEXT("Second"));
	TestEqual(TEXT("The second set is at 1"), GetOrder(Second), 1);

	// a duplicate comes after its siblings: the only child's duplicate is at 1, the child at 0
	const FName Child = Controller->AddNewRetargetOverrideSet(TEXT("Child"));
	TestTrue(TEXT("The child gets its parent"), Controller->SetParentOverrideSet(Child, First));
	const FName ChildCopy = Controller->DuplicateRetargetOverrideSet(Child);
	TestEqual(TEXT("The child's duplicate is under the same parent"), Controller->GetParentOverrideSet(ChildCopy), First);
	TestEqual(TEXT("The child's duplicate comes after it"), GetOrder(ChildCopy), GetOrder(Child) + 1);

	// a set given a parent keeps the order it was added with (after First and Second at the root: 2), and its duplicate comes right after it
	const FName Only = Controller->AddNewRetargetOverrideSet(TEXT("Only"));
	TestTrue(TEXT("The set gets its parent"), Controller->SetParentOverrideSet(Only, Second));
	TestEqual(TEXT("A set alone under its parent keeps the place it was given"), GetOrder(Only), 2);
	const FName OnlyCopy = Controller->DuplicateRetargetOverrideSet(Only);
	TestEqual(TEXT("Its duplicate comes right after it"), GetOrder(OnlyCopy), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterSetPoseByNameTest, "Animation.IKRig.Scripting.Retargeter.RetargetPoseSettersChangeTheNamedPose", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargeterSetPoseByNameTest, "Animation.IKRig.Scripting.Retargeter.RetargetPoseSettersChangeTheNamedPose", TEXT("[Retargeting]"))

bool FIKRetargeterSetPoseByNameTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	FRetargeterWithChains Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller)
	{
		return false;
	}

	// a pose that is not the current one: the setters change it, and an edit made through them persists (GetRetargetPoses gives Python a copy)
	const FName Pose = Controller->CreateRetargetPose(TEXT("Authored"), ERetargetSourceOrTarget::Target);
	Controller->SetCurrentRetargetPose(UIKRetargeter::GetDefaultPoseName(), ERetargetSourceOrTarget::Target);
	const FQuat SpineOffset(FVector::XAxisVector, UE_DOUBLE_HALF_PI);
	const FVector RootOffset(0.0, 0.0, 12.5);
	FString Raised = CaptureScriptErrors([&]()
	{
		TestTrue(TEXT("The spine offset is set in the named pose"), Controller->SetRetargetPoseBoneRotationOffset(Pose, TEXT("Spine"), SpineOffset, ERetargetSourceOrTarget::Target));
		TestTrue(TEXT("The root offset is set in the named pose"), Controller->SetRetargetPoseRootOffset(Pose, RootOffset, ERetargetSourceOrTarget::Target));
	});
	TestRaisedNothing(*this, TEXT("Setting a pose that exists raises nothing"), Raised);
	TestTrue(TEXT("The spine offset persists"), Controller->GetRetargetPoseBoneRotationOffsets(Pose, ERetargetSourceOrTarget::Target).FindRef(TEXT("Spine")).Equals(SpineOffset, UE_KINDA_SMALL_NUMBER));
	TestTrue(TEXT("The root offset persists"), Controller->GetRetargetPoseRootOffset(Pose, ERetargetSourceOrTarget::Target).Equals(RootOffset));
	TestEqual(TEXT("The current pose is still the default pose"), Controller->GetCurrentRetargetPoseName(ERetargetSourceOrTarget::Target), UIKRetargeter::GetDefaultPoseName());
	const TMap<FName, FQuat> DefaultOffsets = Controller->GetRetargetPoseBoneRotationOffsets(UIKRetargeter::GetDefaultPoseName(), ERetargetSourceOrTarget::Target);
	const FQuat* DefaultSpine = DefaultOffsets.Find(TEXT("Spine"));
	TestTrue(TEXT("The default pose is unchanged"), !DefaultSpine || DefaultSpine->Equals(FQuat::Identity));

	// refusals change nothing
	bool bSet = true;
	Raised = CaptureScriptErrors([&]() { bSet = Controller->SetRetargetPoseBoneRotationOffset(TEXT("NoSuchPose"), TEXT("Spine"), FQuat::Identity, ERetargetSourceOrTarget::Target); });
	TestFalse(TEXT("An unknown pose is refused"), bSet);
	TestTrue(TEXT("The refusal names the function"), Raised.Contains(TEXT("SetRetargetPoseBoneRotationOffset")) && Raised.Contains(TEXT("does not exist")));
	bSet = true;
	Raised = CaptureScriptErrors([&]() { bSet = Controller->SetRetargetPoseBoneRotationOffset(Pose, TEXT("NoSuchBone"), FQuat::Identity, ERetargetSourceOrTarget::Target); });
	TestFalse(TEXT("A bone the preview mesh does not have is refused"), bSet);
	TestTrue(TEXT("The refusal names the bone"), Raised.Contains(TEXT("NoSuchBone")));
	bSet = true;
	Raised = CaptureScriptErrors([&]() { bSet = Controller->SetRetargetPoseBoneRotationOffset(Pose, NAME_None, FQuat::Identity, ERetargetSourceOrTarget::Target); });
	TestFalse(TEXT("No bone is refused"), bSet);
	bSet = true;
	Raised = CaptureScriptErrors([&]() { bSet = Controller->SetRetargetPoseRootOffset(Pose, FVector::ZeroVector, ERetargetSourceOrTarget::Source); });
	TestFalse(TEXT("A pose on the other side is refused"), bSet);
	TestTrue(TEXT("The refusal names the function"), Raised.Contains(TEXT("SetRetargetPoseRootOffset")));
	TestTrue(TEXT("The refused calls left the spine offset"), Controller->GetRetargetPoseBoneRotationOffsets(Pose, ERetargetSourceOrTarget::Target).FindRef(TEXT("Spine")).Equals(SpineOffset, UE_KINDA_SMALL_NUMBER));
	TestTrue(TEXT("The refused calls left the root offset"), Controller->GetRetargetPoseRootOffset(Pose, ERetargetSourceOrTarget::Target).Equals(RootOffset));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargeterOpEntryWithoutTypeTest, "Animation.IKRig.Scripting.Retargeter.FindsOpsPastAnEntryWithoutAType", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRetargeterOpEntryWithoutTypeTest, "Animation.IKRig.Scripting.Retargeter.FindsOpsPastAnEntryWithoutAType", TEXT("[Retargeting]"))

bool FIKRetargeterOpEntryWithoutTypeTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectRetargeterControllerWarnings(*this);

	FRetargeterWithChains Fixture;
	UIKRetargeterController* Controller = Fixture.Controller;
	UIKRetargeter* Retargeter = Fixture.Retargeter.Get();
	if (!TestNotNull(TEXT("Retargeter controller"), Controller) || !Controller || !TestNotNull(TEXT("Retargeter"), Retargeter) || !Retargeter)
	{
		return false;
	}

	// an entry whose op type is no longer available (its plugin was turned off, say) loads as an empty instanced struct, ahead of a real op
	const FArrayProperty* OpsProperty = FindFProperty<FArrayProperty>(UIKRetargeter::StaticClass(), TEXT("RetargetOps"));
	if (!TestNotNull(TEXT("The retargeter's op stack property"), OpsProperty) || !OpsProperty)
	{
		return false;
	}
	const int32 PelvisIndex = Controller->AddRetargetOp(FIKRetargetPelvisMotionOp::StaticStruct());
	const FName PelvisName = Controller->GetOpName(PelvisIndex);
	TArray<FInstancedStruct>& Ops = *OpsProperty->ContainerPtrToValuePtr<TArray<FInstancedStruct>>(Retargeter);
	Ops.Insert(FInstancedStruct(), 0);

	TestEqual(TEXT("An op past the empty entry is found by name"), Controller->GetIndexOfOpByName(PelvisName), PelvisIndex + 1);
	TestEqual(TEXT("A name no op has is not found, and the empty entry is skipped"), Controller->GetIndexOfOpByName(TEXT("NoSuchOp")), INDEX_NONE);
	Ops.RemoveAt(0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
