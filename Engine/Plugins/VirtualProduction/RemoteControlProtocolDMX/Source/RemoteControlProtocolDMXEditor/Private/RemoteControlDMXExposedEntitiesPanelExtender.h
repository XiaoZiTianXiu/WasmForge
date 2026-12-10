// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UI/IRCExposedEntitiesPanelExtender.h"

class URemoteControlPreset;

namespace UE::RemoteControl::DMX
{
	/** Handles extending the exposed entities panel for DMX */
	class FRemoteControlDMXExposedEntitiesPanelExtender
		: public IRCExposedEntitiesPanelExtender
		, public TSharedFromThis<FRemoteControlDMXExposedEntitiesPanelExtender>
	{
	public:
		virtual ~FRemoteControlDMXExposedEntitiesPanelExtender() {};

		/** Registers the extender with the engine */
		static void Register();

	protected:
		//~ Begin IRCExposedEntitiesPanelExtender interface
		virtual TSharedRef<SWidget> MakeWidget(URemoteControlPreset* Preset, const IRCExposedEntitiesPanelExtender::FArgs& Args) override;
		//~ End IRCExposedEntitiesPanelExtender
	};
}
