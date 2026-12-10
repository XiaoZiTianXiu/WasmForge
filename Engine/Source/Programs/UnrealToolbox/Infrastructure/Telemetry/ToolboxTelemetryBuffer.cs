// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealToolbox
{
	sealed class ToolboxTelemetryBuffer
	{
		public const int DefaultMaxQueueLength = 1000;

		readonly object _lockObject = new object();
		readonly Queue<ToolboxTelemetryEvent> _events;
		readonly int _maxQueueLength;

		long _droppedEventCount;

		public ToolboxTelemetryBuffer(int maxQueueLength = DefaultMaxQueueLength)
		{
			if (maxQueueLength <= 0)
			{
				throw new ArgumentOutOfRangeException(nameof(maxQueueLength), maxQueueLength, "Telemetry queue length must be positive.");
			}

			_maxQueueLength = maxQueueLength;
			_events = new Queue<ToolboxTelemetryEvent>(maxQueueLength);
		}

		public int Count
		{
			get
			{
				lock (_lockObject)
				{
					return _events.Count;
				}
			}
		}

		public long DroppedEventCount
		{
			get
			{
				lock (_lockObject)
				{
					return _droppedEventCount;
				}
			}
		}

		public void Enqueue(ToolboxTelemetryEvent telemetryEvent)
		{
			lock (_lockObject)
			{
				if (_events.Count == _maxQueueLength)
				{
					_events.Dequeue();
					_droppedEventCount++;
				}

				_events.Enqueue(telemetryEvent);
			}
		}

		public IReadOnlyList<ToolboxTelemetryEvent> Drain()
		{
			lock (_lockObject)
			{
				List<ToolboxTelemetryEvent> events = new List<ToolboxTelemetryEvent>(_events);
				_events.Clear();
				return events;
			}
		}
	}
}
