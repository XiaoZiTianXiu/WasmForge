// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Threading.Tasks;

namespace Jupiter.Implementation
{
	public interface ILastAccessTracker<T>
	{
		Task TrackUsed(T record);
	}

	public interface ILastAccessCache<T>
	{
		Task<List<(T, DateTime)>> GetLastAccessedRecords();
	}
}
