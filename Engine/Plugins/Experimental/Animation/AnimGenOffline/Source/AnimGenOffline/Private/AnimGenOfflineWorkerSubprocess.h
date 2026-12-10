// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringView.h"
#include "Containers/UnrealString.h"
#include "HAL/PlatformProcess.h"

namespace UE::AnimGenOffline
{
	/**
	 * Runs an inference worker process and forwards its console output to LogAnimGenOffline.
	 * Routine lines log as Verbose, so a generation does not fill the output log. A Python traceback logs as Error and a
	 * line that mentions a warning, an error, an exception, a failure, "could not" or "cannot" logs as Warning, so problems
	 * stay visible by default.
	 */
	class FAnimGenOfflineWorkerSubprocess
	{
	public:
		// The severity a worker output line is logged with.
		enum class ELineSeverity : uint8
		{
			Verbose,
			Warning,
			Error,
		};

		FAnimGenOfflineWorkerSubprocess() = default;
		FAnimGenOfflineWorkerSubprocess(const FAnimGenOfflineWorkerSubprocess&) = delete;
		FAnimGenOfflineWorkerSubprocess& operator=(const FAnimGenOfflineWorkerSubprocess&) = delete;

		/** Terminates the process when it still runs and releases its handles. */
		~FAnimGenOfflineWorkerSubprocess();

		/**
		 * Launches the process with a hidden window and its standard output and error redirected into the log. A previous
		 * process that has ended is released first.
		 * @param ExecutablePath The executable to run.
		 * @param Arguments The command line arguments.
		 * @return True when the process was created, false when it could not be created or a previous one still runs.
		 */
		bool Launch(const FString& ExecutablePath, const FString& Arguments);

		/** @return True while a launched process is still running. */
		bool IsRunning() const;

		/** Force terminates a running process and forwards the output it left. */
		void Terminate();

		/**
		 * Forwards every complete output line to the log. Once the process has ended it forwards the rest of its output,
		 * releases the process and its pipes, and the next Launch can run.
		 * @return True while the process is still running.
		 */
		bool Update();

		/**
		 * Classifies one output line. A traceback stays an error up to and including its final exception line, so this
		 * keeps state between calls and must see the lines in order.
		 * @param Line One output line without its line break.
		 * @return The severity to log the line with.
		 */
		ELineSeverity ClassifyLine(FStringView Line);

	private:
		// Logs the complete lines in OutputBuffer, and also the trailing partial line when bFlushPartialLine is set.
		void ForwardOutput(bool bFlushPartialLine);

		// Logs one line with the severity ClassifyLine assigns to it.
		void ForwardLine(FStringView Line);

		// Closes the pipes and the process handle and resets the launch state.
		void Release();

		FString OutputBuffer;
		FProcHandle ProcessHandle;
		void* ReadPipe = nullptr;
		void* WritePipe = nullptr;
		bool bIsLaunched = false;

		// True after a traceback header until its final exception line.
		bool bInTraceback = false;
	};
}
