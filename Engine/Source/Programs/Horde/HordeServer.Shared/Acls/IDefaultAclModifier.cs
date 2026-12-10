// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using HordeServer.Utilities;

namespace HordeServer.Acls
{
	/// <summary>
	/// Interface which can be implemented by classes that mutate the default ACL
	/// </summary>
	public interface IDefaultAclModifier
	{
		/// <summary>
		/// Modifies the default ACL
		/// </summary>
		void Apply(DefaultAclBuilder builder);
	}
}
