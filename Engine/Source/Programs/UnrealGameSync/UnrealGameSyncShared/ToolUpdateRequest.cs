// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Text.Json.Serialization;

namespace UnrealGameSync
{
	/// <summary>
	/// The type of change that occurred on a tool.
	/// </summary>
	[JsonConverter(typeof(JsonStringEnumConverter))]
	public enum ToolUpdateAction
	{
		/// <summary>Tool was installed.</summary>
		Installed,

		/// <summary>Tool was uninstalled.</summary>
		Uninstalled,

		/// <summary>Tool was updated to a new version.</summary>
		Updated
	}

	/// <summary>
	/// Describes a tool change to be communicated between processes.
	/// </summary>
	public class ToolUpdateRequest
	{
		/// <summary>
		/// The GUID identifying the tool in UnrealGameSync.
		/// </summary>
		public string ToolGuid { get; set; } = String.Empty;

		/// <summary>
		/// The action that was performed on the tool.
		/// </summary>
		public ToolUpdateAction Action { get; set; }

		/// <summary>
		/// Parameterless constructor for deserialization.
		/// </summary>
		public ToolUpdateRequest()
		{
		}

		/// <summary>
		/// Creates a new tool update request.
		/// </summary>
		public ToolUpdateRequest(string toolGuid, ToolUpdateAction action)
		{
			ToolGuid = toolGuid;
			Action = action;
		}
	}
}
