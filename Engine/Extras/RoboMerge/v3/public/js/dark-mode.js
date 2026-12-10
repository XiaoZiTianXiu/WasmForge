// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// dark-mode.js -- Persists a user theme preference in a cookie and applies it to <html>.
//                 Must be loaded in <head> and runs synchronously to avoid a flash of light theme.

(function () {
	const COOKIE_NAME = 'rm_dark_mode';
	const COOKIE_MAX_AGE = 60 * 60 * 24 * 365; // 1 year

	function readCookie(name) {
		const match = document.cookie.match(new RegExp('(?:^|; )' + name + '=([^;]*)'));
		return match ? decodeURIComponent(match[1]) : null;
	}

	function writeCookie(name, value) {
		document.cookie =
			name + '=' + encodeURIComponent(value) +
			'; path=/; max-age=' + COOKIE_MAX_AGE + '; SameSite=Lax';
	}

	function prefersDark() {
		return window.matchMedia && window.matchMedia('(prefers-color-scheme: dark)').matches;
	}

	function currentTheme() {
		const stored = readCookie(COOKIE_NAME);
		if (stored === 'dark' || stored === 'light') {
			return stored;
		}
		return prefersDark() ? 'dark' : 'light';
	}

	function applyTheme(theme) {
		const root = document.documentElement;
		if (theme === 'dark') {
			root.classList.add('dark');
		} else {
			root.classList.remove('dark');
		}
	}

	// Run immediately so the <html> class is set before first paint.
	applyTheme(currentTheme());

	// Public API
	window.RobomergeTheme = {
		get: currentTheme,
		set: function (theme) {
			if (theme !== 'dark' && theme !== 'light') return;
			writeCookie(COOKIE_NAME, theme);
			applyTheme(theme);
			document.dispatchEvent(new CustomEvent('rm-theme-change', { detail: { theme: theme } }));
		},
		toggle: function () {
			const next = currentTheme() === 'dark' ? 'light' : 'dark';
			this.set(next);
			return next;
		}
	};

	// If the user hasn't picked a preference, follow the system as it changes.
	if (window.matchMedia) {
		const mql = window.matchMedia('(prefers-color-scheme: dark)');
		const listener = function () {
			if (!readCookie(COOKIE_NAME)) {
				applyTheme(prefersDark() ? 'dark' : 'light');
			}
		};
		if (mql.addEventListener) {
			mql.addEventListener('change', listener);
		} else if (mql.addListener) {
			mql.addListener(listener);
		}
	}

	// Inject the toggle button next to the help button in the header once boilerplate
	// has rendered it. boilerplate.js fires no event for header creation, so poll
	// briefly via DOMContentLoaded + a short retry loop.
	function injectToggleButton() {
		// Don't double-insert
		if (document.getElementById('darkModeToggle')) return true;

		// Prefer top-right (homepage / most pages); fall back to <header>
		const target = document.getElementById('top-right') || document.querySelector('header');
		if (!target) return false;

		// Slider-switch design matching tools like Horde — track + sliding
		// thumb + adjacent text label. The <button role="switch"> pattern
		// keeps it keyboard-accessible (Enter/Space toggle) and screen
		// readers announce on/off state.
		const btn = document.createElement('button');
		btn.id = 'darkModeToggle';
		btn.type = 'button';
		btn.className = 'dark-mode-switch';
		btn.setAttribute('role', 'switch');
		btn.setAttribute('aria-checked', currentTheme() === 'dark' ? 'true' : 'false');
		btn.setAttribute('aria-label', 'Dark mode');
		btn.title = 'Toggle dark mode';
		btn.innerHTML =
			'<span class="dark-mode-switch-track" aria-hidden="true">' +
				'<span class="dark-mode-switch-thumb"></span>' +
			'</span>' +
			'<span class="dark-mode-switch-label">Dark Mode</span>';
		btn.addEventListener('click', function () {
			const next = window.RobomergeTheme.toggle();
			btn.setAttribute('aria-checked', next === 'dark' ? 'true' : 'false');
		});
		// Keep aria-checked in sync if some other code toggles via the API.
		document.addEventListener('rm-theme-change', function () {
			btn.setAttribute('aria-checked', currentTheme() === 'dark' ? 'true' : 'false');
		});

		// Place at the start of top-right so it sits to the left of the help button.
		if (target.id === 'top-right') {
			target.insertBefore(btn, target.firstChild);
		} else {
			target.appendChild(btn);
		}
		return true;
	}

	function startInjectionLoop() {
		if (injectToggleButton()) return;
		let attempts = 0;
		const timer = setInterval(function () {
			attempts++;
			if (injectToggleButton() || attempts > 40) {
				clearInterval(timer);
			}
		}, 100);
	}

	if (document.readyState === 'loading') {
		document.addEventListener('DOMContentLoaded', startInjectionLoop);
	} else {
		startInjectionLoop();
	}
})();
