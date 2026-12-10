// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Buffers;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace EpicGames.Core.Tests
{
	[TestClass]
	public class MemoryAllocatorTests
	{
		[TestMethod]
		public void TestGlobalAllocator()
		{
			GlobalHeapAllocator allocator = new();

			using IMemoryOwner<byte> handle = allocator.Alloc(1024, null);
			handle.Memory.Span[0] = 123;
		}

		[TestMethod]
		public void TestVirtualAllocator()
		{
			VirtualMemoryAllocator allocator = new();

			using IMemoryOwner<byte> handle = allocator.Alloc(1024, null);
			handle.Memory.Span[0] = 123;
		}
	}
}
