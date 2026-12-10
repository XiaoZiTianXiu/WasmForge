// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Xunit;

namespace UnrealGameSync.Tests
{
	/// <summary>
	/// Sanity test proving that the UnrealGameSyncShared.Tests pipeline is wired correctly.
	/// UGS Shared has no UI surface, so no Avalonia headless setup is required here.
	/// </summary>
	public class SmokeTests
	{
		[Fact]
		public void PipelineRunsXUnitTests()
		{
			Assert.True(true);
		}
	}
}
