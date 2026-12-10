// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using EpicGames.Core;
using UnrealBuildBase;

namespace UnrealBuildTool
{
	/// <summary>
	/// How a toolchain lists a folder of inputs: which files and subfolders count. Saved with a watched folder, so the makefile
	/// lists the folder the same way when it is loaded
	/// </summary>
	internal sealed class WatchedFolderRules
	{
		/// <summary>
		/// Names of subfolders that are not walked, such as build output (case-insensitive)
		/// </summary>
		public IReadOnlyList<string> SkippedFolderNames { get; }

		/// <summary>
		/// Patterns of file names that are left out: '*' stands for any run of characters (case-insensitive)
		/// </summary>
		public IReadOnlyList<string> SkippedFilePatterns { get; }

		/// <summary>
		/// Whether files and subfolders whose name starts with '.' are left out
		/// </summary>
		public bool SkipDotEntries { get; }

		/// <summary>
		/// Files and subfolders with any of these attributes are left out
		/// </summary>
		public FileAttributes AttributesToSkip { get; }

		/// <summary>
		/// Constructor
		/// </summary>
		/// <param name="skippedFolderNames">Names of subfolders that are not walked</param>
		/// <param name="skippedFilePatterns">Patterns of file names that are left out</param>
		/// <param name="skipDotEntries">Whether names starting with '.' are left out</param>
		/// <param name="attributesToSkip">Entries with any of these attributes are left out</param>
		public WatchedFolderRules(IEnumerable<string> skippedFolderNames, IEnumerable<string> skippedFilePatterns, bool skipDotEntries, FileAttributes attributesToSkip)
		{
			SkippedFolderNames = [.. skippedFolderNames];
			SkippedFilePatterns = [.. skippedFilePatterns];
			SkipDotEntries = skipDotEntries;
			AttributesToSkip = attributesToSkip;
		}

		/// <summary>
		/// Reads the rules from a makefile
		/// </summary>
		/// <param name="reader">The makefile reader</param>
		public WatchedFolderRules(BinaryArchiveReader reader)
		{
			SkippedFolderNames = reader.ReadList(() => reader.ReadString()!)!;
			SkippedFilePatterns = reader.ReadList(() => reader.ReadString()!)!;
			SkipDotEntries = reader.ReadBool();
			AttributesToSkip = (FileAttributes)reader.ReadInt();
		}

		/// <summary>
		/// Writes the rules to a makefile
		/// </summary>
		/// <param name="writer">The makefile writer</param>
		public void Write(BinaryArchiveWriter writer)
		{
			writer.WriteList(SkippedFolderNames, x => writer.WriteString(x));
			writer.WriteList(SkippedFilePatterns, x => writer.WriteString(x));
			writer.WriteBool(SkipDotEntries);
			writer.WriteInt((int)AttributesToSkip);
		}

		/// <summary>
		/// Whether a file is left out
		/// </summary>
		/// <param name="name">The file's name</param>
		/// <returns>True when the file does not count</returns>
		public bool IsSkippedFile(string name) => (SkipDotEntries && name.StartsWith('.')) || SkippedFilePatterns.Any(x => MatchesPattern(name, x));

		/// <summary>
		/// Whether a subfolder is left out, and not walked. Folder links are never walked
		/// </summary>
		/// <param name="folder">The subfolder</param>
		/// <returns>True when the subfolder does not count</returns>
		public bool IsSkippedFolder(DirectoryInfo folder) => (SkipDotEntries && folder.Name.StartsWith('.'))
			|| SkippedFolderNames.Contains(folder.Name, StringComparer.OrdinalIgnoreCase) || folder.Attributes.HasFlag(FileAttributes.ReparsePoint);

		/// <summary>
		/// The options a directory of the folder is listed with: every entry, so the ones AttributesToSkip leaves out can be
		/// recorded; an unreadable directory throws
		/// </summary>
		static EnumerationOptions Enumeration => new() { IgnoreInaccessible = false, AttributesToSkip = 0, RecurseSubdirectories = false };

		/// <summary>
		/// Lists one directory of a watched folder
		/// </summary>
		/// <param name="directory">The directory</param>
		/// <param name="files">Receives the files that count</param>
		/// <param name="subfolders">Receives the subfolders that are walked</param>
		/// <param name="dropped">Receives the entries left out only for their attributes (AttributesToSkip), with those of their
		/// attributes; a subfolder's name ends with '/'</param>
		/// <returns>The names that count, sorted ordinally; a subfolder's name ends with '/'</returns>
		internal string[] ListDirectory(DirectoryInfo directory, List<FileInfo> files, List<DirectoryInfo> subfolders, List<(string Name, FileAttributes Attributes)> dropped)
		{
			List<string> names = [];
			foreach (FileInfo file in directory.EnumerateFiles("*", Enumeration))
			{
				if (IsSkippedFile(file.Name))
				{
					continue;
				}
				if ((file.Attributes & AttributesToSkip) != 0)
				{
					dropped.Add((file.Name, file.Attributes & AttributesToSkip));
					continue;
				}
				files.Add(file);
				names.Add(file.Name);
			}
			foreach (DirectoryInfo subfolder in directory.EnumerateDirectories("*", Enumeration))
			{
				if (IsSkippedFolder(subfolder))
				{
					continue;
				}
				if ((subfolder.Attributes & AttributesToSkip) != 0)
				{
					dropped.Add((subfolder.Name + "/", subfolder.Attributes & AttributesToSkip));
					continue;
				}
				subfolders.Add(subfolder);
				names.Add(subfolder.Name + "/");
			}
			names.Sort(StringComparer.Ordinal);
			dropped.Sort((x, y) => String.CompareOrdinal(x.Name, y.Name));
			return [.. names];
		}

		/// <summary>
		/// Whether a name matches a pattern in which '*' stands for any run of characters (case-insensitive)
		/// </summary>
		/// <param name="name">The name</param>
		/// <param name="pattern">The pattern</param>
		/// <returns>True when the name matches</returns>
		internal static bool MatchesPattern(string name, string pattern)
		{
			string[] parts = pattern.Split('*');
			if (parts.Length == 1)
			{
				return name.Equals(pattern, StringComparison.OrdinalIgnoreCase);
			}
			if (!name.StartsWith(parts[0], StringComparison.OrdinalIgnoreCase))
			{
				return false;
			}
			int position = parts[0].Length;
			for (int index = 1; index < parts.Length - 1; index++)
			{
				int found = name.IndexOf(parts[index], position, StringComparison.OrdinalIgnoreCase);
				if (found < 0)
				{
					return false;
				}
				position = found + parts[index].Length;
			}
			return name.Length - position >= parts[^1].Length && name.EndsWith(parts[^1], StringComparison.OrdinalIgnoreCase);
		}
	}

	/// <summary>
	/// A folder of inputs a toolchain registers with the makefile (IActionGraphBuilder.AddWatchedFolder), such as a link's package
	/// folder: the makefile keeps each walked directory's sorted entry names, and is made again when a file or subfolder is added
	/// to, removed from or renamed in one of them. Editing a file does not change the record; a toolchain makes its files
	/// prerequisites or external dependencies for that. The check rests on directory times, as the module source folder check
	/// does: a tool that sets folder times back to older ones (robocopy /DCOPY:T, unzip tools that keep them) can hide an added file until the
	/// makefile is made again. Also not seen: a folder link above the watched folder that is pointed elsewhere; another tree
	/// renamed into the same path (a rename keeps folder times, as the module source folder check also assumes); and folders
	/// behind other reparse points, such as cloud-file placeholders (OneDrive Files On-Demand) and ProjFS, which are watched
	/// by their own time only, so a change that does not update it needs the makefile made again or a clean build, as before
	/// </summary>
	internal sealed class WatchedFolder
	{
		/// <summary>
		/// The folder
		/// </summary>
		public DirectoryReference Root { get; }

		/// <summary>
		/// How the folder is listed
		/// </summary>
		public WatchedFolderRules Rules { get; }

		/// <summary>
		/// Each walked directory, the root first, with the names that count in it, sorted ordinally (a subfolder's ends with '/'),
		/// for a folder link the full path of its final target when it was listed (null for a plain directory), and the entries
		/// left out only for their attributes, with those attributes
		/// </summary>
		public IReadOnlyList<(DirectoryReference Directory, string[] Names, string? LinkTarget, (string Name, FileAttributes Attributes)[] Dropped)> Directories { get; }

		/// <summary>
		/// How far before the makefile's time a directory's own time may be and still be listed again: file systems with coarse
		/// times (HFS+ and ext3 keep 1 s, FAT32 2 s; some network shares round too) can stamp a change made just after the makefile
		/// time up to that much before it
		/// </summary>
		static readonly TimeSpan s_folderTimeMargin = TimeSpan.FromSeconds(2);

		WatchedFolder(DirectoryReference root, WatchedFolderRules rules, List<(DirectoryReference, string[], string?, (string, FileAttributes)[])> directories)
		{
			Root = root;
			Rules = rules;
			Directories = directories;
		}

		/// <summary>
		/// Reads a watched folder from a makefile
		/// </summary>
		/// <param name="reader">The makefile reader</param>
		public WatchedFolder(BinaryArchiveReader reader)
		{
			Root = reader.ReadDirectoryReferenceNotNull();
			Rules = new WatchedFolderRules(reader);
			Directories = reader.ReadList(() => (reader.ReadDirectoryReferenceNotNull(), reader.ReadArray(() => reader.ReadString()!)!, reader.ReadString(), reader.ReadArray(() => (reader.ReadString()!, (FileAttributes)reader.ReadInt()))!))!;
		}

		/// <summary>
		/// Writes the watched folder to a makefile
		/// </summary>
		/// <param name="writer">The makefile writer</param>
		public void Write(BinaryArchiveWriter writer)
		{
			writer.WriteDirectoryReference(Root);
			Rules.Write(writer);
			writer.WriteList(Directories, x =>
			{
				writer.WriteDirectoryReference(x.Directory);
				writer.WriteArray(x.Names, y => writer.WriteString(y));
				writer.WriteString(x.LinkTarget);
				writer.WriteArray(x.Dropped, y =>
				{
					writer.WriteString(y.Name);
					writer.WriteInt((int)y.Attributes);
				});
			});
		}

		/// <summary>
		/// Lists a folder and every subfolder its rules walk
		/// </summary>
		/// <param name="root">The folder</param>
		/// <param name="rules">How the folder is listed</param>
		/// <param name="maxFiles">The most files the folder may hold</param>
		/// <param name="files">Receives the files that count, in no set order</param>
		/// <returns>The record, or null when the folder holds more than maxFiles files, or more than maxFiles entries left out for their
		/// attributes (files then holds the ones listed so far)</returns>
		/// <exception cref="IOException">A directory cannot be listed</exception>
		/// <exception cref="UnauthorizedAccessException">A directory cannot be read</exception>
		public static WatchedFolder? List(DirectoryReference root, WatchedFolderRules rules, int maxFiles, List<FileReference> files)
		{
			List<(DirectoryReference, string[], string?, (string, FileAttributes)[])> directories = [];
			List<FileInfo> listedFiles = [];
			List<(string Name, FileAttributes Attributes)> dropped = [];
			int droppedCount = 0;
			List<DirectoryInfo> subfolders = [];
			Stack<DirectoryInfo> pending = new([root.ToDirectoryInfo()]);
			while (pending.Count > 0)
			{
				DirectoryInfo directory = pending.Pop();
				listedFiles.Clear();
				subfolders.Clear();
				dropped.Clear();
				string[] names = rules.ListDirectory(directory, listedFiles, subfolders, dropped);
				directories.Add((new DirectoryReference(directory), names, GetLinkTarget(directory), [.. dropped]));
				droppedCount += dropped.Count;
				files.AddRange(listedFiles.Select(x => new FileReference(x)));
				foreach (DirectoryInfo subfolder in subfolders)
				{
					pending.Push(subfolder);
				}
				if (files.Count > maxFiles || droppedCount > maxFiles)
				{
					return null;
				}
			}
			return new WatchedFolder(root, rules, directories);
		}

		/// <summary>
		/// Whether every recorded directory still holds the names it held. A directory that is gone counts as removed, and a folder link
		/// whose final target is not the recorded one (or a directory that became a link or stopped being one) as changed. An entry
		/// left out for its attributes that lost them or is gone, and a recorded file that gained them, count as changed (one
		/// attribute read each; a recorded file's comes from UnrealBuildTool's cached file information, which the makefile's external
		/// dependency check has already read). Otherwise a directory is listed again unless its own last-write time (read from the
		/// directory, not from its parent's listing; for a folder link, the later of the link's own time and its final target's,
		/// whose entries the listing reads) is more than s_folderTimeMargin before the given time
		/// </summary>
		/// <param name="sinceUtc">The time the record was made at or before (the makefile's creation time)</param>
		/// <param name="reason">When it returns false, which directory changed and how</param>
		/// <returns>True when nothing was added, removed or renamed</returns>
		public bool IsUnchanged(DateTime sinceUtc, out string? reason)
		{
			foreach ((DirectoryReference directory, string[] names, string? linkTarget, (string Name, FileAttributes Attributes)[] dropped) in Directories)
			{
				DirectoryInfo info = directory.ToDirectoryInfo();
				DateTime lastWriteTimeUtc;
				try
				{
					FileSystemInfo timeSource = info.Exists && info.Attributes.HasFlag(FileAttributes.ReparsePoint) ? info.ResolveLinkTarget(returnFinalTarget: true) ?? info : info;
					if (!info.Exists || !timeSource.Exists)
					{
						reason = $"{Describe(directory)} removed";
						return false;
					}
					// A link pointed at another tree (or a directory that became a link, or stopped being one) can hold other names in its
					// subfolders, whose own times may be older than the makefile
					if (!String.Equals(GetLinkTarget(info), linkTarget, OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal))
					{
						reason = $"{Describe(directory)}: link points elsewhere";
						return false;
					}
					// An entry left out for its attributes that lost them, or is gone; a folder's time does not change with an attribute
					foreach ((string droppedName, FileAttributes droppedAttributes) in dropped)
					{
						string droppedPath = Path.Combine(directory.FullName, droppedName.TrimEnd('/'));
						FileAttributes attributes;
						try
						{
							attributes = File.GetAttributes(droppedPath);
						}
						catch (Exception ex) when (ex is FileNotFoundException or DirectoryNotFoundException)
						{
							reason = $"{Describe(directory)}: removed {droppedName}";
							return false;
						}
						catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
						{
							// An entry already left out whose attributes cannot be read stays left out (failing here would make the
							// makefile again on every run)
							continue;
						}
						if ((attributes & Rules.AttributesToSkip) != droppedAttributes)
						{
							reason = (attributes & Rules.AttributesToSkip) == 0 ? $"{Describe(directory)}: {droppedName} is no longer {droppedAttributes}" : $"{Describe(directory)}: {droppedName} attributes changed from {droppedAttributes} to {attributes & Rules.AttributesToSkip}";
							return false;
						}
					}
					// A walked subfolder that gained an attribute the rules leave out (its parent's time does not change); the root is
					// not filtered by the rules
					if (directory != Root && (info.Attributes & Rules.AttributesToSkip) != 0)
					{
						reason = $"{Describe(directory)} is now {info.Attributes & Rules.AttributesToSkip}";
						return false;
					}
					// A recorded file that gained an attribute the rules leave out
					foreach (string name in names.Where(x => !x.EndsWith('/')))
					{
						FileItem item = FileItem.GetItemByFileReference(FileReference.Combine(directory, name));
						if (item.Exists && (item.Attributes & Rules.AttributesToSkip) != 0)
						{
							reason = $"{Describe(directory)}: {name} is now {item.Attributes & Rules.AttributesToSkip}";
							return false;
						}
					}
					// The later of the link's own time (a link made again, such as one pointed elsewhere) and its target's
					lastWriteTimeUtc = timeSource == info ? info.LastWriteTimeUtc : new[] { info.LastWriteTimeUtc, timeSource.LastWriteTimeUtc }.Max();
				}
				catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
				{
					reason = $"{Describe(directory)} cannot be read ({ex.Message})";
					return false;
				}
				if (lastWriteTimeUtc < sinceUtc - s_folderTimeMargin)
				{
					continue;
				}
				string[] current;
				try
				{
					current = Rules.ListDirectory(info, [], [], []);
				}
				catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
				{
					reason = $"{Describe(directory)} cannot be listed ({ex.Message})";
					return false;
				}
				if (!current.SequenceEqual(names, StringComparer.Ordinal))
				{
					List<string> added = [.. current.Except(names, StringComparer.Ordinal)];
					List<string> removed = [.. names.Except(current, StringComparer.Ordinal)];
					List<string> changes = [];
					if (added.Count > 0)
					{
						changes.Add($"added {DescribeNames(added)}");
					}
					if (removed.Count > 0)
					{
						changes.Add($"removed {DescribeNames(removed)}");
					}
					reason = $"{Describe(directory)}: {String.Join("; ", changes)}";
					return false;
				}
			}
			reason = null;
			return true;
		}

		/// <summary>
		/// A directory as a reason names it: relative to the root folder of the engine and projects when it is under it
		/// </summary>
		static string Describe(DirectoryReference directory) => directory.IsUnderDirectory(Unreal.RootDirectory) ? directory.MakeRelativeTo(Unreal.RootDirectory).Replace(Path.DirectorySeparatorChar, '/') : directory.FullName;

		/// <summary>
		/// The full path of a folder link's final target, or null for a directory that is not a link
		/// </summary>
		/// <exception cref="IOException">The link cannot be resolved</exception>
		/// <exception cref="UnauthorizedAccessException">The link or its target cannot be opened</exception>
		static string? GetLinkTarget(DirectoryInfo directory) => directory.Attributes.HasFlag(FileAttributes.ReparsePoint) && directory.ResolveLinkTarget(returnFinalTarget: true) is FileSystemInfo target ? Path.TrimEndingDirectorySeparator(target.FullName) : null;

		/// <summary>
		/// Up to three names, then how many more
		/// </summary>
		static string DescribeNames(List<string> names) => names.Count <= 3 ? String.Join(", ", names) : $"{String.Join(", ", names.Take(3))} and {names.Count - 3} more";
	}
}
