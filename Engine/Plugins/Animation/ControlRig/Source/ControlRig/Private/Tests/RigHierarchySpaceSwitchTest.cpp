// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

// A Rotator control stores nothing but a rotation, so the local pose a caller writes to keep the
// control in place across a space switch is thrown away the next time the control's value is
// applied, and the control collapses onto the new space's origin (UE-275294). Its location has to
// keep following the parent that placed it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigHierarchySpaceSwitchRotatorControl, "Animation.ControlRig.Hierarchy.SpaceSwitchRotatorControl", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigHierarchySpaceSwitchRotatorControl::RunTest(const FString& Parameters)
{
	URigHierarchy* Hierarchy = NewObject<URigHierarchy>(GetTransientPackage());
	Hierarchy->AddToRoot();
	ON_SCOPE_EXIT
	{
		Hierarchy->RemoveFromRoot();
	};

	URigHierarchyController* Controller = Hierarchy->GetController(true);
	if (!TestNotNull(TEXT("Hierarchy controller"), Controller))
	{
		return false;
	}

	// the space is rotated as well as translated, so a switch that only preserved the location
	// would still leave the control's rotation in the wrong place
	const FTransform SpaceTransform(FRotator(0.f, 30.f, 0.f), FVector(100.f, 200.f, 300.f));
	const FRigElementKey SpaceKey = Controller->AddNull(TEXT("Space"), FRigElementKey(), SpaceTransform);

	FRigControlSettings Settings;
	Settings.ControlType = ERigControlType::Rotator;
	const FRigElementKey ControlKey = Controller->AddControl(
		TEXT("RotatorControl"),
		SpaceKey,
		Settings,
		FRigControlValue::Make<FVector3f>(FVector3f::ZeroVector),
		FTransform::Identity,
		FTransform::Identity,
		false);

	Hierarchy->SetControlValue(ControlKey, FRigControlValue::Make<FVector3f>(FVector3f(0.f, 0.f, 45.f)));
	const FTransform GlobalBeforeSwitch = Hierarchy->GetGlobalTransform(ControlKey);

	// this is what the space picker does: capture the pose, switch, then put the pose back
	const FRigElementKey WorldSpaceKey = URigHierarchy::GetWorldSpaceReferenceKey();
	if (!TestTrue(TEXT("Switch to world space"), Hierarchy->SwitchToParent(ControlKey, WorldSpaceKey)))
	{
		return false;
	}
	Hierarchy->SetGlobalTransform(ControlKey, GlobalBeforeSwitch);

	TestEqual(TEXT("Active parent after switching to world space"), Hierarchy->GetActiveParent(ControlKey), WorldSpaceKey);

	// stand in for the next rig evaluation applying the control's animated value
	Hierarchy->SetControlValue(ControlKey, Hierarchy->GetControlValue(ControlKey, ERigControlValueType::Current));

	const FTransform GlobalAfterSwitch = Hierarchy->GetGlobalTransform(ControlKey);
	TestTrue(TEXT("Control keeps its location in world space"), GlobalAfterSwitch.GetLocation().Equals(GlobalBeforeSwitch.GetLocation()));
	TestTrue(TEXT("Control keeps its rotation in world space"), GlobalAfterSwitch.GetRotation().Equals(GlobalBeforeSwitch.GetRotation()));

	// switching back has to release the rotation again, otherwise the control is stuck in world space
	if (!TestTrue(TEXT("Switch back to the default parent"), Hierarchy->SwitchToDefaultParent(ControlKey)))
	{
		return false;
	}
	Hierarchy->SetGlobalTransform(ControlKey, GlobalBeforeSwitch);
	Hierarchy->SetControlValue(ControlKey, Hierarchy->GetControlValue(ControlKey, ERigControlValueType::Current));

	TestEqual(TEXT("Active parent after switching back"), Hierarchy->GetActiveParent(ControlKey), URigHierarchy::GetDefaultParentKey());

	const FTransform GlobalAfterSwitchBack = Hierarchy->GetGlobalTransform(ControlKey);
	TestTrue(TEXT("Control keeps its location back in its default space"), GlobalAfterSwitchBack.GetLocation().Equals(GlobalBeforeSwitch.GetLocation()));
	TestTrue(TEXT("Control keeps its rotation back in its default space"), GlobalAfterSwitchBack.GetRotation().Equals(GlobalBeforeSwitch.GetRotation()));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
