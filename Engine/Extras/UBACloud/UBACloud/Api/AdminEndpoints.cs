// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics.CodeAnalysis;
using System.Net;
using System.Text.Json;
using System.Text.RegularExpressions;
using Microsoft.Extensions.Options;
using UBACloud.Commands;
using UBACloud.Leases;
using UBACloud.Providers;
using UBACloud.Tokens;

namespace UBACloud.Api
{
	/// <summary>
	/// <c>/v1/admin/*</c>: developer token mint and revoke, status, client IP check and the scheduler's sweep.
	/// Every route needs the admin secret, except sweep, which needs no bearer.
	/// </summary>
	public static class AdminEndpoints
	{
		static readonly string[] s_forwardingHeaders = { "X-Forwarded-For", "Forwarded", ClientIp.LambdaContextHeader };

		// A user must fit one segment of the revoke route, unescaped.
		static readonly Regex s_userName = new Regex(@"^[A-Za-z0-9._@-]{1,64}\z", RegexOptions.CultureInvariant);

		// Ten years; far larger values overflow the expiry date.
		const double MaxTtlHours = 87600;

		/// <summary>
		/// Maps the admin routes.
		/// </summary>
		public static void Map(IEndpointRouteBuilder endpoints)
		{
			endpoints.MapPost("/v1/admin/tokens", MintAsync);
			endpoints.MapPost("/v1/admin/tokens/{user}/revoke", RevokeAsync);
			endpoints.MapGet("/v1/admin/status", GetStatus);
			endpoints.MapGet("/v1/admin/whoami", GetWhoami);
			endpoints.MapPost("/v1/admin/sweep", SweepAsync);
		}

		/// <summary>
		/// Body of <c>POST /v1/admin/tokens</c>.
		/// </summary>
		/// <param name="User">Developer name, the token's <c>sub</c>: 1 to 64 of <c>A-Z a-z 0-9 . _ @ -</c>.</param>
		/// <param name="MaxHelpers">Most helpers the developer may lease at once, at least 0; the install's <c>Limits.MaxHelpers</c> when omitted.</param>
		/// <param name="TtlHours">Token lifetime, at most 87600 (ten years); no expiry when omitted.</param>
		public sealed record MintRequest(string? User, int? MaxHelpers, double? TtlHours);

		static async Task<IResult> MintAsync(HttpContext context, TokenService tokens, IOptions<BrokerOptions> options)
		{
			if (!IsAdmin(context))
			{
				return Results.Unauthorized();
			}
			MintRequest? request;
			try
			{
				// Content type ignored: the README's curl -d line sends a form content type.
				JsonSerializerOptions json = context.RequestServices.GetRequiredService<IOptions<Microsoft.AspNetCore.Http.Json.JsonOptions>>().Value.SerializerOptions;
				request = await JsonSerializer.DeserializeAsync<MintRequest>(context.Request.Body, json, context.RequestAborted);
			}
			catch (JsonException)
			{
				return Results.BadRequest();
			}
			if (request == null || !IsUserName(request.User) || request.MaxHelpers < 0 || request.TtlHours is double t && !(t > 0 && t <= MaxTtlHours))
			{
				return Results.BadRequest();
			}
			TimeSpan? ttl = request.TtlHours is double hours ? TimeSpan.FromHours(hours) : null;
			string token = await tokens.MintForUserAsync(request.User, request.MaxHelpers ?? options.Value.Limits.MaxHelpers, ttl, context.RequestAborted);
			context.Response.Headers.CacheControl = "no-store";
			return Results.Json(new { token });
		}

		static async Task<IResult> RevokeAsync(HttpContext context, string user, TokenService tokens)
		{
			if (!IsAdmin(context))
			{
				return Results.Unauthorized();
			}
			if (!IsUserName(user))
			{
				return Results.BadRequest();
			}
			await tokens.RevokeAsync(user, context.RequestAborted);
			return Results.Ok();
		}

		static IResult GetStatus(HttpContext context, LeaseBook book, Reconciler reconciler)
		{
			if (!IsAdmin(context))
			{
				return Results.Unauthorized();
			}
			IReadOnlyList<HelperRecord> records = book.Snapshot();
			// Projected so lease nonces and keys never leave the broker.
			IEnumerable<object> helpers = records.Select(x => new
			{
				x.InstanceId,
				x.State,
				x.Status,
				x.Spot,
				x.InGroup,
				x.PublicIp,
				x.Cores,
				x.Retiring,
				x.LeaseCount,
				LeaseUser = x.Lease?.User,
				Created = x.CreatedKnown ? x.Created : (DateTimeOffset?)null,
				x.LastHeartbeat,
			});
			Dictionary<string, int> states = records.GroupBy(x => x.State).ToDictionary(x => x.Key.ToString(), x => x.Count(), StringComparer.Ordinal);
			// A lease rebuilt from a heartbeat after a broker restart has no user; an empty JSON key also breaks PowerShell's ConvertFrom-Json.
			Dictionary<string, int> leasesByUser = records.Where(x => x.Lease != null)
				.GroupBy(x => x.Lease!.User.Length > 0 ? x.Lease.User : "(unknown)", StringComparer.Ordinal)
				.ToDictionary(x => x.Key, x => x.Count(), StringComparer.Ordinal);
			HelperInventory? inventory = reconciler.LastInventory;
			SizeResult? size = reconciler.LastSize;
			return Results.Json(new
			{
				helpers,
				leasesByUser,
				states,
				targets = inventory == null ? null : new { spot = inventory.SpotTarget, onDemand = inventory.OnDemandTarget, spotStockout = inventory.SpotStockoutSignal },
				demand = size == null ? null : new { size.DemandCores, size.WaitingSessions, size.Desired, size.SpotTarget, size.OnDemandTarget, size.OnDemandFallback },
				reconciler.LastTickAt,
			});
		}

		static IResult GetWhoami(HttpContext context, IOptions<BrokerOptions> options)
		{
			if (!IsAdmin(context))
			{
				return Results.Unauthorized();
			}
			IPAddress? clientIp = ClientIp.Get(context);
			Dictionary<string, string> headers = s_forwardingHeaders
				.Where(x => context.Request.Headers.ContainsKey(x))
				.ToDictionary(x => x, x => context.Request.Headers[x].ToString(), StringComparer.Ordinal);
			return Results.Json(new
			{
				clientIp = clientIp?.ToString(),
				clientIpSource = options.Value.ClientIpSource,
				options.Value.ForwardedForFromEnd,
				remoteAddress = context.Connection.RemoteIpAddress?.ToString(),
				headers,
			});
		}

		static async Task<IResult> SweepAsync(HttpContext context, Reconciler reconciler, TimeProvider time)
		{
			await reconciler.SweepAsync(time.GetUtcNow(), context.RequestAborted);
			return Results.Ok();
		}

		static bool IsUserName([NotNullWhen(true)] string? user) => user != null && s_userName.IsMatch(user);

		static bool IsAdmin(HttpContext context) => BearerAuth.GetPrincipal(context).Kind == PrincipalKind.Admin;
	}
}
