// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using BenchmarkDotNet.Running;

namespace EpicGames.Benchmarks;

internal class Program
{
	static void Main(string[] args)
	{
		_ = BenchmarkRunner.Run(typeof(Program).Assembly, args: args);
	}
}
