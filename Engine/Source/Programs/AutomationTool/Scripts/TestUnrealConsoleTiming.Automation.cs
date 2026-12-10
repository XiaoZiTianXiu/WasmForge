// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Diagnostics;
using System.Text.Json;
using EpicGames.Core;
using Microsoft.Extensions.Logging;

namespace AutomationTool
{
	[Help("Times the UnrealEditor -unrealconsole boot, and fails when the fastest run is over budget.")]
	[Help("Each run boots with -help, which prints usage and exits, so no command or asset is involved and the test works without synced content.")]
	[Help("Wall time is gated because the -profilejson= boot phases start after the engine prologue and stop before shutdown.")]
	[Help("-Project=<Path>", "Project to boot. Omit to boot the engine without a project.")]
	[Help("-Runs=<N>", "Number of runs; the fastest one is gated, so one slow run on a busy host doesn't fail (default 3)")]
	[Help("-MaxSeconds=<N>", "Wall-time budget in seconds for the fastest run (default 20)")]
	class TestUnrealConsoleTiming : BuildCommand
	{
		const string UsageMarker = "UnrealConsole - headless Unreal Engine host";

		public override void ExecuteBuild()
		{
			FileReference ProjectFile = ParseOptionalFileReferenceParam("Project");
			if (ProjectFile != null && !FileReference.Exists(ProjectFile))
			{
				throw new AutomationException("Specified project file '{0}' was not found", ProjectFile);
			}
			int Runs = Math.Max(ParseParamInt("Runs", 3), 1);
			int MaxSeconds = ParseParamInt("MaxSeconds", 20);

			string EditorExe = ProjectUtils.GetEditorForProject(ProjectFile).FullName;
			DirectoryReference OutputDir = DirectoryReference.Combine(new DirectoryReference(CmdEnv.LogFolder), "UnrealConsoleTiming");
			DirectoryReference.CreateDirectory(OutputDir);

			double FastestSeconds = double.MaxValue;
			FileReference FastestProfileFile = null;
			for (int Index = 1; Index <= Runs; Index++)
			{
				FileReference LogFile = FileReference.Combine(OutputDir, $"Run{Index}.log");
				FileReference ProfileFile = FileReference.Combine(OutputDir, $"Run{Index}.profile.json");
				DeleteFile_NoExceptions(LogFile.FullName);
				DeleteFile_NoExceptions(ProfileFile.FullName);

				string Arguments = String.Format("{0} -unrealconsole -help -profilejson={1} -abslog={2} -unattended -nosplash -nopause -CrashForUAT{3}",
					(ProjectFile == null) ? "" : MakePathSafeToUseWithCommandLine(ProjectFile.FullName),
					EnginePath(ProfileFile),
					MakePathSafeToUseWithCommandLine(LogFile.FullName),
					IsBuildMachine ? " -buildmachine" : "");

				Stopwatch Timer = Stopwatch.StartNew();
				IProcessResult Result = Run(EditorExe, Arguments, Options: ERunOptions.AppMustExist | ERunOptions.UTF8Output, Identifier: "UnrealConsole");
				Timer.Stop();

				// The editor host can exit 0 after a fatal error, so the usage text is the success check as well
				if (Result.ExitCode != 0 || !Result.Output.Contains(UsageMarker, StringComparison.Ordinal))
				{
					throw new AutomationException("Run {0} failed (exit code {1}) without printing usage; see {2}", Index, Result.ExitCode, LogFile);
				}

				double Seconds = Timer.Elapsed.TotalSeconds;
				Logger.LogInformation("Run {Index}: {Seconds:0.0}s", Index, Seconds);
				if (Seconds < FastestSeconds)
				{
					FastestSeconds = Seconds;
					FastestProfileFile = ProfileFile;
				}
			}

			LogPhases(FastestProfileFile);

			if (FastestSeconds > MaxSeconds)
			{
				throw new AutomationException("-unrealconsole took {0:0.0}s in its fastest of {1} runs, over the {2}s budget", FastestSeconds, Runs, MaxSeconds);
			}
			Logger.LogInformation("-unrealconsole took {Seconds:0.0}s in its fastest of {Runs} runs, within the {MaxSeconds}s budget", FastestSeconds, Runs, MaxSeconds);
		}

		// The engine's argument parser processes backslash escapes, so engine-facing paths use forward slashes
		static string EnginePath(FileReference File)
		{
			return MakePathSafeToUseWithCommandLine(File.FullName.Replace('\\', '/'));
		}

		static void LogPhases(FileReference ProfileFile)
		{
			if (!FileReference.Exists(ProfileFile))
			{
				Logger.LogWarning("No boot phase profile at {ProfileFile}", ProfileFile);
				return;
			}

			using JsonDocument Profile = JsonDocument.Parse(FileReference.ReadAllText(ProfileFile));
			Logger.LogInformation("Boot phases ({ProfileFile}):", ProfileFile.GetFileName());
			foreach (JsonElement Phase in Profile.RootElement.GetProperty("phases").EnumerateArray())
			{
				string Line = String.Format("  {0,-40} {1,10:0.0} ms  (+{2:0.0} ms)",
					Phase.GetProperty("phase").GetString(), Phase.GetProperty("timeMs").GetDouble(), Phase.GetProperty("deltaMs").GetDouble());
				Logger.LogInformation("{Line}", Line);
			}
		}
	}
}
