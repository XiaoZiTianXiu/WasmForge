// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.Extensions.Hosting;

namespace Jupiter
{
	// ReSharper disable once ClassNeverInstantiated.Global
	public static class Program
	{
		public static int Main(string[] args)
		{
			return BaseProgram<JupiterStartup>.BaseMain(args);
		}

		public static IHostBuilder CreateHostBuilder(string[] Args)
		{
			return BaseProgram<JupiterStartup>.CreateHostBuilder(Args);
		}
	}
}
