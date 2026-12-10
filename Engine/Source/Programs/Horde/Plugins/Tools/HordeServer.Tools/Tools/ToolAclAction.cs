// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Acls;

namespace HordeServer.Tools
{
	/// <summary>
	/// ACL actions which apply to tools
	/// </summary>
	public static class ToolAclAction
	{
		/// <summary>
		/// Ability to download a tool
		/// </summary>
		public static AclAction DownloadTool { get; } = new AclAction("DownloadTool");

		/// <summary>
		/// Ability to upload new tool versions
		/// </summary>
		public static AclAction UploadTool { get; } = new AclAction("UploadTool");
	}
}
