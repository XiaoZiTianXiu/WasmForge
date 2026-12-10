// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Text.Json;
using UBACloud.Leases;

namespace UBACloud.Api
{
	/// <summary>
	/// Routes the helper agent calls. They carry no bearer: registration is authenticated by the cloud identity document,
	/// heartbeat and preemption by the heartbeat MAC. Every authentication failure is 401 with an empty body.
	/// </summary>
	public static class AgentEndpoints
	{
		// The agent writes and reads web defaults (camelCase, Guid as "D" string); independent of the Horde options.
		static readonly JsonSerializerOptions s_json = new JsonSerializerOptions(JsonSerializerDefaults.Web);

		/// <summary>
		/// Maps <c>/v1/agent/{register|heartbeat|preempted}</c>.
		/// </summary>
		public static void Map(IEndpointRouteBuilder endpoints)
		{
			endpoints.MapPost("/v1/agent/register", RegisterAsync);
			endpoints.MapPost("/v1/agent/heartbeat", HeartbeatAsync);
			endpoints.MapPost("/v1/agent/preempted", PreemptedAsync);
		}

		static async Task<IResult> RegisterAsync(HttpContext context, LeaseService leases, TimeProvider time)
		{
			RegisterRequest? request = await ReadAsync<RegisterRequest>(context);
			if (request == null)
			{
				return Results.BadRequest();
			}
			if (String.IsNullOrEmpty(request.IdentityToken))
			{
				return Results.Unauthorized();
			}
			RegisterResponse? response = await leases.RegisterAsync(request, time.GetUtcNow(), context.RequestAborted);
			if (response == null)
			{
				return Results.Unauthorized();
			}
			context.Response.Headers.CacheControl = "no-store";
			return Results.Json(response, s_json);
		}

		static async Task<IResult> HeartbeatAsync(HttpContext context, LeaseService leases, TimeProvider time)
		{
			HeartbeatRequest? request = await ReadAsync<HeartbeatRequest>(context);
			if (request == null)
			{
				return Results.BadRequest();
			}
			HeartbeatResponse? response = String.IsNullOrEmpty(request.InstanceId) ? null : await leases.HeartbeatAsync(request, time.GetUtcNow(), context.RequestAborted);
			return response == null ? Results.Unauthorized() : Results.Json(response, s_json);
		}

		static async Task<IResult> PreemptedAsync(HttpContext context, LeaseService leases, TimeProvider time)
		{
			HeartbeatRequest? request = await ReadAsync<HeartbeatRequest>(context);
			if (request == null)
			{
				return Results.BadRequest();
			}
			bool accepted = !String.IsNullOrEmpty(request.InstanceId) && await leases.PreemptedAsync(request, time.GetUtcNow(), context.RequestAborted);
			return accepted ? Results.Ok() : Results.Unauthorized();
		}

		static async Task<T?> ReadAsync<T>(HttpContext context) where T : class
		{
			try
			{
				return await JsonSerializer.DeserializeAsync<T>(context.Request.Body, s_json, context.RequestAborted);
			}
			catch (JsonException)
			{
				return null;
			}
		}
	}
}
