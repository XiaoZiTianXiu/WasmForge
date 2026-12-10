// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Diagnostics.CodeAnalysis;
using System.IO;
using System.Text.Json;
using System.Threading.Tasks;
using EpicGames.Core;
using EpicGames.UHT.Serialization;
using Microsoft.Extensions.Logging;
using OpenTelemetry.Trace;
using UnrealBuildBase;
using UnrealBuildTool.Manifests;

namespace UnrealBuildTool
{
	/// <summary>
	/// Parameters for the WriteMetadata mode
	/// </summary>
	/// <param name="ProjectFile">The project file</param>
	/// <param name="VersionFile">Output location for the version file</param>
	/// <param name="Version">The new version to write. This should only be set on the engine step</param>
	/// <param name="ReceiptFile">Output location for the target file</param>
	/// <param name="Receipt">The new receipt to write. This should only be set on the target step</param>
	/// <param name="FileToManifest">Map of module manifest filenames to their location on disk</param>
	/// <param name="FileToLoadOrderManifest">Map of load order manifest filenames to their locations on disk (generally, at most one load oder manifest is expected)</param>
	/// <param name="MergeModules">If this target uses merged modules. When true module manifests will not be merged with on disk version when buildids match</param>
	/// <param name="FileToClassManifestInputs">Per .uclasses manifest file, the map of module name to the path of that module's UHT-written .classes.json, or null when the module has no reflected types. The files do not exist yet when this is called.</param>
	/// <param name="FileToExecutableClassManifestInputs">Per .uclasses manifest beside a monolithic executable, the same map as FileToClassManifestInputs. Written with an empty build id and never merged with the on disk version: nothing else writes these files</param>
	[Serializable]
	record WriteMetadataTargetInfo(FileReference? ProjectFile, FileReference? VersionFile, BuildVersion? Version, FileReference? ReceiptFile, TargetReceipt? Receipt, Dictionary<FileReference, ModuleManifest> FileToManifest, Dictionary<FileReference, LoadOrderManifest>? FileToLoadOrderManifest, bool MergeModules, Dictionary<FileReference, Dictionary<string, FileReference?>> FileToClassManifestInputs, Dictionary<FileReference, Dictionary<string, FileReference?>> FileToExecutableClassManifestInputs)
	{
		/// <summary>
		/// Map of load order manifest filenames to their locations on disk (generally, at most one load order manifest is expected).
		/// </summary>
		public Dictionary<FileReference, LoadOrderManifest> FileToLoadOrderManifest { get; init; } = FileToLoadOrderManifest ?? [];
	}

	/// <summary>
	/// Writes all metadata files at the end of a build (receipts, version files, etc...). This is implemented as a separate mode to allow it to be done as part of the action graph.
	/// </summary>
	internal sealed class WriteMetadataMode : IToolMode<WriteMetadataMode>
	{
		public static string Name => "WriteMetadata";
		public static ToolModeOptions Options => ToolModeOptions.None;

		/// <summary>
		/// Version number for output files. This is not used directly, but can be appended to command-line invocations of the tool to ensure that actions to generate metadata are updated if the output format changes. 
		/// The action graph is regenerated whenever UBT is rebuilt, so this should always match.
		/// </summary>
		public const int CurrentVersionNumber = 4;

		/// <summary>
		/// Serializer options for serializing <see cref="WriteMetadataTargetInfo"/> instances.
		/// </summary>
		internal static readonly JsonSerializerOptions SerializerOptions = new()
		{
			IncludeFields = true,
		};

		/// <summary>
		/// Execute the command
		/// </summary>
		/// <param name="Arguments">Command line arguments</param>
		/// <returns>Exit code</returns>
		/// <param name="Logger"></param>
		public async Task<int> ExecuteAsync(CommandLineArguments Arguments, ILogger Logger)
		{
			// Acquire a different mutex to the regular UBT instance, since this mode will be called as part of a build. We need the mutex to ensure that building two modular configurations 
			// in parallel don't clash over writing shared *.modules files (eg. DebugGame and Development editors).
			string MutexName = GlobalSingleInstanceMutex.GetUniqueMutexForPath("UnrealBuildTool_WriteMetadata", Unreal.RootDirectory);
			using (await SingleInstanceMutex.AcquireAsync(MutexName))
			{
				return await ExecuteInternal(Arguments, Logger);
			}
		}

		/// <summary>
		/// Execute the command, having obtained the appropriate mutex
		/// </summary>
		/// <param name="Arguments">Command line arguments</param>
		/// <param name="Logger">Logger for output</param>
		/// <returns>Exit code</returns>
		private static async Task<int> ExecuteInternal(CommandLineArguments Arguments, ILogger Logger)
		{
			// Read the target info
			FileReference FilePath = Arguments.GetFileReference("-Input=");
			WriteMetadataTargetInfo TargetInfo;
			using (FileStream FileStream = FileReference.Open(FilePath, FileMode.Open, FileAccess.Read, FileShare.Read))
			{
				WriteMetadataTargetInfo? MaybeTargetInfo = await JsonSerializer.DeserializeAsync<WriteMetadataTargetInfo>(FileStream, SerializerOptions);
				TargetInfo = MaybeTargetInfo ?? throw new BuildLogEventException("Target info file '{FilePath}' was invalid", FilePath);
			}

			bool bNoManifestChanges = Arguments.HasOption("-NoManifestChanges");
			int VersionNumber = Arguments.GetInteger("-Version=");
			Arguments.CheckAllArgumentsUsed();

			// Make sure the version number is correct
			if (VersionNumber != CurrentVersionNumber)
			{
				throw new BuildException("Version number to WriteMetadataMode is incorrect (expected {0}, got {1})", CurrentVersionNumber, VersionNumber);
			}

			// Get the build id to use
			string? BuildId;
			if (TargetInfo.Version != null && !String.IsNullOrEmpty(TargetInfo.Version.BuildId))
			{
				BuildId = TargetInfo.Version.BuildId;
			}
			else if (TargetInfo.Receipt != null && !String.IsNullOrEmpty(TargetInfo.Receipt.Version.BuildId))
			{
				BuildId = TargetInfo.Receipt.Version.BuildId;
			}
			else if (TargetInfo.VersionFile != null && BuildVersion.TryRead(TargetInfo.VersionFile, out BuildVersion? PrevVersion) && CanRecycleBuildId(PrevVersion.BuildId, TargetInfo.FileToManifest, Logger))
			{
				BuildId = PrevVersion.BuildId;
			}
			else
			{
				BuildId = Guid.NewGuid().ToString();
			}

			// Read all the existing manifests and merge them into the new ones if they have the same build id and not merging modules
			if (!TargetInfo.MergeModules)
			{
				foreach (KeyValuePair<FileReference, ModuleManifest> Pair in TargetInfo.FileToManifest)
				{
					if (TryReadManifest(Pair.Key, Logger, out ModuleManifest? SourceManifest) && SourceManifest.BuildId == BuildId)
					{
						MergeManifests(SourceManifest, Pair.Value);
					}
				}
			}

			// Update the build id in all the manifests, and write them out
			foreach (KeyValuePair<FileReference, ModuleManifest> Pair in TargetInfo.FileToManifest)
			{
				FileReference ManifestFile = Pair.Key;
				if (!Unreal.IsFileInstalled(ManifestFile))
				{
					ModuleManifest Manifest = Pair.Value;
					Manifest.BuildId = BuildId ?? String.Empty;

					if (!FileReference.Exists(ManifestFile))
					{
						// If the file doesn't already exist, just write it out
						DirectoryReference.CreateDirectory(ManifestFile.Directory);
						Manifest.Write(ManifestFile);
					}
					else
					{
						// Otherwise write it to a buffer first
						string OutputText;
						using (StringWriter Writer = new StringWriter())
						{
							Manifest.Write(Writer);
							OutputText = Writer.ToString();
						}

						// Check if the manifest has changed. Note that if a manifest is out of date, we should have generated a new build id causing the contents to differ.
						if (bNoManifestChanges)
						{
							string CurrentText = await FileReference.ReadAllTextAsync(ManifestFile);
							if (CurrentText != OutputText)
							{
								Logger.LogError(
									"Build modifies {File}. This is not permitted. Before:\n    {OldFile}\nAfter:\n    {NewFile}",
									ManifestFile,
									CurrentText.Replace("\n", "\n    ", StringComparison.Ordinal),
									OutputText.Replace("\n", "\n    ", StringComparison.Ordinal));
							}
						}

						// Write it to disk
						await FileReference.WriteAllTextAsync(ManifestFile, OutputText);
					}
				}
			}

			await WriteClassManifestsAsync(TargetInfo, BuildId, bNoManifestChanges, Logger);

			// The manifest beside a monolithic executable lists the modules linked into it, precompiled ones aside. Nothing
			// else writes it and there is no sibling .modules to check a build id against, so it is neither merged nor
			// given a build id. It belongs to this one target and changes whenever its module set or types do, so the
			// no-manifest-changes check, which catches targets sharing a .modules file, doesn't apply to it.
			foreach ((FileReference ClassManifestFile, Dictionary<string, FileReference?> ModuleToClassesJson) in TargetInfo.FileToExecutableClassManifestInputs)
			{
				NativeClassManifest ClassManifest = NativeClassManifestJsonSerialization.Aggregate(String.Empty, ModuleToClassesJson, Logger);
				await WriteIfChangedAsync(ClassManifestFile, NativeClassManifestJsonSerialization.ToJsonString(ClassManifest), noManifestChanges: false, Logger);
			}

			// Write load order manifests out.
			foreach (KeyValuePair<FileReference, LoadOrderManifest> Pair in TargetInfo.FileToLoadOrderManifest)
			{
				FileReference ManifestFile = Pair.Key;
				if (!Unreal.IsFileInstalled(ManifestFile))
				{
					LoadOrderManifest Manifest = Pair.Value;

					if (!FileReference.Exists(ManifestFile))
					{
						// If the file doesn't already exist, just write it out
						DirectoryReference.CreateDirectory(ManifestFile.Directory);
						Manifest.Write(ManifestFile);
					}
					else
					{
						// Otherwise write it to a buffer first
						string OutputText;
						using (StringWriter Writer = new StringWriter())
						{
							Manifest.Write(Writer);
							OutputText = Writer.ToString();
						}

						// Check if the manifest has changed. Note that if a manifest is out of date, we should have generated a new build id causing the contents to differ.
						if (bNoManifestChanges)
						{
							string CurrentText = await FileReference.ReadAllTextAsync(ManifestFile);
							if (CurrentText != OutputText)
							{
								Logger.LogError(
									"Build modifies {File}. This is not permitted. Before:\n    {OldFile}\nAfter:\n    {NewFile}",
									ManifestFile,
									CurrentText.Replace("\n", "\n    ", StringComparison.Ordinal),
									OutputText.Replace("\n", "\n    ", StringComparison.Ordinal));
							}
						}

						// Write it to disk
						await FileReference.WriteAllTextAsync(ManifestFile, OutputText);
					}
				}
			}

			// Write out the version file
			if (TargetInfo.Version != null && TargetInfo.VersionFile != null)
			{
				DirectoryReference.CreateDirectory(TargetInfo.VersionFile.Directory);
				TargetInfo.Version.BuildId = BuildId;
				TargetInfo.Version.Write(TargetInfo.VersionFile);
			}

			// Write out the receipt
			if (TargetInfo.Receipt != null && TargetInfo.ReceiptFile != null)
			{
				DirectoryReference.CreateDirectory(TargetInfo.ReceiptFile.Directory);
				TargetInfo.Receipt.Version.BuildId = BuildId;
				TargetInfo.Receipt.Write(TargetInfo.ReceiptFile);
			}

			return 0;
		}

		/// <summary>
		/// Aggregate and write this step's native-class manifests: the per-directory .uclasses
		/// files, siblings of the .modules manifests.
		/// </summary>
		/// <remarks>
		/// Carries the same BuildId, recycling and no-manifest-changes discipline as the module
		/// manifests, and consumers validate the BuildId against the sibling .modules file.
		///
		/// Each file is compared before being written, so a run that changes nothing leaves the
		/// bytes alone and only touches the timestamp.
		/// </remarks>
		static async Task WriteClassManifestsAsync(WriteMetadataTargetInfo targetInfo, string? buildId, bool noManifestChanges, ILogger logger)
		{
			using TelemetrySpan _ = UbtTracer.StartActiveSpan("WriteClassManifests");

			// The manifest stamps a normalized (never null) build id, so the recycle comparison
			// below must use the same normalized value, or a null BuildId would never match a
			// previously written file and would silently drop every unchanged module.
			string classManifestBuildId = buildId ?? String.Empty;

			foreach ((FileReference classManifestFile, Dictionary<string, FileReference?> moduleToClassesJson) in targetInfo.FileToClassManifestInputs)
			{
				NativeClassManifest classManifest = NativeClassManifestJsonSerialization.Aggregate(classManifestBuildId, moduleToClassesJson, logger);
				if (!targetInfo.MergeModules &&
					NativeClassManifestJsonSerialization.TryRead(classManifestFile, out NativeClassManifest? existingClassManifest, logger) &&
					existingClassManifest.BuildId == classManifestBuildId)
				{
					// Recycle only modules this step knows nothing about - those belong to another
					// target sharing the directory. A module this step was asked about but could
					// not read must stay absent, because reinstating its previous list would
					// present stale data as authoritative.
					foreach ((string moduleName, UhtModuleClasses moduleClasses) in existingClassManifest.Modules)
					{
						if (!moduleToClassesJson.ContainsKey(moduleName))
						{
							classManifest.Modules.Add(moduleName, moduleClasses);
						}
					}
				}

				await WriteIfChangedAsync(classManifestFile, NativeClassManifestJsonSerialization.ToJsonString(classManifest), noManifestChanges, logger);
			}
		}

		/// <summary>
		/// Write a manifest only when its text differs from what is already on disk, touching the
		/// timestamp otherwise so the action does not look out of date next build.
		/// </summary>
		static async Task WriteIfChangedAsync(FileReference file, string outputText, bool noManifestChanges, ILogger logger)
		{
			if (FileReference.Exists(file))
			{
				string currentText = await FileReference.ReadAllTextAsync(file);
				if (currentText == outputText)
				{
					FileReference.SetLastWriteTime(file, DateTime.Now);
					return;
				}
				if (noManifestChanges)
				{
					logger.LogError(
						"Build modifies {File}. This is not permitted. Before:\n    {OldFile}\nAfter:\n    {NewFile}",
						file,
						currentText.Replace("\n", "\n    ", StringComparison.Ordinal),
						outputText.Replace("\n", "\n    ", StringComparison.Ordinal));
				}
			}
			DirectoryReference.CreateDirectory(file.Directory);
			await FileReference.WriteAllTextAsync(file, outputText);
		}

		/// <summary>
		/// Checks if this
		/// </summary>
		/// <param name="BuildId"></param>
		/// <param name="FileToManifest"></param>
		/// <param name="Logger"></param>
		/// <returns></returns>
		private static bool CanRecycleBuildId(string? BuildId, Dictionary<FileReference, ModuleManifest> FileToManifest, ILogger Logger)
		{
			foreach (FileReference ManifestFileName in FileToManifest.Keys)
			{
				ModuleManifest? Manifest;
				if (ManifestFileName.IsUnderDirectory(Unreal.EngineDirectory) && TryReadManifest(ManifestFileName, Logger, out Manifest) && Manifest.BuildId == BuildId)
				{
					DateTime ManifestTime = FileReference.GetLastWriteTimeUtc(ManifestFileName);
					foreach (string FileName in Manifest.ModuleNameToFileName.Values)
					{
						FileInfo ModuleInfo = new FileInfo(FileReference.Combine(ManifestFileName.Directory, FileName).FullName);
						if (!ModuleInfo.Exists || ModuleInfo.LastWriteTimeUtc > ManifestTime)
						{
							return false;
						}
					}
				}
			}
			return true;
		}

		/// <summary>
		/// Attempts to read a manifest from the given location
		/// </summary>
		/// <param name="ManifestFileName">Path to the manifest</param>
		/// <param name="Logger"></param>
		/// <param name="Manifest">If successful, receives the manifest that was read</param>
		/// <returns>True if the manifest was read correctly, false otherwise</returns>
		public static bool TryReadManifest(FileReference ManifestFileName, ILogger Logger, [NotNullWhen(true)] out ModuleManifest? Manifest)
		{
			if (FileReference.Exists(ManifestFileName))
			{
				try
				{
					Manifest = ModuleManifest.Read(ManifestFileName);
					return true;
				}
				catch (Exception Ex)
				{
					Logger.LogWarning("Unable to read '{ManifestFileName}'; ignoring.", ManifestFileName);
					Logger.LogInformation("{Ex}", ExceptionUtils.FormatExceptionDetails(Ex));
				}
			}

			Manifest = null;
			return false;
		}

		/// <summary>
		/// Merge a manifest into another manifest
		/// </summary>
		/// <param name="SourceManifest">The source manifest</param>
		/// <param name="TargetManifest">The target manifest to merge into</param>
		static void MergeManifests(ModuleManifest SourceManifest, ModuleManifest TargetManifest)
		{
			foreach (KeyValuePair<string, string> ModulePair in SourceManifest.ModuleNameToFileName)
			{
				if (!TargetManifest.ModuleNameToFileName.ContainsKey(ModulePair.Key))
				{
					TargetManifest.ModuleNameToFileName.Add(ModulePair.Key, ModulePair.Value);
				}
			}
		}
	}
}
