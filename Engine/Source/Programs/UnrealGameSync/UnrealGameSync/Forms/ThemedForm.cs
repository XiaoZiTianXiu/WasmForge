// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Windows.Forms;

namespace UnrealGameSync
{
	public class ThemedForm : Form
	{
		protected override void OnHandleCreated(EventArgs e)
		{
			base.OnHandleCreated(e);

			ThemeManager?.ApplyThemeRecursively(this);
		}
		
		protected static ApplicationThemeManager? ThemeManager => ProgramApplicationContext.GetThemeManager();
		protected static ApplicationTheme Theme => ProgramApplicationContext.GetTheme();
	}
}
