/* MPayne-nx: made by tools/section_order.py (series a45; docs/MP-notes.md, "Series a45"). Placement only.
   Profiles: prof_384.bin; functions above 0x228950 with 0.01 % or more of a thread's self samples. */
/* (2026-12-02, series a49) the D3D layer's 13 HLE entry points moved from "game" to "d3d", as the fixed tool places
   them (it took them for the game's own code): a change to the layer then moves nothing ahead of it */
/* pad 0xb570 */
.text : {
  KEEP (*(.crt0))
  /* the hot region keeps the address it had before this file (crt0 is 0x130 bytes) */
  KEEP (*(.text.mp_pad))
  *(.text.hot .text.hot.*)
  /* game */
  /* natives */
  *(.text._ZN12_GLOBAL__N_1L4LoopEPhjjjiS0_bRNS_6ResultE .text._ZN12_GLOBAL__N_1L4LoopEPhjjjiS0_bRNS_6ResultE.*)  /* 2.66 % */
  *(.text._ZN12_GLOBAL__N_1L7N220230ER10X86ContextPh .text._ZN12_GLOBAL__N_1L7N220230ER10X86ContextPh.*)  /* 2.00 % */
  *(.text._ZN12_GLOBAL__N_1L10Full2FC3C0ER10X86ContextPh .text._ZN12_GLOBAL__N_1L10Full2FC3C0ER10X86ContextPh.*)  /* 1.89 % */
  *(.text._ZN12_GLOBAL__N_1L8NF281C90ER10X86ContextPh .text._ZN12_GLOBAL__N_1L8NF281C90ER10X86ContextPh.*)  /* 1.48 % */
  *(.text._Z15MpLastUseSearchR10X86ContextPh .text._Z15MpLastUseSearchR10X86ContextPh.*)  /* 1.06 % */
  *(.text._ZN12_GLOBAL__N_1L8PartStepER10X86ContextPhjfffb .text._ZN12_GLOBAL__N_1L8PartStepER10X86ContextPhjfffb.*)  /* 0.88 % */
  *(.text._ZN12_GLOBAL__N_1L6NCCE40ER10X86ContextPh .text._ZN12_GLOBAL__N_1L6NCCE40ER10X86ContextPh.*)  /* 0.81 % */
  *(.text._ZN12_GLOBAL__N_1L5Add16EPhjPKjbRdRNS_6Half16E .text._ZN12_GLOBAL__N_1L5Add16EPhjPKjbRdRNS_6Half16E.*)  /* 0.42 % */
  *(.text._Z18MpPrefetchCastListR10X86ContextPh .text._Z18MpPrefetchCastListR10X86ContextPh.*)  /* 0.32 % */
  *(.text.sub_001A38F0 .text.sub_001A38F0.*)  /* 0.30 % */
  *(.text._ZN12_GLOBAL__N_1L5Vec33EPhjjb .text._ZN12_GLOBAL__N_1L5Vec33EPhjjb.*)  /* 0.07 % */
  *(.text._ZN12_GLOBAL__N_1L8NF281380ER10X86ContextPh .text._ZN12_GLOBAL__N_1L8NF281380ER10X86ContextPh.*)  /* 0.04 % */
  *(.text._ZN12_GLOBAL__N_1L6NativeER10X86ContextPhjjjjji .text._ZN12_GLOBAL__N_1L6NativeER10X86ContextPhjjjjji.*)  /* 0.03 % */
  *(.text.sub_002FC3C0 .text.sub_002FC3C0.*)  /* 0.03 % */
  *(.text._ZN4game12UpdateNativeEv .text._ZN4game12UpdateNativeEv.*)  /* 0.02 % */
  /* libraries */
  *libc.a:libc_a-memcpy.o(.text) *libg.a:libc_a-memcpy.o(.text)  /* 5.86 % */
  *libc.a:libc_a-memset.o(.text) *libg.a:libc_a-memset.o(.text)  /* 0.51 % */
  *libc.a:libc_a-memcmp.o(.text) *libg.a:libc_a-memcmp.o(.text)  /* 0.40 % */
  *(.text.mutexUnlock)  /* 0.37 % */
  *(.text._ZNSt6chrono3_V212steady_clock3nowEv)  /* 0.30 % */
  *(.text.mutexLock)  /* 0.27 % */
  *(.text.__ieee754_rem_pio2)  /* 0.13 % */
  *(.text.__syscall_clock_gettime)  /* 0.11 % */
  *(.text.rmutexLock)  /* 0.10 % */
  *(.text.sin)  /* 0.10 % */
  *(.text.pthread_mutex_unlock)  /* 0.09 % */
  *(.text.pthread_mutex_lock)  /* 0.09 % */
  *(.text.dkCmdBufBindUniformBuffers)  /* 0.08 % */
  *(.text.cos)  /* 0.07 % */
  *(.text.mutexIsLockedByCurrentThread)  /* 0.07 % */
  *(.text.dkCmdBufBindVtxBuffers)  /* 0.07 % */
  *(.text.__kernel_cos)  /* 0.06 % */
  *(.text.dkCmdBufBindShaders)  /* 0.06 % */
  *(.text.clock_gettime)  /* 0.05 % */
  *(.text.__kernel_sin)  /* 0.05 % */
  *(.text.dkCmdBufBindTextures)  /* 0.05 % */
  *(.text.__libc_lock_acquire_recursive)  /* 0.04 % */
  *(.text.__kernel_tan)  /* 0.04 % */
  *(.text._ZN2dk6detail9ImageInfo13fromImageViewEPK11DkImageViewj)  /* 0.03 % */
  *(.text.dkCmdBufDrawIndexed)  /* 0.03 % */
  *(.text.rmutexUnlock)  /* 0.03 % */
  *(.text.__libc_lock_acquire)  /* 0.03 % */
  *(.text.pthread_self)  /* 0.03 % */
  *(.text.__ieee754_fmod)  /* 0.03 % */
  *(.text._malloc_r)  /* 0.02 % */
  *(.text.dkCmdBufBindRenderTargets)  /* 0.02 % */
  *(.text.dkCmdBufBindRasterizerState)  /* 0.02 % */
  *(.text.__libc_lock_release_recursive)  /* 0.02 % */
  *libc.a:libc_a-strlen.o(.text) *libg.a:libc_a-strlen.o(.text)  /* 0.02 % */
  *(.text.dkCmdBufBindVtxAttribState)  /* 0.02 % */
  *(.text.__syscall_thread_self)  /* 0.01 % */
  *(.text._free_r)  /* 0.01 % */
  *(.text.nvIoctl2)  /* 0.01 % */
  *(.text.dkCmdBufBindIdxBuffer)  /* 0.01 % */
  *(.text.dkCmdBufBindVtxBufferState)  /* 0.01 % */
  /* runtime */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend4DrawERKNS_5StateEjjjPKh .text._ZN3gpu12_GLOBAL__N_19DkBackend4DrawERKNS_5StateEjjjPKh.*)  /* 4.26 % */
  *(.text._ZN3gpu12_GLOBAL__N_1L7SigHashEPKvmm .text._ZN3gpu12_GLOBAL__N_1L7SigHashEPKvmm.*)  /* 1.51 % */
  *(.text._ZN3gpu12_GLOBAL__N_1L22FillTransformConstantsERKNS_5StateENS0_11GuestExtentERNS_13DrawConstantsE .text._ZN3gpu12_GLOBAL__N_1L22FillTransformConstantsERKNS_5StateENS0_11GuestExtentERNS_13DrawConstantsE.*)  /* 0.97 % */
  *(.text._ZN3gpu8DescribeEjRNS_11TextureDescE .text._ZN3gpu8DescribeEjRNS_11TextureDescE.*)  /* 0.85 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend9SamplerIdERKNS0_10SamplerKeyE .text._ZN3gpu12_GLOBAL__N_19DkBackend9SamplerIdERKNS0_10SamplerKeyE.*)  /* 0.61 % */
  *(.text._ZNSt8__detail9_Map_baseIjSt4pairIKjmESaIS3_ENS_10_Select1stESt8equal_toIjESt4hashIjENS_18_Mod_range_hashingENS_20_Default_ranged_hashENS_20_Prime_rehash_policyENS_17_Hashtable_traitsILb0ELb0ELb1EEELb1EEixERS2_ .text._ZNSt8__detail9_Map_baseIjSt4pairIKjmESaIS3_ENS_10_Select1stESt8equal_toIjESt4hashIjENS_18_Mod_range_hashingENS_20_Default_ranged_hashENS_20_Prime_rehash_policyENS_17_Hashtable_traitsILb0ELb0ELb1EEELb1EEixERS2_.*)  /* 0.53 % */
  *(.text._ZNSt8__detail9_Map_baseIjSt4pairIKjN3gpu12_GLOBAL__N_18Threaded10HeaderCopyEESaIS7_ENS_10_Select1stESt8equal_toIjESt4hashIjENS_18_Mod_range_hashingENS_20_Default_ranged_hashENS_20_Prime_rehash_policyENS_17_Hashtable_traitsILb0ELb0ELb1EEELb1EEixERS2_ .text._ZNSt8__detail9_Map_baseIjSt4pairIKjN3gpu12_GLOBAL__N_18Threaded10HeaderCopyEESaIS7_ENS_10_Select1stESt8equal_toIjESt4hashIjENS_18_Mod_range_hashingENS_20_Default_ranged_hashENS_20_Prime_rehash_policyENS_17_Hashtable_traitsILb0ELb0ELb1EEELb1EEixERS2_.*)  /* 0.53 % */
  *(.text._ZN3gpu12_GLOBAL__N_1L6MatMulEPKfS2_Pf .text._ZN3gpu12_GLOBAL__N_1L6MatMulEPKfS2_Pf.*)  /* 0.52 % */
  *(.text._ZN3gpu4HashEPKvmm .text._ZN3gpu4HashEPKvmm.*)  /* 0.45 % */
  *(.text._Z13x86_icall_regR10X86ContextPhjjjjj .text._Z13x86_icall_regR10X86ContextPhjjjjj.*)  /* 0.45 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend12StageSamplerERKNS_5StateEiRKNS0_12DrawTexturesEbb .text._ZN3gpu12_GLOBAL__N_19DkBackend12StageSamplerERKNS_5StateEiRKNS0_12DrawTexturesEbb.*)  /* 0.44 % */
  *(.text._ZN3gpu12_GLOBAL__N_1L4SameEPKhS2_m .text._ZN3gpu12_GLOBAL__N_1L4SameEPKhS2_m.*)  /* 0.42 % */
  *(.text._ZN3d3d12_GLOBAL__N_1L11AddRefWordsINS0_6RefMemEEEvRT_ji .text._ZN3d3d12_GLOBAL__N_1L11AddRefWordsINS0_6RefMemEEEvRT_ji.*)  /* 0.41 % */
  *(.text._ZNSt10_HashtableIjSt4pairIKjmESaIS2_ENSt8__detail10_Select1stESt8equal_toIjESt4hashIjENS4_18_Mod_range_hashingENS4_20_Default_ranged_hashENS4_20_Prime_rehash_policyENS4_17_Hashtable_traitsILb0ELb0ELb1EEEE4findERS1_ .text._ZNSt10_HashtableIjSt4pairIKjmESaIS2_ENSt8__detail10_Select1stESt8equal_toIjESt4hashIjENS4_18_Mod_range_hashingENS4_20_Default_ranged_hashENS4_20_Prime_rehash_policyENS4_17_Hashtable_traitsILb0ELb0ELb1EEEE4findERS1_.*)  /* 0.40 % */
  *(.text._ZNSt10_HashtableImSt4pairIKmN3gpu12_GLOBAL__N_16TargetEESaIS5_ENSt8__detail10_Select1stESt8equal_toImESt4hashImENS7_18_Mod_range_hashingENS7_20_Default_ranged_hashENS7_20_Prime_rehash_policyENS7_17_Hashtable_traitsILb0ELb0ELb1EEEE4findERS1_ .text._ZNSt10_HashtableImSt4pairIKmN3gpu12_GLOBAL__N_16TargetEESaIS5_ENSt8__detail10_Select1stESt8equal_toImESt4hashImENS7_18_Mod_range_hashingENS7_20_Default_ranged_hashENS7_20_Prime_rehash_policyENS7_17_Hashtable_traitsILb0ELb0ELb1EEEE4findERS1_.*)  /* 0.27 % */
  *(.text._Z9x86_icallR10X86ContextPhj .text._Z9x86_icallR10X86ContextPhj.*)  /* 0.26 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend13EnsureProgramEmPNS0_6ModuleEmS3_ .text._ZN3gpu12_GLOBAL__N_19DkBackend13EnsureProgramEmPNS0_6ModuleEmS3_.*)  /* 0.23 % */
  *(.text._ZNSt6thread11_State_implINS_8_InvokerISt5tupleIJZN3gpu12_GLOBAL__N_18ThreadedC4ESt10unique_ptrINS3_7BackendESt14default_deleteIS7_EEEUlvE_EEEEE6_M_runEv .text._ZNSt6thread11_State_implINS_8_InvokerISt5tupleIJZN3gpu12_GLOBAL__N_18ThreadedC4ESt10unique_ptrINS3_7BackendESt14default_deleteIS7_EEEUlvE_EEEEE6_M_runEv.*)  /* 0.22 % */
  *(.text._ZN4game3OptEv .text._ZN4game3OptEv.*)  /* 0.22 % */
  *(.text._ZNSt6vectorIhSaIhEE15_M_range_insertIPKhEEvN9__gnu_cxx17__normal_iteratorIPhS1_EET_S9_St20forward_iterator_tag .text._ZNSt6vectorIhSaIhEE15_M_range_insertIPKhEEvN9__gnu_cxx17__normal_iteratorIPhS1_EET_S9_St20forward_iterator_tag.*)  /* 0.22 % */
  *(.text._ZN3gpu12_GLOBAL__N_1L11AssembleRawERKNS_5StateERKNS0_6InputsERKNS0_9DrawRangeERNS_9AssembledE .text._ZN3gpu12_GLOBAL__N_1L11AssembleRawERKNS_5StateERKNS0_6InputsERKNS0_9DrawRangeERNS_9AssembledE.*)  /* 0.19 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend3PutERNS0_4RingEPKvjj .text._ZN3gpu12_GLOBAL__N_19DkBackend3PutERNS0_4RingEPKvjj.*)  /* 0.15 % */
  *(.text._ZN3gpu9FvfInputsEjRNS_12VertexShaderE .text._ZN3gpu9FvfInputsEjRNS_12VertexShaderE.*)  /* 0.14 % */
  *(.text._ZN3gpu12MakeFixedKeyERKNS_5StateE .text._ZN3gpu12MakeFixedKeyERKNS_5StateE.*)  /* 0.14 % */
  *(.text._ZNSt10_HashtableImSt4pairIKmmESaIS2_ENSt8__detail10_Select1stESt8equal_toImESt4hashImENS4_18_Mod_range_hashingENS4_20_Default_ranged_hashENS4_20_Prime_rehash_policyENS4_17_Hashtable_traitsILb0ELb0ELb1EEEE4findERS1_ .text._ZNSt10_HashtableImSt4pairIKmmESaIS2_ENSt8__detail10_Select1stESt8equal_toImESt4hashImENS4_18_Mod_range_hashingENS4_20_Default_ranged_hashENS4_20_Prime_rehash_policyENS4_17_Hashtable_traitsILb0ELb0ELb1EEEE4findERS1_.*)  /* 0.12 % */
  *(.text._ZNSt10_HashtableImSt4pairIKmN3gpu12_GLOBAL__N_16ModuleEESaIS5_ENSt8__detail10_Select1stESt8equal_toImESt4hashImENS7_18_Mod_range_hashingENS7_20_Default_ranged_hashENS7_20_Prime_rehash_policyENS7_17_Hashtable_traitsILb0ELb0ELb1EEEE4findERS1_ .text._ZNSt10_HashtableImSt4pairIKmN3gpu12_GLOBAL__N_16ModuleEESaIS5_ENSt8__detail10_Select1stESt8equal_toImESt4hashImENS7_18_Mod_range_hashingENS7_20_Default_ranged_hashENS7_20_Prime_rehash_policyENS7_17_Hashtable_traitsILb0ELb0ELb1EEEE4findERS1_.*)  /* 0.12 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend9DepthCopyERKNS_5StateE .text._ZN3gpu12_GLOBAL__N_19DkBackend9DepthCopyERKNS_5StateE.*)  /* 0.12 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend15BindTextureUnitE7DkStagejPNS0_3ImgEj .text._ZN3gpu12_GLOBAL__N_19DkBackend15BindTextureUnitE7DkStagejPNS0_3ImgEj.*)  /* 0.11 % */
  *(.text._ZN3gpu12MakePixelKeyERKNS_5StateEPKNS_7TexInfoE .text._ZN3gpu12MakePixelKeyERKNS_5StateEPKNS_7TexInfoE.*)  /* 0.10 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend10ApplyStateERKNS0_6PsoKeyE .text._ZN3gpu12_GLOBAL__N_19DkBackend10ApplyStateERKNS0_6PsoKeyE.*)  /* 0.10 % */
  *(.text._ZN3gpu12_GLOBAL__N_1L10HostFormatEj .text._ZN3gpu12_GLOBAL__N_1L10HostFormatEj.*)  /* 0.10 % */
  *(.text._ZN3app3GetEv .text._ZN3app3GetEv.*)  /* 0.09 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend10SetScissorEiiii .text._ZN3gpu12_GLOBAL__N_19DkBackend10SetScissorEiiii.*)  /* 0.08 % */
  *(.text._ZN3gpu12_GLOBAL__N_1L12VertexFormatEj .text._ZN3gpu12_GLOBAL__N_1L12VertexFormatEj.*)  /* 0.08 % */
  *(.text._ZN5ImGui8NewFrameEv .text._ZN5ImGui8NewFrameEv.*)  /* 0.07 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend10BindStatesERKNS0_8DkStatesE .text._ZN3gpu12_GLOBAL__N_19DkBackend10BindStatesERKNS0_8DkStatesE.*)  /* 0.07 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend12BindUniformsEjjj .text._ZN3gpu12_GLOBAL__N_19DkBackend12BindUniformsEjjj.*)  /* 0.07 % */
  *(.text._ZN12_GLOBAL__N_1L12StampStreamsEv .text._ZN12_GLOBAL__N_1L12StampStreamsEv.*)  /* 0.06 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend12EnsureTargetERKNS_7SurfaceEb .text._ZN3gpu12_GLOBAL__N_19DkBackend12EnsureTargetERKNS_7SurfaceEb.*)  /* 0.06 % */
  *(.text._ZN3gpu11LevelOffsetERKNS_11TextureDescEj .text._ZN3gpu11LevelOffsetERKNS_11TextureDescEj.*)  /* 0.05 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend11BindAttribsEPK16DkVtxAttribStatej .text._ZN3gpu12_GLOBAL__N_19DkBackend11BindAttribsEPK16DkVtxAttribStatej.*)  /* 0.05 % */
  *(.text._ZN5ImGui5BeginEPKcPbi .text._ZN5ImGui5BeginEPKcPbi.*)  /* 0.04 % */
  *(.text._ZN6kernelL32kentry_KeQueryPerformanceCounterER10X86ContextPh .text._ZN6kernelL32kentry_KeQueryPerformanceCounterER10X86ContextPh.*)  /* 0.04 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend7PresentERKNS_7SurfaceE .text._ZN3gpu12_GLOBAL__N_19DkBackend7PresentERKNS_7SurfaceE.*)  /* 0.03 % */
  *(.text._ZNSt6vectorIhSaIhEE6resizeEm .text._ZNSt6vectorIhSaIhEE6resizeEm.*)  /* 0.03 % */
  *(.text._ZN5ImGuiL9NavUpdateEv .text._ZN5ImGuiL9NavUpdateEv.*)  /* 0.03 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend11BindStridesEPK16DkVtxBufferStatej .text._ZN3gpu12_GLOBAL__N_19DkBackend11BindStridesEPK16DkVtxBufferStatej.*)  /* 0.03 % */
  *(.text._Z10x86_kernelR10X86ContextPhj .text._Z10x86_kernelR10X86ContextPhj.*)  /* 0.03 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend12BeforeRenderEPNS0_3ImgE .text._ZN3gpu12_GLOBAL__N_19DkBackend12BeforeRenderEPNS0_3ImgE.*)  /* 0.02 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend11SetViewportEffff .text._ZN3gpu12_GLOBAL__N_19DkBackend11SetViewportEffff.*)  /* 0.02 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend11BindTargetsEPNS0_3ImgES3_ .text._ZN3gpu12_GLOBAL__N_19DkBackend11BindTargetsEPNS0_3ImgES3_.*)  /* 0.02 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend11PrepareDrawEv .text._ZN3gpu12_GLOBAL__N_19DkBackend11PrepareDrawEv.*)  /* 0.02 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend11BindProgramERKNS0_7ProgramE .text._ZN3gpu12_GLOBAL__N_19DkBackend11BindProgramERKNS0_7ProgramE.*)  /* 0.02 % */
  *(.text._ZN3gpu12_GLOBAL__N_1L11BlendFactorEjb .text._ZN3gpu12_GLOBAL__N_1L11BlendFactorEjb.*)  /* 0.02 % */
  *(.text._ZN6ImFont10RenderTextEP10ImDrawListfRK6ImVec2jRK6ImVec4PKcS9_fi .text._ZN6ImFont10RenderTextEP10ImDrawListfRK6ImVec2jRK6ImVec4PKcS9_fi.*)  /* 0.01 % */
  *(.text._ZN3gpu12_GLOBAL__N_19DkBackend5ClearERKNS_5StateEjPKhjjfj .text._ZN3gpu12_GLOBAL__N_19DkBackend5ClearERKNS_5StateEjPKhjjfj.*)  /* 0.01 % */
  *(.text._ZN3gpu12_GLOBAL__N_1L11LightToViewERKSt5arrayIjLm26EEPKfRA7_A4_f .text._ZN3gpu12_GLOBAL__N_1L11LightToViewERKSt5arrayIjLm26EEPKfRA7_A4_f.*)  /* 0.01 % */
  *(.text._ZN5input4PollEi .text._ZN5input4PollEi.*)  /* 0.01 % */
  *(.text._ZN10ImDrawList11AddPolylineEPK6ImVec2ijif .text._ZN10ImDrawList11AddPolylineEPK6ImVec2ijif.*)  /* 0.01 % */
  *(.text._ZN3gpu12_GLOBAL__N_1L13LatchCpuWriteERNS0_6TargetE .text._ZN3gpu12_GLOBAL__N_1L13LatchCpuWriteERNS0_6TargetE.*)  /* 0.01 % */
  *(.text._ZN3gpu9MarkDirtyEj .text._ZN3gpu9MarkDirtyEj.*)  /* 0.01 % */
  *(.text._ZN5ImGui8EndFrameEv .text._ZN5ImGui8EndFrameEv.*)  /* 0.01 % */
  /* d3d */
  *(.text._ZN3gpu12_GLOBAL__N_18Threaded9SendStateERKNS_5StateEPKSt5arrayIjLm16EE .text._ZN3gpu12_GLOBAL__N_18Threaded9SendStateERKNS_5StateEPKSt5arrayIjLm16EE.*)  /* 2.00 % */
  *(.text._ZN3gpu12_GLOBAL__N_18Threaded4DrawERKNS_5StateEjjjPKh .text._ZN3gpu12_GLOBAL__N_18Threaded4DrawERKNS_5StateEjjjPKh.*)  /* 1.16 % */
  *(.text._ZN3gpu12_GLOBAL__N_18Threaded8HeaderInEmj .text._ZN3gpu12_GLOBAL__N_18Threaded8HeaderInEmj.*)  /* 0.58 % */
  *(.text.sub_003486B0 .text.sub_003486B0.*)  /* 0.24 % */
  *(.text._ZN3gpu12_GLOBAL__N_18Threaded5DeltaEPKvS3_m .text._ZN3gpu12_GLOBAL__N_18Threaded5DeltaEPKvS3_m.*)  /* 0.22 % */
  *(.text.sub_00347AE0 .text.sub_00347AE0.*)  /* 0.21 % */
  *(.text._ZN3d3d12_GLOBAL__N_1L12SyncDeferredEv .text._ZN3d3d12_GLOBAL__N_1L12SyncDeferredEv.*)  /* 0.16 % */
  *(.text._ZN3d3d12_GLOBAL__N_1L7ReleaseER10X86Contextj .text._ZN3d3d12_GLOBAL__N_1L7ReleaseER10X86Contextj.*)  /* 0.12 % */
  *(.text._ZN3d3d12_GLOBAL__N_1L4WalkEj .text._ZN3d3d12_GLOBAL__N_1L4WalkEj.*)  /* 0.11 % */
  *(.text.sub_00354910 .text.sub_00354910.*)  /* 0.11 % */
  *(.text.sub_0034AF00 .text.sub_0034AF00.*)  /* 0.10 % */
  *(.text.sub_00348790 .text.sub_00348790.*)  /* 0.10 % */
  *(.text._ZN3gpu12_GLOBAL__N_18Threaded4WaitEmNS0_7WaitForEPKc .text._ZN3gpu12_GLOBAL__N_18Threaded4WaitEmNS0_7WaitForEPKc.*)  /* 0.07 % */
  *(.text.sub_003484D0 .text.sub_003484D0.*)  /* 0.07 % */
  *(.text.sub_003488F0 .text.sub_003488F0.*)  /* 0.06 % */
  *(.text._ZN3d3d12_GLOBAL__N_1L6AddRefER10X86Contextj .text._ZN3d3d12_GLOBAL__N_1L6AddRefER10X86Contextj.*)  /* 0.05 % */
  *(.text._ZN12_GLOBAL__N_1L10SkipRevSubEv .text._ZN12_GLOBAL__N_1L10SkipRevSubEv.*)  /* 0.04 % */
  *(.text.sub_00354C20 .text.sub_00354C20.*)  /* 0.04 % */
  *(.text.sub_00347BF0 .text.sub_00347BF0.*)  /* 0.04 % */
  *(.text.sub_0034BF80 .text.sub_0034BF80.*)  /* 0.04 % */
  *(.text._ZN3gpu12_GLOBAL__N_18Threaded12WaitResourceEj .text._ZN3gpu12_GLOBAL__N_18Threaded12WaitResourceEj.*)  /* 0.03 % */
  *(.text._Z9TraceDrawPKcjjPKhjj .text._Z9TraceDrawPKcjjPKhjj.*)  /* 0.03 % */
  *(.text.sub_00348370 .text.sub_00348370.*)  /* 0.02 % */
  *(.text.sub_0034B2C0 .text.sub_0034B2C0.*)  /* 0.02 % */
  *(.text.sub_00347830 .text.sub_00347830.*)  /* 0.02 % */
  *(.text._ZN3d3d12_GLOBAL__N_1L10SetComplexEjj .text._ZN3d3d12_GLOBAL__N_1L10SetComplexEjj.*)  /* 0.01 % */
  *(.text._ZN3gpu12_GLOBAL__N_18Threaded5ClearERKNS_5StateEjPKhjjfj .text._ZN3gpu12_GLOBAL__N_18Threaded5ClearERKNS_5StateEjPKhjjfj.*)  /* 0.01 % */
}
