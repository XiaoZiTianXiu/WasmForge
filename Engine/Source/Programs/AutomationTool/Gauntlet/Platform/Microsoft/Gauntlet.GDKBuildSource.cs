// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using System.Xml;
using System.Xml.Linq;
using System.Xml.XPath;
using AutomationTool;
using EpicGames.Core;
using Gauntlet;
using UnrealBuildTool;
using UnrealBuildTool.GDK;
using static AutomationTool.CommandUtils;

namespace Gauntlet
{
	/// <summary>
	/// Represents a packaged GDK build that can be installed
	/// </summary>
	public class GDKPackagedBuild : IBuild
	{
		/// <summary>
		/// Preference Order for this build over other types (loose file)
		/// </summary>
		public int PreferenceOrder { get { return 0; } }

		/// <summary>
		/// Metadata for this package
		/// </summary>
		public UnrealBuildTool.GDK.GDKGameConfigInfo MetaData { get; protected set; }

		/// <summary>
		/// Flags that represent the properties of this build
		/// </summary>
		public BuildFlags Flags { get; protected set; }

		/// <summary>
		/// Flavor of this build.
		/// </summary>
		public string Flavor => "";

		public bool SupportsAdditionalFileCopy => false;

		/// <summary>
		/// Configuration of the executable in this package
		/// </summary>
		public UnrealTargetConfiguration Configuration { get; protected set; }

		/// <summary>
		/// Platform that this build runs on
		/// </summary>
		public UnrealTargetPlatform Platform { get; private set; }

		/// <summary>
		/// Path of this package
		/// </summary>
		public string PackageFilename;

		/// <summary>
		/// /Constructor that takes all relevant info
		/// </summary>
		/// <param name="InPlatform"></param>
		/// <param name="InConfig"></param>
		/// <param name="InFlags"></param>
		/// <param name="InPackageFilename"></param>
		/// <param name="InInfo"></param>
		public GDKPackagedBuild(UnrealTargetPlatform InPlatform, UnrealTargetConfiguration InConfig, BuildFlags InFlags, string InPackageFilename, GDKGameConfigInfo InInfo)
		{
			Platform = InPlatform;
			Configuration = InConfig;
			Flags = InFlags | BuildFlags.Packaged;
			MetaData = InInfo;
			PackageFilename = InPackageFilename;
		}

		/// <summary>
		/// Packaged builds can only support Clients
		/// </summary>
		/// <param name="Role"></param>
		/// <returns></returns>
		public bool CanSupportRole(UnrealTargetRole Role)
		{
			return Role.IsClient();
		}

#region MSIXVC1
		/// <summary>
		/// Discover builds from the appxmanifest.xml file that MSIXVC1 packaging emits alongside a package
		/// </summary>
		internal static IEnumerable<T> MSIXVC1_CreateFromAppXManifest<T>(UnrealTargetPlatform InPlatform, string InProjectName, string InPackageName, string InAppxManifestFilename) where T : GDKPackagedBuild
		{
			// Get the package build configuration
			XDocument AppxManifestXML = null;
			try
			{
				AppxManifestXML = XDocument.Load(InAppxManifestFilename);
			}
			catch (Exception Ex)
			{
				Log.Warning(KnownLogEvents.Gauntlet_BuildDropEvent, "Error loading appxmanifest xml in {File} : {Exception}, ignoring", InAppxManifestFilename, Ex.Message);
				return [];
			}

			XNamespace np = AppxManifestXML.Root.GetDefaultNamespace();
			string[] PackageBinaries = (from Application in AppxManifestXML.Descendants(np+"Application")
										where ((string)Application.Attribute("Executable")).Contains(".exe") && ((string)Application.Attribute("Executable")).Contains(InProjectName)
										select Application.Attribute("Executable").Value).ToArray();

			if (PackageBinaries.Length == 0)
			{
				Log.Warning(KnownLogEvents.Gauntlet_BuildDropEvent, "Unable to parse application binary from appxmanifest {File}, ignoring", InAppxManifestFilename);
				return [];
			}

			GDKGameConfigInfo PackageMetaData = new(Path.GetFileNameWithoutExtension(InPackageName));
			return PackageBinaries.Select(Binary => CreateBuild<T>(InPlatform, InProjectName, InPackageName, Binary, PackageMetaData)).ToList();
		}
#endregion

#region MSIXVC2
		/// <summary>
		/// Discover builds from an MSIXVC2 package by extracting MicrosoftGame.config directly out of it with packageutil's extract command
		/// </summary>
		internal static IEnumerable<T> MSIXVC2_CreateFromPackage<T>(UnrealTargetPlatform InPlatform, string InProjectName, string InPackageName) where T : GDKPackagedBuild
		{
			string PackageUtilPath = Path.Combine(GDKExports.GetGSDKRoot(), "bin", GDKExports.IsMSIXVC2Preview() ? "PackageUtil2.exe" : "PackageUtil.exe");
			string TempExtractDir = Path.Combine(Path.GetTempPath(), Guid.NewGuid().ToString("N"));

			try
			{
				Directory.CreateDirectory(TempExtractDir);

				string CommandLine = $"extract /pd \"{InPackageName}\" /file MicrosoftGame.config /out \"{TempExtractDir}\"";
				IProcessResult Result = CommandUtils.Run(PackageUtilPath, CommandLine, Options: ERunOptions.AppMustExist | ERunOptions.NoLoggingOfRunCommand);
				if (Result.ExitCode != 0)
				{
					Log.Warning(KnownLogEvents.Gauntlet_BuildDropEvent, "Failed to extract MicrosoftGame.config from MSIXVC2 package {Package} - \"{Tool}\" returned {Code}. Ignoring.", InPackageName, PackageUtilPath, Result.ExitCode);
					return [];
				}

				string ExtractedMicrosoftGameConfig = Path.Combine(TempExtractDir, "MicrosoftGame.config");
				if (!File.Exists(ExtractedMicrosoftGameConfig))
				{
					Log.Warning(KnownLogEvents.Gauntlet_BuildDropEvent, "No MicrosoftGame.config found after extracting from MSIXVC2 package {Package}. Ignoring.", InPackageName);
					return [];
				}

				GDKGameConfigInfo PackageMetaData = new(FileReference.FromString(ExtractedMicrosoftGameConfig));
				if (PackageMetaData.IdToExecuatable == null || PackageMetaData.IdToExecuatable.Count == 0)
				{
					Log.Warning(KnownLogEvents.Gauntlet_BuildDropEvent, "Unable to parse application binary from MicrosoftGame.config extracted from {Package}, ignoring", InPackageName);
					return [];
				}

				return PackageMetaData.IdToExecuatable.Values.Select(Binary => CreateBuild<T>(InPlatform, InProjectName, InPackageName, Binary, PackageMetaData)).ToList();
			}
			catch (Exception Ex)
			{
				// e.g. PackageUtil[2].exe not found on this machine - don't let this take down discovery of every other package in the folder
				Log.Warning(KnownLogEvents.Gauntlet_BuildDropEvent, "Failed to discover MSIXVC2 build from package {Package}: {Exception}. Ignoring.", InPackageName, Ex.Message);
				return [];
			}
			finally
			{
				try
				{
					Directory.Delete(TempExtractDir, true);
				}
				catch (Exception Ex)
				{
					Log.Warning(KnownLogEvents.Gauntlet_BuildDropEvent, "Failed to clean up temporary extraction folder {Folder}: {Exception}", TempExtractDir, Ex.Message);
				}
			}
		}
#endregion

		/// <summary>
		/// Attempts to find any packaged builds at the provided path.
		/// </summary>
		/// <param name="InPlatform"></param>
		/// <param name="InProjectName"></param>
		/// <param name="InPath"></param>
		/// <param name="InPackageFileRexEx"></param>
		/// <returns></returns>
		public static IEnumerable<GDKPackagedBuild> CreateFromPath(UnrealTargetPlatform InPlatform, string InProjectName, string InPath, string InPackageFileRexEx)
		{
			return CreateFromPath<GDKPackagedBuild>(InPlatform, InProjectName, InPath, InPackageFileRexEx);
		}

		internal static IEnumerable<T> CreateFromPath<T>(UnrealTargetPlatform InPlatform, string InProjectName, string InPath, string InPackageFileRexEx) where T : GDKPackagedBuild
		{
			List<T> DiscoveredBuilds = new List<T>();

			IEnumerable<string> Packages = DirectoryUtils.FindFiles(InPath, new Regex(InPackageFileRexEx));

			foreach (string PackageName in Packages)
			{
				string PackageFilename = Path.GetFileNameWithoutExtension(PackageName);
				string AppxManifestFilename = Path.Combine(Path.GetDirectoryName(PackageName), $"{PackageFilename}_appxmanifest.xml");

				IEnumerable<T> PackageBuilds;
				if (File.Exists(AppxManifestFilename))
				{
					PackageBuilds = MSIXVC1_CreateFromAppXManifest<T>(InPlatform, InProjectName, PackageName, AppxManifestFilename);
				}
				else if (GDKExports.IsMSIXVC2Supported(InPlatform))
				{
					// note: we don't need to worry if they're opted in to MSIXVC2 or not because we're just using the tools to get the package information
					// the MSIXVC2 packageinfo works on all gdk platforms so once it's out of preview we can remove the MSIXVC1 functions
					PackageBuilds = MSIXVC2_CreateFromPackage<T>(InPlatform, InProjectName, PackageName);
				}
				else
				{
					Log.Warning(KnownLogEvents.Gauntlet_BuildDropEvent, "No appxmanifest {File} file for GDK package {Package}. Ignoring.", Path.GetFileName(AppxManifestFilename), PackageName);
					continue;
				}

				DiscoveredBuilds.AddRange(PackageBuilds);
			}

			return DiscoveredBuilds;
		}

		/// <summary>
		/// Builds a single T from one discovered package binary, sharing the config-detection/flags/instantiation
		/// logic regardless of which manifest format (AppxManifest.xml or MicrosoftGame.config) it came from.
		/// </summary>
		internal static T CreateBuild<T>(UnrealTargetPlatform InPlatform, string InProjectName, string InPackageName, string InBinaryFileName, GDKGameConfigInfo InPackageMetaData) where T : GDKPackagedBuild
		{
			string PackageBinaryFileName = Path.GetFileName(InBinaryFileName);

			UnrealTargetConfiguration UnrealConfig = UnrealHelpers.GetConfigurationFromExecutableName(InProjectName, PackageBinaryFileName);

			// all builds are packaged and can be launched with any command line
			BuildFlags Flags = BuildFlags.Packaged | BuildFlags.CanReplaceCommandLine;

			// flag as content only if we're using UnrealGame.exe
			if (PackageBinaryFileName.Equals("UnrealGame.exe", StringComparison.OrdinalIgnoreCase))
			{
				Flags |= BuildFlags.ContentOnlyProject;
			}

			T DiscoveredBuild = Activator.CreateInstance(typeof(T), InPlatform, UnrealConfig, Flags, InPackageName, InPackageMetaData) as T;
			return DiscoveredBuild;
		}
	}

	/// <summary>
	/// A build source for GDK that finds and returns packaged builds
	/// </summary>
	public abstract class GDKPackagedBuildSource : IFolderBuildSource
	{
		protected UnrealTargetPlatform Platform { get; set; }

		protected string DirectorySearchPattern { get; set; }

		public string BuildName { get; private set; }

		public string PackageFileExtension { get; protected set; }

		public string PackageSuffix { get; protected set; }

		/// <summary>
		/// Regular expression for standard GDK package file name - [PackageName][Suffix].[Extension]
		/// </summary>
		public string PackageFileRexEx { get { return GDKGameConfigInfo.PackageIdentityRegEx + PackageSuffix + "." + PackageFileExtension + "$"; } }


		/// <summary>
		/// Platforms we can support
		/// </summary>
		/// <param name="InPlatform"></param>
		public bool CanSupportPlatform(UnrealTargetPlatform InPlatform)
		{
			return InPlatform == Platform;
		}

		protected GDKPackagedBuildSource( UnrealTargetPlatform InPlatform, string InPackageFileExtension, string InDirectorySearchPattern, string InBuildName, string InPackageSuffix = "")
		{
			Platform = InPlatform;
			PackageFileExtension = InPackageFileExtension;
			DirectorySearchPattern = InDirectorySearchPattern;
			BuildName = InBuildName;
			PackageSuffix = InPackageSuffix;
		}

		/// <summary>
		/// Find all builds at the specified path, recursing as specified
		/// </summary>
		/// <param name="InProjectName"></param>
		/// <param name="InPath"></param>
		/// <param name="MaxRecursion"></param>
		/// <returns></returns>
		public virtual List<IBuild> GetBuildsAtPath(string InProjectName, string InPath, int MaxRecursion = 3)
		{
			return GetBuildsAtPath<GDKPackagedBuild>(InProjectName, InPath, MaxRecursion);

		}

		internal List<IBuild> GetBuildsAtPath<T>(string InProjectName, string InPath, int MaxRecursion = 3) where T : GDKPackagedBuild
		{
			List<IBuild> Builds = new List<IBuild>();

			// Check if the platform name is in the path. If so we'll search from here
			bool IsInPlatformFolder = DirectoryUtils.PathContainsComponent(InPath, Platform.ToString(), true);

			IEnumerable<DirectoryInfo> RootFolders = null;

			if (IsInPlatformFolder)
			{
				RootFolders = new DirectoryInfo[] { new DirectoryInfo(InPath) };
			}
			else
			{
				// find all the top level subdirectories that match this platform
				RootFolders = DirectoryUtils.FindMatchingDirectories(InPath, DirectorySearchPattern);
			}

			// Find all matching files
			IEnumerable<FileInfo> PackageFiles = RootFolders.SelectMany(D => DirectoryUtils.FindMatchingFiles(D.FullName, PackageFileRexEx, MaxRecursion));

			// Now try to create something out of their locations.
			foreach (string PackageDirectory in PackageFiles.Select(Package => Package.DirectoryName).Distinct(StringComparer.OrdinalIgnoreCase))
			{
				var FoundBuilds = GDKPackagedBuild.CreateFromPath<T>(Platform, InProjectName, PackageDirectory, PackageFileRexEx);
				Builds.AddRange(FoundBuilds);
			}

			return Builds;
		}
	}
}
