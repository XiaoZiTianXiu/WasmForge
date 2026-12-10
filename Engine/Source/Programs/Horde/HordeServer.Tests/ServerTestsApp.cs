// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Threading.Tasks;

namespace HordeServer.Tests
{
	class ServerTestsApp
	{
		/// <summary>
		/// Entry point
		/// </summary>
		public static Task Main()
		{
			// This custom entry point allows running custom code for debugging/profiling test runs.
			Console.WriteLine("Run tests through the MSTest framework.");
			return Task.CompletedTask;
		}
	}
}
