// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Saves what a log page is showing to a file on the viewer's machine. Nothing
// goes back to the server: the text is already in the page.

function saveFileTimestamp() {
	const d = new Date();
	const two = n => String(n).padStart(2, '0');
	return d.getFullYear() + two(d.getMonth() + 1) + two(d.getDate()) + '-' + two(d.getHours()) + two(d.getMinutes()) + two(d.getSeconds());
}

function saveTextFile(text, name) {
	const url = URL.createObjectURL(new Blob([text], { type: 'text/plain;charset=utf-8' }));
	const a = document.createElement('a');
	a.href = url;
	a.download = name.replace(/[^\w.-]+/g, '_');
	document.body.appendChild(a);
	a.click();
	a.remove();
	// some browsers read the blob after click() returns
	setTimeout(() => URL.revokeObjectURL(url), 10000);
}

// A button with data-save-from="<element id>" saves that element's text, named
// after data-save-name and the current time.
document.addEventListener('click', e => {
	const button = e.target.closest && e.target.closest('[data-save-from]');
	if (!button) {
		return;
	}
	const source = document.getElementById(button.getAttribute('data-save-from'));
	if (source) {
		saveTextFile(source.textContent, (button.getAttribute('data-save-name') || 'robomerge') + '-' + saveFileTimestamp() + '.log');
	}
});
