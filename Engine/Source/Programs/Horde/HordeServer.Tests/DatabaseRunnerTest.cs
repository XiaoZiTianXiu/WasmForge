// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using HordeServer.Server;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace HordeServer.Tests
{
	[TestClass]
	public class DatabaseRunnerTest
	{
		[TestMethod]
		public void RunMongoDbTest()
		{
			using MongoDbRunnerLocal runner = new MongoDbRunnerLocal();
			runner.Start();
			Thread.Sleep(100);
			runner.Stop();
		}

		[TestMethod]
		[Ignore("Very slow to stop on Windows. Likely has to do with the specific Windows-version of redis-server.exe")]
		public async Task RunRedisTestAsync()
		{
			if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows))
			{
				await using RedisProcess runner = new RedisProcess(NullLogger.Instance);
				runner.Start("--save \"\" --appendonly no");
				await Task.Delay(100);
				await runner.StopAsync();
			}
		}
	}
}
