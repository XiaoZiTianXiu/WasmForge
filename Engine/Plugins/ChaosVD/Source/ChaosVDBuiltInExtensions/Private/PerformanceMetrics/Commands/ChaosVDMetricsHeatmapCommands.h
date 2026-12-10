// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

class FChaosVDMetricsHeatmapCommands : public TCommands<FChaosVDMetricsHeatmapCommands>
{
	using ThisClass = FChaosVDMetricsHeatmapCommands;
	using Super = TCommands<FChaosVDMetricsHeatmapCommands>;

public:
	FChaosVDMetricsHeatmapCommands();

	virtual ~FChaosVDMetricsHeatmapCommands() override = default;

	virtual void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> FocusBounds;
	TSharedPtr<FUICommandInfo> TrackEditorView;
};
