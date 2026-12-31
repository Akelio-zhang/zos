-------------------------- MODULE MemoryFaults --------------------------
EXTENDS Memory

UseReserved == Frames \ busy
SkipZero(f) == residue
LeakPending(f) == busy
=========================================================================
