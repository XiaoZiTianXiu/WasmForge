// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Notifications
{
	/// <summary>
	/// A direct message link request
	/// </summary>
	public class GetDirectMessageLinkRequest
	{
		/// <summary>
		/// the user ids
		/// </summary>
		public List<string> UserIds { get; set; } = new List<string>();
	}

	/// <summary>
	/// The Direct Message link response
	/// </summary>
	public class GetDirectMessageLinkResponse
	{
		/// <summary>
		/// The result deep link
		/// </summary>
		public string? Url { get; set; }
	}

	/// <summary>
	/// The Channel link response
	/// </summary>
	public class GetChannelLinkResponse
	{
		/// <summary>
		/// The result deep link
		/// </summary>
		public string? Url { get; set; }
	}
}