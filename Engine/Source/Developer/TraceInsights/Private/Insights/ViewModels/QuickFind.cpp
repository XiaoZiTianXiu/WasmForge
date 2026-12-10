// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "QuickFind.h"

namespace Insights
{

////////////////////////////////////////////////////////////////////////////////////////////////////

FQuickFind::FQuickFind(TSharedPtr<UE::Insights::FFilterConfigurator> InFilterConfiguratorViewModel)
{
	FilterConfigurator = InFilterConfiguratorViewModel;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

FQuickFind::~FQuickFind()
{
	OnDestroyedEvent.Broadcast();
}

////////////////////////////////////////////////////////////////////////////////////////////////////

} // namespace Insights