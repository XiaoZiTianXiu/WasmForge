// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.IO;
using EpicGames.Core;
using Xunit;

namespace UnrealToolbox.Tests
{
	public class ConfigPersistenceTests : IDisposable
	{
		readonly DirectoryReference _tempRoot;

		public ConfigPersistenceTests()
		{
			_tempRoot = new DirectoryReference(Path.Combine(Path.GetTempPath(), "UnrealToolbox.Tests", "ConfigPersistence", Guid.NewGuid().ToString("N")));
			DirectoryReference.CreateDirectory(_tempRoot);
		}

		public void Dispose()
		{
			try
			{
				if (DirectoryReference.Exists(_tempRoot))
				{
					Directory.Delete(_tempRoot.FullName, recursive: true);
				}
			}
			catch
			{
				// Another process holding a handle should not fail the test.
			}
		}

		// Local POCO so the test stays valid if real settings types are renamed or removed.
		public class TestSettings
		{
			public bool AutoUpdate { get; set; } = true;
			public string? OutputDir { get; set; }
		}

		[Fact]
		public void JsonConfigUpdateThenLoadInNewInstancePreservesValues()
		{
			// Two JsonConfig instances on the same file simulate close-then-reopen.
			FileReference file = FileReference.Combine(_tempRoot, "test.json");
			TestSettings settings = new TestSettings { AutoUpdate = false, OutputDir = @"C:\Downloads" };

			JsonConfig<TestSettings> writer = new JsonConfig<TestSettings>(file);
			Assert.True(writer.UpdateSettings(settings));

			JsonConfig<TestSettings> reader = new JsonConfig<TestSettings>(file);
			Assert.True(reader.LoadSettings());
			Assert.False(reader.Current.AutoUpdate);
			Assert.Equal(@"C:\Downloads", reader.Current.OutputDir);
		}

		[Fact]
		public void JsonConfigLoadFromMissingFileIsNoOpAndKeepsDefaults()
		{
			FileReference file = FileReference.Combine(_tempRoot, "missing.json");
			JsonConfig<TestSettings> config = new JsonConfig<TestSettings>(file);

			Assert.False(FileReference.Exists(file));
			Assert.False(config.LoadSettings());
			Assert.True(config.Current.AutoUpdate);
		}

		[Fact]
		public void JsonConfigUpdateSameValuesTwiceSecondReturnsFalse()
		{
			// The bool return is the caller's signal to skip change notifications.
			FileReference file = FileReference.Combine(_tempRoot, "test.json");
			JsonConfig<TestSettings> config = new JsonConfig<TestSettings>(file);
			TestSettings settings = new TestSettings { AutoUpdate = false };

			Assert.True(config.UpdateSettings(settings));
			Assert.False(config.UpdateSettings(settings));
		}

		[Fact]
		public void DataDirDoesNotContainLegacyHordeTrayAppPath()
		{
			// Legacy path was %localappdata%\Epic Games\Horde\TrayApp; must not be reintroduced.
			string path = Program.DataDir.FullName;

			Assert.DoesNotContain(@"Horde\TrayApp", path, StringComparison.OrdinalIgnoreCase);
			Assert.DoesNotContain(@"Horde/TrayApp", path, StringComparison.OrdinalIgnoreCase);
		}

		[Fact]
		public void DataDirResolvesUnderEpicGamesUnrealToolbox()
		{
			// Cross-platform: the suffix holds on Linux/macOS too (under $XDG_DATA_HOME /
			// ~/Library/Application Support), so no OS guard is needed.
			string path = Program.DataDir.FullName;

			Assert.EndsWith(
				Path.Combine("Epic Games", "Unreal Toolbox"),
				path,
				StringComparison.OrdinalIgnoreCase);
		}

		[Fact]
		public void LogFileLivesUnderDataDir()
		{
			string logPath = Program.LogFile.FullName;
			string dataPath = Program.DataDir.FullName;

			Assert.StartsWith(dataPath, logPath, StringComparison.OrdinalIgnoreCase);
			Assert.EndsWith("Log.txt", logPath, StringComparison.OrdinalIgnoreCase);
		}
	}
}
