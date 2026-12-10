// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using EpicGames.Core;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace UnrealBuildTool.Tests;

/// <summary>
/// The folders a toolchain asks the makefile to watch (WatchedFolder): the record made with the makefile, and the check made when
/// the makefile is loaded, which lists a directory again only when its own time is newer than the makefile.
/// </summary>
[TestClass]
public class WatchedFolderTests
{
	static readonly WatchedFolderRules s_rules = new(["Saved", "__pycache__"], ["*~", "#", "#*#", "*.tmp"], skipDotEntries: true, FileAttributes.Hidden | FileAttributes.System);

	DirectoryReference _root = null!;
	DateTime _madeUtc;

	[TestInitialize]
	public void Setup()
	{
		_root = DirectoryReference.Combine(new DirectoryReference(Path.GetTempPath()), "WatchedFolderTests", Guid.NewGuid().ToString("N"));
		DirectoryReference.CreateDirectory(DirectoryReference.Combine(_root, "Sub"));
		DirectoryReference.CreateDirectory(DirectoryReference.Combine(_root, "Saved"));
		File.WriteAllText(FileReference.Combine(_root, "a.txt").FullName, "a");
		File.WriteAllText(FileReference.Combine(_root, "b.txt").FullName, "b");
		File.WriteAllText(FileReference.Combine(_root, ".hidden").FullName, "x");
		File.WriteAllText(FileReference.Combine(_root, "Saved", "save.bin").FullName, "x");
		File.WriteAllText(FileReference.Combine(_root, "Sub", "c.txt").FullName, "c");
		// The makefile is made after the folder was last changed
		// (two seconds back: a directory is stamped from a coarser clock than DateTime.UtcNow, so a change made right after must
		// still be newer)
		_madeUtc = DateTime.UtcNow.AddSeconds(-2);
		foreach (string directory in new[] { _root.FullName, Path.Combine(_root.FullName, "Sub"), Path.Combine(_root.FullName, "Saved") })
		{
			Directory.SetLastWriteTimeUtc(directory, _madeUtc.AddMinutes(-1));
		}
	}

	[TestCleanup]
	public void Cleanup()
	{
		if (DirectoryReference.Exists(_root))
		{
			DirectoryReference.Delete(_root, true);
		}
	}

	WatchedFolder List(out List<FileReference> files)
	{
		files = [];
		WatchedFolder? folder = WatchedFolder.List(_root, s_rules, 100, files);
		Assert.IsNotNull(folder);
		return folder;
	}

	static string? Check(WatchedFolder folder, DateTime madeUtc)
	{
		bool unchanged = folder.IsUnchanged(madeUtc, out string? reason);
		Assert.AreEqual(unchanged, reason == null);
		return reason;
	}

	[TestMethod]
	public void TestList()
	{
		WatchedFolder folder = List(out List<FileReference> files);
		Assert.AreEqual(2, folder.Directories.Count);
		Assert.AreEqual(_root, folder.Directories[0].Directory);
		CollectionAssert.AreEqual(new[] { "Sub/", "a.txt", "b.txt" }, folder.Directories[0].Names);
		CollectionAssert.AreEqual(new[] { "c.txt" }, folder.Directories[1].Names);
		Assert.AreEqual(3, files.Count);

		// Over the cap there is no record
		Assert.IsNull(WatchedFolder.List(_root, s_rules, 2, []));
	}

	[TestMethod]
	public void TestUnchanged()
	{
		WatchedFolder folder = List(out _);
		Assert.IsNull(Check(folder, _madeUtc));

		// Editing a file changes no listing
		File.WriteAllText(FileReference.Combine(_root, "a.txt").FullName, "edited");
		Assert.IsNull(Check(folder, _madeUtc));

		// A directory whose own time is newer is listed again, and the same names keep it valid
		Directory.SetLastWriteTimeUtc(_root.FullName, _madeUtc.AddMinutes(1));
		Assert.IsNull(Check(folder, _madeUtc));
	}

	[TestMethod]
	public void TestAdd()
	{
		WatchedFolder folder = List(out _);
		File.WriteAllText(FileReference.Combine(_root, "Sub", "d.txt").FullName, "d");
		StringAssert.EndsWith(Check(folder, _madeUtc), "Sub: added d.txt", StringComparison.Ordinal);
	}

	[TestMethod]
	public void TestRemove()
	{
		WatchedFolder folder = List(out _);
		FileReference.Delete(FileReference.Combine(_root, "b.txt"));
		StringAssert.EndsWith(Check(folder, _madeUtc), ": removed b.txt", StringComparison.Ordinal);
	}

	[TestMethod]
	public void TestRename()
	{
		WatchedFolder folder = List(out _);
		FileReference.Move(FileReference.Combine(_root, "a.txt"), FileReference.Combine(_root, "z.txt"));
		StringAssert.EndsWith(Check(folder, _madeUtc), ": added z.txt; removed a.txt", StringComparison.Ordinal);
	}

	[TestMethod]
	public void TestNewSubfolder()
	{
		WatchedFolder folder = List(out _);
		DirectoryReference.CreateDirectory(DirectoryReference.Combine(_root, "New"));
		StringAssert.EndsWith(Check(folder, _madeUtc), ": added New/", StringComparison.Ordinal);
	}

	[TestMethod]
	public void TestSkippedEntriesIgnored()
	{
		WatchedFolder folder = List(out _);
		File.WriteAllText(FileReference.Combine(_root, "scratch.tmp").FullName, "x");
		File.WriteAllText(FileReference.Combine(_root, "b.txt~").FullName, "x");
		File.WriteAllText(FileReference.Combine(_root, ".swap").FullName, "x");
		DirectoryReference.CreateDirectory(DirectoryReference.Combine(_root, "__pycache__"));
		File.WriteAllText(FileReference.Combine(_root, "Saved", "more.bin").FullName, "x");
		Assert.IsNull(Check(folder, _madeUtc));
	}

	[TestMethod]
	public void TestFolderDeleted()
	{
		WatchedFolder folder = List(out _);
		DirectoryReference.Delete(DirectoryReference.Combine(_root, "Sub"), true);
		// The root lost its subfolder; the subfolder itself is gone
		Assert.IsNotNull(Check(folder, _madeUtc));
		DirectoryReference.Delete(_root, true);
		StringAssert.EndsWith(Check(folder, _madeUtc), " removed", StringComparison.Ordinal);
	}

	[TestMethod]
	public void TestRoundTrip()
	{
		WatchedFolder folder = List(out _);
		using MemoryStream stream = new();
		using (BinaryArchiveWriter writer = new(stream))
		{
			folder.Write(writer);
		}
		using BinaryArchiveReader reader = new(stream.ToArray());
		WatchedFolder read = new(reader);
		Assert.AreEqual(folder.Root, read.Root);
		Assert.AreEqual(folder.Directories.Count, read.Directories.Count);
		for (int index = 0; index < folder.Directories.Count; index++)
		{
			Assert.AreEqual(folder.Directories[index].Directory, read.Directories[index].Directory);
			CollectionAssert.AreEqual(folder.Directories[index].Names, read.Directories[index].Names);
		}
		CollectionAssert.AreEqual(new List<string>(s_rules.SkippedFolderNames), new List<string>(read.Rules.SkippedFolderNames));
		CollectionAssert.AreEqual(new List<string>(s_rules.SkippedFilePatterns), new List<string>(read.Rules.SkippedFilePatterns));
		Assert.AreEqual(s_rules.SkipDotEntries, read.Rules.SkipDotEntries);
		Assert.AreEqual(s_rules.AttributesToSkip, read.Rules.AttributesToSkip);

		// The record read back checks the same way
		File.WriteAllText(FileReference.Combine(_root, "e.txt").FullName, "e");
		StringAssert.EndsWith(Check(read, _madeUtc), ": added e.txt", StringComparison.Ordinal);
	}

	[TestMethod]
	public void TestLinkedRoot()
	{
		// A watched folder that is itself a folder link: the check reads the target's time, whose entries the listing reads
		DirectoryReference link = new(_root.FullName + "-link");
		DirectoryReference other = new(_root.FullName + "-other");
		static void MakeLink(DirectoryReference link, DirectoryReference target)
		{
			try
			{
				Directory.CreateSymbolicLink(link.FullName, target.FullName);
			}
			catch (Exception ex) when ((ex is IOException or UnauthorizedAccessException) && OperatingSystem.IsWindows())
			{
				// Without the symbolic-link privilege, a directory junction (which needs none) is the same kind of folder link here: a
				// reparse point whose own time is not its target's
				using System.Diagnostics.Process mklink = System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo("cmd.exe", ["/c", "mklink", "/J", link.FullName, target.FullName]) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true })!;
				mklink.WaitForExit();
				Assert.AreEqual(0, mklink.ExitCode, "mklink /J failed");
			}
			Assert.IsTrue(new DirectoryInfo(link.FullName).Attributes.HasFlag(FileAttributes.ReparsePoint));
		}
		MakeLink(link, _root);
		try
		{
			List<FileReference> files = [];
			WatchedFolder? folder = WatchedFolder.List(link, s_rules, 100, files);
			Assert.IsNotNull(folder);
			Assert.IsNotNull(folder.Directories[0].LinkTarget);
			Assert.IsNull(folder.Directories[1].LinkTarget);
			// The makefile is made well after the link: the link's own time is more than the 2 s margin before the makefile time, so
			// only the target's time can show the add (the last pause puts the add's coarse time stamp after the makefile time)
			System.Threading.Thread.Sleep(2500);
			DateTime madeUtc = DateTime.UtcNow;
			Assert.IsTrue(new DirectoryInfo(link.FullName).LastWriteTimeUtc < madeUtc.AddSeconds(-2), "the link's own time must be outside the margin");
			System.Threading.Thread.Sleep(100);
			Assert.IsNull(Check(folder, madeUtc));
			File.WriteAllText(FileReference.Combine(_root, "f.txt").FullName, "f");
			StringAssert.EndsWith(Check(folder, madeUtc), ": added f.txt", StringComparison.Ordinal);
			FileReference.Delete(FileReference.Combine(_root, "f.txt"));
			Directory.SetLastWriteTimeUtc(_root.FullName, madeUtc.AddMinutes(-1));

			// The record read back from a makefile keeps the target
			using MemoryStream stream = new();
			using (BinaryArchiveWriter writer = new(stream))
			{
				folder.Write(writer);
			}
			using BinaryArchiveReader reader = new(stream.ToArray());
			WatchedFolder read = new(reader);
			Assert.AreEqual(folder.Directories[0].LinkTarget, read.Directories[0].LinkTarget);
			Assert.IsNull(Check(read, madeUtc));

			// The link pointed at another tree with exactly the recorded top-level names and older times: only its subfolder differs,
			// and only the recorded target shows it (the link's own new time lists the root again, and its names match)
			DirectoryReference.CreateDirectory(DirectoryReference.Combine(other, "Sub"));
			foreach (string name in new[] { "a.txt", "b.txt", Path.Combine("Sub", "other.txt") })
			{
				File.WriteAllText(Path.Combine(other.FullName, name), "x");
			}
			Directory.SetLastWriteTimeUtc(Path.Combine(other.FullName, "Sub"), madeUtc.AddMinutes(-1));
			Directory.SetLastWriteTimeUtc(other.FullName, madeUtc.AddMinutes(-1));
			Directory.Delete(link.FullName);
			MakeLink(link, other);
			StringAssert.EndsWith(Check(folder, madeUtc), "-link: link points elsewhere", StringComparison.Ordinal);
			StringAssert.EndsWith(Check(read, madeUtc), "-link: link points elsewhere", StringComparison.Ordinal);
		}
		finally
		{
			if (Directory.Exists(link.FullName))
			{
				Directory.Delete(link.FullName);
			}
			if (DirectoryReference.Exists(other))
			{
				DirectoryReference.Delete(other, true);
			}
		}
	}

	[TestMethod]
	public void TestCoarseFolderTime()
	{
		// A file system that keeps folder times in coarse steps can stamp a change made just after the makefile time before it:
		// a directory up to 2 s before the makefile time is listed again
		WatchedFolder folder = List(out _);
		File.WriteAllText(FileReference.Combine(_root, "d.txt").FullName, "d");
		Directory.SetLastWriteTimeUtc(_root.FullName, _madeUtc.AddSeconds(-1));
		StringAssert.EndsWith(Check(folder, _madeUtc), ": added d.txt", StringComparison.Ordinal);
	}

	[TestMethod]
	public void TestHiddenEntryUnhidden()
	{
		if (!OperatingSystem.IsWindows())
		{
			Assert.Inconclusive("The Hidden attribute is not set this way on Linux");
			return;
		}
		// A hidden file is left out; clearing the attribute does not change the folder's time, and the record still sees it
		string hidden = FileReference.Combine(_root, "h.txt").FullName;
		File.WriteAllText(hidden, "h");
		File.SetAttributes(hidden, FileAttributes.Hidden);
		Directory.SetLastWriteTimeUtc(_root.FullName, _madeUtc.AddMinutes(-1));
		WatchedFolder folder = List(out List<FileReference> files);
		Assert.IsFalse(files.Any(x => x.GetFileName() == "h.txt"));
		CollectionAssert.AreEqual(new[] { ("h.txt", FileAttributes.Hidden) }, folder.Directories[0].Dropped);
		Assert.IsNull(Check(folder, _madeUtc));
		// The left-out entries survive the makefile
		using MemoryStream stream = new();
		using (BinaryArchiveWriter writer = new(stream))
		{
			folder.Write(writer);
		}
		using BinaryArchiveReader reader = new(stream.ToArray());
		WatchedFolder read = new(reader);
		CollectionAssert.AreEqual(folder.Directories[0].Dropped, read.Directories[0].Dropped);
		File.SetAttributes(hidden, FileAttributes.Normal);
		StringAssert.EndsWith(Check(read, _madeUtc), ": h.txt is no longer Hidden", StringComparison.Ordinal);
	}

	[TestMethod]
	public void TestHiddenSubfolder()
	{
		if (!OperatingSystem.IsWindows())
		{
			Assert.Inconclusive("The Hidden attribute is not set this way on Linux");
			return;
		}
		// A walked subfolder that becomes hidden drops out of the listing; its parent's time does not change
		string sub = DirectoryReference.Combine(_root, "Sub").FullName;
		WatchedFolder folder = List(out _);
		File.SetAttributes(sub, FileAttributes.Directory | FileAttributes.Hidden);
		StringAssert.EndsWith(Check(folder, _madeUtc), "Sub is now Hidden", StringComparison.Ordinal);

		// A hidden subfolder is left out; unhiding it is seen
		Directory.SetLastWriteTimeUtc(_root.FullName, _madeUtc.AddMinutes(-1));
		WatchedFolder hidden = List(out _);
		CollectionAssert.AreEqual(new[] { ("Sub/", FileAttributes.Hidden) }, hidden.Directories[0].Dropped);
		Assert.IsNull(Check(hidden, _madeUtc));
		File.SetAttributes(sub, FileAttributes.Directory);
		StringAssert.EndsWith(Check(hidden, _madeUtc), ": Sub/ is no longer Hidden", StringComparison.Ordinal);

		// More left-out entries than the cap: not watched
		File.SetAttributes(sub, FileAttributes.Directory | FileAttributes.Hidden);
		File.WriteAllText(FileReference.Combine(_root, "h.txt").FullName, "h");
		File.SetAttributes(FileReference.Combine(_root, "h.txt").FullName, FileAttributes.Hidden);
		Assert.IsNull(WatchedFolder.List(_root, s_rules, 1, []));
		File.SetAttributes(FileReference.Combine(_root, "h.txt").FullName, FileAttributes.Normal);
		File.SetAttributes(sub, FileAttributes.Directory);
	}

	[TestMethod]
	public void TestFileBecomesHidden()
	{
		if (!OperatingSystem.IsWindows())
		{
			Assert.Inconclusive("The Hidden attribute is not set this way on Linux");
			return;
		}
		// A recorded file that becomes hidden is one the rules now leave out; the folder's time does not change. The check reads
		// attributes from FileItem's process-wide cache (filled by the makefile's external-dependency check in UnrealBuildTool), so
		// nothing may read a.txt's FileItem before the attribute is set
		WatchedFolder folder = List(out _);
		File.SetAttributes(FileReference.Combine(_root, "a.txt").FullName, FileAttributes.Hidden);
		StringAssert.EndsWith(Check(folder, _madeUtc), ": a.txt is now Hidden", StringComparison.Ordinal);
	}

	[TestMethod]
	public void TestMatchesPattern()
	{
		Assert.IsTrue(WatchedFolderRules.MatchesPattern("a.TMP", "*.tmp"));
		Assert.IsTrue(WatchedFolderRules.MatchesPattern("#a#", "#*#"));
		Assert.IsTrue(WatchedFolderRules.MatchesPattern("##", "#*#"));
		Assert.IsFalse(WatchedFolderRules.MatchesPattern("#", "#*#"));
		Assert.IsTrue(WatchedFolderRules.MatchesPattern("#", "#"));
		Assert.IsTrue(WatchedFolderRules.MatchesPattern("name~", "*~"));
		Assert.IsFalse(WatchedFolderRules.MatchesPattern("name.txt", "*.tmp"));
		Assert.IsTrue(WatchedFolderRules.MatchesPattern("a.b.c", "a*b*c"));
		Assert.IsFalse(WatchedFolderRules.MatchesPattern("abc", "a*bc*c"));
	}
}
