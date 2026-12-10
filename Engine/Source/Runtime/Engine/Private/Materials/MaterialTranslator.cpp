// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "MaterialTranslator.h"
#include "MaterialSharedPrivate.h"
#include "Materials/Material.h"

#if WITH_EDITOR

#include "Materials/MIR/MIRModule.h"
#include "Materials/MIR/MIRModuleBuilder.h"
#include "Materials/MIRToHLSLTranslator.h"
#include "MaterialSourceTemplate.h"
#include "Materials/MaterialInsights.h"
#include "Materials/MaterialInterface.h"
#include "Materials/HLSLMaterialTranslator.h"
#include "MaterialShader.h"
#include "MaterialShaderType.h"
#include "RenderUtils.h"
#include "ShaderCompiler.h"
#include "DerivedDataCache.h"
#include "DerivedDataRequestOwner.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/ShaderKeyGenerator.h"

#endif

ENGINE_API extern bool bEnableRestrictiveMaterialMode;

static TAutoConsoleVariable<int32> CVarUsingUseNewMaterialTranslatorPrototype(
	TEXT("r.Material.Translator.EnableNew"),
	0,
	TEXT("Controls whether to enable the new material translator prototype (WIP).\n")
	TEXT(" 0: Fully disabled\n")
	TEXT(" 1: Defaults to off unless overridden by material\n")
	TEXT(" 2: Defaults to on unless overridden by material"),
	ECVF_RenderThreadSafe);

bool UE::MaterialInterface::Private::ShouldUseNewTranslator(bool bOverridden, bool bIsEnabled)
{
	const int32 Mode = CVarUsingUseNewMaterialTranslatorPrototype.GetValueOnAnyThread();
	if (bEnableRestrictiveMaterialMode || Mode == 0)
	{
		return false;
	}
	return bOverridden ? bIsEnabled : (Mode == 2);
}

static void OnNewMaterialTranslatorCVarChanged()
{
	static TOptional<int32> PreviousMode;
	const int32 CurrentMode = CVarUsingUseNewMaterialTranslatorPrototype.GetValueOnGameThread();
	if (PreviousMode.Get(CurrentMode) != CurrentMode)
	{
		UMaterial::AllMaterialsCacheResourceShadersForRendering();
	}
	PreviousMode = CurrentMode;
}

static FAutoConsoleVariableSink CNewMaterialTranslatorSink(FConsoleCommandDelegate::CreateStatic(&OnNewMaterialTranslatorCVarChanged));

#if WITH_EDITOR

// MIR translator DDC versioning.
//
// The base shader-map key string already encodes:
//   - The template hash (FMaterialSourceTemplate::GetTemplateHashString)
//   - The legacy FDevSystemGuids::MaterialTranslationDDCVersion
// both via FHLSLMaterialTranslator::AppendVersion()
//
// This local FGuid is an MIR-specific cache invalidation lever, independent of the legacy bump path.
// Bump this GUID when changing anything that affects what we serialize into MIR DDC entries
//
// When MIR is no longer experimental, promote this to FDevSystemGuids::MaterialIRTranslationDDCVersion for branch-overridable versioning.
static FGuid const GMaterialIRTranslationDDCVersion(0x9B3D5A63, 0xD70440ED, 0x82CF5F7B, 0x1B81E1DE);

static UE::DerivedData::FCacheBucket const GMaterialIRTranslationDDCBucket = UE::DerivedData::FCacheBucket(TEXT("MaterialIRTranslation"));
static UE::DerivedData::FValueId const GMaterialIRCompilationOutputId      = UE::DerivedData::FValueId::FromName("FMaterialIR_CompilationOutput");
static UE::DerivedData::FValueId const GMaterialIRShaderParamsId           = UE::DerivedData::FValueId::FromName("FMaterialIR_ShaderParams");
static UE::DerivedData::FValueId const GMaterialIREnvironmentId            = UE::DerivedData::FValueId::FromName("FMaterialIR_Environment");

// Appends a block comment to the generated HLSL encoding uniform buffer slot assignments, so they are visible when inspecting shaders in a debugger.
static void EmitDebugInfoComment(const FMaterialInsights& Insights, FString& ShaderCode)
{
	ShaderCode.Append("\n/* INSIGHTS\n");
	ShaderCode.Append("Uniform Buffer Content:\n");

	// Still close the block comment before returning even when there are no entries.
	if (Insights.UniformParameterAllocationInsights.IsEmpty())
	{
		ShaderCode.Append(TEXT("\tNo uniform parameters used by the material\n"));
		ShaderCode.Append("*/\n");
		return;
	}

	// Emit slot index, component swizzle, and parameter name for each allocated uniform so the reader can trace preshader buffer assignments.
	for (const FMaterialInsights::FUniformParameterAllocationInsight& ParamInsight : Insights.UniformParameterAllocationInsights)
	{
		ShaderCode.Appendf(TEXT(" - UniformBuffer[%d]."), ParamInsight.BufferSlotIndex);

		if (ParamInsight.ComponentType == FMaterialInsights::FUniformBufferSlotComponentType::CT_Bool)
		{
			ShaderCode.AppendChar(TEXT("xyzw")[ParamInsight.BufferSlotOffset]);
			ShaderCode.Appendf(TEXT(" (bit %d) = %s\n"), ParamInsight.BitOffset, *ParamInsight.ParameterName.ToString());
		}
		else
		{
			for (uint32 i = 0; i < ParamInsight.ComponentsCount; ++i)
			{
				check(ParamInsight.BufferSlotOffset + i < 4);
				ShaderCode.AppendChar(TEXT("xyzw")[ParamInsight.BufferSlotOffset + i]);
			}
			ShaderCode.Appendf(TEXT(" = %s."), *ParamInsight.ParameterName.ToString());
			for (uint32 i = 0; i < ParamInsight.ComponentsCount; ++i)
			{
				check(i < 4);
				ShaderCode.AppendChar(TEXT("xyzw")[i]);
			}
			ShaderCode.AppendChar('\n');
		}
	}

	ShaderCode.Append("*/\n");
}

bool TranslateMaterialToMIR(const FTranslateMaterialParams& Params, MIR::FModule& OutModule, FMaterialCompilationOutput& OutCompilationOutput)
{
	if (Params.OutCompileErrors) { Params.OutCompileErrors->Empty(); }
	if (Params.OutErrorExpressions) { Params.OutErrorExpressions->Empty(); }

	UMaterialInterface* MaterialInterface = Params.Material->GetMaterialInterface();

	TArray<UMaterialExpressionCustomOutput*> CustomOutputExpressions;
	Params.Material->GatherCustomOutputExpressions(CustomOutputExpressions);

	MIR::FModuleBuildParams BuildParams = {
		.MaterialInterface = MaterialInterface,
		.ShaderPlatform = Params.Material->GetShaderPlatform(),
		.TargetPlatform = Params.TargetPlatform,
		.FeatureLevel = Params.FeatureLevel,
		.QualityLevel = Params.QualityLevel,
		.BlendMode = Params.Material->GetBlendMode(),
		.StaticParameters = Params.StaticParameters,
		.PreviewExpression = Params.PreviewExpression,
		.Profile = MaterialInterface->GetTranslatorProfile(),
		.bIsPreviewMaterial = Params.Material->IsPreview(),
		.bDefaultParametersHalf = MaterialInterface->GetMaterial() != nullptr && MaterialInterface->GetMaterial()->FloatPrecisionMode == EMaterialFloatPrecisionMode::MFPM_Half_WithShaderParameters,
		.CustomOutputExpressions = MoveTemp(CustomOutputExpressions)
	};

	BuildParams.TargetInsights = Params.TargetInsights;

	// Errors produced here end up in OutModule and are forwarded to the Out* arrays above; the caller sees false and inspects them.
	MIR::FModuleBuilder Builder { BuildParams };
	if (!Builder.Build(&OutModule))
	{
		for (const MIR::FModule::FError& Error : OutModule.GetErrors())
		{
			if (Params.OutErrorExpressions)
			{
				Params.OutErrorExpressions->Push(Error.Expression);
			}
			if (Params.OutCompileErrors)
			{
				Params.OutCompileErrors->Push(Error.Message);
			}
		}
		return false;
	}

	OutCompilationOutput = OutModule.GetCompilationOutput();
	return true;
}

static bool TranslateMaterialToHLSL_Legacy(const FTranslateMaterialParams& Params, FMaterialCompilationOutput& OutCompilationOutput, TRefCountPtr<FSharedShaderCompilerEnvironment>& OutMaterialEnvironment);
static bool TranslateMaterialToHLSL_MIR(FTranslateMaterialParams const& Params, FMaterialCompilationOutput& OutCompilationOutput, TRefCountPtr<FSharedShaderCompilerEnvironment>& OutMaterialEnvironment);

bool TranslateMaterialToHLSL(const FTranslateMaterialParams& Params, FMaterialCompilationOutput& OutCompilationOutput, TRefCountPtr<FSharedShaderCompilerEnvironment>& OutMaterialEnvironment)
{
	const bool bUseNew = Params.ShaderMapId->bUsingNewHLSLGenerator && !bEnableRestrictiveMaterialMode;
	const int32 CvarMode = CVarUsingUseNewMaterialTranslatorPrototype.GetValueOnGameThread();
	if (bUseNew && CvarMode == 1)
	{
		UE_LOGF(LogMaterial, Display, "Overriding default material translator to use MIR for '%ls'.", *Params.Material->GetMaterialInterface()->GetFullName());
	}
	else if (!bUseNew && CvarMode == 2)
	{
		UE_LOGF(LogMaterial, Display, "Overriding default material translator to use legacy for '%ls'.", *Params.Material->GetMaterialInterface()->GetFullName());
	}

	// If using the old translator early out.
	if (!bUseNew)
	{
		return TranslateMaterialToHLSL_Legacy(Params, OutCompilationOutput, OutMaterialEnvironment);
	}

	return TranslateMaterialToHLSL_MIR(Params, OutCompilationOutput, OutMaterialEnvironment);
}

// Drives the legacy HLSL translator for materials that do not use the MIR path.
// FHLSLMaterialTranslator is single-use: after Translate() returns RetryWithoutDDC we
// placement-new a fresh instance on the same storage to avoid a heap allocation.
static bool TranslateMaterialToHLSL_Legacy(const FTranslateMaterialParams& Params, FMaterialCompilationOutput& OutCompilationOutput, TRefCountPtr<FSharedShaderCompilerEnvironment>& OutMaterialEnvironment)
{
	const FMaterialShaderMapId& ShaderMapId = *Params.ShaderMapId;
	FString DDCKeyString = GetMaterialShaderMapKeyString(ShaderMapId, FConservativeShaderParameters(Params.Material), Params.Material->GetShaderPlatform(), false);
	FHLSLMaterialTranslator Translator(Params.Material, OutCompilationOutput, *Params.StaticParameters, Params.Material->GetShaderPlatform(), Params.Material->GetQualityLevel(), ShaderMapId.FeatureLevel, Params.TargetPlatform, &ShaderMapId.SubstrateCompilationConfig, DDCKeyString);
	EHLSLMaterialTranslatorResult Result = Translator.Translate(false);

	if (Result == EHLSLMaterialTranslatorResult::RetryWithoutDDC)
	{
		OutCompilationOutput = {};
		Translator.~FHLSLMaterialTranslator();
		new (&Translator) FHLSLMaterialTranslator(Params.Material, OutCompilationOutput, *Params.StaticParameters, Params.Material->GetShaderPlatform(), Params.Material->GetQualityLevel(), ShaderMapId.FeatureLevel, Params.TargetPlatform, &ShaderMapId.SubstrateCompilationConfig, DDCKeyString);
		Result = Translator.Translate(true);
	}

	if (Result != EHLSLMaterialTranslatorResult::Success)
	{
		return false;
	}

	OutMaterialEnvironment = new FSharedShaderCompilerEnvironment();
	OutMaterialEnvironment->TargetPlatform = Params.TargetPlatform;
	Translator.GetMaterialEnvironment(Params.Material->GetShaderPlatform(), *OutMaterialEnvironment);

	// Register under the virtual path that .usf shaders #include; the exact path is hardcoded in the base shader files.
	FString MaterialShaderCode = Translator.GetMaterialShaderCode();
	OutMaterialEnvironment->IncludeVirtualPathToContentsMap.Add(TEXT("/Engine/Generated/Material.ush"), MoveTemp(MaterialShaderCode));

	return true;
}

// Drives the MIR translation path: builds the MIR module, lowers it to HLSL snippets,
// resolves them into the material template, and registers the result for shader compilation.
static bool TranslateMaterialToHLSL_MIR(FTranslateMaterialParams const& Params, FMaterialCompilationOutput& OutCompilationOutput, TRefCountPtr<FSharedShaderCompilerEnvironment>& OutMaterialEnvironment)
{
	using namespace UE::DerivedData;

	FMaterial* const Material = Params.Material;
	UMaterialInterface* const MaterialInterface = Material->GetMaterialInterface();
	EShaderPlatform const ShaderPlatform = Material->GetShaderPlatform();

	STAT(double TotalTime = FPlatformTime::Seconds());
	STAT(double TranslationOnlyTime = 0.0);
	STAT(double DDCRequestSerializeTime = 0.0);

	// DDC is disabled for preview and transient materials, same policy as the legacy translator (HLSLMaterialTranslator.cpp:1200-1208).
	static bool const bNoMaterialTranslationDDC = FParse::Param(FCommandLine::Get(), TEXT("nomaterialtranslationddc"));
	bool const bDisableDDC = bNoMaterialTranslationDDC || Material->IsPreview() || !Material->IsPersistent();

	// Build the DDC key from the shader map key string plus a MIR-specific suffix.
 	// Bumping the local GMaterialIRTranslationDDCVersion invalidates only MIR entries.
	// Bumping the legacy MaterialTranslationDDCVersion invalidates both.
	FString DDCKeyString = GetMaterialShaderMapKeyString(*Params.ShaderMapId, FConservativeShaderParameters(Material), ShaderPlatform, false);
	DDCKeyString += TEXT("_MIR_");
	DDCKeyString += GMaterialIRTranslationDDCVersion.ToString(EGuidFormats::Digits);
	FIoHash const DDCKeyHash = FIoHash::HashBuffer(MakeMemoryView(FTCHARToUTF8(DDCKeyString)));
	FCacheKey const DDCCacheKey{ GMaterialIRTranslationDDCBucket, DDCKeyHash };

	UE_LOG(LogMaterial, Warning, TEXT("[MIRDIAG] TranslateMaterialToHLSL_MIR ENTER material=%s bDisableDDC=%d MIR_DDCKeyHash=%s"),
		*MaterialInterface->GetName(), bDisableDDC ? 1 : 0, *LexToString(DDCKeyHash));

	// Shared finalization: resolves the material template using ShaderStringParameters and registers Material.ush.
	// Runs on both DDC hit and miss because the template hash is part of the DDC key, so the resolved output
	// is deterministic given (ShaderStringParameters, template). Done after either branch fills the map.
	auto FinalizeShaderCode = [&](TMap<FString, FString>& ShaderStringParameters)
	{
		int32 LineNumber;
		FStringTemplateResolver Resolver = FMaterialSourceTemplate::Get().BeginResolve(ShaderPlatform, &LineNumber);
		ShaderStringParameters.Add({ TEXT("line_number"), FString::Printf(TEXT("%u"), LineNumber) });
		Resolver.SetParameterMap(&ShaderStringParameters);

		FString MaterialShaderCode = Resolver.Finalize();
		if (Params.TargetInsights)
		{
			EmitDebugInfoComment(*Params.TargetInsights, MaterialShaderCode);
			Params.TargetInsights->New_ShaderStringParameters = ShaderStringParameters;
		}
		OutMaterialEnvironment->IncludeVirtualPathToContentsMap.Add(TEXT("/Engine/Generated/Material.ush"), MoveTemp(MaterialShaderCode));
	};

	// ----- DDC GET -----
	if (!bDisableDDC)
	{
		bool bDDCHit = false;
		FMaterialCompilationOutput DDCCompilationOutput;
		TMap<FString, FString> DDCShaderStringParameters;
		FShaderCompilerEnvironment DDCEnvironment;

		FRequestOwner DDCRequestOwner{ EPriority::Highest };
		FCacheGetRequest Request;
		Request.Name = MaterialInterface->GetName();
		Request.Key = DDCCacheKey;
		Request.Policy = ECachePolicy::Default;

		GetCache().Get(
			{ Request },
			DDCRequestOwner,
			[&](FCacheGetResponse&& Response)
			{
				if (Response.Status != EStatus::Ok)
				{
					return;
				}

				FSharedBuffer const CompOutputBuf   = Response.Record.GetValue(GMaterialIRCompilationOutputId).GetData().Decompress();
				FSharedBuffer const ShaderParamsBuf = Response.Record.GetValue(GMaterialIRShaderParamsId).GetData().Decompress();
				FSharedBuffer const EnvBuf          = Response.Record.GetValue(GMaterialIREnvironmentId).GetData().Decompress();

				if (CompOutputBuf.IsNull() || ShaderParamsBuf.IsNull() || EnvBuf.IsNull())
				{
					return;
				}

				STAT(double const SerializeStart = FPlatformTime::Seconds());

				// FMaterialCompilationOutput uses memory-image serialization (matches legacy HLSLMaterialTranslator.cpp:15032-15040).
				FShaderMapPointerTable PointerTable;
				FPlatformTypeLayoutParameters LayoutParams;
				LayoutParams.InitializeForPlatform(Params.TargetPlatform);
				FMemoryReaderView CompOutputReader{ TArrayView<uint8 const>{ (uint8 const*)CompOutputBuf.GetData(), (int32)CompOutputBuf.GetSize() } };
				FMemoryImageObject LoadedContent = FMemoryImageResult::LoadFromArchive(CompOutputReader, StaticGetTypeLayoutDesc<FMaterialCompilationOutput>(), &PointerTable, LayoutParams);
				DDCCompilationOutput = *(FMaterialCompilationOutput*)LoadedContent.Object;

				FMemoryReaderView ShaderParamsReader{ TArrayView<uint8 const>{ (uint8 const*)ShaderParamsBuf.GetData(), (int32)ShaderParamsBuf.GetSize() } };
				ShaderParamsReader << DDCShaderStringParameters;

				FMemoryReaderView EnvReader{ TArrayView<uint8 const>{ (uint8 const*)EnvBuf.GetData(), (int32)EnvBuf.GetSize() } };
				EnvReader << DDCEnvironment;

				STAT(DDCRequestSerializeTime = FPlatformTime::Seconds() - SerializeStart);
				bDDCHit = true;
			});

		DDCRequestOwner.Wait();

		UE_LOG(LogMaterial, Warning, TEXT("[MIRDIAG] MIR DDC %s for %s"), bDDCHit ? TEXT("HIT") : TEXT("MISS"), *MaterialInterface->GetName());

		if (bDDCHit)
		{
			OutCompilationOutput = MoveTemp(DDCCompilationOutput);
			OutMaterialEnvironment = new FSharedShaderCompilerEnvironment();
			OutMaterialEnvironment->TargetPlatform = Params.TargetPlatform;
			OutMaterialEnvironment->Merge(DDCEnvironment);
			FinalizeShaderCode(DDCShaderStringParameters);
#if STATS
			GShaderCompilerStats->IncrementMaterialCacheHit();
			TotalTime = FPlatformTime::Seconds() - TotalTime;
			GShaderCompilerStats->IncrementMaterialTranslated(TotalTime, 0.0, DDCRequestSerializeTime);
			INC_FLOAT_STAT_BY(STAT_ShaderCompiling_HLSLTranslation, (float)TotalTime);
#endif
			return true;
		}
	}

	// ----- DDC MISS: full MIR translation -----
	STAT(double const TranslationOnlyStart = FPlatformTime::Seconds());

	// Build MIR first. OutCompilationOutput and error arrays are populated by TranslateMaterialToMIR before we touch HLSL.
	MIR::FModule Module;
	if (!TranslateMaterialToMIR(Params, Module, OutCompilationOutput))
	{
		return false;
	}

	// Allocate the environment before translation so the HLSL translator can write platform defines and texture bindings into it.
	OutMaterialEnvironment = new FSharedShaderCompilerEnvironment();

	// Keyed HLSL snippets produced by translation, substituted into the material template to produce the final source.
	TMap<FString, FString> ShaderStringParameters;

	// Converts MIR instructions to HLSL snippets and writes platform-specific defines into OutMaterialEnvironment.
	FMaterialIRToHLSLTranslation Translation{
		.Module = &Module,
		.Material = Material,
		.StaticParameters = Params.StaticParameters,
		.TargetPlatform = Params.TargetPlatform,
	};
	Translation.Run(ShaderStringParameters, *OutMaterialEnvironment);

	STAT(TranslationOnlyTime = FPlatformTime::Seconds() - TranslationOnlyStart);

	// ----- DDC PUT -----
	if (!bDisableDDC)
	{
		FCacheRecordBuilder RecordBuilder{ DDCCacheKey };

		// CompilationOutput: memory-image (matches legacy PushResultsToDDC, HLSLMaterialTranslator.cpp:15059-15074).
		FBufferArchive CompOutputArchive;
		{
			FShaderMapPointerTable PointerTable;
			FMemoryImage MemoryImage;
			MemoryImage.PrevPointerTable = &PointerTable;
			MemoryImage.PointerTable = &PointerTable;
			MemoryImage.TargetLayoutParameters.InitializeForArchive(CompOutputArchive);

			FMemoryImageWriter Writer(MemoryImage);
			Writer.WriteRootObject(&OutCompilationOutput, StaticGetTypeLayoutDesc<FMaterialCompilationOutput>());

			FMemoryImageResult MemoryImageResult;
			MemoryImage.Flatten(MemoryImageResult, true);
			MemoryImageResult.SaveToArchive(CompOutputArchive);
		}
		RecordBuilder.AddValue(GMaterialIRCompilationOutputId, FSharedBuffer::MakeView(CompOutputArchive.GetData(), CompOutputArchive.Num()));

		FBufferArchive ShaderParamsArchive;
		ShaderParamsArchive << ShaderStringParameters;
		RecordBuilder.AddValue(GMaterialIRShaderParamsId, FSharedBuffer::MakeView(ShaderParamsArchive.GetData(), ShaderParamsArchive.Num()));

		FBufferArchive EnvArchive;
		EnvArchive << static_cast<FShaderCompilerEnvironment&>(*OutMaterialEnvironment);
		RecordBuilder.AddValue(GMaterialIREnvironmentId, FSharedBuffer::MakeView(EnvArchive.GetData(), EnvArchive.Num()));

		FRequestOwner PushOwner{ EPriority::Normal };
		FCachePutRequest PutRequest{ { MaterialInterface->GetName() }, RecordBuilder.Build(), ECachePolicy::Default };
		GetCache().Put({ PutRequest }, PushOwner);
		PushOwner.KeepAlive();
	}

	// LineNumber is where material code starts in the template, needed to remap shader compiler error line numbers back to the source.
	FinalizeShaderCode(ShaderStringParameters);

#if STATS
	TotalTime = FPlatformTime::Seconds() - TotalTime;
	GShaderCompilerStats->IncrementMaterialTranslated(TotalTime, TranslationOnlyTime, 0.0);
	INC_FLOAT_STAT_BY(STAT_ShaderCompiling_HLSLTranslation, (float)TotalTime);
#endif

	return true;
}

void AppendMaterialIRTranslationVersion(FShaderKeyGenerator& KeyGen, EShaderPlatform Platform)
{
	KeyGen.AppendDebugText(TEXT("_MIRVer_"));
	KeyGen.Append(GMaterialIRTranslationDDCVersion);
	KeyGen.AppendSeparator();

	// The web shader platforms translate texture samples differently (shader mip bias, see MIR::FEmitter::TextureSample); a
	// change to that translation takes a new value here, which re-keys those platforms' MIR material shader maps only.
	if (IsWebGPUShaderPlatform(Platform))
	{
		static const FGuid WebMaterialIRTranslationVersion(0x6C2F81D7, 0x4E9B4A35, 0x9D07E2B8, 0xA3154F6C);
		KeyGen.AppendDebugText(TEXT("_WebMIRVer_"));
		KeyGen.Append(WebMaterialIRTranslationVersion);
		KeyGen.AppendSeparator();
	}

	// The platforms where the distance-field nodes take the web fallback (UsesWebDistanceFieldFallback: the web platforms
	// without distance fields and the editor's previews of them), so their MIR material keys change and the desktop web tier's
	// do not. Keyed on that predicate alone and appended right after the term above, as before, so the cooked tiers' keys are
	// unchanged
	if (UsesWebDistanceFieldFallback(Platform))
	{
		static const FGuid WebIRDistanceFieldFallbackVersion(0x2A9D6E43, 0x71B54C8F, 0xA6E0D3B1, 0x48C27F95);
		KeyGen.AppendDebugText(TEXT("_WebMIRDFFallback_"));
		KeyGen.Append(WebIRDistanceFieldFallbackVersion);
		// and the fallback values themselves (RenderUtils.h WebDistanceFieldFallback), so a change of one re-keys by itself
		for (const float Value : { WebDistanceFieldFallback::DistanceToNearestSurface, WebDistanceFieldFallback::GradientX,
			WebDistanceFieldFallback::GradientY, WebDistanceFieldFallback::GradientZ, WebDistanceFieldFallback::ApproxAO })
		{
			uint32 Bits = 0;
			FMemory::Memcpy(&Bits, &Value, sizeof(Bits));
			KeyGen.AppendHex(Bits);
		}
		KeyGen.AppendSeparator();
	}
}

#endif // WITH_EDITOR
