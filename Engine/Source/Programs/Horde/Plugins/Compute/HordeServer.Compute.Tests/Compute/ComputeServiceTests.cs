// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;

namespace HordeServer.Tests.Compute
{
	[TestClass]
	public class ComputeServiceTests
	{
		[TestMethod]
		[DataRow("192.168.1.1")]
		[DataRow("::ffff:192.168.1.1")]
		public void TryGetNetworkConfigMatchesCidrBlock(string ip)
		{
			ComputeConfig config = new() { Networks = { new NetworkConfig { Id = "test", CidrBlock = "192.168.0.0/16" } } };
			Assert.IsTrue(config.TryGetNetworkConfig(IPAddress.Parse(ip), out _));
		}
	}
}
