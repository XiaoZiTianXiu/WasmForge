// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Providers;

namespace UBACloud.Tests.Providers
{
	[TestClass]
	public class StockoutCodesTests
	{
		static readonly string[] s_defaults = { "DEFAULT_A", "DEFAULT_B" };

		[TestMethod]
		public void Defaults_apply_only_when_no_code_is_configured()
		{
			List<string> configured = new List<string> { "CUSTOM" };

			Assert.AreSame(s_defaults, StockoutCodes.OrDefaults(new List<string>(), s_defaults));
			Assert.AreSame(configured, StockoutCodes.OrDefaults(configured, s_defaults), "configured codes replace the defaults");
		}
	}
}
