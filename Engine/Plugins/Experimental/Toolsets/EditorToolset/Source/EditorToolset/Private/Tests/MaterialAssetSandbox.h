// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "MaterialToolset.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialFunction.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"

namespace MaterialToolsetTest
{
	/* Sandbox for creating scratch Material/MaterialFunction assets. Shared by
	 * MaterialToolsetTest.cpp and MaterialInstanceToolsetTest.cpp, which needs a Material with
	 * real parameters to use as a MaterialInstanceConstant's parent. */
	class FMaterialAssetSandbox : public FTestAssetSandbox
	{
	public:
		// MountPointName lets a derived sandbox (e.g. MaterialInstanceToolsetTest's) mount
		// under its own name, so two Specs whose lifetimes overlap in the same automation run
		// never contend over the same mount point.
		explicit FMaterialAssetSandbox(const TCHAR* MountPointName = TEXT("MaterialToolsetSpecTemp"))
			: FTestAssetSandbox(MountPointName)
		{
		}

		UMaterial* CreateMaterial(const TCHAR* Prefix = TEXT("Mat"))
		{
			UMaterial* Material = UMaterialToolset::CreateMaterial(Folder(), UniqueName(Prefix));
			return Material;
		}

		UMaterialFunction* CreateFunction(const TCHAR* Prefix = TEXT("Func"))
		{
			UMaterialFunction* Function = UMaterialToolset::CreateFunction(Folder(), UniqueName(Prefix));
			return Function;
		}

		/* Creates a Material with a Scalar parameter wired to Roughness and a Vector parameter
		 * wired to BaseColor. */
		UMaterial* CreateMaterialWithParams(const TCHAR* Prefix = TEXT("Mat"))
		{
			UMaterial* Material = CreateMaterial(Prefix);

			UMaterialExpressionScalarParameter* Scalar = Cast<UMaterialExpressionScalarParameter>(
				UMaterialToolset::AddExpression(Material, UMaterialExpressionScalarParameter::StaticClass(), -400, 0));
			Scalar->ParameterName = TEXT("TestScalar");
			Scalar->DefaultValue = 0.5f;

			UMaterialExpressionVectorParameter* Vector = Cast<UMaterialExpressionVectorParameter>(
				UMaterialToolset::AddExpression(Material, UMaterialExpressionVectorParameter::StaticClass(), -400, 100));
			Vector->ParameterName = TEXT("TestVector");
			Vector->DefaultValue = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);

			UMaterialToolset::ConnectToOutput(Scalar, TEXT(""), MP_Roughness);
			UMaterialToolset::ConnectToOutput(Vector, TEXT("RGB"), MP_BaseColor);
			UMaterialToolset::Recompile(Material);
			return Material;
		}

		/* As CreateMaterialWithParams, plus an unconnected Texture parameter and an unconnected
		 * StaticSwitch parameter - MaterialInstanceToolsetTest only needs them listed as
		 * parameters, not driving any output. */
		UMaterial* CreateMaterialWithAllParams(const TCHAR* Prefix = TEXT("Mat"))
		{
			UMaterial* Material = CreateMaterialWithParams(Prefix);

			UMaterialExpressionTextureObjectParameter* TextureParam = Cast<UMaterialExpressionTextureObjectParameter>(
				UMaterialToolset::AddExpression(Material, UMaterialExpressionTextureObjectParameter::StaticClass(), -400, 200));
			TextureParam->ParameterName = TEXT("TestTexture");

			UMaterialExpressionStaticSwitchParameter* SwitchParam = Cast<UMaterialExpressionStaticSwitchParameter>(
				UMaterialToolset::AddExpression(Material, UMaterialExpressionStaticSwitchParameter::StaticClass(), -400, 300));
			SwitchParam->ParameterName = TEXT("TestSwitch");

			UMaterialToolset::Recompile(Material);
			return Material;
		}
	};
}
