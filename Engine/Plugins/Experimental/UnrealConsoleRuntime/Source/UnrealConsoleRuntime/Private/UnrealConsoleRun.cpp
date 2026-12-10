// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealConsoleCompat.h"
#include "UE59DaemonSecurity.h"
#include "UnrealConsole.h"

#include "LineEditor.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Commandlets/Commandlet.h"
#include "Common/TcpSocketBuilder.h"
#include "Containers/Ticker.h"
#include "ForeignContentMount.h"
#include "NativeClassIndex.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "IAssetTools.h"
#include "IModelContextProtocolModule.h"
#include "ModelContextProtocolServer.h"
#include "Misc/ObjectThumbnail.h"
#include "ObjectTools.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Interfaces/IPv4/IPv4Endpoint.h"
#include "IPAddress.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/CoreMisc.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "MCP/UCHostToolset.h"
#include "Misc/StringOutputDevice.h"
#include "Modules/ModuleManager.h"
#include "Sockets.h"
#include "SocketSubsystem.h"
#include "Templates/Function.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectArray.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"

#include <cstdio>

namespace
{
	// FOutputDevice that captures Warning+Error+Fatal log lines so the daemon
	// can return them in the JSON response.
	class FDaemonOutputCapture : public FOutputDevice
	{
	public:
		TArray<FString>& Lines;
		const int32 MaxLines = 100;

		explicit FDaemonOutputCapture(TArray<FString>& InLines) : Lines(InLines) {}

		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Verbosity > ELogVerbosity::Warning) return;
			if (Lines.Num() >= MaxLines) return;
			const TCHAR* VerbosityStr =
				Verbosity == ELogVerbosity::Fatal ? TEXT("Fatal") :
				Verbosity == ELogVerbosity::Error ? TEXT("Error") :
				TEXT("Warning");
			Lines.Add(FString::Printf(TEXT("[%s] %s: %s"), VerbosityStr, *Category.ToString(), V));
		}
	};

	FString EscapeForJson(const FString& In)
	{
		FString Out;
		Out.Reserve(In.Len() + 2);
		for (TCHAR C : In)
		{
			switch (C)
			{
			case TEXT('"'):  Out += TEXT("\\\""); break;
			case TEXT('\\'): Out += TEXT("\\\\"); break;
			case TEXT('\n'): Out += TEXT("\\n"); break;
			case TEXT('\r'): Out += TEXT("\\r"); break;
			case TEXT('\t'): Out += TEXT("\\t"); break;
			default:
				if (C < 0x20)
				{
					Out += FString::Printf(TEXT("\\u%04x"), (int32)C);
				}
				else
				{
					Out.AppendChar(C);
				}
			}
		}
		return Out;
	}

	// Read one newline-terminated line from the client. Returns true ONLY when
	// a complete line was received. Returns false on error, idle timeout, EOF, or disconnect
	// UE59: superseded by UE::UnrealConsole::Security::ReadLineWithDeadline; kept so the file stays comparable with UE6
	[[maybe_unused]] bool DaemonReadLine(FSocket* Sock, FString& OutLine)
	{
		OutLine.Reset();
		// Accumulate the raw wire bytes and decode them as UTF-8 once the line is complete. The wire
		// protocol is UTF-8 (DaemonSendString / WriteStdout encode outgoing text with FTCHARToUTF8), so a
		// per-byte cast to TCHAR would mangle any multi-byte sequence — e.g. a Unicode asset path argument.
		TArray<uint8> LineBytes;
		uint8 Byte;
		int32 BytesRead = 0;
		while (true)
		{
			if (!Sock->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(60)))
			{
				// Idle 60s with no data: assume client gave up.
				return false;
			}
			if (!Sock->Recv(&Byte, 1, BytesRead) || BytesRead != 1)
			{
				// Recv error or clean EOF (BytesRead==0). Without a terminating
				// newline we can't tell whether the message is complete, so
				// treat it as an aborted request rather than dispatching the
				// partial buffer.
				return false;
			}
			if (Byte == '\n')
			{
				if (LineBytes.Num() > 0)
				{
					const FUTF8ToTCHAR Decoded(reinterpret_cast<const ANSICHAR*>(LineBytes.GetData()), LineBytes.Num());
					OutLine.AppendChars(Decoded.Get(), Decoded.Length());
				}
				return true;
			}
			if (Byte == '\r')
			{
				continue;
			}
			LineBytes.Add(Byte);
		}
	}

	bool DaemonSendString(FSocket* Sock, const FString& Str)
	{
		FTCHARToUTF8 Utf8(*Str);
		const uint8* Buf = (const uint8*)Utf8.Get();
		int32 Remaining = Utf8.Length();
		while (Remaining > 0)
		{
			int32 Sent = 0;
			if (!Sock->Send(Buf, Remaining, Sent) || Sent <= 0)
			{
				return false;
			}
			Buf += Sent;
			Remaining -= Sent;
		}
		return true;
	}

	// Structured result from dispatching one request line. The daemon formats
	// this as JSON; the interactive mode formats it as human-readable text.
	// Handles commandlest and the built-in command results
	struct FCommandResult
	{
		enum class EKind
		{
			Empty,            // blank line — caller should reject
			Ping,
			Quit,
			MountPlugin,
			CollectGarbage,
			Help,
			ListCommandlets,
			RunCommandlet,
			DumpThumbnail,
			ConsoleCommand,
		};

		EKind Kind = EKind::Empty;
		bool bOk = true;
		bool bShouldExit = false;
		FString Error;

		// Ping
		uint32 Pid = 0;
		int32 Port = 0;

		// MountPlugin
		FString PluginName;
		TArray<FString> MountedPaths;

		// CollectGarbage (DurationMs below is shared with RunCommandlet)
		bool bCollected = false;
		int32 NumObjectsBefore = 0;
		int32 NumObjectsAfter = 0;

		// ListCommandlets
		TArray<FString> CommandletNames;

		// RunCommandlet
		int32 ExitCode = 0;
		double DurationMs = 0.0;
		TArray<FString> Diagnostics;

		// DumpThumbnail
		FString AssetPath;
		FString AssetClass;
		FString DiskPath;
		FString OutPath;
		FString MimeType;
		int32 ImageWidth = 0;
		int32 ImageHeight = 0;
		int64 ByteCount = 0;

		// ConsoleCommand
		FString ConsoleCommandLine;
		FString ConsoleOutput;
		bool bConsoleHandled = false;
	};

	// Some extra information needed for daemon mode - the port and whether to capture warn/errors. Interactive
	// mode doesn't need it because it already gets all the UE_LOGF logs printed to screen already
	struct FDispatchContext
	{
		int32 BoundPort = 0;
		bool bCaptureDiagnostics = false;
	};

	using FRunCommandletFn = TFunctionRef<int32(const FString& /*CmdLine*/, TArray<FString>* /*OutDiagnostics*/)>;

	// Built-in command list, with optional help info (null help means don't print as it's an alias). Used with
	// help command, and tab completion
	struct FBuiltinCommandEntry { const TCHAR* Name; const TCHAR* Usage; const TCHAR* Description; };
	static const FBuiltinCommandEntry GBuiltinCommands[] =
	{
		{ TEXT("help"),            TEXT("help"),                       TEXT("Show this list of built-in commands.") },
		{ TEXT("ping"),            TEXT("ping"),                       TEXT("Health check; returns pid (and port in daemon mode).") },
		{ TEXT("quit"),             TEXT("quit, shutdown, exit"),       TEXT("Exit UnrealConsole.") },
		{ TEXT("shutdown"),         nullptr,                            nullptr },  // alias — completable but not shown again in help
		{ TEXT("exit"),             nullptr,                            nullptr },  // alias — same
		{ TEXT("mount-plugin"),    TEXT("mount-plugin <PluginName>"),  TEXT("Mount a plugin's /<PluginName>/ content directory.") },
		{ TEXT("gc"),              TEXT("gc"),                         TEXT("Run a full garbage collection (long-lived sessions bring the collector up at startup; commandlet dispatches also collect automatically).") },
		{ TEXT("listcommandlets"), TEXT("listcommandlets"),            TEXT("List known UCommandlet subclasses discovered via reflection.") },
		{ TEXT("dump-thumbnail"),  TEXT("dump-thumbnail -AssetPath=<path> -Out=<file>"), TEXT("Extract the stored PNG/JPEG thumbnail bytes for an asset and write them to a file.") },
		{ TEXT("cmd"),             TEXT("cmd <console command>"),      TEXT("Execute a console command / CVar and print its output (mirrors the ExecConsoleCommand tool).") },
		{ TEXT("exec"),            nullptr,                            nullptr },  // alias of cmd
		{ nullptr,                 TEXT("<Commandlet> [args]"),        TEXT("Run a commandlet by name (suffix \"Commandlet\" optional).") },
	};

	// Gather the usable commandlet names for logging in listcommandlets, and for tab completion
	TArray<FString> GatherCommandletClassNames()
	{
		TArray<FString> Names;
		UClass* CommandletBase = UCommandlet::StaticClass();
		for (TObjectIterator<UClass> It; It; ++It)
		{
			UClass* Class = *It;
			if (Class == CommandletBase) continue;
			if (Class->HasAnyClassFlags(CLASS_Abstract)) continue;
			if (!Class->IsChildOf(CommandletBase)) continue;
			// Commandlet suffix is optional with -run=, so for readability, don't print it
			FString Name = Class->GetName();
			if (Name.EndsWith(TEXT("Commandlet")))
			{
				Name.LeftChopInline(10, EAllowShrinking::No);
			}
			Names.Add(MoveTemp(Name));
		}
		Names.Sort();
		return Names;
	}

	// process a command string, either a builtin or a commandlet name
	FCommandResult DispatchCommand(const FString& Line, const FDispatchContext& Context, FRunCommandletFn RunCommandletFn)
	{
		FCommandResult Result;

		if (Line.IsEmpty())
		{
			Result.Kind = FCommandResult::EKind::Empty;
			Result.bOk = false;
			Result.Error = TEXT("empty request line");
			return Result;
		}

		if (Line.Equals(TEXT("quit"), ESearchCase::IgnoreCase) ||
			Line.Equals(TEXT("shutdown"), ESearchCase::IgnoreCase) ||
			Line.Equals(TEXT("exit"), ESearchCase::IgnoreCase))
		{
			Result.Kind = FCommandResult::EKind::Quit;
			Result.bOk = true;
			Result.bShouldExit = true;
			return Result;
		}

		if (Line.Equals(TEXT("ping"), ESearchCase::IgnoreCase))
		{
			Result.Kind = FCommandResult::EKind::Ping;
			Result.bOk = true;
			Result.Pid = FPlatformProcess::GetCurrentProcessId();
			Result.Port = Context.BoundPort;
			return Result;
		}

		if (Line.Equals(TEXT("help"), ESearchCase::IgnoreCase))
		{
			Result.Kind = FCommandResult::EKind::Help;
			Result.bOk = true;
			return Result;
		}

		if (Line.Equals(TEXT("listcommandlets"), ESearchCase::IgnoreCase))
		{
			Result.Kind = FCommandResult::EKind::ListCommandlets;
			Result.bOk = true;
			Result.CommandletNames = GatherCommandletClassNames();
			return Result;
		}

		// an backup for a few rare cases where UnrealConsole didn't mount the plugin mount point
		// on startup - long term, we want this to be automatic, but the code to lazy-mount all
		// plugins is on hold for now. when that gets checked in, this can go away
		{
			const TCHAR* Cmd = *Line;
			if (FParse::Command(&Cmd, TEXT("mount-plugin")))
			{
				const FString Name = FString(Cmd).TrimStartAndEnd();
				FString Err;
				TArray<FString> Mounted;
				const bool bOk = UE::ForeignContent::TryMountPluginByName(Name, Err, &Mounted);

				Result.Kind = FCommandResult::EKind::MountPlugin;
				Result.bOk = bOk;
				Result.Error = MoveTemp(Err);
				Result.PluginName = Name;
				Result.MountedPaths = MoveTemp(Mounted);
				return Result;
			}
		}

		// gc: explicit full garbage collection. Long-lived sessions (the only place this dispatch
		// runs) brought the collector up at startup, so this is always real here; commandlet
		// dispatches below also collect automatically after each run.
		{
			const TCHAR* Cmd = *Line;
			if (FParse::Command(&Cmd, TEXT("gc")))
			{
				Result.Kind = FCommandResult::EKind::CollectGarbage;
				const FUCCollectGarbageResult GcResult = UUnrealConsoleHostToolset::CollectGarbage();
				Result.bOk = GcResult.bCollected;
				Result.bCollected = GcResult.bCollected;
				Result.NumObjectsBefore = GcResult.NumObjectsBefore;
				Result.NumObjectsAfter = GcResult.NumObjectsAfter;
				Result.DurationMs = GcResult.DurationMs;
				if (!GcResult.bCollected)
				{
					Result.Error = TEXT("collector not enabled in this session (single-shot mode; only -daemon/-interactive/-mcp bring it up)");
				}
				return Result;
			}
		}

		// dump-thumbnail: extract the stored PNG/JPEG thumbnail bytes for an
		// asset and write them to a file. No asset load required — uses the
		// thumbnail table embedded in the .uasset by the editor.
		{
			const TCHAR* Cmd = *Line;
			if (FParse::Command(&Cmd, TEXT("dump-thumbnail")))
			{
				Result.Kind = FCommandResult::EKind::DumpThumbnail;

				FString AssetPath;
				FString OutPath;
				if (!FParse::Value(Cmd, TEXT("AssetPath="), AssetPath))
				{
					Result.bOk = false;
					Result.Error = TEXT("missing -AssetPath=");
					return Result;
				}
				if (!FParse::Value(Cmd, TEXT("Out="), OutPath))
				{
					Result.bOk = false;
					Result.Error = TEXT("missing -Out=");
					return Result;
				}
				Result.AssetPath = AssetPath;
				// UE 5.9: the file goes under the project's Saved folder, as the MCP DumpThumbnail does
				{
					FString SafeOutPath;
					if (!UE::UnrealConsole::Security::ResolveOutputPathUnderSaved(OutPath, SafeOutPath, &Result.Error))
					{
						Result.bOk = false;
						return Result;
					}
					OutPath = SafeOutPath;
				}
				Result.OutPath = OutPath;

				// Accept either /Game/Foo or /Game/Foo.Foo; AR wants the full object path. The asset name to
				// append is the package's leaf segment; only skip the append when that leaf already carries a
				// dot (a dot in an earlier folder segment must not suppress it).
				FString ObjectPath = AssetPath;
				const FString LeafName = FPaths::GetCleanFilename(ObjectPath);
				if (!LeafName.IsEmpty() && !LeafName.Contains(TEXT(".")))
				{
					ObjectPath = ObjectPath + TEXT(".") + LeafName;
				}

				IAssetRegistry& AR = IAssetRegistry::GetChecked();
				const FAssetData AssetData = AR.GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
				if (!AssetData.IsValid())
				{
					Result.bOk = false;
					Result.Error = FString::Printf(TEXT("asset not found in registry: %s"), *AssetPath);
					// Compute the would-be disk path from the package path so the
					// frontend can still report it even when the AR lookup misses.
					FString GuessedFilename;
					if (FPackageName::TryConvertLongPackageNameToFilename(
						AssetData.PackageName.IsNone() ? AssetPath : AssetData.PackageName.ToString(),
						GuessedFilename, TEXT(".uasset")))
					{
						Result.DiskPath = FPaths::ConvertRelativePathToFull(GuessedFilename);
					}
					return Result;
				}
				Result.AssetClass = AssetData.AssetClassPath.ToString();
				{
					FString Filename;
					if (FPackageName::TryConvertLongPackageNameToFilename(
						AssetData.PackageName.ToString(), Filename, TEXT(".uasset")))
					{
						Result.DiskPath = FPaths::ConvertRelativePathToFull(Filename);
					}
				}

				FObjectThumbnail Thumb;
				const bool bLoaded = ThumbnailTools::LoadThumbnailFromPackage(AssetData, Thumb);
				if (!bLoaded || Thumb.GetImageWidth() == 0 || Thumb.GetImageHeight() == 0)
				{
					Result.bOk = false;
					Result.Error = TEXT("no thumbnail stored for this asset");
					return Result;
				}

				const TArray<uint8>& Bytes = Thumb.AccessCompressedImageData();
				if (Bytes.Num() == 0)
				{
					Result.bOk = false;
					Result.Error = TEXT("thumbnail has no compressed data");
					return Result;
				}

				// Sniff the magic bytes directly. GetCompressor()->GetMimeType()
				// can lie (returns "image/png" even when the stored bytes are
				// JPEG), so trust the format the compressor picked at save time.
				FString MimeType = TEXT("application/octet-stream");
				if (Bytes.Num() >= 4)
				{
					if (Bytes[0] == 0xFF && Bytes[1] == 0xD8 && Bytes[2] == 0xFF)
					{
						MimeType = TEXT("image/jpeg");
					}
					else if (Bytes[0] == 0x89 && Bytes[1] == 0x50 && Bytes[2] == 0x4E && Bytes[3] == 0x47)
					{
						MimeType = TEXT("image/png");
					}
				}

				if (!FFileHelper::SaveArrayToFile(Bytes, *OutPath))
				{
					Result.bOk = false;
					Result.Error = FString::Printf(TEXT("failed to write %s"), *OutPath);
					return Result;
				}

				Result.bOk = true;
				Result.MimeType = MimeType;
				Result.ImageWidth = Thumb.GetImageWidth();
				Result.ImageHeight = Thumb.GetImageHeight();
				Result.ByteCount = Bytes.Num();
				return Result;
			}
		}

		// cmd / exec <console command>: run a console command or CVar and print whatever it emits.
		// Inline short-circuit mirroring the ExecConsoleCommand tool — routed through the console
		// manager and self-registered execs (there is no live UEngine in this process to Exec through).
		{
			const TCHAR* Cmd = *Line;
			if (FParse::Command(&Cmd, TEXT("cmd")) || FParse::Command(&Cmd, TEXT("exec")))
			{
				Result.Kind = FCommandResult::EKind::ConsoleCommand;
				const FString ConsoleCmd = FString(Cmd).TrimStartAndEnd();
				if (ConsoleCmd.IsEmpty())
				{
					Result.bOk = false;
					Result.Error = TEXT("usage: cmd <console command>");
					return Result;
				}
				Result.ConsoleCommandLine = ConsoleCmd;

				FStringOutputDevice Capture;
				Capture.SetAutoEmitLineTerminator(true);
				UWorld* World = nullptr;
				bool bHandled = IConsoleManager::Get().ProcessUserConsoleInput(*ConsoleCmd, Capture, World);
				if (!bHandled)
				{
					bHandled |= FSelfRegisteringExec::StaticExec(World, *ConsoleCmd, Capture);
				}
				Result.bConsoleHandled = bHandled;
				Result.ConsoleOutput = MoveTemp(Capture);
				Result.bOk = true;
				return Result;
			}
		}

		// fall-through case - treat anything else as a commandlet run, so convert to a -run= line
		// unless it starts with a -, then we pass it along to UE unchanged
		FString CommandletInput = Line;
		if (Line[0] != TEXT('-'))
		{
			int32 SpaceIdx = INDEX_NONE;
			if (Line.FindChar(TEXT(' '), SpaceIdx))
			{
				CommandletInput = FString::Printf(TEXT("-run=%s %s"),
					*Line.Left(SpaceIdx), *Line.Mid(SpaceIdx + 1));
			}
			else
			{
				CommandletInput = FString::Printf(TEXT("-run=%s"), *Line);
			}
		}

		Result.Kind = FCommandResult::EKind::RunCommandlet;
		const double Start = FPlatformTime::Seconds();
		TArray<FString>* DiagPtr = Context.bCaptureDiagnostics ? &Result.Diagnostics : nullptr;
		Result.ExitCode = RunCommandletFn(CommandletInput, DiagPtr);
		Result.DurationMs = (FPlatformTime::Seconds() - Start) * 1000.0;
		Result.bOk = (Result.ExitCode == 0);
		return Result;
	}

	FString FormatResultAsJson(const FCommandResult& Result)
	{
		auto BoolStr = [](bool b) { return b ? TEXT("true") : TEXT("false"); };
		auto JoinJsonStringArray = [](const TArray<FString>& Items) -> FString
		{
			FString Out;
			for (int32 i = 0; i < Items.Num(); ++i)
			{
				if (i > 0) Out += TEXT(",");
				Out += TEXT("\"");
				Out += EscapeForJson(Items[i]);
				Out += TEXT("\"");
			}
			return Out;
		};

		switch (Result.Kind)
		{
		case FCommandResult::EKind::Empty:
			return TEXT("{\"ok\":false,\"error\":\"empty request line\"}\n");

		case FCommandResult::EKind::Quit:
			return TEXT("{\"ok\":true,\"shuttingDown\":true}\n");

		case FCommandResult::EKind::Ping:
			return FString::Printf(TEXT("{\"ok\":true,\"pid\":%u,\"port\":%d}\n"),
				Result.Pid, Result.Port);

		case FCommandResult::EKind::MountPlugin:
		{
			const FString MountedJson = JoinJsonStringArray(Result.MountedPaths);
			if (Result.bOk)
			{
				return FString::Printf(
					TEXT("{\"ok\":true,\"plugin\":\"%s\",\"mounted\":[%s]}\n"),
					*EscapeForJson(Result.PluginName), *MountedJson);
			}
			return FString::Printf(
				TEXT("{\"ok\":false,\"plugin\":\"%s\",\"error\":\"%s\",\"mounted\":[%s]}\n"),
				*EscapeForJson(Result.PluginName),
				*EscapeForJson(Result.Error),
				*MountedJson);
		}

		case FCommandResult::EKind::CollectGarbage:
			if (!Result.bOk)
			{
				return FString::Printf(TEXT("{\"ok\":false,\"error\":\"%s\"}\n"), *EscapeForJson(Result.Error));
			}
			return FString::Printf(TEXT("{\"ok\":true,\"numObjectsBefore\":%d,\"numObjectsAfter\":%d,\"durationMs\":%.1f}\n"),
				Result.NumObjectsBefore, Result.NumObjectsAfter, Result.DurationMs);

		case FCommandResult::EKind::Help:
		{
			FString Entries;
			bool bFirst = true;
			for (const FBuiltinCommandEntry& Entry : GBuiltinCommands)
			{
				if (!Entry.Usage) continue;  // skip completion-only alias rows
				if (!bFirst) Entries += TEXT(",");
				bFirst = false;
				Entries += FString::Printf(
					TEXT("{\"name\":\"%s\",\"description\":\"%s\"}"),
					*EscapeForJson(Entry.Usage),
					*EscapeForJson(Entry.Description));
			}
			return FString::Printf(TEXT("{\"ok\":true,\"commands\":[%s]}\n"), *Entries);
		}

		case FCommandResult::EKind::ListCommandlets:
			return FString::Printf(TEXT("{\"ok\":true,\"commandlets\":[%s]}\n"),
				*JoinJsonStringArray(Result.CommandletNames));

		case FCommandResult::EKind::RunCommandlet:
			return FString::Printf(
				TEXT("{\"ok\":%s,\"exitCode\":%d,\"durationMs\":%.1f,\"diagnostics\":[%s]}\n"),
				BoolStr(Result.bOk), Result.ExitCode, Result.DurationMs,
				*JoinJsonStringArray(Result.Diagnostics));

		case FCommandResult::EKind::DumpThumbnail:
			if (Result.bOk)
			{
				return FString::Printf(
					TEXT("{\"ok\":true,\"assetPath\":\"%s\",\"class\":\"%s\",\"diskPath\":\"%s\",\"mimeType\":\"%s\",\"width\":%d,\"height\":%d,\"bytes\":%lld,\"out\":\"%s\"}\n"),
					*EscapeForJson(Result.AssetPath), *EscapeForJson(Result.AssetClass),
					*EscapeForJson(Result.DiskPath), *EscapeForJson(Result.MimeType),
					Result.ImageWidth, Result.ImageHeight,
					(long long)Result.ByteCount, *EscapeForJson(Result.OutPath));
			}
			return FString::Printf(
				TEXT("{\"ok\":false,\"assetPath\":\"%s\",\"class\":\"%s\",\"diskPath\":\"%s\",\"error\":\"%s\"}\n"),
				*EscapeForJson(Result.AssetPath), *EscapeForJson(Result.AssetClass),
				*EscapeForJson(Result.DiskPath), *EscapeForJson(Result.Error));

		case FCommandResult::EKind::ConsoleCommand:
			if (!Result.bOk)
			{
				return FString::Printf(TEXT("{\"ok\":false,\"error\":\"%s\"}\n"), *EscapeForJson(Result.Error));
			}
			return FString::Printf(
				TEXT("{\"ok\":true,\"handled\":%s,\"command\":\"%s\",\"output\":\"%s\"}\n"),
				BoolStr(Result.bConsoleHandled), *EscapeForJson(Result.ConsoleCommandLine),
				*EscapeForJson(Result.ConsoleOutput));
		}
		// Defensive default — keeps the compiler quiet and matches the empty-error shape.
		return TEXT("{\"ok\":false,\"error\":\"unhandled result kind\"}\n");
	}

	FString FormatResultAsHuman(const FCommandResult& Result)
	{
		switch (Result.Kind)
		{
		case FCommandResult::EKind::Empty:
			return FString::Printf(TEXT("error: %s\n"), *Result.Error);

		case FCommandResult::EKind::Quit:
			return TEXT("Goodbye.\n");

		case FCommandResult::EKind::Ping:
			if (Result.Port != 0)
			{
				return FString::Printf(TEXT("ok  pid=%u port=%d\n"), Result.Pid, Result.Port);
			}
			return FString::Printf(TEXT("ok  pid=%u\n"), Result.Pid);

		case FCommandResult::EKind::MountPlugin:
		{
			FString Out;
			if (Result.bOk)
			{
				Out = FString::Printf(TEXT("ok  plugin=%s\n"), *Result.PluginName);
			}
			else
			{
				Out = FString::Printf(TEXT("error  plugin=%s: %s\n"),
					*Result.PluginName, *Result.Error);
			}
			if (Result.MountedPaths.Num() > 0)
			{
				Out += TEXT("  mounted:\n");
				for (const FString& M : Result.MountedPaths)
				{
					Out += FString::Printf(TEXT("    %s\n"), *M);
				}
			}
			return Out;
		}

		case FCommandResult::EKind::CollectGarbage:
			if (!Result.bOk)
			{
				return FString::Printf(TEXT("failed  %s\n"), *Result.Error);
			}
			return FString::Printf(TEXT("ok  collected: %d -> %d live objects (%.1fms)\n"),
				Result.NumObjectsBefore, Result.NumObjectsAfter, Result.DurationMs);

		case FCommandResult::EKind::Help:
		{
			FString Out = TEXT("Built-in commands:\n");
			// Pad the usage column for readability. Find the widest usage string
			// first, skipping completion-only alias rows (Usage == nullptr).
			int32 Width = 0;
			for (const FBuiltinCommandEntry& Entry : GBuiltinCommands)
			{
				if (!Entry.Usage) continue;
				Width = FMath::Max<int32>(Width, FCString::Strlen(Entry.Usage));
			}
			for (const FBuiltinCommandEntry& Entry : GBuiltinCommands)
			{
				if (!Entry.Usage) continue;
				const int32 Pad = FMath::Max<int32>(0, Width - FCString::Strlen(Entry.Usage));
				Out += FString::Printf(TEXT("  %s%s   %s\n"), Entry.Usage, *FString::ChrN(Pad, TEXT(' ')), Entry.Description);
			}
			return Out;
		}

		case FCommandResult::EKind::ListCommandlets:
		{
			FString Out = FString::Printf(TEXT("%d commandlet(s):\n"), Result.CommandletNames.Num());
			for (const FString& Name : Result.CommandletNames)
			{
				Out += FString::Printf(TEXT("  %s\n"), *Name);
			}
			return Out;
		}

		case FCommandResult::EKind::RunCommandlet:
			return FString::Printf(TEXT("%s  exitCode=%d  durationMs=%.1f\n"), Result.bOk ? TEXT("ok") : TEXT("error"), Result.ExitCode, Result.DurationMs);

		case FCommandResult::EKind::DumpThumbnail:
			if (Result.bOk)
			{
				return FString::Printf(TEXT("ok  %s  %dx%d  %lld bytes  -> %s\n"),
					*Result.MimeType, Result.ImageWidth, Result.ImageHeight, (long long)Result.ByteCount, *Result.OutPath);
			}
			return FString::Printf(TEXT("error: %s\n"), *Result.Error);

		case FCommandResult::EKind::ConsoleCommand:
			if (!Result.bOk)
			{
				return FString::Printf(TEXT("error: %s\n"), *Result.Error);
			}
			if (Result.ConsoleOutput.IsEmpty())
			{
				return Result.bConsoleHandled ? TEXT("ok (no output)\n") : TEXT("error: command not recognized\n");
			}
			return Result.ConsoleOutput.EndsWith(TEXT("\n")) ? Result.ConsoleOutput : Result.ConsoleOutput + TEXT("\n");
		}
		return TEXT("error: unhandled result kind\n");
	}

	// write directly to stdout in interactive mode, without UE_LOGF's additional tags/timestamps/etc
	void WriteStdout(const FString& Str)
	{
		FTCHARToUTF8 Utf8(*Str);
		std::fwrite(Utf8.Get(), 1, (size_t)Utf8.Length(), stdout);
		std::fflush(stdout);
	}

	FString FirstCommandlineToken(const FString& Line)
	{
		const TCHAR* Cursor = *Line;
		FString Token;
		FParse::Token(Cursor, Token, /*UseEscape*/ false);
		return Token;
	}

	// get the command - stripping -run= if present
	FString ExtractCommandName(const FString& Line)
	{
		FString FirstToken = FirstCommandlineToken(Line);
		if (FirstToken.StartsWith(TEXT("-run="), ESearchCase::IgnoreCase))
		{
			FirstToken = FirstToken.Mid(5);
		}
		return FirstToken;
	}

	bool LineIsBuiltin(const FString& Line)
	{
		const FString FirstToken = FirstCommandlineToken(Line);
		for (const FBuiltinCommandEntry& Entry : GBuiltinCommands)
		{
			if (Entry.Name && FirstToken.Equals(Entry.Name, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	// make a nice ==== command begin ===== separator
	FString MakeBoundarySeparator(const FString& CommandName, const TCHAR* Marker)
	{
		constexpr int32 Width = 60;
		const FString Label = FString::Printf(TEXT(" %s %s "), *CommandName, Marker);
		const int32 Slack = Width - Label.Len();
		if (Slack < 6)
		{
			return FString::Printf(TEXT("===%s===\n"), *Label);
		}
		const int32 Left = Slack / 2;
		const int32 Right = Slack - Left;
		return FString::ChrN(Left, TEXT('=')) + Label + FString::ChrN(Right, TEXT('=')) + TEXT("\n");
	}

	// ---------------- Tab completion ----------------
	//
	// Handle tab completing first token for builtin or commandlet name,
	// or asset path (a token after a spaco or =, starting with a /). For
	// asset path completion, handle mountpoints, packages, assets (but not
	// sub-object names), in the format /Mount/Path/Package/Asset

	TArray<FString> GatherBuiltinCompletions(const FString& Prefix)
	{
		TArray<FString> Out;
		for (const FBuiltinCommandEntry& Entry : GBuiltinCommands)
		{
			if (!Entry.Name) continue;
			const FString Name(Entry.Name);
			if (Prefix.IsEmpty() || Name.StartsWith(Prefix, ESearchCase::IgnoreCase))
			{
				Out.Add(Name);
			}
		}
		return Out;
	}

	TArray<FString> GatherCommandletCompletions(const FString& Prefix)
	{
		TArray<FString> Out;
		UClass* CommandletBase = UCommandlet::StaticClass();
		for (TObjectIterator<UClass> It; It; ++It)
		{
			UClass* Class = *It;
			if (Class == CommandletBase) continue;
			if (Class->HasAnyClassFlags(CLASS_Abstract)) continue;
			if (!Class->IsChildOf(CommandletBase)) continue;
			FString Name = Class->GetName();
			if (Name.EndsWith(TEXT("Commandlet")))
			{
				Name.LeftChopInline(10, EAllowShrinking::No);
			}
			if (Prefix.IsEmpty() || Name.StartsWith(Prefix, ESearchCase::IgnoreCase))
			{
				Out.Add(MoveTemp(Name));
			}
		}
		Out.Sort();
		return Out;
	}

	TArray<FString> GatherPathCompletions(const FString& Token)
	{
		TArray<FString> Out;
		if (!Token.StartsWith(TEXT("/")))
		{
			return Out;
		}

		// split the token at the last '/', everything up to that detemrines the search scope
		int32 LastSlash = INDEX_NONE;
		Token.FindLastChar(TEXT('/'), LastSlash);
		const FString PrefixThruSlash = Token.Left(LastSlash + 1);
		const FString Tail = Token.Mid(LastSlash + 1);

		// if one slash only, we are looking for a mount point
		if (PrefixThruSlash == TEXT("/"))
		{
			TArray<FString> Roots;
			FPackageName::QueryRootContentPaths(Roots);
			Roots.Sort();
			for (const FString& Root : Roots)
			{
				// defensively skip degenerate entries
				if (Root.Len() < 2)
				{
					continue;
				}
				const FString MountName = Root.Mid(1, Root.Len() - 2);
				if (Tail.IsEmpty() || MountName.StartsWith(Tail, ESearchCase::IgnoreCase))
				{
					Out.Add(Root);
				}
			}
			return Out;
		}

		// now look for paths/directories before the final slash, making sure they exist (fail if not)
		FString FilesystemDir;
		if (!FPackageName::TryConvertLongPackageNameToFilename(PrefixThruSlash, FilesystemDir))
		{
			return Out;
		}
		if (!IFileManager::Get().DirectoryExists(*FilesystemDir))
		{
			return Out;
		}

		// add subdirectories to the completion list, with trailing / for easier keyboard entry
		TArray<FString> Subdirs;
		IFileManager::Get().FindFiles(Subdirs, *(FilesystemDir / TEXT("*")), false, true);
		Subdirs.Sort();
		for (const FString& D : Subdirs)
		{
			if (Tail.IsEmpty() || D.StartsWith(Tail, ESearchCase::IgnoreCase))
			{
				Out.Add(PrefixThruSlash + D + TEXT("/"));
			}
		}

		// look for package assets now on disk that match the given path
		auto AddPackageFiles = [&](const TCHAR* Glob)
		{
			TArray<FString> Files;
			IFileManager::Get().FindFiles(Files, *(FilesystemDir / Glob), true, false);
			Files.Sort();
			for (const FString& F : Files)
			{
				const FString Base = FPaths::GetBaseFilename(F);
				if (Tail.IsEmpty() || Base.StartsWith(Tail, ESearchCase::IgnoreCase))
				{
					Out.Add(PrefixThruSlash + Base);
				}
			}
		};
		AddPackageFiles(TEXT("*.uasset"));
		AddPackageFiles(TEXT("*.umap"));

		return Out;
	}

	struct FTokenContext
	{
		int32 TokenStart = 0;
		bool bIsFirstToken = true;
	};

	// find the token at the cursor, and return if it's the first token
	FTokenContext FindCurrentToken(const FString& Line)
	{
		FTokenContext Ctx;
		int32 i = Line.Len();
		while (i > 0 && !FChar::IsWhitespace(Line[i - 1])) --i;
		Ctx.TokenStart = i;
		for (int32 j = 0; j < Ctx.TokenStart; ++j)
		{
			if (!FChar::IsWhitespace(Line[j]))
			{
				Ctx.bIsFirstToken = false;
				break;
			}
		}
		return Ctx;
	}

	// get the set of tab completions based on first token or asset path, 
	// returns replacements for token, not the suffixes after the token
	TArray<FString> ComputeCompletions(const FString& Line)
	{
		const FTokenContext Ctx = FindCurrentToken(Line);
		const FString Token = Line.Mid(Ctx.TokenStart);

		// detect an embedded path inside the current token
		int32 PathStart = INDEX_NONE;
		if (Token.StartsWith(TEXT("/")))
		{
			PathStart = 0;
		}
		else
		{
			int32 EqIdx = INDEX_NONE;
			if (Token.FindLastChar(TEXT('='), EqIdx)
				&& EqIdx + 1 < Token.Len()
				&& Token[EqIdx + 1] == TEXT('/'))
			{
				PathStart = EqIdx + 1;
			}
		}

		if (PathStart != INDEX_NONE)
		{
			const FString PathPart = Token.Mid(PathStart);
			TArray<FString> Cands = GatherPathCompletions(PathPart);
			// re-add the kept prefix (e.g. "-AssetPath=") to each candidate
			// so the caller can replace the entire token unconditionally
			if (PathStart > 0)
			{
				const FString Keep = Token.Left(PathStart);
				for (FString& C : Cands)
				{
					C = Keep + C;
				}
			}
			return Cands;
		}

		if (Ctx.bIsFirstToken)
		{
			TArray<FString> Out = GatherBuiltinCompletions(Token);
			Out.Append(GatherCommandletCompletions(Token));
			Out.Sort();
			return Out;
		}
		return TArray<FString>();
	}

	// per-user, project-agnostic path for the command history ini file
	FString GetHistoryIniPath()
	{
		return FPaths::Combine(
			FString(FPlatformProcess::UserSettingsDir()),
			TEXT("UnrealConsole"),
			TEXT("History.ini"));
	}

}


static void PrintUnrealConsoleUsage()
{
	// Printed straight to stdout (no log category/timestamp prefix) and led by blank lines so the
	// help stands apart from the engine's startup log spam above it. printf is what the -calltool
	// path uses to reach the console here; LocalPrint only hits the debugger on Windows.
	const TCHAR* Usage =
		TEXT("\n\n")
		TEXT("UnrealConsole - headless Unreal Engine host\n")
		TEXT("\n")
		TEXT("Usage:\n")
		TEXT("  UnrealConsole [-projectdir=<dir>] <mode> [options]\n")
		TEXT("\n")
		TEXT("Modes:\n")
		TEXT("  -interactive                 Interactive REPL; reads console commands from stdin.\n")
		TEXT("  -run=<Commandlet> [args]     Run a commandlet and exit.\n")
		TEXT("                                 e.g. -run=DumpAsset -AssetPath=/Engine/BasicShapes/Cube -Out=cube.json\n")
		TEXT("  -mcp [-mcp-port=<N>]         Start the MCP server (HTTP JSON-RPC at /mcp; default port 8000).\n")
		TEXT("                                 Add -p4 to enable Perforce source control for write tools.\n")
		TEXT("  -daemon [-port=<N>]          Persistent line-protocol daemon over a local socket.\n")
		TEXT("                                 May be combined with -mcp to serve both transports.\n")
		TEXT("  -inputdir=<dir> -outputdir=<dir>\n")
		TEXT("                               Legacy: import every file under <inputdir>, save packages to <outputdir>.\n")
		TEXT("\n")
		TEXT("Common options:\n")
		TEXT("  -projectdir=<dir>            Bind to a project (sets up its content mounts). Omit for engine-only.\n")
		TEXT("  -help, -h, -?                Show this help.\n")
		TEXT("\n")
		TEXT("Examples:\n")
		TEXT("  UnrealConsole -mcp -mcp-port=8123 -projectdir=D:/proj/MyGame\n")
		TEXT("  UnrealConsole -run=DumpAsset -AssetPath=/Engine/BasicShapes/Cube -Out=cube.json\n")
		TEXT("  UnrealConsole -interactive\n")
		TEXT("\n");
	printf("%s", TCHAR_TO_UTF8(Usage));
}

int FUnrealConsole::Run()
{
	FString CommandLine = FCommandLine::Get();

	if (FParse::Param(*CommandLine, TEXT("help"))
		|| FParse::Param(*CommandLine, TEXT("h"))
		|| FParse::Param(*CommandLine, TEXT("?")))
	{
		PrintUnrealConsoleUsage();
		return 0;
	}

	// -mcp is serviced when it runs alongside -daemon (whose accept loop pumps the core ticker) or
	// stand-alone (RunMcpIdle pumps it below). It is NOT serviced under -interactive: that loop blocks
	// on stdin inside ReadLine and never ticks the core ticker, so the MCP server's tick-driven request
	// processing would be starved. Reflect that by skipping the server start in the interactive path.
	const bool bInteractive = FParse::Param(*CommandLine, TEXT("interactive"));
	const bool bMcpRequested = FParse::Param(*CommandLine, TEXT("mcp"));
	if (bMcpRequested && bInteractive)
	{
		UE_LOGF(LogUnrealConsole, Warning,
			"-mcp is ignored under -interactive: the REPL blocks on stdin and never ticks the core ticker, "
			"so the MCP server could not be serviced. Use -mcp alone or with -daemon.");
	}
	const bool bMcp = bMcpRequested && !bInteractive;
	if (bMcp)
	{
		int32 McpPort = 8000;
		FParse::Value(*CommandLine, TEXT("-mcp-port="), McpPort);

		IModelContextProtocolModule& McpModule = IModelContextProtocolModule::GetChecked();
		McpModule.StartServer((uint32)McpPort, TEXT("/mcp"));

		// StartServer reports a bind failure only through the log, and a failed restart keeps serving the
		// port the config-driven auto-start already bound, so READY needs a server running on McpPort.
		// Nothing would be served, so exit rather than leave a process that callers wait on forever.
		const FModelContextProtocolServer* McpServer = McpModule.GetServer();
#if UC_WITH_TOOLSETCORE
		if (!McpServer || !McpServer->IsRunning() || McpServer->GetPort() != (uint32)McpPort)
#else
		// UE59_COMPAT: 5.8's server has IsServerRunning() and no GetPort(); the port comparison waits for UE6's MCP server
		if (!McpServer || !McpServer->IsServerRunning())
#endif
		{
			UE_LOGF(LogUnrealConsole, Error,
				"UNREALCONSOLE_MCP_FAILED port=%d: the MCP listener did not start; the LogHttpListener error above gives the reason. Pass -mcp-port=<N> to use another port.",
				McpPort);
			FPlatformMisc::LocalPrint(*FString::Printf(TEXT("UNREALCONSOLE_MCP_FAILED port=%d\n"), McpPort));
			return 1;
		}

		UE_LOGF(LogUnrealConsole, Display,
			"UNREALCONSOLE_MCP_READY port=%d url=http://127.0.0.1:%d/mcp pid=%u",
			McpPort, McpPort, FPlatformProcess::GetCurrentProcessId());
		// Mirror to stdout for log scrapers / nc users.
		FPlatformMisc::LocalPrint(*FString::Printf(
			TEXT("UNREALCONSOLE_MCP_READY port=%d url=http://127.0.0.1:%d/mcp pid=%u\n"),
			McpPort, McpPort, FPlatformProcess::GetCurrentProcessId()));

		// Rendezvous marker for the asset skills. Written only in the pure-mcp path; when
		// -daemon also runs, the daemon marker already carries the mcp_* fields. The sentinel
		// lives at <ProjectIntermediate>/unrealconsole-mcp.sentinel and is auto-removed by the
		// OS when this process exits or crashes, so a stale marker can never outlive the server.
		if (!FParse::Param(*CommandLine, TEXT("daemon")))
		{
			FString ExePath = FPaths::ConvertRelativePathToFull(FString(FPlatformProcess::ExecutablePath()));
			// Forward slashes keep the path valid inside the JSON string and match what the skill wants.
			ExePath.ReplaceInline(TEXT("\\"), TEXT("/"), ESearchCase::CaseSensitive);
			const bool bP4 = FParse::Param(*CommandLine, TEXT("p4"));
			const FString SentinelContents = FString::Printf(
				TEXT("{\"mcp_port\":%d,\"mcp_url\":\"http://127.0.0.1:%d/mcp\",\"pid\":%u,\"p4\":%s,\"exe_path\":\"%s\"}"),
				McpPort, McpPort, FPlatformProcess::GetCurrentProcessId(),
				bP4 ? TEXT("true") : TEXT("false"), *ExePath);

			McpSentinel = FPlatformProcess::CreateProcessSentinelObject();
			if (!McpSentinel.IsValid() || !McpSentinel->CreateSentinelFile(TEXT("unrealconsole-mcp"), SentinelContents))
			{
				UE_LOGF(LogUnrealConsole, Warning,
					"Could not create MCP sentinel marker (another instance may already hold it).");
			}
		}
	}

	// Long-lived multi-command sessions get a WORKING garbage collector; single-shot runs keep the
	// silent no-op. The curated boot deliberately never runs FEngineLoop::PreInit's
	// CloseDisregardForGC, so GIsInitialLoad stays true and CollectGarbage skips every call — the
	// right trade for a run-once-and-exit process, which gets nothing from a collector it will
	// never invoke twice. Sessions that dispatch MANY commands from one process otherwise
	// accumulate every deleted asset and per-command object for their whole lifetime, so they pay
	// the (small, CDO-free) bring-up once, here, before the first command.
	if (FParse::Param(*CommandLine, TEXT("daemon")) || FParse::Param(*CommandLine, TEXT("interactive")) || bMcp)
	{
		UUnrealConsoleHostToolset::EnableGarbageCollectionForLongLivedSession();
	}

	if (FParse::Param(*CommandLine, TEXT("daemon")))
	{
		return RunDaemon(CommandLine);
	}

	if (FParse::Param(*CommandLine, TEXT("interactive")))
	{
		return RunInteractive(CommandLine);
	}

	// -mcp alone: idle-pump the core ticker until quit.
	if (bMcp)
	{
		return RunMcpIdle();
	}

	FString CommandletName;
	if (FParse::Value(*CommandLine, TEXT("-run="), CommandletName))
	{
		return RunCommandletFromCmdLine(CommandLine);
	}

	// Legacy batch import: only runs when -inputdir= is explicitly given. Imports every file
	// under <inputdir> and writes the resulting packages to <outputdir>.
	FString InputDir, OutputDir;
	if (FParse::Value(*CommandLine, TEXT("-inputdir="), InputDir))
	{
		if (!FParse::Value(*CommandLine, TEXT("-outputdir="), OutputDir))
		{
			UE_LOGF(LogUnrealConsole, Error, "-inputdir= requires -outputdir=");
			return 1;
		}

		TArray<FString> FoundFiles;
		IFileManager::Get().FindFiles(FoundFiles, *(InputDir / TEXT("*")), true, false);

		TArray<FString> Inputs;
		for (const FString& File : FoundFiles)
		{
			Inputs.Add(InputDir / File);
		}

		TArray<UObject*> Objects = IAssetTools::Get().ImportAssets(Inputs, TEXT("/Game/"), nullptr, false);

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Standalone;
		for (UObject* Obj : Objects)
		{
			if (Obj)
			{
				UPackage* Pkg = Obj->GetOutermost();
				FString Filename = OutputDir / Pkg->GetName() + FPackageName::GetAssetPackageExtension();
				UPackage::SavePackage(Pkg, nullptr, *Filename, SaveArgs);
			}
		}

		return 0;
	}

	// No recognized mode on the command line — show usage instead of a stale error.
	PrintUnrealConsoleUsage();
	return 1;
}

int FUnrealConsole::RunCommandletFromCmdLine(const FString& CmdLine, TArray<FString>* OutCapturedDiagnostics)
{
	// capture logs and errors from the commandlet run so we can send them back over the wire in daemon mode
	TUniquePtr<FDaemonOutputCapture> Capture;
	if (OutCapturedDiagnostics)
	{
		Capture = MakeUnique<FDaemonOutputCapture>(*OutCapturedDiagnostics);
		GLog->AddOutputDevice(Capture.Get());

		// clean any startup messages, and messages from a previous commandlet in daemonm mode
		OutCapturedDiagnostics->Empty();
	}
	ON_SCOPE_EXIT
	{
		if (Capture)
		{
			GLog->RemoveOutputDevice(Capture.Get());
		}
	};

	FString CommandletName;
	if (!FParse::Value(*CmdLine, TEXT("-run="), CommandletName))
	{
		UE_LOGF(LogUnrealConsole, Error, "Request missing -run=<Commandlet>");
		return 1;
	}
	if (!CommandletName.EndsWith(TEXT("Commandlet")))
	{
		CommandletName += TEXT("Commandlet");
	}

	// Resolve the class before flagging commandlet mode. A module loaded here to find the class would otherwise run
	// its StartupModule with IsRunningCommandlet() true, and in the long-lived daemon/interactive loops that module
	// state outlives the guard below — later non-commandlet dispatches would run against modules left configured
	// for commandlet mode.
	int32 PeriodIdx;
	const bool bModuleQualified = CommandletName.FindChar(TEXT('.'), PeriodIdx);
	UClass* CommandletClass = FindFirstObject<UClass>(*CommandletName, EFindFirstObjectOptions::None, ELogVerbosity::Warning, TEXT("looking for commandlet"));
	if (!CommandletClass && bModuleQualified)
	{
		const FString QualifyingModule = CommandletName.Left(PeriodIdx);
		FModuleManager::Get().LoadModule(*QualifyingModule);
		// Look the class up by its path, so the module the caller named is honoured. A bare-name
		// search would key on the leaf alone and could return a same-named class from any other
		// loaded module, silently running a different commandlet than the one asked for - with the
		// caller's arguments, which may modify files. Naming a module that cannot supply the class
		// is an error, never licence to search elsewhere.
		CommandletClass = FindObject<UClass>(FTopLevelAssetPath(*(TEXT("/Script/") + QualifyingModule), *CommandletName.Mid(PeriodIdx + 1)));
	}
	else if (!CommandletClass)
	{
		// Bare-name resolution: the commandlet's class lives in a module this boot never loaded,
		// and without a module name there is nothing to fault in - the native-class index maps
		// the class name to the unloaded module(s) that define it. Loading here is safe
		// for the same reason the qualified load above is: top of the driver, before commandlet
		// mode is flagged. Name collisions warn and stop at the first candidate that supplies a
		// usable commandlet, so the remaining candidates are never started.
		TArray<FName> CandidateModules;
		if (UE::UnrealConsole::NativeClassIndex::FindModulesForClass(CommandletName, CandidateModules) > 0)
		{
			if (CandidateModules.Num() > 1)
			{
				UE_LOGF(LogUnrealConsole, Warning,
					"Class '%ls' is exported by %d unloaded modules; the first that supplies a commandlet is used.",
					*CommandletName, CandidateModules.Num());
			}
			// Each candidate is resolved inside the module the index named, never by bare name
			// afterwards. Once more than one candidate has loaded, several same-named classes can
			// be in memory and a bare search returns an arbitrary one: that could be a
			// non-commandlet from an unrelated module, or a different commandlet than the index
			// pointed at, which would then run with the caller's arguments.
			UClass* FallbackClass = nullptr;
			for (FName CandidateModule : CandidateModules)
			{
				EModuleLoadResult LoadResult = EModuleLoadResult::Success;
				if (!FModuleManager::Get().LoadModuleWithFailureReason(CandidateModule, LoadResult))
				{
					UE_LOGF(LogUnrealConsole, Warning,
						"Failed to load module '%ls' for commandlet class '%ls' (EModuleLoadResult %d).",
						*CandidateModule.ToString(), *CommandletName, static_cast<int32>(LoadResult));
					continue;
				}
				UE_LOGF(LogUnrealConsole, Display,
					"Loaded module '%ls' for commandlet class '%ls' (native-class index).",
					*CandidateModule.ToString(), *CommandletName);

				UClass* CandidateClass = FindObject<UClass>(FTopLevelAssetPath(*(TEXT("/Script/") + CandidateModule.ToString()), *CommandletName));
				if (CandidateClass == nullptr)
				{
					continue;
				}
				if (CandidateClass->IsChildOf(UCommandlet::StaticClass()) && !CandidateClass->HasAnyClassFlags(CLASS_Abstract))
				{
					CommandletClass = CandidateClass;
					break;
				}
				// An abstract base, or a class that shares the name but is not a commandlet.
				// Keeping the first means the specific errors below still name the problem when
				// nothing usable turns up, while a concrete commandlet in a later candidate
				// module still wins.
				FallbackClass = FallbackClass != nullptr ? FallbackClass : CandidateClass;
			}
			CommandletClass = CommandletClass != nullptr ? CommandletClass : FallbackClass;
		}
	}
	if (!CommandletClass)
	{
		UE_LOGF(LogUnrealConsole, Error, "Commandlet class '%ls' not found", *CommandletName);
		return 1;
	}
	if (!CommandletClass->IsChildOf(UCommandlet::StaticClass()))
	{
		UE_LOGF(LogUnrealConsole, Error, "Class '%ls' is not a UCommandlet subclass", *CommandletName);
		return 1;
	}
	// UCommandlet itself and other abstract bases pass the IsChildOf test but cannot be
	// constructed: NewObject on them returns null in editor builds and fails a checkf elsewhere,
	// either of which would take down the long-lived daemon. Reachable through the bare-name
	// index, and through a trailing-period spelling like -run=Module. that resolves to the base.
	if (CommandletClass->HasAnyClassFlags(CLASS_Abstract))
	{
		UE_LOGF(LogUnrealConsole, Error, "Commandlet class '%ls' is abstract and cannot be run", *CommandletClass->GetPathName());
		return 1;
	}

	// mark we are running a commandlet, scoped so we unset it for future UnrealConsole "command modes" this execution
	TGuardValue<bool> GuardRunningCommandlet(PRIVATE_GIsRunningCommandlet, true);

	UCommandlet* Commandlet = NewObject<UCommandlet>(GetTransientPackage(), CommandletClass);
	Commandlet->AddToRoot();
	// Make GC-root release and (below) GLog deregistration unconditional, so a
	// commandlet that throws / longjmps / fatal-exits doesn't leak the rooted
	// UObject in this long-lived daemon process.
	ON_SCOPE_EXIT { Commandlet->RemoveFromRoot(); };
	Commandlet->ParseParms(*CmdLine);

	// If the command line carries a filesystem path under some foreign
	// <X>/Engine/Content/ tree (e.g. a -AssetPath= pointing at a .uasset from
	// another engine install), remap /Engine/ to point at that tree before the
	// commandlet runs. Startup's MaybeRemapEngineMountPoint covered the
	// -enginedir= / -projectdir= cases; this per-call pass is the escape hatch
	// for any commandlet that accepts raw filesystem inputs.
	UE::ForeignContent::MaybeRemapEngineMountPoint(CmdLine);

	return Commandlet->Main(CmdLine);
}

namespace UE::UnrealConsole::Private
{
	// RAII guard that deletes the daemon marker file on every reachable exit
	// path: normal scope exit, UE's crash handler (OnHandleSystemError, fires
	// before TerminateProcess inside the platform-specific top-level filter),
	// and OnShutdownAfterError. Without this a hard crash leaves a stale
	// marker pointing at a dead pid/port, and the next client that reads it
	// blocks trying to connect to nothing.
	struct FDaemonMarkerGuard
	{
		FString MarkerPath;
		FDelegateHandle SystemErrorHandle;
		FDelegateHandle ShutdownAfterErrorHandle;

		explicit FDaemonMarkerGuard(FString InMarkerPath)
			: MarkerPath(MoveTemp(InMarkerPath))
		{
			if (MarkerPath.IsEmpty())
			{
				return;
			}
			SystemErrorHandle = FCoreDelegates::OnHandleSystemError.AddLambda([Path = MarkerPath]
			{
				IFileManager::Get().Delete(*Path);
			});
			ShutdownAfterErrorHandle = FCoreDelegates::OnShutdownAfterError.AddLambda([Path = MarkerPath]
			{
				IFileManager::Get().Delete(*Path);
			});
		}

		~FDaemonMarkerGuard()
		{
			if (MarkerPath.IsEmpty())
			{
				return;
			}
			FCoreDelegates::OnHandleSystemError.Remove(SystemErrorHandle);
			FCoreDelegates::OnShutdownAfterError.Remove(ShutdownAfterErrorHandle);
			IFileManager::Get().Delete(*MarkerPath);
		}

		FDaemonMarkerGuard(const FDaemonMarkerGuard&) = delete;
		FDaemonMarkerGuard& operator=(const FDaemonMarkerGuard&) = delete;
	};
}

int FUnrealConsole::RunDaemon(const FString& StartupCmdLine)
{
	int32 RequestedPort = 0;
	FParse::Value(*StartupCmdLine, TEXT("-port="), RequestedPort);
	FString MarkerPath;
	FParse::Value(*StartupCmdLine, TEXT("-marker="), MarkerPath);

	// FTcpSocketBuilder fetches the platform socket subsystem; that pointer is
	// only non-null after the Sockets module is loaded.
	FModuleManager::Get().LoadModule(TEXT("Sockets"));
	FModuleManager::Get().LoadModule(TEXT("Networking"));

	// UE 5.9: loopback only, no address reuse (another process cannot bind the same port alongside), and every
	// request carries a per-session token that only this user can read from the marker file.
	const FString SessionToken = UE::UnrealConsole::Security::GenerateSessionToken();
	if (SessionToken.IsEmpty())
	{
		UE_LOGF(LogUnrealConsole, Error, "Could not generate a daemon session token; not starting the daemon");
		return 1;
	}
	if (MarkerPath.IsEmpty())
	{
		MarkerPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealConsole"), FString::Printf(TEXT("daemon-%u.json"), FPlatformProcess::GetCurrentProcessId()));
	}
	MarkerPath = FPaths::ConvertRelativePathToFull(MarkerPath);

	FSocket* Listener = FTcpSocketBuilder(TEXT("UnrealConsoleDaemon"))
		.AsBlocking()
		.BoundToAddress(FIPv4Address(127, 0, 0, 1))
		.BoundToPort(RequestedPort)
		.Listening(1)
		.Build();
	if (!Listener)
	{
		UE_LOGF(LogUnrealConsole, Error, "Failed to create daemon TCP listener");
		return 1;
	}

	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	TSharedRef<FInternetAddr> LocalAddr = SocketSubsystem->CreateInternetAddr();
	Listener->GetAddress(*LocalAddr);
	const int32 BoundPort = LocalAddr->GetPort();
	const uint32 Pid = FPlatformProcess::GetCurrentProcessId();

	if (!MarkerPath.IsEmpty())
	{
		const bool bP4 = FParse::Param(FCommandLine::Get(), TEXT("p4"));
		// Surface the MCP URL alongside the daemon TCP port when -mcp is also on, so skills using the marker
		// can discover both transports without a separate probe.
		FString McpFields;
		if (FParse::Param(FCommandLine::Get(), TEXT("mcp")))
		{
			int32 McpPort = 8000;
			FParse::Value(FCommandLine::Get(), TEXT("-mcp-port="), McpPort);
			McpFields = FString::Printf(
				TEXT(",\"mcp_port\":%d,\"mcp_url\":\"http://127.0.0.1:%d/mcp\""),
				McpPort, McpPort);
		}
		const FString Marker = FString::Printf(
			TEXT("{\"port\":%d,\"pid\":%u,\"started\":\"%s\",\"p4\":%s%s,\"token\":\"%s\"}"),
			BoundPort, Pid, *FDateTime::UtcNow().ToIso8601(),
			bP4 ? TEXT("true") : TEXT("false"),
			*McpFields, *SessionToken);
		// UE59: owner-only, since it carries the token. Requests are "<token> <command>".
		if (!UE::UnrealConsole::Security::WriteOwnerOnlyFile(MarkerPath, Marker))
		{
			// Marker is the clients' rendezvous point — if it didn't land,
			// every client that watches the path will hang waiting for a file
			// that will never appear. Fail loudly rather than serve silently.
			UE_LOGF(LogUnrealConsole, Error,
				"Failed to write daemon marker file '%ls'", *MarkerPath);
			SocketSubsystem->DestroySocket(Listener);
			return 1;
		}
	}
	// Guard runs cleanup on every reachable exit path (normal return, crash
	// handler, post-error shutdown). Constructed after the marker is written
	// so the on-disk file always has a matching deleter registered.
	UE::UnrealConsole::Private::FDaemonMarkerGuard MarkerGuard(MarkerPath);

	UE_LOGF(LogUnrealConsole, Display, "UNREALCONSOLE_DAEMON_READY port=%d pid=%u", BoundPort, Pid);
	UE_LOGF(LogUnrealConsole, Display, "Daemon marker (owner-only; carries the session token): %ls", *MarkerPath);
	// Also emit a plain-text ready line so log scrapers (and `nc` users) see it.
	FPlatformMisc::LocalPrint(*FString::Printf(
		TEXT("UNREALCONSOLE_DAEMON_READY port=%d pid=%u\n"), BoundPort, Pid));

	FDispatchContext DispatchCtx;
	DispatchCtx.BoundPort = BoundPort;
	DispatchCtx.bCaptureDiagnostics = true;

	auto RunCommandletFn = [](const FString& Cmd, TArray<FString>* Diags)
	{
		return RunCommandletFromCmdLine(Cmd, Diags);
	};

	int32 ConsecutiveAcceptFailures = 0;
	while (true)
	{
		// Pump the core ticker so the MCP HTTP server (registered via FTSTicker) can service
		// requests when -mcp coexists with -daemon. Cheap when no work is pending.
		FTSTicker::GetCoreTicker().Tick(0.05f);

		// Short Wait so we return regularly to tick the ticker. Wait returns true when a client
		// connection is pending; if it returns false there's nothing to accept this iteration.
		if (!Listener->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromMilliseconds(50)))
		{
			continue;
		}

		TSharedRef<FInternetAddr> RemoteAddr = SocketSubsystem->CreateInternetAddr();
		FSocket* Client = Listener->Accept(*RemoteAddr, TEXT("UnrealConsoleDaemonClient"));
		if (!Client)
		{
			// Wait said a connection was ready but Accept returned null — error path (transient socket
			// failure, fd exhaustion, etc.). Without backoff this is a tight 100% CPU loop. Log on
			// the first failure of a run, and bail after a sustained burst.
			static constexpr int32 MaxConsecutiveAcceptFailures = 100;
			static constexpr float AcceptFailureBackoffSeconds = 0.1f;
			++ConsecutiveAcceptFailures;
			if (ConsecutiveAcceptFailures == 1)
			{
				const ESocketErrors LastErr = SocketSubsystem->GetLastErrorCode();
				UE_LOGF(LogUnrealConsole, Warning,
					"Daemon Accept() returned null (socket error %d); backing off and retrying.",
					(int32)LastErr);
			}
			if (ConsecutiveAcceptFailures >= MaxConsecutiveAcceptFailures)
			{
				UE_LOGF(LogUnrealConsole, Error,
					"Daemon Accept() failed %d times in a row; exiting.",
					ConsecutiveAcceptFailures);
				break;
			}
			FPlatformProcess::Sleep(AcceptFailureBackoffSeconds);
			continue;
		}
		ConsecutiveAcceptFailures = 0;

		// UE 5.9: the whole request within 5 s and at most 1 MiB, so an idle or flooding client can't stall the
		// ticker or grow memory; then the session token (U6).
		FString Line;
		if (!UE::UnrealConsole::Security::ReadLineWithDeadline(Client, Line, /*DeadlineSeconds*/ 5.0, /*MaxBytes*/ 1024 * 1024))
		{
			SocketSubsystem->DestroySocket(Client);
			continue;
		}
		Line.TrimStartAndEndInline();
		{
			FString Request;
			if (!UE::UnrealConsole::Security::CheckRequestToken(Line, SessionToken, Request))
			{
				UE_LOGF(LogUnrealConsole, Warning, "Daemon request without the session token refused");
				DaemonSendString(Client, TEXT("{\"ok\":false,\"error\":\"unauthorized: requests are '<token> <command>', token in the marker file\"}\n"));
				SocketSubsystem->DestroySocket(Client);
				continue;
			}
			Line = MoveTemp(Request);
		}

		// Suppress the noisy `> %ls` echo for blank input lines so log files
		// stay clean when a client opens-then-closes a connection without
		// sending a request body.
		if (!Line.IsEmpty())
		{
			UE_LOGF(LogUnrealConsole, Display, "> %ls", *Line);
		}

		const FCommandResult Result = DispatchCommand(Line, DispatchCtx, RunCommandletFn);
		DaemonSendString(Client, FormatResultAsJson(Result));
		SocketSubsystem->DestroySocket(Client);

		if (Result.bShouldExit)
		{
			break;
		}

		// Reclaim memory between commandlet runs so a long-lived daemon doesn't
		// bloat. The cheap built-ins (ping/help/mount-plugin/listcommandlets)
		// don't churn enough to justify a GC pass, so only trigger after an
		// actual commandlet invocation.
		if (Result.Kind == FCommandResult::EKind::RunCommandlet)
		{
			CollectGarbage(RF_Standalone);
		}
	}

	SocketSubsystem->DestroySocket(Listener);
	// Marker file is cleaned up by MarkerGuard's destructor on scope exit.
	return 0;
}

int FUnrealConsole::RunInteractive(const FString& /*StartupCmdLine*/)
{
	// Mirror the daemon's "ready" log line so anyone reading the engine log
	// can tell the REPL is up. The visible prompt below is what the human
	// actually interacts with.
	UE_LOGF(LogUnrealConsole, Display,
		"UNREALCONSOLE_INTERACTIVE_READY pid=%u", FPlatformProcess::GetCurrentProcessId());
	WriteStdout(TEXT("\nUnrealConsole interactive mode.\n"));
	WriteStdout(TEXT("Type 'help' for commands, 'quit' to exit.\n"));
#if PLATFORM_WINDOWS
	// The Windows path enables raw-mode editing — advertise the editor
	// features so the user knows what to expect. The non-Windows fallback
	// uses canonical fgets and has none of this, so its intro stays terse.
	WriteStdout(TEXT("Tab completes command names and asset paths.\n"));
	WriteStdout(TEXT("Basic command history (up/down) and cursor editing (left/right/home/end) supported.\n"));
#endif

	FDispatchContext DispatchCtx;
	DispatchCtx.BoundPort = 0;
	// Logs already stream to the user's terminal as they fire; capturing
	// them into the result would just duplicate output. Leave off.
	DispatchCtx.bCaptureDiagnostics = false;

	auto RunCommandletFn = [](const FString& Cmd, TArray<FString>* Diags)
	{
		return RunCommandletFromCmdLine(Cmd, Diags);
	};

	const FString Prompt = TEXT("UnrealConsole> ");
	const FString HistoryPath = GetHistoryIniPath();
	UE::LineEditor::FHistory History;
	History.Load(HistoryPath);

	// Bridge from the platform-agnostic line editor to UnrealConsole's
	// completion logic. ComputeCompletions returns full token replacements
	// keyed off the trailing whitespace-delimited token in the buffer-up-to-
	// cursor view the editor hands us.
	auto CompleteFn = [](const FString& BufferToCursor) -> TArray<FString>
	{
		return ComputeCompletions(BufferToCursor);
	};

	// Flip the console into raw mode for the duration of the loop so the
	// editor can intercept Tab / arrow / Home / End keystrokes. A no-op when
	// stdin isn't a console (piped input keeps cooked-mode line behavior).
	UE::LineEditor::FRawModeScope RawMode;

	while (true)
	{
		// Blank line before every prompt — gives breathing room after the
		// preceding output (engine logs, command result, separator) and also
		// pushes the very first prompt clear of the startup log spam.
		WriteStdout(TEXT("\n"));
		WriteStdout(Prompt);

		FString Line;
		const bool bGotLine = UE::LineEditor::ReadLine(Line, Prompt, History, CompleteFn);
		if (!bGotLine)
		{
			// EOF (Ctrl-D / Ctrl-Z, or input file exhausted). Emit a newline
			// so the next shell prompt doesn't render on the same row as
			// our prompt, then exit cleanly.
			WriteStdout(TEXT("\n"));
			break;
		}
		Line.TrimStartAndEndInline();

		// Skip blank lines silently — printing the empty-request-line error
		// every time the user hits Enter would be obnoxious in a command loop.
		if (Line.IsEmpty())
		{
			continue;
		}
		History.Append(Line);
		// Persist after every accepted command so a crash mid-session
		// doesn't lose the entries the user actually ran.
		History.Save(HistoryPath);

		// Bracket commandlet runs with labeled separators. Engine logs from
		// the run flood the terminal between BEGIN and the result line, so
		// the markers tell you at a glance which run produced which log
		// chunk and where one run ends. Built-ins (ping/help/etc.) are
		// short-output and don't need bracketing.
		const bool bIsCommandletRun = !LineIsBuiltin(Line);
		FString CommandName;
		if (bIsCommandletRun)
		{
			CommandName = ExtractCommandName(Line);
			WriteStdout(MakeBoundarySeparator(CommandName, TEXT("BEGIN")));
		}

		const FCommandResult Result = DispatchCommand(Line, DispatchCtx, RunCommandletFn);
		WriteStdout(FormatResultAsHuman(Result));

		if (Result.bShouldExit)
		{
			break;
		}

		if (bIsCommandletRun)
		{
			WriteStdout(MakeBoundarySeparator(CommandName, TEXT("END")));
		}

		// collect garbage in case any big churned happened. will be quick if not
		CollectGarbage(RF_Standalone);
	}

	return 0;
}

int FUnrealConsole::RunMcpIdle()
{
	// HTTP server already up; pump the core ticker so FModelContextProtocolServer::Tick fires.
	// Actual HTTP work runs on HTTPServer's worker thread, so 20 Hz is plenty.
	while (!IsEngineExitRequested())
	{
		FTSTicker::GetCoreTicker().Tick(0.05f);
		FPlatformProcess::Sleep(0.05f);
	}
	return 0;
}
