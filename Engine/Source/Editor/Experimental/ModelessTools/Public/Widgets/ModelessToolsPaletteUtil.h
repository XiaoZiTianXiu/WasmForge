// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "HAL/PlatformCrt.h"

namespace UE::ModelessTools
{

/**
 * Converts a raw tool FName string into a human-readable button label.
 *
 * Strips a leading "Begin" prefix, strips a leading "TangentSpline" prefix
 * (since these tools live under the Tangent Spline tab/group already and the
 * prefix is redundant in the button text), strips a trailing "Tool" suffix,
 * and inserts spaces at camelCase boundaries (an uppercase letter that
 * follows a lowercase letter). For example:
 *   "BeginConvertMegaMeshTool"          -> "Convert Mega Mesh"
 *   "BeginCreateMegaMeshRectangleTool"  -> "Create Mega Mesh Rectangle"
 *   "BeginAddModifierTool"              -> "Add Modifier"
 *   "TangentSplineSelectAllPointsTool"  -> "Select All Points"
 *   "TangentSplineSplitSegmentTool"     -> "Split Segment"
 */
inline FString MakeFriendlyToolLabel(const FString& ToolName)
{
	FString Working = ToolName;

	static const FString BeginPrefix(TEXT("Begin"));
	static const FString TangentSplinePrefix(TEXT("TangentSpline"));
	static const FString ToolSuffix(TEXT("Tool"));

	if (Working.StartsWith(BeginPrefix, ESearchCase::CaseSensitive))
	{
		Working.RightChopInline(BeginPrefix.Len(), EAllowShrinking::No);
	}
	if (Working.StartsWith(TangentSplinePrefix, ESearchCase::CaseSensitive))
	{
		Working.RightChopInline(TangentSplinePrefix.Len(), EAllowShrinking::No);
	}
	if (Working.EndsWith(ToolSuffix, ESearchCase::CaseSensitive))
	{
		Working.LeftChopInline(ToolSuffix.Len(), EAllowShrinking::No);
	}

	FString Result;
	Result.Reserve(Working.Len() + 4);
	for (int32 Idx = 0; Idx < Working.Len(); ++Idx)
	{
		const TCHAR Ch = Working[Idx];
		if (Idx > 0 && FChar::IsUpper(Ch) && FChar::IsLower(Working[Idx - 1]))
		{
			Result.AppendChar(TEXT(' '));
		}
		Result.AppendChar(Ch);
	}
	return Result;
}

} // namespace UE::ModelessTools
