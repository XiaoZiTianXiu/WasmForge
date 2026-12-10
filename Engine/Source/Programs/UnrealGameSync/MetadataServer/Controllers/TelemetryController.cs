// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Web.Http;
using MetadataServer.Connectors;
using MetadataServer.Models;

namespace MetadataServer.Controllers
{
    public class TelemetryController : ApiController
    {
		public void Post([FromBody] TelemetryTimingData Data, string Version, string IpAddress)
		{
			SqlConnector.PostTelemetryData(Data, Version, IpAddress);
		}
    }
}
