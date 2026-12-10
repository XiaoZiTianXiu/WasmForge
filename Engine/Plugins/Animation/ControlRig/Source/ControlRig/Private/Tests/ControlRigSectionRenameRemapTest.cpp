// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRig.h"
#include "Misc/AutomationTest.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

namespace UE::ControlRig::SectionRenameRemapTest
{
const FName OriginalName(TEXT("Original"));
const FName RenamedName(TEXT("Renamed"));
const FName OtherName(TEXT("Other"));

/** Default written onto the first control's curves so the test can tell which curves are its own. */
constexpr float MarkerValue = 42.f;

int32 CountTransformParameters(const UMovieSceneControlRigParameterSection* InSection, FName InName)
{
	int32 Count = 0;
	for (const FTransformParameterNameAndCurves& Parameter : InSection->GetTransformParameterNamesAndCurves())
	{
		if (Parameter.ParameterName == InName)
		{
			++Count;
		}
	}
	return Count;
}

FTransformParameterNameAndCurves* FindTransformParameter(UMovieSceneControlRigParameterSection* InSection, FName InName)
{
	return InSection->GetTransformParameterNamesAndCurves().FindByPredicate(
		[InName](const FTransformParameterNameAndCurves& Parameter)
		{
			return Parameter.ParameterName == InName;
		});
}

FRigElementKey AddTransformControl(URigHierarchyController* InController, FName InName)
{
	FRigControlSettings Settings;
	Settings.ControlType = ERigControlType::EulerTransform;
	return InController->AddControl(
		InName,
		FRigElementKey(),
		Settings,
		FRigControlValue::Make<FRigControlValue::FEulerTransform_Float>(FEulerTransform::Identity),
		FTransform::Identity,
		FTransform::Identity,
		false);
}

FRigElementKey AddBoolControl(URigHierarchyController* InController, FName InName)
{
	FRigControlSettings Settings;
	Settings.ControlType = ERigControlType::Bool;
	return InController->AddControl(
		InName,
		FRigElementKey(),
		Settings,
		FRigControlValue::Make<bool>(false),
		FTransform::Identity,
		FTransform::Identity,
		false);
}

/** Adds a space channel for a control named Other with a key at frame 0 that uses the control InParentName as its parent and a key at frame 1 that uses the bone InParentName. */
void AddOtherSpaceKeys(UMovieSceneControlRigParameterSection* InSection, FName InParentName)
{
	FSpaceControlNameAndChannel& SpaceChannel = InSection->GetSpaceChannels().Emplace_GetRef(OtherName);
	FMovieSceneControlRigSpaceBaseKey Key;
	Key.SpaceType = EMovieSceneControlRigSpaceType::ControlRig;
	Key.ControlRigElement = FRigElementKey(InParentName, ERigElementType::Control);
	SpaceChannel.SpaceCurve.GetData().AddKey(FFrameNumber(0), Key);
	Key.ControlRigElement = FRigElementKey(InParentName, ERigElementType::Bone);
	SpaceChannel.SpaceCurve.GetData().AddKey(FFrameNumber(1), Key);
}

/** Returns the parent of the key at InKeyIndex on the Other control's space channel. */
FRigElementKey GetOtherSpaceKeyParent(UMovieSceneControlRigParameterSection* InSection, int32 InKeyIndex)
{
	for (FSpaceControlNameAndChannel& SpaceChannel : InSection->GetSpaceChannels())
	{
		if (SpaceChannel.ControlName == OtherName)
		{
			TMovieSceneChannelData<FMovieSceneControlRigSpaceBaseKey> ChannelData = SpaceChannel.SpaceCurve.GetData();
			if (ChannelData.GetValues().IsValidIndex(InKeyIndex))
			{
				return ChannelData.GetValues()[InKeyIndex].ControlRigElement;
			}
		}
	}
	return FRigElementKey();
}

/** Checks that the renamed control kept the marked curves and the control that reused the old name got its own. */
void TestCurvesFollowControls(FAutomationTestBase& InTest, UMovieSceneControlRigParameterSection* InSection, const TCHAR* InContext)
{
	InTest.TestEqual(*FString::Printf(TEXT("%s: curves for the renamed control"), InContext), CountTransformParameters(InSection, RenamedName), 1);
	InTest.TestEqual(*FString::Printf(TEXT("%s: curves for the control that reused the old name"), InContext), CountTransformParameters(InSection, OriginalName), 1);

	if (const FTransformParameterNameAndCurves* Renamed = FindTransformParameter(InSection, RenamedName))
	{
		InTest.TestEqual(*FString::Printf(TEXT("%s: renamed control keeps its curves"), InContext), Renamed->Translation[0].GetDefault().Get(0.f), MarkerValue);
	}
	if (const FTransformParameterNameAndCurves* Original = FindTransformParameter(InSection, OriginalName))
	{
		InTest.TestNotEqual(*FString::Printf(TEXT("%s: new control does not take the renamed control's curves"), InContext), Original->Translation[0].GetDefault().Get(0.f), MarkerValue);
	}
}

struct FFixture
{
	FFixture()
		: ControlRig(NewObject<UControlRig>(GetTransientPackage(), NAME_None, RF_Transient))
		, Section(NewObject<UMovieSceneControlRigParameterSection>(GetTransientPackage(), NAME_None, RF_Transient))
	{
		ControlRig->AddToRoot();
		Section->AddToRoot();

		if (ControlRig->GetHierarchy() == nullptr)
		{
			ControlRig->SetDynamicHierarchy(NewObject<URigHierarchy>(ControlRig, TEXT("DynamicHierarchy"), RF_Transient));
		}
		URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
		Controller = Hierarchy ? Hierarchy->GetController(true) : nullptr;
	}

	~FFixture()
	{
		Section->RemoveFromRoot();
		ControlRig->RemoveFromRoot();
	}

	/** Builds curves for the control named Original and marks them. */
	bool AddMarkedOriginalControl(FAutomationTestBase& InTest)
	{
		AddTransformControl(Controller, OriginalName);
		Section->RecreateWithThisControlRig(ControlRig, false);

		FTransformParameterNameAndCurves* Original = FindTransformParameter(Section, OriginalName);
		if (!InTest.TestNotNull(TEXT("Curves for the original control"), Original))
		{
			return false;
		}
		Original->Translation[0].SetDefault(MarkerValue);
		return true;
	}

	UControlRig* ControlRig = nullptr;
	UMovieSceneControlRigParameterSection* Section = nullptr;
	URigHierarchyController* Controller = nullptr;
};
}

// A rig keeps a renamed control's previous name, so the section remapped the old name's curves onto the
// renamed control on every reconstruct. Once a new control reused the old name, its curves were moved onto
// the renamed control each time, creating duplicate curves (UE-371413, UE-296464).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigSectionRenameRemapReusedName, "Animation.ControlRig.Sequencer.RenameRemapReusedName", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigSectionRenameRemapReusedName::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::SectionRenameRemapTest;

	FFixture Fixture;
	if (!TestNotNull(TEXT("Hierarchy controller"), Fixture.Controller) || !Fixture.AddMarkedOriginalControl(*this))
	{
		return false;
	}

	// the section is reconstructed after the rename, so its curves move with the control
	Fixture.Controller->RenameElement(FRigElementKey(OriginalName, ERigElementType::Control), RenamedName);
	Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);

	TestEqual(TEXT("Curves for the renamed control after the rename"), CountTransformParameters(Fixture.Section, RenamedName), 1);
	TestEqual(TEXT("Curves left under the old name after the rename"), CountTransformParameters(Fixture.Section, OriginalName), 0);

	AddTransformControl(Fixture.Controller, OriginalName);
	Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);
	TestCurvesFollowControls(*this, Fixture.Section, TEXT("After reusing the old name"));

	// the remap used to fire again on every reconstruct
	AddOtherSpaceKeys(Fixture.Section, OriginalName);
	Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);
	TestCurvesFollowControls(*this, Fixture.Section, TEXT("After another reconstruct"));
	TestEqual(TEXT("Space keys parented to the control that reused the old name keep it"), GetOtherSpaceKeyParent(Fixture.Section, 0), FRigElementKey(OriginalName, ERigElementType::Control));

	return true;
}

// When the control is renamed and a new control takes its old name before the section is reconstructed
// (the sequence was closed while the rig was edited), the old name's curves still belong to the renamed control.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigSectionRenameRemapReusedNameBeforeReconstruct, "Animation.ControlRig.Sequencer.RenameRemapReusedNameBeforeReconstruct", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigSectionRenameRemapReusedNameBeforeReconstruct::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::SectionRenameRemapTest;

	FFixture Fixture;
	if (!TestNotNull(TEXT("Hierarchy controller"), Fixture.Controller) || !Fixture.AddMarkedOriginalControl(*this))
	{
		return false;
	}

	Fixture.Controller->RenameElement(FRigElementKey(OriginalName, ERigElementType::Control), RenamedName);
	AddTransformControl(Fixture.Controller, OriginalName);

	Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);
	TestCurvesFollowControls(*this, Fixture.Section, TEXT("First reconstruct"));

	Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);
	TestCurvesFollowControls(*this, Fixture.Section, TEXT("Second reconstruct"));

	return true;
}

// Same as above, but the control that reused the old name comes first in hierarchy order. The remap must not depend on
// that order, or the new control would claim the old curves and the renamed control would then take them away.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigSectionRenameRemapReusedNameComesFirst, "Animation.ControlRig.Sequencer.RenameRemapReusedNameComesFirst", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigSectionRenameRemapReusedNameComesFirst::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::SectionRenameRemapTest;

	FFixture Fixture;
	if (!TestNotNull(TEXT("Hierarchy controller"), Fixture.Controller) || !Fixture.AddMarkedOriginalControl(*this))
	{
		return false;
	}

	Fixture.Controller->RenameElement(FRigElementKey(OriginalName, ERigElementType::Control), RenamedName);
	const FRigElementKey ReusedKey = AddTransformControl(Fixture.Controller, OriginalName);
	Fixture.Controller->SetParent(FRigElementKey(RenamedName, ERigElementType::Control), ReusedKey);

	TArray<FRigControlElement*> SortedControls;
	Fixture.ControlRig->GetControlsInOrder(SortedControls);
	if (!TestEqual(TEXT("Controls"), SortedControls.Num(), 2) ||
		!TestEqual(TEXT("The control that reused the old name comes first"), SortedControls[0]->GetFName(), OriginalName))
	{
		return false;
	}

	Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);
	TestCurvesFollowControls(*this, Fixture.Section, TEXT("First reconstruct"));

	Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);
	TestCurvesFollowControls(*this, Fixture.Section, TEXT("Second reconstruct"));

	return true;
}

// Sections keep the curves of deleted controls. When a control is renamed to a deleted control's name, the section
// already has curves for the new name. The remap is skipped so the section never holds two sets of curves under one
// name, and the renamed control's own curves and space channel stay under the old name.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigSectionRenameRemapOntoDeletedName, "Animation.ControlRig.Sequencer.RenameRemapOntoDeletedName", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigSectionRenameRemapOntoDeletedName::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::SectionRenameRemapTest;

	FFixture Fixture;
	if (!TestNotNull(TEXT("Hierarchy controller"), Fixture.Controller))
	{
		return false;
	}

	const FRigElementKey DeletedKey = AddTransformControl(Fixture.Controller, RenamedName);
	if (!Fixture.AddMarkedOriginalControl(*this))
	{
		return false;
	}
	Fixture.Section->GetSpaceChannels().Emplace(OriginalName);

	Fixture.Controller->RemoveElement(DeletedKey);
	Fixture.Controller->RenameElement(FRigElementKey(OriginalName, ERigElementType::Control), RenamedName);
	Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);

	TestEqual(TEXT("Curves for the renamed control"), CountTransformParameters(Fixture.Section, RenamedName), 1);
	TestEqual(TEXT("Curves kept under the old name"), CountTransformParameters(Fixture.Section, OriginalName), 1);
	if (const FTransformParameterNameAndCurves* Original = FindTransformParameter(Fixture.Section, OriginalName))
	{
		TestEqual(TEXT("Marked curves kept under the old name"), Original->Translation[0].GetDefault().Get(0.f), MarkerValue);
	}
	TestTrue(TEXT("Space channel kept under the old name"), Fixture.Section->HasSpaceChannel(OriginalName));
	TestFalse(TEXT("No space channel moved onto the renamed control"), Fixture.Section->HasSpaceChannel(RenamedName));

	return true;
}

// When a control is renamed, a new control reuses the old name and is then deleted, the section keeps the deleted
// control's curves under the old name. Those must not be remapped onto the renamed control, which already has its own.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigSectionRenameRemapReusedNameDeleted, "Animation.ControlRig.Sequencer.RenameRemapReusedNameDeleted", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigSectionRenameRemapReusedNameDeleted::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::SectionRenameRemapTest;

	FFixture Fixture;
	if (!TestNotNull(TEXT("Hierarchy controller"), Fixture.Controller) || !Fixture.AddMarkedOriginalControl(*this))
	{
		return false;
	}

	Fixture.Controller->RenameElement(FRigElementKey(OriginalName, ERigElementType::Control), RenamedName);
	Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);

	const FRigElementKey ReusedKey = AddTransformControl(Fixture.Controller, OriginalName);
	Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);
	TestCurvesFollowControls(*this, Fixture.Section, TEXT("After reusing the old name"));

	Fixture.Controller->RemoveElement(ReusedKey);
	Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);

	TestEqual(TEXT("Curves for the renamed control after deleting the reused control"), CountTransformParameters(Fixture.Section, RenamedName), 1);
	if (const FTransformParameterNameAndCurves* Renamed = FindTransformParameter(Fixture.Section, RenamedName))
	{
		TestEqual(TEXT("Renamed control keeps its curves after deleting the reused control"), Renamed->Translation[0].GetDefault().Get(0.f), MarkerValue);
	}

	return true;
}

// Bool curves are only added to the default section, so a renamed bool control has no curves to remap on other
// sections. The remap must not keep moving the space data of a control that reused the old name onto it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigSectionRenameRemapNoCurvesReusedName, "Animation.ControlRig.Sequencer.RenameRemapNoCurvesReusedName", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigSectionRenameRemapNoCurvesReusedName::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::SectionRenameRemapTest;

	FFixture Fixture;
	if (!TestNotNull(TEXT("Hierarchy controller"), Fixture.Controller))
	{
		return false;
	}

	AddBoolControl(Fixture.Controller, OriginalName);
	Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);
	if (!TestFalse(TEXT("No bool curves on a section that isn't the default"), Fixture.Section->HasBoolParameter(OriginalName)))
	{
		return false;
	}

	Fixture.Controller->RenameElement(FRigElementKey(OriginalName, ERigElementType::Control), RenamedName);
	AddTransformControl(Fixture.Controller, OriginalName);
	Fixture.Section->GetSpaceChannels().Emplace(OriginalName);
	AddOtherSpaceKeys(Fixture.Section, OriginalName);

	for (const TCHAR* Pass : { TEXT("First reconstruct"), TEXT("Second reconstruct") })
	{
		Fixture.Section->RecreateWithThisControlRig(Fixture.ControlRig, false);

		TestTrue(*FString::Printf(TEXT("%s: the reusing control keeps its space channel"), Pass), Fixture.Section->HasSpaceChannel(OriginalName));
		TestFalse(*FString::Printf(TEXT("%s: no space channel moved onto the bool control"), Pass), Fixture.Section->HasSpaceChannel(RenamedName));
		TestEqual(*FString::Printf(TEXT("%s: space keys parented to the reusing control keep it"), Pass), GetOtherSpaceKeyParent(Fixture.Section, 0), FRigElementKey(OriginalName, ERigElementType::Control));
		TestEqual(*FString::Printf(TEXT("%s: space keys parented to a bone with the old name are left alone"), Pass), GetOtherSpaceKeyParent(Fixture.Section, 1), FRigElementKey(OriginalName, ERigElementType::Bone));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
