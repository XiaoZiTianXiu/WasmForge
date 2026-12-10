// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "Rendering/RenderingCommon.h"
#include "SGraphPin.h"

#define UE_API MATERIALEDITOR_API

class UMaterialGraphNode;
struct FSubstrateMaterialCompilationOutput;

struct FSubstrateWidget
{
	static UE_API const TSharedRef<SWidget> ProcessOperator(const FSubstrateMaterialCompilationOutput& CompilationOutput);
	static UE_API const TSharedRef<SWidget> ProcessOperator(const FSubstrateMaterialCompilationOutput& CompilationOutput, const TArray<FGuid>& InGuid);
	static UE_API void GetPinColor(TSharedPtr<SGraphPin>& Out, const UMaterialGraphNode* InNode);
	static UE_API FLinearColor GetConnectionColor();
	static UE_API bool HasInputSubstrateType(const UEdGraphPin* InPin);
	static UE_API bool HasOutputSubstrateType(const UEdGraphPin* InPin);
};

#undef UE_API
