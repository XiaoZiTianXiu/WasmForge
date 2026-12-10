// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/MathFwd.h"

class UMaterialExpression;
struct FExpressionInput;

class FPSDImporterMaterialNodeArranger
{
public:
	static void ArrangeNodes(const FExpressionInput& InMaterialChannelInput);

private:
	static void ArrangeNodes(UMaterialExpression& InExpression, FIntPoint InPosition);
};
