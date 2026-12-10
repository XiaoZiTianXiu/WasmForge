// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvalancheComponentVisualizersModule.h"
#include "AvaComponentVisualizersSettings.h"
#include "AvaComponentVisualizersViewportOverlay.h"
#include "ComponentVisualizers.h"
#include "Modules/ModuleManager.h"

namespace UE::AvaComponentVisualizers::Private
{
	TSet<TWeakPtr<FComponentVisualizer>> AvalancheVisualizers;
	static FAvaComponentVisualizersViewportOverlay ViewportOverlay;
}

IAvaComponentVisualizersSettings* FAvalancheComponentVisualizersModule::GetSettings() const
{
	return GetMutableDefault<UAvaComponentVisualizersSettings>();
}

void FAvalancheComponentVisualizersModule::RegisterComponentVisualizer(FName InComponentClassName,
	TSharedRef<FComponentVisualizer> InVisualizer) const
{
	FComponentVisualizersModule& VisualisersModule = FModuleManager::LoadModuleChecked<FComponentVisualizersModule>("ComponentVisualizers");
	VisualisersModule.RegisterComponentVisualizer(InComponentClassName, InVisualizer);
	UE::AvaComponentVisualizers::Private::AvalancheVisualizers.Add(InVisualizer);
}

bool FAvalancheComponentVisualizersModule::IsAvalancheVisualizer(TSharedRef<FComponentVisualizer> InVisualizer) const
{
	return UE::AvaComponentVisualizers::Private::AvalancheVisualizers.Contains(InVisualizer);
}

IAvaComponentVisualizersViewportOverlay& FAvalancheComponentVisualizersModule::GetViewportOverlay() const
{
	return UE::AvaComponentVisualizers::Private::ViewportOverlay;
}

IMPLEMENT_MODULE(FAvalancheComponentVisualizersModule, AvalancheComponentVisualizers)
