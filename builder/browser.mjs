// Check exposed APIs without requesting permissions or touching a device.
// Mobile browsers are outside the desktop setup workflow, including iPadOS
// presenting a desktop user agent. Browser identity is not a security boundary.
export function supportsDeviceApis(browser = navigator) {
  return onDesktop(browser) && typeof browser.requestMIDIAccess === 'function' && typeof browser.usb?.requestDevice === 'function';
}
// The Connect screen (connect.mjs) needs Web Serial alone.
export function supportsSerial(browser = navigator) {
  return onDesktop(browser) && typeof browser.serial?.requestPort === 'function';
}
function onDesktop(browser) {
  const ua = browser.userAgent || '', hints = browser.userAgentData;
  return !(hints?.mobile || hints?.platform === 'Android' || /Android|Mobile|iPhone|iPad|iPod|CriOS/i.test(ua) ||
      (browser.platform === 'MacIntel' && browser.maxTouchPoints > 1));
}
// Which Open-XY this page builds: staging's site is beta.open-xy.com, main's is open-xy.com. Anywhere else, the
// single-file builder included, it is taken for stable.
export const siteChannel = (hostname = globalThis.location?.hostname ?? '') => hostname.startsWith('beta.') ? 'beta' : 'stable';
