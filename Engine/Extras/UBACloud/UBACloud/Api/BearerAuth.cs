// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UBACloud.Tokens;

namespace UBACloud.Api
{
	/// <summary>
	/// Middleware requiring a valid bearer on every route except <c>/health/*</c>, <c>/v1/agent/*</c> and <c>/v1/admin/sweep</c>.
	/// Every failure, and <c>api/v1/server/auth</c> always, is 401 with an empty body. Stores the <see cref="Principal"/> in <see cref="HttpContext.Items"/>.
	/// </summary>
	public sealed class BearerAuth
	{
		/// <summary><see cref="HttpContext.Items"/> key of the request's <see cref="Principal"/>.</summary>
		public const string Item = "UBACloud.Principal";

		const string Scheme = "Bearer ";

		readonly RequestDelegate _next;

		/// <summary>
		/// Creates the middleware.
		/// </summary>
		public BearerAuth(RequestDelegate next)
		{
			_next = next;
		}

		/// <summary>
		/// The principal of an authenticated request; <see cref="Principal.None"/> on the unauthenticated routes.
		/// </summary>
		public static Principal GetPrincipal(HttpContext context)
			=> context.Items.TryGetValue(Item, out object? value) && value is Principal principal ? principal : Principal.None;

		/// <summary>
		/// Authenticates the request and continues the pipeline, or ends it with 401.
		/// </summary>
		public async Task InvokeAsync(HttpContext context, TokenService tokens)
		{
			PathString path = context.Request.Path;
			// The sweep only triggers a throttled, single-flight tick, so the scheduler needs no secret to call it.
			if (path.StartsWithSegments("/health", StringComparison.OrdinalIgnoreCase) || path.StartsWithSegments("/v1/agent", StringComparison.OrdinalIgnoreCase)
				|| path.Equals("/v1/admin/sweep", StringComparison.OrdinalIgnoreCase))
			{
				await _next(context);
				return;
			}

			// Horde's anonymous auth probe; refusing it keeps every lease tied to a token.
			if (path.Equals("/api/v1/server/auth", StringComparison.OrdinalIgnoreCase))
			{
				context.Response.StatusCode = StatusCodes.Status401Unauthorized;
				return;
			}

			string header = context.Request.Headers.Authorization.ToString();
			Principal principal = header.StartsWith(Scheme, StringComparison.OrdinalIgnoreCase)
				? await tokens.ClassifyAsync(header.Substring(Scheme.Length).Trim(), context.RequestAborted)
				: Principal.None;
			if (principal.Kind == PrincipalKind.None)
			{
				context.Response.StatusCode = StatusCodes.Status401Unauthorized;
				return;
			}

			context.Items[Item] = principal;
			await _next(context);
		}
	}
}
