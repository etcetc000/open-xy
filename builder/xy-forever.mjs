// trappar/xy-forever 8bcc432c, built from source: not on npm yet (docs/builder.md, XY Forever client).
/*!
xy-forever 0.4.0, https://github.com/trappar/xy-forever/tree/main/clients/ts#readme

MIT License

Copyright (c) 2026 XY Forever contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
// \0rolldown/runtime.js
var __defProp = Object.defineProperty;
var __exportAll = (all, no_symbols) => {
	let target = {};
	for (var name in all) __defProp(target, name, {
		get: all[name],
		enumerable: true
	});
	if (!no_symbols) __defProp(target, Symbol.toStringTag, { value: "Module" });
	return target;
};
// src/depth.ts
var MAX_FOLDERS = 6;
/** The folders below /yaffs2 that a device path sits in (a folder: counting itself); 0 elsewhere (/fat32 has no
* depth rule). */
function foldersOf(path, folder = false) {
	if (path !== "/yaffs2" && !path.startsWith("/yaffs2/")) return 0;
	return path.slice(7).split("/").filter((n) => n !== "").length - (folder ? 0 : 1);
}
/** null when path (a folder: with `below` levels of folders inside it) keeps the rule, else the reason. */
function depthRefusal(path, folder = false, below = 0) {
	if (foldersOf(path, folder) + below <= 6) return null;
	return `${path}${below ? " with the folders inside it" : ""} is more than 6 folders below /yaffs2 (deeper hangs the dev menu's MTP, then Track 5)`;
}
/** Levels of folders inside a device folder (0: none), counting at most `most`. */
async function foldersBelow(listDir, folder, most = 7) {
	let deepest = 0;
	for (const e of await listDir(folder)) if (e.kind === "folder" && most > 0) deepest = Math.max(deepest, 1 + await foldersBelow(listDir, `${folder}/${e.name}`, most - 1));
	return Math.min(deepest, most);
}
// src/v1.ts
var v1_exports = /* @__PURE__ */ __exportAll({
	COMMANDS: () => COMMANDS,
	COMMON_ERRORS: () => COMMON_ERRORS,
	EVENTS: () => EVENTS,
	FrameParser: () => FrameParser,
	GOLDEN: () => GOLDEN,
	HEADER_BYTES: () => 8,
	Hello: () => Hello,
	IDLE_RESET_MS: () => 250,
	MAX_DATA: () => MAX_DATA,
	MAX_FIRMWARE: () => MAX_FIRMWARE,
	MAX_FRAME: () => MAX_FRAME,
	MAX_HELLO: () => 256,
	MAX_LIBRARY: () => 16,
	MAX_LOG_TEXT: () => 200,
	MAX_PACKS: () => 24,
	MAX_PATH: () => 240,
	MAX_PAYLOAD: () => MAX_PAYLOAD,
	MAX_PIPE: () => 4,
	MAX_READ: () => MAX_READ,
	MAX_STAGE: () => MAX_STAGE,
	PUT_CHUNK: () => PUT_CHUNK,
	REPLY: () => 128,
	SETTINGS: () => SETTINGS,
	STATUS: () => STATUS,
	STATUSES: () => STATUSES,
	STREAMS: () => STREAMS,
	TRAILER_BYTES: () => 4,
	TRANSPORT: () => TRANSPORT,
	TYPE: () => TYPE,
	USB_FILTERS: () => USB_FILTERS,
	VALUES: () => VALUES,
	VERSION: () => VERSION,
	codecs: () => codecs,
	crc32: () => crc32,
	decodeBatteryGetReply: () => decodeBatteryGetReply,
	decodeBatteryGetRequest: () => decodeBatteryGetRequest,
	decodeBootInstallReply: () => decodeBootInstallReply,
	decodeBootInstallRequest: () => decodeBootInstallRequest,
	decodeBootRecoveryReply: () => decodeBootRecoveryReply,
	decodeBootRecoveryRequest: () => decodeBootRecoveryRequest,
	decodeBootRestoreStatusReply: () => decodeBootRestoreStatusReply,
	decodeBootRestoreStatusRequest: () => decodeBootRestoreStatusRequest,
	decodeBootUninstallReply: () => decodeBootUninstallReply,
	decodeBootUninstallRequest: () => decodeBootUninstallRequest,
	decodeBootUninstallStartReply: () => decodeBootUninstallStartReply,
	decodeBootUninstallStartRequest: () => decodeBootUninstallStartRequest,
	decodeConfigGetReply: () => decodeConfigGetReply,
	decodeConfigGetRequest: () => decodeConfigGetRequest,
	decodeConfigGetV2Reply: () => decodeConfigGetV2Reply,
	decodeConfigGetV2Request: () => decodeConfigGetV2Request,
	decodeConfigSetReply: () => decodeConfigSetReply,
	decodeConfigSetRequest: () => decodeConfigSetRequest,
	decodeConfigSetV2Reply: () => decodeConfigSetV2Reply,
	decodeConfigSetV2Request: () => decodeConfigSetV2Request,
	decodeConfigStartupReply: () => decodeConfigStartupReply,
	decodeConfigStartupRequest: () => decodeConfigStartupRequest,
	decodeDeviceRebootReply: () => decodeDeviceRebootReply,
	decodeDeviceRebootRequest: () => decodeDeviceRebootRequest,
	decodeDiagMenuLogReply: () => decodeDiagMenuLogReply,
	decodeDiagMenuLogRequest: () => decodeDiagMenuLogRequest,
	decodeFileCopyReply: () => decodeFileCopyReply,
	decodeFileCopyRequest: () => decodeFileCopyRequest,
	decodeFileDeleteReply: () => decodeFileDeleteReply,
	decodeFileDeleteRequest: () => decodeFileDeleteRequest,
	decodeFileHashReply: () => decodeFileHashReply,
	decodeFileHashRequest: () => decodeFileHashRequest,
	decodeFileListReply: () => decodeFileListReply,
	decodeFileListRequest: () => decodeFileListRequest,
	decodeFileMkdirReply: () => decodeFileMkdirReply,
	decodeFileMkdirRequest: () => decodeFileMkdirRequest,
	decodeFileReadReply: () => decodeFileReadReply,
	decodeFileReadRequest: () => decodeFileReadRequest,
	decodeFileReadStreamReply: () => decodeFileReadStreamReply,
	decodeFileReadStreamRequest: () => decodeFileReadStreamRequest,
	decodeFileRenameReply: () => decodeFileRenameReply,
	decodeFileRenameRequest: () => decodeFileRenameRequest,
	decodeFileRmdirReply: () => decodeFileRmdirReply,
	decodeFileRmdirRequest: () => decodeFileRmdirRequest,
	decodeFileWriteBeginReply: () => decodeFileWriteBeginReply,
	decodeFileWriteBeginRequest: () => decodeFileWriteBeginRequest,
	decodeFileWriteDataReply: () => decodeFileWriteDataReply,
	decodeFileWriteDataRequest: () => decodeFileWriteDataRequest,
	decodeFileWriteEndReply: () => decodeFileWriteEndReply,
	decodeFileWriteEndRequest: () => decodeFileWriteEndRequest,
	decodeFileWriteStagedReply: () => decodeFileWriteStagedReply,
	decodeFileWriteStagedRequest: () => decodeFileWriteStagedRequest,
	decodeHelloReply: () => decodeHelloReply,
	decodeHelloRequest: () => decodeHelloRequest,
	decodeJobCancelReply: () => decodeJobCancelReply,
	decodeJobCancelRequest: () => decodeJobCancelRequest,
	decodeJobStatusReply: () => decodeJobStatusReply,
	decodeJobStatusRequest: () => decodeJobStatusRequest,
	decodeLibraryBootReply: () => decodeLibraryBootReply,
	decodeLibraryBootRequest: () => decodeLibraryBootRequest,
	decodeLogEvent: () => decodeLogEvent,
	decodeMenuContinueReply: () => decodeMenuContinueReply,
	decodeMenuContinueRequest: () => decodeMenuContinueRequest,
	decodeMenuConvergeReply: () => decodeMenuConvergeReply,
	decodeMenuConvergeRequest: () => decodeMenuConvergeRequest,
	decodePackageListReply: () => decodePackageListReply,
	decodePackageListRequest: () => decodePackageListRequest,
	decodePackageSessionReply: () => decodePackageSessionReply,
	decodePackageSessionRequest: () => decodePackageSessionRequest,
	decodeProgressEvent: () => decodeProgressEvent,
	decodeReply: () => decodeReply,
	decodeRequest: () => decodeRequest,
	decodeScreenReadReply: () => decodeScreenReadReply,
	decodeScreenReadRequest: () => decodeScreenReadRequest,
	decodeServiceHoldReply: () => decodeServiceHoldReply,
	decodeServiceHoldRequest: () => decodeServiceHoldRequest,
	decodeSettingsGetReply: () => decodeSettingsGetReply,
	decodeSettingsGetRequest: () => decodeSettingsGetRequest,
	decodeSettingsSetReply: () => decodeSettingsSetReply,
	decodeSettingsSetRequest: () => decodeSettingsSetRequest,
	decodeStageBeginReply: () => decodeStageBeginReply,
	decodeStageBeginRequest: () => decodeStageBeginRequest,
	decodeStageDataReply: () => decodeStageDataReply,
	decodeStageDataRequest: () => decodeStageDataRequest,
	decodeStageEndReply: () => decodeStageEndReply,
	decodeStageEndRequest: () => decodeStageEndRequest,
	decodeStateGetReply: () => decodeStateGetReply,
	decodeStateGetRequest: () => decodeStateGetRequest,
	decodeStorageSpaceReply: () => decodeStorageSpaceReply,
	decodeStorageSpaceRequest: () => decodeStorageSpaceRequest,
	decodeTfwCheckReply: () => decodeTfwCheckReply,
	decodeTfwCheckRequest: () => decodeTfwCheckRequest,
	decodeTfwPlanReply: () => decodeTfwPlanReply,
	decodeTfwPlanRequest: () => decodeTfwPlanRequest,
	dev: () => dev,
	encodeBatteryGetReply: () => encodeBatteryGetReply,
	encodeBatteryGetRequest: () => encodeBatteryGetRequest,
	encodeBootInstallReply: () => encodeBootInstallReply,
	encodeBootInstallRequest: () => encodeBootInstallRequest,
	encodeBootRecoveryReply: () => encodeBootRecoveryReply,
	encodeBootRecoveryRequest: () => encodeBootRecoveryRequest,
	encodeBootRestoreStatusReply: () => encodeBootRestoreStatusReply,
	encodeBootRestoreStatusRequest: () => encodeBootRestoreStatusRequest,
	encodeBootUninstallReply: () => encodeBootUninstallReply,
	encodeBootUninstallRequest: () => encodeBootUninstallRequest,
	encodeBootUninstallStartReply: () => encodeBootUninstallStartReply,
	encodeBootUninstallStartRequest: () => encodeBootUninstallStartRequest,
	encodeConfigGetReply: () => encodeConfigGetReply,
	encodeConfigGetRequest: () => encodeConfigGetRequest,
	encodeConfigGetV2Reply: () => encodeConfigGetV2Reply,
	encodeConfigGetV2Request: () => encodeConfigGetV2Request,
	encodeConfigSetReply: () => encodeConfigSetReply,
	encodeConfigSetRequest: () => encodeConfigSetRequest,
	encodeConfigSetV2Reply: () => encodeConfigSetV2Reply,
	encodeConfigSetV2Request: () => encodeConfigSetV2Request,
	encodeConfigStartupReply: () => encodeConfigStartupReply,
	encodeConfigStartupRequest: () => encodeConfigStartupRequest,
	encodeDeviceRebootReply: () => encodeDeviceRebootReply,
	encodeDeviceRebootRequest: () => encodeDeviceRebootRequest,
	encodeDiagMenuLogReply: () => encodeDiagMenuLogReply,
	encodeDiagMenuLogRequest: () => encodeDiagMenuLogRequest,
	encodeFileCopyReply: () => encodeFileCopyReply,
	encodeFileCopyRequest: () => encodeFileCopyRequest,
	encodeFileDeleteReply: () => encodeFileDeleteReply,
	encodeFileDeleteRequest: () => encodeFileDeleteRequest,
	encodeFileHashReply: () => encodeFileHashReply,
	encodeFileHashRequest: () => encodeFileHashRequest,
	encodeFileListReply: () => encodeFileListReply,
	encodeFileListRequest: () => encodeFileListRequest,
	encodeFileMkdirReply: () => encodeFileMkdirReply,
	encodeFileMkdirRequest: () => encodeFileMkdirRequest,
	encodeFileReadReply: () => encodeFileReadReply,
	encodeFileReadRequest: () => encodeFileReadRequest,
	encodeFileReadStreamReply: () => encodeFileReadStreamReply,
	encodeFileReadStreamRequest: () => encodeFileReadStreamRequest,
	encodeFileRenameReply: () => encodeFileRenameReply,
	encodeFileRenameRequest: () => encodeFileRenameRequest,
	encodeFileRmdirReply: () => encodeFileRmdirReply,
	encodeFileRmdirRequest: () => encodeFileRmdirRequest,
	encodeFileWriteBeginReply: () => encodeFileWriteBeginReply,
	encodeFileWriteBeginRequest: () => encodeFileWriteBeginRequest,
	encodeFileWriteDataReply: () => encodeFileWriteDataReply,
	encodeFileWriteDataRequest: () => encodeFileWriteDataRequest,
	encodeFileWriteEndReply: () => encodeFileWriteEndReply,
	encodeFileWriteEndRequest: () => encodeFileWriteEndRequest,
	encodeFileWriteStagedReply: () => encodeFileWriteStagedReply,
	encodeFileWriteStagedRequest: () => encodeFileWriteStagedRequest,
	encodeFrame: () => encodeFrame,
	encodeHelloReply: () => encodeHelloReply,
	encodeHelloRequest: () => encodeHelloRequest,
	encodeJobCancelReply: () => encodeJobCancelReply,
	encodeJobCancelRequest: () => encodeJobCancelRequest,
	encodeJobStatusReply: () => encodeJobStatusReply,
	encodeJobStatusRequest: () => encodeJobStatusRequest,
	encodeLibraryBootReply: () => encodeLibraryBootReply,
	encodeLibraryBootRequest: () => encodeLibraryBootRequest,
	encodeLogEvent: () => encodeLogEvent,
	encodeMenuContinueReply: () => encodeMenuContinueReply,
	encodeMenuContinueRequest: () => encodeMenuContinueRequest,
	encodeMenuConvergeReply: () => encodeMenuConvergeReply,
	encodeMenuConvergeRequest: () => encodeMenuConvergeRequest,
	encodePackageListReply: () => encodePackageListReply,
	encodePackageListRequest: () => encodePackageListRequest,
	encodePackageSessionReply: () => encodePackageSessionReply,
	encodePackageSessionRequest: () => encodePackageSessionRequest,
	encodeProgressEvent: () => encodeProgressEvent,
	encodeReply: () => encodeReply,
	encodeScreenReadReply: () => encodeScreenReadReply,
	encodeScreenReadRequest: () => encodeScreenReadRequest,
	encodeServiceHoldReply: () => encodeServiceHoldReply,
	encodeServiceHoldRequest: () => encodeServiceHoldRequest,
	encodeSettingsGetReply: () => encodeSettingsGetReply,
	encodeSettingsGetRequest: () => encodeSettingsGetRequest,
	encodeSettingsSetReply: () => encodeSettingsSetReply,
	encodeSettingsSetRequest: () => encodeSettingsSetRequest,
	encodeStageBeginReply: () => encodeStageBeginReply,
	encodeStageBeginRequest: () => encodeStageBeginRequest,
	encodeStageDataReply: () => encodeStageDataReply,
	encodeStageDataRequest: () => encodeStageDataRequest,
	encodeStageEndReply: () => encodeStageEndReply,
	encodeStageEndRequest: () => encodeStageEndRequest,
	encodeStateGetReply: () => encodeStateGetReply,
	encodeStateGetRequest: () => encodeStateGetRequest,
	encodeStorageSpaceReply: () => encodeStorageSpaceReply,
	encodeStorageSpaceRequest: () => encodeStorageSpaceRequest,
	encodeTfwCheckReply: () => encodeTfwCheckReply,
	encodeTfwCheckRequest: () => encodeTfwCheckRequest,
	encodeTfwPlanReply: () => encodeTfwPlanReply,
	encodeTfwPlanRequest: () => encodeTfwPlanRequest,
	events: () => events,
	fromHex: () => fromHex,
	pack: () => pack,
	parseHello: () => parseHello,
	statusName: () => statusName,
	toHex: () => toHex,
	u32: () => u32,
	unpack: () => unpack
});
var VERSION = "1.59";
/** largest payload in either direction; a frame announcing more is treated as noise */
var MAX_PAYLOAD = 4160;
/** largest file or image data in one reply */
var MAX_DATA = 4096;
/** largest length of a ranged file.read, and the most data screen.read returns per reply */
var MAX_READ = 1024;
/** data bytes per stage.data and file.write_data request that tools should send when hello has no pipe above 1: the stock serial's USB receive buffer holds 2048 bytes, and a 4 KiB frame overflowed it (no reply) */
var PUT_CHUNK = 1024;
/** largest staged image (7 MiB) */
var MAX_STAGE = 7340032;
/** largest os.ldr a tool adds to the firmware library (7 MiB, as max_stage): below what the device's file boot reads (target/boot/file_boot.cpp read_image, under 0x7e0000 bytes less one sector), so it also stays clear of B's reboot-marker page at the top of that staging; images this large are not tested on the device */
var MAX_FIRMWARE = 7340032;
/** most sound packs on the device, on, off or in the inbox (since 1.49 firmware .tfw files have their own library limit): past it the boot plan refuses every pack change and starts no firmware, so adding one is refused at this many */
var MAX_PACKS = 24;
var MAX_FRAME = 4172;
/** Transport facts (docs/protocol/transport.md, Transport). How a tool reaches the protocol. verified is true for facts read from device sessions or the code, false for facts nobody has checked yet. */
var TRANSPORT = {
	usbVendorId: {
		value: 9063,
		verified: true,
		doc: "teenage engineering: the stock serial identity (`scripts/device/usb_timeline.py`), used as fallback when a boot-time check fails"
	},
	usbProductId: {
		value: 33,
		verified: true,
		doc: "the stock OS uses the same id with no serial interface (MTP, vendor class 0xFF; another mode is 0x8021, class 0x01), so a filter on both ids finds only XY Forever's service on the stock identity; a tool must accept this pair and `product_usb_ids`"
	},
	productUsbIds: {
		value: [9063, 33],
		verified: true,
		doc: "the composite (this CDC serial interface, MTP on interface 2) uses 2367:0021 (xyf_build.py MTP_USB_IDS); its device class 0xEF (IAD) distinguishes it from stock OS MTP and the stock serial fallback. XY Forever keeps this pair for good"
	},
	usbProduct: {
		value: "OP-XY (XY Forever)",
		verified: true,
		doc: "the composite's product string (2026-11-23; macOS ioreg shows `OP_XY _XY Forever_`); the stock serial fallback and the stock recovery menu say `OP-XY Boot`; informational: filter on the ids"
	},
	interfaceClasses: {
		value: [2, 10],
		verified: true,
		doc: "USB CDC: communications (0x02) and data (0x0A); on macOS the port is `/dev/cu.usbmodem*`"
	},
	stream: {
		value: "frames",
		verified: true,
		doc: "the CDC data interface carries exactly the frame stream described here, in both directions, with no other framing; the simulator's TCP port carries the same bytes"
	},
	lineSettings: {
		value: "ignored",
		verified: true,
		doc: "baud rate, parity, stop bits and flow control do not matter (an API that needs a baud rate may pass any); open the port raw (no echo, no line editing)"
	},
	controlLines: {
		value: "unknown",
		verified: false,
		doc: "whether the device needs DTR or RTS set: `uv run xyf-host` leaves them as macOS sets them on open"
	},
	usbSerialNumber: {
		value: "per unit",
		verified: true,
		doc: "the OP-XY's own serial (the stock metadata's `serial`, 8 characters), which the stock USB stack sends in every mode, XY Forever's included (2026-11-23), and MTP's DeviceInfo repeats; never assume a value. Vendor id, product id and serial match in every mode, the product strings do not. Chrome keeps a Web Serial or WebUSB permission only for a device with a serial; on macOS (2026-11-23) one grant per API covers the OP-XY in every mode and across power cycles: Web Serial's one remembered port is also the stock recovery menu's `OP-XY Boot` port, which does not speak this protocol; on Windows 11 in Chrome (2026-12-20) Windows bound a serial port to the menu's composite (CDC interfaces 0-1 plus MTP interface 2), Web Serial worked and the port chooser listed one OP-XY entry; not checked: whether a reload reconnects by itself, or whether the grant carries over to the recovery menu's port ([USB identity](../hardware/usb-identity.md))"
	},
	simulatorPort: {
		value: 7341,
		verified: true,
		doc: "default TCP port of the device simulator (`uv run -m xyf_dev.sim`, 127.0.0.1 only; its control port is a separate setting, 7342 by default), one client at a time"
	},
	stockOsLdrSha256: {
		value: "60358afdaa9b58ed40411602f6d5d4e1e3e02553ff2da7e25038e71dd002b52f",
		verified: true,
		doc: "SHA-256 of the stock OP-XY 1.2.1 `os.ldr`, the only image `boot.write_stock` and the host installers accept (`pins/stock.json` pins the same hash; a test keeps them equal)"
	}
};
/** The USB ids XY Forever's service may have, in the shape Web Serial's requestPort filters take: the
* composite of product builds 188 to 189-001 (pid.codes' test pair), then the stock pair: the composite
* from 189-002 (`product_usb_ids`) and the serial identity every build falls back to. Accept both. */
var USB_FILTERS = [{
	usbVendorId: 4617,
	usbProductId: 1
}, {
	usbVendorId: 9063,
	usbProductId: 33
}];
var STATUS = {
	ok: 0,
	bad_request: 1,
	unsupported: 2,
	state: 3,
	range: 4,
	crc: 5,
	sha: 6,
	storage: 7,
	not_found: 8,
	too_large: 9,
	image: 10,
	install: 11,
	link: 12,
	identity: 13,
	refused: 14,
	busy: 15,
	cancelled: 16,
	no_content: 17,
	started: 18,
	declined: 19,
	waiting: 20,
	serial_off: 21,
	booting: 22,
	not_ready: 23,
	install_again: 24,
	uninstall_again: 25
};
var STATUSES = [
	{
		code: 0,
		name: "ok",
		class: "ok",
		since: "1.0",
		doc: "done"
	},
	{
		code: 1,
		name: "bad_request",
		class: "request",
		since: "1.0",
		doc: "malformed request: wrong length, a value out of its allowed set, an invalid path or id"
	},
	{
		code: 2,
		name: "unsupported",
		class: "support",
		since: "1.0",
		doc: "this build does not answer this type (named `unknown` before 1.1)"
	},
	{
		code: 3,
		name: "state",
		class: "order",
		since: "1.0",
		doc: "wrong order: no `hello` yet, nothing staged, staging incomplete; the same request will not succeed until something else changes"
	},
	{
		code: 4,
		name: "range",
		class: "request",
		since: "1.0",
		doc: "an offset or address outside what the command allows"
	},
	{
		code: 5,
		name: "crc",
		class: "content",
		since: "1.0",
		doc: "a CRC-32 differs (staged data, or a written file read back)"
	},
	{
		code: 6,
		name: "sha",
		class: "content",
		since: "1.0",
		doc: "a SHA-256 differs (staged data or the confirmation token)"
	},
	{
		code: 7,
		name: "storage",
		class: "device",
		since: "1.0",
		doc: "a file-system call on the device failed"
	},
	{
		code: 8,
		name: "not_found",
		class: "device",
		since: "1.0",
		doc: "no such file"
	},
	{
		code: 9,
		name: "too_large",
		class: "request",
		since: "1.0",
		doc: "a size above its limit (staging capacity, boot partition, whole-file read)"
	},
	{
		code: 10,
		name: "image",
		class: "content",
		since: "1.0",
		doc: "the staged image is not acceptable for this install"
	},
	{
		code: 11,
		name: "install",
		class: "device",
		since: "1.0",
		doc: "the boot-partition write or its read-back check failed"
	},
	{
		code: 12,
		name: "link",
		class: "device",
		since: "1.0",
		doc: "processor A did not answer a request processor B passed on to it within its bound, or did not answer as XY Forever (B asks before it sends a change; 1.17: also before closing a write window left by an unanswered request); once the link is lost every command that needs A answers `link` at once and B stays at its menu until a power cycle"
	},
	{
		code: 13,
		name: "identity",
		class: "device",
		since: "1.0",
		doc: "stock code in the device's memory differs from the checked bootloader image; the command did not run"
	},
	{
		code: 14,
		name: "refused",
		class: "policy",
		since: "1.1",
		doc: "well formed, but forbidden by the device's safety policy (a path the file engine refuses, or, for a change, outside the write area: since 1.13 all of `/yaffs2/` except `/yaffs2/bootloader.dev` and `/yaffs2/upgrade` with all below it; since 1.16 also a folder made, or a file written, copied or moved, more than 6 folders below `/yaffs2`, the stock dev-menu MTP's limit: docs/SAFETY.md; all of `/fat32/` is writable too, with no depth rule, but a rename between `/yaffs2` and `/fat32` is refused)"
	},
	{
		code: 15,
		name: "busy",
		class: "job",
		since: "1.10",
		doc: "the OP-XY is busy (the rule `busy`: a job, a file hash, the write window closing after a write); nothing was done: retry later"
	},
	{
		code: 16,
		name: "cancelled",
		class: "job",
		since: "1.1",
		doc: "the job was cancelled (not sent by any command yet)"
	},
	{
		code: 17,
		name: "no_content",
		class: "order",
		since: "1.10",
		doc: "the library entry's content is not installed in `/yaffs2/content/` (any entry while another one's content is installed): it is listed but does not boot as it is; pick it as startup to install its content. Added during 1.10 without a version bump: a build that reports 1.10 to 1.16 may answer another status for such an entry; every 1.17 build sends this one"
	},
	{
		code: 18,
		name: "started",
		class: "job",
		since: "1.10",
		doc: "the request started a job (`config.startup` with `prepare`: the content switch); follow it with `job.status`, whose end is the request's result"
	},
	{
		code: 19,
		name: "declined",
		class: "policy",
		since: "1.11",
		doc: "not allowed: the user answered Don't allow (Ask before USB control, `hello` `trust`); nothing was done (sent since 1.23)"
	},
	{
		code: 20,
		name: "waiting",
		class: "policy",
		since: "1.23",
		doc: "the device asks the user to allow this computer (no time limit); nothing done: show \"Allow on your OP-XY\", retry"
	},
	{
		code: 21,
		name: "serial_off",
		class: "policy",
		since: "1.25",
		doc: "serial is off: USB mode on the OP-XY is MTP (Settings, `hello` `serial`); nothing was done. Show \"Serial is off on your OP-XY\" and where to turn it on: Settings > USB > USB mode, MTP + serial"
	},
	{
		code: 22,
		name: "booting",
		class: "policy",
		since: "1.42",
		doc: "the OP-XY is booting: from the boot's key on the device (or a boot plan's start) to the OS, nothing new is taken; nothing was done, and it will not be: answered at once. Show that the change was not made"
	},
	{
		code: 23,
		name: "not_ready",
		class: "policy",
		since: "1.47",
		doc: "the OP-XY is starting: it has not read its settings yet (a slow storage start or a repair), so it does not know whether to ask before USB control; nothing was done: send it again"
	},
	{
		code: 24,
		name: "install_again",
		class: "order",
		since: "1.55",
		doc: "no whole XY Forever or OS is on the flash: an install failed after the version before was gone. The menu runs on from memory and nothing may restart it. Show \"Install failed: do not turn off, install again.\"; an install or uninstall that checks ends it"
	},
	{
		code: 25,
		name: "uninstall_again",
		class: "order",
		since: "1.55",
		doc: "as `install_again`, after an uninstall: \"Uninstall failed: do not turn off, uninstall again.\" (also that uninstall's `job.status` code)"
	}
];
/** A status code's name; an unknown code (a newer device) is shown by number and is a failure. */
function statusName(code) {
	return STATUSES[code]?.name ?? `status_${code}`;
}
/** Statuses any command but those excepted can get, as the status alone. */
var COMMON_ERRORS = [
	{
		status: "state",
		except: ["hello"],
		doc: "the device has not answered a `hello` since it started; nothing was done"
	},
	{
		status: "unsupported",
		except: ["hello"],
		doc: "this build does not answer the type (it is not in `cmds`)"
	},
	{
		status: "busy",
		except: ["hello"],
		doc: "the OP-XY is busy: every command whose `while_busy` does not answer gets it (the rule `busy`; 1.48: one rule for every kind of work, `service.hold` included, `settings.get` and `menu.converge`'s report answered); `job.status` says which job"
	},
	{
		status: "waiting",
		except: ["hello"],
		doc: "1.23: the device asks (`trust`); send it again"
	},
	{
		status: "declined",
		except: ["hello"],
		doc: "1.23: not allowed until unplugged or restarted"
	},
	{
		status: "serial_off",
		except: ["hello"],
		doc: "1.25: USB mode is MTP (`serial`); answered at once"
	},
	{
		status: "booting",
		except: [
			"hello",
			"diag.status",
			"diag.menu_log",
			"screen.read",
			"job.status",
			"job.cancel",
			"battery.get",
			"settings.get"
		],
		doc: "1.42: from a boot's start on the device to the OS (`busy` before 1.42), from a trusted computer, for every command whose `while_busy` does not answer (the rule `busy`; 1.48: `menu.converge` answers only its report; the test-only diagnostics answer too) (an untrusted one gets it for all); MTP answers `Device_Busy`"
	},
	{
		status: "not_ready",
		except: ["hello"],
		doc: "1.47: the settings are not read yet, before any other check but `state`, `serial_off` and `booting`; answered at once, nothing asked: send it again"
	}
];
/** What a field's values mean: `command.request.field` or `command.reply.field` -> value -> meaning. */
var VALUES = {
	"file.list.reply.more": {
		0: "the folder ends in this page",
		1: "ask again with skip + count"
	},
	"file.copy.reply.partial": {
		0: "no partial target left",
		1: "a partial target may remain"
	},
	"file.read_stream.request.masked": {
		0: "the file's bytes as they are",
		1: "masked: no byte of `data` is 0xFF"
	},
	"device.reboot.request.target": {
		0: "the XY Forever menu with USB",
		1: "the startup firmware (OS)",
		2: "the XY Forever menu with USB"
	},
	"menu.continue.request.mode": {
		0: "boot the startup firmware",
		1: "dry run: the whole boot path without starting the OS, then back to the menu"
	},
	"service.hold.request.on": {
		0: "off",
		1: "on"
	},
	"menu.converge.request.mode": {
		0: "report the sequence's state only",
		1: "converge to the saved inputs, then boot the startup firmware (as m4 in the menu)",
		2: "boot library entry `id` once with its own content: its content switch, then the boot; the saved inputs, the startup firmware and the fingerprint stay. Since 1.59, `xyf-dev` with `loader` `yes` in its manifest starts with `/yaffs2/xy-forever/open-xy-test`, when it is there, in the place of `/yaffs2/open-xy`; the next start of the menu or of the startup firmware puts that back, with the numbers the test added to `state.json`",
		3: "save base id with its content, staying in the menu for verification; settings stay as they are (since 1.41)",
		4: "unpack the queued firmware `id` now, as the next start would, staying in the menu; the first one saves the factory files before it (about 20 s); `state` for OP-XY 1.2.1, and from builds that leave the first one to the next start: that does those (since 1.54)"
	},
	"menu.converge.reply.state": {
		0: "idle: no sequence runs (the last one, if any, booted or ended with a note)",
		1: "running on the menu's progress screen",
		2: "the last sequence ended without booting: `reason`",
		3: "booting: the menu closes on its next pass and USB goes away"
	},
	"settings.get.reply.saving": {
		0: "saved: the fields are what `settings.json` holds",
		1: "a change waits for its quiet moment (1 s after the last) or is being written (a failed write is tried again: three writes in all)",
		2: "its writes failed: the next change, or leaving the Settings pages, writes it again"
	},
	"settings.set.request.setting": {
		0: "power_on",
		1: "usb",
		2: "confirm",
		3: "saver",
		4: "workspaces"
	},
	"config.startup.request.prepare": {
		0: "save the pick only: the next start does the rest",
		1: "pick it and get it ready now: its content is installed at once, still at the menu, so the next start boots straight in"
	},
	"tfw.plan.request.mode": {
		0: "read the plan",
		1: "make it from the staged head and tail",
		2: "as 1, for the same firmware in the library: only the parts that bring back its missing or damaged stored files (since 1.56)"
	},
	"tfw.check.reply.verdict": {
		0: "pass",
		1: "fail"
	},
	"tfw.check.reply.reason": {
		0: "pass",
		1: "a read failed",
		2: "not a package, or its sizes differ from the file",
		3: "an AES key index other than 0",
		4: "the device's one-time-programmable memory gave no key",
		5: "the device's public key is not on the curve",
		6: "the signature does not verify",
		7: "the device's key does not decrypt the package",
		8: "the decrypted ZIP directory is malformed"
	},
	"job.status.reply.phase": {
		0: "idle",
		1: "inputs",
		2: "link",
		3: "patch",
		4: "content",
		5: "write",
		6: "verify",
		7: "finish",
		8: "done",
		9: "failed",
		10: "cancelled"
	},
	"job.status.reply.error": {
		0: "none",
		1: "argument",
		2: "path",
		3: "region",
		4: "open",
		5: "read",
		6: "truncated",
		7: "size",
		8: "list",
		9: "unlisted",
		10: "sha256",
		11: "info",
		12: "base",
		13: "linker",
		14: "patch",
		15: "content",
		16: "write",
		17: "rename",
		18: "verify",
		19: "cancelled",
		20: "image",
		21: "link",
		22: "catalog"
	},
	"job.status.reply.debris": {
		0: "nothing left behind",
		1: "a failed job's files or folders may remain in its output folder"
	},
	"job.cancel.reply.debris": {
		0: "nothing left behind",
		1: "files or folders may remain in its output folder"
	},
	"storage.space.request.storage": {
		0: "system storage (/yaffs2)",
		1: "user storage (/fat32)"
	},
	"config.get.reply.saving": {
		0: "saved: the fields are what the next start uses",
		1: "a change waits for its quiet moment or is being written (a failed write is tried again: three writes in all)",
		2: "its writes failed: the next change writes it again"
	},
	"battery.get.reply.direction": {
		0: "the OP-XY takes power over USB-C, or has no cable",
		1: "the OP-XY powers the computer and empties its battery"
	}
};
var TYPE = {
	"hello": 1,
	"diag.status": 2,
	"file.read": 3,
	"screen.read": 4,
	"stage.begin": 16,
	"stage.data": 17,
	"stage.end": 18,
	"file.write_staged": 19,
	"file.list": 20,
	"file.delete": 21,
	"file.rmdir": 22,
	"file.mkdir": 23,
	"file.rename": 24,
	"file.copy": 25,
	"file.write_begin": 26,
	"file.write_data": 27,
	"file.write_end": 28,
	"file.hash": 29,
	"file.read_stream": 30,
	"boot.install": 32,
	"boot.uninstall": 33,
	"boot.uninstall_start": 34,
	"boot.recovery": 35,
	"boot.restore_status": 36,
	"device.reboot": 48,
	"menu.continue": 49,
	"service.hold": 50,
	"menu.converge": 53,
	"settings.get": 54,
	"settings.set": 55,
	"config.startup": 56,
	"tfw.plan": 57,
	"tfw.check": 65,
	"library.boot": 67,
	"job.status": 69,
	"job.cancel": 70,
	"package.session": 71,
	"package.list": 73,
	"state.get": 74,
	"storage.space": 75,
	"config.get": 77,
	"config.get_v2": 77,
	"config.set": 78,
	"config.set_v2": 78,
	"battery.get": 82,
	"diag.menu_log": 101,
	"log": 208,
	"progress": 209
};
var textEncoder = new TextEncoder();
var utf8Decoder = new TextDecoder("utf-8", { fatal: true });
function u32(bytes, at) {
	return (bytes[at] | bytes[at + 1] << 8 | bytes[at + 2] << 16 | bytes[at + 3] << 24) >>> 0;
}
function putUint(out, at, value, size) {
	for (let i = 0; i < size; i++) out[at + i] = Math.floor(value / 2 ** (8 * i)) & 255;
}
function encodeText(f, text) {
	let out;
	if (f.encoding === "ascii") {
		out = new Uint8Array(text.length);
		for (let i = 0; i < text.length; i++) {
			const c = text.charCodeAt(i);
			if (c > 127) throw new RangeError(`${f.name}: not ASCII`);
			out[i] = c;
		}
	} else out = textEncoder.encode(text);
	if (out.includes(0)) throw new RangeError(`${f.name}: NUL in text`);
	return out;
}
function decodeText(f, bytes) {
	if (f.encoding !== "ascii") return utf8Decoder.decode(bytes);
	let text = "";
	for (const b of bytes) {
		if (b > 127) throw new RangeError(`${f.name}: not ASCII`);
		text += String.fromCharCode(b);
	}
	return text;
}
function concat$1(parts) {
	const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
	let at = 0;
	for (const p of parts) {
		out.set(p, at);
		at += p.length;
	}
	return out;
}
/** Payload of a layout (a reply's status word is not in it). Optional fields: all given or none. */
function pack(layout, values) {
	const optional = layout.fields.filter((f) => f.optional);
	const given = optional.filter((f) => values[f.name] !== void 0).length;
	if (given !== 0 && given !== optional.length) throw new TypeError(`optional fields are all given or none: ${optional.map((f) => f.name).join(", ")}`);
	const parts = [];
	for (const f of layout.fields) {
		if (f.optional && given === 0) break;
		const value = values[f.name];
		if (value === void 0) throw new TypeError(`${f.name}: missing`);
		let part;
		if (f.type === "u8" || f.type === "u16" || f.type === "u32") {
			const size = f.bytes;
			if (typeof value !== "number" || !Number.isInteger(value) || value < 0 || value >= 2 ** (8 * size)) throw new RangeError(`${f.name}: not a ${f.type}`);
			part = new Uint8Array(size);
			putUint(part, 0, value, size);
		} else if (f.type === "cstr" || f.type === "text") {
			if (typeof value !== "string") throw new TypeError(`${f.name}: not a string`);
			const text = encodeText(f, value);
			part = f.type === "cstr" ? concat$1([text, /* @__PURE__ */ new Uint8Array(1)]) : text;
		} else {
			if (!(value instanceof Uint8Array)) throw new TypeError(`${f.name}: not a Uint8Array`);
			if (f.type === "bytes" && value.length !== f.bytes) throw new RangeError(`${f.name}: ${value.length} bytes, not ${f.bytes}`);
			part = value;
		}
		if (f.maxBytes !== null && part.length > f.maxBytes) throw new RangeError(`${f.name}: above ${f.maxBytes} bytes`);
		parts.push(part);
	}
	const out = concat$1(parts);
	if (out.length > 4160) throw new RangeError("payload above max_payload");
	return out;
}
/** Fields of a payload (the inverse of pack). exact: a request; replies and events ignore bytes after the known fields. */
function unpack(layout, payload, exact) {
	const values = {};
	let at = 0;
	let optional = false;
	for (const f of layout.fields) {
		if (f.optional && !optional) {
			if (at === payload.length) break;
			optional = true;
		}
		if (f.type === "cstr") {
			const end = payload.indexOf(0, at);
			if (end < 0) throw new RangeError(`${f.name}: no NUL`);
			values[f.name] = decodeText(f, payload.subarray(at, end));
			at = end + 1;
		} else if (f.type === "text" || f.type === "rest") {
			const rest = payload.slice(at);
			values[f.name] = f.type === "text" ? decodeText(f, rest) : rest;
			at = payload.length;
		} else {
			const size = f.bytes;
			if (at + size > payload.length) throw new RangeError(`${f.name}: payload too short`);
			if (f.type === "bytes") values[f.name] = payload.slice(at, at + size);
			else {
				let v = 0;
				for (let i = size - 1; i >= 0; i--) v = v * 256 + payload[at + i];
				values[f.name] = v;
			}
			at += size;
		}
	}
	if (exact && at !== payload.length) throw new RangeError(`${payload.length - at} bytes after the last field`);
	return values;
}
function errorLayout(reply) {
	if (reply.onError === "status") return null;
	if (reply.onError === "full") return reply;
	const named = reply.onError;
	return {
		size: reply.size,
		fields: reply.fields.filter((f) => named.includes(f.name))
	};
}
/** A reply payload (status first) to a command. */
function decodeReply(command, payload) {
	if (payload.length < 4) throw new RangeError("reply without a status");
	const status = u32(payload, 0);
	const body = payload.subarray(4);
	if (status === 0) return {
		ok: true,
		status: 0,
		fields: unpack(command.reply, body, false)
	};
	const layout = errorLayout(command.reply);
	return {
		ok: false,
		status,
		fields: layout && body.length ? unpack(layout, body, false) : null
	};
}
/** A reply payload: the status, then every field (ok), the on_error fields, or nothing (fields null). */
function encodeReply(command, reply) {
	const head = /* @__PURE__ */ new Uint8Array(4);
	putUint(head, 0, reply.status, 4);
	const layout = reply.status === 0 ? command.reply : errorLayout(command.reply);
	if (reply.fields === null || layout === null) {
		if (reply.status === 0 && command.reply.fields.length) throw new TypeError(`${command.name}: an ok reply has fields`);
		return head;
	}
	return concat$1([head, pack(layout, reply.fields)]);
}
function decodeRequest(command, payload) {
	return command.request.ignored ? {} : unpack(command.request, payload, true);
}
var CRC_TABLE = (() => {
	const table = /* @__PURE__ */ new Uint32Array(1024);
	for (let n = 0; n < 256; n++) {
		let c = n;
		for (let k = 0; k < 8; k++) c = c & 1 ? 3988292384 ^ c >>> 1 : c >>> 1;
		table[n] = c >>> 0;
	}
	for (let i = 256; i < table.length; i++) {
		const c = table[i - 256];
		table[i] = table[c & 255] ^ c >>> 8;
	}
	return table;
})();
/** zlib CRC-32 (as Python's zlib.crc32); pass the previous value to continue over more bytes. */
function crc32(data, crc = 0) {
	let c = ~crc >>> 0;
	let i = 0;
	for (; i + 4 <= data.length; i += 4) {
		c ^= u32(data, i);
		c = CRC_TABLE[768 + (c & 255)] ^ CRC_TABLE[512 + (c >>> 8 & 255)] ^ CRC_TABLE[256 + (c >>> 16 & 255)] ^ CRC_TABLE[c >>> 24];
	}
	for (; i < data.length; i++) c = CRC_TABLE[(c ^ data[i]) & 255] ^ c >>> 8;
	return ~c >>> 0;
}
/** One whole frame: magic, type, seq, length, payload, CRC-32. */
function encodeFrame(type, seq, payload = /* @__PURE__ */ new Uint8Array(0)) {
	if (payload.length > 4160) throw new RangeError("payload above max_payload");
	const out = new Uint8Array(8 + payload.length + 4);
	out[0] = 88;
	out[1] = 70;
	out[2] = type & 255;
	out[3] = seq & 255;
	putUint(out, 4, payload.length, 4);
	out.set(payload, 8);
	putUint(out, 8 + payload.length, crc32(out.subarray(0, 8 + payload.length)), 4);
	return out;
}
/**
* Incremental decoder with resynchronisation, the algorithm of the device and of
* clients/python/src/xy_forever/usb_proto.py: a wrong magic, a length above
* max_payload or a CRC mismatch drops one byte and rescans. Feed it whatever a read returns;
* call reset() after a reply timeout so a late reply is not mistaken for the next one.
*/
var FrameParser = class {
	/** Bytes skipped while resynchronising. */
	dropped = 0;
	/** Frames rejected by their CRC. */
	badCrc = 0;
	buffer = new Uint8Array(MAX_FRAME);
	have = 0;
	/** Every complete, CRC-valid frame the data finishes, in order. */
	feed(data) {
		const frames = [];
		for (let at = 0; at < data.length;) {
			const end = this.have < 8 ? 8 : 8 + u32(this.buffer, 4) + 4;
			const take = Math.min(data.length - at, end - this.have);
			this.buffer.set(data.subarray(at, at + take), this.have);
			this.have += take;
			at += take;
			for (let frame = this.settle(); frame; frame = this.settle()) frames.push(frame);
		}
		return frames;
	}
	/** Drop a partial frame. */
	reset() {
		this.have = 0;
	}
	drop(n) {
		this.buffer.copyWithin(0, n, this.have);
		this.have -= n;
	}
	settle() {
		const b = this.buffer;
		for (;;) {
			if (this.have >= 1 && b[0] !== 88) {
				this.drop(1);
				this.dropped++;
				continue;
			}
			if (this.have >= 2 && b[1] !== 70) {
				this.drop(1);
				this.dropped++;
				continue;
			}
			if (this.have < 8) return null;
			const length = u32(b, 4);
			if (length > 4160) {
				this.drop(1);
				this.dropped++;
				continue;
			}
			const total = 8 + length + 4;
			if (this.have < total) return null;
			if (u32(b, total - 4) === crc32(b.subarray(0, total - 4))) {
				const frame = {
					type: b[2],
					seq: b[3],
					payload: b.slice(8, total - 4)
				};
				this.drop(total);
				return frame;
			}
			this.badCrc++;
			this.drop(1);
		}
	}
};
/**
* A hello reply's text. A device without a valid `cmds` (a build before the first release) answers nothing a client
* sends: XY Forever has to be updated.
*/
var Hello = class {
	text;
	keys;
	/** Protocol version, `MAJOR.MINOR` (`1` without one). */
	proto;
	major;
	/** The `cmds` bitmap (bit t set: type t answered), null without a valid one. */
	cmds;
	constructor(text) {
		this.text = text;
		const keys = {};
		for (const item of text.split(";")) {
			const at = item.indexOf("=");
			if (at >= 0) keys[item.slice(0, at)] = item.slice(at + 1);
		}
		this.keys = keys;
		this.proto = keys["proto"] ?? "1";
		this.major = this.proto.split(".")[0] ?? "";
		const cmds = keys["cmds"] ?? "";
		this.cmds = /^[0-9a-f]{32}$/.test(cmds) ? BigInt("0x" + cmds) : null;
	}
	/** Whether this build answers request type `type`. */
	answers(type) {
		return this.cmds !== null && (this.cmds >> BigInt(type) & BigInt(1)) === BigInt(1);
	}
	/**
	* Requests a tool may keep in flight for file.read_stream and file.write_data (`pipe`), and with
	* more than 1 their pieces take MAX_DATA bytes.
	*/
	get pipe() {
		const value = Number(/^[0-9]+$/.test(this.keys["pipe"] ?? "") ? this.keys["pipe"] : "1");
		return value > 0 ? Math.min(value, 4) : 1;
	}
};
function parseHello(text) {
	return new Hello(text);
}
function fromHex(hex) {
	if (!/^([0-9a-f]{2})*$/.test(hex)) throw new RangeError("not lowercase hex");
	const out = new Uint8Array(hex.length / 2);
	for (let i = 0; i < out.length; i++) out[i] = parseInt(hex.slice(2 * i, 2 * i + 2), 16);
	return out;
}
function toHex(bytes) {
	let hex = "";
	for (const b of bytes) hex += b.toString(16).padStart(2, "0");
	return hex;
}
var COMMANDS = {
	"hello": {
		type: 1,
		name: "hello",
		class: "core",
		since: "1.1",
		summary: "greet the device; required before any other command",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: [],
		request: {
			size: [0, 0],
			ignored: true,
			fields: []
		},
		reply: {
			size: [1, 256],
			onError: "status",
			extensible: false,
			fields: [{
				name: "info",
				type: "text",
				bytes: null,
				optional: false,
				encoding: "ascii",
				maxBytes: 256,
				range: null
			}]
		}
	},
	"diag.status": {
		type: 2,
		name: "diag.status",
		class: "dev",
		since: "1.0",
		summary: "device counters as tagged binary blocks",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: [],
		request: {
			size: [0, 0],
			ignored: true,
			fields: []
		},
		reply: {
			size: [0, 4092],
			onError: "status",
			extensible: false,
			fields: [{
				name: "blocks",
				type: "rest",
				bytes: null,
				optional: false,
				encoding: null,
				maxBytes: 4092,
				range: null
			}]
		}
	},
	"file.read": {
		type: 3,
		name: "file.read",
		class: "product",
		since: "1.0",
		summary: "read a file, whole (at most 4096 bytes) or a range",
		switch: null,
		switchOptional: null,
		timeoutMs: 15e3,
		destructive: false,
		errors: [
			"bad_request",
			"refused",
			"link",
			"storage",
			"not_found",
			"range",
			"too_large"
		],
		request: {
			size: [10, 248],
			ignored: false,
			fields: [
				{
					name: "path",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "utf-8",
					maxBytes: 240,
					range: null
				},
				{
					name: "offset",
					type: "u32",
					bytes: 4,
					optional: true,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "length",
					type: "u32",
					bytes: 4,
					optional: true,
					encoding: null,
					maxBytes: null,
					range: [1, 1024]
				}
			]
		},
		reply: {
			size: [0, 4096],
			onError: "status",
			extensible: false,
			fields: [{
				name: "data",
				type: "rest",
				bytes: null,
				optional: false,
				encoding: null,
				maxBytes: 4096,
				range: null
			}]
		}
	},
	"screen.read": {
		type: 4,
		name: "screen.read",
		class: "product",
		since: "1.0",
		summary: "read part of the display framebuffer (screenshot)",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: ["range"],
		request: {
			size: [4, 4],
			ignored: false,
			fields: [{
				name: "offset",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: [0, 245759]
			}]
		},
		reply: {
			size: [5, 1028],
			onError: ["framebuffer"],
			extensible: false,
			fields: [{
				name: "framebuffer",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}, {
				name: "pixels",
				type: "rest",
				bytes: null,
				optional: false,
				encoding: null,
				maxBytes: 1024,
				range: null
			}]
		}
	},
	"stage.begin": {
		type: 16,
		name: "stage.begin",
		class: "product",
		since: "1.0",
		summary: "announce an image to stage in RAM",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: ["bad_request", "too_large"],
		request: {
			size: [40, 40],
			ignored: false,
			fields: [
				{
					name: "size",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [1, 7340032]
				},
				{
					name: "crc32",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "sha256",
					type: "bytes",
					bytes: 32,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		},
		reply: {
			size: [0, 0],
			onError: "status",
			extensible: true,
			fields: []
		}
	},
	"stage.data": {
		type: 17,
		name: "stage.data",
		class: "product",
		since: "1.0",
		summary: "send the next piece of the staged image",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: ["state", "range"],
		request: {
			size: [5, 4160],
			ignored: false,
			fields: [{
				name: "offset",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}, {
				name: "data",
				type: "rest",
				bytes: null,
				optional: false,
				encoding: null,
				maxBytes: 4156,
				range: null
			}]
		},
		reply: {
			size: [4, 4],
			onError: "status",
			extensible: true,
			fields: [{
				name: "received",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		}
	},
	"stage.end": {
		type: 18,
		name: "stage.end",
		class: "product",
		since: "1.0",
		summary: "check the staged image against its CRC-32 and SHA-256",
		switch: null,
		switchOptional: null,
		timeoutMs: 1e4,
		destructive: false,
		errors: [
			"state",
			"crc",
			"sha"
		],
		request: {
			size: [0, 0],
			ignored: true,
			fields: []
		},
		reply: {
			size: [0, 0],
			onError: "status",
			extensible: true,
			fields: []
		}
	},
	"file.write_staged": {
		type: 19,
		name: "file.write_staged",
		class: "product",
		since: "1.1",
		summary: "write the staged image to a file under /yaffs2/ (the write area)",
		switch: null,
		switchOptional: null,
		timeoutMs: 6e4,
		destructive: true,
		errors: [
			"bad_request",
			"refused",
			"state",
			"sha",
			"link",
			"storage",
			"not_found",
			"crc"
		],
		request: {
			size: [42, 272],
			ignored: false,
			fields: [{
				name: "path",
				type: "cstr",
				bytes: null,
				optional: false,
				encoding: "utf-8",
				maxBytes: 240,
				range: null
			}, {
				name: "sha256",
				type: "bytes",
				bytes: 32,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [8, 8],
			onError: "full",
			extensible: true,
			fields: [{
				name: "written",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}, {
				name: "readback_crc",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		}
	},
	"file.list": {
		type: 20,
		name: "file.list",
		class: "product",
		since: "1.5",
		summary: "list one folder, a page at a time",
		switch: null,
		switchOptional: null,
		timeoutMs: 3e4,
		destructive: false,
		errors: [
			"bad_request",
			"refused",
			"link",
			"storage",
			"not_found"
		],
		request: {
			size: [12, 244],
			ignored: false,
			fields: [{
				name: "path",
				type: "cstr",
				bytes: null,
				optional: false,
				encoding: "utf-8",
				maxBytes: 240,
				range: null
			}, {
				name: "skip",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [8, 1024],
			onError: "status",
			extensible: false,
			fields: [
				{
					name: "count",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "more",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "entries",
					type: "rest",
					bytes: null,
					optional: false,
					encoding: null,
					maxBytes: 1016,
					range: null
				}
			]
		}
	},
	"file.delete": {
		type: 21,
		name: "file.delete",
		class: "product",
		since: "1.5",
		summary: "delete one file",
		switch: null,
		switchOptional: null,
		timeoutMs: 6e4,
		destructive: true,
		errors: [
			"bad_request",
			"refused",
			"sha",
			"link",
			"storage",
			"not_found"
		],
		request: {
			size: [42, 272],
			ignored: false,
			fields: [{
				name: "path",
				type: "cstr",
				bytes: null,
				optional: false,
				encoding: "utf-8",
				maxBytes: 240,
				range: null
			}, {
				name: "sha256",
				type: "bytes",
				bytes: 32,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [4, 4],
			onError: "full",
			extensible: true,
			fields: [{
				name: "error",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		}
	},
	"file.rmdir": {
		type: 22,
		name: "file.rmdir",
		class: "product",
		since: "1.5",
		summary: "remove one empty folder",
		switch: null,
		switchOptional: null,
		timeoutMs: 6e4,
		destructive: true,
		errors: [
			"bad_request",
			"refused",
			"sha",
			"state",
			"link",
			"storage",
			"not_found"
		],
		request: {
			size: [42, 272],
			ignored: false,
			fields: [{
				name: "path",
				type: "cstr",
				bytes: null,
				optional: false,
				encoding: "utf-8",
				maxBytes: 240,
				range: null
			}, {
				name: "sha256",
				type: "bytes",
				bytes: 32,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [4, 4],
			onError: "full",
			extensible: true,
			fields: [{
				name: "error",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		}
	},
	"file.mkdir": {
		type: 23,
		name: "file.mkdir",
		class: "product",
		since: "1.5",
		summary: "create one folder",
		switch: null,
		switchOptional: null,
		timeoutMs: 6e4,
		destructive: true,
		errors: [
			"bad_request",
			"refused",
			"sha",
			"link",
			"storage",
			"not_found"
		],
		request: {
			size: [42, 272],
			ignored: false,
			fields: [{
				name: "path",
				type: "cstr",
				bytes: null,
				optional: false,
				encoding: "utf-8",
				maxBytes: 240,
				range: null
			}, {
				name: "sha256",
				type: "bytes",
				bytes: 32,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [4, 4],
			onError: "full",
			extensible: true,
			fields: [{
				name: "error",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		}
	},
	"file.rename": {
		type: 24,
		name: "file.rename",
		class: "product",
		since: "1.8",
		summary: "rename or move one file or folder",
		switch: null,
		switchOptional: null,
		timeoutMs: 6e4,
		destructive: true,
		errors: [
			"bad_request",
			"refused",
			"sha",
			"state",
			"link",
			"storage",
			"not_found"
		],
		request: {
			size: [60, 512],
			ignored: false,
			fields: [
				{
					name: "source",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "utf-8",
					maxBytes: 240,
					range: null
				},
				{
					name: "target",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "utf-8",
					maxBytes: 240,
					range: null
				},
				{
					name: "sha256",
					type: "bytes",
					bytes: 32,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		},
		reply: {
			size: [4, 4],
			onError: "full",
			extensible: true,
			fields: [{
				name: "error",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		}
	},
	"file.copy": {
		type: 25,
		name: "file.copy",
		class: "product",
		since: "1.9",
		summary: "copy one file on the device",
		switch: null,
		switchOptional: null,
		timeoutMs: 6e4,
		destructive: true,
		errors: [
			"bad_request",
			"refused",
			"sha",
			"state",
			"link",
			"storage",
			"not_found",
			"too_large",
			"crc"
		],
		request: {
			size: [60, 512],
			ignored: false,
			fields: [
				{
					name: "source",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "utf-8",
					maxBytes: 240,
					range: null
				},
				{
					name: "target",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "utf-8",
					maxBytes: 240,
					range: null
				},
				{
					name: "sha256",
					type: "bytes",
					bytes: 32,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		},
		reply: {
			size: [12, 12],
			onError: "full",
			extensible: true,
			fields: [
				{
					name: "bytes",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "error",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "partial",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				}
			]
		}
	},
	"file.write_begin": {
		type: 26,
		name: "file.write_begin",
		class: "product",
		since: "1.18",
		summary: "start a streamed, replace-safe write of one file",
		switch: null,
		switchOptional: null,
		timeoutMs: 6e4,
		destructive: true,
		errors: [
			"bad_request",
			"refused",
			"busy",
			"link",
			"storage"
		],
		request: {
			size: [50, 280],
			ignored: false,
			fields: [
				{
					name: "path",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "utf-8",
					maxBytes: 240,
					range: null
				},
				{
					name: "size",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "crc",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "sha256",
					type: "bytes",
					bytes: 32,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		},
		reply: {
			size: [0, 0],
			onError: "status",
			extensible: true,
			fields: []
		}
	},
	"file.write_data": {
		type: 27,
		name: "file.write_data",
		class: "product",
		since: "1.18",
		summary: "send the next piece of a streamed write",
		switch: null,
		switchOptional: null,
		timeoutMs: 3e4,
		destructive: false,
		errors: [
			"state",
			"range",
			"link",
			"storage"
		],
		request: {
			size: [5, 4160],
			ignored: false,
			fields: [{
				name: "offset",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}, {
				name: "data",
				type: "rest",
				bytes: null,
				optional: false,
				encoding: null,
				maxBytes: 4156,
				range: null
			}]
		},
		reply: {
			size: [4, 4],
			onError: "status",
			extensible: true,
			fields: [{
				name: "received",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		}
	},
	"file.write_end": {
		type: 28,
		name: "file.write_end",
		class: "product",
		since: "1.18",
		summary: "check the streamed file and rename it onto its target",
		switch: null,
		switchOptional: null,
		timeoutMs: 12e4,
		destructive: true,
		errors: [
			"state",
			"crc",
			"sha",
			"link",
			"storage",
			"not_found"
		],
		request: {
			size: [0, 0],
			ignored: true,
			fields: []
		},
		reply: {
			size: [12, 44],
			onError: "full",
			extensible: true,
			fields: [
				{
					name: "written",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "readback_crc",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "error",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "readback_sha256",
					type: "bytes",
					bytes: 32,
					optional: true,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		}
	},
	"file.hash": {
		type: 29,
		name: "file.hash",
		class: "product",
		since: "1.32",
		summary: "hash a stored file on the device: its size and SHA-256",
		switch: null,
		switchOptional: null,
		timeoutMs: 12e4,
		destructive: false,
		errors: [
			"bad_request",
			"refused",
			"link",
			"storage",
			"not_found",
			"too_large"
		],
		request: {
			size: [10, 240],
			ignored: false,
			fields: [{
				name: "path",
				type: "cstr",
				bytes: null,
				optional: false,
				encoding: "utf-8",
				maxBytes: 240,
				range: null
			}]
		},
		reply: {
			size: [36, 36],
			onError: "status",
			extensible: true,
			fields: [{
				name: "size",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}, {
				name: "sha256",
				type: "bytes",
				bytes: 32,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		}
	},
	"file.read_stream": {
		type: 30,
		name: "file.read_stream",
		class: "product",
		since: "1.33",
		summary: "read the next piece of a file, kept open between pieces",
		switch: null,
		switchOptional: null,
		timeoutMs: 15e3,
		destructive: false,
		errors: [
			"bad_request",
			"refused",
			"link",
			"storage",
			"not_found",
			"range"
		],
		request: {
			size: [18, 252],
			ignored: false,
			fields: [
				{
					name: "path",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "utf-8",
					maxBytes: 240,
					range: null
				},
				{
					name: "offset",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "length",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [1, 4096]
				},
				{
					name: "masked",
					type: "u32",
					bytes: 4,
					optional: true,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				}
			]
		},
		reply: {
			size: [0, 4116],
			onError: "status",
			extensible: false,
			fields: [{
				name: "data",
				type: "rest",
				bytes: null,
				optional: false,
				encoding: null,
				maxBytes: 4116,
				range: null
			}]
		}
	},
	"boot.install": {
		type: 32,
		name: "boot.install",
		class: "product",
		since: "1.0",
		summary: "install the staged XY Forever build into the boot partition",
		switch: null,
		switchOptional: null,
		timeoutMs: 9e5,
		destructive: true,
		errors: [
			"state",
			"sha",
			"image",
			"link",
			"too_large",
			"install"
		],
		request: {
			size: [32, 32],
			ignored: false,
			fields: [{
				name: "sha256",
				type: "bytes",
				bytes: 32,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [12, 12],
			onError: "full",
			extensible: true,
			fields: [
				{
					name: "written",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "partition",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "sectors",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		}
	},
	"boot.uninstall": {
		type: 33,
		name: "boot.uninstall",
		class: "product",
		since: "1.0",
		summary: "put the stock 1.2.1 os.ldr back into the boot partition",
		switch: null,
		switchOptional: null,
		timeoutMs: 9e5,
		destructive: true,
		errors: [
			"state",
			"sha",
			"image",
			"link",
			"too_large",
			"install"
		],
		request: {
			size: [32, 32],
			ignored: false,
			fields: [{
				name: "sha256",
				type: "bytes",
				bytes: 32,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [12, 12],
			onError: "full",
			extensible: true,
			fields: [
				{
					name: "written",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "partition",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "sectors",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		}
	},
	"boot.uninstall_start": {
		type: 34,
		name: "boot.uninstall_start",
		class: "product",
		since: "1.38",
		summary: "start the device's stock restoration and restart",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: true,
		errors: [
			"bad_request",
			"busy",
			"link",
			"storage",
			"refused"
		],
		request: {
			size: [4, 8],
			ignored: false,
			fields: [{
				name: "confirm",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}, {
				name: "token",
				type: "u32",
				bytes: 4,
				optional: true,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [20, 20],
			onError: "status",
			extensible: true,
			fields: [{
				name: "job",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}, {
				name: "serial",
				type: "bytes",
				bytes: 16,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		}
	},
	"boot.recovery": {
		type: 35,
		name: "boot.recovery",
		class: "product",
		since: "1.50",
		summary: "check and preserve stock OS and factory content independently",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: [
			"bad_request",
			"busy",
			"link",
			"storage",
			"refused"
		],
		request: {
			size: [4, 4],
			ignored: false,
			fields: [{
				name: "mode",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [20, 20],
			onError: "status",
			extensible: true,
			fields: [
				{
					name: "job",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "checked",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "os",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "content",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "total",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		}
	},
	"boot.restore_status": {
		type: 36,
		name: "boot.restore_status",
		class: "product",
		since: "1.51",
		summary: "check what uninstall can restore before confirmation",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: [
			"bad_request",
			"busy",
			"link",
			"storage",
			"refused"
		],
		request: {
			size: [4, 4],
			ignored: false,
			fields: [{
				name: "mode",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [120, 120],
			onError: "status",
			extensible: true,
			fields: [
				{
					name: "job",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "checked",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "os",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "content",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "target",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "token",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "label",
					type: "bytes",
					bytes: 96,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		}
	},
	"device.reboot": {
		type: 48,
		name: "device.reboot",
		class: "product",
		since: "1.0",
		summary: "restart both processors",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: [
			"bad_request",
			"install_again",
			"uninstall_again"
		],
		request: {
			size: [0, 4],
			ignored: false,
			fields: [{
				name: "target",
				type: "u32",
				bytes: 4,
				optional: true,
				encoding: null,
				maxBytes: null,
				range: [0, 2]
			}]
		},
		reply: {
			size: [0, 0],
			onError: "status",
			extensible: true,
			fields: []
		}
	},
	"menu.continue": {
		type: 49,
		name: "menu.continue",
		class: "product",
		since: "1.0",
		summary: "leave the menu and boot the startup firmware",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: [
			"busy",
			"link",
			"install_again",
			"uninstall_again"
		],
		request: {
			size: [0, 4],
			ignored: false,
			fields: [{
				name: "mode",
				type: "u32",
				bytes: 4,
				optional: true,
				encoding: null,
				maxBytes: null,
				range: [0, 1]
			}]
		},
		reply: {
			size: [0, 0],
			onError: "status",
			extensible: true,
			fields: []
		}
	},
	"service.hold": {
		type: 50,
		name: "service.hold",
		class: "product",
		since: "1.0",
		summary: "keep the device in the menu across restarts",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: ["bad_request"],
		request: {
			size: [4, 4],
			ignored: false,
			fields: [{
				name: "on",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: [0, 1]
			}]
		},
		reply: {
			size: [0, 0],
			onError: "status",
			extensible: true,
			fields: []
		}
	},
	"menu.converge": {
		type: 53,
		name: "menu.converge",
		class: "product",
		since: "1.31",
		summary: "boot the saved setup or a trial, save a new startup image, or report progress",
		switch: null,
		switchOptional: null,
		timeoutMs: 3e4,
		destructive: true,
		errors: [
			"bad_request",
			"unsupported",
			"sha",
			"busy",
			"link",
			"not_found",
			"state",
			"install_again",
			"uninstall_again"
		],
		request: {
			size: [41, 72],
			ignored: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "mode",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 4]
				},
				{
					name: "id",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 32,
					range: null
				},
				{
					name: "sha256",
					type: "bytes",
					bytes: 32,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		},
		reply: {
			size: [12, 92],
			onError: "status",
			extensible: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "state",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 3]
				},
				{
					name: "job",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "reason",
					type: "text",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 80,
					range: null
				}
			]
		}
	},
	"settings.get": {
		type: 54,
		name: "settings.get",
		class: "product",
		since: "1.43",
		summary: "read the device settings: menu at power-on, workspaces, USB mode, ask before control, screen saver",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: [
			"bad_request",
			"unsupported",
			"busy"
		],
		request: {
			size: [4, 4],
			ignored: false,
			fields: [{
				name: "version",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [32, 32],
			onError: "status",
			extensible: true,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "power_on",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "usb",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 2]
				},
				{
					name: "confirm",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "saver",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 4]
				},
				{
					name: "workspaces",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "newer",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "saving",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 2]
				}
			]
		}
	},
	"settings.set": {
		type: 55,
		name: "settings.set",
		class: "product",
		since: "1.43",
		summary: "change one device setting, applied at once and saved at a quiet moment",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: [
			"bad_request",
			"unsupported",
			"busy",
			"refused"
		],
		request: {
			size: [12, 12],
			ignored: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "setting",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 4]
				},
				{
					name: "value",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		},
		reply: {
			size: [4, 84],
			onError: "full",
			extensible: false,
			fields: [{
				name: "version",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}, {
				name: "reason",
				type: "text",
				bytes: null,
				optional: false,
				encoding: "ascii",
				maxBytes: 80,
				range: null
			}]
		}
	},
	"config.startup": {
		type: 56,
		name: "config.startup",
		class: "product",
		since: "1.45",
		summary: "pick the startup firmware, as the menu's Firmware page does; with prepare, get it ready now",
		switch: null,
		switchOptional: null,
		timeoutMs: 75e3,
		destructive: false,
		errors: [
			"bad_request",
			"unsupported",
			"busy",
			"not_found",
			"state",
			"link",
			"storage",
			"started"
		],
		request: {
			size: [10, 40],
			ignored: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "prepare",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "id",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 32,
					range: null
				}
			]
		},
		reply: {
			size: [4, 4],
			onError: "status",
			extensible: false,
			fields: [{
				name: "version",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		}
	},
	"tfw.plan": {
		type: 57,
		name: "tfw.plan",
		class: "product",
		since: "1.52",
		summary: "which bytes of a firmware package the device needs, so only those are sent",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: [
			"bad_request",
			"busy",
			"state",
			"link",
			"storage",
			"image",
			"unsupported",
			"not_found",
			"sha"
		],
		request: {
			size: [4, 4],
			ignored: false,
			fields: [{
				name: "mode",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: [0, 2]
			}]
		},
		reply: {
			size: [8, 4008],
			onError: "status",
			extensible: false,
			fields: [
				{
					name: "package",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "count",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "parts",
					type: "rest",
					bytes: null,
					optional: false,
					encoding: null,
					maxBytes: 4e3,
					range: null
				}
			]
		}
	},
	"tfw.check": {
		type: 65,
		name: "tfw.check",
		class: "product",
		since: "1.2",
		summary: "check that a firmware package on the device is official and that the device's own keys open it",
		switch: null,
		switchOptional: null,
		timeoutMs: 6e4,
		destructive: false,
		errors: [
			"bad_request",
			"refused",
			"link",
			"storage",
			"not_found",
			"range"
		],
		request: {
			size: [10, 240],
			ignored: false,
			fields: [{
				name: "path",
				type: "cstr",
				bytes: null,
				optional: false,
				encoding: "utf-8",
				maxBytes: 240,
				range: null
			}]
		},
		reply: {
			size: [40, 40],
			onError: "status",
			extensible: true,
			fields: [
				{
					name: "verdict",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "reason",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 8]
				},
				{
					name: "public_key_sha256",
					type: "bytes",
					bytes: 32,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		}
	},
	"library.boot": {
		type: 67,
		name: "library.boot",
		class: "product",
		since: "1.7",
		summary: "boot a library entry once; the startup firmware stays",
		switch: null,
		switchOptional: null,
		timeoutMs: 3e4,
		destructive: false,
		errors: [
			"bad_request",
			"sha",
			"link",
			"not_found",
			"state",
			"no_content",
			"install_again",
			"uninstall_again"
		],
		request: {
			size: [34, 64],
			ignored: false,
			fields: [{
				name: "id",
				type: "cstr",
				bytes: null,
				optional: false,
				encoding: "ascii",
				maxBytes: 32,
				range: null
			}, {
				name: "sha256",
				type: "bytes",
				bytes: 32,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [0, 0],
			onError: "status",
			extensible: true,
			fields: []
		}
	},
	"job.status": {
		type: 69,
		name: "job.status",
		class: "product",
		since: "1.10",
		summary: "progress of the running or last job",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: ["bad_request", "not_found"],
		request: {
			size: [4, 4],
			ignored: false,
			fields: [{
				name: "job",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [76, 116],
			onError: "status",
			extensible: true,
			fields: [
				{
					name: "job",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "phase",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 10]
				},
				{
					name: "done",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "total",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "error",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 22]
				},
				{
					name: "code",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "elapsed_ms",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "steps",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "longest_ms",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "peak",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "debris",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "detail",
					type: "bytes",
					bytes: 32,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "plan_step",
					type: "u32",
					bytes: 4,
					optional: true,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "plan_steps",
					type: "u32",
					bytes: 4,
					optional: true,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "plan_label",
					type: "bytes",
					bytes: 32,
					optional: true,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		}
	},
	"job.cancel": {
		type: 70,
		name: "job.cancel",
		class: "product",
		since: "1.10",
		summary: "stop the running job",
		switch: null,
		switchOptional: null,
		timeoutMs: 6e4,
		destructive: false,
		errors: [
			"bad_request",
			"not_found",
			"state"
		],
		request: {
			size: [4, 4],
			ignored: false,
			fields: [{
				name: "job",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [4, 4],
			onError: "full",
			extensible: true,
			fields: [{
				name: "debris",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: [0, 1]
			}]
		}
	},
	"package.session": {
		type: 71,
		name: "package.session",
		class: "product",
		since: "1.19",
		summary: "exclude other storage jobs during a host package transaction",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: [
			"bad_request",
			"unsupported",
			"busy",
			"state",
			"link"
		],
		request: {
			size: [40, 40],
			ignored: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [1, 1]
				},
				{
					name: "action",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 2]
				},
				{
					name: "token",
					type: "bytes",
					bytes: 32,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		},
		reply: {
			size: [0, 0],
			onError: "status",
			extensible: true,
			fields: []
		}
	},
	"package.list": {
		type: 73,
		name: "package.list",
		class: "product",
		since: "1.21",
		summary: "list packages and their exact identity",
		switch: null,
		switchOptional: null,
		timeoutMs: 6e5,
		destructive: false,
		errors: [
			"bad_request",
			"unsupported",
			"busy",
			"link",
			"storage",
			"not_found",
			"too_large"
		],
		request: {
			size: [16, 16],
			ignored: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "area",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "outer",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "inner",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		},
		reply: {
			size: [16, 996],
			onError: "status",
			extensible: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "outer",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "inner",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "more",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "item",
					type: "rest",
					bytes: null,
					optional: false,
					encoding: null,
					maxBytes: 980,
					range: null
				}
			]
		}
	},
	"state.get": {
		type: 74,
		name: "state.get",
		class: "product",
		since: "1.21",
		summary: "read boot slots, content record and durable job intent",
		switch: null,
		switchOptional: null,
		timeoutMs: 6e4,
		destructive: false,
		errors: [
			"bad_request",
			"unsupported",
			"busy",
			"link",
			"storage",
			"not_found",
			"range"
		],
		request: {
			size: [12, 12],
			ignored: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "part",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 4]
				},
				{
					name: "offset",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		},
		reply: {
			size: [16, 1020],
			onError: "status",
			extensible: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "part",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "offset",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "more",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "text",
					type: "rest",
					bytes: null,
					optional: false,
					encoding: null,
					maxBytes: 1004,
					range: null
				}
			]
		}
	},
	"storage.space": {
		type: 75,
		name: "storage.space",
		class: "product",
		since: "1.44",
		summary: "report free storage bytes",
		switch: null,
		switchOptional: null,
		timeoutMs: 6e4,
		destructive: false,
		errors: [
			"bad_request",
			"unsupported",
			"busy",
			"link",
			"storage",
			"not_found"
		],
		request: {
			size: [4, 8],
			ignored: false,
			fields: [{
				name: "version",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}, {
				name: "storage",
				type: "u32",
				bytes: 4,
				optional: true,
				encoding: null,
				maxBytes: null,
				range: [0, 1]
			}]
		},
		reply: {
			size: [12, 12],
			onError: "status",
			extensible: true,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "free_low",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "free_high",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		}
	},
	"config.get": {
		type: 77,
		name: "config.get",
		class: "product",
		since: "1.24",
		summary: "read the saved inputs: the startup base (version 2: content packs too)",
		switch: null,
		switchOptional: null,
		timeoutMs: 3e4,
		destructive: false,
		errors: [
			"bad_request",
			"unsupported",
			"busy",
			"link",
			"storage"
		],
		request: {
			size: [4, 4],
			ignored: false,
			fields: [{
				name: "version",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [22, 2132],
			onError: "status",
			extensible: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "record",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "count",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "flags",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 7]
				},
				{
					name: "saving",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 2]
				},
				{
					name: "base",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 32,
					range: null
				},
				{
					name: "generation",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 32,
					range: null
				},
				{
					name: "mods",
					type: "text",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 2048,
					range: null
				}
			]
		}
	},
	"config.get_v2": {
		type: 77,
		name: "config.get_v2",
		class: "product",
		since: "1.36",
		summary: "read the saved inputs: the startup base (version 2: content packs too)",
		switch: null,
		switchOptional: null,
		timeoutMs: 3e4,
		destructive: false,
		errors: [
			"bad_request",
			"unsupported",
			"busy",
			"link",
			"storage"
		],
		request: {
			size: [4, 4],
			ignored: false,
			fields: [{
				name: "version",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [23, 3155],
			onError: "status",
			extensible: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "record",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "count",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "flags",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 7]
				},
				{
					name: "saving",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 2]
				},
				{
					name: "base",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 32,
					range: null
				},
				{
					name: "generation",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 32,
					range: null
				},
				{
					name: "mods",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 2048,
					range: null
				},
				{
					name: "packs",
					type: "text",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 1023,
					range: null
				}
			]
		}
	},
	"config.set": {
		type: 78,
		name: "config.set",
		class: "product",
		since: "1.24",
		summary: "save the content packs (version 2), applied at the next boot",
		switch: null,
		switchOptional: null,
		timeoutMs: 3e4,
		destructive: true,
		errors: [
			"bad_request",
			"unsupported",
			"sha",
			"link",
			"refused"
		],
		request: {
			size: [41, 2088],
			ignored: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "flags",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 7]
				},
				{
					name: "mods",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 2048,
					range: null
				},
				{
					name: "sha256",
					type: "bytes",
					bytes: 32,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		},
		reply: {
			size: [4, 84],
			onError: "full",
			extensible: false,
			fields: [{
				name: "version",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}, {
				name: "reason",
				type: "text",
				bytes: null,
				optional: false,
				encoding: "ascii",
				maxBytes: 80,
				range: null
			}]
		}
	},
	"config.set_v2": {
		type: 78,
		name: "config.set_v2",
		class: "product",
		since: "1.36",
		summary: "save the content packs (version 2), applied at the next boot",
		switch: null,
		switchOptional: null,
		timeoutMs: 3e4,
		destructive: true,
		errors: [
			"bad_request",
			"unsupported",
			"sha",
			"link",
			"refused"
		],
		request: {
			size: [43, 3144],
			ignored: false,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "flags",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 7]
				},
				{
					name: "base",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 32,
					range: null
				},
				{
					name: "mods",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 2048,
					range: null
				},
				{
					name: "packs",
					type: "cstr",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 1024,
					range: null
				},
				{
					name: "sha256",
					type: "bytes",
					bytes: 32,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		},
		reply: {
			size: [4, 84],
			onError: "full",
			extensible: false,
			fields: [{
				name: "version",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}, {
				name: "reason",
				type: "text",
				bytes: null,
				optional: false,
				encoding: "ascii",
				maxBytes: 80,
				range: null
			}]
		}
	},
	"battery.get": {
		type: 82,
		name: "battery.get",
		class: "product",
		since: "1.57",
		summary: "read the battery and which way the power goes",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: ["bad_request", "unsupported"],
		request: {
			size: [4, 4],
			ignored: false,
			fields: [{
				name: "version",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [36, 36],
			onError: "status",
			extensible: true,
			fields: [
				{
					name: "version",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "known",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "percent",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 100]
				},
				{
					name: "current_ma",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "voltage_mv",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "temperature_c",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "direction",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: [0, 1]
				},
				{
					name: "limit_ma",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "age_ms",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		}
	},
	"diag.menu_log": {
		type: 101,
		name: "diag.menu_log",
		class: "product",
		since: "1.34",
		summary: "read the XY Forever menu's log of this boot, live",
		switch: null,
		switchOptional: null,
		timeoutMs: 5e3,
		destructive: false,
		errors: ["bad_request", "state"],
		request: {
			size: [4, 4],
			ignored: false,
			fields: [{
				name: "from",
				type: "u32",
				bytes: 4,
				optional: false,
				encoding: null,
				maxBytes: null,
				range: null
			}]
		},
		reply: {
			size: [16, 1024],
			onError: "status",
			extensible: false,
			fields: [
				{
					name: "boot",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "at",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "end",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "durable",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "text",
					type: "rest",
					bytes: null,
					optional: false,
					encoding: null,
					maxBytes: 1008,
					range: null
				}
			]
		}
	}
};
var EVENTS = {
	"log": {
		type: 208,
		name: "log",
		since: "1.0",
		summary: "a progress line while `boot.install` or `boot.uninstall` runs",
		payload: {
			size: [8, 208],
			extensible: false,
			fields: [
				{
					name: "zero",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "ms",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "text",
					type: "text",
					bytes: null,
					optional: false,
					encoding: "ascii",
					maxBytes: 200,
					range: null
				}
			]
		}
	},
	"progress": {
		type: 209,
		name: "progress",
		since: "1.37",
		summary: "how far `boot.install` or `boot.uninstall` has come, in sectors",
		payload: {
			size: [16, 16],
			extensible: false,
			fields: [
				{
					name: "zero",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "phase",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "done",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				},
				{
					name: "total",
					type: "u32",
					bytes: 4,
					optional: false,
					encoding: null,
					maxBytes: null,
					range: null
				}
			]
		}
	}
};
function encodeHelloRequest() {
	return /* @__PURE__ */ new Uint8Array(0);
}
function decodeHelloRequest(payload) {
	return decodeRequest(COMMANDS["hello"], payload);
}
function encodeHelloReply(reply) {
	return encodeReply(COMMANDS["hello"], reply);
}
function decodeHelloReply(payload) {
	return decodeReply(COMMANDS["hello"], payload);
}
function encodeDiagStatusRequest() {
	return /* @__PURE__ */ new Uint8Array(0);
}
function decodeDiagStatusRequest(payload) {
	return decodeRequest(COMMANDS["diag.status"], payload);
}
function encodeDiagStatusReply(reply) {
	return encodeReply(COMMANDS["diag.status"], reply);
}
function decodeDiagStatusReply(payload) {
	return decodeReply(COMMANDS["diag.status"], payload);
}
function encodeFileReadRequest(request) {
	return pack(COMMANDS["file.read"].request, request);
}
function decodeFileReadRequest(payload) {
	return decodeRequest(COMMANDS["file.read"], payload);
}
function encodeFileReadReply(reply) {
	return encodeReply(COMMANDS["file.read"], reply);
}
function decodeFileReadReply(payload) {
	return decodeReply(COMMANDS["file.read"], payload);
}
function encodeScreenReadRequest(request) {
	return pack(COMMANDS["screen.read"].request, request);
}
function decodeScreenReadRequest(payload) {
	return decodeRequest(COMMANDS["screen.read"], payload);
}
function encodeScreenReadReply(reply) {
	return encodeReply(COMMANDS["screen.read"], reply);
}
function decodeScreenReadReply(payload) {
	return decodeReply(COMMANDS["screen.read"], payload);
}
function encodeStageBeginRequest(request) {
	return pack(COMMANDS["stage.begin"].request, request);
}
function decodeStageBeginRequest(payload) {
	return decodeRequest(COMMANDS["stage.begin"], payload);
}
function encodeStageBeginReply(reply) {
	return encodeReply(COMMANDS["stage.begin"], reply);
}
function decodeStageBeginReply(payload) {
	return decodeReply(COMMANDS["stage.begin"], payload);
}
function encodeStageDataRequest(request) {
	return pack(COMMANDS["stage.data"].request, request);
}
function decodeStageDataRequest(payload) {
	return decodeRequest(COMMANDS["stage.data"], payload);
}
function encodeStageDataReply(reply) {
	return encodeReply(COMMANDS["stage.data"], reply);
}
function decodeStageDataReply(payload) {
	return decodeReply(COMMANDS["stage.data"], payload);
}
function encodeStageEndRequest() {
	return /* @__PURE__ */ new Uint8Array(0);
}
function decodeStageEndRequest(payload) {
	return decodeRequest(COMMANDS["stage.end"], payload);
}
function encodeStageEndReply(reply) {
	return encodeReply(COMMANDS["stage.end"], reply);
}
function decodeStageEndReply(payload) {
	return decodeReply(COMMANDS["stage.end"], payload);
}
function encodeFileWriteStagedRequest(request) {
	return pack(COMMANDS["file.write_staged"].request, request);
}
function decodeFileWriteStagedRequest(payload) {
	return decodeRequest(COMMANDS["file.write_staged"], payload);
}
function encodeFileWriteStagedReply(reply) {
	return encodeReply(COMMANDS["file.write_staged"], reply);
}
function decodeFileWriteStagedReply(payload) {
	return decodeReply(COMMANDS["file.write_staged"], payload);
}
function encodeFileListRequest(request) {
	return pack(COMMANDS["file.list"].request, request);
}
function decodeFileListRequest(payload) {
	return decodeRequest(COMMANDS["file.list"], payload);
}
function encodeFileListReply(reply) {
	return encodeReply(COMMANDS["file.list"], reply);
}
function decodeFileListReply(payload) {
	return decodeReply(COMMANDS["file.list"], payload);
}
function encodeFileDeleteRequest(request) {
	return pack(COMMANDS["file.delete"].request, request);
}
function decodeFileDeleteRequest(payload) {
	return decodeRequest(COMMANDS["file.delete"], payload);
}
function encodeFileDeleteReply(reply) {
	return encodeReply(COMMANDS["file.delete"], reply);
}
function decodeFileDeleteReply(payload) {
	return decodeReply(COMMANDS["file.delete"], payload);
}
function encodeFileRmdirRequest(request) {
	return pack(COMMANDS["file.rmdir"].request, request);
}
function decodeFileRmdirRequest(payload) {
	return decodeRequest(COMMANDS["file.rmdir"], payload);
}
function encodeFileRmdirReply(reply) {
	return encodeReply(COMMANDS["file.rmdir"], reply);
}
function decodeFileRmdirReply(payload) {
	return decodeReply(COMMANDS["file.rmdir"], payload);
}
function encodeFileMkdirRequest(request) {
	return pack(COMMANDS["file.mkdir"].request, request);
}
function decodeFileMkdirRequest(payload) {
	return decodeRequest(COMMANDS["file.mkdir"], payload);
}
function encodeFileMkdirReply(reply) {
	return encodeReply(COMMANDS["file.mkdir"], reply);
}
function decodeFileMkdirReply(payload) {
	return decodeReply(COMMANDS["file.mkdir"], payload);
}
function encodeFileRenameRequest(request) {
	return pack(COMMANDS["file.rename"].request, request);
}
function decodeFileRenameRequest(payload) {
	return decodeRequest(COMMANDS["file.rename"], payload);
}
function encodeFileRenameReply(reply) {
	return encodeReply(COMMANDS["file.rename"], reply);
}
function decodeFileRenameReply(payload) {
	return decodeReply(COMMANDS["file.rename"], payload);
}
function encodeFileCopyRequest(request) {
	return pack(COMMANDS["file.copy"].request, request);
}
function decodeFileCopyRequest(payload) {
	return decodeRequest(COMMANDS["file.copy"], payload);
}
function encodeFileCopyReply(reply) {
	return encodeReply(COMMANDS["file.copy"], reply);
}
function decodeFileCopyReply(payload) {
	return decodeReply(COMMANDS["file.copy"], payload);
}
function encodeFileWriteBeginRequest(request) {
	return pack(COMMANDS["file.write_begin"].request, request);
}
function decodeFileWriteBeginRequest(payload) {
	return decodeRequest(COMMANDS["file.write_begin"], payload);
}
function encodeFileWriteBeginReply(reply) {
	return encodeReply(COMMANDS["file.write_begin"], reply);
}
function decodeFileWriteBeginReply(payload) {
	return decodeReply(COMMANDS["file.write_begin"], payload);
}
function encodeFileWriteDataRequest(request) {
	return pack(COMMANDS["file.write_data"].request, request);
}
function decodeFileWriteDataRequest(payload) {
	return decodeRequest(COMMANDS["file.write_data"], payload);
}
function encodeFileWriteDataReply(reply) {
	return encodeReply(COMMANDS["file.write_data"], reply);
}
function decodeFileWriteDataReply(payload) {
	return decodeReply(COMMANDS["file.write_data"], payload);
}
function encodeFileWriteEndRequest() {
	return /* @__PURE__ */ new Uint8Array(0);
}
function decodeFileWriteEndRequest(payload) {
	return decodeRequest(COMMANDS["file.write_end"], payload);
}
function encodeFileWriteEndReply(reply) {
	return encodeReply(COMMANDS["file.write_end"], reply);
}
function decodeFileWriteEndReply(payload) {
	return decodeReply(COMMANDS["file.write_end"], payload);
}
function encodeFileHashRequest(request) {
	return pack(COMMANDS["file.hash"].request, request);
}
function decodeFileHashRequest(payload) {
	return decodeRequest(COMMANDS["file.hash"], payload);
}
function encodeFileHashReply(reply) {
	return encodeReply(COMMANDS["file.hash"], reply);
}
function decodeFileHashReply(payload) {
	return decodeReply(COMMANDS["file.hash"], payload);
}
function encodeFileReadStreamRequest(request) {
	return pack(COMMANDS["file.read_stream"].request, request);
}
function decodeFileReadStreamRequest(payload) {
	return decodeRequest(COMMANDS["file.read_stream"], payload);
}
function encodeFileReadStreamReply(reply) {
	return encodeReply(COMMANDS["file.read_stream"], reply);
}
function decodeFileReadStreamReply(payload) {
	return decodeReply(COMMANDS["file.read_stream"], payload);
}
function encodeBootInstallRequest(request) {
	return pack(COMMANDS["boot.install"].request, request);
}
function decodeBootInstallRequest(payload) {
	return decodeRequest(COMMANDS["boot.install"], payload);
}
function encodeBootInstallReply(reply) {
	return encodeReply(COMMANDS["boot.install"], reply);
}
function decodeBootInstallReply(payload) {
	return decodeReply(COMMANDS["boot.install"], payload);
}
function encodeBootUninstallRequest(request) {
	return pack(COMMANDS["boot.uninstall"].request, request);
}
function decodeBootUninstallRequest(payload) {
	return decodeRequest(COMMANDS["boot.uninstall"], payload);
}
function encodeBootUninstallReply(reply) {
	return encodeReply(COMMANDS["boot.uninstall"], reply);
}
function decodeBootUninstallReply(payload) {
	return decodeReply(COMMANDS["boot.uninstall"], payload);
}
function encodeBootUninstallStartRequest(request) {
	return pack(COMMANDS["boot.uninstall_start"].request, request);
}
function decodeBootUninstallStartRequest(payload) {
	return decodeRequest(COMMANDS["boot.uninstall_start"], payload);
}
function encodeBootUninstallStartReply(reply) {
	return encodeReply(COMMANDS["boot.uninstall_start"], reply);
}
function decodeBootUninstallStartReply(payload) {
	return decodeReply(COMMANDS["boot.uninstall_start"], payload);
}
function encodeBootRecoveryRequest(request) {
	return pack(COMMANDS["boot.recovery"].request, request);
}
function decodeBootRecoveryRequest(payload) {
	return decodeRequest(COMMANDS["boot.recovery"], payload);
}
function encodeBootRecoveryReply(reply) {
	return encodeReply(COMMANDS["boot.recovery"], reply);
}
function decodeBootRecoveryReply(payload) {
	return decodeReply(COMMANDS["boot.recovery"], payload);
}
function encodeBootRestoreStatusRequest(request) {
	return pack(COMMANDS["boot.restore_status"].request, request);
}
function decodeBootRestoreStatusRequest(payload) {
	return decodeRequest(COMMANDS["boot.restore_status"], payload);
}
function encodeBootRestoreStatusReply(reply) {
	return encodeReply(COMMANDS["boot.restore_status"], reply);
}
function decodeBootRestoreStatusReply(payload) {
	return decodeReply(COMMANDS["boot.restore_status"], payload);
}
function encodeDeviceRebootRequest(request) {
	return pack(COMMANDS["device.reboot"].request, request);
}
function decodeDeviceRebootRequest(payload) {
	return decodeRequest(COMMANDS["device.reboot"], payload);
}
function encodeDeviceRebootReply(reply) {
	return encodeReply(COMMANDS["device.reboot"], reply);
}
function decodeDeviceRebootReply(payload) {
	return decodeReply(COMMANDS["device.reboot"], payload);
}
function encodeMenuContinueRequest(request) {
	return pack(COMMANDS["menu.continue"].request, request);
}
function decodeMenuContinueRequest(payload) {
	return decodeRequest(COMMANDS["menu.continue"], payload);
}
function encodeMenuContinueReply(reply) {
	return encodeReply(COMMANDS["menu.continue"], reply);
}
function decodeMenuContinueReply(payload) {
	return decodeReply(COMMANDS["menu.continue"], payload);
}
function encodeServiceHoldRequest(request) {
	return pack(COMMANDS["service.hold"].request, request);
}
function decodeServiceHoldRequest(payload) {
	return decodeRequest(COMMANDS["service.hold"], payload);
}
function encodeServiceHoldReply(reply) {
	return encodeReply(COMMANDS["service.hold"], reply);
}
function decodeServiceHoldReply(payload) {
	return decodeReply(COMMANDS["service.hold"], payload);
}
function encodeMenuConvergeRequest(request) {
	return pack(COMMANDS["menu.converge"].request, request);
}
function decodeMenuConvergeRequest(payload) {
	return decodeRequest(COMMANDS["menu.converge"], payload);
}
function encodeMenuConvergeReply(reply) {
	return encodeReply(COMMANDS["menu.converge"], reply);
}
function decodeMenuConvergeReply(payload) {
	return decodeReply(COMMANDS["menu.converge"], payload);
}
function encodeSettingsGetRequest(request) {
	return pack(COMMANDS["settings.get"].request, request);
}
function decodeSettingsGetRequest(payload) {
	return decodeRequest(COMMANDS["settings.get"], payload);
}
function encodeSettingsGetReply(reply) {
	return encodeReply(COMMANDS["settings.get"], reply);
}
function decodeSettingsGetReply(payload) {
	return decodeReply(COMMANDS["settings.get"], payload);
}
function encodeSettingsSetRequest(request) {
	return pack(COMMANDS["settings.set"].request, request);
}
function decodeSettingsSetRequest(payload) {
	return decodeRequest(COMMANDS["settings.set"], payload);
}
function encodeSettingsSetReply(reply) {
	return encodeReply(COMMANDS["settings.set"], reply);
}
function decodeSettingsSetReply(payload) {
	return decodeReply(COMMANDS["settings.set"], payload);
}
function encodeConfigStartupRequest(request) {
	return pack(COMMANDS["config.startup"].request, request);
}
function decodeConfigStartupRequest(payload) {
	return decodeRequest(COMMANDS["config.startup"], payload);
}
function encodeConfigStartupReply(reply) {
	return encodeReply(COMMANDS["config.startup"], reply);
}
function decodeConfigStartupReply(payload) {
	return decodeReply(COMMANDS["config.startup"], payload);
}
function encodeTfwPlanRequest(request) {
	return pack(COMMANDS["tfw.plan"].request, request);
}
function decodeTfwPlanRequest(payload) {
	return decodeRequest(COMMANDS["tfw.plan"], payload);
}
function encodeTfwPlanReply(reply) {
	return encodeReply(COMMANDS["tfw.plan"], reply);
}
function decodeTfwPlanReply(payload) {
	return decodeReply(COMMANDS["tfw.plan"], payload);
}
function encodeTfwCheckRequest(request) {
	return pack(COMMANDS["tfw.check"].request, request);
}
function decodeTfwCheckRequest(payload) {
	return decodeRequest(COMMANDS["tfw.check"], payload);
}
function encodeTfwCheckReply(reply) {
	return encodeReply(COMMANDS["tfw.check"], reply);
}
function decodeTfwCheckReply(payload) {
	return decodeReply(COMMANDS["tfw.check"], payload);
}
function encodeLibraryBootRequest(request) {
	return pack(COMMANDS["library.boot"].request, request);
}
function decodeLibraryBootRequest(payload) {
	return decodeRequest(COMMANDS["library.boot"], payload);
}
function encodeLibraryBootReply(reply) {
	return encodeReply(COMMANDS["library.boot"], reply);
}
function decodeLibraryBootReply(payload) {
	return decodeReply(COMMANDS["library.boot"], payload);
}
function encodeJobStatusRequest(request) {
	return pack(COMMANDS["job.status"].request, request);
}
function decodeJobStatusRequest(payload) {
	return decodeRequest(COMMANDS["job.status"], payload);
}
function encodeJobStatusReply(reply) {
	return encodeReply(COMMANDS["job.status"], reply);
}
function decodeJobStatusReply(payload) {
	return decodeReply(COMMANDS["job.status"], payload);
}
function encodeJobCancelRequest(request) {
	return pack(COMMANDS["job.cancel"].request, request);
}
function decodeJobCancelRequest(payload) {
	return decodeRequest(COMMANDS["job.cancel"], payload);
}
function encodeJobCancelReply(reply) {
	return encodeReply(COMMANDS["job.cancel"], reply);
}
function decodeJobCancelReply(payload) {
	return decodeReply(COMMANDS["job.cancel"], payload);
}
function encodePackageSessionRequest(request) {
	return pack(COMMANDS["package.session"].request, request);
}
function decodePackageSessionRequest(payload) {
	return decodeRequest(COMMANDS["package.session"], payload);
}
function encodePackageSessionReply(reply) {
	return encodeReply(COMMANDS["package.session"], reply);
}
function decodePackageSessionReply(payload) {
	return decodeReply(COMMANDS["package.session"], payload);
}
function encodePackageListRequest(request) {
	return pack(COMMANDS["package.list"].request, request);
}
function decodePackageListRequest(payload) {
	return decodeRequest(COMMANDS["package.list"], payload);
}
function encodePackageListReply(reply) {
	return encodeReply(COMMANDS["package.list"], reply);
}
function decodePackageListReply(payload) {
	return decodeReply(COMMANDS["package.list"], payload);
}
function encodeStateGetRequest(request) {
	return pack(COMMANDS["state.get"].request, request);
}
function decodeStateGetRequest(payload) {
	return decodeRequest(COMMANDS["state.get"], payload);
}
function encodeStateGetReply(reply) {
	return encodeReply(COMMANDS["state.get"], reply);
}
function decodeStateGetReply(payload) {
	return decodeReply(COMMANDS["state.get"], payload);
}
function encodeStorageSpaceRequest(request) {
	return pack(COMMANDS["storage.space"].request, request);
}
function decodeStorageSpaceRequest(payload) {
	return decodeRequest(COMMANDS["storage.space"], payload);
}
function encodeStorageSpaceReply(reply) {
	return encodeReply(COMMANDS["storage.space"], reply);
}
function decodeStorageSpaceReply(payload) {
	return decodeReply(COMMANDS["storage.space"], payload);
}
function encodeConfigGetRequest(request) {
	return pack(COMMANDS["config.get"].request, request);
}
function decodeConfigGetRequest(payload) {
	return decodeRequest(COMMANDS["config.get"], payload);
}
function encodeConfigGetReply(reply) {
	return encodeReply(COMMANDS["config.get"], reply);
}
function decodeConfigGetReply(payload) {
	return decodeReply(COMMANDS["config.get"], payload);
}
function encodeConfigGetV2Request(request) {
	return pack(COMMANDS["config.get_v2"].request, request);
}
function decodeConfigGetV2Request(payload) {
	return decodeRequest(COMMANDS["config.get_v2"], payload);
}
function encodeConfigGetV2Reply(reply) {
	return encodeReply(COMMANDS["config.get_v2"], reply);
}
function decodeConfigGetV2Reply(payload) {
	return decodeReply(COMMANDS["config.get_v2"], payload);
}
function encodeConfigSetRequest(request) {
	return pack(COMMANDS["config.set"].request, request);
}
function decodeConfigSetRequest(payload) {
	return decodeRequest(COMMANDS["config.set"], payload);
}
function encodeConfigSetReply(reply) {
	return encodeReply(COMMANDS["config.set"], reply);
}
function decodeConfigSetReply(payload) {
	return decodeReply(COMMANDS["config.set"], payload);
}
function encodeConfigSetV2Request(request) {
	return pack(COMMANDS["config.set_v2"].request, request);
}
function decodeConfigSetV2Request(payload) {
	return decodeRequest(COMMANDS["config.set_v2"], payload);
}
function encodeConfigSetV2Reply(reply) {
	return encodeReply(COMMANDS["config.set_v2"], reply);
}
function decodeConfigSetV2Reply(payload) {
	return decodeReply(COMMANDS["config.set_v2"], payload);
}
function encodeBatteryGetRequest(request) {
	return pack(COMMANDS["battery.get"].request, request);
}
function decodeBatteryGetRequest(payload) {
	return decodeRequest(COMMANDS["battery.get"], payload);
}
function encodeBatteryGetReply(reply) {
	return encodeReply(COMMANDS["battery.get"], reply);
}
function decodeBatteryGetReply(payload) {
	return decodeReply(COMMANDS["battery.get"], payload);
}
function encodeDiagMenuLogRequest(request) {
	return pack(COMMANDS["diag.menu_log"].request, request);
}
function decodeDiagMenuLogRequest(payload) {
	return decodeRequest(COMMANDS["diag.menu_log"], payload);
}
function encodeDiagMenuLogReply(reply) {
	return encodeReply(COMMANDS["diag.menu_log"], reply);
}
function decodeDiagMenuLogReply(payload) {
	return decodeReply(COMMANDS["diag.menu_log"], payload);
}
function encodeLogEvent(event) {
	return pack(EVENTS["log"].payload, event);
}
function decodeLogEvent(payload) {
	return unpack(EVENTS["log"].payload, payload, false);
}
function encodeProgressEvent(event) {
	return pack(EVENTS["progress"].payload, event);
}
function decodeProgressEvent(payload) {
	return unpack(EVENTS["progress"].payload, payload, false);
}
var codecs = {
	"hello": {
		encodeRequest: encodeHelloRequest,
		decodeRequest: decodeHelloRequest,
		encodeReply: encodeHelloReply,
		decodeReply: decodeHelloReply
	},
	"file.read": {
		encodeRequest: encodeFileReadRequest,
		decodeRequest: decodeFileReadRequest,
		encodeReply: encodeFileReadReply,
		decodeReply: decodeFileReadReply
	},
	"screen.read": {
		encodeRequest: encodeScreenReadRequest,
		decodeRequest: decodeScreenReadRequest,
		encodeReply: encodeScreenReadReply,
		decodeReply: decodeScreenReadReply
	},
	"stage.begin": {
		encodeRequest: encodeStageBeginRequest,
		decodeRequest: decodeStageBeginRequest,
		encodeReply: encodeStageBeginReply,
		decodeReply: decodeStageBeginReply
	},
	"stage.data": {
		encodeRequest: encodeStageDataRequest,
		decodeRequest: decodeStageDataRequest,
		encodeReply: encodeStageDataReply,
		decodeReply: decodeStageDataReply
	},
	"stage.end": {
		encodeRequest: encodeStageEndRequest,
		decodeRequest: decodeStageEndRequest,
		encodeReply: encodeStageEndReply,
		decodeReply: decodeStageEndReply
	},
	"file.write_staged": {
		encodeRequest: encodeFileWriteStagedRequest,
		decodeRequest: decodeFileWriteStagedRequest,
		encodeReply: encodeFileWriteStagedReply,
		decodeReply: decodeFileWriteStagedReply
	},
	"file.list": {
		encodeRequest: encodeFileListRequest,
		decodeRequest: decodeFileListRequest,
		encodeReply: encodeFileListReply,
		decodeReply: decodeFileListReply
	},
	"file.delete": {
		encodeRequest: encodeFileDeleteRequest,
		decodeRequest: decodeFileDeleteRequest,
		encodeReply: encodeFileDeleteReply,
		decodeReply: decodeFileDeleteReply
	},
	"file.rmdir": {
		encodeRequest: encodeFileRmdirRequest,
		decodeRequest: decodeFileRmdirRequest,
		encodeReply: encodeFileRmdirReply,
		decodeReply: decodeFileRmdirReply
	},
	"file.mkdir": {
		encodeRequest: encodeFileMkdirRequest,
		decodeRequest: decodeFileMkdirRequest,
		encodeReply: encodeFileMkdirReply,
		decodeReply: decodeFileMkdirReply
	},
	"file.rename": {
		encodeRequest: encodeFileRenameRequest,
		decodeRequest: decodeFileRenameRequest,
		encodeReply: encodeFileRenameReply,
		decodeReply: decodeFileRenameReply
	},
	"file.copy": {
		encodeRequest: encodeFileCopyRequest,
		decodeRequest: decodeFileCopyRequest,
		encodeReply: encodeFileCopyReply,
		decodeReply: decodeFileCopyReply
	},
	"file.write_begin": {
		encodeRequest: encodeFileWriteBeginRequest,
		decodeRequest: decodeFileWriteBeginRequest,
		encodeReply: encodeFileWriteBeginReply,
		decodeReply: decodeFileWriteBeginReply
	},
	"file.write_data": {
		encodeRequest: encodeFileWriteDataRequest,
		decodeRequest: decodeFileWriteDataRequest,
		encodeReply: encodeFileWriteDataReply,
		decodeReply: decodeFileWriteDataReply
	},
	"file.write_end": {
		encodeRequest: encodeFileWriteEndRequest,
		decodeRequest: decodeFileWriteEndRequest,
		encodeReply: encodeFileWriteEndReply,
		decodeReply: decodeFileWriteEndReply
	},
	"file.hash": {
		encodeRequest: encodeFileHashRequest,
		decodeRequest: decodeFileHashRequest,
		encodeReply: encodeFileHashReply,
		decodeReply: decodeFileHashReply
	},
	"file.read_stream": {
		encodeRequest: encodeFileReadStreamRequest,
		decodeRequest: decodeFileReadStreamRequest,
		encodeReply: encodeFileReadStreamReply,
		decodeReply: decodeFileReadStreamReply
	},
	"boot.install": {
		encodeRequest: encodeBootInstallRequest,
		decodeRequest: decodeBootInstallRequest,
		encodeReply: encodeBootInstallReply,
		decodeReply: decodeBootInstallReply
	},
	"boot.uninstall": {
		encodeRequest: encodeBootUninstallRequest,
		decodeRequest: decodeBootUninstallRequest,
		encodeReply: encodeBootUninstallReply,
		decodeReply: decodeBootUninstallReply
	},
	"boot.uninstall_start": {
		encodeRequest: encodeBootUninstallStartRequest,
		decodeRequest: decodeBootUninstallStartRequest,
		encodeReply: encodeBootUninstallStartReply,
		decodeReply: decodeBootUninstallStartReply
	},
	"boot.recovery": {
		encodeRequest: encodeBootRecoveryRequest,
		decodeRequest: decodeBootRecoveryRequest,
		encodeReply: encodeBootRecoveryReply,
		decodeReply: decodeBootRecoveryReply
	},
	"boot.restore_status": {
		encodeRequest: encodeBootRestoreStatusRequest,
		decodeRequest: decodeBootRestoreStatusRequest,
		encodeReply: encodeBootRestoreStatusReply,
		decodeReply: decodeBootRestoreStatusReply
	},
	"device.reboot": {
		encodeRequest: encodeDeviceRebootRequest,
		decodeRequest: decodeDeviceRebootRequest,
		encodeReply: encodeDeviceRebootReply,
		decodeReply: decodeDeviceRebootReply
	},
	"menu.continue": {
		encodeRequest: encodeMenuContinueRequest,
		decodeRequest: decodeMenuContinueRequest,
		encodeReply: encodeMenuContinueReply,
		decodeReply: decodeMenuContinueReply
	},
	"service.hold": {
		encodeRequest: encodeServiceHoldRequest,
		decodeRequest: decodeServiceHoldRequest,
		encodeReply: encodeServiceHoldReply,
		decodeReply: decodeServiceHoldReply
	},
	"menu.converge": {
		encodeRequest: encodeMenuConvergeRequest,
		decodeRequest: decodeMenuConvergeRequest,
		encodeReply: encodeMenuConvergeReply,
		decodeReply: decodeMenuConvergeReply
	},
	"settings.get": {
		encodeRequest: encodeSettingsGetRequest,
		decodeRequest: decodeSettingsGetRequest,
		encodeReply: encodeSettingsGetReply,
		decodeReply: decodeSettingsGetReply
	},
	"settings.set": {
		encodeRequest: encodeSettingsSetRequest,
		decodeRequest: decodeSettingsSetRequest,
		encodeReply: encodeSettingsSetReply,
		decodeReply: decodeSettingsSetReply
	},
	"config.startup": {
		encodeRequest: encodeConfigStartupRequest,
		decodeRequest: decodeConfigStartupRequest,
		encodeReply: encodeConfigStartupReply,
		decodeReply: decodeConfigStartupReply
	},
	"tfw.plan": {
		encodeRequest: encodeTfwPlanRequest,
		decodeRequest: decodeTfwPlanRequest,
		encodeReply: encodeTfwPlanReply,
		decodeReply: decodeTfwPlanReply
	},
	"tfw.check": {
		encodeRequest: encodeTfwCheckRequest,
		decodeRequest: decodeTfwCheckRequest,
		encodeReply: encodeTfwCheckReply,
		decodeReply: decodeTfwCheckReply
	},
	"library.boot": {
		encodeRequest: encodeLibraryBootRequest,
		decodeRequest: decodeLibraryBootRequest,
		encodeReply: encodeLibraryBootReply,
		decodeReply: decodeLibraryBootReply
	},
	"job.status": {
		encodeRequest: encodeJobStatusRequest,
		decodeRequest: decodeJobStatusRequest,
		encodeReply: encodeJobStatusReply,
		decodeReply: decodeJobStatusReply
	},
	"job.cancel": {
		encodeRequest: encodeJobCancelRequest,
		decodeRequest: decodeJobCancelRequest,
		encodeReply: encodeJobCancelReply,
		decodeReply: decodeJobCancelReply
	},
	"package.session": {
		encodeRequest: encodePackageSessionRequest,
		decodeRequest: decodePackageSessionRequest,
		encodeReply: encodePackageSessionReply,
		decodeReply: decodePackageSessionReply
	},
	"package.list": {
		encodeRequest: encodePackageListRequest,
		decodeRequest: decodePackageListRequest,
		encodeReply: encodePackageListReply,
		decodeReply: decodePackageListReply
	},
	"state.get": {
		encodeRequest: encodeStateGetRequest,
		decodeRequest: decodeStateGetRequest,
		encodeReply: encodeStateGetReply,
		decodeReply: decodeStateGetReply
	},
	"storage.space": {
		encodeRequest: encodeStorageSpaceRequest,
		decodeRequest: decodeStorageSpaceRequest,
		encodeReply: encodeStorageSpaceReply,
		decodeReply: decodeStorageSpaceReply
	},
	"config.get": {
		encodeRequest: encodeConfigGetRequest,
		decodeRequest: decodeConfigGetRequest,
		encodeReply: encodeConfigGetReply,
		decodeReply: decodeConfigGetReply
	},
	"config.get_v2": {
		encodeRequest: encodeConfigGetV2Request,
		decodeRequest: decodeConfigGetV2Request,
		encodeReply: encodeConfigGetV2Reply,
		decodeReply: decodeConfigGetV2Reply
	},
	"config.set": {
		encodeRequest: encodeConfigSetRequest,
		decodeRequest: decodeConfigSetRequest,
		encodeReply: encodeConfigSetReply,
		decodeReply: decodeConfigSetReply
	},
	"config.set_v2": {
		encodeRequest: encodeConfigSetV2Request,
		decodeRequest: decodeConfigSetV2Request,
		encodeReply: encodeConfigSetV2Reply,
		decodeReply: decodeConfigSetV2Reply
	},
	"battery.get": {
		encodeRequest: encodeBatteryGetRequest,
		decodeRequest: decodeBatteryGetRequest,
		encodeReply: encodeBatteryGetReply,
		decodeReply: decodeBatteryGetReply
	},
	"diag.menu_log": {
		encodeRequest: encodeDiagMenuLogRequest,
		decodeRequest: decodeDiagMenuLogRequest,
		encodeReply: encodeDiagMenuLogReply,
		decodeReply: decodeDiagMenuLogReply
	}
};
/** Developer commands: unstable, outside the compatibility rules; not for an app's UI. */
var dev = { "diag.status": {
	encodeRequest: encodeDiagStatusRequest,
	decodeRequest: decodeDiagStatusRequest,
	encodeReply: encodeDiagStatusReply,
	decodeReply: decodeDiagStatusReply
} };
var events = {
	"log": {
		encode: encodeLogEvent,
		decode: decodeLogEvent
	},
	"progress": {
		encode: encodeProgressEvent,
		decode: decodeProgressEvent
	}
};
var GOLDEN = [
	{
		name: "hello",
		message: "hello",
		direction: "request",
		seq: 1,
		status: null,
		fields: {},
		hex: "58460101000000004c8d0632"
	},
	{
		name: "hello, answered",
		message: "hello",
		direction: "reply",
		seq: 1,
		status: "ok",
		fields: { "info": "XYF1;service=usb;role=b;proto=1.59;install=stock-88a06a7e;version=0.1.0;image=f458e3cc;mode=product;payload=4160;read=1024;stage=7340032;cmds=0000002000046eea03f7001f7fff003e;dev=1;confirm=1;trust=none;serial=on;pipe=4;stage2=0" },
		hex: "58468101e700000000000000585946313b736572766963653d7573623b726f6c653d623b70726f746f3d312e35393b696e7374616c6c3d73746f636b2d38386130366137653b76657273696f6e3d302e312e303b696d6167653d66343538653363633b6d6f64653d70726f647563743b7061796c6f61643d343136303b726561643d313032343b73746167653d373334303033323b636d64733d30303030303032303030303436656561303366373030316637666666303033653b6465763d313b636f6e6669726d3d313b74727573743d6e6f6e653b73657269616c3d6f6e3b706970653d343b7374616765323d30d4b44b34"
	},
	{
		name: "read 1024 bytes from offset 0",
		message: "file.read",
		direction: "request",
		seq: 2,
		status: null,
		fields: {
			"path": "/yaffs2/firmware.version",
			"offset": 0,
			"length": 1024
		},
		hex: "58460302210000002f7961666673322f6669726d776172652e76657273696f6e000000000000040000689897a6"
	},
	{
		name: "file.read, file not found",
		message: "file.read",
		direction: "reply",
		seq: 2,
		status: "not_found",
		fields: {},
		hex: "584683020400000008000000a085651d"
	},
	{
		name: "file.read_stream, masked",
		message: "file.read_stream",
		direction: "request",
		seq: 5,
		status: null,
		fields: {
			"path": "/yaffs2/a",
			"offset": 4096,
			"length": 4096,
			"masked": 1
		},
		hex: "58461e05160000002f7961666673322f61000010000000100000010000004ec87b50"
	},
	{
		name: "file.read_stream, the bytes ff 00 01 ff masked with 01",
		message: "file.read_stream",
		direction: "reply",
		seq: 5,
		status: "ok",
		fields: { "data": "01000000fe0100fe" },
		hex: "58469e050c0000000000000001000000fe0100fe45e259ac"
	},
	{
		name: "any request before hello is refused",
		message: "stage.begin",
		direction: "reply",
		seq: 3,
		status: "state",
		fields: {},
		hex: "584690030400000003000000092c8611"
	},
	{
		name: "screen.read at offset 1024",
		message: "screen.read",
		direction: "request",
		seq: 4,
		status: null,
		fields: { "offset": 1024 },
		hex: "584604040400000000040000616e1ba8"
	},
	{
		name: "stage the 4 bytes `test`",
		message: "stage.begin",
		direction: "request",
		seq: 5,
		status: null,
		fields: {
			"size": 4,
			"crc32": 3632233996,
			"sha256": "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08"
		},
		hex: "5846100528000000040000000c7e7fd89f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08e9fa8ac6"
	},
	{
		name: "stage.data, 4 bytes received",
		message: "stage.data",
		direction: "reply",
		seq: 6,
		status: "ok",
		fields: { "received": 4 },
		hex: "584691060800000000000000040000007dbfb5ee"
	},
	{
		name: "a write path outside the write area is refused",
		message: "file.write_staged",
		direction: "reply",
		seq: 8,
		status: "refused",
		fields: {
			"written": 0,
			"readback_crc": 0
		},
		hex: "584693080c0000000e00000000000000000000008489a955"
	},
	{
		name: "a common status comes alone, whatever on_error says",
		message: "file.write_staged",
		direction: "reply",
		seq: 9,
		status: "state",
		fields: {},
		hex: "584693090400000003000000941d9f6f"
	},
	{
		name: "reboot into the menu",
		message: "device.reboot",
		direction: "request",
		seq: 7,
		status: null,
		fields: { "target": 2 },
		hex: "584630070400000002000000b1108e5d"
	},
	{
		name: "an install log line",
		message: "log",
		direction: "event",
		seq: 0,
		status: null,
		fields: {
			"zero": 0,
			"ms": 1234,
			"text": "xyf install step 1 value 0x00001000"
		},
		hex: "5846d0002b00000000000000d204000078796620696e7374616c6c207374657020312076616c756520307830303030313030305c419715"
	}
];
var STREAMS = [
	{
		name: "noise before a frame",
		direction: "to_device",
		chunks: ["00ff58004613580d0a58460101000000004c8d0632"],
		frames: [{
			type: 1,
			seq: 1,
			payload: ""
		}],
		doc: "bytes that are not a frame, including a lone `X` and an `X` not followed by `F`, then `hello`"
	},
	{
		name: "a bad CRC, then a good frame",
		direction: "to_device",
		chunks: ["58460102000000009cf7a68a58460103000000002cdec648"],
		frames: [{
			type: 1,
			seq: 3,
			payload: ""
		}],
		doc: "`hello` seq 2 with its last CRC byte changed is dropped; `hello` seq 3 after it is found"
	},
	{
		name: "a frame split at every byte",
		direction: "to_device",
		chunks: [
			"58",
			"46",
			"01",
			"04",
			"00",
			"00",
			"00",
			"00",
			"3c",
			"02",
			"e6",
			"fa"
		],
		frames: [{
			type: 1,
			seq: 4,
			payload: ""
		}],
		doc: "`hello` seq 4 arriving one byte per read"
	},
	{
		name: "two frames back to back",
		direction: "to_device",
		chunks: ["58460105000000008c2b86c7584612060000000069216405"],
		frames: [{
			type: 1,
			seq: 5,
			payload: ""
		}, {
			type: 18,
			seq: 6,
			payload: ""
		}],
		doc: "`hello` seq 5 and `stage.end` seq 6 in one read: both are found, in order"
	},
	{
		name: "an oversized length",
		direction: "to_device",
		chunks: ["584601074110000058460108000000003def163f"],
		frames: [{
			type: 1,
			seq: 8,
			payload: ""
		}],
		doc: "a header announcing 4161 bytes (one above `max_payload`) is noise; `hello` seq 8 after it is found"
	},
	{
		name: "a frame cut short, then a frame",
		direction: "to_device",
		chunks: ["58460409040000000004", "5846010a000000005dbcd645"],
		frames: [{
			type: 1,
			seq: 10,
			payload: ""
		}],
		doc: "the first 10 of the 16 bytes of `screen.read` seq 9, then `hello` seq 10: the parser takes `hello`'s first 6 bytes as the rest of the cut frame, the CRC fails, and the rescan finds `hello`"
	},
	{
		name: "frames split across reads",
		direction: "to_device",
		chunks: [
			"5846010b00",
			"000000ed95b678584612",
			"0c00000000c839d44f"
		],
		frames: [{
			type: 1,
			seq: 11,
			payload: ""
		}, {
			type: 18,
			seq: 12,
			payload: ""
		}],
		doc: "`hello` seq 11 and `stage.end` seq 12 cut into reads of 5, 10 and 9 bytes, the second spanning both frames"
	},
	{
		name: "an event and a reply back to back",
		direction: "to_host",
		chunks: ["5846d0002b00000000000000d204000078796620696e7374616c6c207374657020312076616c756520307830303030313030305c4197155846a00d100000000000000001000000020000001c1200000d3af393"],
		frames: [{
			type: 208,
			seq: 0,
			payload: "00000000d204000078796620696e7374616c6c207374657020312076616c75652030783030303031303030"
		}, {
			type: 160,
			seq: 13,
			payload: "0000000001000000020000001c120000"
		}],
		doc: "a `log` event and the `boot.install` reply seq 13 in one read"
	},
	{
		name: "noise and a reply split across reads",
		direction: "to_host",
		chunks: [
			"5846ff584691",
			"0e0800000000",
			"000000000400009b53dd3c"
		],
		frames: [{
			type: 145,
			seq: 14,
			payload: "0000000000040000"
		}],
		doc: "`XF` and a byte, then the `stage.data` reply seq 14 in three reads"
	}
];
var SETTINGS = [
	{
		name: "power_on",
		section: "start-up",
		label: "menu at power-on",
		doc: "When the XY Forever menu opens as your OP-XY switches on.",
		note: "",
		values: [{
			word: "play",
			label: "play held",
			doc: "hold PLAY at power-on to open it"
		}, {
			word: "always",
			label: "always",
			doc: "opens at every power-on"
		}]
	},
	{
		name: "usb",
		section: "USB",
		label: "USB mode",
		doc: "What a computer can do with your OP-XY over USB while the XY Forever menu runs.",
		note: "",
		values: [
			{
				word: "mtp_serial",
				label: "MTP + serial",
				doc: "files and control"
			},
			{
				word: "mtp_only",
				label: "MTP",
				doc: "files only; web app and xyf can't connect"
			},
			{
				word: "serial",
				label: "serial",
				doc: "control only; slower uploads"
			}
		]
	},
	{
		name: "confirm",
		section: "USB",
		label: "ask before control",
		doc: "Whether your OP-XY asks you before a computer can control it over USB.",
		note: "",
		values: [{
			word: "off",
			label: "off",
			doc: "any computer controls it at once"
		}, {
			word: "on",
			label: "on",
			doc: "asks before a computer takes control"
		}]
	},
	{
		name: "saver",
		section: "screen",
		label: "screen saver",
		doc: "How long the XY Forever menu waits without a key, knob or USB activity before its screen saver starts.",
		note: "",
		values: [
			{
				word: "1",
				label: "1 min",
				doc: ""
			},
			{
				word: "2",
				label: "2 min",
				doc: ""
			},
			{
				word: "5",
				label: "5 min",
				doc: ""
			},
			{
				word: "10",
				label: "10 min",
				doc: ""
			},
			{
				word: "off",
				label: "off",
				doc: ""
			}
		]
	},
	{
		name: "workspaces",
		section: "start-up",
		label: "workspaces",
		doc: "Whether each firmware in your library reopens its own project when you switch firmware.",
		note: "The project your OP-XY has open, saved as you work.",
		values: [{
			word: "off",
			label: "off",
			doc: "every firmware opens the same project"
		}, {
			word: "on",
			label: "on",
			doc: "each firmware reopens the project you left it on"
		}]
	}
];
// src/trust.ts
/** What an app shows while the device asks. */
var ASK_TEXT = "Allow on your OP-XY";
/** The `declined` error's text. */
var NOT_ALLOWED_TEXT = "not allowed: Don't allow was chosen on the OP-XY; unplug the USB cable and plug it in again to be asked again";
/** No whole version is on the OP-XY's flash: as it says it (`install_again`, `uninstall_again`). */
var INSTALL_AGAIN_TEXT = "Install failed: do not turn off, install again.";
var UNINSTALL_AGAIN_TEXT = "Uninstall failed: do not turn off, uninstall again.";
/** USB mode MTP (hello serial=off): every command but hello answers `serial_off`; apps show this. */
var SERIAL_OFF_TEXT = "Serial is off on your OP-XY: its USB mode is MTP. On the OP-XY, set Settings → USB → USB mode to MTP + serial.";
// src/errors.ts
var XyfError = class extends Error {
	code;
	command;
	/** The device's status code when the device answered with an error, else null. */
	status;
	/** The fields an error reply carries (the command's `on_error`), else null. */
	fields;
	constructor(code, message, more = {}) {
		super(message, more.cause === void 0 ? void 0 : { cause: more.cause });
		this.name = "XyfError";
		this.code = code;
		this.command = more.command ?? null;
		this.status = more.status ?? null;
		this.fields = more.fields ?? null;
	}
};
var TEXTS = {
	declined: NOT_ALLOWED_TEXT,
	waiting: ASK_TEXT,
	serial_off: SERIAL_OFF_TEXT,
	install_again: INSTALL_AGAIN_TEXT,
	uninstall_again: UNINSTALL_AGAIN_TEXT
};
var KNOWN = new Set(Object.values(STATUS));
/** The error for a reply whose status is not ok. */
function statusError(command, status, fields = null) {
	const name = statusName(status);
	const code = KNOWN.has(status) ? name : "unknown_status";
	const text = TEXTS[code] ?? `the device answered ${name}`;
	return new XyfError(code, `${command ?? "request"}: ${text}`, {
		command,
		status,
		fields
	});
}
/** True when error is an XyfError (with one of the codes, when given). */
function isXyfError(error, ...codes) {
	return error instanceof XyfError && (codes.length === 0 || codes.includes(error.code));
}
/** What promise gives, or value when the OP-XY answered `not_found`; any other error is thrown. */
async function orMissing(promise, value) {
	try {
		return await promise;
	} catch (error) {
		if (isXyfError(error, "not_found")) return value;
		throw error;
	}
}
// src/link.ts
function isEvent(f) {
	return f.type >= 208 && f.type <= 223 && f.seq === 0;
}
function aborted(signal) {
	return new XyfError("aborted", "cancelled", { cause: signal?.reason });
}
var Link = class {
	transport;
	/** Frames that matched nothing: stale replies, unknown frames. */
	dropped = 0;
	parser = new FrameParser();
	listeners = /* @__PURE__ */ new Set();
	closeWaiters = /* @__PURE__ */ new Set();
	pending = null;
	flight = null;
	collector = null;
	queue = Promise.resolve();
	seq = 0;
	isClosed = false;
	trace;
	constructor(transport, trace = null) {
		this.transport = transport;
		this.trace = trace;
		transport.start({
			data: (bytes) => this.receive(bytes),
			closed: () => this.ended()
		});
	}
	get closed() {
		return this.isClosed;
	}
	/** Listens for events (log today); returns the unsubscribe function. */
	onEvent(listener) {
		this.listeners.add(listener);
		return () => this.listeners.delete(listener);
	}
	/** One request; resolves with the reply payload (status first), whatever the status. */
	request(type, payload, options) {
		return this.serial(options.signal, async () => {
			const seqs = [];
			const { signal, timeoutMs } = options;
			let timer;
			let onAbort;
			const reply = new Promise((resolve, reject) => {
				this.pending = {
					type,
					seqs,
					resolve,
					reject
				};
				timer = setTimeout(() => {
					this.parser.reset();
					reject(new XyfError("timeout", `no reply to request 0x${type.toString(16)} within ${timeoutMs} ms`));
				}, timeoutMs);
				onAbort = () => {
					this.parser.reset();
					reject(aborted(signal));
				};
				signal?.addEventListener("abort", onAbort, { once: true });
			});
			reply.catch(() => void 0);
			try {
				for (let copy = 0;; copy++) {
					const seq = options.seq ?? this.nextSeq();
					seqs.push(seq);
					await this.send(encodeFrame(type, seq, payload));
					const wait = options.again?.(copy);
					if (wait === void 0) return await reply;
					for (let late = -1; late !== this.dropped;) {
						late = this.dropped;
						let next;
						const over = new Promise((resolve) => next = setTimeout(() => resolve(null), wait));
						const got = await Promise.race([reply, over]).finally(() => clearTimeout(next));
						if (got) return got;
					}
					this.parser.reset();
					await this.transport.pause?.(wait);
				}
			} finally {
				clearTimeout(timer);
				if (onAbort) signal?.removeEventListener("abort", onAbort);
				this.pending = null;
			}
		});
	}
	/**
	* Requests of one type with up to options.depth in flight (hello `pipe`: file.read_stream and
	* file.write_data only). The device answers in order, so a reply that is missing while a later one came was lost on
	* the way: that request is sent once more (both commands answer a resend), as is the oldest when its reply has not
	* come in resendMs. Stopping early (reply returns false) leaves the requests still out unanswered: their replies are
	* dropped as stale. The caller sends a transfer's first request with request() (the Ask before USB control question, the cmds check).
	*/
	pipeline(type, options) {
		return this.serial(options.signal, async () => {
			const out = [];
			const early = /* @__PURE__ */ new Map();
			let wake = null;
			let failed = null;
			let more = true;
			const send = async (entry) => {
				entry.seq = this.nextSeq();
				await this.send(encodeFrame(type, entry.seq, entry.payload));
			};
			const fill = async () => {
				while (more && out.length < options.depth) {
					const payload = options.next();
					if (!payload) {
						more = false;
						return;
					}
					const entry = {
						seq: 0,
						payload,
						resent: false
					};
					out.push(entry);
					await send(entry);
				}
			};
			let resendHead = false;
			this.flight = {
				type,
				accept: (f) => {
					const at = out.findIndex((e) => e.seq === f.seq);
					if (at < 0) {
						this.dropped++;
						return;
					}
					if (f.payload.length < 4) failed = new XyfError("protocol", "a reply without a status");
					early.set(f.seq, f.payload);
					const head = out[0];
					if (at > 0 && head && !early.has(head.seq) && !head.resent) resendHead = true;
					wake?.();
				},
				closed: () => wake?.()
			};
			const onAbort = () => {
				failed = aborted(options.signal);
				wake?.();
			};
			options.signal?.addEventListener("abort", onAbort, { once: true });
			try {
				await fill();
				while (out.length) {
					if (failed) throw failed;
					if (this.isClosed) throw new XyfError("disconnected", "the device went away");
					const head = out[0];
					const got = early.get(head.seq);
					if (got) {
						early.delete(head.seq);
						out.shift();
						if (!options.reply(got)) return;
						await fill();
						continue;
					}
					if (resendHead) {
						resendHead = false;
						head.resent = true;
						await send(head);
						continue;
					}
					const waitMs = head.resent ? options.timeoutMs : Math.min(options.timeoutMs, options.resendMs);
					let timer;
					const timedOut = await new Promise((resolve) => {
						wake = () => resolve(false);
						timer = setTimeout(() => resolve(true), waitMs);
					});
					clearTimeout(timer);
					wake = null;
					if (!timedOut || early.has(head.seq) || resendHead || failed) continue;
					if (head.resent) {
						this.parser.reset();
						throw new XyfError("timeout", `no reply to request 0x${type.toString(16)} within ${options.timeoutMs} ms`);
					}
					this.parser.reset();
					head.resent = true;
					await send(head);
				}
			} finally {
				this.flight = null;
				options.signal?.removeEventListener("abort", onAbort);
			}
		});
	}
	/**
	* Raw bytes for the frame layer (conformance): sends each chunk (gapMs apart), then collects
	* every frame that is not an event until until(frames) holds or timeoutMs passes.
	*/
	exchange(chunks, options) {
		return this.serial(void 0, async () => {
			const frames = [];
			let timer;
			const finished = new Promise((done) => {
				this.collector = {
					frames,
					until: options.until,
					done
				};
				timer = setTimeout(done, options.timeoutMs);
			});
			try {
				for (const chunk of chunks) {
					await this.send(chunk);
					if (options.gapMs) await new Promise((ok) => setTimeout(ok, options.gapMs));
				}
				if (!options.until(frames)) await finished;
				return frames;
			} finally {
				clearTimeout(timer);
				this.collector = null;
			}
		});
	}
	/** Whether the link closes within ms (a restart drops it). */
	waitClosed(ms) {
		if (this.isClosed) return Promise.resolve(true);
		return new Promise((resolve) => {
			const wake = () => {
				clearTimeout(timer);
				this.closeWaiters.delete(wake);
				resolve(true);
			};
			const timer = setTimeout(() => {
				this.closeWaiters.delete(wake);
				resolve(this.isClosed);
			}, ms);
			this.closeWaiters.add(wake);
		});
	}
	async close() {
		if (!this.isClosed) await this.transport.close();
		this.ended();
	}
	nextSeq() {
		this.seq = this.seq % 255 + 1;
		return this.seq;
	}
	async send(bytes) {
		if (this.isClosed) throw new XyfError("disconnected", "the device is not connected");
		this.trace?.(">", bytes);
		try {
			await this.transport.write(bytes);
		} catch (error) {
			throw new XyfError("disconnected", "the device is not connected", { cause: error });
		}
	}
	/** Runs fn after every earlier request (one outstanding request at a time). */
	serial(signal, fn) {
		const run = this.queue.then(() => {
			if (signal?.aborted) throw aborted(signal);
			if (this.isClosed) throw new XyfError("disconnected", "the device is not connected");
			return fn();
		});
		this.queue = run.catch(() => void 0);
		return run;
	}
	receive(bytes) {
		for (const f of this.parser.feed(bytes)) {
			this.trace?.("<", f);
			const p = this.pending;
			if (p && f.type === (p.type | 128) && p.seqs.includes(f.seq)) {
				this.pending = null;
				if (f.payload.length < 4) p.reject(new XyfError("protocol", "a reply without a status"));
				else p.resolve(f.payload);
			} else if (this.flight && f.type === (this.flight.type | 128)) this.flight.accept(f);
			else if (isEvent(f)) for (const listener of this.listeners) listener(f);
			else if (this.collector) {
				this.collector.frames.push(f);
				if (this.collector.until(this.collector.frames)) this.collector.done();
			} else this.dropped++;
		}
	}
	ended() {
		if (this.isClosed) return;
		this.isClosed = true;
		this.pending?.reject(new XyfError("disconnected", "the device went away"));
		this.pending = null;
		this.flight?.closed();
		this.collector?.done();
		for (const wake of [...this.closeWaiters]) wake();
	}
};
// src/mask.ts
var BLOCK = 252;
/** The file bytes: one mask for each BLOCK of them, padded to a multiple of 4, then the bytes XOR their block's mask. */
function unmask(data) {
	const masks = Math.ceil(data.length / 1012) * 4;
	const out = data.slice(masks);
	if (masks > 0 && out.length <= (masks - 4) * BLOCK) throw new XyfError("protocol", `a masked reply of ${data.length} bytes`, { command: "file.read_stream" });
	for (let block = 0, at = 0; at < out.length; block++) {
		const mask = data[block];
		const end = Math.min(at + BLOCK, out.length);
		if (mask === 0) at = end;
		else for (; at < end; at++) out[at] ^= mask;
	}
	return out;
}
// src/paths.ts
/** XY Forever's folder on the OP-XY's system storage. */
var XYF_ROOT = "/yaffs2/xy-forever";
/** Open-XY's own folder: the mods its loader reads, and what it writes there. */
var OPEN_XY_ROOT = "/yaffs2/open-xy";
/** Scratch folder for transfers. */
var TMP_ROOT = `${XYF_ROOT}/tmp`;
/** The firmware library: one folder per entry. */
var LIBRARY_ROOT = `${XYF_ROOT}/firmware`;
/** The installed content's record, and its previous copy while a switch runs. */
var CONTENT_STATE = `${XYF_ROOT}/content-state.json`;
var CONTENT_STATE_OLD = `${CONTENT_STATE}.old`;
// src/native-json.ts
/** Native record schemas. JSON.parse owns syntax; this adapter checks native semantics and bounds. */
var PACKAGE_SCHEMA = "xy-forever.package";
var CONFIG_SCHEMA = "xy-forever.config";
var DOCUMENT_BYTES = 8448;
var PROPERTY_COUNT = 128;
var FIELD_COUNT = 32;
var LIST_COUNT = 96;
var MAX_DEPTH$1 = 4;
var numbers = new Set("bytes machines module_base module_bytes stock_bytes edits objects extensions code data state runtime_code runtime_data runtime_state catalog_engine_at catalog_fx_at catalog_seq_at stock_records reserved_bytes heap_fill_base heap_fill_bytes expanded_module_base order link presets".split(" "));
var addresses = /* @__PURE__ */ new Set([
	"module_base",
	"heap_fill_base",
	"expanded_module_base"
]);
var optionalNumbers = /* @__PURE__ */ new Set([
	"engine",
	"effect",
	"player",
	"page"
]);
var lists = /* @__PURE__ */ new Set([
	"services",
	"features",
	"claims",
	"accessors"
]);
var fail$2 = (message) => {
	throw new Error(message);
};
var need = (condition, message) => {
	if (!condition) fail$2(message);
};
function object(value) {
	need(value !== null && typeof value === "object" && !Array.isArray(value), "JSON object required");
	return value;
}
function uint(value) {
	need(typeof value === "number" && Number.isInteger(value) && value >= 0 && value <= 4294967295, "JSON field type or integer range");
	return value;
}
function text$2(value, maximum = 127) {
	need(typeof value === "string" && value.length <= maximum && /^[\x20-\x7e]*$/.test(value), "JSON field text");
	return value;
}
function duplicates(source, schema) {
	const scopes = [];
	let pending = "";
	for (let at = 0; at < source.length; at++) {
		const c = source[at];
		if (c === "{" || c === "[") {
			scopes.push({
				keys: c === "{" ? /* @__PURE__ */ new Set() : null,
				role: pending
			});
			pending = "";
		} else if (c === "}" || c === "]") {
			scopes.pop();
			pending = "";
		} else if (c === ",") pending = "";
		else if (c === "\"") {
			const start = at++;
			while (source[at] !== "\"") {
				if (source[at] === "\\") at++;
				at++;
			}
			let next = at + 1;
			while (/\s/.test(source[next] ?? "x")) next++;
			if (source[next] === ":") {
				const name = JSON.parse(source.slice(start, at + 1)), seen = scopes.at(-1)?.keys;
				need(seen && !seen.has(name), "duplicate JSON field");
				seen.add(name);
				pending = name;
			} else pending = "";
		} else if (c !== void 0 && /[-0-9]/.test(c)) {
			const start = at;
			while (/[-0-9.eE+]/.test(source[at] ?? "x")) at++;
			const literal = source.slice(start, at--), scope = scopes.at(-1);
			if (scopes.length === 1 && pending === "schema_version" || schema === PACKAGE_SCHEMA && (scopes.length === 1 && (numbers.has(pending) || optionalNumbers.has(pending)) || scopes.length === 2 && scope?.role === "catalog_number") || schema === CONFIG_SCHEMA && scopes.length === 2 && scope?.role === "built" && ["set", "count"].includes(pending)) need(/^(0|[1-9][0-9]*)$/.test(literal), "JSON integer representation");
			pending = "";
		}
	}
}
function parseNative(data, schema) {
	need(data.length > 0 && data.length <= 8448, "JSON document size");
	const source = new TextDecoder("utf-8", { fatal: true }).decode(data);
	let escaped = false;
	for (const c of source) {
		need(c !== "\0", "JSON syntax");
		need(!(escaped && c === "u"), "Unicode escapes unsupported in native JSON");
		escaped = !escaped && c === "\\";
	}
	const root = object(JSON.parse(source));
	duplicates(source, schema);
	let count = 0;
	const pending = [[root, 0]];
	while (pending.length) {
		const [value, depth] = pending.pop();
		need(++count <= PROPERTY_COUNT, "JSON property limit");
		if (typeof value === "string") text$2(value);
		if (value !== null && typeof value === "object") {
			need(depth < MAX_DEPTH$1, "JSON nesting limit");
			const values = Object.values(value);
			need(values.length <= (Array.isArray(value) ? LIST_COUNT : 34), "JSON capacity");
			if (!Array.isArray(value)) need(Object.keys(value).every((key) => key.length <= 31), "JSON field name limit");
			pending.push(...values.map((v) => [v, depth + 1]));
		}
	}
	need(root["schema"] === schema, "unsupported JSON schema");
	need(root["schema_version"] === 1, "unsupported JSON schema version");
	return root;
}
function scalar(key, value) {
	if (numbers.has(key) || optionalNumbers.has(key)) {
		if (value === null && optionalNumbers.has(key)) return "-";
		const n = uint(value);
		return addresses.has(key) ? `0x${n.toString(16).padStart(8, "0")}` : String(n);
	}
	if (lists.has(key)) {
		need(Array.isArray(value) && value.length <= LIST_COUNT, "JSON list type or limit");
		const items = value.map((v) => text$2(v));
		items.forEach((v) => need(v && !v.includes(","), "JSON list item"));
		return items.join(",") || "-";
	}
	if (key === "catalog_number") {
		if (value === null) return "-";
		need(Array.isArray(value) && value.length === 2, "JSON catalog_number pair");
		return value.map(uint).join(",");
	}
	if (key === "cpu_peak_percent") {
		need(typeof value === "number" && Number.isFinite(value), "JSON CPU percent");
		return String(value);
	}
	return text$2(value);
}
function nativePackageText(data) {
	const root = parseNative(data, PACKAGE_SCHEMA);
	const fields = Object.entries(root).filter(([k]) => !["schema", "schema_version"].includes(k));
	need(root["type"] !== void 0 && fields.length <= FIELD_COUNT, "JSON package fields");
	const result = fields.map(([key, value]) => {
		need(/^[a-z0-9_]{1,31}$/.test(key), "JSON field name");
		const rendered = scalar(key, value);
		need(rendered.length <= 127, "JSON field value limit");
		return `${key}=${rendered}\n`;
	}).join("");
	need(result.length <= 4096, "JSON capacity");
	return new TextEncoder().encode(result);
}
function nativePackageDocument(fields) {
	const result = {
		schema: PACKAGE_SCHEMA,
		schema_version: 1
	};
	for (const [key, initial] of Object.entries(fields)) {
		if (initial === void 0 || initial === null) continue;
		let value = initial;
		if (numbers.has(key) || optionalNumbers.has(key)) value = value === "-" && optionalNumbers.has(key) ? null : Number(value);
		else if (lists.has(key)) value = value === "" || value === "-" ? [] : String(value).split(",");
		else if (key === "catalog_number") value = value === "-" ? null : String(value).split(",").map(Number);
		else if (key === "cpu_peak_percent") value = Number(value);
		result[key] = value;
	}
	const data = new TextEncoder().encode(`${JSON.stringify(result)}\n`);
	nativePackageText(data);
	return data;
}
/** Pack names (a pack folder, or the .tfw it is in): printable ASCII without / \\ : , ", at most 63 bytes, not
* ending in . or a space; no duplicates. */
function packNames(names) {
	need(Array.isArray(names) && names.length <= LIST_COUNT, "JSON pack list");
	for (const name of names) need(typeof name === "string" && name.length > 0 && name.length <= 63 && /^[\x20-\x7e]+$/.test(name) && !/[/\\:,"]/.test(name) && !/[. ]$/.test(name), "JSON pack name");
	need(new Set(names).size === names.length, "duplicate JSON pack");
	return names;
}
/** desired.packs (the packs turned on; one list for every base) and desired.deleted (delete marks) as the
* text view's packs= and deleted= lines; none when absent or empty. */
function packLines(desired) {
	const lines = [];
	const packs = desired["packs"];
	if (packs !== void 0) lines.push(`packs=${packNames(packs).join(",")}\n`);
	for (const key of ["deleted", "off"]) {
		const names = packNames(desired[key] ?? []);
		if (names.length) lines.push(`${key}=${names.join(",")}\n`);
	}
	return lines;
}
function nativeConfigText(data) {
	const root = parseNative(data, CONFIG_SCHEMA), desired = object(root["desired"]);
	const lines = ["format=1\n"];
	for (const key of [
		"base",
		"profile",
		"generation",
		"memory"
	]) {
		const value = text$2(desired[key], 31);
		if (key !== "memory") need((key === "base" ? /^[a-z0-9_-]*$/ : /^(?:[a-z0-9][a-z0-9._-]*)?$/).test(value), "JSON configuration identifier");
		need(key !== "memory" || ["standard", "expanded"].includes(value), "JSON memory choice");
		lines.push(`${key}=${value}\n`);
	}
	need(typeof desired["unverified"] === "boolean", "JSON unverified boolean");
	lines.push(`unverified=${desired["unverified"] ? 1 : 0}\n`);
	const safe = desired["safe"] === void 0 ? false : desired["safe"];
	need(typeof safe === "boolean", "JSON safe boolean");
	if (safe) lines.push("safe=1\n");
	need(root["built"] !== void 0, "JSON built object or null");
	if (root["built"] !== null) {
		const built = object(root["built"]);
		for (const key of [
			"base",
			"generation",
			"memory",
			"slot",
			"sha256"
		]) text$2(built[key], key === "sha256" ? 64 : 31);
		need(["standard", "expanded"].includes(String(built["memory"])) && ["mods-a", "mods-b"].includes(String(built["slot"])), "JSON built state");
		need(/^[a-z0-9_-]+$/.test(String(built["base"])) && /^[a-z0-9][a-z0-9._-]*$/.test(String(built["generation"])) && /^[0-9a-f]{64}$/.test(String(built["sha256"])), "JSON generated build identity");
		const count = uint(built["count"]), set = uint(built["set"]);
		need(count <= LIST_COUNT, "JSON build selection count");
		lines.push(`built=${String(built["base"])} ${String(built["generation"])} ${set.toString(16).padStart(8, "0")} ${count}${built["memory"] === "expanded" ? " expanded" : ""}\nslot=${String(built["slot"])}\nstamp=${String(built["sha256"])}\n`);
	}
	const mods = desired["mods"];
	need(Array.isArray(mods) && mods.length <= LIST_COUNT, "JSON mods list");
	for (const mod of mods) need(typeof mod === "string" && mod.length <= (mod.startsWith("ext-") ? 36 : 31) && /^[a-z0-9_.-]+$/.test(mod), "JSON mod identifier");
	need(new Set(mods).size === mods.length, "duplicate JSON selection");
	lines.push(...packLines(desired));
	lines.push(`mods=${mods.join(",")}\n`);
	const result = new TextEncoder().encode(lines.join(""));
	need(result.length <= 2048, "JSON capacity");
	return result;
}
/** Device record schemas (docs/storage/native-json/device-records.md). */
var STATE_SCHEMA = "xy-forever.state";
var WORKSPACE_STATE_SCHEMA = "xy-forever.workspace-state";
var CONTENT_STATE_SCHEMA = "xy-forever.content-state";
/** A device record as the firmware writes it (json::Writer): compact, the schema identity first, one LF. */
function nativeRecord(schema, fields) {
	for (const value of Object.values(fields)) if (typeof value === "string") text$2(value);
	else if (typeof value === "number") uint(value);
	return new TextEncoder().encode(`${JSON.stringify({
		schema,
		schema_version: 1,
		...fields
	})}\n`);
}
/** A device record's fields (schema and version checked, bounded), or null when it is not one. */
function parseRecord(data, schema) {
	try {
		return parseNative(data, schema);
	} catch {
		return null;
	}
}
/** content-state.json's head (its first line: state, entry or target), or null when it is not one. */
function contentStateHead(data) {
	const end = data.indexOf(10), first = new TextDecoder().decode(end < 0 ? data : data.subarray(0, end));
	if (!first.endsWith(",\"files\":[")) return null;
	const root = parseRecord(new TextEncoder().encode(`${first}]}`), CONTENT_STATE_SCHEMA);
	if (!root) return null;
	const out = {};
	for (const [key, value] of Object.entries(root)) if (![
		"schema",
		"schema_version",
		"files"
	].includes(key) && typeof value === "string") out[key] = value;
	return out;
}
// src/package-records.ts
var NATIVE_MANIFEST = "manifest.json";
function recordName(names) {
	return new Set(names).has("manifest.json") ? NATIVE_MANIFEST : void 0;
}
/** The text view of a package record (name: its file, manifest.json); no name: data is the text view already. */
function packageText(data, name) {
	return name === void 0 ? data : nativePackageText(data);
}
function packageValues(data, name = NATIVE_MANIFEST) {
	const out = {};
	for (const line of new TextDecoder().decode(packageText(data, name)).split(/\r\n|\r|\n/)) {
		const at = line.indexOf("=");
		if (at >= 0 && !line.startsWith("#")) out[line.slice(0, at)] = line.slice(at + 1);
	}
	return out;
}
function keyValues(text) {
	const out = {};
	for (const raw of text.split("\n")) {
		const line = raw.trim();
		const at = line.indexOf("=");
		if (line && !line.startsWith("#") && at > 0) out[line.slice(0, at).trim()] = line.slice(at + 1).trim();
	}
	return out;
}
async function readLibraryEntry(client, id, options) {
	const data = await client.readFile(`${LIBRARY_ROOT}/${id}/${NATIVE_MANIFEST}`, options);
	return keyValues(new TextDecoder().decode(packageText(data, NATIVE_MANIFEST)));
}
// src/screen.ts
/** The display framebuffer (screen.read): 480 columns stored right to left, 256 RGB565 pixels each. */
var SCREEN = {
	bytes: 245760,
	width: 480,
	height: 216,
	stride: 256
};
/** Framebuffer bytes to RGBA pixels, row by row (as ImageData takes them). */
function decodeScreen(raw) {
	if (raw.length < SCREEN.bytes) throw new RangeError(`a screenshot is ${SCREEN.bytes} bytes`);
	const { width, height, stride } = SCREEN;
	const rgba = new Uint8ClampedArray(width * height * 4);
	for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) {
		const at = ((width - 1 - x) * stride + y) * 2;
		const v = raw[at] | raw[at + 1] << 8;
		const r = v >> 11, g = v >> 5 & 63, b = v & 31, o = (y * width + x) * 4;
		rgba[o] = r << 3 | r >> 2;
		rgba[o + 1] = g << 2 | g >> 4;
		rgba[o + 2] = b << 3 | b >> 2;
		rgba[o + 3] = 255;
	}
	return {
		width,
		height,
		rgba
	};
}
// src/busy.ts
/** How long a closing write window is waited out, in all, and the first and longest pause between tries. */
var BUSY_WAIT = {
	totalMs: 3e4,
	firstMs: 50,
	longestMs: 1e3
};
/** Asks job.status what a `busy` answer meant. */
async function busyCause(client, options = {}) {
	try {
		return (await client.call("job.status", { job: 0 }, { signal: options.signal })).phase < 8 ? "job" : "closing";
	} catch (error) {
		if (isXyfError(error, "busy")) return "session";
		if (isXyfError(error, "not_found")) return "closing";
		throw error;
	}
}
/**
* Runs send; while it answers `busy` only because the write window is closing, waits (doubling pauses, BUSY_WAIT)
* and sends again. Any other `busy` (a job, a package session), or one that outlasts the wait, is thrown with its
* cause in `fields.busy`.
*/
async function retryBusy(client, send, options = {}) {
	let waited = 0;
	for (let pause = BUSY_WAIT.firstMs;; pause = Math.min(pause * 2, BUSY_WAIT.longestMs)) try {
		return await send();
	} catch (error) {
		if (!isXyfError(error, "busy") || error.status === null) throw error;
		const cause = await busyCause(client, options);
		if (cause !== "closing" || waited + pause > BUSY_WAIT.totalMs) throw new XyfError("busy", error.message, {
			command: error.command,
			status: error.status,
			fields: {
				...error.fields,
				busy: cause
			},
			cause: error
		});
		await client.pause(pause, options.signal);
		waited += pause;
	}
}
/** How long a job of the OP-XY's own may show no progress (job.status steps unchanged) before afterJob gives up. */
var JOB_STALL_MS = 9e4;
/**
* Runs send; while it answers `busy` for a job (fields.busy 'job', from retryBusy: a job the OP-XY runs on its own,
* such as reading a .tfw just sent to the inbox, then saving what it found), follows job.status until that job ends
* and sends again. For reads that can wait for the device: a job with no progress for JOB_STALL_MS, or any other
* `busy`, is thrown.
*/
async function afterJob(client, send, options = {}) {
	for (;;) try {
		return await send();
	} catch (error) {
		if (!isXyfError(error, "busy") || error.fields?.["busy"] !== "job") throw error;
		await jobEnd(client, error, options);
	}
}
/** Follows job.status (the running job) until it ends; busy is thrown when it makes no progress for JOB_STALL_MS. */
async function jobEnd(client, busy, options) {
	let job = -1, steps = -1, still = 0;
	for (let pause = BUSY_WAIT.firstMs;; pause = Math.min(pause * 2, BUSY_WAIT.longestMs)) {
		const status = await client.call("job.status", { job: 0 }, { signal: options.signal });
		if (status.phase >= 8) return;
		if (status.job !== job || status.steps !== steps) {
			job = status.job;
			steps = status.steps;
			still = 0;
		} else if (still > JOB_STALL_MS) throw busy;
		await client.pause(pause, options.signal);
		still += pause;
	}
}
/** Runs send, with a closing write window (retryBusy) and a job of the OP-XY's own (afterJob) waited out. */
function whenFree(client, send, options = {}) {
	return afterJob(client, () => retryBusy(client, send, options), options);
}
/** Runs send again every pollMs while it answers `busy`, whatever the cause, for up to readMs. */
async function patient(client, { readMs, pollMs, signal }, send) {
	for (let waited = 0;; waited += pollMs) try {
		return await send();
	} catch (error) {
		if (!isXyfError(error, "busy") || waited >= readMs) throw error;
		await client.pause(pollMs, signal);
	}
}
// src/stream.ts
/** Client.writeFile: the caller checked the path (checkChange) first. */
async function writeStream(client, path, data, options = {}) {
	const crc = crc32(data);
	const call = {
		signal: options.signal,
		timeoutMs: options.timeoutMs
	};
	const digest = await sha256(data);
	const begin = () => client.call("file.write_begin", {
		path,
		size: data.length,
		crc,
		sha256: digest
	}, call);
	await whenFree(client, begin, call);
	await sendPieces(client, "file.write_data", data, options);
	options.onCheck?.();
	const reply = await writeEnd(client, path, {
		signal: options.signal,
		timeoutMs: options.timeoutMs ?? checkWaitMs(data.length)
	});
	if (reply.written !== data.length || reply.readback_crc !== crc) throw new XyfError("crc", `file.write_end ${path}: ${reply.written} of ${data.length} bytes written, read-back CRC ${reply.readback_crc.toString(16)}, expected ${crc.toString(16)}`, { command: "file.write_end" });
	const back = reply.readback_sha256;
	if (!(back?.length === digest.length && back.every((byte, index) => byte === digest[index]))) throw new XyfError("sha", `file.write_end ${path}: the read-back's SHA-256 ${back ? "differs" : "is missing"}`, { command: "file.write_end" });
	return {
		written: reply.written,
		readbackCrc: reply.readback_crc,
		hashed: true
	};
}
/**
* file.write_end, sent once more when no reply comes in call.timeoutMs (lost on the way, or a slow check). The OP-XY
* reads the next request only once the check has ended, and answers a repeat of a write_end that succeeded with the
* same reply (usb_menu_stream.cpp write_end, stream_done); after a failed one, the repeat is an error too. `busy`
* while the write window then closes is waited out (retryBusy).
*/
async function writeEnd(client, path, call) {
	try {
		return await client.call("file.write_end", void 0, call);
	} catch (error) {
		if (!isXyfError(error, "timeout")) throw error;
	}
	try {
		return await retryBusy(client, () => client.call("file.write_end", void 0, call), call);
	} catch (error) {
		if (!isXyfError(error, "timeout", "state", "busy")) throw error;
		const why = error.code === "timeout" ? "no answer" : error.message;
		throw new XyfError(error.code, `file.write_end ${path}: the OP-XY did not confirm its check of the file (asked twice, ${Math.round(call.timeoutMs / 1e3)} s each): ${why}`, {
			command: "file.write_end",
			status: error.status,
			fields: error.fields,
			cause: error
		});
	}
}
var WRITE_RETRY_MS = 350;
var WRITE_RESUMES = 4;
var WRITE_AGAIN_MS = 1e3;
var writeAgain = (copy) => copy < 3 ? WRITE_RETRY_MS : WRITE_AGAIN_MS * 2 ** (copy - WRITE_RESUMES + 1);
/**
* data in order through stage.data or file.write_data ({offset, data} -> {received}): from 1.33 (hello pipe) MAX_DATA
* pieces with pipe of them in flight, else PUT_CHUNK pieces one at a time; onProgress after each. A pipelined write
* that loses a piece (`range`) or stalls resumes at the first unconfirmed byte: one PUT_CHUNK piece alone, whose reply
* says what the device has, then PUT_CHUNK pieces in flight. After WRITE_RESUMES tries without
* progress the piece is sent in ever longer waits until the timeout is over. A resend inside what the device has is ok and leaves it unchanged; file.write_end checks the file.
*/
async function sendPieces(client, name, data, options) {
	const depth = client.info.hello.pipe;
	let step = Math.min(depth > 1 ? MAX_DATA : PUT_CHUNK, client.info.limits.payload - 4);
	let done = 0;
	const check = (received, end, ahead) => {
		if (received < end || received > (depth > 1 ? data.length : end)) throw new XyfError("protocol", `${name}: the device has ${received} bytes, expected ${end}`, { command: name });
		done = ahead ? received : end;
		options.onProgress?.(done, data.length);
	};
	if (depth <= 1 || data.length === 0) {
		for (let at = 0; at < data.length; at += step) {
			const call = {
				signal: options.signal,
				timeoutMs: options.timeoutMs
			};
			const piece = data.subarray(at, at + step);
			check((await client.call(name, {
				offset: at,
				data: piece
			}, call)).received, at + piece.length, false);
		}
		return;
	}
	const command = COMMANDS[name];
	const codec = codecs[name];
	const timeout = options.timeoutMs ?? command.timeoutMs;
	const wait = Math.min(WRITE_RETRY_MS, timeout);
	let stalled = false;
	while (done < data.length) {
		let pipelined = false;
		try {
			if (stalled) {
				const piece = data.subarray(done, done + step);
				const patience = 3 * wait + timeout;
				const call = {
					signal: options.signal,
					timeoutMs: patience,
					again: writeAgain
				};
				check((await client.call(name, {
					offset: done,
					data: piece
				}, call)).received, done + piece.length, true);
				stalled = false;
				continue;
			}
			pipelined = true;
			let sent = done, answered = done;
			await client.link.pipeline(command.type, {
				depth,
				timeoutMs: wait,
				resendMs: wait,
				signal: options.signal,
				next: () => {
					if (sent >= data.length) return null;
					const payload = codec.encodeRequest({
						offset: sent,
						data: data.subarray(sent, sent + step)
					});
					sent = Math.min(sent + step, data.length);
					return payload;
				},
				reply: (payload) => {
					const decoded = codec.decodeReply(payload);
					if (!decoded.ok) throw statusError(command.name, decoded.status, decoded.fields);
					answered = Math.min(answered + step, data.length);
					check(decoded.fields.received, answered, false);
					return true;
				}
			});
		} catch (error) {
			const timedOut = isXyfError(error, "timeout");
			if (!(timedOut || pipelined && isXyfError(error, "range")) || stalled || timeout <= wait) throw error;
			stalled = true;
			if (timedOut) await client.link.transport.pause?.(WRITE_RETRY_MS);
			step = Math.min(step, PUT_CHUNK);
		}
	}
}
// src/write-area.ts
/**
* Where the device allows changes (file.write_staged, file.delete, file.rmdir, file.mkdir, file.rename, file.copy's
* target): all of /yaffs2, except the names in PROTECTED_NAMES; all of /fat32 (the user files).
*/
var WRITE_ROOTS = ["/yaffs2/", "/fat32/"];
/** Never changed by hand (any ASCII case): the dev-menu marker, and the stock updater's inbox and all below it. */
var PROTECTED_NAMES = ["/yaffs2/bootloader.dev", "/yaffs2/upgrade"];
/**
* Whether the device's write check can pass path (as clients/python/src/xy_forever/host_write.py in_write_area): below /yaffs2/ or /fat32/,
* no empty, "." or ".." part, not /yaffs2/bootloader.dev, not /yaffs2/upgrade or below it (ASCII case ignored). The device
* checks again and stays the authority; this only refuses early what it would refuse.
*/
function inWriteArea(path) {
	const root = WRITE_ROOTS.find((r) => path.startsWith(r));
	if (root === void 0) return false;
	const parts = path.slice(root.length).split("/");
	if (!parts.every((p) => p !== "" && p !== "." && p !== "..")) return false;
	const first = (parts[0] ?? "").toLowerCase();
	return root === "/fat32/" || first !== "upgrade" && !(parts.length === 1 && first === "bootloader.dev");
}
// src/file-reason.ts
var STATUSES_BY_NAME = new Map(STATUSES.map((s) => [s.name, s.doc]));
var CHANGES = /* @__PURE__ */ new Set([
	"file.write_staged",
	"file.delete",
	"file.rmdir",
	"file.mkdir",
	"file.rename"
]);
var FS_ERRORS = {
	2: "no such file or folder",
	17: "the name exists already",
	20: "not a folder",
	21: "a folder, not a file",
	22: "a folder cannot move into itself",
	93: "the folder is not empty"
};
/** A `busy` answer by its cause (busy.ts asks job.status; `unknown`: not asked). */
var BUSY = {
	job: "the OP-XY is running a job (changing content); try again when it ends",
	session: "a package session holds the OP-XY's storage; file.copy and other commands outside the session wait for it: try again when it ends (an abandoned one ends after 10 s)",
	closing: "the OP-XY is still closing its last write (it can take up to half a minute); try again",
	unknown: "the OP-XY is busy: a job or a package change is running, or it is still closing its last write; try again shortly"
};
/** A file command's device error in plain words (the status and the file system's error number). */
function fileReason(error) {
	const reason = plainReason(error);
	return error.command === "file.copy" && error.fields?.["partial"] === 1 ? `${reason}; a partial target may remain` : reason;
}
function plainReason(error) {
	const change = error.command !== null && CHANGES.has(error.command);
	const errno = typeof error.fields?.["error"] === "number" ? error.fields["error"] : 0;
	const roots = `/yaffs2/ or /fat32/, never ${PROTECTED_NAMES.join(" or ")} (or inside it)`;
	switch (error.code) {
		case "refused": return change ? `the OP-XY changes files only under ${roots}, at most 6 folders deep in /yaffs2` : error.command === "file.copy" ? `the OP-XY copies only a file it may read, to a path under ${roots}` : "the OP-XY refuses this path (outside /yaffs2 and /fat32, an empty, \".\" or \"..\" part, or a control character)";
		case "not_found": return error.command === "file.mkdir" ? "the parent folder does not exist" : error.command === "file.list" || error.command === "file.rmdir" ? "no such folder" : error.command === "file.rename" ? "no such file or folder, or the target's folder does not exist" : error.command === "file.copy" ? "no such file, or the target's folder does not exist" : "no such file";
		case "state": return error.command === "file.rmdir" ? "the folder is not empty: remove what it holds first" : error.command === "file.rename" || error.command === "file.copy" ? "the target exists already (nothing replaced)" : error.command === "file.write_staged" ? "nothing complete is staged" : "the device was not ready (send hello first)";
		case "storage": return FS_ERRORS[errno] ?? `the device's file system failed${errno ? ` (error ${errno})` : ""}`;
		case "bad_request": return "a malformed path (too long, or an empty, \".\" or \"..\" part)";
		case "link": return "processor A did not answer; try again, or restart the OP-XY";
		case "busy": return BUSY[String(error.fields?.["busy"])] ?? BUSY["unknown"];
		case "crc": return error.command === "file.copy" ? "the copy read back differs from the source" : "the file read back differs from what was sent";
		case "too_large": return error.command === "file.copy" ? "the file is larger than the OP-XY copies at a time (hello stage=)" : STATUSES_BY_NAME.get(error.code) ?? "too large";
		default: return STATUSES_BY_NAME.get(error.code) ?? `the device answered ${error.code}`;
	}
}
// src/client.ts
/**
* The oldest protocol this client manages a device on: XY Forever 0.5.0's, the pinned release, as for xyf. Raise it only together with a pinned release that speaks the
* new floor (the website installs and updates to that release; a web test holds it to web/src/install/release.json's
* `protocol`): a device below it gets its update alone. A command added later is found through hello's `cmds`, never
* by a version.
*/
var OLDEST_PROTOCOL = "1.48";
/** What an outdated OP-XY is still sent: hello and the update (stage the new build, install it, restart). Every one is
* in protocol 1.0. */
var UPDATE_COMMANDS = /* @__PURE__ */ new Set([
	"hello",
	"stage.begin",
	"stage.data",
	"stage.end",
	"boot.install",
	"device.reboot"
]);
var KINDS = [
	"file",
	"folder",
	"other"
];
/** file.copy: the host waits the command's timeout plus 1 s per this many bytes (xyf_dev/host/xyf_host.py COPY_RATE). */
var COPY_RATE = 1e4;
var STATE_FILES = [`${XYF_ROOT}/state-a.json`, `${XYF_ROOT}/state-b.json`];
var EMPTY = /* @__PURE__ */ new Uint8Array(0);
function sleep(ms, signal) {
	return new Promise((resolve, reject) => {
		const timer = setTimeout(() => {
			signal?.removeEventListener("abort", stop);
			resolve();
		}, ms);
		const stop = () => {
			clearTimeout(timer);
			reject(new XyfError("aborted", "cancelled", { cause: signal?.reason }));
		};
		signal?.addEventListener("abort", stop, { once: true });
	});
}
function concat(parts) {
	const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
	let at = 0;
	for (const p of parts) {
		out.set(p, at);
		at += p.length;
	}
	return out;
}
async function sha256(data) {
	return new Uint8Array(await globalThis.crypto.subtle.digest("SHA-256", data.slice()));
}
/** Lowercase hex of bytes. */
function hex(bytes) {
	return [...bytes].map((b) => b.toString(16).padStart(2, "0")).join("");
}
function number(text, fallback) {
	return text !== void 0 && /^[0-9]+$/.test(text) ? parseInt(text, 10) : fallback;
}
/** Any 1.x device with a command list (an earlier minor than this client's is `outdated`); anything else is an error
* naming what to update. */
function deviceInfo(hello) {
	if (hello.major !== "1") throw new XyfError("protocol", `the device speaks protocol ${hello.proto}; this client speaks 1.x: update this app`);
	if (hello.cmds === null) throw new XyfError("update_required", `this OP-XY runs an old XY Forever (protocol ${hello.proto}): update XY Forever to use this app`);
	const k = hello.keys;
	return {
		hello,
		proto: hello.proto,
		version: k["version"] ?? null,
		image: k["image"] ?? null,
		mode: k["mode"] ?? null,
		dev: k["dev"] === "1",
		ask: k["confirm"] === "1",
		trust: k["trust"] ?? null,
		serial: k["serial"] !== "off",
		outdated: number(hello.proto.split(".")[1], 0) < number(OLDEST_PROTOCOL.split(".")[1], 0),
		limits: {
			payload: number(k["payload"], MAX_PAYLOAD),
			read: number(k["read"], MAX_READ),
			stage: number(k["stage"], MAX_STAGE)
		}
	};
}
/**
* hello's resend while searching: after a restart the menu answers about 0.2 s after its port appears and drops the
* hellos before that, so this interval is the wait (500 ms cost about 350 ms per reconnect on the device). A late
* extra reply has an old seq and is dropped.
*/
var HELLO_EVERY_MS = 100;
/** Opens the transport and sends hello every helloEveryMs until the device answers. */
async function handshake(open, options) {
	const timeoutMs = options.timeoutMs ?? 1e4, every = options.helloEveryMs ?? HELLO_EVERY_MS, signal = options.signal;
	const deadline = Date.now() + timeoutMs;
	let last;
	while (Date.now() < deadline) {
		if (signal?.aborted) throw new XyfError("aborted", "cancelled", { cause: signal.reason });
		let transport;
		try {
			transport = await open(signal);
		} catch (error) {
			if (isXyfError(error, "aborted", "in_use")) throw error;
			last = error;
			await sleep(Math.max(0, Math.min(100, deadline - Date.now())), signal);
			continue;
		}
		const link = new Link(transport, options.trace ?? null);
		try {
			while (!link.closed && Date.now() < deadline) {
				let reply;
				try {
					reply = decodeHelloReply(await link.request(TYPE.hello, EMPTY, {
						timeoutMs: Math.max(1, Math.min(every, deadline - Date.now())),
						signal
					}));
				} catch (error) {
					if (!isXyfError(error, "timeout", "disconnected")) throw error;
					last = error;
					continue;
				}
				if (reply.ok) return [link, deviceInfo(parseHello(reply.fields.info))];
				last = statusError("hello", reply.status);
				await sleep(every, signal);
			}
		} catch (error) {
			await link.close();
			if (error instanceof XyfError) throw error;
			throw new XyfError("protocol", `hello: unreadable reply: ${error.message}`, { cause: error });
		}
		await link.close();
	}
	throw new XyfError("timeout", `XY Forever did not answer within ${timeoutMs} ms: is the OP-XY in the XY Forever menu?`, { cause: last });
}
/**
* Read-only commands sent once more when their reply does not come within RESEND_MS: on the Web Serial path
* about one reply in 250-300 lost its tail before the page read it (the device sent it whole), and waiting the full
* timeout for it stalled a package push. A second request of the same kind gets the same answer; the first one's late
* reply, if any, has the old seq and is dropped. Nothing that changes the device is ever sent twice this way.
*/
var RESENT = /* @__PURE__ */ new Set([
	"diag.status",
	"file.read",
	"file.read_stream",
	"screen.read",
	"file.list",
	"job.status",
	"package.list",
	"state.get",
	"storage.space",
	"config.get",
	"battery.get"
]);
/** The first try's wait for a resent command: its replies take milliseconds (at most 36 ms seen on a device). */
var RESEND_MS = 3e3;
/**
* The wait for a check that reads a whole stored file on the OP-XY (file.hash, file.write_end), for size bytes: 30 s
* (a write window's close, a yaffs checkpoint, takes up to about 17 s) plus 2 MB a second, under half the pace seen
* on a device (226 MB hashed in 46 s, about 4.9 MB a second). These are not RESENT, as they can take long: a lost
* reply costs this wait, then the request goes once more (fileSha256, writeStream).
*/
function checkWaitMs(size) {
	return 3e4 + Math.ceil(size / 2e3);
}
/** The pause between file.hash requests answered `busy` (an earlier hash still runs). */
var HASH_BUSY_MS = 1e3;
var READ_RETRY_MS = 100;
var READ_RESUMES = 4;
var READ_AGAIN_MS = 1e3;
var readAgain = (copy) => copy < 3 ? READ_RETRY_MS : READ_AGAIN_MS * 2 ** (copy - READ_RESUMES + 1);
/** Sends one command after the cmds check; resolves with its ok fields, or throws XyfError. */
async function invoke(client, command, codec, request, options = {}) {
	if (client.info.outdated && !UPDATE_COMMANDS.has(command.name)) throw new XyfError("update_required", `this OP-XY's XY Forever (${client.info.version ?? "old"}, protocol ${client.info.proto}) is older than this app manages (protocol ${OLDEST_PROTOCOL}): update XY Forever`, { command: command.name });
	if (command.name !== "hello" && !client.info.hello.answers(command.type)) throw new XyfError("update_required", `this OP-XY's XY Forever (${client.info.version ?? "old"}) does not answer ${command.name}: update XY Forever`, { command: command.name });
	const payload = codec.encodeRequest(request);
	let decoded, asking = false;
	try {
		for (;;) {
			const reply = await requestOnce(client.link, command, payload, options);
			try {
				decoded = codec.decodeReply(reply);
			} catch (error) {
				throw new XyfError("protocol", `${command.name}: unreadable reply: ${error.message}`, {
					command: command.name,
					cause: error
				});
			}
			if (decoded.ok || command.name === "hello") break;
			if (decoded.status === STATUS.not_ready) {
				await client.pause(500, options.signal);
				continue;
			}
			if (decoded.status !== STATUS.waiting) break;
			if (!asking) client.asking(asking = true);
			await sleep(500, options.signal);
		}
	} finally {
		if (asking) client.asking(false);
	}
	if (!decoded.ok) throw statusError(command.name, decoded.status, decoded.fields);
	return decoded.fields;
}
/** One request; a read-only one sent once more when its first reply does not come in RESEND_MS (RESENT). */
async function requestOnce(link, command, payload, options) {
	const timeoutMs = options.timeoutMs ?? command.timeoutMs;
	if (options.again) return link.request(command.type, payload, {
		...options,
		timeoutMs
	});
	if (RESENT.has(command.name) && timeoutMs > 3e3) try {
		return await link.request(command.type, payload, {
			timeoutMs: RESEND_MS,
			signal: options.signal
		});
	} catch (error) {
		if (!isXyfError(error, "timeout")) throw error;
	}
	return link.request(command.type, payload, {
		timeoutMs,
		signal: options.signal
	});
}
var Client = class Client {
	current;
	infoNow;
	open;
	options;
	logListeners = /* @__PURE__ */ new Set();
	progressListeners = /* @__PURE__ */ new Set();
	askListeners = /* @__PURE__ */ new Set();
	/** Finds the device and says hello; throws XyfError `update_required` for a device without a command list. */
	static async connect(open, options = {}) {
		const [link, info] = await handshake(open, options);
		return new Client(open, options, link, info);
	}
	constructor(open, options, link, info) {
		this.open = open;
		this.options = options;
		this.current = link;
		this.infoNow = info;
		this.attach(link);
	}
	get info() {
		return this.infoNow;
	}
	get link() {
		return this.current;
	}
	get connected() {
		return !this.current.closed;
	}
	/** A pause between polls: ms of the device's time (the transport's pause, the simulator's clock), else of wall
	* time. Rejects with XyfError `aborted` when signal fires first. */
	async pause(ms, signal) {
		const transport = this.current.transport;
		if (!transport.pause) return sleep(ms, signal);
		if (signal?.aborted) throw new XyfError("aborted", "cancelled", { cause: signal.reason });
		await transport.pause(ms);
	}
	/** log events (install progress lines); returns the unsubscribe function. */
	onLog(listener) {
		this.logListeners.add(listener);
		return () => this.logListeners.delete(listener);
	}
	/** Progress events (boot.install and boot.uninstall: sectors written, then read back); returns the
	* unsubscribe function. */
	onProgress(listener) {
		this.progressListeners.add(listener);
		return () => this.progressListeners.delete(listener);
	}
	/**
	* The device asks "Allow this computer to control your OP-XY?" (true: show ASK_TEXT, the call waits for the
	* answer and sends again) or no longer does for that call (false); returns the unsubscribe function.
	*/
	onAsk(listener) {
		this.askListeners.add(listener);
		return () => this.askListeners.delete(listener);
	}
	/** @internal invoke's news for onAsk listeners. */
	asking(on) {
		for (const listener of this.askListeners) listener(on);
	}
	/** After a restart: waits up to goneMs for the old link to drop, then finds the device again. */
	async reconnect(options = {}) {
		if (!this.current.closed) await this.current.waitClosed(options.goneMs ?? 0);
		await this.current.close();
		const [link, info] = await handshake(this.open, {
			...this.options,
			...options
		});
		this.current = link;
		this.infoNow = info;
		this.attach(link);
		return info;
	}
	close() {
		return this.current.close();
	}
	/** Any product command by name, typed from the spec. */
	async call(name, request, options = {}) {
		return await invoke(this, COMMANDS[name], codecs[name], request, options);
	}
	/** hello again: a liveness check that also refreshes info. */
	async status(options = {}) {
		this.infoNow = deviceInfo(parseHello((await this.call("hello", void 0, options)).info));
		return this.infoNow;
	}
	/** One ranged read: up to length (at most info.limits.read) bytes from offset; fewer at the end. */
	async readRange(path, offset, length, options = {}) {
		if (!this.masked) return (await this.fileCall("file.read", {
			path,
			offset,
			length
		}, path, options)).data;
		return unmask((await this.fileCall("file.read_stream", {
			path,
			offset,
			length,
			masked: 1
		}, path, options)).data);
	}
	/** Whether file bytes can come without a 0xFF (mask.ts); older devices send them as they are. */
	get masked() {
		const { hello, proto } = this.infoNow;
		return hello.answers(COMMANDS["file.read_stream"].type) && number(proto.split(".")[1], 0) >= 53;
	}
	/**
	* A whole file of any size, until a short piece: a read stream (file.read_stream: the file kept open on the device, up
	* to MAX_DATA bytes per piece with hello `pipe` of them in flight).
	*/
	async readFile(path, options = {}) {
		const depth = this.infoNow.hello.pipe;
		const command = COMMANDS["file.read_stream"];
		const codec = codecs["file.read_stream"];
		const masked = this.masked;
		const ask = (offset) => ({
			path,
			offset,
			length: step,
			...masked && { masked: 1 }
		});
		const parts = [];
		let done = 0;
		let step = depth > 1 ? MAX_DATA : this.infoNow.limits.read;
		const timeout = options.timeoutMs ?? command.timeoutMs;
		const wait = Math.min(READ_RETRY_MS, timeout);
		const patience = 3 * wait + (timeout > 3e3 ? RESEND_MS : 0) + timeout;
		let stalled = false;
		const accept = (reply) => {
			const data = masked ? unmask(reply) : reply;
			parts.push(data);
			done += data.length;
			options.onProgress?.(done, null);
			return data.length === step;
		};
		for (;;) try {
			const first = await this.fileCall("file.read_stream", ask(done), path, {
				...stalled ? {
					timeoutMs: patience,
					again: readAgain
				} : { timeoutMs: wait },
				signal: options.signal
			});
			stalled = false;
			if (!accept(first.data)) break;
			let next = done;
			await this.link.pipeline(command.type, {
				depth,
				timeoutMs: wait,
				resendMs: wait,
				signal: options.signal,
				next: () => {
					const payload = codec.encodeRequest(ask(next));
					next += step;
					return payload;
				},
				reply: (payload) => {
					const decoded = codec.decodeReply(payload);
					if (!decoded.ok) throw statusError(command.name, decoded.status, decoded.fields);
					return accept(decoded.fields.data);
				}
			});
			break;
		} catch (error) {
			if (!isXyfError(error, "timeout") || stalled || timeout <= wait) throw plainFileError(error, path);
			stalled = true;
			step = Math.min(step, MAX_READ);
		}
		return concat(parts);
	}
	/**
	* The SHA-256 of the file stored at path: hashed on the OP-XY (file.hash), so nothing comes back over USB. size: the
	* bytes expected (the device's time limit). A `too_large` file is no failure and no mismatch: it is read back and
	* hashed here.
	*/
	async fileSha256(path, size, options = {}) {
		const call = {
			signal: options.signal,
			timeoutMs: options.timeoutMs ?? checkWaitMs(size)
		};
		try {
			return (await this.hashFile(path, call)).sha256;
		} catch (error) {
			if (!isXyfError(error) || error.code !== "too_large" || error.command !== "file.hash") throw error;
			return sha256(await this.readFile(path, options));
		}
	}
	/**
	* file.hash, asked once more when no reply comes in call.timeoutMs: the reply was lost on the way, or the hash runs
	* slow. A hash changes nothing, so the second request is safe: the device answers `busy` to it while the first one
	* still runs (waited out, at most as long again), then hashes the file again.
	*/
	async hashFile(path, call) {
		try {
			return await this.fileCall("file.hash", { path }, path, call);
		} catch (error) {
			if (!isXyfError(error, "timeout")) throw error;
		}
		for (let waited = 0;; waited += HASH_BUSY_MS) try {
			return await this.call("file.hash", { path }, call);
		} catch (error) {
			if (isXyfError(error, "busy") && waited < call.timeoutMs) {
				await this.pause(HASH_BUSY_MS, call.signal);
				continue;
			}
			if (isXyfError(error, "timeout", "busy")) throw new XyfError("timeout", `file.hash ${path}: the OP-XY did not finish checking the file (asked twice, ${Math.round(call.timeoutMs / 1e3)} s each)`, {
				command: "file.hash",
				cause: error
			});
			throw plainFileError(error, path);
		}
	}
	/** The raw framebuffer (SCREEN.bytes); decodeScreen() turns it into pixels. */
	async screenshot(options = {}) {
		const out = new Uint8Array(SCREEN.bytes);
		for (let done = 0; done < SCREEN.bytes;) {
			const { pixels } = await this.call("screen.read", { offset: done }, options);
			if (pixels.length === 0) throw new XyfError("protocol", `screen.read at ${done}: no data`, { command: "screen.read" });
			out.set(pixels.subarray(0, SCREEN.bytes - done), done);
			done += pixels.length;
			options.onProgress?.(Math.min(done, SCREEN.bytes), SCREEN.bytes);
		}
		return out;
	}
	/** Stages data in the device's RAM (stage.begin, stage.data in chunks, stage.end); a `busy` at the start is waited
	* out (waited). */
	async stage(data, options = {}) {
		const limit = this.infoNow.limits.stage;
		if (data.length === 0 || data.length > limit) throw new XyfError("too_large", `stage: ${data.length} bytes; this OP-XY takes 1 to ${limit} bytes at a time (hello stage=)`, { command: "stage.begin" });
		const staged = {
			size: data.length,
			crc32: crc32(data),
			sha256: await sha256(data)
		};
		await this.waited("stage.begin", staged, options);
		try {
			await sendPieces(this, "stage.data", data, options);
		} catch (error) {
			if (options.signal?.aborted) await this.call("stage.end", void 0, { timeoutMs: 2e3 }).catch(() => {});
			throw error;
		}
		await this.call("stage.end", void 0, options);
		return staged;
	}
	/**
	* Destructive: creates or replaces the file at path (under WRITE_ROOTS; missing folders are created)
	* and checks the device's count and read-back CRC: streamed into tmp/ and renamed onto path in
	* one step, any size (stream.ts). Outside WRITE_ROOTS: `refused` here (status null), nothing sent. Ask first.
	*/
	async writeFile(path, data, options = {}) {
		checkChange("file.write_staged", path, path);
		return writeStream(this, path, data, options);
	}
	/** Every entry of a folder, in the device's order (file.list, page by page to the end). */
	async listDir(path, options = {}) {
		const out = [];
		for (;;) {
			const page = await this.fileCall("file.list", {
				path,
				skip: out.length
			}, path, options);
			const entries = parseEntries(page.entries);
			if (entries.length !== page.count) throw new XyfError("protocol", `file.list ${path}: ${page.count} entries announced, ${entries.length} decoded`, { command: "file.list" });
			out.push(...entries);
			if (!page.more) return out;
		}
	}
	/** Destructive: deletes one file (under WRITE_ROOTS). Show the user the path and ask first. */
	async deleteFile(path, options = {}) {
		await this.changePath("file.delete", path, options);
	}
	/** Destructive: removes one empty folder (under WRITE_ROOTS); one with entries is `state`. Ask first. */
	async removeDir(path, options = {}) {
		await this.changePath("file.rmdir", path, options);
	}
	/** Destructive: creates one folder (under WRITE_ROOTS); its parent must exist (`not_found`), the name must not (`storage`). */
	async makeDir(path, options = {}) {
		await this.changePath("file.mkdir", path, options);
	}
	/** file.delete, file.rmdir or file.mkdir of path, bound to the path's SHA-256; outside WRITE_ROOTS: `refused` here. */
	async changePath(name, path, options) {
		checkChange(name, path, path);
		await this.fileCall(name, {
			path,
			sha256: await sha256(new TextEncoder().encode(path))
		}, path, options);
	}
	/** A file command whose device errors carry a plain reason (fileReason) and the path in the message; `busy` is
	* waited out (busy.ts): while the write window closes, and while a job runs to its end (such as the OP-XY's own read
	* of a .tfw just sent), one that stalls is `busy`. Every file command waits here, so none needs its own wait. */
	async fileCall(name, request, path, options) {
		try {
			return await this.waited(name, request, options);
		} catch (error) {
			throw plainFileError(error, path);
		}
	}
	/** call, with `busy` waited out (busy.ts): while the write window closes, and while a job of the OP-XY's own runs to
	* its end (such as the save of a startup pick at its quiet moment); one that stalls is `busy`. */
	async waited(name, request, options) {
		return await whenFree(this, () => this.call(name, request, options), options);
	}
	/**
	* Destructive: renames or moves a file or a whole folder (file.rename, 1.8). Both paths under
	* WRITE_ROOTS (else `refused` here, nothing sent), and on the same one: never between /yaffs2 and /fat32;
	* the target must not exist (`state`, nothing replaced) and its parent must (`not_found`); a folder into itself is
	* `storage`. Ask first.
	*/
	async renamePath(source, target, options = {}) {
		const label = `${source} -> ${target}`;
		checkChange("file.rename", source, label);
		checkChange("file.rename", target, label);
		if (source.split("/")[1] !== target.split("/")[1]) throw new XyfError("refused", `file.rename ${label}: the OP-XY never moves between /yaffs2 and /fat32`, { command: "file.rename" });
		await this.fileCall("file.rename", {
			source,
			target,
			sha256: await sha256(pathPair(source, target))
		}, label, options);
	}
	/**
	* Destructive: copies one file on the device (file.copy, 1.9; the bytes never cross USB): at most
	* info.limits.stage bytes (`too_large`); the target under WRITE_ROOTS (else `refused` here, nothing
	* sent), not existing (`state`), its folder existing (`not_found`). Waits the command's timeout
	* plus 1 s per 10000 bytes of size (default: the source's size from its folder's listing).
	* The copy discards anything staged before. Ask first.
	*/
	async copyFile(source, target, options = {}) {
		const label = `${source} -> ${target}`;
		checkChange("file.copy", target, label);
		let timeoutMs = options.timeoutMs;
		if (timeoutMs === void 0) {
			const size = options.size ?? (await this.entryOf(source, options))?.size ?? 0;
			timeoutMs = COMMANDS["file.copy"].timeoutMs + Math.ceil(size * 1e3 / COPY_RATE);
		}
		return { bytes: (await this.fileCall("file.copy", {
			source,
			target,
			sha256: await sha256(pathPair(source, target))
		}, label, {
			signal: options.signal,
			timeoutMs
		})).bytes };
	}
	/**
	* Destructive: copies a file, or a folder and everything in it, as `xyf-host cp -r`: a folder is
	* makeDir of the target, then copyTree of each entry of its listing (an entry neither file nor
	* folder is skipped); a file is copyFile. The target must not exist; one inside the source is a
	* RangeError, nothing sent. Stops at the first failure (what was copied stays). Progress: bytes
	* copied so far. Ask first.
	*/
	async copyTree(source, target, options = {}) {
		source = source.replace(/\/+$/, "");
		target = target.replace(/\/+$/, "");
		if (target === source || target.startsWith(source + "/")) throw new RangeError(`copyTree: the target ${target} is inside the source ${source}`);
		const entry = await this.entryOf(source, options);
		if (entry === null) throw new XyfError("not_found", `file.list ${source}: no such file or folder`, { command: "file.list" });
		if (entry.kind === "folder") checkChange("file.mkdir", target, target, await foldersBelow((p) => this.listDir(p, options), source));
		const done = {
			files: 0,
			bytes: 0
		};
		await this.copyEntry(source, target, entry, done, options);
		return done;
	}
	async copyEntry(source, target, entry, done, options) {
		const call = {
			signal: options.signal,
			timeoutMs: options.timeoutMs
		};
		if (entry.kind === "file") {
			done.bytes += (await this.copyFile(source, target, {
				...call,
				size: entry.size
			})).bytes;
			done.files += 1;
			options.onProgress?.(done.bytes, null);
		} else if (entry.kind === "folder") {
			await this.makeDir(target, call);
			for (const inner of await this.listDir(source, call)) await this.copyEntry(`${source}/${inner.name}`, `${target}/${inner.name}`, inner, done, options);
		}
	}
	/** The entry for path in its folder's listing, or null when the folder does not hold it. */
	async entryOf(path, options) {
		const at = path.lastIndexOf("/");
		const parent = path.slice(0, at) || "/yaffs2", name = path.slice(at + 1);
		const call = {
			signal: options.signal,
			timeoutMs: options.timeoutMs
		};
		return (await this.listDir(parent, call)).find((e) => e.name === name) ?? null;
	}
	/** Destructive: installs the staged XY Forever build (sha256: the staged image's, again). Takes minutes. */
	bootInstall(sha, options = {}) {
		return this.call("boot.install", { sha256: sha }, options);
	}
	/** Restarts the device (to the menu, or the default firmware), once it is not busy (waited), and waits up to goneMs
	* for the link to drop. */
	async reboot(to = "menu", options = {}) {
		await this.waited("device.reboot", { target: to === "os" ? 1 : 2 }, options);
		if (!await this.current.waitClosed(options.goneMs ?? 5e3)) await this.current.close();
	}
	/**
	* Boots the startup firmware as m4 on the menu does: the saved changes (content packs) are applied first, on the
	* menu's progress screen (menu.converge mode 0 reports it), then the menu closes and the link drops. Or a dry run of
	* that boot. Sent once the device is not busy (waited: a pick's save). startFirmware follows it to its end.
	*/
	async continueBoot(options = {}) {
		const { dryRun, ...call } = options;
		await this.waited("menu.continue", { mode: dryRun ? 1 : 0 }, call);
	}
	/**
	* Boots library entry id once (1.7); the startup firmware stays. The menu closes, USB goes
	* away (this waits up to goneMs for the link to drop) and the OS does not answer this client. Back
	* to XY Forever needs the user: power off, power on holding PLAY. confirm must
	* be true (as the host tool's --yes-boot); without it nothing is sent.
	*/
	async libraryBoot(id, options) {
		if (options?.confirm !== true) throw new TypeError("libraryBoot: pass { confirm: true } to boot (the device leaves XY Forever)");
		await this.call("library.boot", {
			id,
			sha256: await sha256(new TextEncoder().encode(id))
		}, options);
		if (!await this.current.waitClosed(options.goneMs ?? 5e3)) await this.current.close();
	}
	/** Stay in the XY Forever menu across restarts until power-off; once the device is not busy (waited). */
	async hold(on, options = {}) {
		await this.waited("service.hold", { on: on ? 1 : 0 }, options);
	}
	/** Is the .tfw at path official, and do the device's own keys open it? Reads only, once the device is not busy
	* (waited). */
	async tfwCheck(path, options = {}) {
		const r = await this.waited("tfw.check", { path }, options);
		return {
			pass: r.verdict === 0,
			reason: r.reason,
			why: VALUES["tfw.check.reply.reason"]?.[r.reason] ?? `reason ${r.reason}`,
			publicKeySha256: r.public_key_sha256
		};
	}
	/** The default firmware: the valid state file with the higher seq (null: none valid). */
	async readState(options = {}) {
		let best = null;
		for (const file of STATE_FILES) {
			let data;
			try {
				data = await this.readFile(file, options);
			} catch (error) {
				if (isXyfError(error, "not_found")) continue;
				throw error;
			}
			const slot = parseSlot(data);
			if (slot && (best === null || slot.seq > best.seq)) best = {
				file,
				...slot,
				default: slot.fields["default"] ?? null
			};
		}
		return best;
	}
	/** A library entry's metadata (its manifest.json). */
	async libraryEntry(id, options = {}) {
		return readLibraryEntry(this, id, options);
	}
	attach(link) {
		link.onEvent((f) => {
			try {
				if (f.type === TYPE.log) {
					const event = decodeLogEvent(f.payload);
					for (const listener of this.logListeners) listener(event);
				} else if (f.type === TYPE.progress) {
					const { phase, done, total } = decodeProgressEvent(f.payload);
					const event = {
						phase: phase === 2 ? "read back" : "written",
						done,
						total
					};
					for (const listener of this.progressListeners) listener(event);
				}
			} catch {}
		});
	}
};
/** file.list entries: {u8 kind, u32 size, u8 name_bytes, name} each, exactly filling the bytes. */
function parseEntries(data) {
	const out = [];
	const view = new DataView(data.buffer, data.byteOffset, data.byteLength);
	const utf8 = new TextDecoder();
	let at = 0;
	while (at + 6 <= data.length) {
		const kind = view.getUint8(at), size = view.getUint32(at + 1, true), n = view.getUint8(at + 5);
		if (at + 6 + n > data.length) break;
		const nameBytes = data.slice(at + 6, at + 6 + n);
		out.push({
			name: utf8.decode(nameBytes),
			nameBytes,
			kind: KINDS[kind] ?? "other",
			size
		});
		at += 6 + n;
	}
	if (at !== data.length) throw new XyfError("protocol", `file.list: ${data.length - at} bytes after the last whole entry`, { command: "file.list" });
	return out;
}
/** The SHA-256 input of file.rename and file.copy: source, a NUL, target. */
function pathPair(source, target) {
	const e = new TextEncoder();
	return new Uint8Array([
		...e.encode(source),
		0,
		...e.encode(target)
	]);
}
/** Before anything is sent: a change outside the write area is `refused` here (status null), as the device would answer. */
function checkChange(command, path, label, below = 0) {
	const deep = command === "file.delete" || command === "file.rmdir" ? null : depthRefusal(path, command === "file.mkdir", below);
	if (inWriteArea(path) && !deep) return;
	throw new XyfError("refused", `${command} ${label}: ${deep ?? fileReason(new XyfError("refused", "", { command }))}`, { command });
}
/** The same error with the path and the plain reason in its message (device errors only). */
function plainFileError(error, path) {
	if (!isXyfError(error) || error.status === null) return error;
	return new XyfError(error.code, `${error.command ?? "file"} ${path}: ${fileReason(error)}`, {
		command: error.command,
		status: error.status,
		fields: error.fields,
		cause: error
	});
}
/** A state slot (xyf::state::parse_slot): a JSON record whose last field, crc32, is the CRC-32 of every byte before
* its comma. */
function parseSlot(data) {
	if (data.length > 4096) return null;
	const at = new TextDecoder().decode(data).lastIndexOf(",\"crc32\":\"");
	if (at < 0) return null;
	const root = parseRecord(data, STATE_SCHEMA);
	if (!root || root["crc32"] !== crc32(data.subarray(0, at)).toString(16).padStart(8, "0")) return null;
	const seq = root["seq"];
	if (typeof seq !== "number" || !Number.isInteger(seq) || seq < 0) return null;
	const fields = {};
	for (const [key, value] of Object.entries(root)) if (![
		"schema",
		"schema_version",
		"crc32"
	].includes(key)) fields[key] = String(value);
	return {
		seq,
		fields
	};
}
// src/firmware-tfw.ts
var INBOX = `${XYF_ROOT}/inbox`;
var TFW_HEAD = 316;
var magic = (head, at, a, b) => head.length >= at + 4 && head[at] === a && head[at + 1] === b && head[at + 2] === 202 && head[at + 3] === 254;
/** The firmware inbox and deletion of any base arrived together in protocol 1.49. */
function firmwareInboxSupported(clientOrProtocol) {
	const proto = typeof clientOrProtocol === "string" ? clientOrProtocol : clientOrProtocol.info.proto;
	return proto.startsWith("1.") && Number(proto.slice(2)) >= 49;
}
/** Files visible to the device firmware inbox (firmware_inbox::archive_name). */
var inboxFirmwareFile = (file) => file.kind === "file" && file.name.length <= 63 && /^[\x20-\x7e]+\.tfw$/i.test(file.name) && !/[/\\:]|bootloader/i.test(file.name);
/** The provisional library identity of an OP-XY firmware .tfw. Returns null for a sound pack or malformed header. */
function firmwareTfw(head) {
	return head.length < 316 ? null : firmwarePreview(head);
}
function firmwarePreview(head) {
	if (head.length < 69 || !magic(head, 0, 186, 190) || !magic(head, 64, 190, 239) || head[68] !== 1) return null;
	const view = new DataView(head.buffer, head.byteOffset, head.byteLength);
	const parts = [
		8,
		10,
		12
	].map((at) => view.getUint16(at, true));
	const build = view.getUint16(14, true);
	const version = parts.join(".") + (build ? `+${build}` : "");
	if (build) parts.push(build);
	return {
		id: "opxy-" + parts.join(build || parts.some((n) => n > 9) ? "-" : ""),
		name: `OP-XY ${version}`,
		version
	};
}
async function inboxFiles(client, options) {
	return orMissing(client.listDir(INBOX, options), []);
}
async function inboxHead(client, file, options) {
	return file.size ? client.readRange(`${INBOX}/${file.name}`, 0, Math.min(316, file.size), options) : /* @__PURE__ */ new Uint8Array();
}
// src/mods-config.ts
var root = XYF_ROOT;
var names = ["config.json", "config.json.old"];
/** The selected saved record as a bounded key/value view. A missing record returns null. */
async function readModsConfig(client, options = {}) {
	const entries = await orMissing(client.listDir(root, options), null);
	if (!entries) return null;
	const entry = names.find((name) => entries.some((item) => item.name === name));
	if (entry === void 0) return null;
	const limit = DOCUMENT_BYTES;
	const buffer = new Uint8Array(limit + 1);
	let offset = 0;
	try {
		while (offset < buffer.length) {
			const length = Math.min(client.info.limits.read, buffer.length - offset);
			const bytes = await client.readRange(`${root}/${entry}`, offset, length, options);
			buffer.set(bytes, offset);
			offset += bytes.length;
			if (bytes.length < length) break;
		}
		if (offset > limit) throw new Error(`exceeds ${limit} bytes`);
		const data = buffer.subarray(0, offset);
		return new TextDecoder().decode(nativeConfigText(data));
	} catch (error) {
		throw new Error(`${entry}: ${error instanceof Error ? error.message : String(error)}`, { cause: error });
	}
}
/** The saved pack inputs in a text view (config.get version 2's `packs`, or readModsConfig's lines). */
function packInputs(text) {
	let on = null;
	let deleted = [], off = [];
	for (const line of text.split("\n")) {
		const at = line.indexOf("=");
		if (at < 0) continue;
		const key = line.slice(0, at), value = line.slice(at + 1);
		const names = value ? value.split(",") : [];
		if (key === "packs") on = names;
		else if (key === "deleted") deleted = names;
		else if (key === "off") off = names;
	}
	return {
		on,
		deleted,
		...off.length ? { off } : {}
	};
}
/** The text view config.set version 2 sends: the `packs=` line (when saved), then `deleted=` when any is marked. */
function packText(inputs) {
	const lines = inputs.on === null ? [] : [`packs=${inputs.on.join(",")}`];
	if (inputs.deleted.length) lines.push(`deleted=${inputs.deleted.join(",")}`);
	if (inputs.off?.length) lines.push(`off=${inputs.off.join(",")}`);
	return lines.map((line) => line + "\n").join("");
}
// src/config.ts
/** config.get / config.set flags. */
var CONFIG_FLAGS = { unverified: 4 };
/** Whether the OP-XY keeps switches of Open-XY's mods for its next boot, as its own Mods page does (protocol 1.58). */
var modSwitchesSupported = (client) => Number(client.info.hello.proto.split(".")[1] ?? 0) >= 58;
/** config.get version 2: the saved base and the content packs. */
async function readInputs(client, options) {
	const r = await client.call("config.get_v2", { version: 2 }, options);
	return {
		...r,
		packs: packInputs(r.packs)
	};
}
/** The saved inputs (config.get). The device answers busy while it writes them (a change it took, at its quiet moment)
* or reads its package list for a config.set: asked again for up to readMs (0: busy is thrown). */
async function configGet(client, options = {}) {
	const { readMs = 6e4, pollMs = 200, ...call } = options;
	const r = await patient(client, {
		readMs,
		pollMs,
		signal: call.signal
	}, () => readInputs(client, call));
	return {
		saved: r.record === 1,
		unverified: (r.flags & CONFIG_FLAGS.unverified) !== 0,
		write: r.saving === 0 ? "saved" : r.saving === 1 ? "writing" : "failed",
		base: r.base,
		generation: r.generation,
		packs: r.packs,
		mods: new Map(r.mods.split(",").flatMap((item) => item ? [[item.slice(1), item[0] === "+"]] : []))
	};
}
/** configSet without waiting for the write: resolves once the device took the inputs (config.get reports it at
* once; the device writes it at its next quiet moment). */
async function configSend(client, request, options = {}) {
	const packs = request.packs;
	const flags = request.unverified ? CONFIG_FLAGS.unverified : 0;
	const mods = [...request.mods ?? []].map(([id, on]) => `${on ? "+" : "-"}${id}`).join(",");
	const send = async () => {
		if (packs || mods) {
			const { base } = await client.call("config.get_v2", { version: 2 }, options);
			const fields = {
				version: 2,
				flags,
				base,
				mods,
				packs: packs ? packText(packs) : ""
			};
			const body = encodeConfigSetV2Request({
				...fields,
				sha256: /* @__PURE__ */ new Uint8Array(32)
			}).subarray(0, -32);
			const confirmed = {
				...fields,
				sha256: await sha256(body)
			};
			return () => client.call("config.set_v2", confirmed, options);
		}
		const fields = {
			version: 1,
			flags,
			mods: ""
		};
		const body = encodeConfigSetRequest({
			...fields,
			sha256: /* @__PURE__ */ new Uint8Array(32)
		}).subarray(0, -32);
		const confirmed = {
			...fields,
			sha256: await sha256(body)
		};
		return () => client.call("config.set", confirmed, options);
	};
	let set;
	const { readMs = 6e4, pollMs = 200, signal } = options;
	try {
		await patient(client, {
			readMs,
			pollMs,
			signal
		}, async () => {
			set ??= await send();
			await set();
		});
	} catch (error) {
		if (!isXyfError(error, "refused")) throw error;
		throw new XyfError("refused", String(error.fields?.["reason"] ?? "") || "the inputs cannot be saved", {
			command: error.command ?? "config.set",
			status: error.status,
			fields: error.fields,
			cause: error
		});
	}
}
/**
* Destructive: saves the inputs (config.set); nothing changes until the next boot. With packs, the content packs are
* saved (config.set version 2, bound to the base config.get reported). Busy: sent again for up to readMs. Inputs the
* device refuses are an XyfError with code 'refused' and the device's reason as its message; on success it resolves
* with config.get once the record is written.
*/
async function configSet(client, request, options = {}) {
	await configSend(client, request, options);
	const saved = await configWritten(client, options);
	if (!saved) throw new XyfError("timeout", "config.set: the inputs were not written in time", { command: "config.set" });
	return saved;
}
/** config.get once no change waits to be written (its write is done, or failed); null: one still waits after 30 s. The
* OP-XY reports a change (config.set, config.startup) at once, but writes it at a quiet moment, about a second later, and
* not while files are uploaded: until then a power cut loses it. */
async function configWritten(client, options = {}) {
	const { pollMs = 200 } = options;
	for (let waited = 0;; waited += pollMs) {
		const saved = await configGet(client, {
			...options,
			readMs: 0
		}).catch((error) => {
			if (isXyfError(error, "busy")) return null;
			throw error;
		});
		if (saved && saved.write !== "writing") return saved;
		if (waited > 3e4) return null;
		await client.pause(pollMs, options.signal);
	}
}
/**
* Picks library entry id as the startup firmware (config.startup), as the OP-XY's Firmware page
* does: config.get reports it at once and the device saves it at a quiet moment. Nothing else changes now (the state
* files, /yaffs2/content/): the next boot switches to it. Asked again while the device answers busy (it
* converges) for up to readMs. Refused as an XyfError: not_found (no such entry), state (it does not boot alone, or it
* is marked for deletion).
*
* prepare: pick it and get it ready now: its content is installed at once, still at the menu, so the next start boots
* straight in (destructive: it rewrites /yaffs2/content/; device tests, and replacing the firmware whose content is
* in place). An entry whose content is not installed answers `started` (an XyfError): the content switch runs as a
* job, then the device writes its state (makeDefault follows it).
*/
async function setStartup(client, id, options = {}) {
	const { readMs = 1e4, pollMs = 200, prepare = false, ...call } = options;
	await patient(client, {
		readMs,
		pollMs,
		signal: call.signal
	}, () => client.call("config.startup", {
		version: 1,
		prepare: prepare ? 1 : 0,
		id
	}, call));
}
/** How the menu's running or last sequence (the setup, a boot's plan) stands: menu.converge mode 0, which starts
* nothing. stopped: it ended early, with the menu's words. */
async function sequenceReport(client, options = {}) {
	const fields = {
		version: 1,
		mode: 0,
		id: ""
	};
	const body = encodeMenuConvergeRequest({
		...fields,
		sha256: /* @__PURE__ */ new Uint8Array(32)
	}).subarray(0, -32);
	const r = await client.call("menu.converge", {
		...fields,
		sha256: await sha256(body)
	}, options);
	return {
		state: [
			"idle",
			"running",
			"stopped",
			"booting"
		][r.state] ?? "idle",
		reason: r.reason,
		job: r.job
	};
}
// src/package-manifest.ts
var decoder = new TextDecoder("ascii");
var keys = [
	"type",
	"name",
	"version",
	"kind",
	"bytes",
	"crc32",
	"sha256",
	"content",
	"needs_os",
	"generation",
	"profile",
	"machine",
	"source",
	"licence",
	"machines",
	"loader"
];
var firmware = [
	"name",
	"version",
	"kind",
	"bytes",
	"crc32",
	"sha256",
	"content",
	"needs_os",
	"generation",
	"profile",
	"source",
	"licence",
	"machines",
	"loader"
];
var allowed = {
	"": firmware,
	firmware,
	"mod-base": [
		"profile",
		"generation",
		"needs_os",
		"name",
		"version",
		"source",
		"licence",
		"machines"
	],
	mod: [
		"name",
		"machine",
		"generation",
		"version",
		"profile",
		"source",
		"licence"
	]
};
var required = {
	"": [],
	firmware: [
		"name",
		"bytes",
		"crc32",
		"sha256"
	],
	"mod-base": [
		"profile",
		"generation",
		"needs_os"
	],
	mod: [
		"name",
		"machine",
		"generation"
	]
};
var capacities = {
	name: 47,
	version: 31,
	content: 31,
	generation: 31,
	profile: 31,
	source: 127,
	licence: 63
};
var fail$1 = (why) => {
	throw new Error(`package manifest: ${why}`);
};
function parseManifest(data, name) {
	data = packageText(data, name);
	if (!data.length || data.length > 4096 || data.at(-1) !== 10) fail$1("empty, oversized or cut text");
	const fields = {}, seen = /* @__PURE__ */ new Set();
	for (let line of decoder.decode(data).slice(0, -1).split("\n")) {
		if (line.endsWith("\r")) line = line.slice(0, -1);
		if (line.length > 255 || /[^\x20-\x7e\t]/.test(line)) fail$1("invalid line");
		line = line.trimStart();
		if (!line || line.startsWith("#")) continue;
		const match = /^([a-z0-9_]{1,31})[ \t]*=[ \t]*(.*?)[ \t]*$/.exec(line);
		if (!match) fail$1("invalid key/value");
		const key = match[1], value = match[2];
		if (seen.has(key) || seen.size === 32 || value.length > 127 || value.includes("	")) fail$1("duplicate, oversized or invalid value");
		seen.add(key);
		if (!keys.includes(key)) continue;
		if (!value || value.length > (capacities[key] ?? 127)) fail$1(`invalid ${key}`);
		if (key === "type" && ![
			"firmware",
			"mod-base",
			"mod"
		].includes(value)) fail$1("unsupported type");
		if (key === "kind" && value === "user") {
			fields[key] = "custom";
			continue;
		}
		if (key === "kind" && ![
			"official",
			"open-xy",
			"unverified",
			"custom"
		].includes(value)) fail$1("unknown kind");
		if (key === "machine" && ![
			"synth",
			"drum",
			"sample",
			"effect",
			"player",
			"extension"
		].includes(value)) fail$1("unknown machine");
		if (key === "loader" && !["yes", "no"].includes(value)) fail$1("unknown loader");
		if (["generation", "profile"].includes(key) && !/^[a-z0-9][a-z0-9._-]*$/.test(value)) fail$1("invalid path token");
		if (["bytes", "machines"].includes(key) && (!/^(0|[1-9][0-9]{0,9})$/.test(value) || Number(value) >= (key === "bytes" ? 2 ** 32 : 65536))) fail$1("invalid number");
		if ([
			"crc32",
			"sha256",
			"needs_os"
		].includes(key) && !new RegExp(`^[0-9a-f]{${key === "crc32" ? 8 : 64}}$`).test(value)) fail$1("invalid hash");
		fields[key] = value;
	}
	if (!seen.size) fail$1("empty");
	const type = fields["type"] ?? "";
	if (Object.keys(fields).some((key) => key !== "type" && !allowed[type].includes(key))) fail$1("key is not allowed for this type");
	const needs = [...required[type]];
	if (["", "firmware"].includes(type) && (fields["generation"] || fields["needs_os"])) needs.push("generation", "needs_os");
	if (needs.some((key) => !fields[key])) fail$1("missing required key");
	return fields;
}
function parseFileList(data) {
	if (!data.length || data.at(-1) !== 10) fail$1("empty or cut file list");
	const lines = decoder.decode(data).slice(0, -1).split("\n");
	if (lines.length > 4096) fail$1("too many files");
	let previous = "";
	return lines.map((line) => {
		const match = /^([0-9a-f]{64}) [ *]([\x20-\x7e]{1,160})$/.exec(line);
		if (!match) fail$1("invalid file list line");
		const sha = match[1], path = match[2];
		if (path <= previous || /[\\:]/.test(path) || /bootloader/i.test(path) || path === "files.sha256" || path.split("/").some((part) => !part || /[. ]$/.test(part))) fail$1("unsafe, repeated or unsorted path");
		previous = path;
		return [sha, path];
	});
}
// src/package-store.ts
var ROOT = XYF_ROOT;
var TMP = TMP_ROOT;
var SWAP = /^(.+)\.(?:old|new)$/;
/** The old package where clients up to 0.4.0 kept it, in tmp/; the new one is beside it, without `-old`. */
var EARLIER_SWAP = /^((?:pkg-v1|rename)-[0-9a-f]{16})-old$/;
/** How long reading the library waits for the package session a cut client left: the OP-XY ends it after 10 s. */
var ABANDONED_MS = 12e3;
var WORKSPACES = "/fat32/xy-forever/workspaces";
/** A new entry's id from its name: `user-` and the name's letters and digits, made unique among taken. */
function userId(name, taken) {
	const used = new Set(taken);
	const slug = name.toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "").slice(0, 22).replace(/-+$/, "") || "firmware";
	for (let n = 1;; ++n) {
		const id = `user-${slug}${n === 1 ? "" : `-${n}`}`;
		if (!used.has(id)) return id;
	}
}
/** Every file below folder with its size, and every folder (parents first), relative; null when folder does not exist. */
async function remoteTree(client, folder, options) {
	const files = /* @__PURE__ */ new Map(), dirs = [], other = [], todo = [""];
	while (todo.length) {
		const rel = todo.shift();
		const entries = rel ? await client.listDir(`${folder}/${rel}`, options) : await orMissing(client.listDir(folder, options), null);
		if (!entries) return null;
		for (const e of entries) {
			const path = rel ? `${rel}/${e.name}` : e.name;
			if (e.kind === "file") files.set(path, e.size);
			else if (e.kind === "folder") {
				dirs.push(path);
				todo.push(path);
			} else other.push(path);
		}
	}
	return {
		files,
		dirs,
		other
	};
}
var PackageSession = class {
	client;
	options;
	token = crypto.getRandomValues(/* @__PURE__ */ new Uint8Array(32));
	/** recover put an entry back: what was read of the library before no longer holds. */
	recovered = false;
	constructor(client, options) {
		this.client = client;
		this.options = options;
	}
	async command(action) {
		await this.client.call("package.session", {
			version: 1,
			action,
			token: this.token
		}, this.options);
	}
	/** send, asked again every 20 ms for up to a minute while the OP-XY is busy. */
	patient(send, readMs = 6e4) {
		return patient(this.client, {
			readMs,
			pollMs: 20,
			signal: this.options.signal
		}, send);
	}
	/** Asked for again only once no other session is held: the OP-XY takes every package.session, a refused one too, as a
	* sign that the holder is there, so asking on would keep a cut client's for ever. job.status is none. */
	async acquire(readMs) {
		let refused;
		await this.patient(async () => {
			if (refused && await busyCause(this.client, this.options) === "session") throw refused;
			try {
				await this.command(0);
			} catch (error) {
				if (isXyfError(error, "busy")) refused = error;
				throw error;
			}
		}, readMs);
	}
	async sweepScratch() {
		const kept = await this.recover();
		for (const { kind, name } of await this.entries(TMP)) if (kind === "folder" && name.startsWith("pkg-v1-") && !kept.has(name)) await this.erase(`${TMP}/${name}`);
	}
	/**
	* Ends every replacement that was cut short: an entry that is away comes back, its new package if that is complete,
	* else the old one; then what is left of the swap goes. Returns the folders of tmp/ it can't tell the entry of, which
	* are not to be erased.
	*/
	async recover() {
		const library = new Set((await this.entries(LIBRARY_ROOT)).map(({ name }) => name));
		for (const id of new Set([...library].flatMap((name) => SWAP.exec(name)?.[1] ?? []))) {
			const target = `${LIBRARY_ROOT}/${id}`;
			await this.settle(target, library.has(id), `${target}.new`, `${target}.old`);
		}
		const kept = /* @__PURE__ */ new Set();
		for (const { name: old } of await this.entries(TMP)) {
			const next = EARLIER_SWAP.exec(old)?.[1];
			if (!next) continue;
			const id = await this.earlierId([`${TMP}/${old}`, `${TMP}/${next}`], library);
			if (!id || !await this.settle(`/yaffs2/xy-forever/firmware/${id}`, library.has(id), `${TMP}/${next}`, `${TMP}/${old}`)) kept.add(old).add(next);
		}
		return kept;
	}
	/** Ends one swap: false, and nothing erased, when the entry is away and neither package is whole. */
	async settle(target, there, next, old) {
		if (!there) {
			const whole = await this.completed(next, old) ? next : await this.completed(old, next) ? old : null;
			if (!whole) return false;
			await this.rename(whole, target);
			this.recovered = true;
		}
		for (const left of [next, old]) await orMissing(this.erase(left), void 0);
		return true;
	}
	/** Whether folder has every file its list names, once those that xyf moves from one package to the other are back. */
	async completed(folder, other) {
		const [files, list, others] = [
			await remoteTree(this.client, folder, this.options),
			await this.list(folder),
			new Map((await this.list(other)).map(([sha, path]) => [path, sha]))
		];
		for (const [sha, path] of list) if (!files?.files.has(path) && (others.get(path) !== sha || !await this.move(`${other}/${path}`, `${folder}/${path}`))) return false;
		return list.length > 0;
	}
	async list(folder) {
		return [...(await this.text(`${folder}/files.sha256`)).matchAll(/^([0-9a-f]{64}) {2}(.+)$/gm)].map(([, sha, path]) => [sha, path]);
	}
	async text(path) {
		await this.command(1);
		return new TextDecoder().decode(await orMissing(this.client.readFile(path, this.options), /* @__PURE__ */ new Uint8Array()));
	}
	/**
	* The entry an earlier client's swap was of: the one its name gives, if that is in the library, or if it is missing
	* there and the OP-XY knows it (its saved setup, the open project's record or a parked project). Else null: a name
	* can have changed since.
	*/
	async earlierId(folders, library) {
		for (const folder of folders) {
			const name = /"name":\s*"([^"\\]*)"/.exec(await this.text(`${folder}/manifest.json`))?.[1];
			if (!name) continue;
			const id = userId(name, []);
			if (library.has(id)) return id;
			for (const record of ["config.json", "workspace-state.json"]) if ((await this.text(`${ROOT}/${record}`)).includes(`"${id}"`)) return id;
			return (await this.entries(WORKSPACES)).some((entry) => entry.name === id) ? id : null;
		}
		return null;
	}
	async release() {
		await this.command(2);
		await this.patient(() => this.client.listDir("/yaffs2", this.options));
	}
	async entries(path) {
		await this.command(1);
		return orMissing(this.client.listDir(path, this.options), []);
	}
	async mkdir(path) {
		await this.command(1);
		if ((await this.entries(path.substring(0, path.lastIndexOf("/")))).some((entry) => entry.name === path.split("/").at(-1))) return;
		await this.client.makeDir(path, this.options);
	}
	async scratch() {
		await this.mkdir(TMP);
		const path = `${TMP}/pkg-v1-${[...crypto.getRandomValues(/* @__PURE__ */ new Uint8Array(8))].map((value) => value.toString(16).padStart(2, "0")).join("")}`;
		await this.mkdir(path);
		return path;
	}
	async write(path, data, onProgress) {
		await this.command(1);
		const options = onProgress ? {
			...this.options,
			onProgress
		} : this.options;
		await this.client.writeFile(path, data, options);
	}
	async rename(source, target) {
		await this.command(1);
		await this.client.renamePath(source, target, this.options);
	}
	/** True: source renamed to target; false: it could not be (sent instead). */
	async move(source, target) {
		await this.command(1);
		return this.client.renamePath(source, target, this.options).then(() => true, () => false);
	}
	async erase(path) {
		for (const entry of await this.entries(path)) {
			const child = `${path}/${entry.name}`;
			if (entry.kind === "folder") await this.erase(child);
			else if (entry.kind === "file") {
				await this.command(1);
				await this.client.deleteFile(child, this.options);
			} else throw new Error(`package scratch contains a non-file: ${child}`);
		}
		await this.command(1);
		await this.client.removeDir(path, this.options);
	}
	/** moved: files already on the device, checked (by name: their path), renamed into the package, not sent. */
	async publish(target, files, moved = /* @__PURE__ */ new Map(), onFileProgress) {
		const name = target.split("/").at(-1);
		if (!/^[\x20-\x7e]{1,127}$/.test(name) || /[\\:]/.test(name) || /[. ]$/.test(name) || /bootloader/i.test(name)) throw new Error("unsafe package name");
		const scratch = await this.scratch();
		await this.mkdir(LIBRARY_ROOT);
		const sorted = [...files].sort(([a], [b]) => a < b ? -1 : a > b ? 1 : 0);
		for (const [name, data] of sorted) {
			const from = moved.get(name);
			if (from && await this.move(from, `${scratch}/${name}`)) continue;
			const progress = onFileProgress && ((done) => onFileProgress(name, done, data.length));
			await this.write(`${scratch}/${name}`, data, progress);
			onFileProgress?.(name, data.length, data.length);
		}
		await this.swap(scratch, target);
	}
	/** Puts the package staged in scratch in the library as target. One that is there steps aside for it, then is erased:
	* after a cut anywhere, recover ends it. */
	async swap(scratch, target) {
		if (!(await this.entries("/yaffs2/xy-forever/firmware")).some(({ name }) => `/yaffs2/xy-forever/firmware/${name}` === target)) return this.rename(scratch, target);
		await this.rename(scratch, `${target}.new`);
		await this.rename(target, `${target}.old`);
		await this.rename(`${target}.new`, target);
		await this.erase(`${target}.old`);
	}
	async workspaceActive(entryId) {
		for (const suffix of ["", ".old"]) try {
			await this.command(1);
			const rec = parseRecord(await this.client.readFile(`${ROOT}/workspace-state.json${suffix}`, this.options), WORKSPACE_STATE_SCHEMA);
			if (!rec) return false;
			const state = rec["state"];
			if (state === "active") return rec["entry"] === entryId;
			if (state === "parking") return rec["from"] === entryId;
			if (state === "restoring") return rec["to"] === entryId;
			return false;
		} catch {}
		return false;
	}
	async remove(target) {
		const scratch = await this.scratch();
		await this.command(1);
		await this.client.removeDir(scratch, this.options);
		await this.command(1);
		await this.client.renamePath(target, scratch, this.options);
		await this.erase(scratch);
		const fwPrefix = `${ROOT}/firmware/`;
		if (target.startsWith(fwPrefix)) {
			const id = target.slice(fwPrefix.length);
			if (id && !id.includes("/") && !await this.workspaceActive(id)) {
				const wsPath = `${WORKSPACES}/${id}`;
				try {
					if (await remoteTree(this.client, wsPath, this.options)) await this.erase(wsPath);
				} catch {}
			}
		}
	}
};
async function withFileSession(client, options, run, waitMs) {
	const session = new PackageSession(client, options);
	await session.acquire(waitMs);
	try {
		const result = await run(session);
		await session.release();
		return result;
	} catch (error) {
		try {
			await session.release();
		} catch {}
		throw error;
	}
}
async function packageTransaction(client, options, run) {
	return withFileSession(client, options, async (session) => {
		await session.sweepScratch();
		return run(session);
	});
}
/**
* The library's folder, as every reader of it takes it (null: there is none). An entry whose replacement was cut short is
* put back first, so that nothing is decided from a library without it: in a package session, unless another client keeps
* one. Costs a listing of tmp/ when nothing was cut.
*/
async function libraryFolder(client, options) {
	const read = () => orMissing(client.listDir(LIBRARY_ROOT, options), null);
	const inLibrary = await read();
	if (!inLibrary) return null;
	if (!inLibrary.some(({ name }) => SWAP.test(name)) && !(await orMissing(client.listDir(TMP, options), [])).some(({ name }) => EARLIER_SWAP.test(name))) return inLibrary;
	try {
		await withFileSession(client, options, (session) => session.recover(), ABANDONED_MS);
	} catch {}
	return (await read())?.filter(({ name }) => !SWAP.test(name)) ?? null;
}
// src/library.ts
/** A package record the device or a file holds is not usable. */
var PackageError = class extends Error {
	constructor(message) {
		super(message);
		this.name = "PackageError";
	}
};
var order$3 = (a, b) => a < b ? -1 : a > b ? 1 : 0;
/** manifest.json -> the semantic field view. */
function infoValues(data, name = NATIVE_MANIFEST) {
	return packageValues(data, name);
}
/** files.sha256 -> [sha256 hex, path] in file order. */
function listPaths(data) {
	try {
		return parseFileList(data);
	} catch (error) {
		throw new PackageError(error.message);
	}
}
/** A job's work folder (where a failed one's debris stays). */
var jobFolder = (job) => `${TMP_ROOT}/job-${job}`;
var JOB_PHASES = [
	"idle",
	"inputs",
	"link",
	"patch",
	"content",
	"write",
	"verify",
	"finish",
	"done",
	"failed",
	"cancelled"
];
var JOB_ERRORS = [
	"none",
	"argument",
	"path",
	"region",
	"open",
	"read",
	"truncated",
	"size",
	"list",
	"unlisted",
	"sha256",
	"info",
	"base",
	"linker",
	"patch",
	"content",
	"write",
	"rename",
	"verify",
	"cancelled",
	"image",
	"link",
	"catalog"
];
/** job.status error -> plain words. */
var ERROR_WORDS = {
	argument: "the request was not usable",
	path: "a path was not usable",
	region: "the work area was too small",
	open: "a file could not be opened (is every chosen package on the device?)",
	read: "a file could not be read",
	truncated: "a file was shorter than it should be",
	size: "a file had the wrong size",
	list: "a package's files.sha256 could not be read",
	unlisted: "a file is not in its package's files.sha256",
	sha256: "a file differs from its package's files.sha256 (send the package again)",
	info: "a package's manifest.json is not usable",
	base: "the base is not a known stock firmware (confirm an unknown base to build anyway)",
	linker: "the machines could not be linked into the firmware",
	patch: "the firmware could not be patched",
	content: "the content could not be put together",
	write: "writing the result failed",
	rename: "renaming a written file failed",
	verify: "a written file read back differently",
	cancelled: "it was cancelled",
	image: "the base's os.ldr is not a usable firmware image",
	link: "processor A stopped answering",
	catalog: "op1_factory.json can't be put back to OS 1.2.1's own"
};
/** The bytes before the first NUL. */
function cString(bytes) {
	const nul = bytes.indexOf(0);
	return nul < 0 ? bytes : bytes.subarray(0, nul);
}
function jobStatusOf(f) {
	const nul = f.detail.indexOf(0);
	return {
		job: f.job,
		phase: JOB_PHASES[f.phase] ?? `phase ${f.phase}`,
		done: f.done,
		total: f.total,
		error: JOB_ERRORS[f.error] ?? `error ${f.error}`,
		code: f.code,
		elapsedMs: f.elapsed_ms,
		steps: f.steps,
		longestMs: f.longest_ms,
		peak: f.peak,
		debris: f.debris !== 0,
		detail: String.fromCharCode(...nul < 0 ? f.detail : f.detail.subarray(0, nul)),
		final: f.phase >= 8 && f.phase <= 10,
		folder: jobFolder(f.job),
		planStep: f.plan_step ?? 0,
		planSteps: f.plan_steps ?? 0,
		planLabel: f.plan_label ? new TextDecoder().decode(cString(f.plan_label)) : ""
	};
}
/** A content switch (makeDefault) that ended failed; status: its final job.status. The default is unchanged. */
var JobError = class extends Error {
	status;
	constructor(status) {
		const left = status.debris ? `; files may remain in ${status.folder}/` : "";
		super(status.phase === "cancelled" ? `the content switch was cancelled${left}` : `the content switch failed: ${ERROR_WORDS[status.error] ?? status.error} (${status.error}${status.code ? ` ${status.code}` : ""}${status.detail ? `: ${status.detail}` : ""})${left}`);
		this.name = "JobError";
		this.status = status;
	}
};
/** The running or last job's progress (job 0), or that job's. A job this boot has not started: XyfError `not_found`. */
async function jobStatus(client, job = 0, options = {}) {
	return jobStatusOf(await client.call("job.status", { job }, options));
}
/** Polls job.status until job ends; done: its status, failed or cancelled: JobError. */
async function follow(client, job, options) {
	const stallMs = options.stallMs ?? 9e4;
	const pollMs = options.pollMs ?? 500;
	let steps = -1, still = 0;
	for (;;) {
		const status = await jobStatus(client, job);
		options.onProgress?.(status);
		if (status.phase === "done") return status;
		if (status.final) throw new JobError(status);
		if (status.steps !== steps) {
			steps = status.steps;
			still = 0;
		}
		if (still > stallMs) throw new XyfError("timeout", `job ${job}: no progress for ${Math.round(stallMs / 1e3)} s (${steps} steps); stopped waiting`, { command: "job.status" });
		await client.pause(pollMs);
		still += pollMs;
	}
}
/**
* Destructive: picks library entry id and gets it ready now (setStartup with prepare): its content in place, it made
* the startup firmware. An entry whose content is not installed (any entry while another one's content is installed)
* gets its content first: the device answers `started` and runs the content switch as a job, followed here through
* job.status until it writes the state (done) or fails (JobError; the startup firmware is unchanged). It
* cannot be cancelled. Ask the user first: it rewrites files in /yaffs2/content/. Not exported from the package root:
* the website's replace of a firmware whose content is installed, and device tests.
*/
async function makeDefault(client, id, options = {}) {
	try {
		await whenFree(client, () => setStartup(client, id, {
			prepare: true,
			timeoutMs: 75e3
		}));
		return {
			id,
			switched: false,
			status: null
		};
	} catch (error) {
		if (!isXyfError(error, "started")) throw error;
	}
	return {
		id,
		switched: true,
		status: await follow(client, 0, options)
	};
}
/** A firmware as the OP-XY's menu names it: its name, then its version (menu_view.cpp firmware_text); a firmware
* added from the website (kind custom) by its name alone (its version is its image's hash), nor twice when the name has
* it already. */
function firmwareName(entry) {
	const version = entry.version ?? "";
	return version && entry.kind !== "custom" && !entry.name.includes(version) ? `${entry.name} ${version}` : entry.name;
}
/** An entry's kind as its record names it, read across the rename: 'user' is today's custom, and the 'custom' 0.4.0
* wrote for previous and upgrade is today's unverified (as target/boot/library.hpp reads them). Both can go after the
* next release. */
var storedKind = (id, kind) => kind === "user" ? "custom" : kind === "custom" && (id === "previous" || id === "upgrade") ? "unverified" : kind;
/** Official updates in the inbox, one per version. Never treat an unverified preview as installed. */
async function pendingFirmware(client, options) {
	if (!firmwareInboxSupported(client)) return [];
	const pending = /* @__PURE__ */ new Map();
	for (const file of (await inboxFiles(client, options)).filter(inboxFirmwareFile)) {
		const preview = firmwarePreview(await inboxHead(client, file, options));
		if (preview) pending.set(preview.id, {
			...preview,
			kind: "official",
			source: file.name,
			pending: true,
			contentList: false
		});
	}
	return [...pending.values()];
}
/**
* Installed firmware and selectable inbox entries, by id; name from manifest.json (else the id). A mod set an older
* XY Forever built on the device (`generation` in manifest.json) is left out.
*/
async function libraryBases(client, options = {}) {
	const entries = await libraryFolder(client, options);
	if (!entries) return pendingFirmware(client, options);
	const out = [];
	for (const e of entries.filter((x) => x.kind === "folder").sort((a, b) => order$3(a.name, b.name))) {
		const files = await client.listDir(`${LIBRARY_ROOT}/${e.name}`, options);
		if (!files.some((f) => f.kind === "file" && f.name === "os.ldr")) continue;
		const metadata = recordName(files.map((file) => file.name));
		const info = metadata !== void 0 ? infoValues(await client.readFile(`${LIBRARY_ROOT}/${e.name}/${metadata}`, options), metadata) : {};
		if (info["generation"]) continue;
		const contentList = files.some((f) => f.kind === "file" && f.name === "content.sha256");
		out.push({
			id: e.name,
			name: info["name"] || e.name,
			contentList,
			kind: storedKind(e.name, info["kind"] ?? ""),
			source: info["source"] ?? "",
			loader: info["loader"] ?? "",
			version: info["version"] ?? ""
		});
	}
	for (const entry of await pendingFirmware(client, options)) if (!out.some((e) => e.id === entry.id)) out.push(entry);
	return out;
}
// src/tfw-parts.ts
var MAGIC = 1414551896;
var END = 16;
var HEAD = 1152;
var TAIL = 131072;
var MAX_PARTS = 500;
/** The package in parts: the ranges of data, their table, and the end. */
function joinParts(data, parts) {
	const sent = parts.reduce((sum, [, bytes]) => sum + bytes, 0);
	const table = sent + 8 * parts.length;
	const out = new Uint8Array(table + END);
	const view = new DataView(out.buffer);
	let to = 0;
	parts.forEach(([at, bytes], i) => {
		out.set(data.subarray(at, at + bytes), to);
		to += bytes;
		view.setUint32(sent + 8 * i, at, true);
		view.setUint32(sent + 8 * i + 4, bytes, true);
	});
	view.setUint32(table, MAGIC, true);
	view.setUint32(table + 4, parts.length, true);
	view.setUint32(table + 8, data.length, true);
	view.setUint32(table + 12, crc32(out.subarray(sent, table + 12)) >>> 0, true);
	return out;
}
/** The parts in table, when they are in order, start with the head, stay inside data and leave most of it out. */
function partsOf(table, data) {
	const view = new DataView(table.buffer, table.byteOffset, table.byteLength);
	const parts = [];
	let end = 0;
	let sum = 0;
	for (let i = 0; i + 8 <= table.length; i += 8) {
		const at = view.getUint32(i, true);
		const bytes = view.getUint32(i + 4, true);
		if (!bytes || at < end || at + bytes > data.length) return null;
		end = at + bytes;
		sum += bytes;
		parts.push([at, bytes]);
	}
	return parts.length && parts[0][0] === 0 && parts[0][1] >= HEAD && sum < data.length / 2 ? parts : null;
}
/** data as a package in parts, or null: send all of it (an older OP-XY, or one that made no plan). */
var reducedTfw = async (client, data, options) => (await planTfw(client, data, 1, options))?.sent ?? null;
/** What brings back the missing or damaged stored files of data's firmware, which is in the library: data in parts, or
* all of it. Null: nothing is missing, or this OP-XY can't tell (before protocol 1.56). */
async function repairTfw(client, data, options) {
	const plan = await planTfw(client, data, 2, options);
	return plan?.count ? plan.sent ?? data : null;
}
async function planTfw(client, data, mode, options) {
	if (data.length < 528896 || !client.info.hello.answers(TYPE["tfw.plan"])) return null;
	try {
		const probe = [[0, HEAD], [data.length - TAIL, TAIL]];
		await client.stage(joinParts(data, probe), options);
		await retryBusy(client, () => client.call("tfw.plan", { mode }, options), options);
		const plan = await planned(client, options);
		if (plan.package !== data.length || plan.parts.length !== 8 * plan.count) return null;
		const parts = partsOf(plan.parts, data);
		return {
			count: plan.count,
			sent: parts && joinParts(data, parts)
		};
	} catch (error) {
		if (isXyfError(error) && error.status !== null) return null;
		throw error;
	}
}
/** The plan, once made: `busy` until then (mode 2 can read every stored file first). */
var planned = (client, options) => patient(client, {
	readMs: 6e4,
	pollMs: 50,
	signal: options.signal
}, () => client.call("tfw.plan", { mode: 0 }, options));
/** The file at path (size bytes), if it is a package in parts of data: what it must hold, else null. */
async function storedParts(client, path, size, data, options) {
	if (size < END) return null;
	const end = await client.readRange(path, size - END, END, options);
	if (end.length !== END) return null;
	const view = new DataView(end.buffer, end.byteOffset, END);
	const count = view.getUint32(4, true);
	if (view.getUint32(0, true) !== MAGIC || view.getUint32(8, true) !== data.length) return null;
	if (!count || count > MAX_PARTS || size < END + 8 * count) return null;
	const table = new Uint8Array(8 * count);
	for (let done = 0; done < table.length;) {
		const piece = await client.readRange(path, size - END - table.length + done, Math.min(1024, table.length - done), options);
		if (!piece.length) return null;
		table.set(piece, done);
		done += piece.length;
	}
	const parts = partsOf(table, data);
	return parts && joinParts(data, parts);
}
// src/aside.ts
/** A new folder for one upload until it is checked and moved into place. The OP-XY removes tmp/pkg-* folders when its
* menu starts and after each package session (usb_menu_job_slot.cpp sweep_step), so an interrupted upload never stays.
* Not pkg-v1-*: a package transaction clears those before it takes the upload. */
var asideFolder = () => `${TMP_ROOT}/pkg-mtp-${hex(crypto.getRandomValues(/* @__PURE__ */ new Uint8Array(8)))}`;
/**
* data put at path by sender, then checked on the OP-XY by SHA-256. True: it is there, whole. False (the sender
* failed, or the stored file differs): whatever it left at path is deleted, and the caller sends data over serial.
* onProgress as the serial write reports it; onCheck once the sender is done, while the OP-XY hashes the file.
*/
async function sendAside(client, sender, path, data, options = {}) {
	const { onProgress, onCheck, ...call } = options;
	try {
		await sender.send(path, data, (fraction) => onProgress?.(Math.round(fraction * data.length), data.length));
		onCheck?.();
		const [stored, expected] = await Promise.all([client.fileSha256(path, data.length, call), sha256(data)]);
		if (stored.length === expected.length && stored.every((byte, i) => byte === expected[i])) return true;
	} catch {}
	await client.deleteFile(path, call).catch(() => {});
	return false;
}
// src/ldr.ts
var MAX_LDR = 16777216;
var MAX_RECORDS = 1e4;
var MAX_MAPPED = 268435456;
var isFill = (r) => r.flags === 260;
var hex$1 = (n) => `0x${n.toString(16)}`;
/** The records of an LDR stream, the last its FINAL entry record; throws an Error saying why it is not one. */
function parseLdr(data) {
	if (data.length < 32 || data.length > MAX_LDR) throw new Error("LDR must be 32 bytes to 16 MiB");
	const view = new DataView(data.buffer, data.byteOffset, data.byteLength);
	const records = [];
	let offset = 0, mapped = 0;
	while (offset < data.length) {
		if (records.length >= MAX_RECORDS || offset + 16 > data.length) throw new Error("Truncated or excessive LDR records");
		const code = view.getUint32(offset, true);
		const record = {
			offset,
			flags: code & 65535,
			target: view.getUint32(offset + 4, true),
			count: view.getUint32(offset + 8, true),
			argument: view.getUint32(offset + 12, true)
		};
		const checksum = data.subarray(offset, offset + 16).reduce((x, b) => x ^ b, 0);
		if (code >>> 24 !== 173 || checksum) throw new Error(`Invalid header/checksum at ${hex$1(offset)}`);
		const { flags, target, count, argument } = record;
		if (!records.length) {
			if (flags !== 20484 || count || argument !== data.length - 16) throw new Error("Expected length-bound initial IGNORE/FIRST record");
		} else if (![
			4,
			260,
			32772
		].includes(flags)) throw new Error(`Unsupported LDR flags ${hex$1(flags)}`);
		if (target + count >= 4294967296) throw new Error("LDR address overflow");
		const end = offset + 16 + (isFill(record) ? 0 : count);
		if (end > data.length) throw new Error("Truncated LDR data");
		if (flags === 4 || flags === 260) {
			mapped += count;
			if (mapped > MAX_MAPPED) throw new Error("Expanded writes exceed 256 MiB");
		}
		if (flags === 32772) {
			if (count || argument || end !== data.length || target & 1) throw new Error("Invalid FINAL entry record");
			for (const address of [target, target + 1]) {
				const entry = [...records].reverse().find((r) => (r.flags === 4 || r.flags === 260) && r.target <= address && address < r.target + r.count);
				if (!entry || isFill(entry)) throw new Error("Entry point has no stored instruction halfword");
			}
			return [...records, record];
		}
		records.push(record);
		offset = end;
	}
	throw new Error("Missing FINAL record");
}
/** Throws unless every write lies inside one allowed range and outside every protected one (half-open ranges). */
function validateMemory(records, allowed, protectedRanges = []) {
	for (const [lo, hi] of [...allowed, ...protectedRanges]) if (!(0 <= lo && lo < hi && hi < 4294967296)) throw new Error("Invalid memory policy range");
	for (const r of records.slice(1, -1)) {
		if (!r.count) continue;
		if (!allowed.some(([lo, hi]) => lo <= r.target && r.target + r.count <= hi)) throw new Error(`Write outside allowed RAM at ${hex$1(r.target)}`);
		if (protectedRanges.some(([lo, hi]) => lo < r.target + r.count && r.target < hi)) throw new Error(`Write overlaps live loader/source/stack at ${hex$1(r.target)}`);
	}
}
// src/open-xy-mods.ts
var MODULES = `${OPEN_XY_ROOT}/modules`;
var SETTINGS$1 = `${OPEN_XY_ROOT}/settings.json`;
/** Where a newer Open-XY's settings.json goes when an older one takes its place (startSettings). */
var SETTINGS_NEWER = `${OPEN_XY_ROOT}/settings.newer.json`;
var STATE = `${OPEN_XY_ROOT}/state.json`;
/** Where the loader puts a damaged state.json: until it is repaired, no number is given out. */
var STATE_DAMAGED = `${OPEN_XY_ROOT}/state.damaged.json`;
/** Where Open-XY's site keeps a file while it replaces it. */
var previousOf = (path) => path.replace(/\.json$/, ".previous.json");
var SCHEMA = "open-xy.settings";
var MAX_SECTIONS = 32;
/** What the header's last word can be for each kind; a synth's has two forms. A kind not here is the loader's to judge. */
var KIND_WORDS = {
	synth: [0, 16],
	drum: [1],
	sample: [2],
	effect: [3],
	player: [4],
	extension: [5]
};
/** What the loader reads of settings.json: bytes, JSON values (keys included), nesting, IDs turned on. */
var MAX_SETTINGS = 32768;
var MAX_VALUES = 2048;
var MAX_DEPTH = 16;
var MAX_ENABLED = 256;
var MAX_HELD = 256;
var MAX_SKIPPED = 32;
/** An ID in settings.json or state.json, a machine's or an extension's. */
var MOD_ID = /^[a-z][a-z0-9_]{0,18}$/;
var isObject = (value) => value !== null && typeof value === "object" && !Array.isArray(value);
var order$2 = (a, b) => a < b ? -1 : a > b ? 1 : 0;
/** data as a JSON object, or null. */
function jsonObject(data) {
	try {
		const value = JSON.parse(new TextDecoder("utf-8", { fatal: true }).decode(data));
		return isObject(value) ? value : null;
	} catch {
		return null;
	}
}
/** The mod ID a manifest states, or null when it is not one: at most 15 characters for a machine, 19 for an extension. */
function manifestId(manifest) {
	const valid = manifest["kind"] === "extension" ? /^[a-z][a-z0-9_]{0,18}$/ : /^[a-z][a-z0-9_]{0,14}$/;
	const id = manifest["id"];
	return typeof id === "string" && valid.test(id) ? id : null;
}
/** The ID of the mod in data (a .xymod file), checked whole, or why data is not a mod's package. */
function readXymod(data) {
	if (data.length < 32 || String.fromCharCode(...data.subarray(0, 4)) !== "XYMD") return { why: "it is not a mod package" };
	if (data.length > 4194304) return { why: "it is too large" };
	const view = new DataView(data.buffer, data.byteOffset, data.byteLength);
	const format = view.getUint16(4, true);
	if (format !== 4) return { why: `it was made for another version of Open-XY (package format ${format}, not 4)` };
	if (view.getUint32(8, true) !== data.length) return { why: "it is damaged (wrong size)" };
	const zeroed = data.slice();
	zeroed.fill(0, 12, 16);
	if (crc32(zeroed) >>> 0 !== view.getUint32(12, true)) return { why: "it is damaged (wrong checksum)" };
	const at = view.getUint32(20, true);
	const size = view.getUint32(24, true);
	const sections = view.getUint16(16, true);
	const head = view.getUint16(6, true) === 32 && data.length % 4 === 0 && sections <= MAX_SECTIONS;
	const placed = at % 16 === 0 && at >= 32 + 16 * sections && size <= 16384 && at + size <= data.length;
	const manifest = head && placed ? jsonObject(data.subarray(at, at + size)) : null;
	if (manifest?.["schema"] !== "open-xy.module" || manifest["schema_version"] !== 1) return { why: "it is damaged (unreadable manifest)" };
	if (manifest["device"] !== "op-xy") return { why: "it was not made for the OP-XY" };
	const words = KIND_WORDS[String(manifest["kind"])];
	if (words && !words.includes(view.getUint32(28, true))) return { why: "it is damaged (its header names another kind)" };
	const id = manifestId(manifest);
	return id === null ? { why: "its mod ID is not valid" } : { id };
}
/** Why data is not the .xymod package of mod id, or null. */
function xymodRefusal(data, id) {
	const read = readXymod(data);
	if ("why" in read) return read.why;
	return read.id === id ? null : `it holds the mod ${read.id}`;
}
/** Why data is not a settings.json this client reads, or null. */
function settingsRefusal(data) {
	const value = jsonObject(data);
	if (value?.["schema"] !== SCHEMA) return "it is not Open-XY mod settings";
	return value["schema_version"] === 1 ? null : "its version is not supported";
}
function withinLimits(value) {
	let count = 0;
	const pending = [[value, 0]];
	while (pending.length) {
		const [next, depth] = pending.pop();
		if (++count > MAX_VALUES || depth > MAX_DEPTH) return false;
		if (isObject(next)) count += Object.keys(next).length;
		if (next !== null && typeof next === "object") for (const child of Object.values(next)) pending.push([child, depth + 1]);
	}
	return count <= MAX_VALUES;
}
/** existing parsed: its value (null: missing or damaged) and what readSettings says of it. */
function parseSettings(existing) {
	if (!existing) return {
		value: null,
		state: "ok"
	};
	const value = jsonObject(existing);
	const version = value?.["schema"] === SCHEMA ? value["schema_version"] : void 0;
	if (Number.isInteger(version) && version > 1) return {
		value,
		state: "newer"
	};
	const usable = (part) => part === void 0 || isObject(part);
	if (!value || version !== 1 || !usable(value["modules"]) || !usable(value["options"])) return {
		value: null,
		state: "damaged"
	};
	return {
		value,
		state: "ok"
	};
}
function readSettings(existing) {
	const { value, state } = parseSettings(existing);
	const modules = value?.["modules"];
	const on = Object.entries(isObject(modules) ? modules : {}).filter(([, entry]) => isObject(entry) && entry["enabled"] === true);
	return {
		state,
		on: new Set(on.map(([id]) => id))
	};
}
/**
* settings.json with each mod in changes turned on or off and everything else existing holds kept. null: existing is
* a newer version, which stays as it is. A missing or unreadable one (the loader turns nothing on from it) starts
* afresh.
*/
function changeSettings(existing, changes) {
	const { value, state } = parseSettings(existing);
	if (state === "newer") return null;
	const { modules = {}, options = {} } = value ?? {};
	const merged = { ...modules };
	for (const [id, enabled] of [...changes].sort(([a], [b]) => order$2(a, b))) {
		const entry = merged[id];
		merged[id] = {
			...isObject(entry) ? entry : {},
			enabled
		};
	}
	const result = {
		...value ?? {
			schema: SCHEMA,
			schema_version: 1
		},
		modules: merged,
		options
	};
	const data = new TextEncoder().encode(`${JSON.stringify(result, null, 1)}\n`);
	const on = Object.values(merged).filter((entry) => isObject(entry) && entry["enabled"] === true).length;
	if ([...changes.values()].includes(true) && (data.length > MAX_SETTINGS || on > MAX_ENABLED || !withinLimits(result))) throw new Error("Too many mods: open-xy/settings.json would hold more than Open-XY reads.");
	return data;
}
/** existing without the entries of these mods (which turns them off); the rest, their options too, is kept. null: it has
* none of them. */
function dropEntries(existing, ids) {
	const { value } = parseSettings(existing);
	const modules = value?.["modules"];
	if (!isObject(modules) || !ids.some((id) => Object.hasOwn(modules, id))) return null;
	const left = Object.fromEntries(Object.entries(modules).filter(([id]) => !ids.includes(id)));
	return new TextEncoder().encode(`${JSON.stringify({
		...value,
		modules: left
	}, null, 1)}\n`);
}
var turnedOn = (ids) => new Map([...ids].map((id) => [id, true]));
/** changeSettings with every mod in ids turned on. */
var mergeSettings = (existing, ids) => changeSettings(existing, turnedOn(ids));
/** settings.json afresh for an Open-XY older than the one that wrote newer: each mod whose entry there says plainly that
* it is on or off stays so, and ids are on. What else is in newer (its options too) may mean something else by now. */
function olderSettings(newer, ids) {
	const modules = jsonObject(newer)?.["modules"];
	const carried = /* @__PURE__ */ new Map();
	for (const [id, entry] of Object.entries(isObject(modules) ? modules : {})) if (MOD_ID.test(id) && isObject(entry) && typeof entry["enabled"] === "boolean") carried.set(id, entry["enabled"]);
	return changeSettings(null, new Map([...carried, ...turnedOn(ids)]));
}
var POOLS = [
	"engine",
	"effect",
	"player"
];
/** Pages the OS has of its own (2 and 7: samplers, 21: effects): a machine built into the firmware there has no page of
* its own, which its file needs. */
var STOCK_PAGES = /* @__PURE__ */ new Set([
	2,
	7,
	21
]);
/** Pages to give such a machine: of those the loader gives mods (82 to 254), not 82 and 83, which 2op FM and Macro Osc
* always have, nor those from 203, where Open-XY reserves some. One the firmware has itself, the loader changes. */
var FIRST_PAGE = 84;
var PAGES = 119;
var isHeld = (n) => Number.isInteger(n) && n >= 1 && n <= 255;
var NUMBER_FIELDS = {
	engine: isHeld,
	effect: isHeld,
	player: isHeld,
	page: isHeld
};
var SKIP_FIELDS = {
	crc32: (value) => typeof value === "string" && /^[0-9a-f]{8}$/.test(value),
	reason: (value) => typeof value === "string" && /^[a-z0-9-]{1,23}$/.test(value)
};
/** The names of an entry's fields that this client knows; null: one has a value it can't have. */
function knownFields(entry, fields) {
	const names = isObject(entry) ? Object.keys(fields).filter((name) => Object.hasOwn(entry, name)) : [];
	return names.every((name) => fields[name](entry[name])) ? names : null;
}
/** An entry of state.json's or layout.json's numbers, or null. */
function modNumbers(entry) {
	const names = knownFields(entry, NUMBER_FIELDS);
	const pool = POOLS.find((name) => name === names?.[0]);
	if (!pool || names?.length !== 2 || names[1] !== "page") return null;
	const { [pool]: number, page } = entry;
	return {
		pool,
		number,
		page
	};
}
/** The numbers a build's layout.json (its machines) has for the mods ids. */
function layoutNumbers(machines, ids) {
	const out = /* @__PURE__ */ new Map();
	if (!isObject(machines)) return out;
	for (const id of ids) {
		const numbers = Object.hasOwn(machines, id) ? modNumbers(machines[id]) : null;
		if (!numbers) continue;
		const stock = numbers.pool !== "player" && STOCK_PAGES.has(numbers.page);
		out.set(id, stock ? {
			...numbers,
			page: null
		} : numbers);
	}
	return out;
}
/** What no two mods may both have. (The OS reads an effect's number as an engine's; a player's is apart.) */
var taken = ({ pool, number, page }) => [`${pool === "player" ? "player" : "engine"} ${number}`, `page ${page}`];
/** The first page not in used, from the mod's own place on (as the loader looks: FNV-1a of its ID), or null. */
function freePage(id, used) {
	let hash = 2166136261;
	for (const char of id) hash = Math.imul(hash ^ char.charCodeAt(0), 16777619) >>> 0;
	for (let i = 0; i < PAGES; i++) {
		const page = FIRST_PAGE + (hash % PAGES + i) % PAGES;
		if (!used.has(`page ${page}`)) return page;
	}
	return null;
}
/** The fields of the object at text[at] (text is JSON). */
function textRows(text, at) {
	const token = /"(?:[^"\\]|\\.)*"|[[\]{},:]|[^[\]{},:"\s]+/g;
	token.lastIndex = at;
	const rows = [];
	let row = null;
	let depth = 0;
	for (let found = token.exec(text); found; found = token.exec(text)) {
		const [word] = found;
		if (word === "}" || word === "]") depth--;
		if (depth === 0 && word === "}" || depth === 1 && word === ",") {
			if (row) rows.push(row);
			row = null;
			if (depth === 0) break;
		} else if (depth && row && word !== ":") {
			row.from ||= found.index;
			row.end = token.lastIndex;
		} else if (depth && !row) row = {
			name: JSON.parse(word),
			at: found.index,
			from: 0,
			end: 0
		};
		if (word === "{" || word === "[") depth++;
	}
	return rows;
}
/** Every number from 1 to 255 in a JSON value, at any depth. */
function wholeNumbers(value) {
	if (value !== null && typeof value === "object") return Object.values(value).flatMap(wholeNumbers);
	return isHeld(value) ? [value] : [];
}
var NO_STATE = "{\"schema\": \"open-xy.state\", \"schema_version\": 1,\n\"numbers\": {\n},\n\"skipped\": {\n}}\n";
/** state.json, whole and of this version (a missing one: empty); null: damaged, or newer. A later version may add fields
* and entries of another form (Open-XY's docs/loadable-standard.md): any of the numbers there may be held, in every pool.
* A value that a known field can't have is damage. */
function readState(existing) {
	const data = existing ?? new TextEncoder().encode(NO_STATE);
	const value = data.length <= MAX_SETTINGS ? jsonObject(data) : null;
	if (value?.["schema"] !== "open-xy.state" || value["schema_version"] !== 1 || !withinLimits(value)) return null;
	const { numbers: held = {}, skipped: skipping = {} } = value;
	if (!isObject(held) || !isObject(skipping)) return null;
	const text = new TextDecoder().decode(data);
	const root = textRows(text, text.indexOf("{"));
	const part = (name) => {
		const row = root.find((field) => field.name === name);
		return row ? textRows(text, row.from) : [];
	};
	const [numbers, skipped] = [part("numbers"), part("skipped")];
	const once = (rows, object) => rows.length === Object.keys(object).length;
	if (!once(root, value) || !once(numbers, held) || !once(skipped, skipping)) return null;
	const slots = [];
	const others = [];
	for (const [id, entry] of Object.entries(held)) {
		if (!knownFields(entry, NUMBER_FIELDS)) return null;
		const own = MOD_ID.test(id) ? modNumbers(entry) : null;
		if (own) slots.push(...taken(own));
		const rest = own ? Object.entries(entry).filter(([name]) => !Object.hasOwn(NUMBER_FIELDS, name)) : entry;
		others.push(...wholeNumbers(rest));
	}
	const skips = /* @__PURE__ */ new Set();
	for (const [id, skip] of Object.entries(skipping)) {
		const known = knownFields(skip, SKIP_FIELDS);
		if (!known) return null;
		if (known.length === 2 && MOD_ID.test(id)) skips.add(id);
	}
	if (slots.length > 2 * MAX_HELD || skips.size > MAX_SKIPPED || new Set(slots).size !== slots.length) return null;
	return {
		text,
		root,
		numbers,
		skipped,
		used: /* @__PURE__ */ new Set([...slots, ...others.flatMap((n) => [
			`engine ${n}`,
			`player ${n}`,
			`page ${n}`
		])]),
		skips
	};
}
/** Whether data is state.json whole, of this version or a newer one. */
function stateWhole(data) {
	const value = jsonObject(data);
	const version = value?.["schema"] === "open-xy.state" ? value["schema_version"] : void 0;
	return Number.isInteger(version) && version > 1 || readState(data) !== null;
}
/**
* state.json with each mod's numbers in it as well, or null: nothing to add, or existing is damaged or a newer version.
* The rest of its text stays as it stands. A mod that has an entry there keeps it. One without a page of its own, or
* whose page another mod has, gets a free one; one whose number another mod has gets its own from the loader, as all do
* when the file would be more than Open-XY reads. unskip: the mods it skips after a crash are no longer skipped.
*/
function seedState(existing, numbers, unskip = false) {
	const state = readState(existing);
	if (!state) return null;
	const { root, used, skips } = state;
	const held = new Set(state.numbers.map(({ name }) => name));
	const added = [];
	const pageless = ({ page }) => Number(page === null);
	for (const [id, asked] of [...numbers].sort(([a, m], [b, n]) => pageless(m) - pageless(n) || order$2(a, b))) {
		const own = asked.page !== null && !used.has(`page ${asked.page}`) ? asked : {
			...asked,
			page: freePage(id, used)
		};
		const full = held.size + added.length >= MAX_HELD;
		if (own.page === null || held.has(id) || full || taken(own).some((slot) => used.has(slot))) continue;
		added.push(`  "${id}": {"${own.pool}": ${own.number}, "page": ${own.page}}`);
		for (const slot of taken(own)) used.add(slot);
	}
	const unskips = unskip && skips.size > 0;
	if (!added.length && !unskips) return null;
	const edits = [];
	const place = (name) => root.find((row) => row.name === name);
	if (unskips) {
		const left = state.skipped.filter(({ name }) => !skips.has(name));
		const rows = left.map(({ at, end }) => `  ${state.text.slice(at, end)}`).join(",\n");
		const { from, end } = place("skipped");
		edits.push({
			at: from,
			end,
			text: `{\n${rows}${left.length ? "\n" : ""}}`
		});
	}
	if (added.length) {
		const rows = added.sort(order$2).join(",\n");
		const last = state.numbers.at(-1);
		const all = place("numbers");
		if (last) edits.push({
			at: last.end,
			end: last.end,
			text: `,\n${rows}`
		});
		else if (all) edits.push({
			at: all.from,
			end: all.end,
			text: `{\n${rows}\n}`
		});
		else edits.push({
			at: root.at(-1).end,
			end: root.at(-1).end,
			text: `,\n"numbers": {\n${rows}\n}`
		});
	}
	let { text } = state;
	for (const edit of edits.sort((a, b) => b.at - a.at)) text = text.slice(0, edit.at) + edit.text + text.slice(edit.end);
	const data = new TextEncoder().encode(text);
	return added.length && !readState(data) ? seedState(existing, /* @__PURE__ */ new Map(), unskip) : data;
}
var readOr = (client, path, options) => orMissing(client.readFile(path, options), null);
/** The file at path, and what to go on from: itself, or the copy left of it (`copied`) when it is missing or damaged. */
async function readContract(client, path, whole, options) {
	const stored = await readOr(client, path, options);
	if (stored && whole(stored)) return {
		stored,
		from: stored,
		copied: false
	};
	const copy = await readOr(client, previousOf(path), options);
	return copy && whole(copy) ? {
		stored,
		from: copy,
		copied: true
	} : {
		stored,
		from: stored,
		copied: false
	};
}
/** Writes the file at path; a copy it was made from has done its work. */
async function writeContract(client, path, data, copied, options) {
	await client.writeFile(path, data, options);
	if (copied) await orMissing(client.deleteFile(previousOf(path), options), void 0);
}
/** Gives each mod in numbers its numbers from the build's layout, so projects made with it find it: before Open-XY first
* starts with it, and only where state.json has none. unskip: as seedState's. No number in state.json is ever changed or
* dropped (a project whose machine has none loses that track's sound when it is next saved), and a newer version's file
* stays as it is: the loader reads the numbers in it. */
async function keepNumbers(client, numbers, options, unskip = false) {
	if (!numbers.size && !unskip) return;
	const { stored, from, copied } = await readContract(client, STATE, stateWhole, options);
	if (!stored && await readOr(client, STATE_DAMAGED, options)) return;
	const seeded = seedState(from, numbers, unskip);
	if (seeded) await writeContract(client, STATE, seeded, copied, options);
}
/** settings.json as readContract gives it. */
var readStored = (client, options) => readContract(client, SETTINGS$1, (data) => parseSettings(data).state !== "damaged", options);
/** Throws, with nothing written, when Open-XY's mod settings have no room for these mods (IDs) too. sendMods doesn't
* look: call this first. */
async function checkMods(client, ids, options = {}) {
	const on = [...ids];
	const { from } = await readStored(client, options);
	if (!mergeSettings(from, on)) olderSettings(from, on);
}
/** Which of a build's mods to turn on, asked before any is sent: all but those that are on the OP-XY and off there (a
* switch that waits for the next boot counted), which stay off unless turnOn names them. A mod that is off without its
* file was deleted, and is turned on. Its file goes last: a cut after it would leave a mod that is there and off. */
async function planMods(client, mods, turnOn, options) {
	const files = new Set((await orMissing(client.listDir(MODULES, options), [])).map(({ name }) => name));
	const { value } = parseSettings((await readStored(client, options)).from);
	const modules = isObject(value?.["modules"]) ? value["modules"] : {};
	const { mods: waiting } = await configGet(client, options);
	const chosen = new Set(turnOn);
	const isOff = (id) => {
		const entry = Object.hasOwn(modules, id) ? modules[id] : null;
		return !(waiting.get(id) ?? !(isObject(entry) && entry["enabled"] === false));
	};
	const off = new Set([...mods.keys()].filter(isOff));
	const there = (id) => files.has(`${id}.xymod`);
	const pick = (test) => new Map([...mods].filter(([id]) => test(id)));
	const late = (id) => off.has(id) && !there(id);
	return {
		on: new Set([...mods.keys()].filter((id) => chosen.has(id) || !off.has(id) || !there(id))),
		first: pick((id) => !late(id)),
		last: pick(late)
	};
}
/** Before enableMods, for a build that was just put in place: settings.json from a newer Open-XY, from which this one would
* turn on nothing, is copied to SETTINGS_NEWER (whole before anything else changes), then replaced by olderSettings.
* Whether it was. */
async function startSettings(client, ids, options) {
	const { from, copied } = await readStored(client, options);
	if (!from || parseSettings(from).state !== "newer") return false;
	const fresh = olderSettings(from, ids);
	await client.writeFile(SETTINGS_NEWER, from, options);
	await writeContract(client, SETTINGS$1, fresh, copied, options);
	return true;
}
/** Writes each package (by the ID readXymod gives) that the OP-XY doesn't hold already, whole or not at all. A new mod
* stays off until setMods turns it on. */
async function sendMods(client, mods, { onProgress, onFailed, ...options } = {}) {
	const held = new Map((await orMissing(client.listDir(MODULES, options), [])).filter((entry) => entry.kind === "file").map((entry) => [entry.name, entry.size]));
	const total = [...mods.values()].reduce((sum, data) => sum + data.length, 0);
	let before = 0;
	for (const [id, data] of mods) {
		const path = `${MODULES}/${id}.xymod`;
		try {
			if (!(held.get(`${id}.xymod`) === data.length && hex(await client.fileSha256(path, data.length, options)) === hex(await sha256(data)))) await client.writeFile(path, data, {
				...options,
				onProgress: (done) => onProgress?.(before + done, total)
			});
		} catch (error) {
			if (!onFailed || !client.connected || isXyfError(error, "disconnected", "aborted")) throw error;
			onFailed(id, error);
		}
		before += data.length;
		onProgress?.(before, total);
	}
}
/** Turns mods (by ID) on or off in Open-XY's settings now, after their packages are there; every other mod and option
* stays as it is. A switch of theirs that waits for the next boot (switchMods) goes. False: the settings are from a newer
* Open-XY and were left alone. */
async function setMods(client, changes, options = {}) {
	const { stored, from, copied } = await readStored(client, options);
	const changed = changeSettings(from, changes);
	if (!changed) return false;
	if (!stored || hex(stored) !== hex(changed)) await writeContract(client, SETTINGS$1, changed, copied, options);
	const { mods: waiting } = await configGet(client, options);
	const older = [...changes].filter(([id, on]) => waiting.has(id) && waiting.get(id) !== on);
	if (older.length) await configSend(client, { mods: new Map(older) }, options);
	return true;
}
/** Turns mods (by ID) on or off at the OP-XY's next boot, as its own Mods page does: until then the switch waits with
* the menu's changes, where it can be undone. An XY Forever before protocol 1.58 changes the settings now (setMods).
* False: the settings are from a newer Open-XY and were left alone. */
async function switchMods(client, changes, options = {}) {
	if (!modSwitchesSupported(client)) return setMods(client, changes, options);
	const all = [...changes];
	for (let at = 0; at < all.length; at += SWITCHES) await configSend(client, { mods: new Map(all.slice(at, at + SWITCHES)) }, options);
	return true;
}
/** Switches in one request: an ID is at most 31 characters, the text 2047. */
var SWITCHES = 60;
/** Turns ids on in settings.json, after their packages (setMods). */
var enableMods = (client, ids, options = {}) => setMods(client, turnedOn(ids), options);
/** The mods of a build whose firmware is on the OP-XY already, sent and turned on as addOpenXyFirmware does: one without
* machine numbers gets the build's, and one that is there and off stays off, unless turnOn names it. False: as setMods. */
async function updateMods(client, bundle, { turnOn = [], onProgress, ...options } = {}) {
	const { on, first, last } = await planMods(client, bundle.mods, turnOn, options);
	await checkMods(client, on, options);
	await sendMods(client, first, {
		...options,
		onProgress
	});
	await keepNumbers(client, bundle.numbers, options);
	if (!await enableMods(client, on, options)) return false;
	if (last.size) await sendMods(client, last, {
		...options,
		onProgress
	});
	return true;
}
/** Destructive: turns mods (by ID) off now, then deletes their files; one without a file is fine. A cut in between leaves
* mods that are off: call it again. Their options and the numbers in state.json stay, so old projects find a mod that
* comes back. Damaged settings turn no mod on and stay as they are. False: the settings are from a newer Open-XY and
* nothing was changed. */
async function removeMods(client, ids, options = {}) {
	const gone = [...ids];
	const { from, copied } = await readStored(client, options);
	if (parseSettings(from).state === "newer") return false;
	const { mods: waiting } = await configGet(client, options);
	const switched = gone.filter((id) => waiting.get(id));
	if (switched.length) await switchMods(client, new Map(switched.map((id) => [id, false])), options);
	const left = dropEntries(from, gone);
	if (left) await writeContract(client, SETTINGS$1, left, copied, options);
	for (const id of gone) await orMissing(client.deleteFile(`${MODULES}/${id}.xymod`, options), void 0);
	return true;
}
// src/open-xy-zip.ts
/** Stock OS 1.2.1 os.ldr SHA-256 (protocol/v1.json, generated into v1.ts). */
var STOCK_SHA256 = TRANSPORT.stockOsLdrSha256.value;
var BUILD_FORMAT = "opxy-kit-build/1";
var LAYOUT_FORMAT = "opxy-layout/1";
var PROFILE = "opxy-1.2.1";
var MAX_MEMBERS = 4096;
var MAX_TOTAL_BYTES = 33554432;
var MAX_META_BYTES = 262144;
var MAX_CONTENT_FILE = 4194304;
var MAX_LIST_PATH = 160;
var HEX64 = /^[0-9a-f]{64}$/;
var CATALOG = "content/op1_factory.json";
var MODULE = /^open-xy\/modules\/([^/]+)\.xymod$/;
var MOD_SETTINGS = "open-xy/settings.json";
/** True when data starts with a ZIP local-header or empty-archive signature (PK\x03\x04 or PK\x05\x06). */
function isZipData(data) {
	return data.length >= 4 && data[0] === 80 && data[1] === 75 && (data[2] === 3 && data[3] === 4 || data[2] === 5 && data[3] === 6);
}
var order$1 = (a, b) => a < b ? -1 : a > b ? 1 : 0;
function fail(reason) {
	throw new Error(reason);
}
async function inflateRaw(compressed, expectedSize) {
	const copy = new Uint8Array(compressed.byteLength);
	copy.set(compressed);
	const reader = new Blob([copy]).stream().pipeThrough(new DecompressionStream("deflate-raw")).getReader();
	const chunks = [];
	let total = 0;
	for (;;) {
		const { done, value } = await reader.read();
		if (done) break;
		total += value.byteLength;
		if (total > expectedSize) {
			await reader.cancel();
			fail("the ZIP file is damaged (a file expands past its declared size).");
		}
		chunks.push(value);
	}
	const out = new Uint8Array(total);
	let at = 0;
	for (const chunk of chunks) {
		out.set(chunk, at);
		at += chunk.byteLength;
	}
	return out;
}
/** Extracts regular files from a ZIP (STORED or DEFLATE), checking headers, sizes, bounds and CRC-32. */
async function readZipMembers(data) {
	if (data.length < 22) fail("it is not a ZIP file.");
	const view = new DataView(data.buffer, data.byteOffset, data.byteLength);
	const names = new TextDecoder("utf-8", { fatal: true });
	let end = -1;
	for (let i = data.length - 22; i >= Math.max(0, data.length - 22 - 65535); i--) if (view.getUint32(i, true) === 101010256 && view.getUint16(i + 20, true) === data.length - (i + 22)) {
		end = i;
		break;
	}
	if (end < 0) fail("it is not a usable ZIP file (missing end record).");
	const disk = view.getUint16(end + 4, true);
	const cdDisk = view.getUint16(end + 6, true);
	const diskEntries = view.getUint16(end + 8, true);
	const count = view.getUint16(end + 10, true);
	const cdSize = view.getUint32(end + 12, true);
	const cdOffset = view.getUint32(end + 16, true);
	if (disk !== 0 || cdDisk !== 0 || diskEntries !== count || count === 65535 || cdOffset === 4294967295) fail("it is not a supported ZIP file (multi-disk or ZIP64).");
	if (count > MAX_MEMBERS) fail(`the ZIP file has more than ${MAX_MEMBERS} entries.`);
	if (cdOffset + cdSize > end) fail("the ZIP file is damaged (central directory out of bounds).");
	const out = /* @__PURE__ */ new Map();
	let at = cdOffset;
	let totalUnpacked = 0;
	for (let n = 0; n < count; n++) {
		if (at + 46 > cdOffset + cdSize || view.getUint32(at, true) !== 33639248) fail("the ZIP file is damaged (central directory).");
		const flags = view.getUint16(at + 8, true);
		const method = view.getUint16(at + 10, true);
		const expectedCrc = view.getUint32(at + 16, true);
		const packed = view.getUint32(at + 20, true);
		const size = view.getUint32(at + 24, true);
		const nameLen = view.getUint16(at + 28, true);
		const extraLen = view.getUint16(at + 30, true);
		const commentLen = view.getUint16(at + 32, true);
		const local = view.getUint32(at + 42, true);
		if (at + 46 + nameLen + extraLen + commentLen > cdOffset + cdSize) fail("the ZIP file is damaged (truncated entry).");
		let name;
		try {
			name = names.decode(data.subarray(at + 46, at + 46 + nameLen));
		} catch {
			fail("the ZIP file has a non-UTF-8 filename.");
		}
		at += 46 + nameLen + extraLen + commentLen;
		if (name.endsWith("/")) {
			if (size !== 0 || packed !== 0) fail(`the ZIP file is damaged (${name} is a non-empty folder entry).`);
			continue;
		}
		if (out.has(name)) fail(`the ZIP file lists ${name} more than once.`);
		if ((flags & 1) !== 0) fail(`the ZIP file is encrypted (${name}).`);
		if (method !== 0 && method !== 8) fail(`the ZIP file uses an unsupported compression method for ${name}.`);
		if (size > (name === "os.ldr" ? MAX_IMAGE : name === "build.json" || name === "layout.json" ? MAX_META_BYTES : MAX_CONTENT_FILE)) fail(`${name} is too large (${size.toLocaleString("en-US")} bytes).`);
		totalUnpacked += size;
		if (totalUnpacked > MAX_TOTAL_BYTES) fail("the ZIP file is larger than an Open-XY build can be.");
		if (local + 30 > cdOffset || view.getUint32(local, true) !== 67324752) fail(`the ZIP file is damaged (missing local header for ${name}).`);
		const localStart = local + 30 + view.getUint16(local + 26, true) + view.getUint16(local + 28, true);
		if (localStart + packed > cdOffset) fail(`the ZIP file is truncated (${name}).`);
		const raw = data.subarray(localStart, localStart + packed);
		let body;
		if (method === 0) {
			if (packed !== size) fail(`the ZIP file is damaged (size mismatch for ${name}).`);
			body = raw;
		} else {
			try {
				body = await inflateRaw(raw, size);
			} catch (error) {
				fail(`could not unpack ${name} (${error.message}).`);
			}
			if (body.length !== size) fail(`the ZIP file is damaged (unpacked size mismatch for ${name}).`);
		}
		if (crc32(body) >>> 0 !== expectedCrc) fail(`the ZIP file is damaged (CRC mismatch for ${name}).`);
		out.set(name, body);
	}
	return out;
}
function asObject(value, label) {
	if (value === null || typeof value !== "object" || Array.isArray(value)) fail(`${label} must be a JSON object.`);
	return value;
}
function parseJsonObject(bytes, label) {
	try {
		return asObject(JSON.parse(new TextDecoder("utf-8", { fatal: true }).decode(bytes)), label);
	} catch (error) {
		fail(`${label} is not valid JSON (${error.message}).`);
	}
}
/** Validates a content/<rel> path against XY Forever's files.sha256, content-switch, and depth rules. */
function checkContentPath(rel) {
	const listed = `content/${rel}`;
	if (!rel || listed.length > MAX_LIST_PATH) fail(`content path is empty or too long: ${listed}.`);
	if (!/^[\x20-\x7e]+$/.test(rel) || /[\\:"]/.test(rel)) fail(`content path has unsupported characters: ${listed}.`);
	if (/bootloader/i.test(rel)) fail(`content path is not allowed: ${listed}.`);
	const parts = rel.split("/");
	if (parts.some((part) => !part || part === "." || part === ".." || /[. ]$/.test(part))) fail(`content path is not usable: ${listed}.`);
	const first = parts[0].toLowerCase();
	if (first === "dlc" || first === "user") fail(`content path may not touch ${first}/: ${listed}.`);
	if (depthRefusal(`/yaffs2/xy-forever/firmware/x/${listed}`)) fail(`content path is too deep for the OP-XY (${listed}: at most 2 subfolders inside content/).`);
}
function stringList(value, label) {
	if (value === void 0) return [];
	if (!Array.isArray(value) || !value.every((v) => typeof v === "string")) fail(`${label} must be a list of names.`);
	return value;
}
/**
* Parses and checks an Open-XY builder ZIP (downloaded from open-xy.com). Throws an Error with a plain reason if the
* archive is not a valid Open-XY build on stock OS 1.2.1.
*/
async function parseOpenXyZip(data) {
	const members = await readZipMembers(data);
	const buildBytes = members.get("build.json");
	if (!buildBytes) fail("it is not an Open-XY build ZIP (missing build.json).");
	const build = parseJsonObject(buildBytes, "build.json");
	if (build["format"] !== BUILD_FORMAT) fail(`unsupported Open-XY build format (${String(build["format"] ?? "missing")}).`);
	if (build["source_sha256"] !== STOCK_SHA256) fail("this Open-XY build was not built from stock OP-XY OS 1.2.1.");
	let version = "";
	if (build["version"] !== void 0) {
		if (typeof build["version"] !== "string" || !build["version"].trim() || build["version"].length > 31 || !/^[\x20-\x7e]+$/.test(build["version"]) || build["version"].includes("=")) fail("build.json has an invalid version.");
		version = build["version"].trim();
	}
	if (build["channel"] === "beta" && !/beta/i.test(version) && version.length <= 26) version = `${version} beta`.trim();
	const offers = build["interface"];
	const filesObj = asObject(build["files"], "build.json files");
	const expected = /* @__PURE__ */ new Map();
	for (const [path, digest] of Object.entries(filesObj)) {
		if (typeof digest !== "string" || !HEX64.test(digest)) fail(`build.json has an invalid hash for ${path}.`);
		if (path !== "os.ldr" && !path.startsWith("content/") && !MODULE.test(path) && path !== MOD_SETTINGS) fail(`build.json lists an unsupported file: ${path}.`);
		expected.set(path, digest);
	}
	if (!expected.has("os.ldr")) fail("the Open-XY build ZIP is missing os.ldr.");
	if (!expected.has(CATALOG)) fail("the Open-XY build ZIP is missing content/op1_factory.json.");
	const allowed = /* @__PURE__ */ new Set([
		...expected.keys(),
		"build.json",
		"layout.json"
	]);
	const extras = [...members.keys()].filter((name) => !allowed.has(name)).sort(order$1);
	if (extras.length) fail(`the ZIP contains unexpected files: ${extras.slice(0, 5).join(", ")}.`);
	const missing = [...expected.keys()].filter((name) => !members.has(name)).sort(order$1);
	if (missing.length) fail(`the Open-XY build ZIP is missing ${missing.slice(0, 5).join(", ")}.`);
	for (const [path, want] of expected) if (hex(await sha256(members.get(path))) !== want) fail(`${path} does not match its SHA-256 in build.json.`);
	const osLdr = members.get("os.ldr");
	const whyImage = firmwareRefusal(osLdr);
	if (whyImage) fail(`its os.ldr is not a usable OP-XY firmware: ${whyImage}`);
	const mods = /* @__PURE__ */ new Map();
	for (const path of [...expected.keys()].sort(order$1)) {
		const id = MODULE.exec(path)?.[1];
		const why = id ? xymodRefusal(members.get(path), id) : path === MOD_SETTINGS ? settingsRefusal(members.get(path)) : null;
		if (why) fail(`${path} can't be used: ${why}.`);
		if (id) mods.set(id, members.get(path));
	}
	let machines = [];
	let numbers = /* @__PURE__ */ new Map();
	let extensions = [];
	const layoutBytes = members.get("layout.json");
	if (layoutBytes) {
		const layout = parseJsonObject(layoutBytes, "layout.json");
		if (layout["format"] !== LAYOUT_FORMAT) fail(`unsupported Open-XY layout format (${String(layout["format"] ?? "missing")}).`);
		if (layout["profile"] !== void 0 && layout["profile"] !== PROFILE) fail(`this Open-XY build targets ${String(layout["profile"])}, not ${PROFILE}.`);
		machines = stringList(layout["selected"], "layout.json selected");
		numbers = layoutNumbers(layout["machines"], mods.keys());
		extensions = stringList(layout["extensions"], "layout.json extensions");
	}
	const contentPaths = [...expected.keys()].filter((p) => p.startsWith("content/")).map((p) => p.slice(8)).sort(order$1);
	if (contentPaths.length + 2 > MAX_MEMBERS) fail("the Open-XY build has too many content files.");
	const content = /* @__PURE__ */ new Map();
	let contentBytes = 0;
	for (const rel of contentPaths) {
		checkContentPath(rel);
		const body = members.get(`content/${rel}`);
		content.set(rel, body);
		contentBytes += body.length;
	}
	return {
		version,
		interface: typeof offers === "string" && /^\d{1,3}\.\d{1,3}$/.test(offers) ? offers : "",
		osLdr,
		content,
		loader: [...expected.keys()].some((path) => path.startsWith("open-xy/")),
		mods,
		numbers,
		machines,
		extensions,
		contentBytes,
		totalBytes: osLdr.length + contentBytes
	};
}
/** Suggested name for a new Open-XY entry: "Open-XY", or "Open-XY 2" and so on when names taken have it. Never with the
* version, which the menu and the website show after the name; the bundle is only there for sites that already pass it. */
function defaultOpenXyName(_bundle, taken = []) {
	return freeOpenXyName(taken);
}
function freeOpenXyName(taken) {
	const used = new Set([...taken].map((name) => name.toLowerCase()));
	for (let n = 1;; ++n) {
		const name = n === 1 ? "Open-XY" : `Open-XY ${n}`;
		if (!used.has(name.toLowerCase())) return name;
	}
}
/** The name an entry has once a build is put in its place, taken being the other entries' names: its own, but one that is
* only Open-XY and a version (what a new entry was called before) becomes the default name. */
var updatedOpenXyName = (name, taken) => /^Open-XY (\d+(\.\d+)+([-+][0-9A-Za-z.+-]+)?( beta)?|beta)$/.test(name) ? freeOpenXyName(taken) : name;
// src/open-xy-installed.ts
/** Each processor's record of its unfinished starts, the audio one's first: either keeps every mod off on both. */
var STARTING = ["starting", "starting-gui"].map((name) => `${OPEN_XY_ROOT}/logs/${name}.json`);
var CRASH = `${OPEN_XY_ROOT}/crash.json`;
var NEXT_START = `${OPEN_XY_ROOT}/next-start.json`;
var DAMAGED = "The file is damaged.";
var NO_CRC = "00000000";
var text$1 = (value) => typeof value === "string" ? value : "";
/** A package's header fields, or null when head does not start one of size bytes. */
function headerOf(head, size) {
	if (head.length < 32 || String.fromCharCode(...head.subarray(0, 4)) !== "XYMD") return null;
	const view = new DataView(head.buffer, head.byteOffset, head.byteLength);
	if (view.getUint32(8, true) !== size) return null;
	return {
		format: view.getUint16(4, true),
		crc32: view.getUint32(12, true).toString(16).padStart(8, "0"),
		at: view.getUint32(20, true),
		bytes: view.getUint32(24, true)
	};
}
/** The bytes of a package that the list needs: its header and manifest. The first read holds most manifests whole. */
async function readHead(client, path, size, options) {
	const step = client.info.limits.read;
	const first = await client.readRange(path, 0, Math.min(step, size), options);
	const header = headerOf(first, size);
	if (!header || header.format !== 4 || header.bytes > 16384) return first;
	const end = Math.min(header.at + header.bytes, size);
	if (header.at < 32 || header.at > size || end <= first.length) return first;
	const head = new Uint8Array(end);
	head.set(first);
	for (let done = first.length; done < end;) {
		const piece = await client.readRange(path, done, Math.min(step, end - done), options);
		if (!piece.length) return head.subarray(0, done);
		head.set(piece, done);
		done += piece.length;
	}
	return head;
}
/** What a package's first bytes say of it. */
function modFile(id, size, head) {
	const unread = {
		id,
		name: id,
		kind: "",
		version: "",
		needs: "",
		crc32: "",
		problem: DAMAGED
	};
	const header = headerOf(head, size);
	if (!header) return unread;
	if (header.format !== 4) return {
		...unread,
		crc32: header.crc32,
		problem: null
	};
	const { at, bytes } = header;
	const manifest = at >= 32 && at + bytes <= head.length ? jsonObject(head.subarray(at, at + bytes)) : null;
	const own = manifest?.["schema"] === "open-xy.module" ? manifestId(manifest) : null;
	if (!manifest || own === null) return {
		...unread,
		crc32: header.crc32
	};
	const version = text$1(manifest["version"]);
	const imports = manifest["imports"];
	return {
		id,
		name: text$1(manifest["title"]) || text$1(manifest["name"]) || id,
		kind: text$1(manifest["kind"]),
		version: version === "0.0.0" ? "" : version,
		needs: isObject(imports) ? text$1(imports["open-xy"]) : "",
		crc32: header.crc32,
		problem: own === id ? null : `Its file has to be named ${own}.xymod.`
	};
}
/** A version-1 record of schema, or null (missing, damaged or newer). */
function record(data, schema) {
	const value = data && jsonObject(data);
	return value?.["schema"] === schema && value["schema_version"] === 1 ? value : null;
}
function modStatus(data) {
	const value = record(data, "open-xy.status");
	const modules = value?.["modules"];
	if (!isObject(modules)) return null;
	const imports = value?.["imports"];
	const rows = Object.entries(modules).flatMap(([id, row]) => isObject(row) && typeof row["reason"] === "number" ? [[id, {
		state: text$1(row["state"]),
		reason: row["reason"],
		why: text$1(row["why"]),
		crc32: text$1(row["crc32"]) || NO_CRC
	}]] : []);
	return {
		offers: isObject(imports) ? text$1(imports["open-xy"]) : "",
		rows: new Map(rows)
	};
}
/** Whether one processor's record of its unfinished starts keeps every mod off at the next start. */
function startsHeld(starting) {
	if (!starting) return null;
	const marker = jsonObject(starting);
	const ours = marker?.["schema"] === "open-xy.starting";
	const version = marker?.["schema_version"];
	const attempts = marker?.["attempts"];
	if (ours && version === 1 && attempts === 2) return "starts";
	return ours && typeof version === "number" && version > 1 || ours && version === 1 && attempts === 1 ? null : "marker";
}
/** Whether crash.json does. */
function crashesHeld(crash) {
	const crashes = record(crash, "open-xy.crash")?.["unattributed_in_a_row"];
	return typeof crashes === "number" && crashes >= 2;
}
/** What the loader makes of both processors' STARTING and of crash.json at its next start. One crash, or a start asked for without
* mods (next-start.json), turns them off for that start alone: not held. */
function modsHeld(starting, crash) {
	const starts = starting.map(startsHeld);
	return starts.find((held) => held === "starts") ?? starts.find(Boolean) ?? (crashesHeld(crash) ? "crashes" : null);
}
/** Ends what keeps every mod off (InstalledMods.held): deletes those records, as they are now, and nothing else, so mods
* load again at the next start. Ask first: a mod that crashed is still on. For crash.json that is the contract's
* acknowledgement of the crashes. */
async function letModsLoad(client, options = {}) {
	const read = (path) => orMissing(client.readFile(path, options), null);
	const remove = (path) => orMissing(client.deleteFile(path, options), void 0);
	for (const path of STARTING) if (startsHeld(await read(path))) await remove(path);
	if (crashesHeld(await read(CRASH))) await remove(CRASH);
}
/** Deletes what an Open-XY that was just replaced left of its crashes and unfinished starts: the new one would count them
* as its own, or keep every mod off for a record from a newer version. So would a newer version's request for one start
* without mods, which an older loader follows at every start. */
async function forgetStarts(client, options) {
	const remove = (path) => orMissing(client.deleteFile(path, options), void 0);
	for (const path of [...STARTING, CRASH]) await remove(path);
	const request = await orMissing(client.readFile(NEXT_START, options), null);
	if (request && Number(jsonObject(request)?.["schema_version"]) > 1) await remove(NEXT_START);
}
/** The mods on the OP-XY, whether they are on, and what Open-XY's last start said of them. Quick: one short read or two a
* package, and the small files beside them. */
async function installedMods(client, options = {}) {
	const read = (path) => orMissing(client.readFile(path, options), null);
	const files = [];
	for (const { name, kind, size } of await orMissing(client.listDir(MODULES, options), [])) {
		if (kind !== "file" || name.startsWith(".") || !name.endsWith(".xymod")) continue;
		const id = name.slice(0, -6);
		try {
			const head = size < 32 ? /* @__PURE__ */ new Uint8Array() : await readHead(client, `${MODULES}/${name}`, size, options);
			files.push(modFile(id, size, head));
		} catch (error) {
			if (isXyfError(error, "not_found")) continue;
			if (!isXyfError(error, "storage", "refused")) throw error;
			files.push({
				...modFile(id, size, /* @__PURE__ */ new Uint8Array()),
				problem: "The file can't be read."
			});
		}
	}
	const waiting = modSwitchesSupported(client) ? (await configGet(client, options)).mods : null;
	const stored = readSettings((await readStored(client, options)).from);
	const turned = new Set(stored.on);
	for (const [id, on] of stored.state !== "newer" && waiting || []) if (on) turned.add(id);
	else turned.delete(id);
	const settings = {
		...stored,
		on: turned
	};
	const audio = modStatus(await read(`${OPEN_XY_ROOT}/logs/status-audio.json`));
	const gui = modStatus(await read(`${OPEN_XY_ROOT}/logs/status-gui.json`));
	const skips = [audio, gui].some((status) => [...status?.rows.values() ?? []].some((row) => row.reason === 24)) ? record(await read(`${OPEN_XY_ROOT}/state.json`), "open-xy.state")?.["skipped"] : null;
	const skipped = new Map(Object.entries(isObject(skips) ? skips : {}).map(([id, skip]) => [id, isObject(skip) ? text$1(skip["crc32"]) : ""]));
	const starting = [];
	for (const path of STARTING) starting.push(await read(path));
	return {
		files,
		settings,
		waiting,
		audio,
		gui,
		skipped,
		held: modsHeld(starting, await read(CRASH))
	};
}
/** @internal The mods turned on at Open-XY's last start; null: it has not started yet, or left no readable status. */
function onAtLastStart({ audio, gui }) {
	const rows = (audio ?? gui)?.rows;
	return rows ? new Set([...rows].filter(([, row]) => row.reason !== 22).map(([id]) => id)) : null;
}
/** The loader's reasons for a damaged file. */
var DAMAGE = /* @__PURE__ */ new Set([
	2,
	3,
	4,
	12,
	13,
	14,
	15,
	16
]);
/** The start's own reasons, which the status files give as off: no mod was loaded, or none that has a number. */
var NOT_LOADED = /* @__PURE__ */ new Set([25, 26]);
/** Reasons that also depend on the other mods: no longer known once one of those was switched or replaced. */
var SHARED = /* @__PURE__ */ new Set([
	17,
	18,
	19,
	23,
	28,
	29
]);
/** Below 0, 0 or above 0 as interface a ("0.6") is older than, the same as or newer than b. */
function compareInterface(a, b) {
	const [major = 0, minor = 0] = a.split(".").map(Number);
	const [otherMajor = 0, otherMinor = 0] = b.split(".").map(Number);
	return major - otherMajor || minor - otherMinor;
}
function reasonText(row, file, offers, nameOf) {
	const { reason } = row;
	if (DAMAGE.has(reason)) return DAMAGED;
	switch (reason) {
		case 5:
		case 20:
		case 21:
		case 27: return "It needs a newer Open-XY.";
		case 6:
		case 7:
			if (!file.needs || !offers) return "It was made for another version of Open-XY.";
			return compareInterface(file.needs, offers) > 0 ? "It needs a newer Open-XY." : "It was made for an older Open-XY.";
		case 8: return "It was not made for the OP-XY.";
		case 9: return "It was made for another OS version.";
		case 10: return "Open-XY can't load this kind of mod.";
		case 17: return "There was no memory left for it.";
		case 18: return "Another mod had taken its number.";
		case 19: return "Too many mods were on.";
		case 23: return "It loaded on only one of the two processors.";
		case 24: return "It was skipped after a crash.";
		case 25: return "Open-XY started without mods.";
		case 26: return "Open-XY's mod numbers are damaged.";
		case 28: return "There was not enough memory beside the other mods.";
		case 29: return `It can't run together with ${nameOf(row.why.slice(row.why.indexOf(":") + 1)) || "another mod"}.`;
		case 30: return "It doesn't fit this Open-XY build.";
		default: return "It didn't load.";
	}
}
/**
* What to say of each mod that has a problem, by ID: its file's own, or, for one that is on, why it did not load at
* Open-XY's last start. A reason from before a change is left out: the file was replaced since (its CRC-32 differs), or,
* for a reason that depends on the other mods too, any mod was switched or replaced since.
*/
function modProblems(mods) {
	const byId = new Map(mods.files.map((file) => [file.id, file]));
	const nameOf = (id) => byId.get(id)?.name ?? id;
	/** Whether row is about the file that is there now. A row without a CRC-32 tells less: the loader found no file, or no
	* package in it, and now there is one. */
	const current = (id, row) => {
		const crc = row.crc32 !== NO_CRC ? row.crc32 : row.reason === 24 ? mods.skipped.get(id) : void 0;
		const file = byId.get(id);
		if (crc) return file?.crc32 === crc;
		return row.reason === 1 ? !file : !DAMAGE.has(row.reason) || !file || file.problem !== null;
	};
	const { on } = mods.settings;
	const before = onAtLastStart(mods);
	const unchanged = before?.size === on.size && [...on].every((id) => before.has(id)) && [mods.audio, mods.gui].every((status) => [...status?.rows ?? []].every(([id, row]) => row.reason === 22 || current(id, row)));
	const problems = /* @__PURE__ */ new Map();
	for (const file of mods.files) {
		if (file.problem) {
			problems.set(file.id, file.problem);
			continue;
		}
		if (!on.has(file.id)) continue;
		const reasons = [mods.audio, mods.gui].flatMap((status) => {
			const row = status?.rows.get(file.id);
			if (!row || !current(file.id, row)) return [];
			if (!["refused", "skipped"].includes(row.state) && !NOT_LOADED.has(row.reason)) return [];
			return SHARED.has(row.reason) && !unchanged ? [] : [{
				row,
				offers: status.offers
			}];
		});
		const told = reasons.find(({ row }) => row.reason !== 23) ?? reasons[0];
		if (told) problems.set(file.id, reasonText(told.row, file, told.offers, nameOf));
	}
	return problems;
}
// src/packs.ts
/** Where the packs that are on are. */
var CONTENT_DLC = "/yaffs2/content/dlc";
var PACKS_ROOT = `${XYF_ROOT}/packs`;
var PACK_RECORDS = `${XYF_ROOT}/pack-records`;
var INBOX_FACTS = `${XYF_ROOT}/inbox-packs.json`;
/** The pack names the device takes (native-json.ts packNames): printable ASCII without / \ : , ", 1 to 63 bytes, not
* ending in . or a space. */
function packNameRefusal(name) {
	if (/bootloader/i.test(name)) return "The OP-XY skips pack names containing bootloader.";
	if (!name || name.length > 63) return "A pack file name has 1 to 63 characters.";
	if (!/^[\x20-\x7e]+$/.test(name) || /[/\\:,"]/.test(name)) return "A pack file name holds plain letters and digits.";
	if (/[. ]$/.test(name)) return "A pack file name does not end in a dot or a space.";
	return null;
}
/**
* Why data's first bytes (at least TFW_HEAD of them) are not a sound pack, or null: teenage engineering's package
* header (babecafe, then beefcafe at 0x40; or beefcafe alone), and not an OS firmware (kind byte 0x44 = 1, which the
* OP-XY leaves for its firmware list). The import checks the rest, its signature included, at the next start.
*/
function packRefusal(head) {
	const outer = magic(head, 0, 186, 190) && magic(head, 64, 190, 239);
	if (!outer && !magic(head, 0, 190, 239)) return "it isn't a teenage engineering .tfw package.";
	if (outer && head[68] === 1) return "it's an OP-XY OS update, not a sound pack.";
	if (head.length < (outer ? 128 : 64) + 156 + 32) return "it is cut short.";
	return null;
}
/** The first 16 hex digits of the ciphertext SHA-256 a .tfw's header declares (inbox-packs.json's id), or null. */
function tfwIdentity(head) {
	const base = magic(head, 0, 186, 190) && magic(head, 64, 190, 239) ? 128 : magic(head, 0, 190, 239) ? 64 : 0;
	if (!base || head.length < base + 156 + 32) return null;
	return hex(head.subarray(base + 156, base + 156 + 8));
}
var list = (client, path, options) => orMissing(client.listDir(path, options), []);
async function readJson(client, path, options) {
	try {
		const value = JSON.parse(new TextDecoder().decode(await client.readFile(path, options)));
		return value !== null && typeof value === "object" && !Array.isArray(value) ? value : null;
	} catch (error) {
		if (isXyfError(error, "not_found") || error instanceof SyntaxError) return null;
		throw error;
	}
}
var text = (value) => typeof value === "string" ? value : "";
var count = (value) => typeof value === "number" && Number.isInteger(value) && value >= 0 ? value : null;
/** Unpacked bytes of a found pack (in content/dlc without our records): every folder below it is listed, up to several
* seconds for a large one. */
var foundPackBytes = (client, folder, options = {}) => treeBytes(client, `${CONTENT_DLC}/${folder}`, options);
/** The bytes under a folder, every file below it counted. */
async function treeBytes(client, path, options) {
	let total = 0;
	for (const entry of await list(client, path, options)) total += entry.kind === "folder" ? await treeBytes(client, `${path}/${entry.name}`, options) : entry.size;
	return total;
}
async function inboxFacts(client, options) {
	const packs = (await readJson(client, INBOX_FACTS, options))?.["packs"];
	if (!Array.isArray(packs)) return [];
	return packs.flatMap((p) => {
		if (p === null || typeof p !== "object") return [];
		const f = p;
		return [{
			id: text(f["id"]),
			size: count(f["size"]) ?? -1,
			folder: text(f["folder"]),
			name: text(f["name"]),
			bytes: count(f["bytes"]) ?? 0
		}];
	});
}
/** A folder pack: its records (ours) and its manifest's name. */
async function folderPack(client, root, folder, enabled, { foundBytes = true, ...options }) {
	const record = await readJson(client, `${PACK_RECORDS}/${folder}/xyf-pack.json`, options);
	const name = text((await readJson(client, `${root}/${folder}/manifest.json`, options))?.["name"]) || folder;
	if (!record) {
		if (!enabled) return null;
		return {
			id: folder,
			name,
			where: "found",
			source: "",
			bytes: foundBytes ? await treeBytes(client, `${root}/${folder}`, options) : null
		};
	}
	return {
		id: folder,
		name,
		where: enabled ? "enabled" : "retained",
		source: text(record["source"]),
		bytes: count(record["bytes"])
	};
}
/** Whether an inbox file is one the OP-XY's pack scan counts (usb_menu_pack_import.cpp pack_import_name). */
var inboxPackFile = (entry) => entry.kind === "file" && /\.tfw$/i.test(entry.name) && packNameRefusal(entry.name) === null;
/** Before 1.49 even an OS update counted against the sound pack limit. */
async function heldPacks(client, packs, inbox, options) {
	let count = packs.filter((p) => p.where !== "inbox").length;
	for (const file of inbox.filter(inboxPackFile)) if (!firmwareInboxSupported(client) || !firmwarePreview(await inboxHead(client, file, options))) count++;
	return count;
}
/**
* Every sound pack on the OP-XY, as its Content page lists them: content/dlc's and the retained ones by name, then the
* inbox's .tfw files not imported yet. A .tfw whose pack is on the device already (imported from it, or the same
* folder) is left out: the OP-XY removes it.
*/
async function listPacks(client, options = {}) {
	return (await readPacks(client, options)).packs;
}
/** listPacks, with how many packs the OP-XY counts (held). */
async function readPacks(client, readOptions = {}) {
	const { foundBytes: _foundBytes, ...options } = readOptions;
	const packs = [];
	for (const [root, enabled] of [[CONTENT_DLC, true], [PACKS_ROOT, false]]) for (const entry of await list(client, root, options)) {
		if (entry.kind !== "folder") continue;
		const pack = await folderPack(client, root, entry.name, enabled, readOptions);
		if (pack) packs.push(pack);
	}
	packs.sort((a, b) => a.name.localeCompare(b.name));
	const files = (await list(client, INBOX, options)).filter(inboxPackFile);
	const facts = files.length ? await inboxFacts(client, options) : [];
	const inbox = [];
	let held = packs.length;
	for (const file of files) {
		const head = await inboxHead(client, file, options);
		if (firmwareInboxSupported(client) && firmwarePreview(head)) continue;
		held++;
		if (packs.some((p) => p.source === file.name)) continue;
		if (packRefusal(head)) continue;
		const identity = tfwIdentity(head);
		const fact = facts.find((f) => f.id === identity && f.size === file.size);
		if (fact?.folder && packs.some((p) => p.id === fact.folder)) continue;
		inbox.push({
			id: file.name,
			name: fact?.name || fact?.folder || file.name.replace(/\.tfw$/i, ""),
			where: "inbox",
			source: file.name,
			bytes: fact?.bytes || file.size
		});
	}
	return {
		packs: [...packs, ...inbox.sort((a, b) => a.name.localeCompare(b.name))],
		held
	};
}
var named = (list, pack) => !!list && (list.includes(pack.id) || !!pack.source && list.includes(pack.source));
/** Whether a pack is on as saved (the next start's): found packs unless turned off; nothing saved yet, the packs in
* content/dlc; else those the saved list names (mods_io pack_wanted, pack_found_off). */
function packOn(pack, inputs) {
	if (pack.where === "found") return !named(inputs?.off, pack);
	if (!inputs || inputs.on === null) return pack.where === "enabled";
	return named(inputs.on, pack);
}
/** Whether a pack (or a firmware, by its library id) is marked for deletion. */
var packMarked = (pack, inputs) => named(inputs?.deleted, pack);
/**
* The saved pack inputs after one change to pack (packs: every pack listed now, so that the first saved list keeps
* what is on as it is). on and off name a pack by its id (a found one in the off list); delete marks it, keep takes
* the mark away (its on or off stays as saved). Pure: savePackChange sends it.
*/
function changedInputs(inputs, packs, pack, change) {
	const p = pack;
	const without = (list) => list.filter((n) => n !== p.id && (!p.source || n !== p.source));
	let on = inputs?.on ?? null;
	let off = inputs?.off ?? [];
	let deleted = inputs?.deleted ?? [];
	if (change === "on" || change === "off") {
		if (p.where === "found") off = change === "off" ? [...without(off), p.id] : without(off);
		else {
			on ??= packs.filter((q) => q.where !== "found" && packOn(q, inputs)).map((q) => q.id);
			on = change === "on" ? [...without(on), p.id] : without(on);
		}
	} else if (change === "delete") deleted = [...without(deleted), p.id];
	else deleted = without(deleted);
	return {
		on,
		deleted,
		...off.length ? { off } : {}
	};
}
/** Saves inputs as the packs to apply at the next start, the saved mods and Mod memory kept as they are; untilWritten
* false: resolved once the device took them (config.get reports them at once), not once it wrote them. */
async function savePackInputs(client, saved, packs, options = {}) {
	const { untilWritten = true, ...call } = options;
	const request = {
		unverified: saved.unverified,
		packs
	};
	if (untilWritten) await configSet(client, request, call);
	else await configSend(client, request, call);
}
/** One change to a pack (or a firmware's delete mark, pack: its library id), read and saved at once; the next start
* applies it. Resolves with the pack inputs saved (untilWritten false: once the device took them, not wrote them). */
function savePackChange(client, pack, change, packs, options = {}) {
	return savePackChanges(client, [{
		pack,
		change
	}], packs, options);
}
/** Several changes, in order, on the saved inputs as read now, saved in one config.set (as savePackChange). */
async function savePackChanges(client, changes, packs, options = {}) {
	const { untilWritten: _wait, ...call } = options;
	const saved = await configGet(client, call);
	const inputs = changes.reduce((now, { pack, change }) => changedInputs(now, packs, pack, change), saved.packs);
	await savePackInputs(client, saved, inputs, options);
	return inputs;
}
/** Why a pack can't be added once the OP-XY holds MAX_PACKS (the site's Content page says it too). */
var packsFullText = `24 sound packs are on your OP-XY: the most it holds. To add another, delete one: it goes the next time your OP-XY starts.`;
/**
* Sends a .tfw sound pack to the inbox (its file name, as given: a pack name), refused before anything is sent when
* data is not one, the name is taken there, a pack on the OP-XY was imported from a file of that name or the OP-XY
* holds MAX_PACKS already (packs: listPacks's, counted with the inbox as it is now); then saves it turned on, so the
* next start imports it and turns it on.
* sender: the file goes that way (MTP), checked by hash; serial when it fails. untilWritten false: resolved once the
* device took the saved inputs, not once it wrote them (its quiet moment, about 2 s later), as savePackChange.
*/
async function sendPack(client, data, fileName, packs, options = {}) {
	const { sender, untilWritten = true, ...transfer } = options;
	const why = packNameRefusal(fileName) ?? packRefusal(data.subarray(0, 316));
	if (why) throw new Error(`${fileName}: ${why}`);
	if (!/\.tfw$/i.test(fileName)) throw new Error(`${fileName}: a sound pack is a .tfw file.`);
	const inbox = await list(client, INBOX, transfer);
	if (inbox.some((e) => e.name.toLowerCase() === fileName.toLowerCase())) throw new Error(`${fileName} is on your OP-XY already: it is imported at the next start.`);
	const { onProgress: _progress, onCheck: _check, ...call } = transfer;
	const saved = await configGet(client, call);
	const imported = packs.find((p) => p.where !== "inbox" && p.source === fileName && !packMarked(p, saved.packs));
	if (imported) throw new Error(`${fileName} is on your OP-XY already, as ${imported.name}.`);
	if (await heldPacks(client, packs, inbox, call) >= 24) throw new Error(packsFullText);
	const path = `${INBOX}/${fileName}`;
	if (!sender || !await sendAside(client, sender, path, data, transfer)) await client.writeFile(path, data, transfer);
	const added = {
		id: fileName,
		name: fileName,
		where: "inbox",
		source: fileName,
		bytes: data.length
	};
	let inputs = saved.packs;
	for (const pack of packs) if (pack.source === fileName && packMarked(pack, inputs)) inputs = changedInputs(inputs, packs, pack, "keep");
	await savePackInputs(client, saved, changedInputs(inputs, [...packs, added], added, "on"), {
		...call,
		untilWritten
	});
}
/** The pause between sentPack's reads, and how many it makes (about 20 s). */
var SENT_PAUSE_MS = 500;
var SENT_READS = 40;
/**
* What the OP-XY's own check made of a .tfw sendPack just sent (data, fileName; packs: listPacks's from before). The
* menu reads the pack's folder from it (each unread .tfw in the inbox in turn, a second or so each) and keeps it in
* inbox-packs.json (usb_menu_pack_list.cpp content_peeked); a copy of a pack on the OP-XY already (the same folder) it
* then removes from the inbox (usb_menu_pack_list_save.cpp content_drop). Read until either shows: the copy gone, or
* its folder known. For a background check, keep just the first TFW_HEAD bytes and the full file size.
*/
async function sentPack(client, data, fileName, packs, options = {}) {
	const { head, size } = "head" in data ? data : {
		head: data.subarray(0, 316),
		size: data.length
	};
	const identity = tfwIdentity(head);
	const installed = (folder) => packs.find((p) => p.where !== "inbox" && p.id === folder);
	for (let read = 0; read < SENT_READS; read++) {
		if (read) await client.pause(SENT_PAUSE_MS, options.signal);
		const inbox = await list(client, INBOX, options);
		const facts = await inboxFacts(client, options);
		const fact = facts.find((f) => f.id === identity && f.size === size);
		if (!inbox.some((e) => e.name === fileName)) {
			const folder = fact?.folder ?? "";
			return {
				outcome: "already",
				name: installed(folder)?.name ?? (fact?.name || folder)
			};
		}
		if (!fact) continue;
		if (!fact.folder) return { outcome: "new" };
		const pack = installed(fact.folder);
		if (pack) return {
			outcome: "already",
			name: pack.name
		};
		if (!inbox.some((e) => e.name !== fileName && facts.some((f) => f !== fact && f.folder === fact.folder && f.size === e.size))) return { outcome: "new" };
	}
	return { outcome: "unknown" };
}
// src/firmware.ts
/** The kind of a bare custom firmware entry added here. */
var CUSTOM_KIND = "custom";
/** The kind and content marker of an Open-XY builder ZIP added here. */
var OPEN_XY_KIND = "open-xy";
var OPEN_XY_CONTENT = "open-xy";
/** The original stock OS 1.2.1 library id. */
var STOCK_ID = "opxy-121";
/** SHA-256 of OS 1.2.1's content.sha256 with every factory file as shipped (the device's official_list_sha256). */
var STOCK_LIST_SHA256 = "93cca07027e1f619fb00ed96475fd62b5ec0903663e4ae2c1b8c4a7e6cb548ff";
/** The largest os.ldr a tool adds to the OP-XY's library (protocol constant `max_firmware`). */
var MAX_IMAGE = MAX_FIRMWARE;
/** Library entries (protocol constant `max_library`): a new one is refused at this many. */
var LIBRARY_MAX = 16;
/** Where an image must start (dev_entry.ENTRY_POINT). */
var ENTRY_POINT = 295698432;
/** target/boot/cold.cpp's cold policy in the product build, as dev_entry.ALLOWED and dev_entry.PROTECTED hold it. */
var ALLOWED = [
	[134217728, 134479872],
	[293601280, 297795584],
	[2147483648, 2415919104]
];
var PROTECTED = [
	[134471872, 134472002],
	[293613568, 293617664],
	[2281951232, 2281951274],
	[2292401830, 2292402204],
	[2292402924, 2292403564],
	[2315255808, 2323644416],
	[2326790144, 2327363584],
	[2332033024, 2340421632]
];
/** The names `xyf dev --persist` gives its slots (dev_entry.slot_name): never a new firmware's. */
var RESERVED = [
	"development a",
	"development b",
	"development c"
];
/** The one-shot `xyf dev` entry: tried once, never added. */
var DEV_ENTRY = "xyf-dev";
/**
* Why data is not an OP-XY firmware image, or null: what the OP-XY checks of a library image when it boots one
* (dev_entry.check_image): an LDR stream of 32 to MAX_IMAGE bytes, every write inside the cold policy's allowed RAM and
* outside its protected ranges, the entry ENTRY_POINT on a stored instruction. Nothing else is checked: what the
* firmware does is the owner's choice.
*/
function firmwareRefusal(data) {
	if (data.length < 32 || data.length > MAX_IMAGE) return `it is ${data.length.toLocaleString("en-US")} bytes: XY Forever starts one of 32 to ${MAX_IMAGE.toLocaleString("en-US")} bytes.`;
	let records;
	try {
		records = parseLdr(data);
	} catch (error) {
		return `it is not an OS image (${error.message}).`;
	}
	const entry = records.at(-1).target;
	if (entry !== 295698432) return `it starts at 0x${entry.toString(16)}: XY Forever starts images that start at 0x${ENTRY_POINT.toString(16)}.`;
	try {
		validateMemory(records, ALLOWED, PROTECTED);
	} catch (error) {
		return `it writes where XY Forever never loads an image (${error.message}).`;
	}
	return null;
}
/** Why name cannot be a firmware's name, or null: as manifest.json holds it, 1 to 47 printable ASCII characters, no =,
* and not a name `xyf dev --persist` gives its slots. */
function nameRefusal(name) {
	if (!name.trim()) return "Give the firmware a name.";
	if (name.length > 47) return "A name has at most 47 characters.";
	if (!/^[\x20-\x7e]+$/.test(name) || name.includes("=")) return "A name holds plain letters, digits and signs (no =).";
	if (name !== name.trim()) return "A name does not start or end with a space.";
	if (RESERVED.includes(name.toLowerCase())) return `${name} is kept for xyf dev --persist: choose another name.`;
	return null;
}
/** An entry added here or by `xyf dev --persist` (kind custom or open-xy, never the one-shot xyf-dev): one the website
* can replace. */
var replaceable = (entry) => (entry.kind === CUSTOM_KIND || entry.kind === "open-xy") && entry.id !== DEV_ENTRY;
/**
* The Open-XY on the OP-XY that loads mods from files, which addOpenXyFirmware updates in place, or undefined: the
* startup firmware when there are several, else the first. One whose record doesn't say (set up with XY Forever) counts
* when none says so and a loader has left its status. Not a slot of `xyf dev`.
*/
async function findOpenXy(client, options = {}) {
	return loaderEntry(client, await libraryBases(client, options), options);
}
async function loaderEntry(client, bases, options) {
	const all = bases.filter((e) => e.kind === OPEN_XY_KIND && replaceable(e) && !e.source && e.loader !== "no");
	let found = all.filter((e) => e.loader === "yes");
	if (!found.length && all.length) {
		if ((await orMissing(client.listDir(`/yaffs2/open-xy/logs`, options), [])).some(({ name }) => /^status-(audio|gui)\.json$/.test(name))) found = all;
	}
	if (found.length < 2) return found[0];
	const { base } = await configGet(client, options);
	return found.find(({ id }) => id === base) ?? found[0];
}
/** Whether replacing entry with a build that loads mods leaves the library with one such Open-XY, own being the one it has
* now: own itself, another of several, or a slot of `xyf dev`. */
var takesLoader = (entry, own) => !own || entry.id === own.id || entry.loader === "yes" || entry.source !== "";
var order = (a, b) => a < b ? -1 : a > b ? 1 : 0;
/** files.sha256 listing every file in files in strict bytewise path order, checked against the device's list rules. */
async function fileList(files) {
	let list = "";
	for (const path of [...files.keys()].sort(order)) list += `${hex(await sha256(files.get(path)))}  ${path}\n`;
	const bytes = new TextEncoder().encode(list);
	parseFileList(bytes);
	return bytes;
}
/** An entry's files: os.ldr, content/..., manifest.json (a custom one's version from its hash) and files.sha256. */
async function entryFiles(osLdr, entry, content = /* @__PURE__ */ new Map()) {
	const digest = hex(await sha256(osLdr));
	const manifest = nativePackageDocument({
		type: "firmware",
		name: entry.name,
		version: entry.kind === CUSTOM_KIND ? digest.slice(0, 12) : entry.version,
		kind: entry.kind,
		bytes: String(osLdr.length),
		crc32: (crc32(osLdr) >>> 0).toString(16).padStart(8, "0"),
		sha256: digest,
		content: entry.content,
		source: entry.source || void 0,
		machines: entry.machines,
		loader: entry.loader,
		interface: entry.interface
	});
	parseManifest(manifest, "manifest.json");
	const files = /* @__PURE__ */ new Map([["manifest.json", manifest], ["os.ldr", osLdr]]);
	for (const [rel, data] of content) files.set(`content/${rel}`, data);
	files.set("files.sha256", await fileList(files));
	return files;
}
/** The entry's files: os.ldr, its manifest.json (kind custom; source kept on a replace) and files.sha256 listing both:
* what dev_entry.entry_files writes for the same image and name. */
var firmwareFiles = (data, name, source = "") => entryFiles(data, {
	name,
	kind: CUSTOM_KIND,
	source
});
/**
* The entry's files for an Open-XY builder ZIP: os.ldr, content/..., manifest.json (kind open-xy, content open-xy;
* source kept on a replace; version and interface when the build says them; loader: whether it loads mods from files;
* machines from layout.json when present) and files.sha256 listing every file. Byte for byte
* what clients/python/src/xy_forever/open_xy_zip.py writes for the same bundle and name.
*/
async function openXyFirmwareFiles(bundle, name, source = "") {
	const machines = bundle.machines.length ? String(bundle.machines.length) : void 0;
	const entry = {
		name,
		kind: OPEN_XY_KIND,
		content: OPEN_XY_CONTENT,
		source,
		version: bundle.version || void 0,
		machines,
		loader: bundle.loader ? "yes" : "no",
		interface: bundle.interface || void 0
	};
	return entryFiles(bundle.osLdr, entry, bundle.content);
}
/** Every library folder's id and its manifest's name, '' without one: assembled mod sets included. */
async function libraryNames(client, options) {
	const names = /* @__PURE__ */ new Map();
	for (const { name: id, kind } of await libraryFolder(client, options) ?? []) {
		if (kind !== "folder") continue;
		const name = await client.readFile(`${LIBRARY_ROOT}/${id}/manifest.json`, options).then((record) => infoValues(record)["name"] ?? "").catch((error) => {
			if (isXyfError(error, "not_found") || !isXyfError(error)) return "";
			throw error;
		});
		names.set(id, name);
	}
	return names;
}
/**
* The library's entry folders, once name is checked: refused when it is not a firmware's name, or another entry (but
* the one with id self) has it, case aside: every entry's manifest name, assembled mod sets included, as xyf dev
* --persist checks its slot's (dev_persist.spare).
*/
async function freeName(client, name, self, options) {
	const instead = self ? "choose another name" : "replace it, or choose another name";
	const refused = nameRefusal(name);
	if (refused) throw new Error(refused);
	const library = await libraryNames(client, options);
	for (const [id, taken] of library) if (id !== self && taken.toLowerCase() === name.toLowerCase()) throw new Error(`Your OP-XY has a firmware named ${taken} already: ${instead}.`);
	const names = [...library.keys()];
	for (const pending of await pendingFirmware(client, options)) {
		if (pending.name.toLowerCase() === name.toLowerCase()) throw new Error(`${pending.name} is queued already.`);
		if (!names.includes(pending.id)) names.push(pending.id);
	}
	return names;
}
/** manifest.json with its name changed, every other field as it was (in its order); checked as the device reads it. */
function renamedManifest(manifest, name) {
	const record = JSON.parse(new TextDecoder().decode(manifest));
	record["name"] = name;
	const data = new TextEncoder().encode(`${JSON.stringify(record)}\n`);
	nativePackageText(data);
	parseManifest(data, "manifest.json");
	return data;
}
/** files.sha256 with path's line given digest (64 lowercase hex), every other line as it was: sorted by path, each
* `<hex>  <path>` and LF. A list without path is refused. */
function relisted(list, path, digest) {
	const lines = listPaths(list);
	if (!lines.some(([, p]) => p === path)) throw new Error(`files.sha256 does not list ${path}`);
	return new TextEncoder().encode(lines.map(([sha, p]) => `${p === path ? digest : sha}  ${p}\n`).join(""));
}
/**
* Renames a firmware added here or by `xyf dev --persist` (replaceable): its manifest.json's name, and files.sha256's
* line for it, published together by one package transaction (the entry's other files copied on the device, then one
* rename into place). Refused, before anything is written, for a name a firmware cannot have or another one has, or an
* entry that is not one added before.
*/
async function renameFirmware(client, id, name, options = {}) {
	const entry = (await libraryBases(client, options)).find((e) => e.id === id);
	if (!entry || !replaceable(entry)) throw new Error("Only a firmware added before can be renamed.");
	if (entry.name === name) return;
	await freeName(client, name, id, options);
	const root = `${LIBRARY_ROOT}/${id}`;
	const manifest = renamedManifest(await client.readFile(`${root}/manifest.json`, options), name);
	const list = relisted(await client.readFile(`${root}/files.sha256`, options), "manifest.json", hex(await sha256(manifest)));
	const staged = `${TMP_ROOT}/rename-${hex(crypto.getRandomValues(/* @__PURE__ */ new Uint8Array(8)))}`;
	try {
		await client.makeDir(staged, options);
		for (const file of await client.listDir(root, options)) if (file.name !== "manifest.json" && file.name !== "files.sha256") await client.copyTree(`${root}/${file.name}`, `${staged}/${file.name}`, options);
		await packageTransaction(client, options, async (session) => {
			for (const [path, data] of [["files.sha256", list], ["manifest.json", manifest]]) await session.write(`${staged}/${path}`, data);
			await session.swap(staged, root);
		});
	} catch (error) {
		await withFileSession(client, options, (session) => session.erase(staged)).catch(() => {});
		throw error;
	}
}
/** Refuses before upload when a bundle's content/ file would replace an official stock file (other than op1_factory.json). */
async function checkOfficialContent(client, content, options) {
	const list = await orMissing(client.readFile(`${LIBRARY_ROOT}/${STOCK_ID}/content.sha256`, options), null);
	if (!list) return;
	const official = new Set(listPaths(list).map(([, path]) => path));
	for (const rel of content.keys()) if (rel !== "op1_factory.json" && official.has(rel)) throw new Error(`Cannot add Open-XY build: content/${rel} would replace an official OS file.`);
}
/**
* When replacing an entry whose content is currently installed on the OP-XY, overwriting firmware/<id>/ alone would
* leave stale files in /yaffs2/content/ (content-state.json still names <id>). Plan to switch back to official content
* first, publish the replacement, then switch back to <id>. A switch that was cut (an earlier replace of it, perhaps) is
* repaired the same way.
*/
async function activeSwitchPlan(client, id, bases, options) {
	const record = await orMissing(client.readFile(CONTENT_STATE, options), null);
	const head = record && contentStateHead(record);
	if (record && !head) throw new Error("Content needs repair on your OP-XY: repair it before replacing a firmware.");
	const cut = head ? head["state"] === "switching" : await orMissing(client.readFile(CONTENT_STATE_OLD, options), null) !== null;
	const installed = head?.["state"] === "installed" && head["entry"] === id;
	let restoreBefore = null;
	if (installed || cut) {
		const official = bases.find((e) => !e.pending && e.id === "opxy-121") ?? bases.find((e) => !e.pending && e.kind === "official");
		if (!official) throw new Error("Switch to another firmware before replacing this one.");
		restoreBefore = official.id;
	}
	return {
		restoreBefore,
		installed
	};
}
/** Uploads and atomically publishes a firmware entry's files (os.ldr via sender when available, else serial). */
async function publishEntry(client, id, files, osLdr, { sender, onProgress, onStage, reportAllBytes, ...call }) {
	const totalBytes = reportAllBytes ? [...files.values()].reduce((sum, bytes) => sum + bytes.length, 0) : osLdr.length;
	const sentByFile = /* @__PURE__ */ new Map();
	const report = (path, done) => {
		if (!reportAllBytes && path !== "os.ldr") return;
		sentByFile.set(path, done);
		const sum = reportAllBytes ? [...sentByFile.values()].reduce((a, b) => a + b, 0) : done;
		onProgress?.(sum, totalBytes);
		onStage?.({
			kind: "upload",
			done: sum,
			total: totalBytes
		});
	};
	const aside = sender && asideFolder();
	const moved = aside && await sendAside(client, sender, `${aside}/os.ldr`, osLdr, {
		...call,
		onProgress: (done) => report("os.ldr", done)
	}) ? /* @__PURE__ */ new Map([["os.ldr", `${aside}/os.ldr`]]) : void 0;
	if (moved) report("os.ldr", osLdr.length);
	else sentByFile.delete("os.ldr");
	await packageTransaction(client, call, async (session) => {
		if (session.recovered) throw new Error("Your OP-XY just finished an earlier update that was cut short. Try again.");
		await session.publish(`${LIBRARY_ROOT}/${id}`, files, moved, (path, done) => report(path, done));
		if (aside) await client.removeDir(aside, call).catch(() => {});
	});
}
/** addFirmware and addOpenXyFirmware: every refusal comes before the first write. */
async function addEntry(client, osLdr, target, { sender, onProgress, onStage, ...call }, { files: filesOf, check, first, reportAllBytes, openXy = false, loader = false }) {
	const why = firmwareRefusal(osLdr);
	if (why) throw new Error(`Not an OP-XY firmware: ${why}`);
	let id, name, source = "";
	let plan = {
		restoreBefore: null,
		installed: false
	};
	const bases = loader || "replace" in target ? await libraryBases(client, call) : [];
	let entry = "replace" in target ? bases.find((e) => e.id === target.replace) : void 0;
	if ("replace" in target && (!entry || !replaceable(entry))) throw new Error("Only a firmware added before can be replaced.");
	if (loader) {
		const own = await loaderEntry(client, bases, call);
		if (entry && !takesLoader(entry, own)) throw new Error(`Your OP-XY has an Open-XY that loads mods already, ${own.name}: replace that one.`);
		entry ??= own;
	}
	if ("replace" in target || entry) {
		({id, name, source} = entry);
		if (openXy) {
			const others = await libraryNames(client, call);
			others.delete(id);
			name = updatedOpenXyName(name, others.values());
		}
		await check?.(call);
		plan = await activeSwitchPlan(client, id, bases, call);
	} else {
		name = target.name;
		const folders = await freeName(client, name, "", call);
		if (folders.length >= LIBRARY_MAX) throw new Error(`Your OP-XY has ${LIBRARY_MAX} firmwares, as many as it holds: delete one on its Firmware page, or replace one.`);
		await check?.(call);
		id = userId(name, folders);
	}
	const files = await filesOf(name, source);
	const saved = entry && await configGet(client, call);
	const startup = saved?.base || (plan.installed ? id : "");
	await first?.(call);
	if (saved && packMarked({
		id,
		source: ""
	}, saved.packs)) await savePackChange(client, {
		id,
		source: "",
		where: "retained"
	}, "keep", [], call);
	const switchTo = (kind, entry) => {
		onStage?.({
			kind,
			fraction: null
		});
		return makeDefault(client, entry, { onProgress: (s) => onStage?.({
			kind,
			fraction: s.total ? s.done / s.total : null
		}) });
	};
	if (plan.restoreBefore) {
		await switchTo("restore-official", plan.restoreBefore);
		if (startup && startup !== plan.restoreBefore) await setStartup(client, startup, call).catch((error) => {
			if (!isXyfError(error, "state", "not_found")) throw error;
		});
	}
	if (saved && (await configWritten(client, call))?.write !== "saved") throw new Error("Your OP-XY couldn't save its startup firmware, so nothing was replaced. Restart it, then try again.");
	await publishEntry(client, id, files, osLdr, {
		sender,
		onProgress,
		onStage,
		reportAllBytes,
		...call
	});
	const switched = !!plan.restoreBefore && startup === id && (await switchTo("install-content", id)).switched;
	return {
		id,
		name,
		replaced: !!entry,
		switched
	};
}
/**
* Adds data (an os.ldr) to the library: under a new name, or replacing an entry added before (`replace`: its id; its
* name and source kept). Refused, before anything is written, for an image that is not one, a name already in the
* library (case aside: every entry's manifest name, as dev_persist.spare checks) or kept for xyf, a full library, or a
* replace of an entry that is not replaceable. When replacing an entry whose own content is currently installed,
* restores official content first and re-selects the entry afterward so no stale files stay in /yaffs2/content/. The
* startup firmware stays the one chosen.
* onProgress: the os.ldr's bytes sent. sender: the os.ldr goes that way (MTP), checked by hash, then moved into the
* package; serial when it fails.
*/
async function addFirmware(client, data, target, options = {}) {
	const { id, name, replaced } = await addEntry(client, data, target, options, {
		files: (name, source) => firmwareFiles(data, name, source),
		reportAllBytes: false
	});
	return {
		id,
		name,
		replaced
	};
}
/**
* Adds a checked Open-XY builder ZIP (parseOpenXyZip) to the library with its own content/: under a new name, or
* replacing an entry added before (`replace`: its id; its source kept, and its name, but for updatedOpenXyName). A loader
* build always updates the loader build that is there (findOpenXy), newer or older, and `name` is only for the first one;
* `replaced` says which it was. The startup firmware stays the one chosen. When replacing an entry whose content is
* currently installed, restores official content first, publishes the new package, and, when it is the startup firmware,
* switches back to it so its new content is immediately in place; any other entry gets its content when it next starts.
*
* A loader build's mod packages go to /yaffs2/open-xy/ before the entry. Once it is in place, what would keep its mods off
* goes (crash records, mods skipped after a crash, settings only a newer Open-XY reads), and its mods are turned on last.
* A mod that is on the OP-XY and off there gets its new file and stays off, unless `turnOn` names it.
* After a cut anywhere the OP-XY starts, and the same call again finishes it.
*/
async function addOpenXyFirmware(client, bundle, target, { turnOn = [], ...options } = {}) {
	let plan = {
		on: /* @__PURE__ */ new Set(),
		first: /* @__PURE__ */ new Map(),
		last: /* @__PURE__ */ new Map()
	};
	const send = async (mods, call) => {
		if (mods.size) await sendMods(client, mods, {
			...call,
			onProgress: (done, total) => options.onStage?.({
				kind: "mods",
				done,
				total
			})
		});
	};
	const added = await addEntry(client, bundle.osLdr, target, options, {
		files: (name, source) => openXyFirmwareFiles(bundle, name, source),
		check: async (call) => {
			await checkOfficialContent(client, bundle.content, call);
			if (!bundle.loader) return;
			plan = await planMods(client, bundle.mods, turnOn, call);
			await checkMods(client, plan.on, call);
		},
		first: (call) => send(plan.first, call),
		reportAllBytes: true,
		openXy: true,
		loader: bundle.loader
	});
	if (!bundle.loader) return added;
	const { signal, timeoutMs } = options;
	const call = {
		signal,
		timeoutMs
	};
	await keepNumbers(client, bundle.numbers, call, true);
	await forgetStarts(client, call);
	const kept = await startSettings(client, plan.on, call);
	await enableMods(client, plan.on, call);
	await send(plan.last, call);
	return {
		...added,
		mods: "on",
		...kept && { settingsKept: SETTINGS_NEWER }
	};
}
/** Whether the library's OP-XY 1.2.1 still holds the original OS and content list, hashed on the OP-XY. */
async function stockIntact(client, options) {
	for (const [file, size, expected] of [[
		"os.ldr",
		MAX_IMAGE,
		STOCK_SHA256
	], [
		"content.sha256",
		1 << 20,
		STOCK_LIST_SHA256
	]]) {
		const stored = await orMissing(client.fileSha256(`${LIBRARY_ROOT}/${STOCK_ID}/${file}`, size, options), null);
		if (!stored || hex(stored) !== expected) return false;
	}
	return true;
}
/** job.status's code of an import whose file is wrong (target/boot/mods_save.ipp unusable). */
var UNUSABLE = /* @__PURE__ */ new Set([
	"image",
	"crc",
	"sha",
	"refused",
	"bad_request"
]);
/** Unpacks a queued firmware at the menu, as the next start would (protocol 1.54). Not ready: it
* stays queued, and reason is the OP-XY's when it tried and stopped; queued is false when the file can never be
* imported. The OP-XY sets it aside then (NAME.tfw.failed), but not the startup firmware's own: remove names the file to
* delete before another is added. The first one saves the factory files before it (about 20 s).
* onProgress: 0-1 of the whole, null while unknown. */
async function importQueuedFirmware(client, id, options = {}) {
	const { onProgress, ...call } = options;
	const { proto } = client.info;
	if (!proto.startsWith("1.") || Number(proto.slice(2)) < 54) return {
		ready: false,
		queued: true,
		reason: ""
	};
	onProgress?.(null);
	const fields = {
		version: 1,
		mode: 4,
		id
	};
	const body = encodeMenuConvergeRequest({
		...fields,
		sha256: /* @__PURE__ */ new Uint8Array(32)
	}).subarray(0, -32);
	const request = {
		...fields,
		sha256: await sha256(body)
	};
	try {
		await whenFree(client, () => client.call("menu.converge", request, call), call);
	} catch (error) {
		if (isXyfError(error) && error.status !== null) return {
			ready: false,
			queued: true,
			reason: ""
		};
		throw error;
	}
	for (;;) {
		await client.pause(250, call.signal);
		try {
			const { state, reason, job } = await sequenceReport(client, call);
			if (state === "idle") return {
				ready: true,
				queued: false,
				reason: ""
			};
			if (state !== "running") {
				const why = reason || "It did not finish.";
				const failed = job ? await jobStatus(client, job, call).catch(() => null) : null;
				if (!failed || !UNUSABLE.has(statusName(failed.code))) return {
					ready: false,
					queued: true,
					reason: why
				};
				const file = (await retryBusy(client, () => pendingFirmware(client, call), call)).find((e) => e.id === id)?.source;
				return {
					ready: false,
					queued: false,
					reason: why,
					...file === void 0 ? {} : { remove: file }
				};
			}
			const { done, total, planStep, planSteps } = await jobStatus(client, 0, call);
			onProgress?.(total && planStep ? (planStep - 1 + done / total) / planSteps : null);
		} catch (error) {
			if (!isXyfError(error, "busy") && !isXyfError(error, "not_found")) throw error;
		}
	}
}
/** Sends an OP-XY firmware .tfw, leaving the startup pick alone; importQueuedFirmware then unpacks it, or the next
* start does. An installed or queued version is returned without writing, except that the original 1.2.1 .tfw is sent again when the OP-XY's 1.2.1 is
* damaged or changed: the next start replaces it. For an installed one with missing or damaged stored files, what brings
* them back is sent (`repair`): the next start does it. Call setStartup with the returned id to pick it for that start. */
async function addFirmwareTfw(client, data, options = {}) {
	const entry = firmwareTfw(data);
	if (!entry) throw new Error("Choose an OP-XY firmware .tfw file. Add sound packs on the Content page.");
	if (!firmwareInboxSupported(client)) throw new Error("Update XY Forever to add firmware .tfw files.");
	const { sender, ...transfer } = options;
	const { onProgress: _progress, onCheck: _check, ...call } = transfer;
	const bases = await libraryBases(client, call);
	const existing = bases.find((e) => e.id === entry.id);
	const replaces = existing?.id === "opxy-121" && !existing.pending && client.info.hello.answers(TYPE["boot.recovery"]) && hex(await sha256(data)) === "23ef2b1ddd4e6aa1d7926d79f4c0b6df2583575959109d6f1293b5f92f787fbb" && (existing.kind !== "official" || !await stockIntact(client, call));
	let mended = null;
	if (existing && existing.kind === "official" && !existing.pending && !replaces) {
		transfer.onCheck?.();
		mended = await repairTfw(client, data, call);
		if (mended && existing.id === "opxy-121") mended = data;
	}
	const repair = replaces || !!mended;
	if (existing && !repair) {
		if (existing.kind !== "official") throw new Error(`${entry.id} is in use. Remove it before adding ${entry.name}.`);
		if (!existing.pending) return {
			...entry,
			outcome: "installed"
		};
		transfer.onCheck?.();
		const path = `${INBOX}/${existing.source}`;
		const parts = await storedParts(client, path, (await inboxFiles(client, call)).find((f) => f.name === existing.source)?.size ?? 0, data, call);
		const [stored, expected] = await Promise.all([client.fileSha256(path, parts?.length ?? data.length, call), sha256(parts ?? data)]);
		if (hex(stored) !== hex(expected)) throw new Error(`A different file is queued for ${entry.name}. To replace it, remove ${existing.source} from system/xy-forever/inbox in Files, then add this file again.`);
		if (parts) {
			const now = await reducedTfw(client, data, call) ?? data;
			if (hex(await sha256(now)) !== hex(expected)) await sendFirmwareFile(client, path, now, transfer, sender);
		}
		return {
			...entry,
			outcome: "pending"
		};
	}
	if (!repair && bases.length >= LIBRARY_MAX) throw new Error("The firmware library is full. Delete a firmware first.");
	const file = `${entry.id}.tfw`;
	const queued = (await inboxFiles(client, call)).find((f) => f.name.toLowerCase() === file);
	const path = `${INBOX}/${file}`;
	const sent = mended ?? (repair ? data : await reducedTfw(client, data, call) ?? data);
	if (repair && queued && hex(await client.fileSha256(`${INBOX}/${queued.name}`, data.length, call)) === hex(await sha256(sent))) return {
		...entry,
		outcome: "pending"
	};
	if (queued) throw new Error(`${file} is in use. Move it out of system/xy-forever/inbox in Files before adding ${entry.name}.`);
	await sendFirmwareFile(client, path, sent, transfer, sender);
	return {
		...entry,
		outcome: mended ? "repair" : "queued"
	};
}
/** Publish a verified upload in a package session, so catalog refresh only sees the complete file. */
async function sendFirmwareFile(client, path, data, transfer, sender) {
	const { onProgress: _progress, onCheck: _check, ...call } = transfer;
	const folder = asideFolder();
	const aside = `${folder}/upload.tfw`;
	const moved = sender && await sendAside(client, sender, aside, data, transfer);
	await withFileSession(client, call, async (session) => {
		if (moved) {
			await session.mkdir(path.slice(0, path.lastIndexOf("/")));
			await client.renamePath(aside, path, call);
		} else await client.writeFile(path, data, transfer);
		if (sender) await client.removeDir(folder, call).catch(() => {});
	});
}
// src/recovery.ts
var RECOVERY = `${XYF_ROOT}/recovery`;
var UPLOAD = "recovery-121.tfw";
var recoverySupported = (client) => client.info.hello.answers(TYPE["boot.recovery"]);
/** Read a completed check, running one if needed. refresh forces a new check and preserves verified
* files on the device. Neither a missing OS nor missing factory files are an error. */
async function checkRecovery(client, options = {}) {
	const request = (mode) => whenFree(client, () => client.call("boot.recovery", { mode }));
	let result = options.refresh ? await request(1) : await request(0);
	if (!options.refresh && !result.checked && !result.job) result = await request(1);
	if (result.job) {
		try {
			await follow(client, result.job, options);
		} catch (error) {
			if (!(error instanceof JobError)) throw error;
			throw new Error(error.status.detail || "The OP-XY could not check its recovery files.", { cause: error });
		}
		result = await request(0);
	}
	if (!result.checked) throw new Error("Recovery check unfinished. Check again on the Device page.");
	return {
		os: result.os === 1,
		content: result.content === 1,
		total: result.total
	};
}
/** Accept only the exact original OS or complete archive. The archive is imported at the next
* start, even when 1.2.1 is already in the library; one queued already is not sent again. Neither changes startup or
* the previous OS. */
async function supplyRecovery(client, data, options = {}) {
	if (!recoverySupported(client)) throw new Error("Update XY Forever to add recovery files.");
	const hash = hex(await sha256(data));
	if (hash !== "23ef2b1ddd4e6aa1d7926d79f4c0b6df2583575959109d6f1293b5f92f787fbb" && options.archiveOnly) throw new Error("Choose the original OP-XY 1.2.1 .tfw file. Nothing was sent.");
	if (hash !== "23ef2b1ddd4e6aa1d7926d79f4c0b6df2583575959109d6f1293b5f92f787fbb" && hash !== STOCK_SHA256) throw new Error("Choose the original OP-XY 1.2.1 .tfw or a verified OS 1.2.1 .ldr backup. Nothing was sent.");
	const { sender, archiveOnly: _archiveOnly, ...transfer } = options;
	if (hash === "23ef2b1ddd4e6aa1d7926d79f4c0b6df2583575959109d6f1293b5f92f787fbb") {
		const { onProgress: _progress, onCheck, ...call } = transfer;
		const queued = (await inboxFiles(client, call)).find((f) => f.name.toLowerCase() === UPLOAD);
		if (queued) {
			onCheck?.();
			if (queued.kind !== "file" || queued.size !== data.length || hex(await client.fileSha256(`${INBOX}/${queued.name}`, data.length, call)) !== hash) throw new Error(`A different ${queued.name} is queued. To replace it, remove it from system/xy-forever/inbox in Files, then add this file again. Nothing was sent.`);
			return { queued: true };
		}
		await sendFirmwareFile(client, `${INBOX}/${UPLOAD}`, data, transfer, sender);
		return { queued: true };
	}
	await sendFirmwareFile(client, `${RECOVERY}/backup.ldr`, data, transfer);
	return {
		queued: false,
		status: await checkRecovery(client, { refresh: true })
	};
}
/** Read and recheck the preserved OS. This backup does not include the factory files. */
async function backupStockOs(client, options = {}) {
	const data = await client.readFile(`${RECOVERY}/os.ldr`, options);
	if (hex(await sha256(data)) !== STOCK_SHA256) throw new Error("OS 1.2.1 did not verify. Check recovery again.");
	return data;
}
/** The original OS 1.2.1 (os.ldr) from the OP-XY itself, checked by SHA-256: the copy kept for recovery, else the
* library's. null: neither is there whole, so ask for the original .tfw. It is teenage engineering's: use it in the page,
* never store, log or send it on. */
async function readStockOs(client, options = {}) {
	for (const path of [`${RECOVERY}/os.ldr`, `${LIBRARY_ROOT}/${STOCK_ID}/os.ldr`]) {
		const data = await orMissing(client.readFile(path, options), null);
		if (data && hex(await sha256(data)) === STOCK_SHA256) return data;
	}
	return null;
}
var RestoreUnavailable = class extends Error {
	os;
	content;
	constructor(os, content) {
		super(os ? "OS 1.2.1 needs its factory files. Supply the original 1.2.1 .tfw and restart before uninstalling." : "No verified OS to restore. Supply the original 1.2.1 .tfw and restart before uninstalling.");
		this.os = os;
		this.content = content;
	}
};
/** Ask the OP-XY which OS uninstall can actually restore. It answers from its files' names and sizes, and checks their
* contents once the uninstall starts, before it changes anything. A version without that look runs the whole check here.
* Only pre-1.51 devices return null. A failed check or an unavailable OS must stop confirmation, never fall through to
* a tokenless start. */
async function previewRestore(client) {
	if (!client.info.hello.answers(TYPE["boot.restore_status"])) return null;
	const start = (mode) => whenFree(client, () => client.call("boot.restore_status", { mode }));
	let result = await start(2).catch((error) => {
		if (isXyfError(error, "bad_request")) return start(1);
		throw error;
	});
	const { job } = result;
	for (let waited = 0; result.job; waited += 250) {
		if (waited >= 9e5) throw new Error("Restore check timed out. Choose Uninstall again to recheck.");
		await client.pause(250);
		try {
			result = await client.call("boot.restore_status", { mode: 0 });
		} catch (error) {
			if (!isXyfError(error, "busy")) throw error;
		}
	}
	if (job && result.checked !== 1) {
		const status = await orMissing(jobStatus(client, job), null);
		if (status?.phase === "failed" && status.detail) throw new Error(`Uninstall can’t start: ${status.detail}. Then choose Uninstall again.`);
	}
	if (result.checked === 1 && result.target === 0) throw new RestoreUnavailable(result.os === 1, result.content === 1);
	const target = [
		void 0,
		"stock",
		"previous",
		"upgrade"
	][result.target];
	const label = new TextDecoder().decode(result.label).split("\0")[0]?.trim();
	if (!target || !label || !result.token || result.checked !== 1 || target === "stock" && result.os !== 1) throw new Error("Could not verify what uninstall would restore. Choose Uninstall again to recheck.");
	return {
		target,
		label,
		os: result.os === 1,
		content: result.content === 1,
		token: result.token
	};
}
// src/start.ts
/** How long the menu may take to close once nothing is left to do before the start. */
var CLOSE_MS = 1e4;
var POLL_MS = 250;
/**
* Starts the startup firmware (setStartup), as m4 in the menu does, and resolves once the OP-XY has left the menu: the
* link is closed, and only a power-on holding PLAY brings XY Forever back. What is saved for the next start is done first
* (the firmware's content put in place). Throws, still connected, when that stops, with the OP-XY's reason. Ask first.
* onProgress: 0 to 1 of that work, null while unknown.
*/
async function startFirmware(client, options = {}) {
	const { onProgress, ...call } = options;
	onProgress?.(null);
	await client.continueBoot(call);
	for (let idle = 0; client.connected && idle < CLOSE_MS; idle += POLL_MS) {
		try {
			const { state, reason } = await sequenceReport(client, call);
			if (state === "stopped") throw new Error(reason || "The OP-XY stayed in its menu.");
			if (state === "booting") break;
			if (state === "running") {
				idle = 0;
				const { done, total, planStep, planSteps } = await jobStatus(client, 0, call);
				onProgress?.(total && planStep ? (planStep - 1 + done / total) / planSteps : null);
			}
		} catch (error) {
			if (isXyfError(error, "disconnected", "booting")) break;
			if (!isXyfError(error, "busy", "not_found")) throw error;
		}
		await client.pause(POLL_MS, call.signal);
	}
	if (!await client.link.waitClosed(CLOSE_MS)) await client.close();
}
// src/settings.ts
/** The value that turns serial off (USB mode MTP only): an app warns before it sends it. */
var SERIAL_OFF_VALUE = {
	name: "usb",
	value: 1
};
/** call, asked again while the device answers busy (before its one read of settings.json a boot) for up to readMs. */
function whenRead(client, options, call) {
	const { readMs = 1e4, pollMs = 100, ...rest } = options;
	return patient(client, {
		readMs,
		pollMs,
		signal: rest.signal
	}, () => call(rest));
}
/** The settings as the OP-XY's Settings pages show them now (settings.get). */
async function settingsGet(client, options = {}) {
	const r = await whenRead(client, options, (o) => client.call("settings.get", { version: 1 }, o));
	return {
		values: {
			power_on: r.power_on,
			usb: r.usb,
			confirm: r.confirm,
			saver: r.saver,
			workspaces: r.workspaces
		},
		newer: r.newer === 1,
		write: r.saving === 0 ? "saved" : r.saving === 1 ? "writing" : "failed"
	};
}
/**
* Changes one setting (settings.set) as its knob on the OP-XY does: in effect at once, saved by the device a moment
* later. value: an index in the setting's SETTINGS values. A settings.json from a newer XY Forever is an XyfError
* 'refused' whose message is the device's reason. Ask first before SERIAL_OFF_VALUE: after it this client's next call
* fails with serial_off.
*/
async function settingsSet(client, name, value, options = {}) {
	const setting = SETTINGS.findIndex((s) => s.name === name);
	if (setting < 0 || !Number.isInteger(value) || value < 0 || value >= SETTINGS[setting].values.length) throw new TypeError(`settingsSet: ${name} has no value ${value}`);
	try {
		await whenRead(client, options, (o) => client.call("settings.set", {
			version: 1,
			setting,
			value
		}, o));
	} catch (error) {
		if (!isXyfError(error, "refused")) throw error;
		throw new XyfError("refused", String(error.fields?.["reason"] ?? "") || "the OP-XY did not change it", {
			command: "settings.set",
			status: error.status,
			fields: error.fields,
			cause: error
		});
	}
}
// src/battery.ts
/** Whether the OP-XY's XY Forever answers battery.get. */
var batterySupported = (client) => client.info.hello.answers(TYPE["battery.get"]);
/** The menu's last reading (about once a minute, and after a USB change); null: it has none. The request does not keep
* the screen saver off. */
async function readBattery(client, options) {
	const r = await client.call("battery.get", { version: 1 }, options);
	if (!r.known) return null;
	return {
		percent: r.percent,
		currentMa: r.current_ma | 0,
		voltageMv: r.voltage_mv,
		temperatureC: r.temperature_c | 0,
		powersComputer: r.direction === 1,
		limitMa: r.limit_ma,
		ageMs: r.age_ms
	};
}
// src/space.ts
var STORAGE = {
	system: 0,
	user: 1
};
/** Free bytes on one storage. */
async function freeSpace(client, storage = "system", options) {
	const request = storage === "system" ? { version: 1 } : {
		version: 1,
		storage: STORAGE[storage]
	};
	const r = await client.call("storage.space", request, options);
	return r.free_high * 2 ** 32 + r.free_low;
}
// src/webserial.ts
/** navigator.serial, or null where the browser has no Web Serial (tell the user to use the menu or MTP). */
function webSerial() {
	return globalThis.navigator?.serial ?? null;
}
function isXyForever(port) {
	const info = port.getInfo();
	return USB_FILTERS.some((f) => info.usbVendorId === f.usbVendorId && info.usbProductId === f.usbProductId);
}
/** Chrome's port chooser, showing only XY Forever's service; needs a user gesture (a click). */
async function requestPort(serial = webSerial()) {
	if (!serial) throw new Error("this browser has no Web Serial: use Chrome, Edge or Opera on a computer");
	return serial.requestPort({ filters: USB_FILTERS.map((f) => ({ ...f })) });
}
/** Ports this origin was already granted that are XY Forever's service (no chooser). */
async function grantedPorts(serial = webSerial()) {
	return serial ? (await serial.getPorts()).filter(isXyForever) : [];
}
/**
* How every port is opened. The device ignores the line settings (docs/protocol/transport.md). bufferSize: Chrome's
* default is 255 bytes, and what arrives while that buffer is full is lost, so a 1 KiB file.read reply (or a hello)
* would never arrive whole; 64 KiB holds the largest frame many times over.
*/
var SERIAL_OPEN = {
	baudRate: 115200,
	bufferSize: 65536
};
/** XY Forever ports this page holds open (WebSerialTransport.open until release). */
var openHere$1 = /* @__PURE__ */ new Set();
var WebSerialTransport = class WebSerialTransport {
	port;
	reader = null;
	done = Promise.resolve();
	sink = null;
	ended = false;
	/**
	* Opens the port the one way every path uses (SERIAL_OPEN), then reads it continuously from start(). Refused with
	* InvalidStateError while another XY Forever port is open in this page: Chrome on a Mac can list one OP-XY twice
	* (the cu. and tty. names of its one serial interface), and two open entries would split its replies between two
	* readers.
	*/
	static async open(port) {
		if ([...openHere$1].find((p) => p !== port && isXyForever(p) && isXyForever(port))) throw new DOMException("XY Forever is already open in this page under another entry", "InvalidStateError");
		await port.open({ ...SERIAL_OPEN });
		openHere$1.add(port);
		return new WebSerialTransport(port);
	}
	constructor(port) {
		this.port = port;
	}
	start(sink) {
		this.sink = sink;
		const readable = this.port.readable;
		if (!readable) {
			this.done = this.release(/* @__PURE__ */ new Error("the port has no readable stream"));
			return;
		}
		const reader = readable.getReader();
		this.reader = reader;
		this.done = (async () => {
			let error;
			try {
				for (;;) {
					const { value, done } = await reader.read();
					if (done) break;
					if (value) sink.data(value);
				}
			} catch (e) {
				error = e;
			} finally {
				reader.releaseLock();
			}
			await this.release(error);
		})();
	}
	async write(data) {
		const writable = this.port.writable;
		if (this.ended || !writable) throw new Error("the port is closed");
		const writer = writable.getWriter();
		try {
			await writer.write(data);
		} finally {
			writer.releaseLock();
		}
	}
	async close() {
		if (this.reader) await this.reader.cancel().catch(() => void 0);
		else if (!this.ended) this.done = this.release();
		await this.done;
	}
	/**
	* Closes the port, also after the device went away: Chrome keeps a lost port open until close(),
	* and the same object could not be opened again. Then tells the sink.
	*/
	async release(error) {
		await this.port.close().catch(() => void 0);
		openHere$1.delete(this.port);
		if (this.ended) return;
		this.ended = true;
		this.sink?.closed(error);
	}
};
/**
* Opens the first granted XY Forever port each time it is called (after a restart the port comes
* back as a new port object, without the chooser only if the device has a USB serial number:
* unverified). Call requestPort() from a click first.
*/
function webSerialOpener() {
	return async () => {
		const [port] = await grantedPorts();
		if (!port) throw new Error("no XY Forever port granted or attached");
		return WebSerialTransport.open(port);
	};
}
USB_FILTERS[1];
/** What to choose. Chrome remembers one Web Serial port for the OP-XY in every mode (on macOS), named as it was
* when first chosen: "OP-XY (XY Forever)", or "OP-XY Boot" (the stock recovery menu's port, or XY Forever's
* stock-CDC fallback). Only XY Forever answers on it (docs/hardware/usb-identity.md). */
var CHOOSE_TEXT = "Chrome may name your OP-XY \"OP-XY (XY Forever)\" or \"OP-XY Boot\": choose it either way, with the OP-XY in the XY Forever menu.";
/**
* Connects to XY Forever: each granted port of filters in turn (no chooser), else the chooser (call from a click: a
* silent granted port costs probeMs, so the click still counts). A port that is there but does not open is held by
* another tab or app: XyfError `in_use`, no chooser (it would offer the same port). The client's reconnect finds the
* port again the same way, never with the chooser.
*/
async function connectWebSerial(options = {}) {
	const serial = options.serial === void 0 ? webSerial() : options.serial;
	if (!serial) throw new Error("this browser has no Web Serial: use Chrome, Edge or Opera on a computer");
	const filters = options.filters ?? USB_FILTERS;
	const picker = new PortPicker(serial, filters, options.probeMs ?? 1500);
	if ((await grantedPorts(serial)).some((port) => matches(port, filters))) try {
		const client = await Client.connect(picker.opener, options);
		picker.probing = false;
		picker.found = true;
		return client;
	} catch (error) {
		if (error !== picker.none) throw error;
	}
	if (options.choose === false) throw new XyfError("disconnected", "no granted XY Forever port answered");
	picker.probing = false;
	picker.preferred = await serial.requestPort({ filters: filters.map((f) => ({ ...f })) });
	picker.silent.delete(picker.preferred);
	try {
		const client = await Client.connect(picker.opener, options);
		picker.found = true;
		return client;
	} catch (error) {
		if (!isXyfError(error, "timeout")) throw error;
		throw new XyfError("timeout", `The chosen port did not answer as XY Forever. Is your OP-XY in the XY Forever menu? ${CHOOSE_TEXT}`, { cause: error });
	}
}
function matches(port, filters) {
	const info = port.getInfo();
	return filters.some((f) => info.usbVendorId === f.usbVendorId && info.usbProductId === f.usbProductId);
}
/** Chrome's answer to opening a port that another tab or app holds (one page at a time gets a port). A port on its way
* in or out fails the same way: REFUSED_MS later it opens, or is no longer listed. */
function refused(error) {
	return error?.name === "NetworkError";
}
var REFUSED_MS = 300;
/** Chrome's answer to opening a port this page has open already (another link here holds it). */
function openHere(error) {
	return error?.name === "InvalidStateError";
}
/**
* Opens the preferred port, else the first granted one not found silent. While probing (before the chooser), a port
* that fails to open is silent too, and none left ends the connect (`none`, or `taken` when one was refused twice);
* after it, all are tried again, but a chosen port refused twice ends it too. Once found (a restart), refusals are
* waited out. A port this page has open already ends the connect (`held`): another link here owns XY Forever, and the
* next entry may be the same OP-XY under another name (Chrome listed two for one), so opening it would put a second
* reader on its replies.
*/
var PortPicker = class {
	silent = /* @__PURE__ */ new Set();
	none = new XyfError("aborted", "no granted port answered");
	held = new XyfError("aborted", "XY Forever is already connected in this page: close that connection first");
	taken = new XyfError("in_use", "Your OP-XY is in use in another tab or app. Close it there, then try again.");
	/** Ports that did not open the last time, though Chrome lists them. */
	refusals = /* @__PURE__ */ new Set();
	preferred = null;
	probing = true;
	found = false;
	serial;
	filters;
	probeMs;
	constructor(serial, filters, probeMs) {
		this.serial = serial;
		this.filters = filters;
		this.probeMs = probeMs;
	}
	opener = async () => {
		for (;;) {
			const ports = (await grantedPorts(this.serial)).filter((port) => matches(port, this.filters));
			for (const port of this.silent) if (!ports.includes(port)) this.silent.delete(port);
			let candidates = ports.filter((port) => !this.silent.has(port));
			if (candidates.length === 0) {
				if (this.probing) throw ports.some((port) => this.refusals.has(port)) ? this.taken : this.none;
				if (ports.length === 0) throw new Error("no XY Forever port granted or attached");
				this.silent.clear();
				candidates = ports;
			}
			const port = this.preferred && candidates.includes(this.preferred) ? this.preferred : candidates[0];
			const quiet = () => {
				this.silent.add(port);
				if (port === this.preferred) this.preferred = null;
			};
			try {
				const transport = await WebSerialTransport.open(port);
				this.refusals.delete(port);
				return new Probe(transport, this.probeMs, quiet);
			} catch (error) {
				if (openHere(error)) throw this.held;
				if (refused(error) && !this.found) {
					const again = this.refusals.has(port);
					this.refusals.add(port);
					if (!again) {
						await sleep(REFUSED_MS);
						continue;
					}
					if (!this.probing) throw this.taken;
				}
				if (!this.probing) throw error;
				quiet();
			}
		}
	};
};
/** Closes the link when nothing comes back within ms of the first write (then silent runs), so the next port is tried. */
var Probe = class {
	timer = null;
	heard = false;
	inner;
	ms;
	silent;
	constructor(inner, ms, silent) {
		this.inner = inner;
		this.ms = ms;
		this.silent = silent;
	}
	start(sink) {
		this.inner.start({
			data: (bytes) => {
				this.heard = true;
				if (this.timer) clearTimeout(this.timer);
				this.timer = null;
				sink.data(bytes);
			},
			closed: (error) => {
				if (this.timer) clearTimeout(this.timer);
				this.timer = null;
				sink.closed(error);
			}
		});
	}
	write(data) {
		if (!this.heard && !this.timer) this.timer = setTimeout(() => {
			this.silent();
			this.inner.close();
		}, this.ms);
		return this.inner.write(data);
	}
	close() {
		return this.inner.close();
	}
};
export { CONFIG_FLAGS, CONTENT_DLC, CONTENT_STATE, CONTENT_STATE_OLD, Client, JOB_ERRORS, JOB_PHASES, JobError, LIBRARY_ROOT, MAX_FOLDERS, MAX_PACKS, OLDEST_PROTOCOL, PROTECTED_NAMES, RESEND_MS, RestoreUnavailable, SCREEN, SERIAL_OFF_VALUE, SETTINGS, STATUS, STOCK_ID, STOCK_SHA256, TFW_HEAD, TMP_ROOT, TYPE, UPDATE_COMMANDS, USB_FILTERS, VERSION, WRITE_ROOTS, WebSerialTransport, XYF_ROOT, XyfError, addFirmware, addFirmwareTfw, addOpenXyFirmware, backupStockOs, batterySupported, changedInputs, checkMods, checkRecovery, configGet, configSend, configSet, connectWebSerial, contentStateHead, crc32, decodeScreen, defaultOpenXyName, depthRefusal, fileReason, findOpenXy, firmwareInboxSupported, firmwareName, firmwareRefusal, firmwareTfw, foldersOf, foundPackBytes, freeSpace, grantedPorts, hex, importQueuedFirmware, inWriteArea, installedMods, isXyfError, isZipData, jobFolder, jobStatus, letModsLoad, libraryBases, listPacks, modProblems, modSwitchesSupported, nameRefusal, nativeRecord, openXyFirmwareFiles, packInputs, packMarked, packNameRefusal, packOn, packRefusal, packsFullText, parseOpenXyZip, parseRecord, previewRestore, v1_exports as protocol, readBattery, readModsConfig, readPacks, readStockOs, readXymod, recoverySupported, removeMods, renameFirmware, replaceable, requestPort, savePackChange, savePackChanges, sendMods, sendPack, sentPack, sequenceReport, setMods, setStartup, settingsGet, settingsSet, sha256, startFirmware, statusName, supplyRecovery, switchMods, updateMods, updatedOpenXyName, webSerial, webSerialOpener };
