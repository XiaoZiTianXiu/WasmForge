// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasConsoleCommandTool.h"

#include "Editor.h"
#include "Engine/Engine.h"
#include "Features/IModularFeatures.h"
#include "HAL/CriticalSection.h"
#include "HAL/IConsoleManager.h"
#include "JsonDomBuilder.h"
#include "UnrealCanvasBridgeModule.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/ScopeLock.h"
#include "ModelContextProtocolToolResults.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Toolkits/FConsoleCommandExecutor.h"

namespace UE::UnrealCanvasBridge::ConsoleCommands::Private
{
	constexpr int32 MaxOutputChars = 64 * 1024;

	/** Whether the console would split the line into several commands: at a | outside quotes, as FParse::Line does. */
	bool HasCommandSeparator(const FString& Line)
	{
		bool bQuoted = false;
		for (const TCHAR Char : Line)
		{
			if (Char == TEXT('"'))
			{
				bQuoted = !bQuoted;
			}
			else if (Char == TEXT('|') && !bQuoted)
			{
				return true;
			}
		}
		return false;
	}

	/** What a command prints, and what is logged on any thread while it runs, line by line as the Output Log shows it. */
	class FCommandOutput : public FOutputDevice
	{
	public:
		virtual void Serialize(const TCHAR* Text, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			FString Line = Category.IsNone() ? FString(Text) : FString::Printf(TEXT("%s: %s"), *Category.ToString(), Text);
			Line.TrimEndInline();
			FScopeLock Lock(&Mutex);
			if (Line.IsEmpty() || bTruncated)
			{
				return;
			}
			if (Collected.Len() + Line.Len() + 1 > MaxOutputChars)
			{
				bTruncated = true;
				return;
			}
			Collected += Line;
			Collected += TEXT("\n");
		}

		// Stat commands write from the stats thread while the game thread waits for them.
		virtual bool CanBeUsedOnAnyThread() const override
		{
			return true;
		}

		virtual bool CanBeUsedOnMultipleThreads() const override
		{
			return true;
		}

		FString GetText(bool& bOutTruncated)
		{
			FScopeLock Lock(&Mutex);
			bOutTruncated = bTruncated;
			return Collected.TrimEnd();
		}

	private:
		FCriticalSection Mutex;
		FString Collected;
		bool bTruncated = false;
	};
}

FString FUnrealCanvasRunConsoleCommandTool::GetDescription() const
{
	return TEXT(
		"Run one console command as typed in the editor's console, such as \"stat fps\", \"HighResShot 2\" or "
		"\"ShowFlag.Bloom 0\", against the level editor's world (the Play In Editor world while one plays). Stat commands "
		"act on the level viewport, as a key press there would. Returns {command, handled, output}: handled is false when "
		"the editor did not recognize the command, and output is what it printed and what was logged while it ran, "
		"\"Category: text\" for a log line (truncated says when it was cut at 64 KB). A console variable is set too, as "
		"the console sets it, but SetConsoleVariable reads it back. One command per call: a line with | between commands "
		"is refused.");
}

TSharedPtr<FJsonObject> FUnrealCanvasRunConsoleCommandTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Command;
	Command.Set(TEXT("type"), TEXT("string"));
	Command.Set(TEXT("description"), TEXT("The console command and its arguments, one line, such as \"stat unit\"."));
	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("command"), Command);
	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("command"));
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	Schema.Set(TEXT("required"), Required);
	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasRunConsoleCommandTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	FString Command;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("command"), Command) || Command.TrimStartAndEnd().IsEmpty())
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("command is required: one console command, such as stat fps."));
	}
	Command.TrimStartAndEndInline();
	int32 LineBreak = INDEX_NONE;
	if (Command.FindChar(TEXT('\n'), LineBreak) || Command.FindChar(TEXT('\r'), LineBreak))
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("command is one line: run each command in a call of its own."));
	}
	if (UE::UnrealCanvasBridge::ConsoleCommands::Private::HasCommandSeparator(Command))
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("command is one command: the console would run each part between | on its own, so run each in a call of its own."));
	}
	if (!GEngine)
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("The editor has no engine to run commands on yet."));
	}

	// The editor console's own executor: it offers the line to the debug local player (a cheat manager's commands),
	// the game mode and the game state before the editor, in the Play In Editor world while one plays, and keeps it in
	// the console's history. It prints to the log.
	IConsoleCommandExecutor* Executor = nullptr;
	for (IConsoleCommandExecutor* Candidate :
		IModularFeatures::Get().GetModularFeatureImplementations<IConsoleCommandExecutor>(IConsoleCommandExecutor::ModularFeatureName()))
	{
		if (Candidate && Candidate->GetName() == FConsoleCommandExecutor::StaticName())
		{
			Executor = Candidate;
			break;
		}
	}

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasConsoleCommands] Running %ls through MCP.", *Command);
	UE::UnrealCanvasBridge::ConsoleCommands::Private::FCommandOutput Output;
	GLog->AddOutputDevice(&Output);
	bool bHandled = false;
	if (Executor)
	{
		bHandled = Executor->Exec(*Command);
	}
	else
	{
		// No editor console registered: the engine runs it, as that console does when there is no local player.
		UWorld* World = nullptr;
		if (GEditor)
		{
			World = GEditor->PlayWorld ? GEditor->PlayWorld.Get() : GEditor->GetEditorWorldContext().World();
		}
		bHandled = GEngine->Exec(World, *Command, Output);
	}
	GLog->FlushThreadedLogs();
	GLog->RemoveOutputDevice(&Output);

	bool bTruncated = false;
	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("command"), Command);
	Result.Set(TEXT("handled"), bHandled);
	Result.Set(TEXT("output"), Output.GetText(bTruncated));
	if (bTruncated)
	{
		Result.Set(TEXT("truncated"), true);
	}
	return UE::ModelContextProtocol::MakeTextResult(Result.ToString<TCondensedJsonPrintPolicy>());
}

namespace UE::UnrealCanvasBridge
{
	void AddConsoleCommandTools(FUnrealCanvasToolList& OutTools)
	{
		// The editor's console needs no level, so an app without one (UnrealCanvasApp) offers it too.
		OutTools.PanelTools.Add(MakeShared<FUnrealCanvasRunConsoleCommandTool>());
	}
}
