// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "Algo/Reverse.h"
#include "CrossRig/RigMapperRigDescriptorBuilder.h"
#include "Rigs/RigHierarchyDefines.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Covers the parts of descriptor construction that need no assets: channel expansion, provenance and
 * hashing. Gathering from a real USkeletalMesh is deliberately not tested here - it needs a fixture mesh
 * with a ControlRig, which belongs with the Pair Launcher work rather than blocking these invariants.
 */

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperControlChannelExpansionTest,
	"RigMapper.CrossRig.ControlChannelExpansion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperControlChannelExpansionTest::RunTest(const FString& Parameters)
{
	auto ExpandControl = [](ERigControlType InControlType)
	{
		TArray<FString> ChannelNames;
		FRigMapperRigDescriptorBuilder::AppendControlChannelNames(TEXT("CTRL_C_jaw"), InControlType, ChannelNames);
		return ChannelNames;
	};

	// Single-channel controls are addressed by their bare name. This is the shape every existing facial
	// definition input takes, so getting it wrong would break the already-working face path.
	for (const ERigControlType SingleChannelType :
		{ ERigControlType::Bool, ERigControlType::Float, ERigControlType::Integer, ERigControlType::ScaleFloat })
	{
		const TArray<FString> ChannelNames = ExpandControl(SingleChannelType);
		TestEqual(TEXT("A single-channel control yields exactly one name"), ChannelNames.Num(), 1);
		if (!ChannelNames.IsEmpty())
		{
			TestEqual(TEXT("A single-channel control carries no suffix"), ChannelNames[0], FString(TEXT("CTRL_C_jaw")));
		}
	}

	// Vector2D's two translate channels are directly evidenced in shipping MetaHuman definitions
	// ("CTRL_L_eye.tx" / "CTRL_L_eye.ty").
	{
		const TArray<FString> ChannelNames = ExpandControl(ERigControlType::Vector2D);
		TestEqual(TEXT("Vector2D yields two channels"), ChannelNames.Num(), 2);
		TestTrue(TEXT("Vector2D yields .tx"), ChannelNames.Contains(TEXT("CTRL_C_jaw.tx")));
		TestTrue(TEXT("Vector2D yields .ty"), ChannelNames.Contains(TEXT("CTRL_C_jaw.ty")));
		TestFalse(TEXT("Vector2D does not invent a third axis"), ChannelNames.Contains(TEXT("CTRL_C_jaw.tz")));
	}

	{
		const TArray<FString> ChannelNames = ExpandControl(ERigControlType::Position);
		TestEqual(TEXT("Position yields three translate channels"), ChannelNames.Num(), 3);
		TestTrue(TEXT("Position yields .tz"), ChannelNames.Contains(TEXT("CTRL_C_jaw.tz")));
	}

	{
		const TArray<FString> ChannelNames = ExpandControl(ERigControlType::Rotator);
		TestEqual(TEXT("Rotator yields three rotate channels"), ChannelNames.Num(), 3);
		TestTrue(TEXT("Rotator yields .rx"), ChannelNames.Contains(TEXT("CTRL_C_jaw.rx")));
		TestFalse(TEXT("Rotator does not yield translate channels"), ChannelNames.Contains(TEXT("CTRL_C_jaw.tx")));
	}

	{
		const TArray<FString> ChannelNames = ExpandControl(ERigControlType::Scale);
		TestEqual(TEXT("Scale yields three scale channels"), ChannelNames.Num(), 3);
		TestTrue(TEXT("Scale yields .sy"), ChannelNames.Contains(TEXT("CTRL_C_jaw.sy")));
	}

	// TransformNoScale must not contribute scale channels - the whole point of the type.
	{
		const TArray<FString> ChannelNames = ExpandControl(ERigControlType::TransformNoScale);
		TestEqual(TEXT("TransformNoScale yields six channels"), ChannelNames.Num(), 6);
		TestTrue(TEXT("TransformNoScale yields .tx"), ChannelNames.Contains(TEXT("CTRL_C_jaw.tx")));
		TestTrue(TEXT("TransformNoScale yields .rz"), ChannelNames.Contains(TEXT("CTRL_C_jaw.rz")));
		TestFalse(TEXT("TransformNoScale yields no scale channel"), ChannelNames.Contains(TEXT("CTRL_C_jaw.sx")));
	}

	// The types that matter most for body rigs: nine channels, which is exactly what Float-only gathering
	// would have missed entirely.
	for (const ERigControlType FullTransformType : { ERigControlType::Transform, ERigControlType::EulerTransform })
	{
		const TArray<FString> ChannelNames = ExpandControl(FullTransformType);
		TestEqual(TEXT("A full transform control yields nine channels"), ChannelNames.Num(), 9);
		TestTrue(TEXT("A full transform yields .tx"), ChannelNames.Contains(TEXT("CTRL_C_jaw.tx")));
		TestTrue(TEXT("A full transform yields .ry"), ChannelNames.Contains(TEXT("CTRL_C_jaw.ry")));
		TestTrue(TEXT("A full transform yields .sz"), ChannelNames.Contains(TEXT("CTRL_C_jaw.sz")));
	}

	// Expansion appends, so a caller can accumulate several controls into one list.
	{
		TArray<FString> ChannelNames;
		FRigMapperRigDescriptorBuilder::AppendControlChannelNames(TEXT("hand_l"), ERigControlType::Float, ChannelNames);
		FRigMapperRigDescriptorBuilder::AppendControlChannelNames(TEXT("hand_r"), ERigControlType::Vector2D, ChannelNames);
		TestEqual(TEXT("Expansion appends rather than replacing"), ChannelNames.Num(), 3);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperRigDescriptorTest,
	"RigMapper.CrossRig.RigDescriptor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperRigDescriptorTest::RunTest(const FString& Parameters)
{
	// The collision the Elements refactor exists for: a ControlRig control conventionally mirrors the bone
	// it drives, so the same name arrives twice with different drivability.
	FRigMapperRigDescriptor Descriptor;
	Descriptor.SkeletalMesh = FSoftObjectPath(TEXT("/Game/Test/SK_Test.SK_Test"));
	Descriptor.Elements =
	{
		FRigMapperRigElement(TEXT("CTRL_expressions_browDownL"), ERigMapperRigElementSource::MeshCurve),
		FRigMapperRigElement(TEXT("hand_l.tx"), ERigMapperRigElementSource::ControlRigControl),
		FRigMapperRigElement(TEXT("hand_l"), ERigMapperRigElementSource::ControlRigControl),
		FRigMapperRigElement(TEXT("hand_l"), ERigMapperRigElementSource::Bone),
		FRigMapperRigElement(TEXT("spine_01"), ERigMapperRigElementSource::Bone)
	};
	Descriptor.RecomputeElementListHash();

	TestTrue(TEXT("A descriptor with a mesh and elements is valid"), Descriptor.IsValid());

	// A control and the bone it mirrors are DIFFERENT elements, and must both survive.
	TestEqual(TEXT("Both same-named entries are kept"), Descriptor.Elements.Num(), 5);
	TestEqual(TEXT("Control channels are counted separately"), Descriptor.CountBySource(ERigMapperRigElementSource::ControlRigControl), 2);
	TestEqual(TEXT("Bones are counted separately"), Descriptor.CountBySource(ERigMapperRigElementSource::Bone), 2);

	// Drivability is what protects the applier from emitting a definition that names a bone.
	{
		const TArray<FString> DrivableNames = Descriptor.GetElementNames(true);
		TestEqual(TEXT("Only drivable names are returned when asked"), DrivableNames.Num(), 3);
		TestFalse(TEXT("spine_01 is a bone and is excluded"), DrivableNames.Contains(TEXT("spine_01")));
		TestTrue(TEXT("The control named hand_l is included"), DrivableNames.Contains(TEXT("hand_l")));

		const TArray<FString> AllNames = Descriptor.GetElementNames(false);
		TestEqual(TEXT("Every name is returned when bones are wanted"), AllNames.Num(), 5);
		TestTrue(TEXT("spine_01 appears when bones are wanted"), AllNames.Contains(TEXT("spine_01")));
	}

	TestFalse(TEXT("A bone is not drivable"), FRigMapperRigElement(TEXT("hand_l"), ERigMapperRigElementSource::Bone).IsDrivable());
	TestTrue(TEXT("A control channel is drivable"), FRigMapperRigElement(TEXT("hand_l"), ERigMapperRigElementSource::ControlRigControl).IsDrivable());
	TestTrue(TEXT("A mesh curve is drivable"), FRigMapperRigElement(TEXT("x"), ERigMapperRigElementSource::MeshCurve).IsDrivable());

	// Identity is name AND source, which is what stops the two hand_l entries collapsing.
	TestFalse(
		TEXT("Same name with a different source is a different element"),
		FRigMapperRigElement(TEXT("hand_l"), ERigMapperRigElementSource::Bone) == FRigMapperRigElement(TEXT("hand_l"), ERigMapperRigElementSource::ControlRigControl));

	// Hashing: order-independent, but sensitive to casing and to source.
	{
		TArray<FRigMapperRigElement> Reordered = Descriptor.Elements;
		Algo::Reverse(Reordered);
		TestEqual(
			TEXT("Element order does not change the hash"),
			FRigMapperRigDescriptor::ComputeElementListHash(Reordered),
			FRigMapperRigDescriptor::ComputeElementListHash(Descriptor.Elements));

		// GetTypeHash(FString) folds case, which would make these two collide. They must not.
		const TArray<FRigMapperRigElement> LowerCase = { FRigMapperRigElement(TEXT("hand_l"), ERigMapperRigElementSource::Bone) };
		const TArray<FRigMapperRigElement> UpperCase = { FRigMapperRigElement(TEXT("HAND_L"), ERigMapperRigElementSource::Bone) };
		TestNotEqual(
			TEXT("Casing changes the hash"),
			FRigMapperRigDescriptor::ComputeElementListHash(LowerCase),
			FRigMapperRigDescriptor::ComputeElementListHash(UpperCase));

		// The source is folded in, so a control and its mirrored bone do not hash alike.
		const TArray<FRigMapperRigElement> AsControl = { FRigMapperRigElement(TEXT("hand_l"), ERigMapperRigElementSource::ControlRigControl) };
		TestNotEqual(
			TEXT("Source changes the hash"),
			FRigMapperRigDescriptor::ComputeElementListHash(LowerCase),
			FRigMapperRigDescriptor::ComputeElementListHash(AsControl));
	}

	// MatchesRig compares identity, not contents, so a changed inventory is detected.
	{
		FRigMapperRigDescriptor Same = Descriptor;
		TestTrue(TEXT("An identical descriptor matches"), Descriptor.MatchesRig(Same));

		Same.Elements.Add(FRigMapperRigElement(TEXT("neck_01"), ERigMapperRigElementSource::Bone));
		Same.RecomputeElementListHash();
		TestFalse(TEXT("An added element breaks the match"), Descriptor.MatchesRig(Same));
	}

	// An empty descriptor is invalid rather than silently usable.
	{
		const FRigMapperRigDescriptor Empty;
		TestFalse(TEXT("A default descriptor is invalid"), Empty.IsValid());
		TestEqual(TEXT("A default descriptor has no names"), Empty.GetElementNames(false).Num(), 0);
	}

	// A null mesh yields an invalid descriptor rather than crashing.
	{
		const FRigMapperRigDescriptor FromNull = FRigMapperRigDescriptorBuilder::BuildDescriptor(nullptr);
		TestFalse(TEXT("Building from a null mesh yields an invalid descriptor"), FromNull.IsValid());
		TestEqual(TEXT("Building from a null mesh yields no elements"), FromNull.Elements.Num(), 0);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
