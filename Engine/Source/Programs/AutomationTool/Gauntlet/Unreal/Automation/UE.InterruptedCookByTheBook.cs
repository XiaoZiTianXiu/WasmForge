// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Gauntlet;

namespace UE
{
	public class InterruptedCookByTheBook : CookByTheBookEditors
	{
		public InterruptedCookByTheBook(UnrealTestContext InContext) : base(InContext)
		{
			CookRuns = [
				new CookRunConfig { IsZenStoreUsed = false, IsIncrementalCook = false },
				new CookRunConfig { IsZenStoreUsed = false, IsIncrementalCook = false }
			];
		}

		public override void TickTest()
		{
			base.TickTest();

			if (CookRunIndex == 0 && Checker.HasValidated(CookingInProgressKey))
			{
				RestartEditorRole();
			}
		}
	}
}
