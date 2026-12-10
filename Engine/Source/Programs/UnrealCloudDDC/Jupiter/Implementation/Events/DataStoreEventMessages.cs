// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Jupiter.DataStore;

namespace Jupiter.Implementation;

public static class DataStoreChannelNames
{
	public const string DataStoreNewSegmentAvailableChannel = "jupiter.datastore.new_segment";
	public const string DataStoreNewSegmentIdChannel = "jupiter.datastore.new_segment_id";
}

[CloudEventMessageChannel(DataStoreChannelNames.DataStoreNewSegmentAvailableChannel)]
public record DataStoreNewSegmentMessage(KeyspaceId KeyspaceId, TableType Type, string Prefix, DataStoreSegmentId SegmentId);

[CloudEventMessageChannel(DataStoreChannelNames.DataStoreNewSegmentIdChannel)]
public record DataStoreNewSegmentIdMessage(KeyspaceId KeyspaceId, TableType Type, string Prefix, DataStoreSegmentId NewSegmentId);