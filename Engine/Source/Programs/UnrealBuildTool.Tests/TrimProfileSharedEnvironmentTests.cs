// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using EpicGames.Core;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UnrealBuildTool.Tests.TestUtilities;

namespace UnrealBuildTool.Tests
{
	/// <summary>
	/// A monolithic project target in the shared build environment can carry plugin lists (UBT compiles the Projects module for
	/// it), a modular one cannot, a trim profile cannot set LinkType, and a trim profile is a makefile dependency of the target.
	/// </summary>
	[TestClass]
	public class TrimProfileSharedEnvironmentTests
	{
		static TargetRules CreateGameRules(string projectDirectory, out RulesAssembly rulesAssembly)
		{
			using SafeTestDirectory testSourceDirectory = SafeTestDirectory.CreateTestDirectory(Path.Combine(projectDirectory, "Source"));
			using SafeTestFile targetFile = new(File.ReadAllText(Path.Combine(TestDirs.Stubs.FullName, "TargetStubs", "TestStub.Target.ubttest")), "TestStub.Target.cs", testSourceDirectory.TemporaryDirectory);
			using SafeTestFile uprojectFile = TestDirs.CreateUniqueUproject(projectDirectory);
			FileReference uproject = new(uprojectFile.TemporaryFile);
			rulesAssembly = RulesCompiler.CreateTargetRulesAssembly(uproject, "TestStub", false, false, false, null, false, new TestLogger());
			return rulesAssembly.CreateTargetRules("TestStub", UnrealTargetPlatform.Win64, UnrealTargetConfiguration.Development, null, uproject, null, new TestLogger());
		}

		[TestMethod]
		public void MonolithicSharedTargetAcceptsPluginLists()
		{
			using SafeTestDirectory root = TestDirs.Create();
			TargetRules rules = CreateGameRules(root.TemporaryDirectory, out RulesAssembly rulesAssembly);
			rules.BuildEnvironment = TargetBuildEnvironment.Shared; // as on an installed engine
			rules.EnablePlugins.Add("EnhancedInput");
			rules.DisablePlugins.Add("ExamplePlugin");

			UEBuildTarget.ValidateSharedEnvironment(rulesAssembly, "TestStub", null!, rules);
		}

		[TestMethod]
		public void ModularSharedTargetRefusesPluginLists()
		{
			using SafeTestDirectory root = TestDirs.Create();
			TargetRules rules = CreateGameRules(root.TemporaryDirectory, out RulesAssembly rulesAssembly);
			rules.BuildEnvironment = TargetBuildEnvironment.Shared;
			rules.LinkType = TargetLinkType.Modular;
			rules.EnablePlugins.Add("EnhancedInput");

			Assert.ThrowsExactly<BuildException>(() => UEBuildTarget.ValidateSharedEnvironment(rulesAssembly, "TestStub", null!, rules));
		}

		[TestMethod]
		public void TrimProfileRefusesLinkTypeAndIsAMakefileDependency()
		{
			using SafeTestDirectory root = TestDirs.Create();
			TargetRules rules = CreateGameRules(root.TemporaryDirectory, out RulesAssembly _);
			DirectoryReference profileDirectory = DirectoryReference.Combine(new DirectoryReference(root.TemporaryDirectory), "Config", "TrimProfiles");
			DirectoryReference.CreateDirectory(profileDirectory);
			FileReference goodProfile = FileReference.Combine(profileDirectory, "TestGood.json");
			FileReference badProfile = FileReference.Combine(profileDirectory, "TestLinkType.json");
			File.WriteAllText(goodProfile.FullName, "{ \"EnablePlugins\": [ \"EnhancedInput\" ], \"bExcludeEngineTestModules\": true }");
			File.WriteAllText(badProfile.FullName, "{ \"LinkType\": \"Modular\" }");

			rules.ApplyTrimProfile("TestGood");
			CollectionAssert.Contains(rules.ExternalDependencies, goodProfile.FullName);
			CollectionAssert.Contains(rules.EnablePlugins, "EnhancedInput");

			BuildException ex = Assert.ThrowsExactly<BuildException>(() => rules.ApplyTrimProfile("TestLinkType"));
			StringAssert.Contains(ex.Message, "LinkType", System.StringComparison.Ordinal);
			Assert.AreEqual(TargetLinkType.Monolithic, rules.LinkType);
		}
	}
}
