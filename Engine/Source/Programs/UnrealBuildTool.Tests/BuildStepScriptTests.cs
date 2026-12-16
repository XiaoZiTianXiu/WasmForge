// Copyright Epic Games, Inc. All Rights Reserved.

using System;
using System.Diagnostics;
using System.IO;
using EpicGames.Core;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UnrealBuildTool.Tests.TestUtilities;

namespace UnrealBuildTool.Tests
{
	[TestClass]
	public class BuildStepScriptTests
	{
		[TestMethod]
		public void WindowsScriptCopiesUnicodePathsAndPreservesFailure()
		{
			if (!OperatingSystem.IsWindows())
			{
				Assert.Inconclusive("Requires Windows cmd.exe.");
			}
			using SafeTestDirectory Temp = TestDirs.Create();
			string UnicodeDir = Path.Combine(Temp.TemporaryDirectory, "引擎 路径");
			Directory.CreateDirectory(UnicodeDir);
			string Source = Path.Combine(UnicodeDir, "着色器.txt");
			string Destination = Path.Combine(UnicodeDir, "复制.txt");
			File.WriteAllText(Source, "wasmforge build step fixture");
			FileReference Script = new FileReference(Path.Combine(Temp.TemporaryDirectory, "step.bat"));
			Utils.WriteBuildStepScript(Script, new[] { $"copy /y \"{Source}\" \"{Destination}\" >nul" }, true);
			Assert.AreEqual(0, RunScript(Script));
			Assert.AreEqual(File.ReadAllText(Source), File.ReadAllText(Destination));
			Utils.WriteBuildStepScript(Script, new[] { "exit /b 37" }, true);
			Assert.AreEqual(37, RunScript(Script));
		}

		static int RunScript(FileReference Script)
		{
			// Start with a legacy code page, as on a Windows host without UTF-8 system locale.
			ProcessStartInfo StartInfo = new ProcessStartInfo("cmd.exe", $"/d /c chcp 437 >nul && call \"{Script.FullName}\"")
			{
				UseShellExecute = false,
				CreateNoWindow = true,
			};
			using Process Child = Process.Start(StartInfo)!;
			Assert.IsTrue(Child.WaitForExit(10000), "Generated script did not exit.");
			return Child.ExitCode;
		}
	}
}
