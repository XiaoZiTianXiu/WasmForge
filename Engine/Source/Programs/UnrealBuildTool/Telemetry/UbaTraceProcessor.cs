// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics;
using System.Linq;
using EpicGames.UBA;
using OpenTelemetry;

namespace UnrealBuildTool;

internal class UbaTraceProcessor(ITrace ubaTrace) : BaseProcessor<Activity>
{
	public override void OnStart(Activity data)
	{
		base.OnStart(data);
		data.AddTag(TagName, _ubaTrace.TaskBegin(data.OperationName, ""));
	}

	public override void OnEnd(Activity data)
	{
		base.OnEnd(data);
		uint? maybeUbaTaskId = data.TagObjects.SingleOrDefault(x => x.Key == TagName).Value as uint?;
		if (maybeUbaTaskId is { } ubaTaskId)
		{
			_ubaTrace.TaskEnd(ubaTaskId);
		}
	}

	protected override void Dispose(bool disposing)
	{
		base.Dispose(disposing);
		_ubaTrace.Dispose();
	}

	private readonly ITrace _ubaTrace = ubaTrace;
	private const string TagName = "uba_task_id";
}