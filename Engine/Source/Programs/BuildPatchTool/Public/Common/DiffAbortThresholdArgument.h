// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "Interfaces/ToolMode.h"

namespace BuildPatchTool
{
	class FDiffAbortThresholdArgument
	{
	public:
		static TOptional<BuildPatchServices::FDiffAbortThreshold> Parse(BuildPatchTool::IToolMode& ToolMode, const TArray<FString>& Switches);
	private:
		static BuildPatchServices::FDiffAbortThreshold ClampToSaneRange(const FString& DiffAbortThresholdRaw, const BuildPatchServices::FDiffAbortThreshold& DiffAbortThreshold);
	};

}

