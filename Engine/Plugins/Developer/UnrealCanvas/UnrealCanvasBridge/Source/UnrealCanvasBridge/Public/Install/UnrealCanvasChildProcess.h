// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "UnrealCanvasExternalNames.h"
#include "CoreTypes.h"
#include "Delegates/DelegateCombinations.h"
#include "HAL/PlatformProcess.h"
#include "Internationalization/Text.h"
#include "Logging/LogMacros.h"

/** Shared by the bootstrap and asset phases, so a user's existing log filter keeps
 *  working across the extraction of the drain out of UnrealCanvasInstaller.cpp. */
UNREALCANVASBRIDGE_API DECLARE_LOG_CATEGORY_EXTERN(LogUnrealCanvasInstall, Log, All);
// (Macro placement above matches UnrealCanvasBridgeModule.h's LogUnrealCanvasBridge, where the
// API macro precedes DECLARE_LOG_CATEGORY_EXTERN — unlike class/struct, which take
// it after the keyword.)

namespace UE::UnrealCanvasBridge
{
	DECLARE_DELEGATE_OneParam(FOnUnrealCanvasChildOutputLine, const FString&);
	DECLARE_DELEGATE_TwoParams(FOnUnrealCanvasChildProgressLine, float /*Progress*/, const FString& /*Message*/);

	/** Bytes of child output retained for the failure card. */
	inline constexpr int32 OutputTailLimit = 4096;

	/** Progress protocol prefix that the bootstrap script and install-assets.py emit.
	 *  Shared so the two drains cannot drift apart on the wire format. */
	inline const FString ProgressPrefix = FString(UE::UnrealCanvas::ExternalNames::InstallProgressTag) + TEXT(" progress ");

	/** The same prefix under LegacyInstallProgressTag, which install-assets.py in older server builds emits. */
	inline const FString LegacyProgressPrefix = FString(UE::UnrealCanvas::ExternalNames::LegacyInstallProgressTag) + TEXT(" progress ");

	/** If Line is a progress line under either tag, the text after its prefix ("42 Extracting"). */
	inline bool TryGetProgressRemainder(const FString& Line, FString& OutRemainder)
	{
		for (const FString* Prefix : { &ProgressPrefix, &LegacyProgressPrefix })
		{
			if (Line.StartsWith(*Prefix))
			{
				OutRemainder = Line.RightChop(Prefix->Len());
				return true;
			}
		}
		return false;
	}

	/**
	 * One hidden child process with its output piped back.
	 *
	 * Drains the pipe, parses the "<InstallProgressTag> progress <0..100> <message>"
	 * protocol that the bootstrap script and install-assets.py both emit, and keeps
	 * a bounded tail of everything else for the failure card.
	 *
	 * Deliberately knows nothing about which script it is running, what its exit
	 * codes mean, or that an install lock exists.
	 *
	 * NOT yet the only drain-and-parse implementation, despite being intended as it.
	 * FUnrealCanvasInstaller (the bootstrap phase) still carries its own verbatim copy of
	 * this line-splitting, ProgressPrefix parsing and OutputTail bounding in
	 * FUnrealCanvasInstaller::DrainOutput; only the asset phase goes through this class.
	 * The extraction was left half-finished.
	 *
	 * So: a change to the progress wire format here does NOT reach the bootstrap
	 * phase. Edit both, or finish moving FUnrealCanvasInstaller onto this class. The shared
	 * ProgressPrefix and OutputTailLimit below at least keep the two copies agreeing
	 * on the token and the bound.
	 */
	class UNREALCANVASBRIDGE_API FUnrealCanvasChildProcess
	{
	public:
		FUnrealCanvasChildProcess() = default;
		~FUnrealCanvasChildProcess();

		/**
		 * Non-copyable: ProcessHandle and the two pipe handles are raw OS resources
		 * released in the destructor. A shallow memberwise copy would leave two
		 * objects believing they own the same process and pipes, so the second
		 * destructor would terminate an unrelated process and double-close handles
		 * whose values the OS may already have reused.
		 *
		 * Non-movable as a consequence, which is deliberate: this is held as a direct
		 * member for the whole run, never relocated.
		 */
		FUnrealCanvasChildProcess(const FUnrealCanvasChildProcess&) = delete;
		FUnrealCanvasChildProcess& operator=(const FUnrealCanvasChildProcess&) = delete;

		/**
		 * Spawn Exe with Args, hidden, with a read pipe attached.
		 *
		 * @return False when a child is already running, when the pipe could not be
		 *         created, or when the spawn failed. No handle is left open on failure.
		 */
		bool Launch(const FString& Exe, const FString& Args);

		bool IsRunning() const
		{
			return ProcessHandle.IsValid();
		}

		/**
		 * Read whatever the child has written, then test whether it has exited.
		 *
		 * @param OutExitCode Written only when this returns true.
		 * @return True exactly once per launch, once the child has exited and its
		 *         final output has been drained.
		 */
		bool PollForExit(int32& OutExitCode);

		/**
		 * Feed raw child output to the line parser.
		 *
		 * Public so the progress protocol can be tested without spawning anything.
		 * Callers outside a test have no reason to use it; PollForExit does the
		 * reading.
		 */
		void AppendOutput(const FString& Chunk);

		/** Called for each complete non-progress line before the diagnostic tail
		 *  is trimmed. Consumers can retain bounded per-item outcomes for long runs.
		 *  The binding survives Reset; callbacks must not reset or poll this child. */
		FOnUnrealCanvasChildOutputLine& OnOutputLine() { return OutputLineDelegate; }

		/** Called for each progress line, in order, with its 0..1 figure and its message
		 *  (empty when the line has none). GetProgressMessage shows only the last line of
		 *  a poll, which can stand for several. Same rules as OnOutputLine. */
		FOnUnrealCanvasChildProgressLine& OnProgressLine() { return ProgressLineDelegate; }

		/** 0..1 from the last progress line. Never rescaled for a multi-phase run. */
		float GetProgress() const
		{
			return Progress;
		}

		FText GetProgressMessage() const
		{
			return ProgressMessage;
		}

		/** Tail of the child's non-progress output, shown on the failure card. */
		const FString& GetOutputTail() const
		{
			return OutputTail;
		}

		/**
		 * Clear progress and output so this instance can drive another child.
		 * Ignored while one is still running, since that would discard the output
		 * belonging to a run still in flight.
		 */
		void Reset();

	private:
		void DrainOutput();
		void ClosePipes();

		FProcHandle ProcessHandle;
		void* ReadPipe = nullptr;
		void* WritePipe = nullptr;

		/** Partial line carried across polls, since pipe reads split arbitrarily. */
		FString PendingOutput;

		FString OutputTail;
		FOnUnrealCanvasChildOutputLine OutputLineDelegate;
		FOnUnrealCanvasChildProgressLine ProgressLineDelegate;

		float Progress = 0.0f;
		FText ProgressMessage;
	};
}
