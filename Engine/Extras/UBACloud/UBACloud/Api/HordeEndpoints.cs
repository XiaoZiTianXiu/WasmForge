// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Text.Json;
using System.Text.Json.Nodes;
using EpicGames.Horde;
using EpicGames.Horde.Agents;
using EpicGames.Horde.Common;
using EpicGames.Horde.Compute;
using EpicGames.Horde.Server;
using Microsoft.Extensions.Options;
using UBACloud.Commands;
using UBACloud.Leases;
using UBACloud.Tokens;

namespace UBACloud.Api
{
	/// <summary>
	/// The subset of the Horde REST API that UBT and the editor's shader client call: server info, cluster lookup,
	/// assign, resource needs, UBA cache. Every route needs a developer or admin bearer; assign and resource needs need a developer bearer.
	/// </summary>
	public static class HordeEndpoints
	{
		/// <summary>The only compute cluster.</summary>
		public const string ClusterName = "default";

		/// <summary>Port UbaAgent listens on for UBT.</summary>
		public const int UbaPort = 7001;

		/// <summary>Port UbaAgent's cache proxy listens on.</summary>
		public const int UbaProxyPort = 7002;

		static readonly string s_version = $"ubacloud-{typeof(HordeEndpoints).Assembly.GetName().Version}";

		static readonly UbaConfig s_noCache = new UbaConfig(String.Empty, String.Empty, false);

		/// <summary>
		/// Maps the Horde routes.
		/// </summary>
		public static void Map(IEndpointRouteBuilder endpoints)
		{
			endpoints.MapGet("/api/v1/server/info", GetServerInfo);
			endpoints.MapPost("/api/v2/compute/_cluster", GetCluster);
			endpoints.MapPost("/api/v2/compute/{cluster}", AssignAsync);
			endpoints.MapPost("/api/v2/compute/{cluster}/resource-needs", SetResourceNeedsAsync);
			// No UBA cache server: an empty CacheEndpoint is how Horde says "no cache"; newer UBT fails on an error status here.
			endpoints.MapPost("/api/v2/compute/{cluster}/uba-cache", (HttpContext context) => IsHordeClient(context) ? Results.Json(s_noCache) : Results.Unauthorized());
		}

		static IResult GetServerInfo(HttpContext context)
		{
			if (!IsHordeClient(context))
			{
				return Results.Unauthorized();
			}
			GetServerInfoResponse response = new GetServerInfoResponse { ServerVersion = s_version, AgentVersion = s_version };
			JsonNode node = Serialize(context, response);
			// HordeApiVersion is documented to travel as an integer; the enum converter would write its name.
			node["apiVersion"] = (int)HordeApiVersion.Latest;
			return Results.Json(node);
		}

		static IResult GetCluster(HttpContext context)
			=> IsHordeClient(context) ? Results.Json(new GetClusterResponse { ClusterId = new ClusterId(ClusterName) }) : Results.Unauthorized();

		static async Task<IResult> AssignAsync(HttpContext context, string cluster, LeaseService leases, TimeProvider time, IOptions<BrokerOptions> options, ILoggerFactory loggerFactory)
		{
			Principal principal = BearerAuth.GetPrincipal(context);
			if (principal.Kind != PrincipalKind.Developer || principal.Claims == null)
			{
				return Results.Unauthorized();
			}
			if (cluster != ClusterName)
			{
				return Results.NotFound();
			}

			AssignRequest? request = await ReadAsync<AssignRequest>(context);
			if (request == null)
			{
				return Results.BadRequest();
			}
			Condition? condition = null;
			if (!String.IsNullOrEmpty(request.Requirements?.Condition))
			{
				condition = Condition.TryParse(request.Requirements.Condition);
				if (!condition.IsValid())
				{
					return Results.BadRequest();
				}
			}

			IPAddress? clientIp = ClientIp.Get(context);
			if (clientIp == null)
			{
				loggerFactory.CreateLogger(typeof(HordeEndpoints).FullName!).LogWarning("Assign refused: no client IP resolved from {Source}; check UBACloud:ClientIpSource", options.Value.ClientIpSource);
				return Results.StatusCode(StatusCodes.Status503ServiceUnavailable);
			}

			TokenClaims claims = principal.Claims;
			string tenantKey = LeaseCrypto.TenantKeyOf(options.Value.CasPartition, claims.User);
			AssignContext assign = new AssignContext(claims.User, claims.MaxHelpers, tenantKey, request.RequestId, request.Protocol, condition, clientIp);
			LeaseGrant? grant = await leases.TryAssignAsync(assign, time.GetUtcNow(), context.RequestAborted);
			if (grant == null)
			{
				return Results.StatusCode(StatusCodes.Status503ServiceUnavailable);
			}

			string agentId = AgentIdOf(grant.Lease.InstanceId);
			AssignComputeResponse response = new AssignComputeResponse
			{
				Ip = grant.Ip,
				Port = grant.Port,
				ConnectionMode = ConnectionMode.Direct,
				Ports = PortsOf(request.Connection, grant.Port),
				Encryption = Encryption.Aes,
				Nonce = Convert.ToHexStringLower(grant.Lease.Nonce),
				Key = Convert.ToHexStringLower(grant.Lease.Key),
				Certificate = String.Empty,
				ClusterId = new ClusterId(ClusterName),
				AgentId = new AgentId(agentId),
				AgentVersion = s_version,
				LeaseId = grant.Lease.Id,
				Protocol = LeaseCrypto.ClampProtocol(request.Protocol),
				Properties = grant.Properties,
			};
			JsonNode node = Serialize(context, response);
			// AgentId upper-cases its text; keep the cloud's instance name readable in client logs.
			node["agentId"] = agentId;
			return Results.Json(node);
		}

		static async Task<IResult> SetResourceNeedsAsync(HttpContext context, string cluster, Sizer sizer, Reconciler reconciler, TimeProvider time)
		{
			Principal principal = BearerAuth.GetPrincipal(context);
			if (principal.Kind != PrincipalKind.Developer || principal.Claims == null)
			{
				return Results.Unauthorized();
			}
			if (cluster != ClusterName)
			{
				return Results.NotFound();
			}
			ResourceNeedsMessage? message = await ReadAsync<ResourceNeedsMessage>(context);
			// Out-of-range core counts are clamped by the sizer: UBT asks for its own MaxCores, which may exceed this install.
			if (message == null || String.IsNullOrEmpty(message.SessionId) || message.ResourceNeeds == null)
			{
				return Results.BadRequest();
			}

			DateTimeOffset now = time.GetUtcNow();
			sizer.RecordResourceNeeds(principal.Claims.User, principal.Claims.MaxHelpers, message.SessionId, message.ResourceNeeds.GetValueOrDefault("LogicalCores"), now);
			await reconciler.TickAsync(now, context.RequestAborted);
			return Results.Json(new { message = "Resource needs set" });
		}

		static bool IsHordeClient(HttpContext context)
			=> BearerAuth.GetPrincipal(context).Kind is PrincipalKind.Developer or PrincipalKind.Admin;

		/// <summary>
		/// Horde agent id for a cloud instance id: lower case, every character outside <c>[a-z0-9-]</c> replaced by <c>-</c>.
		/// </summary>
		public static string AgentIdOf(string instanceId)
			=> String.Create(instanceId.Length, instanceId, (chars, id) =>
			{
				for (int idx = 0; idx < id.Length; idx++)
				{
					char c = Char.ToLowerInvariant(id[idx]);
					chars[idx] = (c is >= 'a' and <= 'z') || (c is >= '0' and <= '9') || c == '-' ? c : '-';
				}
			});

		// Direct mode: every requested port maps 1:1; the UBA ports are fixed because the helper firewall opens only those.
		static Dictionary<string, ConnectionMetadataPort> PortsOf(ConnectionMetadataRequest? connection, int computePort)
		{
			Dictionary<string, ConnectionMetadataPort> ports = new Dictionary<string, ConnectionMetadataPort>(StringComparer.Ordinal);
			foreach ((string name, int port) in connection?.Ports ?? new Dictionary<string, int>())
			{
				ports[name] = new ConnectionMetadataPort(port, port);
			}
			ports["UbaPort"] = new ConnectionMetadataPort(UbaPort, UbaPort);
			ports["UbaProxyPort"] = new ConnectionMetadataPort(UbaProxyPort, UbaProxyPort);
			ports[ConnectionMetadataPort.ComputeId] = new ConnectionMetadataPort(computePort, computePort);
			return ports;
		}

		static JsonSerializerOptions JsonOptions(HttpContext context)
			=> context.RequestServices.GetRequiredService<IOptions<Microsoft.AspNetCore.Http.Json.JsonOptions>>().Value.SerializerOptions;

		static JsonNode Serialize<T>(HttpContext context, T value)
			=> JsonSerializer.SerializeToNode(value, JsonOptions(context))!;

		static async Task<T?> ReadAsync<T>(HttpContext context) where T : class
		{
			try
			{
				return await JsonSerializer.DeserializeAsync<T>(context.Request.Body, JsonOptions(context), context.RequestAborted);
			}
			catch (JsonException)
			{
				return null;
			}
		}

		// Requirements.Condition's converter throws on a bad condition; bind it as text and validate here.
		sealed class AssignRequest
		{
			public int Protocol { get; set; }
			public AssignRequirements? Requirements { get; set; }
			public string? RequestId { get; set; }
			public ConnectionMetadataRequest? Connection { get; set; }
		}

		sealed class AssignRequirements
		{
			public string? Condition { get; set; }
		}
	}
}
