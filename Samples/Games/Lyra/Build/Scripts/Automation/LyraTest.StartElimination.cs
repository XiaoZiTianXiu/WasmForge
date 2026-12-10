// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGame;
using Gauntlet;

namespace LyraTest
{
	public sealed class StartElimination : EpicGameTestNode<LyraTestConfig>
	{
		public StartElimination(UnrealTestContext InContext) : base (InContext)
		{
		}

		public override LyraTestConfig GetConfiguration()
		{
			LyraTestConfig Config = base.GetConfiguration();
			Config.NoMCP = true;

			UnrealTestRole Client = Config.RequireRole(UnrealTargetRole.Client);
			Client.Controllers.Add("LyraTestControllerStartEliminationTest");
			
			Client.CommandLineParams.Add("ExecCmds", "Automation RunTest Lyra.MenuStartEliminationSpec");

			return Config;
		}
	}
}
