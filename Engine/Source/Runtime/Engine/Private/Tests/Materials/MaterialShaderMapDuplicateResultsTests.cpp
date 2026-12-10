// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "LocalVertexFactory.h"
#include "MaterialShared.h"
#include "MeshMaterialShaderType.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "RenderingThread.h"
#include "Shader.h"
#include "ShaderCompiler.h"
#include "ShaderCompilerCore.h"
#include "ShaderCompilerJobTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

/**
 * A material shader map can receive more than one finished job for the same shader, for instance when a lagging finalized clone resubmits
 * shaders the compiling map already has. The map keeps the first shader, so the code of a later result that differs from it is referenced by
 * no shader of the content. We need to make sure we handle the case properly and Finalize does not assert on it.
 */
namespace MaterialShaderMapDuplicateResultsTests
{
	static constexpr EMaterialQualityLevel::Type TestQualityLevel = EMaterialQualityLevel::High;

	static FShaderHash MakeTestHash(uint64 Value)
	{
		FShaderHash Hash;
		Hash.Hash = Value;
		return Hash;
	}

	static void SetTestOutput(FShaderCompileJob& Job, EShaderFrequency Frequency, const FShaderHash& Hash)
	{
		const EShaderPlatform Platform = Job.Key.Platform;
		Job.Input.Target = FShaderTarget(Frequency, Platform);
		Job.Output.Target = FShaderTarget(Frequency, Platform);
		Job.Output.ShaderCode.GetWriteAccess().Append({ 1, 2, 3, 4, uint8(Hash.Hash) });
		Job.Output.ShaderCode.FinalizeShaderCode();
		Job.Output.OutputHash = Hash;
		Job.Output.bSucceeded = true;
		Job.bSucceeded = true;
	}

	/** A finished job for a standalone mesh material shader, with made-up code */
	static FShaderCommonCompileJobPtr MakeMeshShaderJob(uint32 CompilingId, const FShaderType& ShaderType, const FVertexFactoryType& VertexFactoryType, const FShaderHash& Hash)
	{
		const FShaderCompileJobKey Key(&ShaderType, GMaxRHIShaderPlatform, &VertexFactoryType, 0);
		FShaderCompileJob* Job = new FShaderCompileJob(Key.MakeHash(CompilingId), CompilingId, EShaderCompileJobPriority::Normal, Key);
		SetTestOutput(*Job, ShaderType.GetFrequency(), Hash);
		return FShaderCommonCompileJobPtr(Job);
	}

	/** A finished pipeline job whose stages have made-up code with hashes StageHashBase + stage index. */
	static FShaderCommonCompileJobPtr MakePipelineJob(uint32 CompilingId, const FShaderPipelineType& PipelineType, const FVertexFactoryType& VertexFactoryType, uint64 StageHashBase)
	{
		const FShaderPipelineCompileJobKey Key(&PipelineType, GMaxRHIShaderPlatform, &VertexFactoryType, kUniqueShaderPermutationId);
		FShaderPipelineCompileJob* Job = new FShaderPipelineCompileJob(Key.MakeHash(CompilingId), CompilingId, EShaderCompileJobPriority::Normal, Key);
		for (int32 StageIndex = 0; StageIndex < Job->StageJobs.Num(); ++StageIndex)
		{
			FShaderCompileJob& StageJob = *Job->StageJobs[StageIndex];
			SetTestOutput(StageJob, StageJob.Key.ShaderType->GetFrequency(), MakeTestHash(StageHashBase + StageIndex));
		}
		Job->bSucceeded = true;
		return FShaderCommonCompileJobPtr(Job);
	}

	static void ProcessResults(FMaterialShaderMap& ShaderMap, const TArray<FShaderCommonCompileJobPtr>& Jobs)
	{
		int32 JobIndex = 0;
		float TimeBudget = TNumericLimits<float>::Max();
		while (JobIndex < Jobs.Num())
		{
			ShaderMap.ProcessCompilationResults(Jobs, JobIndex, TimeBudget);
		}
	}

	/** Hashes of every shader of the map: standalone shaders and pipeline stages, in the map and in its mesh shader maps. */
	static TSet<FShaderHash> GetReferencedHashes(const FMaterialShaderMap& ShaderMap)
	{
		TSet<FShaderHash> Hashes;
		TMap<FShaderId, TShaderRef<FShader>> ShaderList;
		ShaderMap.GetShaderList(ShaderList);
		for (const TPair<FShaderId, TShaderRef<FShader>>& Entry : ShaderList)
		{
			Hashes.Add(Entry.Value->GetOutputHash());
		}
		return Hashes;
	}

	static bool IsCodeOf(const FShaderMapResourceCode& Code, const TSet<FShaderHash>& Hashes)
	{
		return Code.ShaderHashes.Num() == Hashes.Num() && TSet<FShaderHash>(Code.ShaderHashes).Includes(Hashes);
	}

	/** BaseColor = a constant, on a transient material. */
	static TStrongObjectPtr<UMaterial> CreateTestMaterial()
	{
		TStrongObjectPtr<UMaterial> Material(NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient));
		UMaterialExpressionConstant3Vector* Constant = NewObject<UMaterialExpressionConstant3Vector>(Material.Get());
		Material->GetExpressionCollection().AddExpression(Constant);
		Constant->Material = Material.Get();
		Constant->Constant = FLinearColor(0.3f, 0.5f, 0.7f);
		Material->GetEditorOnlyData()->BaseColor.Connect(0, Constant);
		Material->UpdateCachedExpressionData();
		return Material;
	}

	/** A resource whose compiling map has no jobs in flight, so the test delivers all the results. */
	struct FCompilingShaderMap
	{
		FMaterialResource* Resource = nullptr;
		TRefCountPtr<FMaterialShaderMap> ShaderMap;

		bool Create(UMaterial& Material)
		{
			FMaterialShaderMapId ShaderMapId;
			Resource = new FMaterialResource();
			Resource->SetMaterial(&Material, nullptr, GMaxRHIShaderPlatform, TestQualityLevel);
			Resource->BuildShaderMapId(ShaderMapId, nullptr);
			Resource->CacheShaders(EMaterialShaderPrecompileMode::None);
			ShaderMap = FMaterialShaderMap::FindId(ShaderMapId, GMaxRHIShaderPlatform);
			return ShaderMap.IsValid() && ShaderMap->GetCompilingId() != 0u;
		}

		~FCompilingShaderMap()
		{
			ShaderMap.SafeRelease();
			if (Resource)
			{
				FlushRenderingCommands();
				FMaterial::DeferredDelete(Resource);
				FlushRenderingCommands();
			}
		}
	};

	/** The map's mesh shader of the type for the vertex factory, permutation 0, or null. */
	static const FShader* FindMeshShader(const FMaterialShaderMap& ShaderMap, const FVertexFactoryType& VertexFactoryType, const FShaderType* ShaderType)
	{
		const FMeshMaterialShaderMap* MeshShaders = ShaderMap.GetMeshShaderMap(&VertexFactoryType);
		return MeshShaders ? MeshShaders->GetShader(ShaderType, 0) : nullptr;
	}

	/** The map's mesh pipeline of the type for the vertex factory, or null. */
	static const FShaderPipeline* FindMeshPipeline(const FMaterialShaderMap& ShaderMap, const FVertexFactoryType& VertexFactoryType, const FShaderPipelineType* PipelineType)
	{
		const FMeshMaterialShaderMap* MeshShaders = ShaderMap.GetMeshShaderMap(&VertexFactoryType);
		return MeshShaders ? MeshShaders->GetShaderPipeline(PipelineType) : nullptr;
	}
}

// Finalizing shader map code that holds code no shader references drops that code, reports it, and keeps the referenced code in resource index order.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShaderMapResourceCodeUnreferencedCodeTest,
	"System.Engine.Materials.ShaderMapDuplicateResults.ResourceCodeDropsUnreferencedCode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FShaderMapResourceCodeUnreferencedCodeTest::RunTest(const FString& Parameters)
{
	using namespace MaterialShaderMapDuplicateResultsTests;

	const FShaderType* ShaderType = FindShaderTypeByName(FHashedName(TEXT("FHitProxyPS")));
	UTEST_NOT_NULL(TEXT("The test shader type exists"), ShaderType);

	const FShaderHash HashA = MakeTestHash(0xA1);
	const FShaderHash HashB = MakeTestHash(0xB2);
	const FShaderHash HashC = MakeTestHash(0xC3);
	const TRefCountPtr<FShaderMapResourceCode> Code = new FShaderMapResourceCode();
	for (const FShaderHash& Hash : { HashA, HashB, HashC })
	{
		FShaderCompilerOutput Output;
		Output.Target = FShaderTarget(SF_Pixel, GMaxRHIShaderPlatform);
		Output.ShaderCode.GetWriteAccess().Append({ 1, 2, 3, uint8(Hash.Hash) });
		Output.ShaderCode.FinalizeShaderCode();
		Output.OutputHash = Hash;
		Code->AddShaderCompilerOutput(Output, FShaderCompileJobKey(ShaderType, GMaxRHIShaderPlatform));
	}

	// The content references C and A, in that order; nothing references B, like the code of a discarded duplicate result.
	UTEST_EQUAL(TEXT("C gets the first resource index"), Code->AssignShaderResourceIndex(HashC), 0);
	UTEST_EQUAL(TEXT("A gets the second resource index"), Code->AssignShaderResourceIndex(HashA), 1);
	UTEST_EQUAL(TEXT("Assigning an index twice returns the same index"), Code->AssignShaderResourceIndex(HashC), 0);

	// The drop is reported by a Warning and an ensure. The ensure only fires once per session, and logs its condition, a header, a callstack
	// and blank lines as errors; Occurrences = -1 accepts any number of each, including none. With -CrashForUAT -stdout, as on the build farm,
	// it also logs "begin: stack for UAT" and "end: stack for UAT" around the callstack.
	AddExpectedMessage(TEXT("dropping the unreferenced code"), ELogVerbosity::All, EAutomationExpectedMessageFlags::Contains, -1);
	AddExpectedError(TEXT("Ensure condition failed"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("Handled ensure"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("Stack:"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("\\[Callstack\\]"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("^$"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedError(TEXT("stack for UAT"), EAutomationExpectedErrorFlags::Contains, -1);
	// The ensure also logs the (empty) script stack as a warning.
	AddExpectedMessage(TEXT("Script Stack"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);

	const TRefCountPtr<FShaderMapResourceCode> Clone = new FShaderMapResourceCode(*Code);
	Clone->Finalize();
	UTEST_EQUAL(TEXT("Finalizing keeps only the referenced code"), Clone->ShaderHashes.Num(), 2);
	UTEST_TRUE(TEXT("The code is in resource index order"), Clone->ShaderHashes[0] == HashC && Clone->ShaderHashes[1] == HashA);
	UTEST_EQUAL(TEXT("The code resources follow the hashes"), Clone->ShaderCodeResources.Num(), 2);
	UTEST_EQUAL(TEXT("The editor-only entries follow the hashes"), Clone->ShaderEditorOnlyDataEntries.Num(), 2);
	UTEST_EQUAL(TEXT("A resource index finds the code of its shader"), Clone->ShaderHashes.Find(HashA), 1);
	UTEST_EQUAL(TEXT("The unreferenced code is gone"), Clone->ShaderHashes.Find(HashB), INDEX_NONE);
	return true;
}

// A second result for a shader the map already has, with different code, keeps the first shader and doesn't add the duplicate's code.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialShaderMapDifferentDuplicateResultTest,
	"System.Engine.Materials.ShaderMapDuplicateResults.DifferentCodeDuplicate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialShaderMapDifferentDuplicateResultTest::RunTest(const FString& Parameters)
{
	using namespace MaterialShaderMapDuplicateResultsTests;

	if (!AllowShaderCompiling())
	{
		AddInfo(TEXT("Skipped: shader compiling is disabled."));
		return true;
	}
	const FShaderType* PixelShaderType = FindShaderTypeByName(FHashedName(TEXT("FHitProxyPS")));
	const FShaderType* VertexShaderType = FindShaderTypeByName(FHashedName(TEXT("FHitProxyVS")));
	if (!PixelShaderType || !VertexShaderType || !PixelShaderType->GetMeshMaterialShaderType() || !VertexShaderType->GetMeshMaterialShaderType())
	{
		AddError(TEXT("The test shader types don't exist"));
		return false;
	}
	const FVertexFactoryType& VertexFactoryType = FLocalVertexFactory::StaticType;

	const TStrongObjectPtr<UMaterial> Material = CreateTestMaterial();
	FCompilingShaderMap Compiling;
	UTEST_TRUE(TEXT("The material has a compiling map"), Compiling.Create(*Material));
	FMaterialShaderMap& ShaderMap = *Compiling.ShaderMap;
	const uint32 CompilingId = ShaderMap.GetCompilingId();

	const FShaderHash FirstHash = MakeTestHash(0x1001);
	const FShaderHash DuplicateHash = MakeTestHash(0x1002);
	const FShaderHash OtherHash = MakeTestHash(0x2001);

	ProcessResults(ShaderMap, { MakeMeshShaderJob(CompilingId, *PixelShaderType, VertexFactoryType, FirstHash) });
	const TRefCountPtr<FMaterialShaderMap> FirstClone = ShaderMap.AcquireFinalizedClone();
	const FShader* FirstCloneShader = FindMeshShader(*FirstClone, VertexFactoryType, PixelShaderType);
	if (!FirstCloneShader)
	{
		AddError(TEXT("The first clone doesn't have the shader"));
		return false;
	}
	const int32 FirstResourceIndex = FirstCloneShader->GetResourceIndex();

	// A second result for the same shader with different code, then a result for another shader so the content changes.
	ProcessResults(ShaderMap, { MakeMeshShaderJob(CompilingId, *PixelShaderType, VertexFactoryType, DuplicateHash) });
	ProcessResults(ShaderMap, { MakeMeshShaderJob(CompilingId, *VertexShaderType, VertexFactoryType, OtherHash) });

	const FShader* KeptShader = FindMeshShader(ShaderMap, VertexFactoryType, PixelShaderType);
	UTEST_TRUE(TEXT("The map keeps the first shader"), KeptShader && KeptShader->GetOutputHash() == FirstHash);
	const FShaderMapResourceCode* Code = ShaderMap.GetResourceCode();
	UTEST_FALSE(TEXT("The code of the discarded duplicate isn't added"), Code->ShaderHashes.Contains(DuplicateHash));
	UTEST_TRUE(TEXT("The compiling map's code is exactly the code of its shaders"), IsCodeOf(*Code, GetReferencedHashes(ShaderMap)));

	const TRefCountPtr<FMaterialShaderMap> SecondClone = ShaderMap.AcquireFinalizedClone();
	UTEST_TRUE(TEXT("The content changed, so the clone is new"), SecondClone != FirstClone);
	const FShaderMapResourceCode* CloneCode = SecondClone->GetResourceCode();
	UTEST_TRUE(TEXT("The clone's code is exactly the code of its shaders"), IsCodeOf(*CloneCode, GetReferencedHashes(*SecondClone)));
	const FShader* ClonedShader = FindMeshShader(*SecondClone, VertexFactoryType, PixelShaderType);
	if (!ClonedShader)
	{
		AddError(TEXT("The clone doesn't have the kept shader"));
		return false;
	}
	UTEST_EQUAL(TEXT("The kept shader keeps its resource index"), ClonedShader->GetResourceIndex(), FirstResourceIndex);
	UTEST_TRUE(TEXT("The kept shader's resource index points at its code"),
		CloneCode->ShaderHashes.IsValidIndex(ClonedShader->GetResourceIndex()) && CloneCode->ShaderHashes[ClonedShader->GetResourceIndex()] == FirstHash);
	const FShader* ClonedOtherShader = FindMeshShader(*SecondClone, VertexFactoryType, VertexShaderType);
	UTEST_TRUE(TEXT("The other shader's resource index points at its code"), ClonedOtherShader
		&& CloneCode->ShaderHashes.IsValidIndex(ClonedOtherShader->GetResourceIndex()) && CloneCode->ShaderHashes[ClonedOtherShader->GetResourceIndex()] == OtherHash);
	return true;
}

// A second result for a shader the map already has, with the same code, shares the existing code entry.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialShaderMapSameDuplicateResultTest,
	"System.Engine.Materials.ShaderMapDuplicateResults.SameCodeDuplicate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialShaderMapSameDuplicateResultTest::RunTest(const FString& Parameters)
{
	using namespace MaterialShaderMapDuplicateResultsTests;

	if (!AllowShaderCompiling())
	{
		AddInfo(TEXT("Skipped: shader compiling is disabled."));
		return true;
	}
	const FShaderType* PixelShaderType = FindShaderTypeByName(FHashedName(TEXT("FHitProxyPS")));
	if (!PixelShaderType || !PixelShaderType->GetMeshMaterialShaderType())
	{
		AddError(TEXT("The test shader type doesn't exist"));
		return false;
	}
	const FVertexFactoryType& VertexFactoryType = FLocalVertexFactory::StaticType;

	const TStrongObjectPtr<UMaterial> Material = CreateTestMaterial();
	FCompilingShaderMap Compiling;
	UTEST_TRUE(TEXT("The material has a compiling map"), Compiling.Create(*Material));
	FMaterialShaderMap& ShaderMap = *Compiling.ShaderMap;
	const uint32 CompilingId = ShaderMap.GetCompilingId();

	const FShaderHash Hash = MakeTestHash(0x3001);
	ProcessResults(ShaderMap, { MakeMeshShaderJob(CompilingId, *PixelShaderType, VertexFactoryType, Hash) });
	ProcessResults(ShaderMap, { MakeMeshShaderJob(CompilingId, *PixelShaderType, VertexFactoryType, Hash) });

	const FShaderMapResourceCode* Code = ShaderMap.GetResourceCode();
	UTEST_EQUAL(TEXT("An identical duplicate result shares the code"), Code->ShaderHashes.Num(), 1);
	UTEST_TRUE(TEXT("The code is the shader's"), IsCodeOf(*Code, GetReferencedHashes(ShaderMap)));

	const TRefCountPtr<FMaterialShaderMap> Clone = ShaderMap.AcquireFinalizedClone();
	UTEST_TRUE(TEXT("The clone's code is exactly the code of its shaders"), IsCodeOf(*Clone->GetResourceCode(), GetReferencedHashes(*Clone)));
	return true;
}

// A second result for a pipeline the map already has, with different stage code, keeps the first stages and doesn't add the duplicate's code.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialShaderMapDifferentDuplicatePipelineResultTest,
	"System.Engine.Materials.ShaderMapDuplicateResults.DifferentCodeDuplicatePipeline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialShaderMapDifferentDuplicatePipelineResultTest::RunTest(const FString& Parameters)
{
	using namespace MaterialShaderMapDuplicateResultsTests;

	if (!AllowShaderCompiling())
	{
		AddInfo(TEXT("Skipped: shader compiling is disabled."));
		return true;
	}
	const FShaderPipelineType* PipelineType = FShaderPipelineType::GetShaderPipelineTypeByName(FHashedName(TEXT("DepthNoPixelPipeline")));
	const FShaderType* OtherShaderType = FindShaderTypeByName(FHashedName(TEXT("FHitProxyPS")));
	if (!PipelineType || !OtherShaderType || !PipelineType->IsMeshMaterialTypePipeline())
	{
		AddError(TEXT("The test pipeline and shader types don't exist"));
		return false;
	}
	const FVertexFactoryType& VertexFactoryType = FLocalVertexFactory::StaticType;

	const TStrongObjectPtr<UMaterial> Material = CreateTestMaterial();
	FCompilingShaderMap Compiling;
	UTEST_TRUE(TEXT("The material has a compiling map"), Compiling.Create(*Material));
	FMaterialShaderMap& ShaderMap = *Compiling.ShaderMap;
	const uint32 CompilingId = ShaderMap.GetCompilingId();

	constexpr uint64 FirstStageHashBase = 0x4000;
	constexpr uint64 DuplicateStageHashBase = 0x5000;
	ProcessResults(ShaderMap, { MakePipelineJob(CompilingId, *PipelineType, VertexFactoryType, FirstStageHashBase) });
	const TRefCountPtr<FMaterialShaderMap> FirstClone = ShaderMap.AcquireFinalizedClone();

	ProcessResults(ShaderMap, { MakePipelineJob(CompilingId, *PipelineType, VertexFactoryType, DuplicateStageHashBase) });
	ProcessResults(ShaderMap, { MakeMeshShaderJob(CompilingId, *OtherShaderType, VertexFactoryType, MakeTestHash(0x6001)) });

	const FShaderPipeline* Pipeline = FindMeshPipeline(ShaderMap, VertexFactoryType, PipelineType);
	if (!Pipeline)
	{
		AddError(TEXT("The map doesn't have the pipeline"));
		return false;
	}
	const FShader* VertexStage = Pipeline->GetShader(SF_Vertex);
	UTEST_TRUE(TEXT("The pipeline keeps its first stage"), VertexStage && VertexStage->GetOutputHash() == MakeTestHash(FirstStageHashBase));
	const FShaderMapResourceCode* Code = ShaderMap.GetResourceCode();
	UTEST_FALSE(TEXT("The code of the discarded stage isn't added"), Code->ShaderHashes.Contains(MakeTestHash(DuplicateStageHashBase)));
	UTEST_TRUE(TEXT("The compiling map's code is exactly the code of its shaders"), IsCodeOf(*Code, GetReferencedHashes(ShaderMap)));

	const TRefCountPtr<FMaterialShaderMap> SecondClone = ShaderMap.AcquireFinalizedClone();
	UTEST_TRUE(TEXT("The clone's code is exactly the code of its shaders"), IsCodeOf(*SecondClone->GetResourceCode(), GetReferencedHashes(*SecondClone)));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
