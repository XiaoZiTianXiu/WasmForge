// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Linq;
using Microsoft.AspNetCore.Mvc.ActionConstraints;
using Microsoft.Extensions.Primitives;

namespace Jupiter
{
	[AttributeUsage(AttributeTargets.Method)]
	public sealed class RequiredContentTypeAttribute : Attribute, IActionConstraint
	{
		public string[] MediaTypeNames { get; }

		public RequiredContentTypeAttribute(params string[] mediaTypeNames)
		{
			MediaTypeNames = mediaTypeNames;
		}

		public int Order => 0;

		public bool Accept(ActionConstraintContext context)
		{
			StringValues contentTypeHeader = context.RouteContext.HttpContext.Request.Headers["Content-Type"];

			bool valid = contentTypeHeader.Any(s => MediaTypeNames.Contains(s, StringComparer.InvariantCultureIgnoreCase));
			return valid;
		}
	}
}
