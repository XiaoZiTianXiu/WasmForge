// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Linq;
using System.Web;

namespace MetadataServer.Models
{
	public class EventData
	{
		public enum EventType
		{
			Syncing,

			// Reviews
			Compiles,
			DoesNotCompile,
			Good,
			Bad,
			Unknown,

			// Starred builds
			Starred,
			Unstarred,

			// Investigating events
			Investigating,
			Resolved,
		}
		
		public long Id;
		public int Change;
		public string UserName;
		public EventType Type;
		public string Project;
	}
}