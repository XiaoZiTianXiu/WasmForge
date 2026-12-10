// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"use strict"

$(async () => {

	const $ldapForm = $('.login-form .ldap-form');

	const clearError = () => $('#login-error').hide();

	const $nameInput = $('input[name=user]', $ldapForm).on('input', clearError);
	const $passwordInput = $('input[name=password]', $ldapForm).on('input', clearError);

	const $oktaForm = $('.login-form .okta-form');

	// Preserve any hash from the URL so it survives the LDAP redirect.
	// The Okta flow bounces through the server, which doesn't pass the hash
	// along — the redirect there is best-effort.
	if (window.location.hash) {
		try {
			sessionStorage.setItem('robomerge_auth_hash', window.location.hash);
		} catch (e) {
			console.warn('Failed to preserve hash on login page:', e);
		}
	}

	const signInMethod = await $.get('/signInMethod');

	if (signInMethod.okta) {
		$oktaForm.show();
		$('html').show();

		// Inline `onclick=` would trip strict CSPs (script-src without
		// unsafe-inline / unsafe-hashes). Bind here instead.
		$('.okta-signin-button', $oktaForm).on('click', () => {
			const urlParams = new URLSearchParams(window.location.search);
			const redirectAfterLogin = urlParams.has("redirect")
				? decodeURIComponent(urlParams.get("redirect"))
				: '/';
			window.location = '/oktaStart?redirect=' + encodeURIComponent(redirectAfterLogin);
		});
	}

	if (signInMethod.ldap) {
		if (!signInMethod.okta) {
			$('html').show();
		}
		$ldapForm.show();
	}

	$ldapForm.on('submit', () => {
		const $submitButton = $('button', $ldapForm).prop('disabled', true).text('Signing in ...');

		const postData = {
			user: $nameInput.val(),
			password: $passwordInput.val()
		};

		$.post('/dologin', postData)
		.then(() => {
			// win! Server set the auth cookie via Set-Cookie on the response.
			clearError();

			// Check to see if we have a redirect request from the website
			var urlParams = new URLSearchParams(window.location.search);
			var redirectString = "/"
			if (urlParams.has("redirect")) {
				redirectString = decodeURIComponent(urlParams.get("redirect"))
			}

			// Retrieve preserved hash from sessionStorage
			let preservedHash = '';
			try {
				const hash = sessionStorage.getItem('robomerge_auth_hash');
				if (hash) {
					preservedHash = hash;
					sessionStorage.removeItem('robomerge_auth_hash');
				}
			} catch (e) {
				console.warn('Failed to retrieve preserved hash:', e);
			}

			window.location = window.origin + redirectString + preservedHash

		}, (xhr, status, error) => {
			// bad luck
			$submitButton.prop('disabled', false).text('Sign in');
			$passwordInput.focus();

			$('#login-error')
			.text(error === 'Unauthorized' ? 'Invalid username or password!' : 'Failed to authenticate, please try later')
			.show();
		});

		return false;
	});
});

