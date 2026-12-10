// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Telemetry
{
	/// <summary>
	/// Wrapper around native telemetry objects
	/// </summary>
	public class TelemetryEvent
	{
		/// <summary>
		/// Record metadata
		/// </summary>
		public TelemetryRecordMeta RecordMeta { get; set; }

		/// <summary>
		/// Accessor for the native object
		/// </summary>
		public object Payload { get; }

		/// <summary>
		/// Constructor
		/// </summary>
		public TelemetryEvent(TelemetryRecordMeta recordMeta, object payload)
		{
			RecordMeta = recordMeta;
			Payload = payload;
		}
	}
}
