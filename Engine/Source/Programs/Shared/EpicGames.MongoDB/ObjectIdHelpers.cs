// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using MongoDB.Bson;

namespace EpicGames.MongoDB
{
	static class ObjectIdHelpers
	{
		public static ObjectId ToObjectId(this string text)
		{
			if (text.Length == 0)
			{
				return ObjectId.Empty;
			}
			else
			{
				return ObjectId.Parse(text);
			}
		}
	}
}
