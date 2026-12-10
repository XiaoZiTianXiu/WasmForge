// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using EpicGames.Serialization;
using Microsoft.Extensions.Logging;
using System.IO;
using System.Text.Json;

namespace AutomationScripts.Oplog
{
#nullable enable
	/// <summary>
	/// Writes the <see cref="ChunkAssignments"/> result both as a debug JSON file and as a
	/// Zen oplog op. The JSON path is a straight reflection-based serialization of the
	/// ContainerChunks list (full shape, every property emitted). The oplog op applies the
	/// "different or no IoChunkId" filtering rule so the on-wire payload only carries
	/// PackageName/FilePath when they can't be derived from the cook oplog by IoChunkId.
	/// </summary>
	public sealed class ChunkAssignmentJsonWriter
	{
		/// <summary>
		/// Writes <paramref name="assignments"/> to <c>chunk_assignments.json</c> inside
		/// <paramref name="outputDir"/>. Streams one <see cref="ContainerChunk"/> at a time
		/// straight to the file via <see cref="Utf8JsonWriter"/>
		/// </summary>
		public void Write(ChunkAssignments assignments, string outputDir)
		{
			Directory.CreateDirectory(outputDir);
			string chunkAssignmentJsonPath = Path.Combine(outputDir, "chunk_assignments.json");

			JsonSerializerOptions jsonOptions = new JsonSerializerOptions { WriteIndented = true };
			JsonWriterOptions writerOptions = new JsonWriterOptions { Indented = true };

			using (FileStream stream = File.Create(chunkAssignmentJsonPath))
			using (Utf8JsonWriter writer = new Utf8JsonWriter(stream, writerOptions))
			{
				writer.WriteStartArray();
				foreach (ContainerChunk chunk in assignments.ContainerChunks)
				{
					JsonSerializer.Serialize(writer, chunk, jsonOptions);
					// Flush after each chunk so the writer's internal buffer doesn't grow with
					// the whole document — peak memory stays ~one chunk regardless of total size.
					writer.Flush();
				}
				writer.WriteEndArray();
			}

			Log.Logger.LogInformation("Wrote chunk assignment JSON: {Path}", chunkAssignmentJsonPath);
		}

		/// <summary>
		/// Appends a single CbObject to the Zen oplog keyed <c>"ChunkAssignment"</c>. The op
		/// payload uses the same omission rules as the JSON output.
		/// </summary>
		public void WriteOp(ChunkAssignments assignments, OplogWriter oplogWriter)
		{
			var w = new CbWriter();
			w.BeginObject();
			w.BeginArray("chunks", CbFieldType.Object);
			foreach (ContainerChunk chunk in assignments.ContainerChunks)
			{
				chunk.WriteToCompactBinary(w);
			}
			w.EndArray();
			w.EndObject();

			CbObject payload = w.ToObject();
			oplogWriter.AppendOp("ChunkAssignment", payload);
		}
	}
#nullable disable
}
