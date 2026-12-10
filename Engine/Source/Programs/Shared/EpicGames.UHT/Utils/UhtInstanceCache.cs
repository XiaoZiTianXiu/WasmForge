// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Concurrent;

namespace EpicGames.UHT.Utils
{
	/// <summary>
	/// Cache of instances to reduce the amount of GC required.  
	/// </summary>
	/// <typeparam name="T">Type being cached</typeparam>
	public class UhtInstanceCache<T> where T : new()
	{
		private static readonly ConcurrentBag<T> s_bag = [];

		/// <summary>
		/// Rent an instance of the given class
		/// </summary>
		public T Rent()
		{
			return s_bag.TryTake(out T? instance) ? instance : new();
		}

		/// <summary>
		/// Return an instance of the class
		/// </summary>
		/// <param name="instance">Instance being returned</param>
		public void Return(T instance)
		{
			s_bag.Add(instance);
		}
	}

	/// <summary>
	/// Rent an instance from the given cache and return it when done
	/// </summary>
	/// <typeparam name="T">Type being cached</typeparam>
	/// <param name="cache">Cache to retrieve the instance from</param>
	public readonly struct UhtRentedInstance<T>(UhtInstanceCache<T> cache) : IDisposable where T : new()
	{
		/// <summary>
		/// Source cache
		/// </summary>
		UhtInstanceCache<T> Cache { get; } = cache;

		/// <summary>
		/// The borrowed instance
		/// </summary>
		public T Instance { get; } = cache.Rent();

		/// <summary>
		/// Return the borrowed buffer to the cache
		/// </summary>
		public void Dispose()
		{
			Cache.Return(Instance);
		}
	}
}
