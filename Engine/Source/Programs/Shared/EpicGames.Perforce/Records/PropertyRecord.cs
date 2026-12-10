// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace EpicGames.Perforce
{
	/// <summary>
	/// Contains information about a Perforce property
	/// </summary>
	public class PropertyRecord
	{
		/// <summary>
		/// The name of the property
		/// </summary>
		[PerforceTag("name")]
		public string Name { get; set; } = String.Empty;

		/// <summary>
		/// The value of the property
		/// </summary>
		[PerforceTag("value")]
		public string Value { get; set; } = String.Empty;
	}
}
