// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Linq;
using Gauntlet;

namespace UE
{
	public class UnversionedCookByTheBook : CookByTheBook
	{
		private const string UnversionedPattern = "IsUnversioned=true";

		public UnversionedCookByTheBook(UnrealTestContext InContext) : base(InContext)
		{
			BaseEditorCommandLine += " -cookcultures=en -unversioned";
		}

		protected override void InitTest()
		{
			base.InitTest();

			Checker.AddValidation("Unversioned cook enabled", IsUnversionedCook);
		}

		private bool IsUnversionedCook()
		{
			return EditorLogParser.GetLogLinesContaining(UnversionedPattern).Any();
		}
	}
}
