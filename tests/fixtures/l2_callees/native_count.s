// A hand-written routine with writable data: it cannot be copied (tooling/l2_hot.py).
	.text;
	.align 4
	.global _native_count;
	.type _native_count, STT_FUNC;
_native_count:
	P0.H = _native_counter;
	P0.L = _native_counter;
	R1 = [P0];
	R0 = R0 + R1;
	[P0] = R0;
	rts;
	.size _native_count, .-_native_count
	.data;
	.align 4
_native_counter:
	.long 0
