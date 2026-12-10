// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Gauntlet;

namespace UE
{
	/// <summary>
	/// Verifies cook-by-the-book behavior across three passes using the Zen store as a Cooked Output Store (COS).
	/// Pass 1: -skipzenstore — full local cook.
	/// Pass 2: -zenstore — cooks into the Zen COS.
	/// Pass 3: -zenstore -cookincremental — incremental cook against the populated COS.
	/// </summary>
	public class CookByTheBookZenAsCos : CookByTheBookEditors
	{
		public CookByTheBookZenAsCos(UnrealTestContext InContext) : base(InContext)
		{
			CookRuns = [
				new CookRunConfig { IsZenStoreUsed = false, IsIncrementalCook = false },
				new CookRunConfig { IsZenStoreUsed = true, IsIncrementalCook = false },
				new CookRunConfig { IsZenStoreUsed = true, IsIncrementalCook = true }
			];
			BaseEditorCommandLine += " -unversioned -unattended";
		}

		public override UnrealTestConfiguration GetConfiguration()
		{
			UnrealTestConfiguration Config = base.GetConfiguration();
			Config.MaxDuration = 60 * 30;

			return Config;
		}

		public override void TickTest()
		{
			base.TickTest();

			if (CookRunIndex < CookRuns.Length - 1 && Checker.HasValidated(CookingContentIsPlacedCorrectlyKey))
			{
				RestartEditorRole();
			}
		}
	}
}
