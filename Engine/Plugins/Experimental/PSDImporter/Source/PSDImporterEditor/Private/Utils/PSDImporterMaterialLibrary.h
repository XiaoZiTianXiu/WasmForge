// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

class APSDQuadMeshActor;
class UClass;
class UMaterial;
class UMaterialExpression;
class UMaterialFunctionInterface;

class FPSDImporterMaterialLibrary
{
public:
	static UMaterialFunctionInterface* GetMaterialFunction(const TCHAR* InFunctionPath);

	static UMaterialExpression* CreateExpression(UMaterial& InMaterial, UClass& InExpressionClass);

	template<typename InExpressionType>
	static InExpressionType* CreateExpression(UMaterial& InMaterial)
	{
		return Cast<InExpressionType>(CreateExpression(InMaterial, *InExpressionType::StaticClass()));
	}

	static void ResetTexture(APSDQuadMeshActor& InQuadMeshActor);
};
