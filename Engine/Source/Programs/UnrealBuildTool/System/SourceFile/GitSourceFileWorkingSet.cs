// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Threading;
using EpicGames.Core;
using Microsoft.Extensions.Logging;
using OpenTelemetry.Trace;
using UnrealBuildBase;

namespace UnrealBuildTool
{
	/// <summary>
	/// Queries the working set for files tracked by Git.
	/// </summary>
	class GitSourceFileWorkingSet : ISourceFileWorkingSet
	{
		readonly DirectoryReference RootDir;
		Process? BackgroundProcess;
		readonly Lock BackgroundProcessDisposeLock = new();
		readonly Lazy<bool> BackgroundProcessDone;
		readonly HashSet<FileReference> Files;
		readonly List<DirectoryReference> Directories;
		readonly List<string> ErrorOutput;
		readonly GitSourceFileWorkingSet? Inner;

		/// <summary>
		/// Constructor
		/// </summary>
		/// <param name="GitPath">Path to the Git executable</param>
		/// <param name="RootDir">Root directory to run queries from (typically the directory containing the .git folder, to ensure all subfolders can be searched)</param>
		/// <param name="Inner">An inner working set. This allows supporting multiple Git repositories (one containing the engine, another containing the project, for example)</param>
		/// <param name="Logger">Logger for output</param>
		public GitSourceFileWorkingSet(string GitPath, DirectoryReference RootDir, GitSourceFileWorkingSet? Inner, ILogger Logger)
		{
			this.RootDir = RootDir;
			Files = [];
			Directories = [];
			ErrorOutput = [];
			this.Inner = Inner;

			Logger.LogInformation("Using 'git status' to determine working set for adaptive non-unity build ({RootDir}).", RootDir);

			string Arguments = "--no-optional-locks status --porcelain";
			BackgroundProcess = new()
			{
				StartInfo = new()
				{
					FileName = GitPath,
					Arguments = Arguments,
					WorkingDirectory = RootDir.FullName,
					RedirectStandardOutput = true,
					RedirectStandardError = true,
					UseShellExecute = false
				}
			};
			try
			{
				BackgroundProcess.ErrorDataReceived += ErrorDataReceived;
				BackgroundProcess.OutputDataReceived += OutputDataReceived;
				BackgroundProcess.Start();
				BackgroundProcess.BeginErrorReadLine();
				BackgroundProcess.BeginOutputReadLine();
			}
			catch
			{
				Logger.LogInformation("Failed to start git process using command line {GitPath} {Arguments}", GitPath, Arguments);
				BackgroundProcess.Dispose();
				BackgroundProcess = null;
			}

			BackgroundProcessDone = new Lazy<bool>(() =>
			{
				if (BackgroundProcess == null)
				{
					return true;
				}

				using TelemetrySpan _ = UbtTracer.StartActiveSpan("GitWait");

				if (BackgroundProcess.WaitForExit(500) == false)
				{
					Logger.LogInformation("Waiting for 'git status' command to complete");
				}
				if (BackgroundProcess.WaitForExit(15000) == false)
				{
					Logger.LogInformation("Terminating git child process due to timeout");
					try
					{
						BackgroundProcess.Kill();
					}
					catch
					{
					}
				}
				BackgroundProcess.WaitForExit();
				lock (BackgroundProcessDisposeLock)
				{
					BackgroundProcess.Dispose();
					BackgroundProcess = null;
				}
				return true;
			});
		}

		/// <summary>
		/// Dispose of this object
		/// </summary>
		public void Dispose()
		{
			lock (BackgroundProcessDisposeLock)
			{
				if (BackgroundProcess != null && !BackgroundProcess.HasExited)
				{
					try
					{
						BackgroundProcess.Kill();
						BackgroundProcess.Dispose();
						BackgroundProcess = null;
					}
					catch
					{
					}
				}
			}
			bool _ = BackgroundProcessDone.Value;

			Inner?.Dispose();
		}

		/// <summary>
		/// Checks if the given file is part of the working set
		/// </summary>
		/// <param name="File">File to check</param>
		/// <returns>True if the file is part of the working set, false otherwise</returns>
		public bool Contains(FileItem File)
		{
			// Generated .cpp files should never be treated as part of the working set
			if (File.HasExtension(".gen.cpp"))
			{
				return false;
			}

			bool _ = BackgroundProcessDone.Value;

			if (Files.Contains(File.Location) || Directories.Any(x => File.Location.IsUnderDirectory(x)))
			{
				return true;
			}
			if (Inner != null && Inner.Contains(File))
			{
				return true;
			}
			return false;
		}

		/// <summary>
		/// Parse output text from Git
		/// </summary>
		void OutputDataReceived(object Sender, DataReceivedEventArgs Args)
		{
			if (Args.Data != null && Args.Data.Length > 3 && Args.Data[2] == ' ')
			{
				int MinIdx = 3;
				int MaxIdx = Args.Data.Length;

				while (MinIdx < MaxIdx && Char.IsWhiteSpace(Args.Data[MinIdx]))
				{
					MinIdx++;
				}

				while (MinIdx < MaxIdx && Char.IsWhiteSpace(Args.Data[MaxIdx - 1]))
				{
					MaxIdx--;
				}

				int ArrowIdx = Args.Data.IndexOf(" -> ", MinIdx, MaxIdx - MinIdx, StringComparison.Ordinal);
				if (ArrowIdx == -1)
				{
					AddPath(Args.Data.Substring(MinIdx, MaxIdx - MinIdx));
				}
				else
				{
					AddPath(Args.Data.Substring(MinIdx, ArrowIdx - MinIdx));
					int ArrowEndIdx = ArrowIdx + 4;
					AddPath(Args.Data.Substring(ArrowEndIdx, MaxIdx - ArrowEndIdx));
				}
			}
		}

		/// <summary>
		/// Handle error output text from Git
		/// </summary>
		void ErrorDataReceived(object Sender, DataReceivedEventArgs Args)
		{
			if (Args.Data != null)
			{
				ErrorOutput.Add(Args.Data);
			}
		}

		/// <summary>
		/// Add a path to the working set
		/// </summary>
		/// <param name="Path">Path to be added</param>
		void AddPath(string Path)
		{
			if (Path.EndsWith('/'))
			{
				Directories.Add(DirectoryReference.Combine(RootDir, Path));
			}
			else
			{
				Files.Add(FileReference.Combine(RootDir, Path));
			}
		}
	}
}
