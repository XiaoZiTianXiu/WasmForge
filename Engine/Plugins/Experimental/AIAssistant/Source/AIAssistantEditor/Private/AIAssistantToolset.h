// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/ObjectPtr.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "AIAssistantToolAccessPreference.h"

#include "AIAssistantToolset.generated.h"

class SWindow;

/** A coding agent that the assistant panel can run over the Agent Client Protocol. */
UENUM()
enum class EAIAssistantExternalAgent : uint8
{
	/** Runs claude-agent-acp, from the @agentclientprotocol/claude-agent-acp npm package. */
	ClaudeCode UMETA(DisplayName = "Claude Code"),
	/** Runs codex-acp, from the @agentclientprotocol/codex-acp npm package. */
	Codex UMETA(DisplayName = "Codex"),
	/** Runs "agent acp", from the Cursor CLI. */
	Cursor UMETA(DisplayName = "Cursor"),
	/** Runs "opencode acp", from the OpenCode CLI. */
	OpenCode UMETA(DisplayName = "OpenCode"),
	/** Runs "agy acp", from the Antigravity CLI. */
	Antigravity UMETA(DisplayName = "Antigravity"),
	/** Runs the custom agent command with the custom agent arguments. */
	Custom UMETA(DisplayName = "Custom"),
};

UCLASS(config=EditorPerProjectUserSettings, meta=(DisplayName="Unreal Assistant"))
class UAIAssistantContextUser : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	/// This field is used to help the Unreal Assistant understand important info about you,
	/// and can include things like your role, preferences, current goals, etc. It
	/// will automatically consider this information whenever you ask it to do anything.
	UPROPERTY(Config, EditAnywhere, Category="Unreal Assistant", Meta=(Multiline=true))
	FString Prompt;

	/// The tool-call permission the assistant starts at. Sent to the assistant every time its
	/// environment is configured; the assistant asks before running anything above it. The
	/// editor only advertises the value; enforcement lives with the assistant service.
	UPROPERTY(Config, EditAnywhere, Category="Unreal Assistant")
	EAIAssistantToolAccessPreference DefaultToolAccessPreference =
		EAIAssistantToolAccessPreference::Auto;

	/// Runs your own coding agent in the assistant panel, in place of the Unreal
	/// Assistant service. The editor asks before it first runs an agent command, and again
	/// whenever the command changes. Declining turns this setting off. An AIAssistant.json that
	/// names an agent overrides this.
	UPROPERTY(Config, EditAnywhere, Category="Unreal Assistant|External Agent")
	bool bUseExternalAgent = false;

	/// The agent to run. Install its package first, then restart the editor. The editor searches
	/// PATH for the agent's program, and on Windows also the npm directory in %APPDATA% when PATH
	/// has node. If the editor still cannot find the program, restart the program you start the
	/// editor from, such as the Epic Games Launcher.
	UPROPERTY(Config, EditAnywhere, Category="Unreal Assistant|External Agent")
	EAIAssistantExternalAgent ExternalAgent = EAIAssistantExternalAgent::ClaudeCode;

	/// The program a Custom agent runs, as a full path or a name. The editor searches for a name
	/// where it searches for the other agents' programs. Pass credentials through the agent's
	/// environment or its own config, because the assistant can read this field and the
	/// arguments, and the editor logs them when it starts the agent.
	UPROPERTY(Config, EditAnywhere, Category="Unreal Assistant|External Agent",
		Meta=(EditCondition="ExternalAgent == EAIAssistantExternalAgent::Custom", EditConditionHides))
	FString CustomAgentCommand;

	/// The arguments a Custom agent runs with. The editor leaves out empty entries.
	UPROPERTY(Config, EditAnywhere, Category="Unreal Assistant|External Agent",
		Meta=(EditCondition="ExternalAgent == EAIAssistantExternalAgent::Custom", EditConditionHides))
	TArray<FString> CustomAgentArguments;

	/// What the assistant panel runs with these settings, or why it runs no agent.
	UPROPERTY(Transient, VisibleAnywhere, Category="Unreal Assistant|External Agent", Meta=(MultiLine=true))
	FString ExternalAgentStatus;

	void RefreshExternalAgentStatus();

	virtual void PostInitProperties() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	virtual void OverrideConfigSection(FString& InOutSectionName) override { InOutSectionName = TEXT("/Script/AIAssistant.AIAssistantContextUser"); }
};

UCLASS(config=Editor, defaultconfig, meta=(DisplayName="Unreal Assistant"))
class UAIAssistantContextProject : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	/// This field is used to help the Unreal Assistant understand important info about your
	/// project, and can include things like game genre, naming conventions, art style, etc. It
	/// will automatically consider this information whenever you ask it to do anything.
	UPROPERTY(Config, EditAnywhere, Category = "Unreal Assistant", Meta=(Multiline=true))
	FString Prompt;

	virtual void OverrideConfigSection(FString& InOutSectionName) override { InOutSectionName = TEXT("/Script/AIAssistant.AIAssistantContextProject"); }
};

/// Contains information about the current Unreal project and user.
USTRUCT(BlueprintType)
struct FAIAssistantContext
{
	GENERATED_USTRUCT_BODY()
public:
	/// Describes important context about how to work with the Unreal engine.
	UPROPERTY(BlueprintReadOnly, Category = "AIAssistant")
	FString UnrealContext;

	/// Describes important context about the currently active Unreal project.
	UPROPERTY(BlueprintReadOnly, Category = "AIAssistant")
	FString ProjectContext;

	/// Describes important context about the currently active UnrealEd user.
	UPROPERTY(BlueprintReadOnly, Category = "AIAssistant")
	FString UserContext;
};

/// Describes the UE tabs and editor in the window hosting the assistant.
USTRUCT(BlueprintType)
struct FAIAssistantDockContext
{
	GENERATED_USTRUCT_BODY()
public:
	/// The asset being edited in the docked asset editor, if any.
	UPROPERTY(BlueprintReadOnly, Category = "AIAssistant")
	TObjectPtr<UObject> Asset;

	/// Human-readable name of the docked asset editor's toolkit, if any.
	UPROPERTY(BlueprintReadOnly, Category = "AIAssistant")
	FString ToolkitName;

	/// Label of the owning major or nomad tab, if any.
	UPROPERTY(BlueprintReadOnly, Category = "AIAssistant")
	FString HostTabName;

	/// Labels of the foreground tabs in this window; background tabs in each tab well are excluded.
	UPROPERTY(BlueprintReadOnly, Category = "AIAssistant")
	TArray<FString> ForegroundTabNames;
};

/// These functions help the AI assistant inspect its state as it relates to the larger Unreal Editor.
UCLASS(BlueprintType, Hidden)
class UAIAssistantToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/// Returns important information about the current project and/or current user.
	UFUNCTION(meta = (AICallable, AIAccessMode="Read"), Category = "AI Assistant")
	static FAIAssistantContext GetProjectContext();

	/// Returns the UE tab layout and editor context in the window hosting the assistant.
	/// Tab information is available for tool windows with no asset editor.
	/// The result is empty when the assistant is closed or detached from a window.
	UFUNCTION(meta = (AICallable, AIAccessMode="Read"), Category = "AI Assistant")
	static FAIAssistantDockContext GetDockedContext();

	/// Resolves the UE tabs and asset editor (or level editor) for a given host window.
	/// GetDockedContext() forwards the window the assistant browser is shown in.
	/// Exposed (not AICallable) so tests can drive it with a constructed window instead of the live
	/// browser singleton.
	static FAIAssistantDockContext GetDockedContextForWindow(const TSharedRef<SWindow>& HostWindow);
};
