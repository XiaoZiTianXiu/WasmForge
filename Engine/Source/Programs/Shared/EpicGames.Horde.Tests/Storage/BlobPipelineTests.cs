// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using EpicGames.Core;
using EpicGames.Horde.Storage;
using EpicGames.Horde.Storage.Bundles;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace EpicGames.Horde.Tests.Storage
{
	[TestClass]
	public class BlobPipelineTests
	{
		static readonly BlobType s_blobType = new(Guid.Empty, 1);

		[TestMethod]
		public async Task TestAsync()
		{
			BundleStorageNamespace client = BundleStorageNamespace.CreateInMemory(NullLogger.Instance);

			List<IHashedBlobRef> handles = [];
			await using (IBlobWriter writer = client.CreateBlobWriter())
			{
				for (int idx = 0; idx < 4000; idx++)
				{
					writer.WriteInt32(idx);
					handles.Add(await writer.CompleteAsync(s_blobType));
				}
			}

			await using (BlobPipeline<IoHash> pipeline = new())
			{
				foreach (IHashedBlobRef blobRef in handles)
				{
					pipeline.Add(new BlobRequest<IoHash>(blobRef, blobRef.Hash));
				}
				pipeline.FinishAdding();

				List<BlobResponse<IoHash>> responses = await pipeline.ReadAllAsync().ToListAsync();
				Assert.AreEqual(handles.Count, responses.Count);
			}
		}
	}
}
