// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using EpicGames.Serialization;

namespace EpicGames.IoStore
{
	file static class CbHelpers
	{
		/// <summary>
		/// Deserialize a Dictionary of string pairs that were stored as a flat array. Each pair is stored one after
		/// each other, first the key and then the value.The array should always container an even number of entries as
		/// we cannot  have solo values.
		/// </summary>
		/// <param name="array">The CbArray to deserialize from</param>
		/// <returns>The dictionary of string pairs if successfully serialized. An empty dictionary if there were errors.</returns>
		public static Dictionary<string, string> DictionaryFromCbArray(CbArray array)
		{
			// Array must contain key/pairs with no odd elements.
			if (array.Count == 0 || array.Count % 2 != 0)
			{
				return [];
			}

			Dictionary<string, string> dictionary = [];
			string? tagKey = null;

			foreach (CbField tag in array)
			{
				if (tagKey == null)
				{
					tagKey = tag.AsString();
				}
				else
				{
					if(!dictionary.TryAdd(tagKey, tag.AsString()))
					{
						return [];
					}

					tagKey = null;
				}
			}

			return dictionary;
		}
	}

	public sealed class BulkDataPayloadMetaData
	{
		public BulkDataPayloadMetaData()
		{
			ChunkId = new IoChunkId();
			Tags = [];
		}

		public BulkDataPayloadMetaData(CbObject metaDataObject)
		{
			ChunkId = new IoChunkId(metaDataObject["chunkid"]);
			Offset = metaDataObject["offset"].AsInt64();
			DuplicateOffset = metaDataObject["duplicateoffset"].AsInt64();
			Size = metaDataObject["size"].AsInt64();
			Flags = (BulkDataFlags)metaDataObject["flags"].AsUInt32();
			OwningClass = metaDataObject["owner"].AsString();

			// Source data is TArray<TPair<FString, FString>> but gets serialized as a flat array
			CbArray tagsArray = metaDataObject["tags"].AsArray();
			Tags = CbHelpers.DictionaryFromCbArray(tagsArray);
		}

		// Basic payload meta data
		public IoChunkId ChunkId { get; }

		public long Offset { get; } = 0;

		public long DuplicateOffset { get; } = 0;

		public long Size { get; } = 0;

		public BulkDataFlags Flags { get; } = BulkDataFlags.None;

		// Additional meta data
		public string OwningClass { get; }  = "";

		public Dictionary<string, string> Tags { get; }
	}
}
