// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include "Templates/SharedPointer.h"

namespace UE::Insights { class ITableTreeViewPreset; }

namespace UE::Insights::MemoryProfiler
{

class SMemAllocTableTreeView;

class FMemAllocTableViewPresets
{
public:
	static TSharedRef<ITableTreeViewPreset> CreateDefaultViewPreset(SMemAllocTableTreeView& TableTreeView);
	static TSharedRef<ITableTreeViewPreset> CreateDetailedViewPreset(SMemAllocTableTreeView& TableTreeView);
	static TSharedRef<ITableTreeViewPreset> CreateHeapViewPreset(SMemAllocTableTreeView& TableTreeView);
	static TSharedRef<ITableTreeViewPreset> CreateSizeViewPreset(SMemAllocTableTreeView& TableTreeView);
	static TSharedRef<ITableTreeViewPreset> CreateTagViewPreset(SMemAllocTableTreeView& TableTreeView);
	static TSharedRef<ITableTreeViewPreset> CreateAssetViewPreset(SMemAllocTableTreeView& TableTreeView);
	static TSharedRef<ITableTreeViewPreset> CreateClassNameViewPreset(SMemAllocTableTreeView& TableTreeView);
	static TSharedRef<ITableTreeViewPreset> CreateCallstackViewPreset(SMemAllocTableTreeView& TableTreeView, bool bIsInverted, bool bIsAlloc);
	static TSharedRef<ITableTreeViewPreset> CreatePlatformPageViewPreset(SMemAllocTableTreeView& TableTreeView);
	static TSharedRef<ITableTreeViewPreset> CreateSwapViewPreset(SMemAllocTableTreeView& TableTreeView, bool bIsInverted);
};

} // namespace UE::Insights::MemoryProfiler
