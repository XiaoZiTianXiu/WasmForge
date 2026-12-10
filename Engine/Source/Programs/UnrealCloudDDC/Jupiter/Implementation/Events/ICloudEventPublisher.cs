// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Threading.Tasks;

namespace Jupiter.Implementation;

public interface ICloudEventPublisher
{
	public Task PublishMessageAsync<T>(T message);
}

[AttributeUsage(AttributeTargets.Class, AllowMultiple = false)]
public sealed class CloudEventMessageChannelAttribute(string channelName) : Attribute
{
	public string ChannelName { get; } = channelName;
}

/// <summary>
/// A null implementation of cloud event publishing that does nothing
/// </summary>
public class NullCloudEventPublisher : ICloudEventPublisher
{
	public Task PublishMessageAsync<T>(T message)
	{
		// does nothing
		return Task.CompletedTask;
	}
}