// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dom/JsonObject.h"
#include "Engine/DebugCameraController.h"
#include "Engine/Engine.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "LiveDebugViewDebugCamera.h"
#include "LiveDebugViewJson.h"
#include "LiveDebugViewSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreMisc.h"
#include "Misc/OutputDevice.h"
#include "Misc/Parse.h"

namespace UE::LiveDebugView::Private
{

void LogUsage(FOutputDevice& Output)
{
	Output.Log(TEXT("Usage: LiveDebugView.Run <operation> [json or value]. Operations:"));
	for (const ULiveDebugViewSubsystem::FOperationInfo& Operation : ULiveDebugViewSubsystem::GetOperations())
	{
		Output.Logf(TEXT("  %s"), Operation.Usage);
	}
}

/**
 * Remote clients can reach this command on a server through ServerExec, bypassing the forwarded-request checks, so a game
 * server with client connections only runs it when launched with -LiveDebugViewAllowServerConsole. The editor is exempt.
 */
bool IsServerConsoleAllowed(const UWorld& World)
{
	const UNetDriver* NetDriver = World.GetNetDriver();
	const bool bHasClients = World.GetNetMode() != NM_Client && NetDriver != nullptr && !NetDriver->ClientConnections.IsEmpty();
	return !bHasClients || GIsEditor || FParse::Param(FCommandLine::Get(), TEXT("LiveDebugViewAllowServerConsole"));
}

/** Runs "<operation> [argument]", the argument exactly as typed so JSON keeps its quotes and spacing. */
void RunText(const FString& Text, UWorld* World, FOutputDevice& Output)
{
	const FString Trimmed = Text.TrimStartAndEnd();
	int32 SeparatorIndex = 0;
	while (SeparatorIndex < Trimmed.Len() && !FChar::IsWhitespace(Trimmed[SeparatorIndex]))
	{
		++SeparatorIndex;
	}
	FString Operation = Trimmed.Left(SeparatorIndex);
	FString Argument = Trimmed.Mid(SeparatorIndex + 1);
	if (Operation.IsEmpty() || Operation == TEXT("?"))
	{
		LogUsage(Output);
		return;
	}

	ULiveDebugViewSubsystem* Subsystem = ULiveDebugViewSubsystem::FindAuthoritative(World);
	if (Subsystem == nullptr)
	{
		Output.Log(TEXT("LiveDebugView: no game world in this process yet."));
		return;
	}
	if (Subsystem->GetWorld() == nullptr || !IsServerConsoleAllowed(*Subsystem->GetWorld()))
	{
		Output.Log(TEXT("LiveDebugView: LiveDebugView.Run is off on a server with connected clients; type it on the client without the cheat prefix (it forwards), or launch the server with -LiveDebugViewAllowServerConsole."));
		return;
	}

	Operation.ToLowerInline();
	Argument.TrimStartAndEndInline();
	const ULiveDebugViewSubsystem::FSubmitResult Result = Subsystem->Submit(Operation, *ULiveDebugViewSubsystem::MakeOperationParams(Operation, Argument), /*bLogForwardedReply*/ true);

	switch (Result.Status)
	{
	case ULiveDebugViewSubsystem::FSubmitResult::EStatus::Retry:
		Output.Log(TEXT("LiveDebugView: connecting to the server's Live Debug View; run the command again in a moment."));
		break;
	case ULiveDebugViewSubsystem::FSubmitResult::EStatus::Pending:
		Output.Logf(TEXT("LiveDebugView: forwarded to the server as request %d; the reply will be logged (LogLiveDebugView) when it arrives."), Result.PendingId);
		break;
	default:
		Output.Log(JsonToString(*Result.Response, EJsonStyle::Pretty));
		break;
	}
}

/** Handles LiveDebugView.Run from the raw command line, before the console manager's tokenizer strips quotes. */
bool ExecRun(UWorld* World, const TCHAR* Cmd, FOutputDevice& Output)
{
	if (!FParse::Command(&Cmd, TEXT("LiveDebugView.Run")))
	{
		return false;
	}
	RunText(Cmd, World, Output);
	return true;
}

FStaticSelfRegisteringExec RunExec(&ExecRun);

/**
 * Kept for autocomplete and help; only reached when a caller goes to the console manager directly (ExecuteConsoleCommand
 * does first). Its tokenizer has already stripped the quotes from JSON, so a JSON argument can't be recovered here.
 */
void Run(const TArray<FString>& Args, UWorld* World, FOutputDevice& Output)
{
	const FString Text = FString::Join(Args, TEXT(" "));
	int32 BraceIndex = INDEX_NONE;
	if (Text.FindChar(TEXT('{'), BraceIndex) || Text.FindChar(TEXT('['), BraceIndex))
	{
		Output.Log(TEXT("LiveDebugView: this caller sent LiveDebugView.Run through the console manager, which strips the quotes from JSON. Type it in the console, or run it with a player controller's ConsoleCommand or GEngine->Exec."));
		return;
	}
	RunText(Text, World, Output);
}

FAutoConsoleCommandWithWorldArgsAndOutputDevice RunCommand(
	TEXT("LiveDebugView.Run"),
	TEXT("Runs a Live Debug View request, the same as the Live Debug View MCP tools, forwarding it to the server from a connected client. ")
	TEXT("Usage: LiveDebugView.Run <operation> [json or value], e.g. LiveDebugView.Run add_view {...}, LiveDebugView.Run remove_view my_view, LiveDebugView.Run list_views. ")
	TEXT("Run with no arguments for the list of operations."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&Run));

/** Sends "cheat <Text>" as the local player's real controller, so it reaches the server while the debug camera is on. */
void CheatText(const FString& Text, UWorld* World, FOutputDevice& Output)
{
	const FString Command = Text.TrimStartAndEnd();
	if (Command.IsEmpty())
	{
		Output.Log(TEXT("Usage: LiveDebugView.Cheat <cheat command>, e.g. LiveDebugView.Cheat God"));
		return;
	}
	if (World == nullptr && GEngine != nullptr)
	{
		World = GEngine->GetCurrentPlayWorld();
	}
	APlayerController* ActiveController = World != nullptr ? GetActiveLocalController(*World) : nullptr;
	if (ActiveController == nullptr)
	{
		Output.Log(TEXT("LiveDebugView.Cheat: no local player in this process."));
		return;
	}

	// The debug camera's controller exists only on this machine, so a cheat it sends to the server is silently dropped.
	const ADebugCameraController* DebugCamera = Cast<ADebugCameraController>(ActiveController);
	APlayerController* RealController = DebugCamera != nullptr && DebugCamera->OriginalControllerRef != nullptr ? DebugCamera->OriginalControllerRef.Get() : ActiveController;
	const FScopedDebugCameraOwner RpcOwner(RealController);
	if (!RealController->ProcessConsoleExec(*(TEXT("cheat ") + Command), Output, RealController))
	{
		Output.Logf(TEXT("LiveDebugView.Cheat: %s has no exec function for 'cheat %s'"), *RealController->GetName(), *Command);
	}
}

/** Handles LiveDebugView.Cheat from the raw command line, so the cheat's arguments arrive exactly as typed. */
bool ExecCheat(UWorld* World, const TCHAR* Cmd, FOutputDevice& Output)
{
	if (!FParse::Command(&Cmd, TEXT("LiveDebugView.Cheat")))
	{
		return false;
	}
	CheatText(Cmd, World, Output);
	return true;
}

FStaticSelfRegisteringExec CheatExec(&ExecCheat);

/** Kept for autocomplete and help, like LiveDebugView.Run. */
void Cheat(const TArray<FString>& Args, UWorld* World, FOutputDevice& Output)
{
	CheatText(FString::Join(Args, TEXT(" ")), World, Output);
}

FAutoConsoleCommandWithWorldArgsAndOutputDevice CheatCommand(
	TEXT("LiveDebugView.Cheat"),
	TEXT("Sends a cheat to the server as the local player's real controller, also while the debug camera is on (a plain 'cheat' from the debug camera is dropped). ")
	TEXT("Usage: LiveDebugView.Cheat <cheat command>, e.g. LiveDebugView.Cheat God."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&Cheat));

} // namespace UE::LiveDebugView::Private
