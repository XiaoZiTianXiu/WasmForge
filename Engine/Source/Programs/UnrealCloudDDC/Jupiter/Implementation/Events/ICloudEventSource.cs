// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace Jupiter.Implementation;

public interface ICloudEventSource
{
	public event Action<DataStoreNewSegmentMessage> OnNewDataStoreSegment;
	public event Action<DataStoreNewSegmentIdMessage> OnNewDataStoreSegmentId;
}

/// <summary>
/// A null implementation of cloud events that will never trigger
/// </summary>
public class NullCloudEventSource : ICloudEventSource
{
	public NullCloudEventSource()
	{
		NullCallback(OnNewDataStoreSegment);
		NullCallback(OnNewDataStoreSegmentId);
	}

	private static bool NullCallback<T>(Action<T>? callback)
	{
		// this method only exist to make the compiler accept the unused events
		return callback == null;
	}

	public event Action<DataStoreNewSegmentMessage>? OnNewDataStoreSegment;
	public event Action<DataStoreNewSegmentIdMessage>? OnNewDataStoreSegmentId;
}