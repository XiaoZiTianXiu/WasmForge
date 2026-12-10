// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using System.Threading;
using System.Threading.Tasks;
using EpicGames.Core;
using Jupiter.DataStore;
using Jupiter.Implementation;
using Jupiter.Implementation.Blob;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace Jupiter.Tests.Unit
{
	[TestClass]
	public class CbObjectStreamTests
	{
		[TestMethod]
		public async Task ReadCBObjectStreamAsync()
		{
			string fileName = "CompactBinaryStreams/0000000009d835662da72197fe4de182.bulk";
			FileInfo fi = new FileInfo(fileName);
			await using FileStream fs = fi.OpenRead();
			await using DataStoreObjectStreamReader streamReader = new DataStoreObjectStreamReader(fs, 65536, new KeyspaceId("test"), TableType.Ref, "00", DataStoreSegmentId.Parse("0000000009d835662da72197fe4de182"));

			int countOfObjectsFound = 0;
			await foreach ((DataStorePartitionKey key, byte[] b) in streamReader.GetObjectBuffersAsync(CancellationToken.None))
			{
				Assert.AreNotEqual(IoHash.Zero, new IoHash(key.Bytes));
				Assert.AreNotEqual(0, b.Length);

				countOfObjectsFound++;
			}

			Assert.AreEqual(7958, countOfObjectsFound);
		}

		[TestMethod]
		public async Task ReadCBObjectStream2Async()
		{
			string fileName = "CompactBinaryStreams/0000000009d835e72da725effe4de182.bulk";
			FileInfo fi = new FileInfo(fileName);
			await using FileStream fs = fi.OpenRead();
			await using DataStoreObjectStreamReader streamReader = new DataStoreObjectStreamReader(fs, 65536, new KeyspaceId("test"), TableType.Ref, "00", DataStoreSegmentId.Parse("0000000009d835e72da725effe4de182"));

			int countOfObjectsFound = 0;
			await foreach ((DataStorePartitionKey key, byte[] b) in streamReader.GetObjectBuffersAsync(CancellationToken.None))
			{
				Assert.AreNotEqual(IoHash.Zero, new IoHash(key.Bytes));
				Assert.AreNotEqual(0, b.Length);

				countOfObjectsFound++;
			}

			Assert.AreEqual(48246, countOfObjectsFound);
		}

		[TestMethod]
		public async Task ReadCBObjectStream3Async()
		{
			string fileName = "CompactBinaryStreams/000000000a30937ce6483368488fd255.bulk";
			FileInfo fi = new FileInfo(fileName);
			await using FileStream fs = fi.OpenRead();
			await using DataStoreObjectStreamReader streamReader = new DataStoreObjectStreamReader(fs, 65536, new KeyspaceId("test"), TableType.Ref, "00", DataStoreSegmentId.Parse("000000000a30937ce6483368488fd255"));

			int countOfObjectsFound = 0;
			await foreach ((DataStorePartitionKey key, byte[] b) in streamReader.GetObjectBuffersAsync(CancellationToken.None))
			{
				Assert.AreNotEqual(IoHash.Zero, new IoHash(key.Bytes));
				Assert.AreNotEqual(0, b.Length);

				countOfObjectsFound++;

				if (b.Length == 34)
				{
					DataStoreBlobRecord.Deserialize(b, out DataStoreBlobRecord record);
					Assert.AreNotEqual(IoHash.Zero, record.ContentId);
				}
				else if (b.Length == 24)
				{
					DataStoreCidRecord.Deserialize(b, out DataStoreCidRecord record);
					Assert.AreNotEqual(IoHash.Zero, record.Blob);
				}
				else
				{
					DataStoreRefRecord.Deserialize(b, out DataStoreRefRecord record);
					Assert.AreNotEqual(IoHash.Zero, record.BlobHash);
				}
			}

			Assert.AreEqual(87, countOfObjectsFound);
		}
	}
}
