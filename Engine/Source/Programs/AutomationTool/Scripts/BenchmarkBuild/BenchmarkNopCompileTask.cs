// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using AutomationTool;
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using EpicGames.Core;
using UnrealBuildTool;

namespace AutomationTool.Benchmark
{
	class BenchmarkNopCompileTask : BenchmarkBuildTask
	{


		private string _TaskName;
		public override string TaskName
		{
			get
			{
				return _TaskName;
			}
		}

		public BenchmarkNopCompileTask(FileReference InProjectFile, string InTarget, UnrealTargetPlatform InPlatform, XGETaskOptions InXGEOptions)
			: base(InProjectFile, InTarget, InPlatform, InXGEOptions, "", 0)
		{
			_TaskName = string.Format("Nop {0} {1}", InTarget, InPlatform);
		}
	}
}
