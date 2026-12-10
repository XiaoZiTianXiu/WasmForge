// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ComponentModel.DataAnnotations;

namespace Jupiter.Implementation;

public class RedisSettings
{
	/// <summary>
	/// Redis connection string
	/// </summary>
	///
	[Required]
	public string ConnectionString { get; set; } = null!;

	public bool Enabled { get; set; } = false;
}