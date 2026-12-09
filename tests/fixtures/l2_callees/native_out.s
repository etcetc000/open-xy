// A hand-written routine that calls one which cannot be copied: a call out of a fixed object.
	.text;
	.align 4
	.global _native_out;
	.type _native_out, STT_FUNC;
_native_out:
	[--SP] = RETS;
	SP += -12;
	call _native_count;
	SP += 12;
	RETS = [SP++];
	rts;
	.size _native_out, .-_native_out
// The machines' numbers (tooling/l2_loader.py number_symbol).
	.section .rodata;
	.align 4
	.global callee_engine_id;
callee_engine_id:
	.long 40
	.global outcall_engine_id;
outcall_engine_id:
	.long 41
