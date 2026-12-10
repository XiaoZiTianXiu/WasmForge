// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.Horde.Acls
{
	/// <summary>
	/// Claim for an ACL
	/// </summary>
	public interface IAclClaim
	{
		/// <summary>
		/// Type of the claim
		/// </summary>
		string Type { get; }

		/// <summary>
		/// Value for the claim
		/// </summary>
		string Value { get; }
	}
}
