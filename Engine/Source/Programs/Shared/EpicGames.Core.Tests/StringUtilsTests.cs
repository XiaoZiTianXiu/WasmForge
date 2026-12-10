// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace EpicGames.Core.Tests
{
	[TestClass]
	public class StringUtilsTests
	{
		[TestMethod]
		public void TryParseEmptyHexString()
		{
			bool result = StringUtils.TryParseHexString("", out byte[]? bytes);

			Assert.IsTrue(result);
			Assert.AreEqual(0, bytes!.Length);
		}

		[TestMethod]
		public void TryParseEmptyHexStringFromBytes()
		{
			bool result = StringUtils.TryParseHexString(ReadOnlySpan<byte>.Empty, out byte[]? bytes);

			Assert.IsTrue(result);
			Assert.AreEqual(0, bytes!.Length);
		}
	}
}
