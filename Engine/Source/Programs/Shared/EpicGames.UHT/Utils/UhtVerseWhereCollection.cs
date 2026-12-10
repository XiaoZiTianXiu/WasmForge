// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;

namespace EpicGames.UHT.Utils
{

	/// <summary>
	/// Collection of verse where identifiers
	/// </summary>
	public struct UhtVerseWhereCollection
	{

		/// <summary>
		/// Add an identifier to the collection.  The identifier will only be added if it isn't already in the collection
		/// </summary>
		/// <param name="identifier"></param>
		public void Add(string identifier)
		{
			if (_identifiers == null)
			{
				_identifiers = [];
				_uniqueIdentifiers = [];
			}
			if (_uniqueIdentifiers!.Add(identifier))
			{
				_identifiers.Add(identifier);
			}
		}

		/// <summary>
		/// The collection of identifiers.  If null, none were found
		/// </summary>
		public readonly List<string>? Identifiers => _identifiers;

		private List<string>? _identifiers;
		private HashSet<string>? _uniqueIdentifiers;
	}
}
