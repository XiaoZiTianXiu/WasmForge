// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include "Framework/Commands/Commands.h"
#include "Templates/SharedPointer.h"

namespace UE::Insights::LoadingProfiler
{
	
class FLoadingTimingViewCommands : public TCommands<FLoadingTimingViewCommands>
{
public:
	FLoadingTimingViewCommands();
	virtual ~FLoadingTimingViewCommands();
	virtual void RegisterCommands() override;

public:
	TSharedPtr<FUICommandInfo> ShowHideAllLoadingTracks;
};

} // namespace UE::Insights::LoadingProfiler
