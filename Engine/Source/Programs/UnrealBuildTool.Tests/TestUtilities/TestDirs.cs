// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.IO;
using EpicGames.Core;
using UnrealBuildBase;

namespace UnrealBuildTool.Tests.TestUtilities
{
	internal class TestDirs
	{
		internal static DirectoryReference Stubs
		{
			get
			{
				DirectoryReference programsDirectory = DirectoryReference.Combine(Unreal.EngineSourceDirectory, "Programs");
				return DirectoryReference.Combine(programsDirectory, "UnrealBuildTool.Tests", "UBT");
			}
		}

		internal const string UBTTestFolderPrefix = "UBT-Test-";
		internal static readonly string UBTTestFolderRoot = Path.GetTempPath();

		internal static SafeTestDirectory Create()
		{
			string tempDirName = $"{UBTTestFolderPrefix}{Guid.NewGuid()}";
			string tempDirPath = Path.Combine(UBTTestFolderRoot, tempDirName);
			return SafeTestDirectory.CreateTestDirectory(tempDirPath);
		}

		internal static SafeTestFile CreateUniqueUproject(string outputFolder)
		{
			string stubContent = File.ReadAllText(Path.Combine(Stubs.FullName, "UprojectStubs", "TestStub.uproject.ubttest"));
			string uniqueName = $"TestStub_{Guid.NewGuid():N}.uproject";
			return new SafeTestFile(stubContent, uniqueName, outputFolder);
		}
	}
}
