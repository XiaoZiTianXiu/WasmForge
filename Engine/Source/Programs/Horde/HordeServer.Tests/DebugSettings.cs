// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Tests
{
	/// <summary>
	/// Settings used for debug tests
	///
	/// Put into a separate file to avoid accidental commit of credentials.
	/// </summary>
	public static class DebugSettings
	{
		public static readonly string DbUsername = "username-not-set";
		public static readonly string DbPassword = "password-not-set";
		public static readonly string DbHostname = "";
	}
}