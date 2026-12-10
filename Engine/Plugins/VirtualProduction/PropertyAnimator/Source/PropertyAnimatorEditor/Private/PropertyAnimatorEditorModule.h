// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISequencerModule.h"
#include "Modules/ModuleManager.h"
#include "Sequencer/PropertyAnimatorEditorCurveChannelInterface.h"
#include "Sequencer/PropertyAnimatorEditorCurveSectionMenuExtension.h"

class ISequencerModule;

class FPropertyAnimatorEditorModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface

	template<typename InCurveChannelType>
	void RegisterCurveChannelInterface(ISequencerModule& InSequencerModule)
	{
		using FMenuExtensionType = TPropertyAnimatorEditorCurveSectionMenuExtension<InCurveChannelType>;
		using FChannelInterfaceType = TPropertyAnimatorEditorCurveChannelInterface<InCurveChannelType, FMenuExtensionType>;
		InSequencerModule.RegisterChannelInterface<InCurveChannelType>(MakeUnique<FChannelInterfaceType>());
	}
};
