// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using Microsoft.Extensions.Logging;
using System.Collections.Generic;
using UnrealBuildTool;
using EpicGames.IoStore;
using System;
using System.IO;
using System.Linq;

namespace AutomationScripts.Oplog
{
#nullable enable
	/// <summary>
	/// A custom chunk assigner that assigns bulk data into mid/high resolution container file(s).
	/// </summary>
	[ChunkAssigner("BulkDataChunkAssigner")]
	public sealed class BulkDataChunkAssigner : ChunkAssigner
	{
		public override ChunkAssignments AssignChunks(IReadOnlyList<OplogEntry> OplogEntries, UnrealTargetPlatform TargetPlatform, TargetReceipt Receipt)
		{
			PackageGraph graph = PackageGraphBuilder.Build(OplogEntries);
			Log.Logger.LogInformation("BulkDataChunkAssigner: assigning chunks for {Count} packages.", graph.NodeCount);

			Int64 maxMidResSize = 1024 * 1024;
			var baseContainer = new ContainerChunk
			{
				ContainerChunkId = 0,
				Name = "pakchunk0"
			};

			var midResContainer = new ContainerChunk
			{
				ContainerChunkId = 1,
				Name = "pakchunk1"
			};

			var highResContainer = new ContainerChunk
			{
				ContainerChunkId = 2,
				Name = "pakchunk2"
			};

			var UfsPrefix = "../../../";
			foreach (PackageNode node in graph.AllNodes)
			{
				PackageMetadata meta = graph.GetMetadata(node);
				var packageFileInfo = meta.PackageFiles[0];
				var packageId = new IoChunkId(packageFileInfo.ChunkId).AsPackage.PackageId;
				var bulkMetas = meta.BulkDataPayloadMetaData.Where(bd => bd.ChunkId.AsPackage.PackageId == packageId).ToList();

				var packageFile = new ContainerChunkFile
				{
					ChunkId = packageFileInfo.ChunkId,
					PackageName = meta.PackageName,
					UfsPath = UfsPrefix + packageFileInfo.Filename,
					Size = packageFileInfo.Size
				};

				var midResFile = new ContainerChunkFile
				{
					ChunkId = IoChunkId.CreateBulkDataIoChunkId(packageId.Value, false, 1, IoChunkType.BulkData).AsObjectId,
					PackageName = meta.PackageName,
					UfsPath = UfsPrefix + Path.ChangeExtension(packageFileInfo.Filename, ".001.ubulk")
				};

				var highResFile = new ContainerChunkFile
				{
					ChunkId = IoChunkId.CreateBulkDataIoChunkId(packageId.Value, false, 2, IoChunkType.BulkData).AsObjectId,
					PackageName = meta.PackageName,
					UfsPath = UfsPrefix + Path.ChangeExtension(packageFileInfo.Filename, ".002.ubulk")
				};

				Int64 midOffset = 0;
				Int64 highOffset = 0;
				foreach (var bulkMetaData in bulkMetas)
				{
					if (bulkMetaData.Size >= maxMidResSize)
					{
						packageFile.BulkDataMap.Add(new BulkDataMapEntry(
							highOffset,
							-1,
							bulkMetaData.Size,
							(UInt32)BulkDataFlags.PayloadInSeparateFile,
							2));

						highResFile.BulkDataSegments.Add(new BulkDataSegments(
							bulkMetaData.ChunkId.AsObjectId,
							bulkMetaData.Offset,
							bulkMetaData.Size,
							null));

						highOffset += bulkMetaData.Size;
						highResFile.Size += bulkMetaData.Size;
					}
					else
					{
						packageFile.BulkDataMap.Add(new BulkDataMapEntry(
							midOffset,
							-1,
							bulkMetaData.Size,
							(UInt32)BulkDataFlags.PayloadInSeparateFile,
							1));

						midResFile.BulkDataSegments.Add(new BulkDataSegments(
							bulkMetaData.ChunkId.AsObjectId,
							bulkMetaData.Offset,
							bulkMetaData.Size,
							null));

						midOffset += bulkMetaData.Size;
						midResFile.Size += bulkMetaData.Size;
					}
				}

				baseContainer.Files.Add(packageFile);

				if (midResFile.BulkDataSegments.Count > 0)
				{
					midResContainer.Files.Add(midResFile);
				}

				if (highResFile.BulkDataSegments.Count > 0)
				{
					highResContainer.Files.Add(highResFile);
				}
			}

			var assignments = new ChunkAssignments();
			assignments.ContainerChunks.Add(baseContainer);
			assignments.ContainerChunks.Add(midResContainer);
			assignments.ContainerChunks.Add(highResContainer);

			return assignments;
		}
	}
#nullable disable
}
