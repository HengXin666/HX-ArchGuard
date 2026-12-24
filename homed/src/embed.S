/* Embeds the compiled BPF object into the daemon */
	.section .rodata
	.balign 8
	.global hg_bpf_obj_start
hg_bpf_obj_start:
	.incbin HG_BPF_OBJ
	.global hg_bpf_obj_end
hg_bpf_obj_end:
	.section .note.GNU-stack,"",@progbits
