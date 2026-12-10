// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Acls;

namespace HordeServer.Artifacts
{
	/// <summary>
	/// ACL actions for artifacts
	/// </summary>
	public static class ArtifactAclAction
	{
		/// <summary>
		/// Permission to read from an artifact
		/// </summary>
		public static AclAction ReadArtifact { get; } = new AclAction("ReadArtifact");

		/// <summary>
		/// Permission to write to an artifact
		/// </summary>
		public static AclAction WriteArtifact { get; } = new AclAction("WriteArtifact");

		/// <summary>
		/// Permission to delete to an artifact
		/// </summary>
		public static AclAction DeleteArtifact { get; } = new AclAction("DeleteArtifact");

		/// <summary>
		/// Ability to create an artifact. Typically just for debugging; agents have this access for a particular session.
		/// </summary>
		public static AclAction UploadArtifact { get; } = new AclAction("UploadArtifact");

		/// <summary>
		/// Ability to download an artifact
		/// </summary>
		public static AclAction DownloadArtifact { get; } = new AclAction("DownloadArtifact");
	}
}
