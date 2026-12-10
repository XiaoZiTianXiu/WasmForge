// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ComponentModel;
using EpicGames.Core;

namespace EpicGames.Horde.Notifications
{
	/// <summary>
	/// Unique id for a notification trigger id
	/// </summary>
	/// <param name="Id">Identifier for the notification trigger</param>
	[LogValueType]
	[JsonSchemaString]
	[TypeConverter(typeof(BinaryIdTypeConverter<NotificationTriggerId, NotificationTriggerIdConverter>))]
	[BinaryIdConverter(typeof(NotificationTriggerIdConverter))]
	public readonly record struct NotificationTriggerId(BinaryId Id)
	{
		/// <inheritdoc cref="BinaryId.Parse(System.String)"/>
		public static NotificationTriggerId Parse(string text) => new(BinaryId.Parse(text));

		/// <inheritdoc/>
		public override readonly string ToString() => Id.ToString();
	}

	/// <summary>
	/// Converter class to and from ObjectId values
	/// </summary>
	class NotificationTriggerIdConverter : BinaryIdConverter<NotificationTriggerId>
	{
		/// <inheritdoc/>
		public override NotificationTriggerId FromBinaryId(BinaryId id) => new(id);

		/// <inheritdoc/>
		public override BinaryId ToBinaryId(NotificationTriggerId value) => value.Id;
	}
}
