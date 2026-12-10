// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Gauntlet;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using UnrealBuildTool;

namespace Gauntlet.SelfTest
{
	[TestGroup("Devices")]
	class TestTargetDeviceMac : TestTargetDevice
	{
		public override void TickTest()
		{
			string TempDir = Path.Combine(Environment.CurrentDirectory, "GauntletTemp");

			TargetDeviceMac Device = new TargetDeviceMac("LocalMac", Globals.TempDir);

			CheckEssentialFunctions(Device);

			MarkComplete();
		}
	}
}
