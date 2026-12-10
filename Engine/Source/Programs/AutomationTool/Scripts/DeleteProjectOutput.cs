// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net;
using System.Text;
using System.Threading.Tasks;
using EpicGames.Core;
using UnrealBuildBase;
using UnrealBuildTool;
using Microsoft.Extensions.Logging;

using static AutomationTool.CommandUtils;

namespace AutomationTool
{
	abstract class ArtifactCleanupCommand : BuildCommand
	{
		protected enum EDetectionType
		{
			P4,
			ReadOnly
		};

		protected bool IsPreview { get; set; }

		protected int DeletedFileCount { get; set; }

		protected long DeletedFileSize { get; set; }

		protected List<string> ForbiddenNames { get; set; }

		protected EDetectionType DetectionType = EDetectionType.P4;

		protected void RemoveFile(string FilePath)
		{
			DeletedFileCount++;

			DeletedFileSize += new FileInfo(FilePath).Length;

			if (IsPreview)
			{
				Logger.LogInformation("Would delete {FilePath}", FilePath);
			}
			else
			{
				Logger.LogInformation("Removing {FilePath}", FilePath);
				try
				{
					new FileInfo(FilePath).IsReadOnly = false;
					File.Delete(FilePath);
				}
				catch (Exception Ex)
				{
					Logger.LogError("Failed to delete {FilePath}. {Arg1}", FilePath, Ex.Message);
				}
			}
		}

		protected string GetTotalRemovedString()
		{
			string[] FriendlySizes = { "B", "KB", "MB", "GB", "TB" };
			double CurrentLength = this.DeletedFileSize;
			int Order = 0;
			while (CurrentLength >= 1024 && Order < FriendlySizes.Length - 1)
			{
				Order++;
				CurrentLength = CurrentLength / 1024;
			}

			return string.Format("{0:0.##} {1}", CurrentLength, FriendlySizes[Order]);
		}

		/// <summary>
		/// Removes a file if it's deemed local
		/// </summary>
		/// <param name="FilePath"></param>
		/// <param name="bCheckStatus"></param>
		protected void RemoveFileIfLocal(string FilePath, bool bCheckStatus = true)
		{
			// iOS hack! P4 funcs don't like these paths.
			if (FilePath.Contains("@"))
			{
				return;
			}

			if (!bCheckStatus)
			{
				RemoveFile(FilePath);
			}
			else
			{
				if (DetectionType == EDetectionType.P4)
				{
					if (!P4.FileExistsInDepot(FilePath, false))
					{
						RemoveFile(FilePath);
					}
					else
					{
						Logger.LogDebug("{FilePath} exists in P4. Skipping", FilePath);
					}
				}
				else if (DetectionType == EDetectionType.ReadOnly)
				{
					if (new FileInfo(FilePath).IsReadOnly == false)
					{
						RemoveFile(FilePath);
					}
					else
					{
						Logger.LogDebug("{FilePath} is read only. Skipping", FilePath);
					}
				}
				else
				{
					throw new AutomationException("Unhandled enum type {0}", DetectionType);
				}
			}			
		}
	}



	[Help("Removes output and intermediate files from the specified projects, and optionally the engine")]
	[Help("projects=p1+p2", "Specified projects to clean (also -project=all)")]
	[Help("engine", "Also delete the specified files from under /Engine")]
	[Help("binaries", "delete binary files")]
	[Help("intermediate", "delete intermediate files (but not project files)")]
	[Help("saved", "delete saved files")]
	[Help("ddc", "delete ddc files")]
	[Help("deleteall", "delete binaries, intermediate, saved, ddc")]
	[Help("path", "Path to look at. If unspecified the parent of the engine directory is used.")]
	[Help("pathdepth", "When path is specified this is how many levels deep we look for uproject files (default=3)")]
	[Help("nop4", "Don't query P4. WARNING: every *writable* file in the scanned paths is then treated as a deletable artifact. On non-Perforce workspaces (e.g. Git), or where source/content is checked out writable, this can delete files you want to keep. Always run with -preview first.")]
	[Help("preview", "List what would occur but don't do anything.")]
	[RequireP4]
	class DeleteProjectOutput : ArtifactCleanupCommand
	{
		public override ExitCode Execute()
		{
			IsPreview = ParseParam("preview");

			bool DeleteAll = ParseParam("deleteall");
			bool DeleteBinaries = DeleteAll | ParseParam("binaries");
			bool DeleteIntermediate = DeleteAll | ParseParam("intermediate");
			bool DeleteSaved = DeleteAll | ParseParam("saved");
			bool DeleteDDC = DeleteAll | ParseParam("ddc");
			bool DeleteEngineFiles = ParseParam("engine");

			DetectionType = ParseParam("nop4") ? EDetectionType.ReadOnly : EDetectionType.P4;

			if (!DeleteBinaries && !DeleteIntermediate && !DeleteSaved && !DeleteDDC)
			{
				throw new AutomationException("No artifacts to clean! Use -deleteall or see -help for options");
			}

			string ProjectsArg = ParseParamValue("project", "");
			ProjectsArg = ParseParamValue("projects", ProjectsArg);
			string PathArg = ParseParamValue("path", "");

			List<DirectoryReference> RootsToClean = new List<DirectoryReference>();

			IEnumerable<FileReference> ProjectFiles = new List<FileReference>();

			DirectoryReference RootSearchDir = Unreal.EngineDirectory.ParentDirectory;

			if (string.IsNullOrEmpty(PathArg))
			{ 
				// If no path arg just find the files we naturally find
				ProjectFiles = NativeProjects.EnumerateProjectFiles(Log.Logger);					
			}
			else
			{
				if (DetectionType == EDetectionType.P4)
				{
					throw new AutomationException("When using -path -nop4 must also be specified (and care should be taken!)");
				}

				// search the specified path
				int PathDepth = ParseParamInt("pathdepth", 3);

				RootSearchDir = new DirectoryReference(PathArg);

				ProjectFiles = RecursivelyFindFiles(RootSearchDir, "*.uproject", PathDepth);

				if (!ProjectFiles.Any())
				{
					Logger.LogError("No projects found at {RootSearchDir}", RootSearchDir);
					return ExitCode.Error_UATNotFound;
				}
			}
		
			// Filter projects
			if (!string.IsNullOrEmpty(ProjectsArg))
			{
				// if they have a path to a uproject file then just use that
				if (PathArg.IndexOfAny(Path.GetInvalidFileNameChars()) == -1 && File.Exists(PathArg))
				{
					ProjectFiles = new[] { new FileReference(PathArg) };
				}
				else
				{
					if (!ProjectsArg.Equals("all", StringComparison.OrdinalIgnoreCase))
					{
						var ProjectArgs = ProjectsArg.Split(new[] { '+', ',' }, StringSplitOptions.RemoveEmptyEntries);

						// filter out any files that weren't in the list;
						ProjectFiles = ProjectFiles.Where(F => ProjectsArg.IndexOf(F.GetFileNameWithoutAnyExtensions(), StringComparison.OrdinalIgnoreCase) != -1);
					}
				}

				if (!ProjectFiles.Any())
				{ 
					Logger.LogError("No matching projects for {ProjectsArg}", ProjectsArg);
					return ExitCode.Error_UATNotFound;
				}
			}
			else
			{
				throw new AutomationException("No projects specified. Use -project=P1+P2 or -project=all");
			}

			RootsToClean.AddRange(ProjectFiles.Select(F => F.Directory));

			// clean the engine?
			if (DeleteEngineFiles)
			{
				DirectoryReference EngineDir = DirectoryReference.Combine(Unreal.RootDirectory, "Engine");
				RootsToClean.Add(EngineDir);

				// Treat Engine/Platforms as a list of root folders since all contain binaries, plugins etc
				DirectoryReference PlatformDir = DirectoryReference.Combine(EngineDir, "Platforms");
				RootsToClean.AddRange(DirectoryReference.EnumerateDirectories(PlatformDir));
			}

			if (!RootsToClean.Any())
			{
				throw new AutomationException("No paths to clean. Use -projects=proj1+proj2 or -projects=all, and optionally -engine");
			}

			List<DirectoryReference> AllDirectories = new List<DirectoryReference>();

			// Now go through these directories and add them and plugin/program directories under them to our list.
			foreach (DirectoryReference Dir in RootsToClean)
			{
				AllDirectories.Add(Dir);

				var ProgramsDir = DirectoryReference.Combine(Dir, "Programs");
				if (DirectoryReference.Exists(ProgramsDir))
				{
					var SubDirs = DirectoryReference.EnumerateDirectories(ProgramsDir);
					AllDirectories.AddRange(SubDirs);
				}

				var PluginsDir = DirectoryReference.Combine(Dir, "Plugins");
				if (DirectoryReference.Exists(PluginsDir))
				{
					var SubDirs = DirectoryReference.EnumerateDirectories(PluginsDir, "*", SearchOption.AllDirectories);
					AllDirectories.AddRange(SubDirs);
				}
			}

			// Ignore paths containing these directories
			ForbiddenNames = new List<string>();
			ForbiddenNames.Add(Path.DirectorySeparatorChar + "DotNET");
			ForbiddenNames.Add(Path.DirectorySeparatorChar + "AutomationTool");
			ForbiddenNames.Add(Path.DirectorySeparatorChar + "Intermediate" + Path.DirectorySeparatorChar + "ProjectFiles");

			// clean all the things
			foreach (DirectoryReference Dir in AllDirectories)
			{
				Logger.LogDebug("Checking {Dir}", Dir);

				// Clean the <dir>/binaries path
				RemoveBinariesAndIntermediate(Dir, DeleteBinaries, DeleteIntermediate);

				// clean the saved dir
				if (DeleteSaved)
				{
					DirectoryReference SavedDir = DirectoryReference.Combine(Dir, "Saved");
					CleanDirectory(SavedDir, false);
				}

				// clean DDC path, plus any one that's set as an env var
				if (DeleteDDC)
				{
					DirectoryReference DDCDir = DirectoryReference.Combine(Dir, "DerivedDataCache");
					CleanDirectory(DDCDir, false);
				}
			}

			string[] FriendlySizes = { "B", "KB", "MB", "GB", "TB" };
			double CurrentLength = this.DeletedFileSize;
			int Order = 0;
			while (CurrentLength >= 1024 && Order < FriendlySizes.Length - 1)
			{
				Order++;
				CurrentLength = CurrentLength / 1024;
			}

			Logger.LogInformation("Removed {Arg0} files totalling {Arg1}", this.DeletedFileCount, GetTotalRemovedString());

			return ExitCode.Success;
		}

		/// <summary>
		/// Recursively find files in the specified path up until depth is exhausted
		/// </summary>
		/// <param name="Dir"></param>
		/// <param name="Pattern"></param>
		/// <param name="Depth"></param>
		/// <returns></returns>
		IEnumerable<FileReference> RecursivelyFindFiles(DirectoryReference Dir, string Pattern, int Depth)
		{
			if (Depth == 0)
			{
				return Enumerable.Empty<FileReference>();
			}

			var MatchingFiles = Enumerable.Empty<FileReference>();

			try
			{
				MatchingFiles = MatchingFiles.Concat(DirectoryReference.EnumerateFiles(Dir, Pattern, SearchOption.TopDirectoryOnly));

				IEnumerable<DirectoryReference> SubDirs = DirectoryReference.EnumerateDirectories(Dir, "*", SearchOption.TopDirectoryOnly);

				foreach (var SubDir in SubDirs)
				{
					MatchingFiles = MatchingFiles.Concat(RecursivelyFindFiles(SubDir, Pattern, Depth - 1));
				}
			}
			catch
			{
				Logger.LogWarning("Failed to search path {Dir}.", Dir);
			}

			return MatchingFiles;
		}

		void RemoveDirectoryIfEmpty(DirectoryReference Path)
		{
			// Remove empty directories
			if (!IsPreview && Directory.EnumerateFileSystemEntries(Path.FullName).Any() == false)
			{
				try
				{
					Directory.Delete(Path.FullName);
				}
				catch (Exception Ex)
				{
					Logger.LogError("Failed to delete {Path}. {Arg1}", Path, Ex.Message);
				}
			}
		}

		void CleanDirectory(DirectoryReference Path, bool bCheckPerforce = true)
		{
			if (!DirectoryReference.Exists(Path))
			{
				return;
			}

			if (ForbiddenNames.Any(P => Path.FullName.ToLower().Contains(P.ToLower())))
			{
				return;
			}

			Logger.LogDebug("Cleaning path {Path}", Path);

			var FileList = DirectoryReference.EnumerateFiles(Path, "*");

			foreach (FileReference File in FileList)
			{
				RemoveFileIfLocal(File.FullName, bCheckPerforce);
			}

			// recurse
			var DirectoryList = DirectoryReference.EnumerateDirectories(Path, "*");
			foreach (DirectoryReference Dir in DirectoryList)
			{
				CleanDirectory(Dir, bCheckPerforce);
			}

			RemoveDirectoryIfEmpty(Path);
		}

		void RemoveBinariesAndIntermediate(DirectoryReference Path, bool RemoveBinaries, bool RemoveIntermediates)
		{
			DirectoryReference Binaries = DirectoryReference.Combine(Path, "Binaries");

			if (DirectoryReference.Exists(Binaries) && RemoveBinaries)
			{
				// There are lots of files in Engine/Binaries that are slow to check, so speed this up by only looking in the platform folders.
				foreach (string Platform in UnrealTargetPlatform.GetValidPlatformNames())
				{
					DirectoryReference PlatformBinaries = DirectoryReference.Combine(Binaries, Platform);
					CleanDirectory(PlatformBinaries, true);
				}

				RemoveDirectoryIfEmpty(Binaries);
			}

			if (RemoveIntermediates)
			{
				DirectoryReference Intermediates = DirectoryReference.Combine(Path, "Intermediate");

				if (DirectoryReference.Exists(Intermediates))
				{
					CleanDirectory(Intermediates, false);
				}

				DirectoryReference Build = DirectoryReference.Combine(Path, "Build");

				if (DirectoryReference.Exists(Build))
				{
					CleanDirectory(Build, true);
				}
			}
		}
	}

	[Help("Deletes platform specific files from Source/ThirdParty to save space.")]
	[Help("platforms=p1+p2", "Specified platforms to delete")]
	class DeletePlatformFiles : ArtifactCleanupCommand
	{
		public override ExitCode Execute()
		{
			IsPreview = ParseParam("preview");

			string PlatformArg = ParseParamValue("platforms", "");
			PlatformArg = ParseParamValue("platform", PlatformArg);

			var PlatformList = PlatformArg.Split(new[] { '+', ',' }, StringSplitOptions.RemoveEmptyEntries);
			// Go through all projects and clean them

			// turn this into //.../Linux/... etc
			IEnumerable<string> FileSpecs = PlatformList.Select(P => string.Format("/.../{0}/...", P));

			List<DirectoryReference> AllDirectories = new List<DirectoryReference>();

			AllDirectories.Add(DirectoryReference.Combine(Unreal.EngineDirectory, "Source", "ThirdParty"));
			AllDirectories.Add(DirectoryReference.Combine(Unreal.EngineDirectory, "Platforms"));

			foreach (DirectoryReference Dir in AllDirectories)
			{
				FileFilter Filter = new FileFilter(FileSpecs);
				IEnumerable<FileReference> AllFiles = Filter.ApplyToDirectory(Dir, true);

				foreach (var File in AllFiles)
				{
					RemoveFile(File.FullName);
				}
			}

			Logger.LogInformation("Removed {Arg0} files totalling {Arg1}", this.DeletedFileCount, GetTotalRemovedString());

			return ExitCode.Success;
		}
	}
}
