// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using EpicGames.Serialization;
using System;
using System.Collections.Generic;
using System.IO;
using UnrealBuildTool;

namespace AutomationScripts.Oplog
{
#nullable enable
	/// <summary>
	/// One entry from the cook bulk-data map (mirrors <c>FBulkDataMapEntry</c> on the C++ side).
	/// Carried per file so the chunk-assignment output can describe bulk slicing without
	/// re-reading the oplog at consume time.
	/// </summary>
	public record BulkDataMapEntry(Int64 Offset, Int64 DuplicateOffset, Int64 Size, UInt32 Flags, byte CookedIndex);

	/// <summary>
	/// One inline bulk-data segment (a sub-range inside another IO Store chunk).
	/// <see cref="UfsPath"/> is the UFS path of the chunk this segment references, carried so
	/// readers can interpret the segment without resolving <see cref="ChunkId"/> back to the oplog.
	/// </summary>
	public record BulkDataSegments(CbObjectId ChunkId, Int64 Offset, Int64 Size, string? UfsPath);

	/// <summary>
	/// One file assigned to a <see cref="ContainerChunk"/>.
	/// <para>
	/// <see cref="ChunkId"/> is the identifying CbObjectId from the cook oplog. <see cref="PackageName"/>
	/// and <see cref="UfsPath"/> are written for every asset so readers can interpret the entry
	/// directly without resolving <see cref="ChunkId"/> back to the oplog. <see cref="FilePath"/>
	/// (the on-disk source path) is only carried for files that have no <see cref="ChunkId"/>
	/// (loose / uncooked / locres / locmeta files); files with a ChunkId are sourced from their
	/// IO Store chunk, so they need no source FilePath.
	/// </para>
	/// </summary>
	public class ContainerChunkFile
	{
		public CbObjectId ChunkId { get; set; }

		public string? PackageName { get; set; }

		public string? FilePath { get; set; }

		public string? UfsPath { get; set; }

		public Int64 Size { get; set; }

		public bool Compress { get; set; } = true;

		public bool Encrypt { get; set; } = false;

		public bool Rehydrate { get; set; } = false;

		public List<BulkDataMapEntry> BulkDataMap { get; init; } = new List<BulkDataMapEntry>();

		public List<BulkDataSegments> BulkDataSegments { get; init; } = new List<BulkDataSegments>();
	};

	/// <summary>
	/// One pak/iostore container chunk produced by the chunk assigner.
	/// </summary>
	public class ContainerChunk
	{
		public int ContainerChunkId { get; set; }

		public string? Name { get; set; }

		public string? EncryptionKeyGuid { get; set; }

		public string? Path { get; set; }

		public bool IsOnDemand { get; set; }

		public bool IsSigned { get; set; }

		public bool EncryptIndex { get; set; }

		public List<ContainerChunkFile> Files { get; init; } = new List<ContainerChunkFile>();

		public static ContainerChunk FromCbObject(CbObject chunkObj)
		{
			var container = new ContainerChunk
			{
				ContainerChunkId = (int)chunkObj["id"].AsInt64(),
				Name = chunkObj["name"].AsString(),
				EncryptionKeyGuid = chunkObj["encguid"].AsString(),
				Path = ReadOptionalString(chunkObj, "path"),
				IsOnDemand = chunkObj.Find("ondemand").AsBool(false),
				IsSigned = chunkObj.Find("signed").AsBool(false),
				EncryptIndex = chunkObj.Find("encrypt_index").AsBool(false),
			};

			foreach (CbField fileField in chunkObj["files"].AsArray())
			{
				CbObject fileObj = fileField.AsObject();

				CbObjectId chunkId = CbObjectId.Zero;
				CbField idField = fileObj.Find("id");
				if (idField.HasValue())
				{
					chunkId = idField.AsObjectId();
				}

				string? pkg = ReadOptionalString(fileObj, "pkg");
				string? ufs = ReadOptionalString(fileObj, "ufs");
				string? path = ReadOptionalString(fileObj, "path");
				long size = (long)fileObj.Find("size").AsInt64();

				var file = new ContainerChunkFile
				{
					ChunkId = chunkId,
					PackageName = pkg,
					FilePath = path,
					UfsPath = ufs,
					Size = size,
					Compress = !fileObj.Find("uncompressed").AsBool(false),
					Encrypt = fileObj.Find("encrypt").AsBool(false),
					Rehydrate = fileObj.Find("rehydrate").AsBool(false),
				};

				CbField bulkMap = fileObj.Find("bulk_data_map");
				if (bulkMap.HasValue())
				{
					foreach (CbField entry in bulkMap.AsArray())
					{
						CbObject e = entry.AsObject();
						file.BulkDataMap.Add(new BulkDataMapEntry(
							Offset: (long)e["offset"].AsInt64(),
							DuplicateOffset: (long)e["duplicate_offset"].AsInt64(),
							Size: (long)e["size"].AsInt64(),
							Flags: (uint)e["flags"].AsUInt64(),
							CookedIndex: (byte)e["cooked_index"].AsUInt64()
						));
					}
				}

				CbField bulkSegs = fileObj.Find("bulk_data_segments");
				if (bulkSegs.HasValue())
				{
					foreach (CbField entry in bulkSegs.AsArray())
					{
						CbObject e = entry.AsObject();
						CbObjectId segId = e.Find("id").HasValue()
							? e["id"].AsObjectId()
							: CbObjectId.Zero;
						file.BulkDataSegments.Add(new BulkDataSegments(
							ChunkId: segId,
							Offset: (long)e["offset"].AsInt64(),
							Size: (long)e["size"].AsInt64(),
							UfsPath: ReadOptionalString(e, "ufs")
						));
					}
				}

				container.Files.Add(file);
			}
			return container;
		}

		public void WriteToCompactBinary(CbWriter Writer)
		{
			Writer.BeginObject();
			Writer.WriteInteger("id", ContainerChunkId);
			if (!string.IsNullOrEmpty(Name))
			{
				Writer.WriteString("name", Name);
			}
			if (!string.IsNullOrEmpty(EncryptionKeyGuid))
			{
				Writer.WriteString("encguid", EncryptionKeyGuid);
			}
			if (!string.IsNullOrEmpty(Path))
			{
				Writer.WriteString("path", Path);
			}
			if (IsOnDemand)
			{
				Writer.WriteBool("ondemand", true);
			}
			if (IsSigned)
			{
				Writer.WriteBool("signed", true);
			}
			if (EncryptIndex)
			{
				Writer.WriteBool("encrypt_index", true);
			}
			Writer.BeginArray("files", CbFieldType.Object);
			foreach (ContainerChunkFile file in Files)
			{
				WriteFileCb(Writer, file);
			}
			Writer.EndArray();
			Writer.EndObject();
		}

		private static void WriteFileCb(CbWriter w, ContainerChunkFile file)
		{
			w.BeginObject();

			bool hasChunkId = file.ChunkId != CbObjectId.Zero;
			if (hasChunkId)
			{
				w.WriteObjectId("id", file.ChunkId);
			}

			if (!string.IsNullOrEmpty(file.PackageName))
			{
				w.WriteString("pkg", file.PackageName);
			}
			if (!string.IsNullOrEmpty(file.UfsPath))
			{
				w.WriteString("ufs", file.UfsPath);
			}

			// Only files without a chunk id are sourced from an on-disk file; those need the
			// FilePath. Files with a chunk id read their bytes from the IO Store chunk.
			if (!hasChunkId && !string.IsNullOrEmpty(file.FilePath))
			{
				w.WriteString("path", file.FilePath);
			}

			if (file.Size != 0)
			{
				w.WriteInteger("size", file.Size);
			}

			if (!file.Compress)
			{
				w.WriteBool("uncompressed", true);
			}
			if (file.Encrypt)
			{
				w.WriteBool("encrypt", true);
			}
			if (file.Rehydrate)
			{
				w.WriteBool("rehydrate", true);
			}

			if (file.BulkDataMap.Count > 0)
			{
				w.BeginArray("bulk_data_map", CbFieldType.Object);
				foreach (BulkDataMapEntry e in file.BulkDataMap)
				{
					w.BeginObject();
					w.WriteInteger("offset", e.Offset);
					w.WriteInteger("duplicate_offset", e.DuplicateOffset);
					w.WriteInteger("size", e.Size);
					w.WriteInteger("flags", e.Flags);
					w.WriteInteger("cooked_index", e.CookedIndex);
					w.EndObject();
				}
				w.EndArray();
			}

			if (HasNonZeroSegment(file.BulkDataSegments))
			{
				w.BeginArray("bulk_data_segments", CbFieldType.Object);
				foreach (BulkDataSegments seg in file.BulkDataSegments)
				{
					if (seg.Offset == 0 && seg.Size == 0 && seg.ChunkId == CbObjectId.Zero)
					{
						continue;
					}
					w.BeginObject();
					if (seg.ChunkId != CbObjectId.Zero)
					{
						w.WriteObjectId("id", seg.ChunkId);
					}
					w.WriteInteger("offset", seg.Offset);
					w.WriteInteger("size", seg.Size);
					if (!string.IsNullOrEmpty(seg.UfsPath))
					{
						w.WriteString("ufs", seg.UfsPath);
					}
					w.EndObject();
				}
				w.EndArray();
			}

			w.EndObject();
		}

		private static bool HasNonZeroSegment(IReadOnlyList<BulkDataSegments> segments)
		{
			foreach (BulkDataSegments seg in segments)
			{
				if (seg.Offset != 0 || seg.Size != 0 || seg.ChunkId != CbObjectId.Zero)
				{
					return true;
				}
			}
			return false;
		}

		private static string? ReadOptionalString(CbObject obj, string name)
		{
			CbField f = obj.Find(name);
			if (!f.HasValue())
			{
				return null;
			}
			string s = f.AsString();
			return string.IsNullOrEmpty(s) ? null : s;
		}
	};

	/// <summary>
	/// Result of <see cref="ChunkAssigner.AssignChunks"/>. Replaces the DataTable-based output
	/// the assigner pipeline used historically.
	/// </summary>
	public class ChunkAssignments
	{
		public List<ContainerChunk> ContainerChunks { get; init; } = new List<ContainerChunk>();

		/// <summary>
		/// Stamps every <see cref="ContainerChunkFile"/> with its per-file
		/// <see cref="ContainerChunkFile.Compress"/> / <see cref="ContainerChunkFile.Encrypt"/> /
		/// <see cref="ContainerChunkFile.Rehydrate"/> flags using the same global-packaging-setting
		/// rules
		/// </summary>
		public void ApplyPackagingFlags(
			bool compressed,
			bool rehydrateAssets,
			EncryptionAndSigning.CryptoSettings? cryptoSettings,
			HashSet<string>? fileExtensionsToSkipCompression,
			HashSet<string>? fileExtensionsToSkipEncryption)
		{
			foreach (ContainerChunk container in ContainerChunks)
			{
				bool forceFullEncryption = !string.IsNullOrEmpty(container.EncryptionKeyGuid);
				foreach (ContainerChunkFile file in container.Files)
				{
					string pathForExtension = !string.IsNullOrEmpty(file.UfsPath) ? file.UfsPath! : (file.FilePath ?? string.Empty);
					PackagingFileFlags.Compute(
						pathForExtension,
						compressed,
						rehydrateAssets,
						cryptoSettings,
						forceFullEncryption,
						fileExtensionsToSkipCompression,
						fileExtensionsToSkipEncryption,
						out bool compress, out bool encrypt, out bool rehydrate);
					file.Compress = compress;
					file.Encrypt = encrypt;
					file.Rehydrate = rehydrate;
				}
			}
		}
	};

	public static class PackagingFileFlags
	{
		public static void Compute(
			string path,
			bool compressed,
			bool rehydrateAssets,
			EncryptionAndSigning.CryptoSettings? cryptoSettings,
			bool forceFullEncryption,
			HashSet<string>? fileExtensionsToSkipCompression,
			HashSet<string>? fileExtensionsToSkipEncryption,
			out bool compress,
			out bool encrypt,
			out bool rehydrate)
		{
			string extension = Path.GetExtension(path ?? string.Empty);

			// Compression: on unless globally disabled, explicitly skipped by extension, or one of
			// the hardcoded already-compressed/streamed formats.
			bool skipCompression = fileExtensionsToSkipCompression != null && fileExtensionsToSkipCompression.Contains(extension);
			compress = compressed && !skipCompression
				&& !extension.Contains(".mp4")
				&& !extension.Contains("ushaderbytecode")
				&& !extension.Contains("upipelinecache");

			// Rehydrate virtualized package payloads (uasset/umap) when requested.
			rehydrate = rehydrateAssets && (extension.Contains(".uasset") || extension.Contains(".umap"));

			// Encryption: forced when the container/pak carries an encryption key, otherwise driven
			// by the crypto settings flags. Skipped entirely for extensions on the skip list.
			encrypt = false;
			bool skipEncryption = fileExtensionsToSkipEncryption != null && fileExtensionsToSkipEncryption.Contains(extension);
			if (cryptoSettings != null && !skipEncryption)
			{
				bool encryptFile = forceFullEncryption || cryptoSettings.bEnablePakFullAssetEncryption;
				encryptFile = encryptFile || (cryptoSettings.bEnablePakUAssetEncryption && extension.Contains(".uasset"));
				encryptFile = encryptFile || (cryptoSettings.bEnablePakIniEncryption && extension.Contains(".ini"));
				encrypt = encryptFile;
			}
		}
	}
#nullable disable
}
