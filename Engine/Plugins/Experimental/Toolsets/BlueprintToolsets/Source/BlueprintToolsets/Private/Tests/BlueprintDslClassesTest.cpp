// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslDomainInternal.h"
#include "BlueprintDslErrorCodes.h"
#include "BlueprintDslSupport.h"
#include "BlueprintDslTestFixture.h"
#include "BlueprintDslToolset.h"

#include "Engine/Blueprint.h"
#include "GraphDsl/GraphDslError.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "Misc/AutomationTest.h"
#include "UObject/TopLevelAssetPath.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslClassesTestScope
{

using namespace UE::GraphDsl;
using namespace UE::GraphDsl::BlueprintDsl;

// A Blueprint subclass the dialect serves, with the parent class a new asset of it gets.
struct FServedCase
{
	const TCHAR* TestName;
	const TCHAR* BlueprintPackage;
	const TCHAR* BlueprintClass;
	const TCHAR* ParentPackage;
	const TCHAR* ParentClass;
};

// An asset class the dialect refuses, with a part of the message that names why.
struct FRefusedCase
{
	const TCHAR* TestName;
	const TCHAR* Package;
	const TCHAR* Class;
	const TCHAR* Reason;
};

const FServedCase ServedCases[] =
{
	{ TEXT("VCamModifier"), TEXT("/Script/VCamCoreEditor"), TEXT("EditorOnlyVCamModifierBlueprint"), TEXT("/Script/VCamCoreEditor"), TEXT("EditorOnlyVCamModifier") },
	{ TEXT("DisplayCluster"), TEXT("/Script/DisplayCluster"), TEXT("DisplayClusterBlueprint"), TEXT("/Script/DisplayCluster"), TEXT("DisplayClusterRootActor") },
	{ TEXT("ViewModel"), TEXT("/Script/ModelViewViewModelBlueprint"), TEXT("MVVMViewModelBlueprint"), TEXT("/Script/ModelViewViewModel"), TEXT("MVVMViewModelBase") },
	{ TEXT("AvaSequenceDirector"), TEXT("/Script/AvalancheSequence"), TEXT("AvaSequenceDirectorBlueprint"), TEXT("/Script/AvalancheSequence"), TEXT("AvaSequenceDirector") },
	{ TEXT("LevelSequenceDirector"), TEXT("/Script/LevelSequence"), TEXT("LegacyLevelSequenceDirectorBlueprint"), TEXT("/Script/LevelSequence"), TEXT("LevelSequenceDirector") },
};

const FRefusedCase RefusedCases[] =
{
	{ TEXT("ControlRig"), TEXT("/Script/ControlRigDeveloper"), TEXT("ControlRigBlueprint"), TEXT("Control Rig") },
	{ TEXT("ControlRigEditorAsset"), TEXT("/Script/ControlRigDeveloper"), TEXT("ControlRigEditorAsset"), TEXT("Control Rig") },
	{ TEXT("RigVM"), TEXT("/Script/RigVMDeveloper"), TEXT("RigVMBlueprint"), TEXT("RigVM graphs") },
	{ TEXT("RigVMEditorAsset"), TEXT("/Script/RigVMDeveloper"), TEXT("RigVMEditorAsset"), TEXT("RigVM graphs") },
	{ TEXT("ScriptBlueprint"), TEXT("/Script/ScriptPlugin"), TEXT("ScriptBlueprint"), TEXT("script source") },
	{ TEXT("SceneState"), TEXT("/Script/SceneStateBlueprint"), TEXT("SceneStateBlueprint"), TEXT("state machine graphs") },
	{ TEXT("AvaSceneState"), TEXT("/Script/AvalancheSceneStateBlueprint"), TEXT("AvaSceneStateBlueprint"), TEXT("state machine graphs") },
	{ TEXT("PropertyInterface"), TEXT("/Script/VerseAssetsEditor"), TEXT("PropertyInterfaceBlueprint"), TEXT("only properties") },
};

// A body that calls a library function without a world context, which these classes' parents need not provide.
constexpr const TCHAR* ProbeDoc = TEXT(
	"(event Probe\n"
	"\t(KismetSystemLibrary.CollectGarbage))\n");

// Blueprint subclasses outside the base allowlist: each is served with a stable round trip, or refused with a reason.
BEGIN_DEFINE_SPEC(FBlueprintDslClassesSpec, "GraphDsl.Blueprint.Classes", BlueprintDslTest::SpecFlags)
	BlueprintDslTest::FTempBlueprints Temp;

	static UClass* FindClass(const TCHAR* PackageName, const TCHAR* ClassName)
	{
		return FindObject<UClass>(FTopLevelAssetPath(PackageName, ClassName));
	}

	UBlueprint* MakeOfClass(const TCHAR* Name, UClass* ParentClass, UClass* BlueprintClass)
	{
		// The class's own generated class, as its factory would create it.
		UClass* GeneratedClass = BlueprintClass->GetDefaultObject<UBlueprint>()->GetBlueprintClass();
		Temp.Assets.Add(MakeUnique<TestKit::TGraphDslAssetFixture<UBlueprint>>(
			*FString::Printf(TEXT("/Temp/GraphDslClasses_%s"), Name), Name,
			[this, ParentClass, BlueprintClass, GeneratedClass](UPackage* Package, const TCHAR* AssetName)
			{
				return Temp.Fixtures.Make(Package, AssetName, ParentClass, BlueprintClass, GeneratedClass);
			}));
		UBlueprint* Blueprint = Temp.Assets.Last()->Asset;
		BlueprintDslTest::ClearEventGraphs(*Blueprint);
		return Blueprint;
	}

	TValueOrError<FGraphDslResult, FGraphDslError> Read(UBlueprint& Blueprint)
	{
		return FGraphDslService::Get().Read(FBlueprintDslDomain::Get(), Blueprint.GetPathName(), FString(), /*bIncludePositions*/ false);
	}

	// Write Doc, Read, Write the read text, Read: both reads give identical text.
	void ExpectRoundTrip(UBlueprint& Blueprint, const FString& Doc, const TCHAR* ExpectedCall)
	{
		const TValueOrError<FGraphDslResult, FGraphDslError> Seeded = BlueprintDslTest::WriteDoc(Blueprint, Doc);
		if (!TestFalse(FString::Printf(TEXT("the document writes (got: %s)"),
			Seeded.HasError() ? *Seeded.GetError().FormatForModel() : TEXT("")), Seeded.HasError()))
		{
			return;
		}
		const TValueOrError<FGraphDslResult, FGraphDslError> First = Read(Blueprint);
		if (!TestFalse(FString::Printf(TEXT("the first read succeeds (got: %s)"),
			First.HasError() ? *First.GetError().FormatForModel() : TEXT("")), First.HasError()))
		{
			return;
		}
		const FString FirstText = First.GetValue().Dsl;
		TestTrue(FString::Printf(TEXT("the read holds the call (got: %s)"), *FirstText),
			FirstText.Contains(ExpectedCall, ESearchCase::CaseSensitive));
		const TValueOrError<FGraphDslResult, FGraphDslError> Rewritten = BlueprintDslTest::WriteDoc(Blueprint, FirstText);
		if (!TestFalse(FString::Printf(TEXT("the read text writes back (got: %s)"),
			Rewritten.HasError() ? *Rewritten.GetError().FormatForModel() : TEXT("")), Rewritten.HasError()))
		{
			return;
		}
		const TValueOrError<FGraphDslResult, FGraphDslError> Second = Read(Blueprint);
		if (!TestFalse(FString::Printf(TEXT("the second read succeeds (got: %s)"),
			Second.HasError() ? *Second.GetError().FormatForModel() : TEXT("")), Second.HasError()))
		{
			return;
		}
		TestEqual(TEXT("the text survives the round trip"), Second.GetValue().Dsl, FirstText);
	}
END_DEFINE_SPEC(FBlueprintDslClassesSpec)

void FBlueprintDslClassesSpec::Define()
{
	AfterEach([this]()
	{
		Temp.Release();
	});

	Describe(TEXT("Served"), [this]()
	{
		for (const FServedCase& Case : ServedCases)
		{
			It(Case.TestName, [this, &Case]()
			{
				UClass* BlueprintClass = FindClass(Case.BlueprintPackage, Case.BlueprintClass);
				UClass* ParentClass = FindClass(Case.ParentPackage, Case.ParentClass);
				if (!BlueprintClass || !ParentClass)
				{
					AddInfo(FString::Printf(TEXT("%s or %s is not loaded; skipped."), Case.BlueprintClass, Case.ParentClass));
					return;
				}
				TestTrue(FString::Printf(TEXT("%s is served"), Case.BlueprintClass), UE::BlueprintDsl::IsServedBlueprintClass(BlueprintClass));
				UBlueprint* Blueprint = MakeOfClass(Case.TestName, ParentClass, BlueprintClass);
				TestTrue(TEXT("the asset has the class"), Blueprint->GetClass() == BlueprintClass);
				TestTrue(TEXT("the toolset serves the asset"), UE::BlueprintDsl::IsServedBlueprintClass(Blueprint->GetClass()));
				ExpectRoundTrip(*Blueprint, ProbeDoc, TEXT("KismetSystemLibrary.CollectGarbage"));
			});
		}
	});

	Describe(TEXT("Refused"), [this]()
	{
		for (const FRefusedCase& Case : RefusedCases)
		{
			It(Case.TestName, [this, &Case]()
			{
				UClass* AssetClass = FindClass(Case.Package, Case.Class);
				if (!AssetClass)
				{
					AddInfo(FString::Printf(TEXT("%s is not loaded; skipped."), Case.Class));
					return;
				}
				TestFalse(FString::Printf(TEXT("%s is not served"), Case.Class), UE::BlueprintDsl::IsServedBlueprintClass(AssetClass));
				// The class default object stands in for an asset: the refusal depends only on the class.
				FGraphDslError Error;
				TestNull(TEXT("the asset is refused"), RequireBlueprint(AssetClass->GetDefaultObject(), Error));
				const FString Message = Error.FormatForModel();
				TestTrue(FString::Printf(TEXT("the refusal is %s (got: %s)"), *FName(BlueprintDsl::ErrorCodes::UnsupportedAssetClass).ToString(), *Message),
					TestKit::HasErrorCode(Message, BlueprintDsl::ErrorCodes::UnsupportedAssetClass));
				TestTrue(FString::Printf(TEXT("the message says \"%s\" (got: %s)"), Case.Reason, *Message),
					Message.Contains(Case.Reason, ESearchCase::CaseSensitive));
			});
		}
	});
}
} // namespace BlueprintDslClassesTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
