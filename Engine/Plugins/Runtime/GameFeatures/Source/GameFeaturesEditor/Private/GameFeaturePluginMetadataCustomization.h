// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/IPluginsEditorFeature.h"
#include "GameFeatureTypesFwd.h"

class IDetailLayoutBuilder;
struct FPluginEditingContext;
class IPlugin;
struct FPluginDescriptor;

//////////////////////////////////////////////////////////////////////////
// FGameFeaturePluginMetadataCustomization

class FGameFeaturePluginMetadataCustomization : public FPluginEditorExtension
{
public:
	void CustomizeDetails(FPluginEditingContext& InPluginContext, IDetailLayoutBuilder& DetailBuilder);

	virtual void CommitEdits(FPluginDescriptor& Descriptor) override;
private:
	EGameFeaturePluginState GetDefaultState() const;

	void ChangeDefaultState(EGameFeaturePluginState DesiredState);

	TSharedPtr<IPlugin> Plugin;

	EGameFeaturePluginState InitialState;
};
