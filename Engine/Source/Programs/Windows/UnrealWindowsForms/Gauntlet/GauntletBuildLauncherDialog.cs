// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Text;

namespace UnrealWindowsForms
{
	public static class GauntletBuildLauncherDialog
	{
		public static List<string> ShowDialogAndReturnRunParams(string RootPath)
		{
			BuildLauncher Dialog = new BuildLauncher(RootPath);

			if (Dialog.ShowDialog() != System.Windows.Forms.DialogResult.OK)
			{
				return null;
			}

			return Dialog.RunParams;
		}
	}
}
