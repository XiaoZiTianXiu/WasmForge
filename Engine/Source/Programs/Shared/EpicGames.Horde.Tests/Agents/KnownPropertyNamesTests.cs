// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Agents;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace EpicGames.Horde.Tests.Agents;

[TestClass]
public sealed class KnownPropertyNamesTests
{
	private const long OneGiB = 1L << 30;
	private const long BucketBytes = 4L * OneGiB;

	[TestMethod]
	public void FormatDiskFreeSpace_EmitsByteCountWireFormat()
	{
		string actual = KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.WorkingDiskFreeSpace, (48L * OneGiB) + 1);
		Assert.AreEqual($"{KnownPropertyNames.WorkingDiskFreeSpace}=51539607552", actual);
	}

	[TestMethod]
	public void FormatDiskFreeSpace_FloorsValueAboveBucketBoundary()
	{
		long input = (12L * BucketBytes) + 1;
		string actual = KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.WorkingDiskFreeSpace, input);
		Assert.AreEqual($"{KnownPropertyNames.WorkingDiskFreeSpace}={12L * BucketBytes}", actual);
	}

	[TestMethod]
	public void FormatDiskFreeSpace_SubBucketEmitsZero()
	{
		string actual = KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.WorkingDiskFreeSpace, BucketBytes - 1);
		Assert.AreEqual($"{KnownPropertyNames.WorkingDiskFreeSpace}=0", actual);
	}

	[TestMethod]
	public void FormatDiskFreeSpace_ExactMultipleUnchanged()
	{
		long input = 8L * BucketBytes;
		string actual = KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.WorkingDiskFreeSpace, input);
		Assert.AreEqual($"{KnownPropertyNames.WorkingDiskFreeSpace}={input}", actual);
	}

	[TestMethod]
	public void FormatDiskFreeSpace_InBucketValuesAreStable()
	{
		long lower = (5L * BucketBytes);
		long upper = (5L * BucketBytes) + BucketBytes - 1;
		string a = KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.WorkingDiskFreeSpace, lower);
		string b = KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.WorkingDiskFreeSpace, upper);
		Assert.AreEqual(a, b);
	}

	[TestMethod]
	public void FormatDiskFreeSpace_AcrossBucketBoundaryDiffers()
	{
		long below = (3L * BucketBytes) - 1;
		long at = 3L * BucketBytes;
		string a = KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.WorkingDiskFreeSpace, below);
		string b = KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.WorkingDiskFreeSpace, at);
		Assert.AreNotEqual(a, b);
	}

	[TestMethod]
	public void FormatDiskFreeSpace_UsesProvidedPropertyName()
	{
		string actual = KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.SystemDiskFreeSpace, 4L * BucketBytes);
		Assert.AreEqual($"{KnownPropertyNames.SystemDiskFreeSpace}={4L * BucketBytes}", actual);
	}
}
