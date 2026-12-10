// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ContentBrowserPluginFilters.h"

#include "Containers/Array.h"
#include "Interfaces/IPluginManager.h"
#include "PluginDescriptor.h"
#include "Templates/SharedPointer.h"


/////////////////////////////////////////
// FContentBrowserPluginFilter_ContentOnlyPlugins
/////////////////////////////////////////
bool FContentBrowserPluginFilter_ContentOnlyPlugins::PassesFilter(FPluginFilterType InItem) const
{
	return InItem->GetDescriptor().Modules.Num() == 0;
}
