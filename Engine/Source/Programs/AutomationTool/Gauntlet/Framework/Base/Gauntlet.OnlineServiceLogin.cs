// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace Gauntlet
{
	/// <summary>
	/// TargetDevice extension for platforms that contain an online service.
	/// Enables more robust user sign in verification.
	/// </summary>
	public interface IOnlineServiceLogin
	{
		/// <summary>
		/// Verifies the device has connected to its relevant platform network.
		/// </summary>
		/// <returns>True if the device is logged into a platform network account</returns>
		bool VerifyLogin();
	}
}