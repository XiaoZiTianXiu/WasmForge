// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IContextFinderForConnectionTargetSettings.h"

namespace UE::VCamCoreEditor::ConnectionTargetContextFinding
{
	/** Figures out whether the FConnectionTargetSettings are contained in a FWidgetConnectionConfig */
	class FStateSwitcherContextFinder : public IContextFinderForConnectionTargetSettings
	{
	public:

		//~ Begin IContextFinderForConnectionTargetSettings Interface
		virtual void FindAndProcessContext(
			const TSharedRef<IPropertyHandle>& ConnectionTargetSettingsStructHandle, 
			IPropertyUtilities& PropertyUtils,
			TFunctionRef<void(const FVCamConnection& Connection)> ProcessWithContext,
			TFunctionRef<void()> ProcessWithoutContext
			) override;
		//~ End IContextFinderForConnectionTargetSettings Interface
	};
}

