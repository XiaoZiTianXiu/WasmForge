// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UI/IRCPanelExposedEntityWidgetFactory.h"

namespace UE::RemoteControl::DMX
{
	/** Widget factory the patch column in an exposed entities group row */
	class FRemoteControlDMXExposedEntityPatchWidgetFactory
		: public IRCPanelExposedEntityWidgetFactory
		, public TSharedFromThis<FRemoteControlDMXExposedEntityPatchWidgetFactory>
	{
	public:
		virtual ~FRemoteControlDMXExposedEntityPatchWidgetFactory() {};

		/** Registers the factory with the engine */
		static void Register();

	protected:
		//~ Begin IRCPanelExposedEntitiesGroupWidgetFactory interface
		virtual FName GetColumnName() const override;
		virtual FName GetProtocolName() const override;
		virtual TSharedRef<SWidget> MakePropertyWidget(const FRCPanelExposedPropertyWidgetArgs& Args) override;
		//~ End IRCPanelExposedEntitiesGroupWidgetFactory
	};
}
