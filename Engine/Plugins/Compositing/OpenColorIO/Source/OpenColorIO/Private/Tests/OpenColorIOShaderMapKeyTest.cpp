// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "OpenColorIOShader.h"
#include "OpenColorIOShared.h"
#include "ShaderParameterMetadataBuilder.h"

namespace UE::OpenColorIO::Tests
{
	/** Mimics UOpenColorIOColorTransform::BuildShaderParamMetadata: the built-in struct, then the transform's LUTs. */
	static TUniquePtr<FShaderParametersMetadata> BuildMetadata(int32 InTextureCount)
	{
		static const TCHAR* TextureNames[] = { TEXT("Ocio_lut1d_0"), TEXT("Ocio_lut1d_1") };
		static const TCHAR* SamplerNames[] = { TEXT("Ocio_lut1d_0Sampler"), TEXT("Ocio_lut1d_1Sampler") };
		check(InTextureCount <= UE_ARRAY_COUNT(TextureNames));

		FShaderParametersMetadataBuilder Builder;
		Builder.AddIncludedStruct<FOpenColorIOPixelShaderParameters>();

		for (int32 Index = 0; Index < InTextureCount; ++Index)
		{
			Builder.AddTexture(TextureNames[Index], TEXT("Texture2D"));
			Builder.AddSampler(SamplerNames[Index], TEXT("SamplerState"));
		}

		return TUniquePtr<FShaderParametersMetadata>(Builder.Build(FShaderParametersMetadata::EUseCase::ShaderParameterStruct, TEXT("")));
	}

	static FOpenColorIOShaderMapId MakeShaderMapId(const FShaderParametersMetadata& InMetadata)
	{
		FOpenColorIOShaderMapId Id;
		Id.FeatureLevel = ERHIFeatureLevel::SM5;
		Id.ShaderCodeAndConfigHash = TEXT("OpenColorIOShaderMapKeyTest");
		Id.ParameterLayoutHash = InMetadata.GetLayoutHash();

		return Id;
	}

	static FString MakeKeyString(const FOpenColorIOShaderMapId& InId)
	{
		FString KeyString;
		InId.AppendKeyString(GMaxRHIShaderPlatform, KeyString);
		return KeyString;
	}
}

/** Guards the only path by which the transform's runtime-built parameter layout reaches the shader map key (UE-398434). */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenColorIOShaderMapKeyLayoutTest, "System.Plugins.OpenColorIO.ShaderMapKeyCoversParameterLayout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenColorIOShaderMapKeyLayoutTest::RunTest(const FString& Parameters)
{
	using namespace UE::OpenColorIO::Tests;

	const TUniquePtr<FShaderParametersMetadata> OneTexture = BuildMetadata(1);
	const TUniquePtr<FShaderParametersMetadata> TwoTextures = BuildMetadata(2);
	const TUniquePtr<FShaderParametersMetadata> OneTextureAgain = BuildMetadata(1);

	const FOpenColorIOShaderMapId OneTextureId = MakeShaderMapId(*OneTexture);
	const FOpenColorIOShaderMapId TwoTexturesId = MakeShaderMapId(*TwoTextures);
	const FOpenColorIOShaderMapId OneTextureAgainId = MakeShaderMapId(*OneTextureAgain);

	TestNotEqual(TEXT("Differing parameter layouts must produce differing keys"), MakeKeyString(OneTextureId), MakeKeyString(TwoTexturesId));
	TestEqual(TEXT("An identical parameter layout must produce an identical key"), MakeKeyString(OneTextureId), MakeKeyString(OneTextureAgainId));

	// FindId matches in-memory shader maps through operator==, which must partition the same way the key does.
	TestFalse(TEXT("Differing parameter layouts must not compare equal"), OneTextureId == TwoTexturesId);
	TestTrue(TEXT("An identical parameter layout must compare equal"), OneTextureId == OneTextureAgainId);

	// The above only proves the id is consumed. This proves the resource still produces it.
	FOpenColorIOTransformResource Resource;
	FShaderParametersMetadata* ResourceMetadata = BuildMetadata(1).Release();
	Resource.SetupResource(ERHIFeatureLevel::SM5, FString(), FString(), FString(), TEXT("LayoutTestTransform"), NAME_None, ResourceMetadata);

	FOpenColorIOShaderMapId ResourceId;
	Resource.GetShaderMapId(GMaxRHIShaderPlatform, nullptr, ResourceId);

	TestEqual(TEXT("GetShaderMapId must carry the resource's parameter layout hash"), ResourceId.ParameterLayoutHash, ResourceMetadata->GetLayoutHash());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
