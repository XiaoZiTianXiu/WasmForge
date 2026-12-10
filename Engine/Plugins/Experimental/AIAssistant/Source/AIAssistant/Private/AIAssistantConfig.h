// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Serialization/JsonSerializable.h"
#include "Serialization/JsonSerializerMacros.h"

namespace UE::AIAssistant
{
	// Configuration selects the executable and arguments. Any page with access to the binding can
	// still control agent input, including protocol requests that ask the agent to start MCP servers.
	// Process launch can log the arguments, so pass credentials through the agent's environment.
	struct FAgentConfig : public FJsonSerializable
	{
		FString Command;
		TArray<FString> Arguments;

		BEGIN_JSON_SERIALIZER
			JSON_SERIALIZE("command", Command);
			JSON_SERIALIZE_ARRAY("arguments", Arguments);
		END_JSON_SERIALIZER
	};

	// Internal configuration for developers of the AI assistant.
	struct FConfig : public FJsonSerializable
	{
		// Initial URL loaded when starting the assistant.
		// If this isn't specified or is empty, FConfig::DefaultMainUrl is used.
		FString MainUrl;
		// Time to wait for a page to load before reloading the assistant web browser.
		float LoadTimeoutInSeconds = DefaultLoadTimeoutInSeconds;
		// JSON dict of arbitrary string-any pairs for development options.
		FString DevOptionsRawJson;
		// Unset when configuration omits the agent or its command.
		TOptional<FAgentConfig> Agent;
		// Opaque MCP descriptors for the page. An empty string selects the editor's MCP server
		// while it runs. The JSON array "[]" explicitly disables that default. The agent can have its own servers.
		FString McpServersRawJson;

		BEGIN_JSON_SERIALIZER
			JSON_SERIALIZE_WITHDEFAULT("main_url", MainUrl, DefaultMainUrl)
			JSON_SERIALIZE_WITHDEFAULT(
				"load_timeout_in_seconds", LoadTimeoutInSeconds,
				DefaultLoadTimeoutInSeconds)
			JSON_SERIALIZE_RAW_JSON_STRING("dev_options", DevOptionsRawJson)
			JSON_SERIALIZE_OPTIONAL_OBJECT_SERIALIZABLE("agent", Agent)
			// JSON_SERIALIZE_RAW_JSON_STRING reads objects only. Serialize this array explicitly.
			if (Serializer.IsLoading())
			{
				McpServersRawJson.Reset();
				if (Serializer.GetObject()->HasTypedField<EJson::Array>(TEXTVIEW("mcp_servers")))
				{
					FJsonSerializer::Serialize(
						Serializer.GetObject()->GetArrayField(TEXTVIEW("mcp_servers")),
						TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(
							&McpServersRawJson));
				}
			}
			else if (!McpServersRawJson.IsEmpty())
			{
				Serializer.WriteIdentifierPrefix(TEXTVIEW("mcp_servers"));
				Serializer.WriteRawJSONValue(*McpServersRawJson);
			}
		END_JSON_SERIALIZER

		// Get the default configuration search directories with the most specific overrides first.
		//
		// For example, when searching the engine configuration directory:
		// * Engine/Restricted/NotForLicensees/Config/
		// * Engine/Restricted/NoRedist/Config/
		// * Engine/Restricted/LimitedAccess/Config/
		// * Engine/Config/
		//
		// The base directories that are searched with overrides are:
		// * Engine configuration directory: Engine/Config/
		// * Engine directory: Engine/
		// * Engine user directory (if installed): On Windows %LOCALAPPDATA%/UnrealEngine/Common/
		static AIASSISTANT_API TArray<FString> GetDefaultSearchDirectories();

		// Search for the assistant configuration file in the specified set of directories.
		static AIASSISTANT_API FString FindConfigFile(const TArray<FString>& SearchDirectories);

		// Attempt to the load the configuration from the specified filename. If the filename is empty
		// return the default configuration. If configuration loading fails, an error is logged and the
		// default configuration is returned.
		static AIASSISTANT_API FConfig Load(const FString& Filename);

		// Load the configuration from a file by searching default search directories.
		static FConfig Load()
		{
			return Load(FindConfigFile(GetDefaultSearchDirectories()));
		}

		// Default initial URL when starting the assistant.
		static AIASSISTANT_API const FString DefaultMainUrl;

		// Configuration filename (basename, not the full path).
		static AIASSISTANT_API const FString DefaultFilename;

		// Default load time in seconds.
		static AIASSISTANT_API const float DefaultLoadTimeoutInSeconds;
	};

}
