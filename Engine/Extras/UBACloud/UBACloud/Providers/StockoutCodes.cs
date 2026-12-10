// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UBACloud.Providers
{
	/// <summary>
	/// Spot stock-out codes in force for a cloud.
	/// </summary>
	public static class StockoutCodes
	{
		/// <summary>
		/// The configured codes, or the cloud's defaults when none are configured. Option lists start empty because the
		/// configuration binder appends to a pre-filled list instead of replacing it.
		/// </summary>
		public static IReadOnlyList<string> OrDefaults(IReadOnlyList<string> configured, IReadOnlyList<string> defaults)
			=> configured.Count > 0 ? configured : defaults;
	}
}
