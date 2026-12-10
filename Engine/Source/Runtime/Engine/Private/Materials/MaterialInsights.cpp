// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Materials/MaterialInsights.h"

FMaterialInsights::FMaterialInsights()
{
}

void FMaterialInsights::Empty()
{
	ConnectionInsights.Empty();
	UniformParameterAllocationInsights.Empty();
	IRString.Empty();
	Legacy_ShaderStringParameters.Empty();
	LegacyHLSLCode.Empty();
	New_ShaderStringParameters.Empty();
	NewHLSLCode.Empty();
}

