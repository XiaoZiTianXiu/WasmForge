// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Text.Json;
using Microsoft.Extensions.Options;
using Microsoft.Extensions.Primitives;
using UBACloud.Commands;

namespace UBACloud.Api
{
	/// <summary>
	/// Middleware resolving the developer's public IP per <see cref="BrokerOptions.ClientIpSource"/> into <see cref="HttpContext.Items"/>.
	/// Nothing is stored when the source yields no parseable address.
	/// </summary>
	public sealed class ClientIp
	{
		/// <summary><see cref="HttpContext.Items"/> key of the resolved <see cref="IPAddress"/>.</summary>
		public const string Item = "UBACloud.ClientIp";

		/// <summary>Header the Lambda Web Adapter fills with the API Gateway or function URL request context.</summary>
		public const string LambdaContextHeader = "x-amzn-request-context";

		readonly RequestDelegate _next;
		readonly BrokerOptions _options;

		/// <summary>
		/// Creates the middleware.
		/// </summary>
		public ClientIp(RequestDelegate next, IOptions<BrokerOptions> options)
		{
			_next = next;
			_options = options.Value;
		}

		/// <summary>
		/// The client IP resolved for this request, or null.
		/// </summary>
		public static IPAddress? Get(HttpContext context)
			=> context.Items.TryGetValue(Item, out object? value) ? value as IPAddress : null;

		/// <summary>
		/// Resolves the client IP and continues the pipeline.
		/// </summary>
		public Task InvokeAsync(HttpContext context)
		{
			IPAddress? address = _options.ClientIpSource switch
			{
				ClientIpSource.ForwardedFor => FromForwardedFor(context.Request.Headers["X-Forwarded-For"], _options.ForwardedForFromEnd),
				ClientIpSource.LambdaRequestContext => FromLambdaContext(context.Request.Headers[LambdaContextHeader]),
				_ => context.Connection.RemoteIpAddress,
			};
			if (address != null)
			{
				context.Items[Item] = address.IsIPv4MappedToIPv6 ? address.MapToIPv4() : address;
			}
			return _next(context);
		}

		// Only the entry the trusted proxy appended is believed; anything earlier is client-supplied.
		static IPAddress? FromForwardedFor(StringValues headers, int fromEnd)
		{
			string[] entries = headers.ToString().Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
			return entries.Length >= fromEnd ? Parse(entries[^fromEnd]) : null;
		}

		static IPAddress? FromLambdaContext(string? header)
		{
			if (String.IsNullOrEmpty(header))
			{
				return null;
			}
			try
			{
				using JsonDocument document = JsonDocument.Parse(header);
				// Function URLs and HTTP APIs use http.sourceIp, REST APIs identity.sourceIp.
				foreach (string parent in new[] { "http", "identity" })
				{
					if (document.RootElement.ValueKind == JsonValueKind.Object
						&& document.RootElement.TryGetProperty(parent, out JsonElement element)
						&& element.ValueKind == JsonValueKind.Object
						&& element.TryGetProperty("sourceIp", out JsonElement sourceIp)
						&& sourceIp.ValueKind == JsonValueKind.String)
					{
						return Parse(sourceIp.GetString());
					}
				}
			}
			catch (JsonException)
			{
			}
			return null;
		}

		static IPAddress? Parse(string? text)
		{
			if (IPAddress.TryParse(text, out IPAddress? address))
			{
				return address;
			}
			return IPEndPoint.TryParse(text ?? String.Empty, out IPEndPoint? endPoint) ? endPoint.Address : null;
		}
	}
}
