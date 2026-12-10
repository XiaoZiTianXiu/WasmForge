// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "EdGraphUtilities.h"

class SGraphPin;
class UEdGraphPin;

namespace UE::Subsonic::Editor
{
	// Graph-panel pin factory that supplies the custom event-name dropdown
	// widget for the Event pin of UK2Node_ExecuteSubsonicEvent. Registered
	// by FModule::StartupModule and torn down in ShutdownModule.
	struct FSubsonicGraphPanelPinFactory : public FGraphPanelPinFactory
	{
		virtual TSharedPtr<SGraphPin> CreatePin(UEdGraphPin* Pin) const override;
	};
} // namespace UE::Subsonic::Editor
