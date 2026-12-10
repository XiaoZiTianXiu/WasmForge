// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Misc/Optional.h"
#include "ModelContextProtocolClientConfig.h"
#include "ModelContextProtocolSettings.h"

class FModelContextProtocolServer;
class IDetailLayoutBuilder;

class FModelContextProtocolSettingsCustomization final : public IDetailCustomization
{
public:
	struct FClientConfigurationConnection
	{
		uint32 Port = 0;
		FString UrlPath;
	};

	static MODELCONTEXTPROTOCOLEDITOR_API TSharedRef<IDetailCustomization> MakeInstance();
	static MODELCONTEXTPROTOCOLEDITOR_API TOptional<EModelContextProtocolClient> ResolveClientSelection(EModelContextProtocolClientSelection ClientSelection);

	/** Returns the port and URL path that Server listens on, or no value while Server is null or not running. */
	static MODELCONTEXTPROTOCOLEDITOR_API TOptional<FClientConfigurationConnection> ResolveClientConfigurationConnection(const FModelContextProtocolServer* Server);

	static MODELCONTEXTPROTOCOLEDITOR_API FText GetServerActionText(bool bIsServerRunning);

	//~ Begin IDetailCustomization interface
	virtual MODELCONTEXTPROTOCOLEDITOR_API void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	//~ End IDetailCustomization interface
};
