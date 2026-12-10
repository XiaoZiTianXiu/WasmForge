// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Cache/UnrealCanvasConverterProcess.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasConverterJobOrder,
	"UnrealCanvas.AssetCache.ConverterJobOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasConverterJobOrder::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvas::Converter;
	TArray<FString> Names = {
		MakeJobName(/*bUrgent=*/false, 1, TEXT("bbbb_mesh3")),
		MakeJobName(/*bUrgent=*/true, 7, TEXT("cccc_splat1")),
		MakeJobName(/*bUrgent=*/false, 2, TEXT("aaaa_mesh3")),
		MakeJobName(/*bUrgent=*/true, 12, TEXT("dddd_mesh3")),
	};
	Names.Sort();
	TestTrue(TEXT("The converter takes urgent jobs first, in the order they were sent"),
		Names[0].EndsWith(TEXT("cccc_splat1")) && Names[1].EndsWith(TEXT("dddd_mesh3")));
	TestTrue(TEXT("then background jobs, in the order they were sent"),
		Names[2].EndsWith(TEXT("bbbb_mesh3")) && Names[3].EndsWith(TEXT("aaaa_mesh3")));
	TestFalse(TEXT("The editor is not a converter"), IsConverterProcess());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasConverterJobFiles,
	"UnrealCanvas.AssetCache.ConverterJobFiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasConverterJobFiles::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvas::Converter;
	FJobSpec Spec;
	Spec.Kind = TEXT("splat");
	Spec.FilePath = TEXT("D:/Storage/blobs/ab/cd/abcd/garden \"scan\".ply");
	Spec.Hash = TEXT("abcd");
	Spec.Folder = TEXT("/MerlinCache/Splats/abcd_splat1");
	Spec.AssetName = TEXT("S_abcd");
	Spec.DiskRoot = TEXT("D:/Storage/unreal-cache");
	FJobSpec Read;
	TestTrue(TEXT("A job reads back"), JobFromJson(JobToJson(Spec), Read));
	TestEqual(TEXT("with its file"), Read.FilePath, Spec.FilePath);
	TestEqual(TEXT("its folder"), Read.Folder, Spec.Folder);
	TestEqual(TEXT("and the disk folder the mount maps to"), Read.DiskRoot, Spec.DiskRoot);
	TestFalse(TEXT("A job missing a field is refused"), JobFromJson(TEXT("{\"kind\":\"splat\"}"), Read));

	FJobResult Converted;
	Converted.Primary = TEXT("/MerlinCache/Meshes/abcd_mesh3/hero/StaticMeshes/hero.hero");
	Converted.Siblings = { TEXT("/MerlinCache/Meshes/abcd_mesh3/hero/Materials/M.M") };
	Converted.Seconds = 28.5;
	FJobResult Answer;
	TestTrue(TEXT("An answer reads back"), ResultFromJson(ResultToJson(Converted), Answer));
	TestEqual(TEXT("with its primary"), Answer.Primary, Converted.Primary);
	TestTrue(TEXT("its siblings"), Answer.Siblings == Converted.Siblings);
	TestEqual(TEXT("and how long the import took"), Answer.Seconds, Converted.Seconds);

	FJobResult Failed;
	Failed.Error = TEXT("Interchange produced no static/skeletal mesh");
	FJobResult FailedAnswer;
	TestTrue(TEXT("A failed import reads back"), ResultFromJson(ResultToJson(Failed), FailedAnswer));
	TestTrue(TEXT("with no primary"), FailedAnswer.Primary.IsEmpty());
	TestFalse(TEXT("as one the editor must not import again"), FailedAnswer.bCannotConvert);
	TestEqual(TEXT("and the converter's error"), FailedAnswer.Error, Failed.Error);

	FJobResult Unconverted;
	Unconverted.Error = TEXT("the converter has no importer for kind 'usd'");
	Unconverted.bCannotConvert = true;
	FJobResult UnconvertedAnswer;
	TestTrue(TEXT("A job the converter could not run reads back"), ResultFromJson(ResultToJson(Unconverted), UnconvertedAnswer));
	TestTrue(TEXT("as one the editor imports itself"), UnconvertedAnswer.bCannotConvert);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
