// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Framework/Commands/Commands.h"
#include "Templates/SharedPointer.h"

class FUICommandInfo;

namespace UE::Audio::Insights
{
	class FSoundPlotsWidgetCommands : public TCommands<FSoundPlotsWidgetCommands>
	{
	public:
		FSoundPlotsWidgetCommands();

		virtual void RegisterCommands() override;

		TSharedPtr<const FUICommandInfo> GetResetInspectTimestampCommand() const { return ResetInspectTimestampPlots; }

	private:
		TSharedPtr<FUICommandInfo> ResetInspectTimestampPlots;
	};
} // namespace UE::Audio::Insights
