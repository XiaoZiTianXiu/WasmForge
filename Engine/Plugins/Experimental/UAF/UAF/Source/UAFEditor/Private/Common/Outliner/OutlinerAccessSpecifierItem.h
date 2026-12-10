// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OutlinerEntryItem.h"
#include "Variables/UAFVariableScope.h"

namespace UE::UAF::Editor
{

// Outliner item with a two-state export scope: Internal or Local. Nothing outside
// UAF drives a graph or function, so Input never applies.
struct FOutlinerAccessSpecifierItem : FOutlinerEntryItem
{
	static const FSceneOutlinerTreeItemType Type;

	using FOutlinerEntryItem::FOutlinerEntryItem;

	virtual void SetExportScope(const EUAFVariableScope& InScope) const = 0;
	virtual EUAFVariableScope GetExportScope() const = 0;
	virtual bool CanSetExportScope() const = 0;
};

}
