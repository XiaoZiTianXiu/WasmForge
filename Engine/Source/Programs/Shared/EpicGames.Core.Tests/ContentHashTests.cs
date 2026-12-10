// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace EpicGames.Core.Tests
{
	[TestClass]
	public class ContentHashTests
	{
		[TestMethod]
		public void EmptyHashRoundTrips()
		{
			ContentHash hash = ContentHash.Parse(ContentHash.Empty.ToString());

			Assert.AreEqual(ContentHash.Empty, hash);
		}
	}
}
