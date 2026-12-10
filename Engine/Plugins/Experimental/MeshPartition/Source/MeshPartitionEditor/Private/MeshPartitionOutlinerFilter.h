// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SceneOutlinerStandaloneTypes.h"
#include "Filters/GenericFilter.h"

namespace UE::MeshPartition
{
class FMeshPartitionOutlinerFilter : public FGenericFilter<const ISceneOutlinerTreeItem&>
{
public:
	FMeshPartitionOutlinerFilter(TSharedPtr<FFilterCategory> InCategory);

	virtual bool PassesFilter(const ISceneOutlinerTreeItem& InItem) const override;
};

class FBaseModifierFilter : public FGenericFilter<const ISceneOutlinerTreeItem&>
{
public:
	FBaseModifierFilter(TSharedPtr<FFilterCategory> InCategory);

	virtual bool PassesFilter(const ISceneOutlinerTreeItem& InItem) const override;
	virtual bool IsInverseFilter() const override { return true; }
};

class FBuiltSectionFilter : public FGenericFilter<const ISceneOutlinerTreeItem&>
{
public:
	FBuiltSectionFilter(TSharedPtr<FFilterCategory> InCategory);

	virtual bool PassesFilter(const ISceneOutlinerTreeItem& InItem) const override;
	virtual bool IsInverseFilter() const override { return true; }
};
} // namespace UE::MeshPartition
