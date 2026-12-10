// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Web.Http;
using MetadataServer.Connectors;
using MetadataServer.Models;

namespace MetadataServer.Controllers
{
	public class UserController : ApiController
	{
		public object Get(string Name)
		{
			long UserId = SqlConnector.FindOrAddUserId(Name);
			return new { Id = UserId };
		}
	}
}
