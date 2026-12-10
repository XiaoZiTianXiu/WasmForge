// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "CrossRig/RigMapperCrossRigPairFinder.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "RigMapperDefinition.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::RigMapper::CrossRig::Tests
{
	/** Registers disposable in-memory definitions so the production asset-registry scan is exercised. */
	class FPairFinderTestAssets
	{
	public:
		explicit FPairFinderTestAssets(const FString& InRootPath = FString())
			: RootPath(InRootPath.IsEmpty()
				? FString::Printf(TEXT("/Game/__RigMapperPairFinderTests/%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits))
				: InRootPath)
			, ParentPath(FPackageName::GetLongPackagePath(RootPath))
			, bParentPathExisted(FAssetRegistryModule::GetRegistry().PathExists(ParentPath))
		{
		}

		~FPairFinderTestAssets()
		{
			for (URigMapperDefinition* Definition : Definitions)
			{
				if (!Definition)
				{
					continue;
				}

				FAssetRegistryModule::AssetDeleted(Definition);
				Definition->ClearFlags(RF_Public | RF_Standalone);
				// AssetDeleted leaves an empty-package cache entry that 5.9 cannot remove (no public RemoveEmptyPackage).
				// It only hides a file of the same name from disk scans, and these GUID-named packages never have one.
				if (UPackage* Package = Definition->GetOutermost())
				{
					Package->SetDirtyFlag(false);
				}
			}
			IAssetRegistry& Registry = FAssetRegistryModule::GetRegistry();
			Registry.RemovePath(RootPath);
			if (!bParentPathExisted)
			{
				TArray<FString> RemainingPaths;
				Registry.GetSubPaths(ParentPath, RemainingPaths, false);
				if (RemainingPaths.IsEmpty() && !Registry.HasAssets(FName(*ParentPath), true))
				{
					Registry.RemovePath(ParentPath);
				}
			}
		}

		URigMapperDefinition* CreateDefinition(const FString& InName, const FString& InSubfolder = FString())
		{
			const FString PackageName = InSubfolder.IsEmpty()
				? RootPath / InName
				: RootPath / InSubfolder / InName;
			UPackage* Package = CreatePackage(*PackageName);
			if (!Package)
			{
				return nullptr;
			}

			URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(Package, *InName, RF_Public | RF_Standalone);
			if (Definition)
			{
				Definitions.Add(Definition);
				FAssetRegistryModule::AssetCreated(Definition);
			}
			return Definition;
		}

		void RegisterExisting(URigMapperDefinition* InDefinition)
		{
			if (InDefinition)
			{
				Definitions.AddUnique(InDefinition);
			}
		}

	private:
		FString RootPath;
		FString ParentPath;
		bool bParentPathExisted = false;
		TArray<URigMapperDefinition*> Definitions;
	};

	static FRigMapperRigDescriptor MakeDescriptor(const FString& InMeshPath, const TArray<FRigMapperRigElement>& InElements)
	{
		FRigMapperRigDescriptor Descriptor;
		Descriptor.SkeletalMesh = FSoftObjectPath(InMeshPath);
		Descriptor.Elements = InElements;
		Descriptor.RecomputeElementListHash();
		return Descriptor;
	}

	static bool HasDefinition(const TArray<FRigMapperDefinitionMatch>& InMatches, const URigMapperDefinition* InDefinition)
	{
		return InDefinition && InMatches.ContainsByPredicate(
			[InDefinition](const FRigMapperDefinitionMatch& Match)
			{
				return Match.Definition.Get() == InDefinition;
			});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperPairFinderFixtureCleanupTest,
	"RigMapper.CrossRig.PairFinderFixtureCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPairFinderFixtureCleanupTest::RunTest(const FString& Parameters)
{
	FName PackageName;
	FString NestedPath;
	const FString ParentPath = FString::Printf(TEXT("/Game/__RigMapperPairFinderCleanup_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	TestFalse(TEXT("The fixture's parent path does not pre-exist"), FAssetRegistryModule::GetRegistry().PathExists(ParentPath));
	{
		UE::RigMapper::CrossRig::Tests::FPairFinderTestAssets TestAssets(ParentPath / TEXT("Run"));
		URigMapperDefinition* Definition = TestAssets.CreateDefinition(TEXT("Cleanup"), TEXT("Nested"));
		if (!TestNotNull(TEXT("Disposable definition is created"), Definition))
		{
			return false;
		}
		PackageName = Definition->GetOutermost()->GetFName();
		NestedPath = FPackageName::GetLongPackagePath(PackageName.ToString());
		TestTrue(TEXT("The fixture registers its nested path"), FAssetRegistryModule::GetRegistry().PathExists(NestedPath));
	}

	TestFalse(TEXT("Fixture cleanup removes its nested path"), FAssetRegistryModule::GetRegistry().PathExists(NestedPath));
	TestFalse(TEXT("Fixture cleanup removes its unique root path"),
		FAssetRegistryModule::GetRegistry().PathExists(FPackageName::GetLongPackagePath(NestedPath)));
	TestFalse(TEXT("Fixture cleanup removes the parent path it created"), FAssetRegistryModule::GetRegistry().PathExists(ParentPath));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperCoverageTest,
	"RigMapper.CrossRig.Coverage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperCoverageTest::RunTest(const FString& Parameters)
{
	const FRigMapperNameSet Available = { TEXT("a"), TEXT("b"), TEXT("c") };

	TestEqual(TEXT("Full overlap scores 1.0"), FRigMapperCrossRigPairFinder::ComputeCoverage({ TEXT("a"), TEXT("b") }, Available), 1.0);
	TestEqual(TEXT("Half overlap scores 0.5"), FRigMapperCrossRigPairFinder::ComputeCoverage({ TEXT("a"), TEXT("z") }, Available), 0.5);
	TestEqual(TEXT("No overlap scores 0.0"), FRigMapperCrossRigPairFinder::ComputeCoverage({ TEXT("x"), TEXT("y") }, Available), 0.0);
	TestEqual(TEXT("Nothing to cover scores 0.0, not 1.0"), FRigMapperCrossRigPairFinder::ComputeCoverage({}, Available), 0.0);
	TestEqual(TEXT("Coverage is case-sensitive"), FRigMapperCrossRigPairFinder::ComputeCoverage({ TEXT("A") }, Available), 0.0);
	TestEqual(TEXT("An empty availability set yields 0.0"), FRigMapperCrossRigPairFinder::ComputeCoverage({ TEXT("a") }, FRigMapperNameSet()), 0.0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperFindDefinitionsForPairTest,
	"RigMapper.CrossRig.FindDefinitionsForPair",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperFindDefinitionsForPairTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests;

	FPairFinderTestAssets TestAssets;
	const FString Prefix = FString::Printf(TEXT("Pair_%s_"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString SourceA = Prefix + TEXT("SourceA");
	const FString SourceB = Prefix + TEXT("SourceB");
	const FString SourceBone = Prefix + TEXT("SourceBoneOnly");
	const FString TargetA = Prefix + TEXT("TargetA");
	const FString TargetB = Prefix + TEXT("TargetB");
	const FString TargetBone = Prefix + TEXT("TargetBoneOnly");
	const FString OutsideSource = Prefix + TEXT("OutsideSource");
	const FString OutsideTarget = Prefix + TEXT("OutsideTarget");

	const FRigMapperRigDescriptor SourceRig = MakeDescriptor(
		TEXT("/Game/PairFinderSource/Source.Source"),
		{
			{ SourceA, ERigMapperRigElementSource::MeshCurve },
			{ SourceB, ERigMapperRigElementSource::ControlRigControl },
			{ SourceBone, ERigMapperRigElementSource::Bone }
		});
	const FRigMapperRigDescriptor TargetRig = MakeDescriptor(
		TEXT("/Game/PairFinderTarget/Target.Target"),
		{
			{ TargetA, ERigMapperRigElementSource::SkeletonCurve },
			{ TargetB, ERigMapperRigElementSource::MeshCurve },
			{ TargetBone, ERigMapperRigElementSource::Bone }
		});

	URigMapperDefinition* PerfectTieA = TestAssets.CreateDefinition(Prefix + TEXT("PerfectTieA"));
	URigMapperDefinition* PerfectTieB = TestAssets.CreateDefinition(Prefix + TEXT("PerfectTieB"), TEXT("Nested"));
	URigMapperDefinition* Partial = TestAssets.CreateDefinition(Prefix + TEXT("Partial"));
	URigMapperDefinition* SourcePerfectTargetPartial = TestAssets.CreateDefinition(Prefix + TEXT("SourcePerfectTargetPartial"));
	URigMapperDefinition* SourcePartialTargetPerfect = TestAssets.CreateDefinition(Prefix + TEXT("SourcePartialTargetPerfect"));
	URigMapperDefinition* EmptyInputs = TestAssets.CreateDefinition(Prefix + TEXT("EmptyInputs"));
	URigMapperDefinition* EmptyOutputs = TestAssets.CreateDefinition(Prefix + TEXT("EmptyOutputs"));
	URigMapperDefinition* BoneOnly = TestAssets.CreateDefinition(Prefix + TEXT("BoneOnly"));
	URigMapperDefinition* SourceBoneOnly = TestAssets.CreateDefinition(Prefix + TEXT("SourceBoneOnly"));
	URigMapperDefinition* TargetBoneOnly = TestAssets.CreateDefinition(Prefix + TEXT("TargetBoneOnly"));
	URigMapperDefinition* SourceOnly = TestAssets.CreateDefinition(Prefix + TEXT("SourceOnly"));
	URigMapperDefinition* TargetOnly = TestAssets.CreateDefinition(Prefix + TEXT("TargetOnly"));

	if (!TestNotNull(TEXT("Test definitions were created"), PerfectTieA)
		|| !TestNotNull(TEXT("Nested test definition was created"), PerfectTieB)
		|| !TestNotNull(TEXT("Partial test definition was created"), Partial)
		|| !TestNotNull(TEXT("Second partial test definition was created"), SourcePerfectTargetPartial)
		|| !TestNotNull(TEXT("Third partial test definition was created"), SourcePartialTargetPerfect)
		|| !TestNotNull(TEXT("Empty-input test definition was created"), EmptyInputs)
		|| !TestNotNull(TEXT("Empty-output test definition was created"), EmptyOutputs)
		|| !TestNotNull(TEXT("Bone-only test definition was created"), BoneOnly)
		|| !TestNotNull(TEXT("Source-bone-only test definition was created"), SourceBoneOnly)
		|| !TestNotNull(TEXT("Target-bone-only test definition was created"), TargetBoneOnly)
		|| !TestNotNull(TEXT("Source-only test definition was created"), SourceOnly)
		|| !TestNotNull(TEXT("Target-only test definition was created"), TargetOnly))
	{
		return false;
	}

	PerfectTieA->Inputs = { SourceA, SourceB };
	PerfectTieA->Outputs.Add(TargetA, FString());
	PerfectTieA->Outputs.Add(TargetB, FString());
	// Coverage is relative to the definition's names, not every available channel on the mesh.
	PerfectTieB->Inputs = { SourceA };
	PerfectTieB->NullOutputs = { TargetA };
	Partial->Inputs = { SourceA, OutsideSource };
	Partial->Outputs.Add(TargetA, FString());
	Partial->Outputs.Add(OutsideTarget, FString());
	SourcePerfectTargetPartial->Inputs = { SourceA, SourceB };
	SourcePerfectTargetPartial->Outputs.Add(TargetA, FString());
	SourcePerfectTargetPartial->Outputs.Add(OutsideTarget, FString());
	SourcePartialTargetPerfect->Inputs = { SourceA, OutsideSource };
	SourcePartialTargetPerfect->Outputs.Add(TargetA, FString());
	SourcePartialTargetPerfect->Outputs.Add(TargetB, FString());
	EmptyInputs->Outputs.Add(TargetA, FString());
	EmptyOutputs->Inputs = { SourceA };
	BoneOnly->Inputs = { SourceBone };
	BoneOnly->Outputs.Add(TargetBone, FString());
	SourceBoneOnly->Inputs = { SourceBone };
	SourceBoneOnly->Outputs.Add(TargetA, FString());
	TargetBoneOnly->Inputs = { SourceA };
	TargetBoneOnly->Outputs.Add(TargetBone, FString());
	SourceOnly->Inputs = { SourceA };
	TargetOnly->Inputs = { OutsideSource };
	TargetOnly->Outputs.Add(TargetA, FString());

	const TArray<FRigMapperDefinitionMatch> Matches = FRigMapperCrossRigPairFinder::FindDefinitionsForPair(SourceRig, TargetRig);
	TestEqual(TEXT("Only definitions with positive coverage on both sides survive"), Matches.Num(), 5);
	TestTrue(TEXT("Nested-folder definitions are discovered by the global registry scan"), HasDefinition(Matches, PerfectTieB));
	TestTrue(TEXT("The first exact match is included"), HasDefinition(Matches, PerfectTieA));
	TestTrue(TEXT("A target recorded as deliberately discarded still contributes target coverage"), HasDefinition(Matches, PerfectTieB));
	TestTrue(TEXT("Partial overlap on both rigs is included"), HasDefinition(Matches, Partial));
	TestTrue(TEXT("The weaker target side caps overall coverage despite full source coverage"), HasDefinition(Matches, SourcePerfectTargetPartial));
	TestTrue(TEXT("The weaker source side caps overall coverage despite full target coverage"), HasDefinition(Matches, SourcePartialTargetPerfect));
	TestFalse(TEXT("An empty input list is not a full source match"), HasDefinition(Matches, EmptyInputs));
	TestFalse(TEXT("An empty output list is not a full target match"), HasDefinition(Matches, EmptyOutputs));
	TestFalse(TEXT("Bone names cannot inflate either side's drivable coverage"), HasDefinition(Matches, BoneOnly));
	TestFalse(TEXT("Source bones are excluded even when the target has full drivable coverage"), HasDefinition(Matches, SourceBoneOnly));
	TestFalse(TEXT("Target bones are excluded even when the source has full drivable coverage"), HasDefinition(Matches, TargetBoneOnly));
	TestFalse(TEXT("Source-only overlap is not a pair match"), HasDefinition(Matches, SourceOnly));
	TestFalse(TEXT("Target-only overlap is not a pair match"), HasDefinition(Matches, TargetOnly));

	const auto TestDirectionalScores = [this, &Matches](
		const TCHAR* Label, const URigMapperDefinition* Definition, double ExpectedSource, double ExpectedTarget, double ExpectedOverall)
	{
		const FRigMapperDefinitionMatch* Match = Matches.FindByPredicate(
			[Definition](const FRigMapperDefinitionMatch& Candidate)
			{
				return Candidate.Definition.Get() == Definition;
			});
		if (TestNotNull(FString::Printf(TEXT("%s match is available for directional score checks"), Label), Match))
		{
			TestEqual(FString::Printf(TEXT("%s source coverage"), Label), Match->SourceCoverage, ExpectedSource);
			TestEqual(FString::Printf(TEXT("%s target coverage"), Label), Match->TargetCoverage, ExpectedTarget);
			TestEqual(FString::Printf(TEXT("%s overall coverage is the weaker side"), Label), Match->OverallCoverage, ExpectedOverall);
		}
	};
	TestDirectionalScores(TEXT("Partial"), Partial, 0.5, 0.5, 0.5);
	TestDirectionalScores(TEXT("Source-perfect, target-partial"), SourcePerfectTargetPartial, 1.0, 0.5, 0.5);
	TestDirectionalScores(TEXT("Source-partial, target-perfect"), SourcePartialTargetPerfect, 0.5, 1.0, 0.5);

	if (Matches.Num() == 5)
	{
		TestEqual(TEXT("Both top matches have full source coverage"), Matches[0].SourceCoverage + Matches[1].SourceCoverage, 2.0);
		TestEqual(TEXT("Both top matches have full target coverage"), Matches[0].TargetCoverage + Matches[1].TargetCoverage, 2.0);
		TestEqual(TEXT("Both top matches have full overall coverage"), Matches[0].OverallCoverage + Matches[1].OverallCoverage, 2.0);
		TestEqual(TEXT("Third match is partial"), Matches[2].OverallCoverage, 0.5);
		TestEqual(TEXT("Fourth match is partial"), Matches[3].OverallCoverage, 0.5);
		TestEqual(TEXT("Fifth match is partial"), Matches[4].OverallCoverage, 0.5);
		TestTrue(TEXT("Equal-scoring definitions form ties; tie order is unspecified"),
			Matches[0].OverallCoverage == Matches[1].OverallCoverage
			&& Matches[2].OverallCoverage == Matches[3].OverallCoverage
			&& Matches[3].OverallCoverage == Matches[4].OverallCoverage);
	}

	const TArray<FRigMapperDefinitionMatch> AboveHalf = FRigMapperCrossRigPairFinder::FindDefinitionsForPair(SourceRig, TargetRig, 0.5);
	TestEqual(TEXT("Threshold is strict: exact-half matches are dropped"), AboveHalf.Num(), 2);
	TestTrue(TEXT("The first full match survives the threshold"), HasDefinition(AboveHalf, PerfectTieA));
	TestTrue(TEXT("The second full match survives the threshold"), HasDefinition(AboveHalf, PerfectTieB));
	TestFalse(TEXT("The symmetric exact-half match is excluded"), HasDefinition(AboveHalf, Partial));
	TestFalse(TEXT("The asymmetric exact-half match is excluded"), HasDefinition(AboveHalf, SourcePerfectTargetPartial));

	FRigMapperRigDescriptor InvalidRig;
	TestTrue(TEXT("Invalid descriptors produce no matches"),
		FRigMapperCrossRigPairFinder::FindDefinitionsForPair(InvalidRig, TargetRig).IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperCreateDraftDefinitionTest,
	"RigMapper.CrossRig.CreateDraftDefinition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperCreateDraftDefinitionTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests;

	const FString Prefix = FString::Printf(TEXT("Draft_%s_"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString SourceCurveA = Prefix + TEXT("SourceA");
	const FString SourceCurveB = Prefix + TEXT("SourceB");
	const FString SourceBone = Prefix + TEXT("SourceBoneOnly");
	const FString TargetCurveA = Prefix + TEXT("TargetA");
	const FString TargetCurveB = Prefix + TEXT("TargetB");
	const FString TargetBone = Prefix + TEXT("TargetBoneOnly");

	const FRigMapperRigDescriptor SourceRig = MakeDescriptor(
		TEXT("/Game/PairFinderSource/Source.Source"),
		{
			{ SourceCurveA, ERigMapperRigElementSource::MeshCurve },
			{ SourceCurveB, ERigMapperRigElementSource::ControlRigControl },
			{ SourceBone, ERigMapperRigElementSource::Bone }
		});
	const FRigMapperRigDescriptor TargetRig = MakeDescriptor(
		TEXT("/Game/PairFinderTarget/Target.Target"),
		{
			{ TargetCurveA, ERigMapperRigElementSource::SkeletonCurve },
			{ TargetCurveB, ERigMapperRigElementSource::MeshCurve },
			{ TargetBone, ERigMapperRigElementSource::Bone }
		});
	const FString PackagePath = FString::Printf(TEXT("/Game/__RigMapperPairFinderTests/%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));

	FPairFinderTestAssets CleanupAssets(PackagePath);
	URigMapperDefinition* Draft = FRigMapperCrossRigPairFinder::CreateDraftDefinition(SourceRig, TargetRig, PackagePath);
	if (!TestNotNull(TEXT("A draft definition is created for two valid rigs"), Draft))
	{
		return false;
	}
	CleanupAssets.RegisterExisting(Draft);

	if (TestEqual(TEXT("Draft inputs are populated from all drivable source names"), Draft->Inputs.Num(), 2))
	{
		TestTrue(TEXT("The first input retains its exact name"), Draft->Inputs[0].Equals(SourceCurveA, ESearchCase::CaseSensitive));
		TestTrue(TEXT("The second input retains its exact name"), Draft->Inputs[1].Equals(SourceCurveB, ESearchCase::CaseSensitive));
	}
	const auto HasExactOutput = [Draft](const FString& Name)
	{
		for (const TPair<FString, FString>& Output : Draft->Outputs)
		{
			if (Output.Key.Equals(Name, ESearchCase::CaseSensitive))
			{
				return true;
			}
		}
		return false;
	};
	TestEqual(TEXT("Draft outputs are populated from all drivable target names"), Draft->Outputs.Num(), 2);
	TestTrue(TEXT("First target retains its exact output name"), HasExactOutput(TargetCurveA));
	TestTrue(TEXT("Second target retains its exact output name"), HasExactOutput(TargetCurveB));
	for (const TPair<FString, FString>& Output : Draft->Outputs)
	{
		TestTrue(*FString::Printf(TEXT("Draft output '%s' has no authored mapping"), *Output.Key), Output.Value.IsEmpty());
	}
	TestFalse(TEXT("Source bone is not a definition input"), Draft->Inputs.Contains(SourceBone));
	TestFalse(TEXT("Target bone is not a definition output"), Draft->Outputs.Contains(TargetBone));
	TestTrue(TEXT("Draft starts with no authored graph features"),
		Draft->Features.Multiply.IsEmpty() && Draft->Features.WeightedSums.IsEmpty()
		&& Draft->Features.SDKs.IsEmpty() && Draft->Features.MathOps.IsEmpty());
	TestFalse(TEXT("Draft starts unvalidated"), Draft->bValidated);

#if WITH_EDITORONLY_DATA
	TestTrue(TEXT("Draft retains the selected source mesh identity"), Draft->SourceSkeletalMesh.ToSoftObjectPath() == SourceRig.SkeletalMesh);
	TestTrue(TEXT("Draft retains the selected target mesh identity"), Draft->TargetSkeletalMesh.ToSoftObjectPath() == TargetRig.SkeletalMesh);
#endif

	const FString ExpectedName = FRigMapperCrossRigPairFinder::BuildDraftAssetName(SourceRig, TargetRig);
	TestTrue(TEXT("Created package uses the source/target-derived draft name"), Draft->GetName().StartsWith(ExpectedName));
	TestTrue(TEXT("Created package is left dirty for the editor save flow"), Draft->GetOutermost()->IsDirty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperDraftAssetNameTest,
	"RigMapper.CrossRig.DraftAssetName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDraftAssetNameTest::RunTest(const FString& Parameters)
{
	FRigMapperRigDescriptor SourceRig;
	SourceRig.SkeletalMesh = FSoftObjectPath(TEXT("/Game/Characters/FNL/SK_FNL_Face.SK_FNL_Face"));

	FRigMapperRigDescriptor TargetRig;
	TargetRig.SkeletalMesh = FSoftObjectPath(TEXT("/Game/MetaHumans/Amelia/Face_Archetype.Face_Archetype"));

	const FString AssetName = FRigMapperCrossRigPairFinder::BuildDraftAssetName(SourceRig, TargetRig);

	TestTrue(TEXT("The draft name includes the source mesh name"), AssetName.Contains(TEXT("SK_FNL_Face")));
	TestTrue(TEXT("The draft name includes the target mesh name"), AssetName.Contains(TEXT("Face_Archetype")));
	TestTrue(TEXT("The draft name is tagged as a RigMapper asset"), AssetName.EndsWith(TEXT("_RigMapper")));

	const int32 SourceIndex = AssetName.Find(TEXT("SK_FNL_Face"));
	const int32 TargetIndex = AssetName.Find(TEXT("Face_Archetype"));
	TestTrue(TEXT("The source mesh name appears before the target mesh name"), SourceIndex < TargetIndex);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
