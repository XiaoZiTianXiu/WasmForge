// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Reflection;
using System.Text;
using System.Text.Json;
using Microsoft.Extensions.Logging;
using OpenTelemetry.Trace;
using StackExchange.Redis;

namespace Jupiter.Implementation;

public class RedisCloudEventSource : ICloudEventSource
{
	private readonly IConnectionMultiplexer _redisConnection;
	private readonly ILogger<RedisCloudEventSource> _logger;
	private readonly Tracer _tracer;

	public event Action<DataStoreNewSegmentMessage>? OnNewDataStoreSegment;
	public event Action<DataStoreNewSegmentIdMessage>? OnNewDataStoreSegmentId;

	public RedisCloudEventSource(IConnectionMultiplexer redisConnection, ILogger<RedisCloudEventSource> logger, Tracer tracer)
	{
		_redisConnection = redisConnection;
		_logger = logger;
		_tracer = tracer;

		RegisterEventCallback<DataStoreNewSegmentMessage>((channelName, data) =>
		{
			using TelemetrySpan span = CreateEventSpan(channelName);
			span.SetAttribute("keyspace", data.KeyspaceId.ToString());
			span.SetAttribute("prefix", data.Prefix);
			span.SetAttribute("type", data.Type.ToString());

			OnNewDataStoreSegment?.Invoke(data);
		});
		RegisterEventCallback<DataStoreNewSegmentIdMessage>((channelName, data) =>
		{
			using TelemetrySpan span = CreateEventSpan(channelName);
			span.SetAttribute("keyspace", data.KeyspaceId.ToString());
			span.SetAttribute("prefix", data.Prefix);
			span.SetAttribute("type", data.Type.ToString());

			OnNewDataStoreSegmentId?.Invoke(data);
		});
	}

	private TelemetrySpan CreateEventSpan(string channelName)
	{
		return _tracer.StartRootSpan("event.callback").SetAttribute("operation.name", "event.callback").SetAttribute("resource.name", channelName);
	}

	private void RegisterEventCallback<T>(Action<string, T>? action)
	{
		CloudEventMessageChannelAttribute? messageAttribute = typeof(T).GetCustomAttribute<CloudEventMessageChannelAttribute>();

		if (messageAttribute == null)
		{
			throw new Exception($"To publish messages they need to be annotated with {nameof(CloudEventMessageChannelAttribute)}");
		}

		string channelName = messageAttribute.ChannelName;

		_logger.LogInformation("Registering event callback for channel {ChannelName}", channelName);
		
		_redisConnection.GetSubscriber().Subscribe(RedisChannel.Literal(channelName), (_, value) =>
		{
			byte[]? b = value;
			if (b == null)
			{
				_logger.LogError("Failed to deserialize message for channel {ChannelName}. Message was empty and will be dropped", channelName);
				return;
			}

			T? data = JsonSerializer.Deserialize<T>(b);
			if (data == null)
			{
				_logger.LogError("Failed to deserialize message for channel {ChannelName}. Message was: \"{Message}\" . Message is dropped", channelName, Encoding.UTF8.GetString(b));
				return;
			}

			if (action != null)
			{
				if (_logger.IsEnabled(LogLevel.Debug))
				{
					_logger.LogDebug("Event {EventName} on {Channel} received with data {@Data}", action.Method.ToString(), channelName, data);
				}
				action?.Invoke(channelName, data);
			}
		});
	}
}
