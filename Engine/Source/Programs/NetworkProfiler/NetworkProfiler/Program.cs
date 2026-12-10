// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.



using System;
using System.Collections.Generic;
using System.Linq;
using System.Windows.Forms;

namespace NetworkProfiler
{
	static class Program
	{
		/// <summary>
		/// The main entry point for the application.
		/// </summary>
		[STAThread]
		static void Main( string[] Args )
		{
			Application.EnableVisualStyles();
			Application.SetCompatibleTextRenderingDefault(false);
			Application.CurrentCulture = System.Globalization.CultureInfo.InvariantCulture;
			Application.Run(new MainWindow(Args));
		}
	}
}
