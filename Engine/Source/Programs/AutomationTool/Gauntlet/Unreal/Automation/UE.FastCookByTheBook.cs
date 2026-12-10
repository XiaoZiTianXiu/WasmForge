// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Gauntlet;

namespace UE
{
	public class FastCookByTheBook : CookByTheBook
	{
		public FastCookByTheBook(UnrealTestContext InContext) : base(InContext)
		{
			BaseEditorCommandLine += " -fastcook";
		}

		protected override ContentFolder GetExpectedCookedContent()
		{
			ContentFolder CookedContent = base.GetExpectedCookedContent();
			CookedContent.Files.Add("Fastcook.txt");

			return CookedContent;
		}
	}
}
