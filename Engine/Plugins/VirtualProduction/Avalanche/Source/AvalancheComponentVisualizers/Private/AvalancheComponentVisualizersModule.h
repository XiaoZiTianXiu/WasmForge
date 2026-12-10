// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAvalancheComponentVisualizersModule.h"

class FAvalancheComponentVisualizersModule : public IAvalancheComponentVisualizersModule
{
public:
	//~ Begin IAvalancheComponentVisualizersModule
	virtual IAvaComponentVisualizersSettings* GetSettings() const override;
	virtual void RegisterComponentVisualizer(FName InComponentClassName, TSharedRef<FComponentVisualizer> InVisualizer) const override;
	virtual bool IsAvalancheVisualizer(TSharedRef<FComponentVisualizer> InVisualizer) const override;
	virtual IAvaComponentVisualizersViewportOverlay& GetViewportOverlay() const override;
	//~ End IAvalancheComponentVisualizersModule
};
