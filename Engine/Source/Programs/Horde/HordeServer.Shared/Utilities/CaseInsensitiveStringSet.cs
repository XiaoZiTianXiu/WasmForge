// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Utilities
{
	/// <summary>
	/// Case insensitive set of strings
	/// </summary>
	public class CaseInsensitiveStringSet : HashSet<string>
	{
		/// <summary>
		/// Constructor
		/// </summary>
		public CaseInsensitiveStringSet()
			: base(StringComparer.OrdinalIgnoreCase)
		{
		}

		/// <summary>
		/// Constructor
		/// </summary>
		public CaseInsensitiveStringSet(IEnumerable<string> items)
			: base(items, StringComparer.OrdinalIgnoreCase)
		{
		}
	}
}
