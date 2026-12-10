// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using EpicGames.Serialization;
using Microsoft.Extensions.Logging;

namespace AutomationScripts.Oplog
{
#nullable enable
	/// <summary>
	/// Reader-side counterpart to <c>ChunkAssignmentJsonWriter.WriteOp</c>. The op key is
	/// <c>"ChunkAssignment"</c>; the attachment payload is a CbObject containing a
	/// <c>chunks</c> array of <c>{ id, name?, encguid?, path?, ondemand?, signed?,
	/// encrypt_index?, files: [ { id?, pkg?, ufs?, path?, size? } ] }</c>.
	/// <c>id</c> on the file is the <see cref="CbObjectId"/> from the cook oplog's packagedata
	/// / bulkdata; <c>pkg</c> (package name) and <c>ufs</c> (UFS path) are written for every
	/// file so the entry is self-describing, while <c>path</c> (on-disk FilePath) is written
	/// only for files that have no CbObjectId. The container-level
	/// <c>path</c>/<c>ondemand</c>/<c>signed</c>/<c>encrypt_index</c> fields are consumed by
	/// the IoStore container generator (see <c>FChunkAssignment::FromOplog</c>).
	/// </summary>
	[OplogEntry("ChunkAssignmentOp")]
	public sealed class ChunkAssignmentOp : OplogEntry
	{
		public ChunkAssignments Assignments { get; private set; } = new ChunkAssignments();

		public override string GetKey() { return "ChunkAssignment"; }

		public override bool ParseData(CbField entryField, string BaseOplogURL)
		{
			CbField attachmentData = entryField["value"];
			CbObject attachment = DownloadAttachment(BaseOplogURL, attachmentData.AsAttachment());
			if (attachment == CbObject.Empty)
			{
				Log.Logger.LogWarning("ChunkAssignmentOp: empty attachment");
				return false;
			}

			foreach (CbField chunkField in attachment["chunks"].AsArray())
			{
				CbObject chunkObj = chunkField.AsObject();
				Assignments.ContainerChunks.Add(ContainerChunk.FromCbObject(chunkObj));
			}

			Log.Logger.LogInformation("ChunkAssignmentOp: parsed {Count} chunk(s) from oplog", Assignments.ContainerChunks.Count);
			return true;
		}
	}
#nullable disable
}
