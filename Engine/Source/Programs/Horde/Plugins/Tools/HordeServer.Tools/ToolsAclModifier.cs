// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using HordeServer.Acls;
using HordeServer.Tools;
using HordeServer.Utilities;

namespace HordeServer
{
	class ToolsAclModifier : IDefaultAclModifier
	{
		/// <inheritdoc/>
		public void Apply(DefaultAclBuilder acl)
		{
			acl.AddCustomRole(HordeClaims.UploadToolsClaim, new[] { ToolAclAction.UploadTool });
		}
	}
}
