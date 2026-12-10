// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Security.Cryptography;
using System.Text;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Providers;

namespace UBACloud.Tests.Providers
{
	[TestClass]
	public class FirewallRuleTests
	{
		[TestMethod]
		public void Rule_description_round_trips_and_expiry_parses()
		{
			DateTimeOffset until = new DateTimeOffset(2026, 11, 5, 12, 30, 0, TimeSpan.Zero);

			string description = FirewallRule.Describe(until);

			Assert.AreEqual($"ubacloud until={until.ToUnixTimeSeconds()}", description);
			Assert.IsTrue(FirewallRule.TryParseExpiry(description, out DateTimeOffset parsed));
			Assert.AreEqual(until, parsed);
		}

		[TestMethod]
		[DataRow(null)]
		[DataRow("")]
		[DataRow("until=1700000000")]
		[DataRow("ubacloud until=")]
		[DataRow("ubacloud until=17000000x0")]
		[DataRow("ubacloud until=-1700000000")]
		[DataRow("ubacloud until= 1700000000")]
		[DataRow("ubacloud until=1700000000 keep")]
		[DataRow("UBACLOUD until=1700000000")]
		[DataRow("ubacloud until=253402300800")]
		[DataRow("ubacloud until=99999999999999999999")]
		[DataRow("baseline studio tcp/7000-7001")]
		public void Other_descriptions_are_not_broker_rules(string? description)
		{
			Assert.IsFalse(FirewallRule.TryParseExpiry(description, out _));
		}

		[TestMethod]
		public void Rule_name_is_install_prefix_and_short_address_hash()
		{
			string name = FirewallRule.Name("t17", "198.51.100.7/32");

			Assert.AreEqual("ubacloud-t17-" + Convert.ToHexStringLower(SHA1.HashData(Encoding.UTF8.GetBytes("198.51.100.7/32")))[..10], name);
			Assert.IsTrue(FirewallRule.IsOwnedName("t17", name));
		}

		[TestMethod]
		[DataRow(null)]
		[DataRow("ubacloud-t17-studio-ingress")]
		[DataRow("ubacloud-t17-x-0123456789")]
		[DataRow("ubacloud-t170-0123456789")]
		[DataRow("ubacloud-t17-0123456789a")]
		[DataRow("ubacloud-t17-ABCDEFABCD")]
		[DataRow("default-allow-ssh")]
		[DataRow("ubacloud-t17-ingress-studio")]
		[DataRow("ubacloud-t17-ingress-proxy")]
		[DataRow("ubacloud-t17-egress-deny-all")]
		[DataRow("baseline-ingress-studio")]
		public void Only_rule_names_of_the_install_are_owned(string? name)
		{
			Assert.IsFalse(FirewallRule.IsOwnedName("t17", name));
		}
	}
}
