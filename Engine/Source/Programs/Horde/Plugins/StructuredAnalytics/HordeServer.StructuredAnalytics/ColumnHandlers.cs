// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Concurrent;
using System.ComponentModel.DataAnnotations.Schema;
using System.Reflection;
using Dapper;

namespace HordeServer.Analytics
{
	/// <summary>
	/// Column mapper helpers.
	/// </summary>
	public static class ColumnHandlers
	{
		private static readonly ConcurrentDictionary<Type, bool> s_registeredTypes = new();

		/// <summary>
		/// Registers column mappings for a provided type. The type should have <see cref="ColumnAttribute"/> annotations.
		/// </summary>
		/// <typeparam name="T">The type to map.</typeparam>
		public static void RegisterDapperColumnMapping<T>()
		{
			if (s_registeredTypes.TryAdd(typeof(T), true))
			{
				SqlMapper.SetTypeMap(typeof(T),
					new CustomPropertyTypeMap(
						typeof(T),
						(type, columnName) =>
						{
							return type.GetProperties(BindingFlags.Public | BindingFlags.Instance)
								.FirstOrDefault(p =>
									p.GetCustomAttribute<ColumnAttribute>()?.Name?
										.Equals(columnName, StringComparison.OrdinalIgnoreCase) == true
								)!;
						}
					)
				);
			}
		}
	}
}
