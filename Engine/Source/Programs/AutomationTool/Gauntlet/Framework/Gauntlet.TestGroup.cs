// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace Gauntlet
{

	/// </summary>
	[AttributeUsage(AttributeTargets.Class)]
	public class TestGroup : System.Attribute
	{
		/// <summary>
		/// Names that can refer to this param
		/// </summary>
		public string GroupName;

		public int Priority;

		public TestGroup(string InGroupName, int InPriority=5)
		{
			this.GroupName = InGroupName;
			this.Priority = InPriority;
		}
	}
}
