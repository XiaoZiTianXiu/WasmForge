// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/List.h"
#include "GlobalShader.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "RHI.h"
#include "Shader.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShaderRefSortKeyMatchesResourceTest,
	"System.RenderCore.Shaders.ShaderRefSortKeyMatchesResource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FShaderRefSortKeyMatchesResourceTest::RunTest(const FString& Parameters)
{
	if (GUsingNullRHI || !GDynamicRHI || !FApp::CanEverRender())
	{
		AddInfo(TEXT("Skipped: needs compiled global shaders, which the null RHI does not provide."));
		return true;
	}

	const FGlobalShaderMap* GlobalShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);
	if (!TestNotNull(TEXT("Global shader map"), GlobalShaderMap))
	{
		return false;
	}

	int32 NumChecked = 0;
	int32 NumNonZero = 0;
	for (TLinkedList<FShaderType*>::TIterator It(FShaderType::GetTypeList()); It; It.Next())
	{
		FShaderType* ShaderType = *It;
		if (ShaderType->GetGlobalShaderType() == nullptr)
		{
			continue;
		}

		for (int32 PermutationId = 0; PermutationId < ShaderType->GetPermutationCount(); ++PermutationId)
		{
			const TShaderRef<FShader> Shader = GlobalShaderMap->GetShader(ShaderType, PermutationId);
			if (!Shader.IsValid() || Shader.GetResource() == nullptr)
			{
				continue;
			}

			const uint32 ExpectedSortKey = Shader.GetResource()->GetSortKey(Shader->GetResourceIndex());
			if (Shader.GetSortKey() != ExpectedSortKey)
			{
				AddError(FString::Printf(TEXT("%s permutation %d: TShaderRef sort key %u does not match the resource sort key %u"), ShaderType->GetName(), PermutationId, Shader.GetSortKey(), ExpectedSortKey));
				return false;
			}

			++NumChecked;
			NumNonZero += ExpectedSortKey != 0 ? 1 : 0;
		}
	}

	TestTrue(TEXT("At least one global shader was checked"), NumChecked > 0);
	TestTrue(TEXT("Sort keys derive from shader hashes, so they cannot all be zero"), NumNonZero > 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
