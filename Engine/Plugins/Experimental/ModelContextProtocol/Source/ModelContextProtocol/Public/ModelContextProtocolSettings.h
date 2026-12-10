// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "ModelContextProtocol.h"
#include "ModelContextProtocolVersion.h"

#include "ModelContextProtocolSettings.generated.h"

namespace UE::ModelContextProtocol
{
	MODELCONTEXTPROTOCOL_API FString GetServerUrlPath();
	MODELCONTEXTPROTOCOL_API uint32 GetServerPortNumber();
	MODELCONTEXTPROTOCOL_API bool ShouldAutoStartServer();
	MODELCONTEXTPROTOCOL_API const TArray<FString>& GetAdditionalAllowedOrigins();
}

#if WITH_EDITORONLY_DATA
UENUM()
enum class EModelContextProtocolClientSelection : uint8
{
	All UMETA(DisplayName="All"),
	ClaudeCode UMETA(DisplayName="Claude Code"),
	Codex UMETA(DisplayName="Codex"),
	Cursor UMETA(DisplayName="Cursor"),
	Gemini UMETA(DisplayName="Gemini"),
	VSCode UMETA(DisplayName="VS Code / Copilot")
};
#endif

UCLASS(MinimalAPI, config=EditorPerProjectUserSettings, meta=(DisplayName="Model Context Protocol"))
class UModelContextProtocolSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	UModelContextProtocolSettings();

	UPROPERTY(Config, EditAnywhere, Category="MCP Server|Instructions", meta=(Keywords="MCP Model Context Protocol", MultiLine=true, ToolTip="User instructions sent to MCP clients during initialization. Reconnect MCP clients after changes."))
	FString Instructions;

	/** The URL base path to serve from e.g: "/mcp" -> http://localhost/mcp */
	UPROPERTY(Config, EditAnywhere, Category="MCP Server", meta=(Keywords="MCP Model Context Protocol"))
	FString ServerUrlPath = UE::ModelContextProtocol::DefaultServerUrlPath;

	/** If InOutPath fails FHttpPath::IsValidPath, replaces it with UE::ModelContextProtocol::DefaultServerUrlPath and logs a warning. Exposed so the editor-side guard and direct tests can share the same logic. */
	static MODELCONTEXTPROTOCOL_API void EnforceValidServerUrlPath(FString& InOutPath);

	/** Keeps a blank row so the editor's array add button can create an entry for the user to edit. */
	static MODELCONTEXTPROTOCOL_API void EnforceValidAdditionalAllowedOrigins(TArray<FString>& InOutOrigins);

	//~ Begin UObject Interface
	MODELCONTEXTPROTOCOL_API virtual void PostInitProperties() override;
	MODELCONTEXTPROTOCOL_API virtual void PostReloadConfig(FProperty* PropertyThatWasLoaded) override;
#if WITH_EDITOR
	MODELCONTEXTPROTOCOL_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
	//~ End UObject Interface

	/** The port number to serve from e.g: 8000 -> http://localhost:8000/mcp */
	UPROPERTY(Config, EditAnywhere, Category="MCP Server", meta=(Keywords="MCP Model Context Protocol"))
	uint32 ServerPortNumber = UE::ModelContextProtocol::DefaultServerPort;

	/** If true, automatically start the server after engine initialization, or when the application requests auto-start if externally managed. */
	UPROPERTY(Config, EditAnywhere, Category="MCP Server", meta=(Keywords="MCP Model Context Protocol"))
	bool bAutoStartServer = false;

	/** Lets the application call AutoStartServer() later in the engine boot. Commandlets still use the engine initialization path. */
	UPROPERTY(Config)
	bool bAutoStartServerExternallyManaged = false;

	/** Origins accepted in addition to localhost, 127.0.0.1 and [::1], each a bare scheme://host[:port] such as "http://192.168.1.10:3000". The Origin allow-list is what stops a web page reaching this server through DNS rebinding, so every entry here widens that surface. Only loopback origins are verified end to end: a browser applies its own private-network rules on top of CORS when a page from a less private address space reaches this server, and satisfying those is not implemented. */
	UPROPERTY(Config, EditAnywhere, Category="MCP Server", meta=(Keywords="MCP Model Context Protocol"))
	TArray<FString> AdditionalAllowedOrigins;

	/** The newest protocol version that clients can select. The server also accepts older supported versions. */
	UPROPERTY(Config, EditAnywhere, Category="MCP Server|Protocol", meta=(Keywords="MCP Model Context Protocol"))
	UE::ModelContextProtocol::EProtocolVersion MaximumProtocolVersion = UE::ModelContextProtocol::DefaultMaximumProtocolVersion;

	/** If true, tools/list returns only list_toolsets, describe_toolsets, describe_tools, and call_tool. The LLM discovers toolset tools on demand and dispatches them through call_tool without ever registering them as native MCP tools. If false, every toolset tool is registered natively at startup. */
	UPROPERTY(Config, EditAnywhere, Category="MCP Server|Tools", meta=(Keywords="MCP Model Context Protocol"))
	bool bEnableToolSearch = UE::ModelContextProtocol::DefaultToolSearchEnabled;

	/** If true, every image and audio block transmitted through the plugin is written to the ModelContextProtocol subdirectory of the project Saved directory as it is base64-encoded into the protocol payload. Clients that consume media as inline content, such as routing images to vision input, do not otherwise persist it, so this is the only way to retrieve the transmitted media from disk. The plugin does not remove these files, so they remain until the user deletes them. */
	UPROPERTY(Config, EditAnywhere, Category="MCP Server|Media", meta=(Keywords="MCP Model Context Protocol"))
	bool bDumpMediaToDisk = false;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Transient, Category="MCP Client", meta=(Keywords="MCP Model Context Protocol"))
	EModelContextProtocolClientSelection ClientSelection = EModelContextProtocolClientSelection::ClaudeCode;
#endif
};

UCLASS(MinimalAPI, config=Game, defaultconfig, meta=(DisplayName="Model Context Protocol"))
class UModelContextProtocolProjectSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	UModelContextProtocolProjectSettings();

	UPROPERTY(Config, EditAnywhere, Category="MCP Server|Instructions", meta=(Keywords="MCP Model Context Protocol", MultiLine=true, ToolTip="Project instructions sent to MCP clients during initialization. Reconnect MCP clients after changes."))
	FString Instructions;
};

