// Copyright Epic Games, Inc. All Rights Reserved.

using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace UnrealBuildTool.Tests
{
	[TestClass]
	public class WasmForgeBuildOptionsTests
	{
		[TestMethod]
		public void WasmTargetRulesExposeOptInWasmForgeDefaults()
		{
			WasmTargetRules Rules = new WasmTargetRules();
			Assert.IsTrue(Rules.bLowerMemory64);
			Assert.AreEqual(4096, Rules.MaximumMemoryMB);
			Assert.IsFalse(Rules.bUseWasmExceptions);
			Assert.IsFalse(Rules.bStripLinkDebugInfo);

			Rules.bUseWasmExceptions = true;
			Rules.bStripLinkDebugInfo = true;
			Rules.bLowerMemory64 = false;
			Rules.MaximumMemoryMB = 16384;

			ReadOnlyWasmTargetRules ReadOnly = new ReadOnlyWasmTargetRules(Rules);
			Assert.IsTrue(ReadOnly.bUseWasmExceptions);
			Assert.IsTrue(ReadOnly.bStripLinkDebugInfo);
			Assert.IsFalse(ReadOnly.bLowerMemory64);
			Assert.AreEqual(16384, ReadOnly.MaximumMemoryMB);
		}
	}
}
