// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using HordeServer.PerformanceTrends;

namespace HordeServer.Epic.EpicSandbox.Tests.PerformanceTrends
{
	[TestClass]
	public class KeyStatsPerformanceSummaryHandlerTests
	{
		[TestMethod]
		public void PerformanceSummaryType_ReturnsKeyStats()
		{
			// Arrange
			KeyStatsPerformanceSummaryHandler handler = new KeyStatsPerformanceSummaryHandler();

			// Act
			string summaryType = handler.PerformanceSummaryType;

			// Assert
			Assert.AreEqual("KeyStats", summaryType);
		}
	}
}
